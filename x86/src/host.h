#ifndef CHATROOM_HOST_H
#define CHATROOM_HOST_H

#include "app.h"

typedef struct RoomHost RoomHost;

typedef struct HostMember {
    wchar_t name[64];
    wchar_t address[64];
} HostMember;

RoomHost *host_start(const wchar_t *room_name, unsigned short port,
                     BOOL files_enabled,
                     wchar_t *error_text, size_t error_count);
void host_stop(RoomHost *host);
void host_snapshot(RoomHost *host, wchar_t room_name[160],
                   wchar_t room_id[32], int *online, BOOL *files_enabled,
                   unsigned long long *uptime_ms);
int host_member_snapshot(RoomHost *host, HostMember *members, int maximum);

#endif
