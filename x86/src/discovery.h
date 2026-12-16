#ifndef CHATROOM_DISCOVERY_H
#define CHATROOM_DISCOVERY_H

#include "app.h"

#define DISCOVERY_MAX_ROOMS 64

typedef struct DiscoveryRoom {
    wchar_t name[160];
    wchar_t address[64];
    unsigned short port;
    unsigned players;
    BOOL files_enabled;
    DWORD last_seen;
} DiscoveryRoom;

typedef struct RoomDiscovery RoomDiscovery;

RoomDiscovery *discovery_start(void);
void discovery_stop(RoomDiscovery *discovery);
int discovery_snapshot(RoomDiscovery *discovery, DiscoveryRoom *output,
                       int maximum);

#endif
