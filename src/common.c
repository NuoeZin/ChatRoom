#include "app.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wincrypt.h>

/* ------------------------------------------------------------------------- */
/* Event queue                                                               */
/* ------------------------------------------------------------------------- */

static CRITICAL_SECTION g_event_lock;
static INIT_ONCE g_event_once = INIT_ONCE_STATIC_INIT;
static AppEvent *g_event_head;
static AppEvent *g_event_tail;
static HWND g_event_window;

static BOOL CALLBACK init_event_lock(PINIT_ONCE once, PVOID parameter,
                                     PVOID *context)
{
    (void)once;
    (void)parameter;
    (void)context;
    InitializeCriticalSection(&g_event_lock);
    return TRUE;
}

static wchar_t *dup_wide(const wchar_t *text)
{
    size_t count;
    wchar_t *copy;

    if (!text) {
        return NULL;
    }
    count = wcslen(text) + 1;
    copy = (wchar_t *)malloc(count * sizeof(wchar_t));
    if (copy) {
        memcpy(copy, text, count * sizeof(wchar_t));
    }
    return copy;
}

void app_set_target(HWND window)
{
    InitOnceExecuteOnce(&g_event_once, init_event_lock, NULL, NULL);
    EnterCriticalSection(&g_event_lock);
    g_event_window = window;
    LeaveCriticalSection(&g_event_lock);
}

void app_post_event(int type, const wchar_t *text, const wchar_t *aux,
                    ULONG_PTR value)
{
    AppEvent *event;
    HWND window;

    InitOnceExecuteOnce(&g_event_once, init_event_lock, NULL, NULL);
    event = (AppEvent *)calloc(1, sizeof(*event));
    if (!event) {
        return;
    }
    event->type = type;
    event->text = dup_wide(text);
    event->aux = dup_wide(aux);
    event->value = value;
    if ((text && !event->text) || (aux && !event->aux)) {
        free(event->text);
        free(event->aux);
        free(event);
        return;
    }

    EnterCriticalSection(&g_event_lock);
    if (g_event_tail) {
        g_event_tail->next = event;
    } else {
        g_event_head = event;
    }
    g_event_tail = event;
    window = g_event_window;
    LeaveCriticalSection(&g_event_lock);
    if (window) {
        PostMessageW(window, APP_WM_NETWORK_EVENT, 0, 0);
    }
}

void app_post_status(const wchar_t *text)
{
    app_post_event(EV_STATUS, text, NULL, 0);
}

void app_post_chat(const wchar_t *text)
{
    app_post_event(EV_CHAT, text, NULL, 0);
}

void app_post_count(unsigned count)
{
    app_post_event(EV_COUNT, NULL, NULL, (ULONG_PTR)count);
}

void app_post_file(const wchar_t *id, const wchar_t *display, uint64_t size,
                   const wchar_t *hash)
{
    wchar_t metadata[160];
    _snwprintf(metadata, 160, L"%ls|%I64u|%ls", id ? id : L"", size,
               hash ? hash : L"");
    metadata[159] = L'\0';
    app_post_event(EV_FILE, display, metadata, 0);
}

void app_post_file_remove(const wchar_t *id)
{
    app_post_event(EV_FILE_REMOVE, NULL, id, 0);
}

void app_post_disconnected(const wchar_t *reason)
{
    app_post_event(EV_DISCONNECTED, reason, NULL, 0);
}

void app_post_name_error(const wchar_t *reason)
{
    app_post_event(EV_NAME_ERROR, reason, NULL, 0);
}

void app_post_transfer(const wchar_t *name, BOOL upload, unsigned percent,
                       const wchar_t *status)
{
    if (percent > 100) {
        percent = 100;
    }
    app_post_event(EV_TRANSFER, name, status,
                   (upload ? 0x10000U : 0U) | percent);
}

void app_shutdown_events(void)
{
    AppEvent *event;

    InitOnceExecuteOnce(&g_event_once, init_event_lock, NULL, NULL);
    EnterCriticalSection(&g_event_lock);
    g_event_window = NULL;
    event = g_event_head;
    g_event_head = NULL;
    g_event_tail = NULL;
    LeaveCriticalSection(&g_event_lock);
    while (event) {
        AppEvent *next = event->next;
        free(event->text);
        free(event->aux);
        free(event);
        event = next;
    }
}

AppEvent *app_take_event(void)
{
    AppEvent *event;
    InitOnceExecuteOnce(&g_event_once, init_event_lock, NULL, NULL);
    EnterCriticalSection(&g_event_lock);
    event = g_event_head;
    if (event) {
        g_event_head = event->next;
        if (!g_event_head) {
            g_event_tail = NULL;
        }
        event->next = NULL;
    }
    LeaveCriticalSection(&g_event_lock);
    return event;
}

/* ------------------------------------------------------------------------- */
/* UTF-8, protocol escaping, and paths                                       */
/* ------------------------------------------------------------------------- */

wchar_t *cr_utf8_to_wide(const char *text)
{
    int length;
    wchar_t *result;

    if (!text) {
        text = "";
    }
    length = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    if (length <= 0) {
        return dup_wide(L"");
    }
    result = (wchar_t *)malloc((size_t)length * sizeof(wchar_t));
    if (!result) {
        return NULL;
    }
    if (!MultiByteToWideChar(CP_UTF8, 0, text, -1, result, length)) {
        free(result);
        return NULL;
    }
    return result;
}

char *cr_wide_to_utf8(const wchar_t *text)
{
    int length;
    char *result;

    if (!text) {
        text = L"";
    }
    length = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    if (length <= 0) {
        result = (char *)malloc(1);
        if (result) {
            result[0] = '\0';
        }
        return result;
    }
    result = (char *)malloc((size_t)length);
    if (!result) {
        return NULL;
    }
    if (!WideCharToMultiByte(CP_UTF8, 0, text, -1, result, length,
                             NULL, NULL)) {
        free(result);
        return NULL;
    }
    return result;
}

void cr_trim_wide(wchar_t *text)
{
    wchar_t *start;
    size_t length;

    if (!text) {
        return;
    }
    start = text;
    while (*start && iswspace(*start)) {
        start++;
    }
    if (start != text) {
        memmove(text, start, (wcslen(start) + 1) * sizeof(wchar_t));
    }
    length = wcslen(text);
    while (length && iswspace(text[length - 1])) {
        text[--length] = L'\0';
    }
}

wchar_t *cr_sanitize_nickname(const wchar_t *input)
{
    wchar_t *result;
    size_t source = 0;
    size_t target = 0;

    result = (wchar_t *)malloc((wcslen(input ? input : L"") + 1) *
                               sizeof(wchar_t));
    if (!result) {
        return NULL;
    }
    if (!input) {
        input = L"";
    }
    while (*input && (iswspace(*input) || *input == L'&')) {
        input++;
    }
    while (input[source] && target < 30) {
        wchar_t ch = input[source++];
        if (ch < 32 || ch == 127 || ch == L'|' || ch == L':') {
            continue;
        }
        result[target++] = ch;
    }
    result[target] = L'\0';
    cr_trim_wide(result);
    if (wcslen(result) > 15) {
        wcscpy(result + 12, L"...");
    }
    return result;
}

wchar_t *cr_sanitize_room_name(const wchar_t *input)
{
    wchar_t *result;
    size_t source = 0;
    size_t target = 0;

    result = (wchar_t *)malloc((wcslen(input ? input : L"") + 1) *
                               sizeof(wchar_t));
    if (!result) {
        return NULL;
    }
    if (!input) {
        input = L"";
    }
    while (input[source] && target < 30) {
        wchar_t ch = input[source++];
        if (ch < 32 || ch == 127 || ch == L'|') {
            continue;
        }
        result[target++] = ch;
    }
    result[target] = L'\0';
    cr_trim_wide(result);
    if (!result[0]) {
        wcscpy(result, L"ChatRoom 聊天室");
    }
    return result;
}

wchar_t *cr_path_basename(const wchar_t *path)
{
    const wchar_t *base;
    const wchar_t *cursor;
    size_t length;
    wchar_t *result;

    if (!path) {
        return dup_wide(L"");
    }
    base = path;
    for (cursor = path; *cursor; cursor++) {
        if (*cursor == L'\\' || *cursor == L'/') {
            base = cursor + 1;
        }
    }
    length = wcslen(base);
    result = (wchar_t *)malloc((length + 1) * sizeof(wchar_t));
    if (result) {
        memcpy(result, base, (length + 1) * sizeof(wchar_t));
    }
    return result;
}

static int hex_value(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

wchar_t *cr_percent_decode(const char *encoded)
{
    size_t length;
    char *bytes;
    size_t source;
    size_t target = 0;
    wchar_t *wide;
    wchar_t *safe;
    size_t i;

    if (!encoded) {
        return dup_wide(L"");
    }
    length = strlen(encoded);
    bytes = (char *)malloc(length + 1);
    if (!bytes) {
        return NULL;
    }
    for (source = 0; source < length; source++) {
        if (encoded[source] == '+') {
            bytes[target++] = ' ';
        } else if (encoded[source] == '%' && source + 2 < length) {
            int high = hex_value(encoded[source + 1]);
            int low = hex_value(encoded[source + 2]);
            if (high >= 0 && low >= 0) {
                bytes[target++] = (char)((high << 4) | low);
                source += 2;
            } else {
                bytes[target++] = encoded[source];
            }
        } else {
            bytes[target++] = encoded[source];
        }
    }
    bytes[target] = '\0';
    wide = cr_utf8_to_wide(bytes);
    free(bytes);
    if (!wide) {
        return NULL;
    }
    for (i = 0; wide[i]; i++) {
        if (wide[i] < 32 || wide[i] == 127 || wide[i] == L'/' ||
            wide[i] == L'\\' || wide[i] == L'|' || wide[i] == L':') {
            wide[i] = L'_';
        }
    }
    cr_trim_wide(wide);
    safe = cr_path_basename(wide);
    free(wide);
    return safe;
}

char *cr_percent_encode(const char *utf8)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t input_length;
    size_t output_length = 0;
    size_t i;
    char *output;
    char *cursor;

    if (!utf8) {
        utf8 = "";
    }
    input_length = strlen(utf8);
    for (i = 0; i < input_length; i++) {
        unsigned char ch = (unsigned char)utf8[i];
        if (isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            output_length++;
        } else {
            output_length += 3;
        }
    }
    output = (char *)malloc(output_length + 1);
    if (!output) {
        return NULL;
    }
    cursor = output;
    for (i = 0; i < input_length; i++) {
        unsigned char ch = (unsigned char)utf8[i];
        if (isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            *cursor++ = (char)ch;
        } else {
            *cursor++ = '%';
            *cursor++ = hex[ch >> 4];
            *cursor++ = hex[ch & 15];
        }
    }
    *cursor = '\0';
    return output;
}

/* ------------------------------------------------------------------------- */
/* SHA-256                                                                   */
/* ------------------------------------------------------------------------- */

typedef struct Sha256 {
    uint32_t state[8];
    uint64_t bits;
    unsigned char block[64];
    size_t block_length;
} Sha256;

static uint32_t rotate_right(uint32_t value, unsigned count)
{
    return (value >> count) | (value << (32 - count));
}

static void sha_transform(Sha256 *ctx, const unsigned char block[64])
{
    static const uint32_t k[64] = {
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
        0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
        0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
        0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
        0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
        0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
        0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
        0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
        0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
        0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
        0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
        0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
        0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
        0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
        0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
        0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
    };
    uint32_t w[64];
    uint32_t a, b, c, d, e, f, g, h;
    unsigned i;

    for (i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) |
               ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) |
               (uint32_t)block[i * 4 + 3];
    }
    for (i = 16; i < 64; i++) {
        uint32_t s0 = rotate_right(w[i - 15], 7) ^
                      rotate_right(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotate_right(w[i - 2], 17) ^
                      rotate_right(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = ctx->state[0];
    b = ctx->state[1];
    c = ctx->state[2];
    d = ctx->state[3];
    e = ctx->state[4];
    f = ctx->state[5];
    g = ctx->state[6];
    h = ctx->state[7];
    for (i = 0; i < 64; i++) {
        uint32_t s1 = rotate_right(e, 6) ^ rotate_right(e, 11) ^
                      rotate_right(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + s1 + ch + k[i] + w[i];
        uint32_t s0 = rotate_right(a, 2) ^ rotate_right(a, 13) ^
                      rotate_right(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = s0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

static void sha_init(Sha256 *ctx)
{
    static const uint32_t initial[8] = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    };
    memcpy(ctx->state, initial, sizeof(initial));
    ctx->bits = 0;
    ctx->block_length = 0;
}

static void sha_update(Sha256 *ctx, const void *data, size_t length)
{
    const unsigned char *bytes = (const unsigned char *)data;
    ctx->bits += (uint64_t)length * 8;
    while (length) {
        size_t room = sizeof(ctx->block) - ctx->block_length;
        size_t take = length < room ? length : room;
        memcpy(ctx->block + ctx->block_length, bytes, take);
        ctx->block_length += take;
        bytes += take;
        length -= take;
        if (ctx->block_length == sizeof(ctx->block)) {
            sha_transform(ctx, ctx->block);
            ctx->block_length = 0;
        }
    }
}

static void sha_final(Sha256 *ctx, char hex[65])
{
    static const char digits[] = "0123456789abcdef";
    uint64_t bits = ctx->bits;
    size_t i;
    unsigned j;

    ctx->block[ctx->block_length++] = 0x80;
    if (ctx->block_length > 56) {
        while (ctx->block_length < 64) {
            ctx->block[ctx->block_length++] = 0;
        }
        sha_transform(ctx, ctx->block);
        ctx->block_length = 0;
    }
    while (ctx->block_length < 56) {
        ctx->block[ctx->block_length++] = 0;
    }
    for (i = 0; i < 8; i++) {
        ctx->block[56 + i] = (unsigned char)(bits >> (56 - i * 8));
    }
    sha_transform(ctx, ctx->block);
    for (i = 0; i < 8; i++) {
        for (j = 0; j < 4; j++) {
            unsigned char byte =
                (unsigned char)(ctx->state[i] >> (24 - j * 8));
            hex[(i * 4 + j) * 2] = digits[byte >> 4];
            hex[(i * 4 + j) * 2 + 1] = digits[byte & 15];
        }
    }
    hex[64] = '\0';
}

BOOL cr_file_sha256(const wchar_t *path, uint64_t *size, char digest_hex[65])
{
    FILE *file;
    Sha256 sha;
    unsigned char buffer[65536];
    size_t read_count;
    uint64_t total = 0;

    file = _wfopen(path, L"rb");
    if (!file) {
        return FALSE;
    }
    sha_init(&sha);
    while ((read_count = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        sha_update(&sha, buffer, read_count);
        total += read_count;
        if (total > CR_MAX_FILE_BYTES) {
            fclose(file);
            return FALSE;
        }
    }
    if (ferror(file)) {
        fclose(file);
        return FALSE;
    }
    fclose(file);
    sha_final(&sha, digest_hex);
    if (size) {
        *size = total;
    }
    return TRUE;
}

BOOL cr_sha256_file_to(const wchar_t *path, uint64_t *size, char hex[65])
{
    return cr_file_sha256(path, size, hex);
}

/* ------------------------------------------------------------------------- */
/* Sockets, framing, and random tokens                                       */
/* ------------------------------------------------------------------------- */

BOOL cr_send_all(SOCKET socket, const void *data, size_t length)
{
    const char *cursor = (const char *)data;
    while (length) {
        int part = length > 65536 ? 65536 : (int)length;
        int sent = send(socket, cursor, part, 0);
        if (sent <= 0) {
            return FALSE;
        }
        cursor += sent;
        length -= (size_t)sent;
    }
    return TRUE;
}

BOOL cr_send_text(SOCKET socket, const char *utf8, BOOL fixed_frame,
                  CRITICAL_SECTION *send_lock)
{
    unsigned char *frame;
    size_t text_length = strlen(utf8);
    size_t frame_length;
    BOOL result;

    if (text_length > CR_FRAME_SIZE - 1) {
        text_length = CR_FRAME_SIZE - 1;
    }
    frame_length = fixed_frame ? CR_FRAME_SIZE : text_length + 1;
    frame = (unsigned char *)calloc(1, frame_length);
    if (!frame) {
        return FALSE;
    }
    memcpy(frame, utf8, text_length);
    if (send_lock) {
        EnterCriticalSection(send_lock);
    }
    result = cr_send_all(socket, frame, frame_length);
    if (send_lock) {
        LeaveCriticalSection(send_lock);
    }
    free(frame);
    return result;
}

SOCKET cr_connect_ipv4(const wchar_t *host, unsigned short port,
                       DWORD timeout_ms)
{
    char *host_utf8 = cr_wide_to_utf8(host);
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    struct addrinfo *item;
    SOCKET socket_handle = INVALID_SOCKET;
    char port_text[16];

    if (!host_utf8) {
        return INVALID_SOCKET;
    }
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    _snprintf(port_text, sizeof(port_text), "%u", (unsigned)port);
    port_text[sizeof(port_text) - 1] = '\0';
    if (getaddrinfo(host_utf8, port_text, &hints, &addresses) != 0) {
        free(host_utf8);
        return INVALID_SOCKET;
    }
    free(host_utf8);

    for (item = addresses; item; item = item->ai_next) {
        SOCKET candidate = socket(item->ai_family, item->ai_socktype,
                                  item->ai_protocol);
        u_long nonblocking = 1;
        int error;
        int error_length = sizeof(error);
        fd_set write_set;
        fd_set except_set;
        struct timeval timeout;

        if (candidate == INVALID_SOCKET) {
            continue;
        }
        ioctlsocket(candidate, FIONBIO, &nonblocking);
        error = connect(candidate, item->ai_addr, (int)item->ai_addrlen);
        if (error == 0) {
            nonblocking = 0;
            ioctlsocket(candidate, FIONBIO, &nonblocking);
            socket_handle = candidate;
            break;
        }
        if (WSAGetLastError() != WSAEWOULDBLOCK) {
            closesocket(candidate);
            continue;
        }
        FD_ZERO(&write_set);
        FD_ZERO(&except_set);
        FD_SET(candidate, &write_set);
        FD_SET(candidate, &except_set);
        timeout.tv_sec = (long)(timeout_ms / 1000);
        timeout.tv_usec = (long)((timeout_ms % 1000) * 1000);
        error = select(0, NULL, &write_set, &except_set, &timeout);
        if (error > 0 && FD_ISSET(candidate, &write_set) &&
            getsockopt(candidate, SOL_SOCKET, SO_ERROR, (char *)&error,
                       &error_length) == 0 && error == 0) {
            nonblocking = 0;
            ioctlsocket(candidate, FIONBIO, &nonblocking);
            socket_handle = candidate;
            break;
        }
        closesocket(candidate);
    }
    freeaddrinfo(addresses);
    return socket_handle;
}

DWORD cr_now_tick(void)
{
    return GetTickCount();
}

void cr_make_token(char *output, size_t output_size, size_t chars)
{
    static const char alphabet[] =
        "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    HCRYPTPROV provider = 0;
    unsigned char bytes[128];
    size_t i;

    if (!output_size) {
        return;
    }
    if (chars >= output_size) {
        chars = output_size - 1;
    }
    if (chars > sizeof(bytes)) {
        chars = sizeof(bytes);
    }
    if (!CryptAcquireContextA(&provider, NULL, NULL, PROV_RSA_FULL,
                              CRYPT_VERIFYCONTEXT) ||
        !CryptGenRandom(provider, (DWORD)chars, bytes)) {
        DWORD seed = GetTickCount() ^ (DWORD)(ULONG_PTR)output ^
                     (DWORD)GetCurrentThreadId();
        for (i = 0; i < chars; i++) {
            seed = seed * 1664525U + 1013904223U;
            bytes[i] = (unsigned char)(seed >> 24);
        }
    }
    if (provider) {
        CryptReleaseContext(provider, 0);
    }
    for (i = 0; i < chars; i++) {
        output[i] = alphabet[bytes[i] % (sizeof(alphabet) - 1)];
    }
    output[chars] = '\0';
}

void cr_clear_room_cache(void)
{
    wchar_t temp_root[MAX_PATH];
    wchar_t directory[MAX_PATH];
    wchar_t pattern[MAX_PATH];
    WIN32_FIND_DATAW entry;
    HANDLE search;

    if (!GetTempPathW(MAX_PATH, temp_root) ||
        _snwprintf(directory, MAX_PATH, L"%lsChatRoom-x86-%lu",
                   temp_root, (unsigned long)GetCurrentProcessId()) >=
            MAX_PATH) {
        return;
    }
    _snwprintf(pattern, MAX_PATH, L"%ls\\*", directory);
    pattern[MAX_PATH - 1] = L'\0';
    search = FindFirstFileW(pattern, &entry);
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if (!(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                wchar_t full_path[MAX_PATH];
                _snwprintf(full_path, MAX_PATH, L"%ls\\%ls", directory,
                           entry.cFileName);
                full_path[MAX_PATH - 1] = L'\0';
                DeleteFileW(full_path);
            }
        } while (FindNextFileW(search, &entry));
        FindClose(search);
    }
    RemoveDirectoryW(directory);
}

void cr_reader_init(FrameReader *reader)
{
    reader->length = 0;
}

BOOL cr_reader_append(FrameReader *reader, const void *data, size_t length)
{
    if (length > sizeof(reader->data) - reader->length) {
        return FALSE;
    }
    memcpy(reader->data + reader->length, data, length);
    reader->length += length;
    return TRUE;
}

void cr_reader_consume(FrameReader *reader, size_t count)
{
    if (count >= reader->length) {
        reader->length = 0;
        return;
    }
    memmove(reader->data, reader->data + count, reader->length - count);
    reader->length -= count;
}

int cr_reader_pop(FrameReader *reader, char *output, size_t output_size)
{
    unsigned char *end;
    size_t payload_length;
    size_t consumed;
    size_t i;

    while (reader->length && reader->data[0] == 0) {
        cr_reader_consume(reader, 1);
    }
    if (!reader->length) {
        return 0;
    }
    end = (unsigned char *)memchr(reader->data, 0, reader->length);
    if (!end) {
        if (reader->length > CR_MAX_BUFFER_BYTES) {
            return -1;
        }
        return 0;
    }
    payload_length = (size_t)(end - reader->data);
    if (payload_length > CR_MAX_MESSAGE_BYTES ||
        payload_length + 1 > output_size) {
        return -1;
    }
    for (i = 0; i < payload_length; i++) {
        if (reader->data[i] == '\r' || reader->data[i] == '\n') {
            return -1;
        }
        output[i] = (char)reader->data[i];
    }
    output[payload_length] = '\0';
    consumed = payload_length + 1;
    while (consumed < reader->length && reader->data[consumed] == 0) {
        consumed++;
    }
    cr_reader_consume(reader, consumed);
    if (!payload_length) {
        return cr_reader_pop(reader, output, output_size);
    }
    return 1;
}

int cr_reader_pop_exact(FrameReader *reader, char *output, size_t output_size)
{
    unsigned char *end;
    size_t payload_length;
    size_t i;

    if (!reader->length) {
        return 0;
    }
    end = (unsigned char *)memchr(reader->data, 0, reader->length);
    if (!end) {
        if (reader->length > CR_MAX_BUFFER_BYTES) {
            return -1;
        }
        return 0;
    }
    payload_length = (size_t)(end - reader->data);
    if (payload_length > CR_MAX_MESSAGE_BYTES ||
        payload_length + 1 > output_size) {
        return -1;
    }
    for (i = 0; i < payload_length; i++) {
        if (reader->data[i] == '\r' || reader->data[i] == '\n') {
            return -1;
        }
        output[i] = (char)reader->data[i];
    }
    output[payload_length] = '\0';
    cr_reader_consume(reader, payload_length + 1);
    return 1;
}
