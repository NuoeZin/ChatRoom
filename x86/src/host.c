#include "host.h"

#include <process.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define HOST_MAX_CLIENTS 64
#define HOST_MAX_FILES 20
#define HOST_MAX_TOTAL_BYTES (100ULL * 1024ULL * 1024ULL)

typedef struct PendingUpload {
    BOOL active;
    char id[32];
    char token[64];
    wchar_t name[160];
    wchar_t sender[64];
    uint64_t size;
    char hash[65];
} PendingUpload;

typedef struct HostClient {
    struct RoomHost *host;
    SOCKET socket_handle;
    CRITICAL_SECTION send_lock;
    wchar_t name[64];
    char *name_utf8;
    char address[64];
    BOOL registered;
    BOOL file_capable;
    volatile LONG closed;
    PendingUpload pending;
    struct HostClient *active_next;
    struct HostClient *all_next;
} HostClient;

typedef struct HostFile {
    struct HostFile *next;
    char id[32];
    wchar_t name[160];
    wchar_t sender[64];
    wchar_t path[MAX_PATH];
    uint64_t size;
    char hash[65];
} HostFile;

struct RoomHost {
    CRITICAL_SECTION lock;
    BOOL lock_initialized;
    volatile LONG running;
    SOCKET listener;
    SOCKET discovery_socket;
    HANDLE accept_thread;
    HANDLE broadcast_thread;
    LONG worker_count;
    HostClient *active_clients;
    HostClient *all_clients;
    HostFile *files;
    wchar_t *room_name;
    char *room_name_utf8;
    char room_id[32];
    unsigned short port;
    BOOL files_enabled;
    BOOL winsock_started;
    DWORD started_at;
    wchar_t file_directory[MAX_PATH];
};

static wchar_t *host_wcsdup(const wchar_t *text)
{
    size_t count = wcslen(text ? text : L"") + 1;
    wchar_t *copy = (wchar_t *)malloc(count * sizeof(wchar_t));
    if (copy) {
        memcpy(copy, text ? text : L"", count * sizeof(wchar_t));
    }
    return copy;
}

static void set_error(wchar_t *error_text, size_t error_count,
                      const wchar_t *text)
{
    if (error_text && error_count) {
        wcsncpy(error_text, text, error_count - 1);
        error_text[error_count - 1] = L'\0';
    }
}

static void uint64_to_text(uint64_t value, char output[32])
{
    char reverse[32];
    size_t count = 0;
    size_t i;
    do {
        reverse[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    for (i = 0; i < count; i++) {
        output[i] = reverse[count - i - 1];
    }
    output[count] = '\0';
}

static void host_display_file(const wchar_t *name, uint64_t size,
                              const wchar_t *sender, wchar_t *output,
                              size_t output_count)
{
    double amount = (double)size;
    const wchar_t *unit = L"B";
    if (amount >= 1024.0 * 1024.0) {
        amount /= 1024.0 * 1024.0;
        unit = L"MB";
    } else if (amount >= 1024.0) {
        amount /= 1024.0;
        unit = L"KB";
    }
    if (sender && sender[0]) {
        _snwprintf(output, output_count, L"%ls  (%.1f %ls · %ls)",
                   name, amount, unit, sender);
    } else {
        _snwprintf(output, output_count, L"%ls  (%.1f %ls)",
                   name, amount, unit);
    }
    output[output_count - 1] = L'\0';
}

static int host_registered_count_locked(RoomHost *host)
{
    int count = 0;
    HostClient *client;
    for (client = host->active_clients; client; client = client->active_next) {
        if (client->registered) {
            count++;
        }
    }
    return count;
}

static void host_remove_active_locked(RoomHost *host, HostClient *target)
{
    HostClient **cursor = &host->active_clients;
    while (*cursor) {
        if (*cursor == target) {
            *cursor = target->active_next;
            target->active_next = NULL;
            return;
        }
        cursor = &(*cursor)->active_next;
    }
}

static BOOL host_client_send(HostClient *client, const char *text)
{
    BOOL result;
    if (!client || InterlockedCompareExchange(&client->closed, 0, 0)) {
        return FALSE;
    }
    result = cr_send_text(client->socket_handle, text, TRUE,
                          &client->send_lock);
    if (!result) {
        InterlockedExchange(&client->closed, 1);
        shutdown(client->socket_handle, SD_BOTH);
    }
    return result;
}

static void host_broadcast_locked(RoomHost *host, const char *text,
                                  BOOL file_capable_only)
{
    HostClient *client;
    for (client = host->active_clients; client; client = client->active_next) {
        if (!client->registered ||
            (file_capable_only && !client->file_capable)) {
            continue;
        }
        host_client_send(client, text);
    }
}

static void host_broadcast(RoomHost *host, const char *text,
                           BOOL file_capable_only)
{
    EnterCriticalSection(&host->lock);
    host_broadcast_locked(host, text, file_capable_only);
    LeaveCriticalSection(&host->lock);
}

static void host_broadcast_count(RoomHost *host)
{
    char message[64];
    _snprintf(message, sizeof(message), "&count=%d",
              host_registered_count_locked(host));
    message[sizeof(message) - 1] = '\0';
    host_broadcast_locked(host, message, FALSE);
}

static HostFile *host_find_file_locked(RoomHost *host, const char *id)
{
    HostFile *file;
    for (file = host->files; file; file = file->next) {
        if (!strcmp(file->id, id)) {
            return file;
        }
    }
    return NULL;
}

static void host_reserved_resources_locked(RoomHost *host, int *count,
                                           uint64_t *bytes)
{
    HostClient *client;
    HostFile *file;
    int total_count = 0;
    uint64_t total_bytes = 0;
    for (file = host->files; file; file = file->next) {
        total_count++;
        total_bytes += file->size;
    }
    for (client = host->all_clients; client; client = client->all_next) {
        if (client->pending.active) {
            total_count++;
            total_bytes += client->pending.size;
        }
    }
    *count = total_count;
    *bytes = total_bytes;
}

static void host_make_file_path(RoomHost *host, const char *id,
                                wchar_t path[MAX_PATH])
{
    _snwprintf(path, MAX_PATH, L"%ls\\%hs.bin", host->file_directory, id);
    path[MAX_PATH - 1] = L'\0';
}

static void host_make_unique_id_locked(RoomHost *host, char id[32])
{
    int attempts;
    for (attempts = 0; attempts < 32; attempts++) {
        cr_make_token(id, 32, 24);
        if (!host_find_file_locked(host, id)) {
            return;
        }
    }
}

static void host_build_file_message(const HostFile *file, char *message,
                                    size_t message_count)
{
    char *name_utf8 = cr_wide_to_utf8(file->name);
    char *sender_utf8 = cr_wide_to_utf8(file->sender);
    char *encoded_name = cr_percent_encode(name_utf8);
    char *encoded_sender = cr_percent_encode(sender_utf8);
    char size_text[32];
    uint64_to_text(file->size, size_text);
    _snprintf(message, message_count, "&file=%s|%s|%s|%s|%s",
              file->id, encoded_name ? encoded_name : "",
              size_text, encoded_sender ? encoded_sender : "", file->hash);
    message[message_count - 1] = '\0';
    free(encoded_name);
    free(encoded_sender);
    free(name_utf8);
    free(sender_utf8);
}

static void host_post_file_added(const HostFile *file)
{
    wchar_t id[64];
    wchar_t hash[65];
    wchar_t display[512];
    MultiByteToWideChar(CP_UTF8, 0, file->id, -1, id, 64);
    MultiByteToWideChar(CP_UTF8, 0, file->hash, -1, hash, 65);
    host_display_file(file->name, file->size, file->sender, display, 512);
    app_post_file(id, display, file->size, hash);
}

static const char *host_message_content(const char *message)
{
    const char *colon = strchr(message, ':');
    return colon ? colon + 1 : message;
}

static BOOL host_valid_sha256(const char *text, size_t length)
{
    size_t i;
    if (length != 64) {
        return FALSE;
    }
    for (i = 0; i < length; i++) {
        char ch = text[i];
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
              (ch >= 'A' && ch <= 'F'))) {
            return FALSE;
        }
    }
    return TRUE;
}

static void host_handle_file_offer(RoomHost *host, HostClient *client,
                                   const char *raw)
{
    const char *separator;
    const char *second;
    const char *hash_start = "";
    char encoded_name[1024];
    char size_text[64];
    char hash[65] = "";
    wchar_t *decoded_name = NULL;
    uint64_t size;
    size_t encoded_length;
    size_t size_length;
    int reserved_count;
    uint64_t reserved_bytes;
    char reply[128];

    if (!host->files_enabled) {
        host_client_send(client, "&fileno=房间未开启文件分享");
        return;
    }
    separator = strchr(raw, '|');
    if (!separator) {
        host_client_send(client, "&fileno=文件信息不完整");
        return;
    }
    second = strchr(separator + 1, '|');
    encoded_length = (size_t)(separator - raw);
    size_length = second ? (size_t)(second - separator - 1)
                         : strlen(separator + 1);
    if (!encoded_length || encoded_length >= sizeof(encoded_name) ||
        !size_length || size_length >= sizeof(size_text)) {
        host_client_send(client, "&fileno=文件信息不完整");
        return;
    }
    memcpy(encoded_name, raw, encoded_length);
    encoded_name[encoded_length] = '\0';
    memcpy(size_text, separator + 1, size_length);
    size_text[size_length] = '\0';
    decoded_name = cr_percent_decode(encoded_name);
    size = _strtoui64(size_text, NULL, 10);
    if (!decoded_name || !decoded_name[0] || !wcscmp(decoded_name, L".") ||
        !wcscmp(decoded_name, L"..")) {
        free(decoded_name);
        host_client_send(client, "&fileno=文件名无效");
        return;
    }
    if (wcslen(decoded_name) > 120) {
        decoded_name[120] = L'\0';
    }
    if (size == 0 || size > CR_MAX_FILE_BYTES) {
        free(decoded_name);
        host_client_send(client, "&fileno=超过单文件大小限制");
        return;
    }
    if (second && second[1]) {
        hash_start = second + 1;
        if (!host_valid_sha256(hash_start, strlen(hash_start))) {
            free(decoded_name);
            host_client_send(client, "&fileno=文件校验值无效");
            return;
        }
        strncpy(hash, hash_start, 64);
        hash[64] = '\0';
        _strlwr(hash);
    }

    EnterCriticalSection(&host->lock);
    host_reserved_resources_locked(host, &reserved_count, &reserved_bytes);
    if (client->pending.active) {
        LeaveCriticalSection(&host->lock);
        free(decoded_name);
        host_client_send(client, "&fileno=已有上传任务");
        return;
    }
    if (reserved_count >= HOST_MAX_FILES) {
        LeaveCriticalSection(&host->lock);
        free(decoded_name);
        host_client_send(client, "&fileno=房间文件数量已达上限");
        return;
    }
    if (reserved_bytes + size > HOST_MAX_TOTAL_BYTES) {
        LeaveCriticalSection(&host->lock);
        free(decoded_name);
        host_client_send(client, "&fileno=房间文件空间不足");
        return;
    }
    cr_make_token(client->pending.id, sizeof(client->pending.id), 24);
    cr_make_token(client->pending.token, sizeof(client->pending.token), 40);
    wcsncpy(client->pending.name, decoded_name, 159);
    client->pending.name[159] = L'\0';
    wcsncpy(client->pending.sender, client->registered ? client->name : L"访客",
            63);
    client->pending.sender[63] = L'\0';
    client->pending.size = size;
    strcpy(client->pending.hash, hash);
    client->pending.active = TRUE;
    _snprintf(reply, sizeof(reply), "&fileok=%s|%s",
              client->pending.id, client->pending.token);
    reply[sizeof(reply) - 1] = '\0';
    LeaveCriticalSection(&host->lock);
    free(decoded_name);
    host_client_send(client, reply);
}

static void host_send_file_notice(RoomHost *host, HostClient *client,
                                  const wchar_t *text)
{
    char *utf8 = cr_wide_to_utf8(text);
    (void)host;
    if (utf8) {
        host_client_send(client, utf8);
        free(utf8);
    }
}

static void host_finish_transfer(RoomHost *host, SOCKET socket_handle,
                                 FrameReader *reader, const char *handshake)
{
    if (!strncmp(handshake, "&down=", 6)) {
        const char *id = handshake + 6;
        wchar_t path[MAX_PATH];
        FILE *file;
        unsigned char buffer[65536];
        size_t got;
        BOOL found = FALSE;

        EnterCriticalSection(&host->lock);
        {
            HostFile *record = host_find_file_locked(host, id);
            if (record) {
                wcscpy(path, record->path);
                found = TRUE;
            }
        }
        LeaveCriticalSection(&host->lock);
        if (!found || !(file = _wfopen(path, L"rb"))) {
            return;
        }
        while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0) {
            if (!cr_send_all(socket_handle, buffer, got)) {
                break;
            }
        }
        fclose(file);
        return;
    }

    if (!strncmp(handshake, "&up=", 4)) {
        char id[32] = "";
        char token[64] = "";
        const char *separator = strchr(handshake + 4, '|');
        HostClient *owner = NULL;
        HostClient *cursor;
        PendingUpload pending;
        wchar_t path[MAX_PATH];
        FILE *file = NULL;
        uint64_t received = 0;
        char actual_hash[65];
        BOOL okay = TRUE;

        if (!separator) {
            return;
        }
        if ((size_t)(separator - (handshake + 4)) >= sizeof(id) ||
            strlen(separator + 1) >= sizeof(token)) {
            return;
        }
        memcpy(id, handshake + 4,
               (size_t)(separator - (handshake + 4)));
        id[separator - (handshake + 4)] = '\0';
        strcpy(token, separator + 1);

        memset(&pending, 0, sizeof(pending));
        EnterCriticalSection(&host->lock);
        for (cursor = host->all_clients; cursor; cursor = cursor->all_next) {
            if (cursor->pending.active && !strcmp(cursor->pending.id, id) &&
                !strcmp(cursor->pending.token, token)) {
                owner = cursor;
                pending = cursor->pending;
                cursor->pending.active = FALSE;
                break;
            }
        }
        LeaveCriticalSection(&host->lock);
        if (!owner) {
            return;
        }
        host_make_file_path(host, pending.id, path);
        file = _wfopen(path, L"wb");
        if (!file) {
            host_send_file_notice(host, owner, L"文件上传不完整或校验失败");
            return;
        }

        if (reader->length) {
            size_t part = reader->length;
            if (part > pending.size) {
                part = (size_t)pending.size;
            }
            if (fwrite(reader->data, 1, part, file) != part) {
                okay = FALSE;
            }
            cr_reader_consume(reader, part);
            received += part;
        }
        while (okay && received < pending.size) {
            unsigned char buffer[65536];
            size_t want = sizeof(buffer);
            int got;
            if ((uint64_t)want > pending.size - received) {
                want = (size_t)(pending.size - received);
            }
            got = recv(socket_handle, (char *)buffer, (int)want, 0);
            if (got <= 0) {
                okay = FALSE;
                break;
            }
            if (fwrite(buffer, 1, (size_t)got, file) != (size_t)got) {
                okay = FALSE;
                break;
            }
            received += (uint64_t)got;
        }
        fclose(file);
        file = NULL;
        if (!okay || received != pending.size ||
            !cr_sha256_file_to(path, NULL, actual_hash)) {
            DeleteFileW(path);
            host_send_file_notice(host, owner,
                                  L"文件上传不完整或校验失败");
            return;
        }
        if (pending.hash[0] && _stricmp(pending.hash, actual_hash)) {
            DeleteFileW(path);
            host_send_file_notice(host, owner,
                                  L"文件上传不完整或校验失败");
            return;
        }

        {
            HostFile *record = (HostFile *)calloc(1, sizeof(*record));
            char message[4096];
            char reply[64];
            if (!record) {
                DeleteFileW(path);
                host_send_file_notice(host, owner,
                                      L"文件上传不完整或校验失败");
                return;
            }
            strcpy(record->id, pending.id);
            wcscpy(record->name, pending.name);
            wcscpy(record->sender, pending.sender);
            wcscpy(record->path, path);
            record->size = pending.size;
            strcpy(record->hash, actual_hash);
            EnterCriticalSection(&host->lock);
            record->next = host->files;
            host->files = record;
            host_build_file_message(record, message, sizeof(message));
            host_broadcast_locked(host, message, TRUE);
            LeaveCriticalSection(&host->lock);
            host_post_file_added(record);
            _snprintf(reply, sizeof(reply), "&fileupok=%s", record->id);
            reply[sizeof(reply) - 1] = '\0';
            host_client_send(owner, reply);
        }
    }
}

static BOOL host_handle_message(RoomHost *host, HostClient *client,
                                const char *message)
{
    wchar_t *wide;
    if (strlen(message) > CR_MAX_MESSAGE_BYTES) {
        return FALSE;
    }
    if (!strncmp(message, "&ping=", 6)) {
        char reply[CR_MAX_MESSAGE_BYTES + 16];
        _snprintf(reply, sizeof(reply), "&pong=%s", message + 6);
        reply[sizeof(reply) - 1] = '\0';
        return host_client_send(client, reply);
    }
    if (!client->registered) {
        if (!strncmp(message, "&name=", 6)) {
            wchar_t *raw = cr_utf8_to_wide(message + 6);
            wchar_t *clean = cr_sanitize_nickname(raw);
            HostClient *other;
            BOOL duplicate;
            BOOL full;
            int online = 0;
            char notice[2048];
            free(raw);
            if (!clean || !clean[0]) {
                free(clean);
                host_client_send(client, "&nameerr=昵称不能为空");
                return TRUE;
            }
            EnterCriticalSection(&host->lock);
            duplicate = FALSE;
            for (other = host->active_clients; other;
                 other = other->active_next) {
                if (other != client && other->registered &&
                    _wcsicmp(other->name, clean) == 0) {
                    duplicate = TRUE;
                }
            }
            full = host_registered_count_locked(host) >= HOST_MAX_CLIENTS;
            if (!duplicate && !full) {
                wcscpy(client->name, clean);
                client->name_utf8 = cr_wide_to_utf8(clean);
                client->registered = client->name_utf8 != NULL;
                online = host_registered_count_locked(host);
            }
            LeaveCriticalSection(&host->lock);
            free(clean);
            if (duplicate) {
                host_client_send(client, "&nameerr=昵称已被使用，请重填");
                return TRUE;
            }
            if (full || !client->registered) {
                host_client_send(client,
                                 full ? "&nameerr=房间人数已满"
                                      : "&nameerr=昵称不能为空");
                return TRUE;
            }
            _snprintf(notice, sizeof(notice), "&coly=%s已加入",
                      client->name_utf8);
            notice[sizeof(notice) - 1] = '\0';
            EnterCriticalSection(&host->lock);
            host_broadcast_locked(host, notice, FALSE);
            host_broadcast_count(host);
            LeaveCriticalSection(&host->lock);
            host_client_send(client, host->files_enabled
                                         ? "&roominfo=file=1"
                                         : "&roominfo=file=0");
            wide = cr_utf8_to_wide(client->name_utf8);
            if (wide) {
                wchar_t system_line[256];
                _snwprintf(system_line, 256, L"%ls 已加入聊天室", wide);
                system_line[255] = L'\0';
                app_post_chat(system_line);
                free(wide);
            }
            app_post_count((unsigned)online);
            return TRUE;
        }
        if (message[0] == '&') {
            return TRUE;
        }
        host_client_send(client, "&nameerr=请先设置昵称");
        return TRUE;
    }

    if (message[0] == '&') {
        if (!strncmp(message, "&cap=file1", 10) && host->files_enabled) {
            client->file_capable = TRUE;
        } else if (!strncmp(message, "&fileoffer=", 11)) {
            host_handle_file_offer(host, client, message + 11);
        }
        return TRUE;
    }

    {
        const char *content = host_message_content(message);
        size_t length;
        char *payload;
        if (!content[0]) {
            return TRUE;
        }
        length = strlen(client->name_utf8) + 1 + strlen(content) + 1;
        payload = (char *)malloc(length);
        if (!payload) {
            return TRUE;
        }
        _snprintf(payload, length, "%s:%s", client->name_utf8, content);
        payload[length - 1] = '\0';
        host_broadcast(host, payload, FALSE);
        wide = cr_utf8_to_wide(payload);
        if (wide) {
            app_post_chat(wide);
            free(wide);
        }
        free(payload);
    }
    return TRUE;
}

static unsigned __stdcall host_client_thread(void *parameter)
{
    HostClient *client = (HostClient *)parameter;
    RoomHost *host = client->host;
    FrameReader reader;
    char message[CR_MAX_MESSAGE_BYTES + 1];
    BOOL first_seen = FALSE;
    BOOL keep_running = TRUE;

    cr_reader_init(&reader);
    while (InterlockedCompareExchange(&host->running, 0, 0) &&
           !InterlockedCompareExchange(&client->closed, 0, 0)) {
        int got;
        int popped;
        if (!first_seen) {
            got = recv(client->socket_handle, (char *)reader.data +
                                                 reader.length,
                       (int)(sizeof(reader.data) - reader.length), 0);
            if (got <= 0) {
                break;
            }
            reader.length += (size_t)got;
            popped = cr_reader_pop_exact(&reader, message,
                                         sizeof(message));
            if (popped <= 0) {
                if (popped < 0) {
                    break;
                }
                continue;
            }
            first_seen = TRUE;
            if (!strcmp(message, "&discover=1")) {
                char discovery[1024];
                int count;
                EnterCriticalSection(&host->lock);
                count = host_registered_count_locked(host);
                LeaveCriticalSection(&host->lock);
                _snprintf(discovery, sizeof(discovery),
                          "&sern=%s|%d|%u|%s|%d", host->room_name_utf8,
                          count, (unsigned)host->port, host->room_id,
                          host->files_enabled ? 1 : 0);
                discovery[sizeof(discovery) - 1] = '\0';
                cr_send_text(client->socket_handle, discovery, FALSE, NULL);
                keep_running = FALSE;
                break;
            }
            if (!strncmp(message, "&up=", 4) ||
                !strncmp(message, "&down=", 6)) {
                host_finish_transfer(host, client->socket_handle, &reader,
                                     message);
                keep_running = FALSE;
                break;
            }
            EnterCriticalSection(&host->lock);
            client->active_next = host->active_clients;
            host->active_clients = client;
            LeaveCriticalSection(&host->lock);
            host_client_send(client, "&hello=v24");
            keep_running = host_handle_message(host, client, message);
        } else {
            got = recv(client->socket_handle, (char *)reader.data +
                                                 reader.length,
                       (int)(sizeof(reader.data) - reader.length), 0);
            if (got <= 0) {
                break;
            }
            reader.length += (size_t)got;
        }

        while (keep_running) {
            popped = cr_reader_pop(&reader, message, sizeof(message));
            if (popped == 0) {
                break;
            }
            if (popped < 0 ||
                !host_handle_message(host, client, message)) {
                keep_running = FALSE;
                break;
            }
        }
        if (!keep_running) {
            break;
        }
    }

    EnterCriticalSection(&host->lock);
    client->pending.active = FALSE;
    LeaveCriticalSection(&host->lock);

    if (first_seen && !client->registered) {
        BOOL was_active = FALSE;
        EnterCriticalSection(&host->lock);
        {
            HostClient *cursor;
            for (cursor = host->active_clients; cursor;
                 cursor = cursor->active_next) {
                if (cursor == client) {
                    was_active = TRUE;
                    break;
                }
            }
            if (was_active) {
                host_remove_active_locked(host, client);
            }
        }
        if (was_active) {
            /* An active connection was still waiting for a nickname. */
        }
        LeaveCriticalSection(&host->lock);
    } else if (client->registered) {
        BOOL announce = FALSE;
        wchar_t *wide_name = NULL;
        EnterCriticalSection(&host->lock);
        {
            HostClient *cursor;
            for (cursor = host->active_clients; cursor;
                 cursor = cursor->active_next) {
                if (cursor == client) {
                    announce = TRUE;
                    break;
                }
            }
            if (announce) {
                char notice[256];
                host_remove_active_locked(host, client);
                client->registered = FALSE;
                _snprintf(notice, sizeof(notice), "&coly=%s已离开",
                          client->name_utf8);
                notice[sizeof(notice) - 1] = '\0';
                host_broadcast_locked(host, notice, FALSE);
                host_broadcast_count(host);
                wide_name = host_wcsdup(client->name);
            }
        }
        LeaveCriticalSection(&host->lock);
        if (wide_name) {
            wchar_t system_line[256];
            unsigned count = 0;
            EnterCriticalSection(&host->lock);
            count = (unsigned)host_registered_count_locked(host);
            LeaveCriticalSection(&host->lock);
            _snwprintf(system_line, 256, L"%ls 已离开聊天室", wide_name);
            system_line[255] = L'\0';
            app_post_chat(system_line);
            app_post_count(count);
            free(wide_name);
        }
    }
    InterlockedExchange(&client->closed, 1);
    shutdown(client->socket_handle, SD_BOTH);
    closesocket(client->socket_handle);
    InterlockedDecrement(&host->worker_count);
    return 0;
}

static unsigned __stdcall host_accept_thread(void *parameter)
{
    RoomHost *host = (RoomHost *)parameter;
    while (InterlockedCompareExchange(&host->running, 0, 0)) {
        fd_set read_set;
        struct timeval timeout;
        int ready;
        SOCKET accepted;
        struct sockaddr_in peer;
        int peer_length = sizeof(peer);
        HostClient *client;
        uintptr_t thread_handle;
        DWORD recv_timeout = 35000;
        int enabled = 1;
        u_long blocking = 0;

        FD_ZERO(&read_set);
        FD_SET(host->listener, &read_set);
        timeout.tv_sec = 0;
        timeout.tv_usec = 300000;
        ready = select(0, &read_set, NULL, NULL, &timeout);
        if (ready <= 0) {
            continue;
        }
        accepted = accept(host->listener, (struct sockaddr *)&peer,
                          &peer_length);
        if (accepted == INVALID_SOCKET) {
            continue;
        }
        ioctlsocket(accepted, FIONBIO, &blocking);
        setsockopt(accepted, SOL_SOCKET, SO_RCVTIMEO, (const char *)&recv_timeout,
                   sizeof(recv_timeout));
        setsockopt(accepted, IPPROTO_TCP, TCP_NODELAY, (const char *)&enabled,
                   sizeof(enabled));
        client = (HostClient *)calloc(1, sizeof(*client));
        if (!client) {
            closesocket(accepted);
            continue;
        }
        client->host = host;
        client->socket_handle = accepted;
        {
            const char *address = inet_ntoa(peer.sin_addr);
            strncpy(client->address, address ? address : "", 63);
            client->address[63] = '\0';
        }
        InitializeCriticalSection(&client->send_lock);
        EnterCriticalSection(&host->lock);
        client->all_next = host->all_clients;
        host->all_clients = client;
        InterlockedIncrement(&host->worker_count);
        LeaveCriticalSection(&host->lock);
        thread_handle = _beginthreadex(NULL, 0, host_client_thread, client, 0,
                                       NULL);
        if (!thread_handle) {
            InterlockedDecrement(&host->worker_count);
            closesocket(client->socket_handle);
            /* The node remains in all_clients and is released by host_stop. */
        } else {
            CloseHandle((HANDLE)thread_handle);
        }
    }
    return 0;
}

static unsigned __stdcall host_broadcast_thread(void *parameter)
{
    RoomHost *host = (RoomHost *)parameter;
    struct sockaddr_in destination;
    memset(&destination, 0, sizeof(destination));
    destination.sin_family = AF_INET;
    destination.sin_port = htons(CR_DISCOVERY_PORT);
    destination.sin_addr.s_addr = htonl(INADDR_BROADCAST);

    while (InterlockedCompareExchange(&host->running, 0, 0)) {
        char message[1024];
        int count;
        EnterCriticalSection(&host->lock);
        count = host_registered_count_locked(host);
        LeaveCriticalSection(&host->lock);
        _snprintf(message, sizeof(message),
                  "&sern=%s|%d|%u|%s|%d", host->room_name_utf8, count,
                  (unsigned)host->port, host->room_id,
                  host->files_enabled ? 1 : 0);
        message[sizeof(message) - 1] = '\0';
        sendto(host->discovery_socket, message, (int)strlen(message) + 1, 0,
               (struct sockaddr *)&destination, sizeof(destination));
        Sleep(900);
    }
    return 0;
}

RoomHost *host_start(const wchar_t *room_name, unsigned short port,
                     BOOL files_enabled,
                     wchar_t *error_text, size_t error_count)
{
    RoomHost *host;
    struct sockaddr_in address;
    u_long nonblocking = 1;
    int enabled = 1;
    wchar_t prefix[MAX_PATH];
    DWORD prefix_length;
    WSADATA winsock;

    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0) {
        set_error(error_text, error_count, L"无法初始化 Winsock");
        return NULL;
    }
    host = (RoomHost *)calloc(1, sizeof(*host));
    if (!host) {
        WSACleanup();
        set_error(error_text, error_count, L"内存不足");
        return NULL;
    }
    host->winsock_started = TRUE;
    InitializeCriticalSection(&host->lock);
    host->lock_initialized = TRUE;
    host->listener = INVALID_SOCKET;
    host->discovery_socket = INVALID_SOCKET;
    host->running = 1;
    host->port = port;
    host->files_enabled = files_enabled;
    host->room_name = cr_sanitize_room_name(room_name);
    if (!host->room_name || !host->room_name[0]) {
        set_error(error_text, error_count, L"房间名称无效");
        host_stop(host);
        return NULL;
    }
    host->room_name_utf8 = cr_wide_to_utf8(host->room_name);
    host->started_at = GetTickCount();
    cr_make_token(host->room_id, sizeof(host->room_id), 20);

    prefix_length = GetTempPathW(MAX_PATH, prefix);
    if (!prefix_length || prefix_length >= MAX_PATH ||
        _snwprintf(host->file_directory, MAX_PATH, L"%lsChatRoom-x86-%lu",
                   prefix, (unsigned long)GetCurrentProcessId()) >= MAX_PATH) {
        set_error(error_text, error_count, L"系统临时目录不可用");
        host_stop(host);
        return NULL;
    }
    if (!CreateDirectoryW(host->file_directory, NULL) &&
        GetLastError() != ERROR_ALREADY_EXISTS) {
        set_error(error_text, error_count, L"无法创建临时文件目录");
        host_stop(host);
        return NULL;
    }

    host->listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (host->listener == INVALID_SOCKET) {
        set_error(error_text, error_count, L"无法创建 TCP 套接字");
        host_stop(host);
        return NULL;
    }
    setsockopt(host->listener, SOL_SOCKET, SO_REUSEADDR,
               (const char *)&enabled, sizeof(enabled));
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (bind(host->listener, (struct sockaddr *)&address, sizeof(address)) ==
            SOCKET_ERROR ||
        listen(host->listener, 32) == SOCKET_ERROR) {
        set_error(error_text, error_count, L"端口被占用，无法创建房间");
        host_stop(host);
        return NULL;
    }
    ioctlsocket(host->listener, FIONBIO, &nonblocking);
    host->discovery_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (host->discovery_socket != INVALID_SOCKET) {
        setsockopt(host->discovery_socket, SOL_SOCKET, SO_BROADCAST,
                   (const char *)&enabled, sizeof(enabled));
    }

    host->accept_thread = (HANDLE)_beginthreadex(
        NULL, 0, host_accept_thread, host, 0, NULL);
    host->broadcast_thread = (HANDLE)_beginthreadex(
        NULL, 0, host_broadcast_thread, host, 0, NULL);
    if (!host->accept_thread || !host->broadcast_thread) {
        set_error(error_text, error_count, L"无法启动房间线程");
        host_stop(host);
        return NULL;
    }
    return host;
}

static void host_release_clients(HostClient *client)
{
    while (client) {
        HostClient *next = client->all_next;
        if (client->name_utf8) {
            free(client->name_utf8);
        }
        DeleteCriticalSection(&client->send_lock);
        free(client);
        client = next;
    }
}

void host_stop(RoomHost *host)
{
    HostClient *client;
    HostFile *file;
    int wait_count;

    if (!host) {
        return;
    }
    InterlockedExchange(&host->running, 0);
    if (host->lock_initialized) {
        EnterCriticalSection(&host->lock);
        host_broadcast_locked(host, "&roomclosed=1", FALSE);
        LeaveCriticalSection(&host->lock);
    }
    if (host->listener != INVALID_SOCKET) {
        closesocket(host->listener);
        host->listener = INVALID_SOCKET;
    }
    if (host->discovery_socket != INVALID_SOCKET) {
        closesocket(host->discovery_socket);
        host->discovery_socket = INVALID_SOCKET;
    }
    if (host->lock_initialized) {
        EnterCriticalSection(&host->lock);
        for (client = host->all_clients; client; client = client->all_next) {
            InterlockedExchange(&client->closed, 1);
            shutdown(client->socket_handle, SD_BOTH);
            closesocket(client->socket_handle);
            client->socket_handle = INVALID_SOCKET;
        }
        LeaveCriticalSection(&host->lock);
    }
    if (host->accept_thread) {
        WaitForSingleObject(host->accept_thread, 3000);
        CloseHandle(host->accept_thread);
        host->accept_thread = NULL;
    }
    if (host->broadcast_thread) {
        WaitForSingleObject(host->broadcast_thread, 3000);
        CloseHandle(host->broadcast_thread);
        host->broadcast_thread = NULL;
    }
    wait_count = 0;
    while (InterlockedCompareExchange(&host->worker_count, 0, 0) &&
           wait_count++ < 1000) {
        Sleep(10);
    }
    file = host->files;
    while (file) {
        HostFile *next = file->next;
        if (host->file_directory[0]) {
            DeleteFileW(file->path);
        }
        free(file);
        file = next;
    }
    if (host->file_directory[0]) {
        RemoveDirectoryW(host->file_directory);
    }
    host_release_clients(host->all_clients);
    if (host->lock_initialized) {
        DeleteCriticalSection(&host->lock);
    }
    free(host->room_name);
    free(host->room_name_utf8);
    if (host->winsock_started) {
        WSACleanup();
    }
    free(host);
}

BOOL host_send_chat(RoomHost *host, const wchar_t *text)
{
    (void)host;
    (void)text;
    return FALSE;
}

static BOOL copy_file_bytes(const wchar_t *source, const wchar_t *destination)
{
    FILE *input = _wfopen(source, L"rb");
    FILE *output;
    unsigned char buffer[65536];
    size_t got;
    BOOL result = TRUE;
    if (!input) {
        return FALSE;
    }
    output = _wfopen(destination, L"wb");
    if (!output) {
        fclose(input);
        return FALSE;
    }
    while ((got = fread(buffer, 1, sizeof(buffer), input)) > 0) {
        if (fwrite(buffer, 1, got, output) != got) {
            result = FALSE;
            break;
        }
    }
    if (ferror(input)) {
        result = FALSE;
    }
    fclose(input);
    if (fclose(output) != 0) {
        result = FALSE;
    }
    if (!result) {
        DeleteFileW(destination);
    }
    return result;
}

BOOL host_share_file(RoomHost *host, const wchar_t *path,
                     wchar_t *error_text, size_t error_count)
{
    uint64_t size = 0;
    char hash[65];
    wchar_t *name;
    HostFile *record;
    char message[4096];
    int count;
    uint64_t total;

    if (!host || !host->files_enabled) {
        set_error(error_text, error_count, L"此房间未开启文件分享");
        return FALSE;
    }
    if (!cr_file_sha256(path, &size, hash) || size == 0) {
        set_error(error_text, error_count, L"文件为空、无效或超过 10 MB");
        return FALSE;
    }
    name = cr_path_basename(path);
    if (!name || !name[0]) {
        free(name);
        set_error(error_text, error_count, L"无法读取文件名");
        return FALSE;
    }
    record = (HostFile *)calloc(1, sizeof(*record));
    if (!record) {
        free(name);
        set_error(error_text, error_count, L"内存不足");
        return FALSE;
    }
    EnterCriticalSection(&host->lock);
    host_reserved_resources_locked(host, &count, &total);
    host_make_unique_id_locked(host, record->id);
    LeaveCriticalSection(&host->lock);
    if (count >= HOST_MAX_FILES || total + size > HOST_MAX_TOTAL_BYTES) {
        free(name);
        free(record);
        set_error(error_text, error_count, L"房间文件数量或空间已达上限");
        return FALSE;
    }
    host_make_file_path(host, record->id, record->path);
    if (!copy_file_bytes(path, record->path)) {
        free(name);
        free(record);
        set_error(error_text, error_count, L"无法复制文件到房间临时目录");
        return FALSE;
    }
    wcsncpy(record->name, name, 159);
    record->name[159] = L'\0';
    wcscpy(record->sender, L"房主");
    record->size = size;
    strcpy(record->hash, hash);
    free(name);
    EnterCriticalSection(&host->lock);
    host_reserved_resources_locked(host, &count, &total);
    if (count >= HOST_MAX_FILES || total + size > HOST_MAX_TOTAL_BYTES) {
        LeaveCriticalSection(&host->lock);
        DeleteFileW(record->path);
        free(record);
        set_error(error_text, error_count, L"房间文件数量或空间已达上限");
        return FALSE;
    }
    record->next = host->files;
    host->files = record;
    host_build_file_message(record, message, sizeof(message));
    host_broadcast_locked(host, message, TRUE);
    LeaveCriticalSection(&host->lock);
    host_post_file_added(record);
    return TRUE;
}

BOOL host_save_file(RoomHost *host, const wchar_t *id, const wchar_t *path,
                    wchar_t *error_text, size_t error_count)
{
    char id_text[64];
    wchar_t source[MAX_PATH];
    BOOL found = FALSE;
    if (!WideCharToMultiByte(CP_UTF8, 0, id, -1, id_text, sizeof(id_text),
                             NULL, NULL)) {
        return FALSE;
    }
    EnterCriticalSection(&host->lock);
    {
        HostFile *file = host_find_file_locked(host, id_text);
        if (file) {
            wcscpy(source, file->path);
            found = TRUE;
        }
    }
    LeaveCriticalSection(&host->lock);
    if (!found || !copy_file_bytes(source, path)) {
        set_error(error_text, error_count, L"无法保存文件");
        DeleteFileW(path);
        return FALSE;
    }
    return TRUE;
}

void host_snapshot(RoomHost *host, wchar_t room_name[160],
                   wchar_t room_id[32], int *online, BOOL *files_enabled,
                   unsigned long long *uptime_ms)
{
    if (room_name) {
        room_name[0] = L'\0';
    }
    if (room_id) {
        room_id[0] = L'\0';
    }
    if (online) {
        *online = 0;
    }
    if (files_enabled) {
        *files_enabled = FALSE;
    }
    if (uptime_ms) {
        *uptime_ms = 0;
    }
    if (!host) {
        return;
    }
    EnterCriticalSection(&host->lock);
    if (room_name) {
        wcsncpy(room_name, host->room_name, 159);
        room_name[159] = L'\0';
    }
    if (room_id) {
        MultiByteToWideChar(CP_ACP, 0, host->room_id, -1, room_id, 32);
        room_id[31] = L'\0';
    }
    if (online) {
        *online = host_registered_count_locked(host);
    }
    if (files_enabled) {
        *files_enabled = host->files_enabled;
    }
    if (uptime_ms) {
        *uptime_ms = (unsigned long long)
            (DWORD)(GetTickCount() - host->started_at);
    }
    LeaveCriticalSection(&host->lock);
}

int host_member_snapshot(RoomHost *host, HostMember *members, int maximum)
{
    HostClient *client;
    int count = 0;
    if (!host || !members || maximum <= 0) {
        return 0;
    }
    EnterCriticalSection(&host->lock);
    for (client = host->active_clients; client && count < maximum;
         client = client->active_next) {
        if (!client->registered) {
            continue;
        }
        wcsncpy(members[count].name, client->name, 63);
        members[count].name[63] = L'\0';
        MultiByteToWideChar(CP_ACP, 0, client->address, -1,
                            members[count].address, 64);
        members[count].address[63] = L'\0';
        count++;
    }
    LeaveCriticalSection(&host->lock);
    return count;
}
