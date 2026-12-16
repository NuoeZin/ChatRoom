#ifndef CHATROOM_APP_H
#define CHATROOM_APP_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stddef.h>
#include <stdint.h>

#ifndef APP_WM_NETWORK_EVENT
#define APP_WM_NETWORK_EVENT (WM_APP + 23)
#endif

#define CR_PROTOCOL_PORT 6510
#define CR_DISCOVERY_PORT 6511
#define CR_FRAME_SIZE 10000
#define CR_MAX_MESSAGE_BYTES 2000
#define CR_MAX_BUFFER_BYTES 20000
#define CR_MAX_FILE_BYTES (10ULL * 1024ULL * 1024ULL)

enum AppEventType {
    EV_STATUS = 1,
    EV_CHAT,
    EV_COUNT,
    EV_ROOM_INFO,
    EV_FILE,
    EV_FILE_REMOVE,
    EV_DISCONNECTED,
    EV_NAME_ERROR,
    EV_TRANSFER
};

typedef struct AppEvent {
    struct AppEvent *next;
    int type;
    wchar_t *text;
    wchar_t *aux;
    ULONG_PTR value;
} AppEvent;

void app_set_target(HWND window);
void app_post_event(int type, const wchar_t *text, const wchar_t *aux,
                    ULONG_PTR value);
void app_post_status(const wchar_t *text);
void app_post_chat(const wchar_t *text);
void app_post_count(unsigned count);
void app_post_file(const wchar_t *id, const wchar_t *display, uint64_t size,
                   const wchar_t *hash);
void app_post_file_remove(const wchar_t *id);
void app_post_disconnected(const wchar_t *reason);
void app_post_name_error(const wchar_t *reason);
void app_post_transfer(const wchar_t *name, BOOL upload, unsigned percent,
                       const wchar_t *status);
void app_shutdown_events(void);
AppEvent *app_take_event(void);

wchar_t *cr_utf8_to_wide(const char *text);
char *cr_wide_to_utf8(const wchar_t *text);
void cr_trim_wide(wchar_t *text);
wchar_t *cr_sanitize_nickname(const wchar_t *input);
wchar_t *cr_sanitize_room_name(const wchar_t *input);
wchar_t *cr_path_basename(const wchar_t *path);
wchar_t *cr_percent_decode(const char *encoded);
char *cr_percent_encode(const char *utf8);

BOOL cr_file_sha256(const wchar_t *path, uint64_t *size, char digest_hex[65]);
BOOL cr_sha256_file_to(const wchar_t *path, uint64_t *size, char hex[65]);

BOOL cr_send_all(SOCKET socket, const void *data, size_t length);
BOOL cr_send_text(SOCKET socket, const char *utf8, BOOL fixed_frame,
                  CRITICAL_SECTION *send_lock);
SOCKET cr_connect_ipv4(const wchar_t *host, unsigned short port,
                       DWORD timeout_ms);
DWORD cr_now_tick(void);
void cr_make_token(char *output, size_t output_size, size_t chars);
void cr_clear_room_cache(void);

#define CR_FRAME_BUFFER 24576

typedef struct FrameReader {
    unsigned char data[CR_FRAME_BUFFER];
    size_t length;
} FrameReader;

void cr_reader_init(FrameReader *reader);
BOOL cr_reader_append(FrameReader *reader, const void *data, size_t length);
/* Returns 1 for a message, 0 when more bytes are needed, and -1 on overflow. */
int cr_reader_pop(FrameReader *reader, char *output, size_t output_size);
/* Like cr_reader_pop, but leaves every byte after the first NUL untouched. */
int cr_reader_pop_exact(FrameReader *reader, char *output, size_t output_size);
void cr_reader_consume(FrameReader *reader, size_t count);

#endif
