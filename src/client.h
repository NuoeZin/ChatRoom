#ifndef CHATROOM_CLIENT_H
#define CHATROOM_CLIENT_H

#include "app.h"

typedef struct RoomClient RoomClient;

RoomClient *client_connect(const wchar_t *host, unsigned short port,
                           const wchar_t *nickname);
BOOL client_register_name(RoomClient *client, const wchar_t *nickname);
void client_stop(RoomClient *client);
BOOL client_send_chat(RoomClient *client, const wchar_t *text);
BOOL client_upload_file(RoomClient *client, const wchar_t *path);
void client_download_file(RoomClient *client, const wchar_t *id,
                          const wchar_t *save_path, uint64_t expected_size,
                          const wchar_t *expected_hash);
void client_transfer_state(unsigned *percent, BOOL *upload);

#endif
