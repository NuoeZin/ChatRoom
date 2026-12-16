#include "client.h"

#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

struct RoomClient {
    CRITICAL_SECTION lock;
    CRITICAL_SECTION send_lock;
    SOCKET socket_handle;
    volatile LONG running;
    wchar_t host[256];
    unsigned short port;
    wchar_t nickname[64];
    HANDLE reader_thread;
    HANDLE heartbeat_thread;
    BOOL upload_offered;
    BOOL upload_in_progress;
    wchar_t upload_path[MAX_PATH];
    uint64_t upload_size;
};

typedef struct UploadTransfer {
    wchar_t host[256];
    unsigned short port;
    wchar_t path[MAX_PATH];
    char id[32];
    char token[64];
    uint64_t size;
    wchar_t name[160];
} UploadTransfer;

typedef struct DownloadTransfer {
    wchar_t host[256];
    unsigned short port;
    wchar_t id[32];
    wchar_t save_path[MAX_PATH];
    uint64_t expected_size;
    wchar_t hash[65];
    wchar_t name[160];
} DownloadTransfer;

static volatile LONG g_transfer_percent;
static volatile LONG g_transfer_upload;

static void report_transfer(const wchar_t *name, BOOL upload,
                            unsigned percent, const wchar_t *status)
{
    InterlockedExchange(&g_transfer_percent, (LONG)percent);
    InterlockedExchange(&g_transfer_upload, upload ? 1 : 0);
    app_post_transfer(name, upload, percent, status);
}

static void client_uint64_text(uint64_t value, char output[32])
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

static void client_file_display(const wchar_t *name, uint64_t size,
                                const wchar_t *sender, wchar_t *display,
                                size_t count)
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
        _snwprintf(display, count, L"%ls  (%.1f %ls · %ls)",
                   name, amount, unit, sender);
    } else {
        _snwprintf(display, count, L"%ls  (%.1f %ls)", name, amount, unit);
    }
    display[count - 1] = L'\0';
}

static BOOL client_send_raw(RoomClient *client, const char *message)
{
    BOOL result;
    if (!client || !InterlockedCompareExchange(&client->running, 0, 0)) {
        return FALSE;
    }
    result = cr_send_text(client->socket_handle, message, FALSE,
                          &client->send_lock);
    if (!result) {
        InterlockedExchange(&client->running, 0);
        shutdown(client->socket_handle, SD_BOTH);
    }
    return result;
}

static void client_clear_upload(RoomClient *client)
{
    EnterCriticalSection(&client->lock);
    client->upload_offered = FALSE;
    client->upload_in_progress = FALSE;
    LeaveCriticalSection(&client->lock);
}

static unsigned __stdcall upload_transfer_thread(void *parameter)
{
    UploadTransfer *transfer = (UploadTransfer *)parameter;
    SOCKET socket_handle = cr_connect_ipv4(transfer->host, transfer->port, 5000);
    FILE *file;
    unsigned char buffer[65536];
    size_t got;
    char handshake[160];
    uint64_t sent_total = 0;
    unsigned percent;

    if (socket_handle == INVALID_SOCKET) {
        report_transfer(transfer->name, TRUE, 0,
                        L"无法连接文件传输端口");
        free(transfer);
        return 0;
    }
    _snprintf(handshake, sizeof(handshake), "&up=%s|%s",
              transfer->id, transfer->token);
    handshake[sizeof(handshake) - 1] = '\0';
    if (!cr_send_text(socket_handle, handshake, FALSE, NULL) ||
        !(file = _wfopen(transfer->path, L"rb"))) {
        closesocket(socket_handle);
        report_transfer(transfer->name, TRUE, 0,
                        L"无法打开文件或发送握手");
        free(transfer);
        return 0;
    }
    while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        if (!cr_send_all(socket_handle, buffer, got)) {
            break;
        }
        sent_total += got;
        percent = transfer->size
                      ? (unsigned)(sent_total * 100 / transfer->size)
                      : 100;
        report_transfer(transfer->name, TRUE, percent, L"正在上传");
    }
    fclose(file);
    closesocket(socket_handle);
    if (got != 0) {
        report_transfer(transfer->name, TRUE, 0, L"上传连接中断");
    } else {
        report_transfer(transfer->name, TRUE, 100, L"等待服务器确认");
    }
    free(transfer);
    return 0;
}

static BOOL client_start_upload_transfer(RoomClient *client,
                                         const char *file_id,
                                         const char *token)
{
    UploadTransfer *transfer =
        (UploadTransfer *)calloc(1, sizeof(*transfer));
    uintptr_t thread_handle;
    if (!transfer) {
        return FALSE;
    }
    EnterCriticalSection(&client->lock);
    if (!client->upload_offered && !client->upload_in_progress) {
        LeaveCriticalSection(&client->lock);
        free(transfer);
        return FALSE;
    }
    client->upload_offered = FALSE;
    client->upload_in_progress = TRUE;
    wcsncpy(transfer->path, client->upload_path, MAX_PATH - 1);
    transfer->path[MAX_PATH - 1] = L'\0';
    transfer->size = client->upload_size;
    {
        wchar_t *name = cr_path_basename(transfer->path);
        wcsncpy(transfer->name, name ? name : L"文件", 159);
        transfer->name[159] = L'\0';
        free(name);
    }
    LeaveCriticalSection(&client->lock);
    wcscpy(transfer->host, client->host);
    transfer->port = client->port;
    snprintf(transfer->id, sizeof(transfer->id), "%s", file_id);
    snprintf(transfer->token, sizeof(transfer->token), "%s", token);
    thread_handle = _beginthreadex(NULL, 0, upload_transfer_thread, transfer,
                                   0, NULL);
    if (!thread_handle) {
        client_clear_upload(client);
        report_transfer(transfer->name, TRUE, 0, L"无法启动上传线程");
        free(transfer);
        return FALSE;
    }
    CloseHandle((HANDLE)thread_handle);
    return TRUE;
}

static unsigned __stdcall client_offer_thread(void *parameter)
{
    RoomClient *client = (RoomClient *)parameter;
    wchar_t path[MAX_PATH];
    uint64_t size = 0;
    char hash[65];
    wchar_t *name = NULL;
    char *name_utf8 = NULL;
    char *encoded = NULL;
    char size_text[32];
    char *message = NULL;

    EnterCriticalSection(&client->lock);
    wcscpy(path, client->upload_path);
    LeaveCriticalSection(&client->lock);
    if (!cr_file_sha256(path, &size, hash) || size == 0) {
        client_clear_upload(client);
        report_transfer(L"文件", TRUE, 0, L"文件为空、无效或超过 10 MB");
        return 0;
    }
    name = cr_path_basename(path);
    EnterCriticalSection(&client->lock);
    client->upload_size = size;
    LeaveCriticalSection(&client->lock);
    name_utf8 = cr_wide_to_utf8(name);
    encoded = cr_percent_encode(name_utf8);
    client_uint64_text(size, size_text);
    if (!name || !name_utf8 || !encoded) {
        free(message);
        free(encoded);
        free(name_utf8);
        free(name);
        client_clear_upload(client);
        report_transfer(L"文件", TRUE, 0, L"内存不足");
        return 0;
    }
    message = (char *)malloc(strlen(encoded) + 128);
    if (!message) {
        free(encoded);
        free(name_utf8);
        free(name);
        client_clear_upload(client);
        report_transfer(L"文件", TRUE, 0, L"内存不足");
        return 0;
    }
    sprintf(message, "&fileoffer=%s|%s|%s", encoded, size_text, hash);
    report_transfer(name, TRUE, 0, L"等待服务器分配上传通道");
    if (!client_send_raw(client, message)) {
        client_clear_upload(client);
        report_transfer(name, TRUE, 0, L"服务器连接不可用");
    }
    free(message);
    free(encoded);
    free(name_utf8);
    free(name);
    return 0;
}

static BOOL parse_file_metadata(const char *payload, wchar_t **id,
                                wchar_t **display, uint64_t *size_out,
                                wchar_t **hash_out)
{
    const char *parts[5];
    char *copy = (char *)malloc(strlen(payload) + 1);
    char *cursor;
    int count = 0;
    wchar_t *name;
    wchar_t *sender;
    wchar_t *wide_size;
    wchar_t *wide_id;
    wchar_t *wide_hash;
    uint64_t size;

    if (!copy) {
        return FALSE;
    }
    strcpy(copy, payload);
    cursor = copy;
    while (count < 5) {
        parts[count++] = cursor;
        cursor = strchr(cursor, '|');
        if (!cursor) {
            break;
        }
        *cursor++ = '\0';
    }
    if (count < 5) {
        free(copy);
        return FALSE;
    }
    name = cr_percent_decode(parts[1]);
    sender = cr_percent_decode(parts[3]);
    size = _strtoui64(parts[2], NULL, 10);
    wide_id = cr_utf8_to_wide(parts[0]);
    wide_hash = cr_utf8_to_wide(parts[4]);
    wide_size = (wchar_t *)calloc(512, sizeof(wchar_t));
    if (!name || !sender || !wide_id || !wide_hash || !wide_size) {
        free(name);
        free(sender);
        free(wide_id);
        free(wide_hash);
        free(wide_size);
        free(copy);
        return FALSE;
    }
    client_file_display(name, size, sender, wide_size, 512);
    *id = wide_id;
    *display = wide_size;
    *size_out = size;
    *hash_out = wide_hash;
    free(name);
    free(sender);
    free(copy);
    return TRUE;
}

static BOOL client_process_message(RoomClient *client, const char *message)
{
    if (!strncmp(message, "&nameerr=", 9)) {
        wchar_t *reason = cr_utf8_to_wide(message + 9);
        app_post_name_error(reason ? reason : L"昵称被拒绝");
        free(reason);
        return TRUE;
    }
    if (!strncmp(message, "&count=", 7)) {
        app_post_count((unsigned)strtoul(message + 7, NULL, 10));
        return TRUE;
    }
    if (!strncmp(message, "&roominfo=file=", 15)) {
        BOOL files = message[15] == '1';
        app_post_event(EV_ROOM_INFO, NULL, NULL, files ? 1 : 0);
        if (files) {
            client_send_raw(client, "&cap=file1");
        }
        return TRUE;
    }
    if (!strncmp(message, "&coly=", 6)) {
        wchar_t *notice = cr_utf8_to_wide(message + 6);
        if (notice) {
            app_post_chat(notice);
            free(notice);
        }
        return TRUE;
    }
    if (!strncmp(message, "&file=", 6)) {
        wchar_t *id = NULL;
        wchar_t *display = NULL;
        uint64_t size = 0;
        wchar_t *hash = NULL;
        if (parse_file_metadata(message + 6, &id, &display, &size, &hash)) {
            app_post_file(id, display, size, hash);
        }
        free(id);
        free(display);
        free(hash);
        return TRUE;
    }
    if (!strncmp(message, "&filedel=", 9)) {
        wchar_t *id = cr_utf8_to_wide(message + 9);
        if (id) {
            app_post_file_remove(id);
            free(id);
        }
        return TRUE;
    }
    if (!strncmp(message, "&fileok=", 8)) {
        const char *separator = strchr(message + 8, '|');
        if (separator) {
            char id[32];
            char token[64];
            size_t id_length = (size_t)(separator - (message + 8));
            if (id_length < sizeof(id) &&
                strlen(separator + 1) < sizeof(token)) {
                memcpy(id, message + 8, id_length);
                id[id_length] = '\0';
                strcpy(token, separator + 1);
                client_start_upload_transfer(client, id, token);
            }
        }
        return TRUE;
    }
    if (!strncmp(message, "&fileupok=", 10)) {
        wchar_t *name = cr_path_basename(client->upload_path);
        client_clear_upload(client);
        report_transfer(name ? name : L"文件", TRUE, 100, L"上传完成");
        free(name);
        return TRUE;
    }
    if (!strncmp(message, "&fileno=", 8)) {
        wchar_t *reason = cr_utf8_to_wide(message + 8);
        client_clear_upload(client);
        report_transfer(L"文件",
                        InterlockedCompareExchange(&g_transfer_upload, 0, 0) != 0,
                        (unsigned)InterlockedCompareExchange(&g_transfer_percent, 0, 0),
                        reason ? reason : L"服务器拒绝");
        free(reason);
        return TRUE;
    }
    if (!strncmp(message, "&roomclosed=", 12)) {
        app_post_disconnected(L"房主已关闭聊天室");
        InterlockedExchange(&client->running, 0);
        return FALSE;
    }
    if (!strncmp(message, "&ping=", 6)) {
        char reply[64];
        _snprintf(reply, sizeof(reply), "&pong=%s", message + 6);
        reply[sizeof(reply) - 1] = '\0';
        client_send_raw(client, reply);
        return TRUE;
    }
    if (message[0] == '&') {
        return TRUE;
    }
    {
        wchar_t *line = cr_utf8_to_wide(message);
        if (line) {
            app_post_chat(line);
            free(line);
        }
    }
    return TRUE;
}

static unsigned __stdcall client_reader_thread(void *parameter)
{
    RoomClient *client = (RoomClient *)parameter;
    FrameReader reader;
    char message[CR_MAX_MESSAGE_BYTES + 1];
    cr_reader_init(&reader);
    while (InterlockedCompareExchange(&client->running, 0, 0)) {
        int got = recv(client->socket_handle,
                       (char *)reader.data + reader.length,
                       (int)(sizeof(reader.data) - reader.length), 0);
        int popped;
        if (got <= 0) {
            if (InterlockedCompareExchange(&client->running, 0, 0)) {
                InterlockedExchange(&client->running, 0);
                app_post_disconnected(
                    WSAGetLastError() == WSAETIMEDOUT
                        ? L"连接超时，已离开聊天室"
                        : L"与房间的连接已断开");
            }
            break;
        }
        reader.length += (size_t)got;
        while (InterlockedCompareExchange(&client->running, 0, 0)) {
            popped = cr_reader_pop(&reader, message, sizeof(message));
            if (popped == 0) {
                break;
            }
            if (popped < 0 ||
                !client_process_message(client, message)) {
                break;
            }
        }
    }
    return 0;
}

static unsigned __stdcall client_heartbeat_thread(void *parameter)
{
    RoomClient *client = (RoomClient *)parameter;
    unsigned counter = 0;
    while (InterlockedCompareExchange(&client->running, 0, 0)) {
        int wait;
        char ping[64];
        for (wait = 0; wait < 70 &&
                       InterlockedCompareExchange(&client->running, 0, 0);
             wait++) {
            Sleep(100);
        }
        if (!InterlockedCompareExchange(&client->running, 0, 0)) {
            break;
        }
        _snprintf(ping, sizeof(ping), "&ping=%lu",
                  (unsigned long)cr_now_tick() ^ counter++);
        ping[sizeof(ping) - 1] = '\0';
        if (!client_send_raw(client, ping)) {
            break;
        }
    }
    return 0;
}

RoomClient *client_connect(const wchar_t *host, unsigned short port,
                           const wchar_t *nickname)
{
    RoomClient *client;
    SOCKET socket_handle;
    DWORD recv_timeout = 45000;
    int enabled = 1;
    wchar_t *clean;
    char *name_utf8;
    char *message;
    uintptr_t threads[2];

    clean = cr_sanitize_nickname(nickname);
    if (!clean || !clean[0]) {
        free(clean);
        app_post_status(L"请输入 1 到 15 个字符的昵称");
        return NULL;
    }
    socket_handle = cr_connect_ipv4(host, port, 4500);
    if (socket_handle == INVALID_SOCKET) {
        free(clean);
        app_post_status(L"无法连接，请检查 IP、端口和防火墙");
        return NULL;
    }
    setsockopt(socket_handle, SOL_SOCKET, SO_RCVTIMEO,
               (const char *)&recv_timeout, sizeof(recv_timeout));
    setsockopt(socket_handle, IPPROTO_TCP, TCP_NODELAY, (const char *)&enabled,
               sizeof(enabled));
    client = (RoomClient *)calloc(1, sizeof(*client));
    if (!client) {
        closesocket(socket_handle);
        free(clean);
        app_post_status(L"内存不足");
        return NULL;
    }
    InitializeCriticalSection(&client->lock);
    InitializeCriticalSection(&client->send_lock);
    client->socket_handle = socket_handle;
    client->running = 1;
    client->port = port;
    wcsncpy(client->host, host, 255);
    client->host[255] = L'\0';
    wcscpy(client->nickname, clean);
    threads[0] = _beginthreadex(NULL, 0, client_reader_thread, client, 0,
                                NULL);
    threads[1] = _beginthreadex(NULL, 0, client_heartbeat_thread, client, 0,
                                NULL);
    if (!threads[0] || !threads[1]) {
        InterlockedExchange(&client->running, 0);
        shutdown(socket_handle, SD_BOTH);
        closesocket(socket_handle);
        if (threads[0]) {
            WaitForSingleObject((HANDLE)threads[0], 1000);
            CloseHandle((HANDLE)threads[0]);
        }
        if (threads[1]) {
            WaitForSingleObject((HANDLE)threads[1], 1000);
            CloseHandle((HANDLE)threads[1]);
        }
        DeleteCriticalSection(&client->send_lock);
        DeleteCriticalSection(&client->lock);
        free(client);
        free(clean);
        app_post_status(L"无法启动网络线程");
        return NULL;
    }
    client->reader_thread = (HANDLE)threads[0];
    client->heartbeat_thread = (HANDLE)threads[1];
    name_utf8 = cr_wide_to_utf8(clean);
    free(clean);
    if (!name_utf8) {
        client_stop(client);
        return NULL;
    }
    message = (char *)malloc(strlen(name_utf8) + 8);
    if (!message) {
        free(name_utf8);
        client_stop(client);
        return NULL;
    }
    sprintf(message, "&name=%s", name_utf8);
    free(name_utf8);
    if (!client_send_raw(client, message)) {
        free(message);
        client_stop(client);
        return NULL;
    }
    free(message);
    return client;
}

BOOL client_register_name(RoomClient *client, const wchar_t *nickname)
{
    wchar_t *clean;
    char *utf8;
    char *message;
    BOOL result;
    if (!client || !nickname) {
        return FALSE;
    }
    clean = cr_sanitize_nickname(nickname);
    if (!clean || !clean[0]) {
        free(clean);
        return FALSE;
    }
    utf8 = cr_wide_to_utf8(clean);
    if (!utf8) {
        free(clean);
        return FALSE;
    }
    message = (char *)malloc(strlen(utf8) + 8);
    if (!message) {
        free(utf8);
        free(clean);
        return FALSE;
    }
    sprintf(message, "&name=%s", utf8);
    result = client_send_raw(client, message);
    if (result) {
        wcscpy(client->nickname, clean);
    }
    free(message);
    free(utf8);
    free(clean);
    return result;
}

void client_stop(RoomClient *client)
{
    if (!client) {
        return;
    }
    InterlockedExchange(&client->running, 0);
    shutdown(client->socket_handle, SD_BOTH);
    closesocket(client->socket_handle);
    client->socket_handle = INVALID_SOCKET;
    if (client->reader_thread) {
        WaitForSingleObject(client->reader_thread, 3000);
        CloseHandle(client->reader_thread);
        client->reader_thread = NULL;
    }
    if (client->heartbeat_thread) {
        WaitForSingleObject(client->heartbeat_thread, 3000);
        CloseHandle(client->heartbeat_thread);
        client->heartbeat_thread = NULL;
    }
}

BOOL client_send_chat(RoomClient *client, const wchar_t *text)
{
    char *utf8;
    BOOL result;
    if (!client || !text || !text[0]) {
        return FALSE;
    }
    utf8 = cr_wide_to_utf8(text);
    if (!utf8) {
        return FALSE;
    }
    result = strlen(utf8) <= CR_MAX_MESSAGE_BYTES &&
             client_send_raw(client, utf8);
    free(utf8);
    return result;
}

BOOL client_upload_file(RoomClient *client, const wchar_t *path)
{
    uintptr_t thread_handle;
    if (!client || !path || !path[0]) {
        return FALSE;
    }
    EnterCriticalSection(&client->lock);
    if (client->upload_offered || client->upload_in_progress) {
        LeaveCriticalSection(&client->lock);
        app_post_status(L"请等待当前文件上传结束");
        return FALSE;
    }
    client->upload_offered = TRUE;
    wcsncpy(client->upload_path, path, MAX_PATH - 1);
    client->upload_path[MAX_PATH - 1] = L'\0';
    LeaveCriticalSection(&client->lock);
    thread_handle = _beginthreadex(NULL, 0, client_offer_thread, client, 0,
                                   NULL);
    if (!thread_handle) {
        client_clear_upload(client);
        app_post_status(L"无法启动文件上传");
        return FALSE;
    }
    CloseHandle((HANDLE)thread_handle);
    return TRUE;
}

static unsigned __stdcall download_transfer_thread(void *parameter)
{
    DownloadTransfer *transfer = (DownloadTransfer *)parameter;
    SOCKET socket_handle = cr_connect_ipv4(transfer->host, transfer->port, 5000);
    char *id_utf8 = cr_wide_to_utf8(transfer->id);
    char *handshake = NULL;
    wchar_t part_path[MAX_PATH + 8];
    FILE *file = NULL;
    uint64_t received = 0;
    BOOL okay = TRUE;
    char actual_hash[65];

    if (socket_handle == INVALID_SOCKET || !id_utf8) {
        report_transfer(transfer->name, FALSE, 0, L"无法连接文件传输端口");
        goto cleanup;
    }
    handshake = (char *)malloc(strlen(id_utf8) + 8);
    if (!handshake) {
        report_transfer(transfer->name, FALSE, 0, L"内存不足");
        goto cleanup;
    }
    sprintf(handshake, "&down=%s", id_utf8);
    if (!cr_send_text(socket_handle, handshake, FALSE, NULL)) {
        report_transfer(transfer->name, FALSE, 0, L"无法发送请求");
        goto cleanup;
    }
    _snwprintf(part_path, MAX_PATH + 8, L"%ls.part", transfer->save_path);
    part_path[MAX_PATH + 7] = L'\0';
    file = _wfopen(part_path, L"wb");
    if (!file) {
        report_transfer(transfer->name, FALSE, 0, L"无法创建保存文件");
        goto cleanup;
    }
    while (received < transfer->expected_size) {
        unsigned char buffer[65536];
        size_t want = sizeof(buffer);
        int got;
        if ((uint64_t)want > transfer->expected_size - received) {
            want = (size_t)(transfer->expected_size - received);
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
        report_transfer(transfer->name, FALSE,
                        (unsigned)(received * 100 /
                                   (transfer->expected_size
                                        ? transfer->expected_size
                                        : 1)),
                        L"正在下载");
    }
    fclose(file);
    file = NULL;
    if (!okay || received != transfer->expected_size ||
        !cr_sha256_file_to(part_path, NULL, actual_hash)) {
        DeleteFileW(part_path);
        report_transfer(transfer->name, FALSE, 0, L"文件不完整");
        goto cleanup;
    }
    if (transfer->hash[0]) {
        char *expected = cr_wide_to_utf8(transfer->hash);
        okay = expected && !_stricmp(expected, actual_hash);
        free(expected);
        if (!okay) {
            DeleteFileW(part_path);
            report_transfer(transfer->name, FALSE, 0,
                            L"SHA-256 校验不一致");
            goto cleanup;
        }
    }
    if (!MoveFileExW(part_path, transfer->save_path,
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(part_path);
        report_transfer(transfer->name, FALSE, 0, L"无法写入目标路径");
        goto cleanup;
    }
    report_transfer(transfer->name, FALSE, 100, L"下载完成");

cleanup:
    if (file) {
        fclose(file);
    }
    if (socket_handle != INVALID_SOCKET) {
        closesocket(socket_handle);
    }
    free(handshake);
    free(id_utf8);
    free(transfer);
    return 0;
}

void client_download_file(RoomClient *client, const wchar_t *id,
                          const wchar_t *save_path, uint64_t expected_size,
                          const wchar_t *expected_hash)
{
    DownloadTransfer *transfer;
    uintptr_t thread_handle;
    if (!client || !id || !save_path) {
        return;
    }
    transfer = (DownloadTransfer *)calloc(1, sizeof(*transfer));
    if (!transfer) {
        report_transfer(L"文件", FALSE, 0, L"内存不足");
        return;
    }
    wcscpy(transfer->host, client->host);
    transfer->port = client->port;
    wcsncpy(transfer->id, id, 31);
    transfer->id[31] = L'\0';
    wcsncpy(transfer->save_path, save_path, MAX_PATH - 1);
    transfer->save_path[MAX_PATH - 1] = L'\0';
    transfer->expected_size = expected_size;
    wcsncpy(transfer->hash, expected_hash ? expected_hash : L"", 64);
    transfer->hash[64] = L'\0';
    {
        wchar_t *name = cr_path_basename(save_path);
        wcsncpy(transfer->name, name ? name : L"文件", 159);
        transfer->name[159] = L'\0';
        free(name);
    }
    thread_handle = _beginthreadex(NULL, 0, download_transfer_thread, transfer,
                                   0, NULL);
    if (!thread_handle) {
        report_transfer(transfer->name, FALSE, 0, L"无法启动传输线程");
        free(transfer);
        return;
    }
    CloseHandle((HANDLE)thread_handle);
    report_transfer(transfer->name, FALSE, 0, L"正在连接下载通道");
}

void client_transfer_state(unsigned *percent, BOOL *upload)
{
    if (percent) {
        *percent =
            (unsigned)InterlockedCompareExchange(&g_transfer_percent, 0, 0);
    }
    if (upload) {
        *upload =
            InterlockedCompareExchange(&g_transfer_upload, 0, 0) != 0;
    }
}
