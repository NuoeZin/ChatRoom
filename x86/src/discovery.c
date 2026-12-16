#include "discovery.h"

#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct DiscoveryEntry {
    DiscoveryRoom room;
    BOOL used;
} DiscoveryEntry;

struct RoomDiscovery {
    CRITICAL_SECTION lock;
    SOCKET socket_handle;
    volatile LONG running;
    HANDLE thread;
    DiscoveryEntry entries[DISCOVERY_MAX_ROOMS];
};

static void discovery_expire_locked(RoomDiscovery *discovery, DWORD now)
{
    int i;
    for (i = 0; i < DISCOVERY_MAX_ROOMS; i++) {
        if (discovery->entries[i].used &&
            (DWORD)(now - discovery->entries[i].room.last_seen) > 6500) {
            discovery->entries[i].used = FALSE;
        }
    }
}

static void discovery_parse(RoomDiscovery *discovery, const char *payload,
                            const char *address, DWORD now)
{
    const char *body;
    const char *parts[5];
    const char *cursor;
    int count = 0;
    size_t lengths[5];
    char name_bytes[512];
    wchar_t *wide_name;
    unsigned players;
    unsigned port;
    BOOL files;
    int i;
    int slot = -1;
    DiscoveryRoom *room;
    wchar_t wide_address[64];

    if (strncmp(payload, "&sern=", 6)) {
        return;
    }
    body = payload + 6;
    cursor = body;
    while (count < 5) {
        const char *separator = strchr(cursor, '|');
        parts[count] = cursor;
        lengths[count] = separator ? (size_t)(separator - cursor)
                                   : strlen(cursor);
        count++;
        if (!separator) {
            break;
        }
        cursor = separator + 1;
    }
    if (count < 4 || lengths[0] == 0 || lengths[0] >= sizeof(name_bytes)) {
        return;
    }
    memcpy(name_bytes, parts[0], lengths[0]);
    name_bytes[lengths[0]] = '\0';
    wide_name = cr_utf8_to_wide(name_bytes);
    if (!wide_name) {
        return;
    }
    players = (unsigned)strtoul(parts[1], NULL, 10);
    if (players > 999) {
        players = 999;
    }
    port = (unsigned)strtoul(parts[2], NULL, 10);
    if (!port || port > 65535) {
        port = CR_PROTOCOL_PORT;
    }
    files = count >= 5 && lengths[4] >= 1 && parts[4][0] == '1';
    MultiByteToWideChar(CP_ACP, 0, address, -1, wide_address, 64);
    wide_address[63] = L'\0';

    EnterCriticalSection(&discovery->lock);
    for (i = 0; i < DISCOVERY_MAX_ROOMS; i++) {
        if (discovery->entries[i].used &&
            !_wcsicmp(discovery->entries[i].room.address, wide_address) &&
            discovery->entries[i].room.port == (unsigned short)port) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        discovery_expire_locked(discovery, now);
        for (i = 0; i < DISCOVERY_MAX_ROOMS; i++) {
            if (!discovery->entries[i].used) {
                slot = i;
                break;
            }
        }
    }
    if (slot >= 0) {
        room = &discovery->entries[slot].room;
        memset(room, 0, sizeof(*room));
        wcsncpy(room->name, wide_name, 159);
        room->name[159] = L'\0';
        wcsncpy(room->address, wide_address, 63);
        room->address[63] = L'\0';
        room->port = (unsigned short)port;
        room->players = players;
        room->files_enabled = files;
        room->last_seen = now;
        discovery->entries[slot].used = TRUE;
    }
    LeaveCriticalSection(&discovery->lock);
    free(wide_name);
}

static unsigned __stdcall discovery_thread(void *parameter)
{
    RoomDiscovery *discovery = (RoomDiscovery *)parameter;
    while (InterlockedCompareExchange(&discovery->running, 0, 0)) {
        fd_set read_set;
        struct timeval timeout;
        int ready;
        if (discovery->socket_handle == INVALID_SOCKET) {
            Sleep(250);
            continue;
        }
        FD_ZERO(&read_set);
        FD_SET(discovery->socket_handle, &read_set);
        timeout.tv_sec = 0;
        timeout.tv_usec = 300000;
        ready = select(0, &read_set, NULL, NULL, &timeout);
        if (ready > 0) {
            char packet[4096];
            struct sockaddr_in source;
            int source_length = sizeof(source);
            int got = recvfrom(discovery->socket_handle, packet,
                               sizeof(packet) - 1, 0,
                               (struct sockaddr *)&source, &source_length);
            if (got > 0) {
                packet[got] = '\0';
                discovery_parse(discovery, packet,
                                inet_ntoa(source.sin_addr), cr_now_tick());
            }
        }
    }
    return 0;
}

RoomDiscovery *discovery_start(void)
{
    RoomDiscovery *discovery =
        (RoomDiscovery *)calloc(1, sizeof(*discovery));
    struct sockaddr_in address;
    int enabled = 1;
    uintptr_t thread_handle;
    if (!discovery) {
        return NULL;
    }
    InitializeCriticalSection(&discovery->lock);
    discovery->socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    discovery->running = 1;
    if (discovery->socket_handle != INVALID_SOCKET) {
        setsockopt(discovery->socket_handle, SOL_SOCKET, SO_REUSEADDR,
                   (const char *)&enabled, sizeof(enabled));
        setsockopt(discovery->socket_handle, SOL_SOCKET, SO_BROADCAST,
                   (const char *)&enabled, sizeof(enabled));
        memset(&address, 0, sizeof(address));
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_ANY);
        address.sin_port = htons(CR_DISCOVERY_PORT);
        if (bind(discovery->socket_handle, (struct sockaddr *)&address,
                 sizeof(address)) == SOCKET_ERROR) {
            closesocket(discovery->socket_handle);
            discovery->socket_handle = INVALID_SOCKET;
        }
    }
    thread_handle = _beginthreadex(NULL, 0, discovery_thread, discovery, 0,
                                   NULL);
    if (!thread_handle) {
        if (discovery->socket_handle != INVALID_SOCKET) {
            closesocket(discovery->socket_handle);
        }
        DeleteCriticalSection(&discovery->lock);
        free(discovery);
        return NULL;
    }
    discovery->thread = (HANDLE)thread_handle;
    return discovery;
}

void discovery_stop(RoomDiscovery *discovery)
{
    if (!discovery) {
        return;
    }
    InterlockedExchange(&discovery->running, 0);
    if (discovery->socket_handle != INVALID_SOCKET) {
        closesocket(discovery->socket_handle);
        discovery->socket_handle = INVALID_SOCKET;
    }
    if (discovery->thread) {
        WaitForSingleObject(discovery->thread, 3000);
        CloseHandle(discovery->thread);
        discovery->thread = NULL;
    }
    DeleteCriticalSection(&discovery->lock);
    free(discovery);
}

int discovery_snapshot(RoomDiscovery *discovery, DiscoveryRoom *output,
                       int maximum)
{
    DWORD now;
    int count = 0;
    int i;
    if (!discovery) {
        return 0;
    }
    now = cr_now_tick();
    EnterCriticalSection(&discovery->lock);
    discovery_expire_locked(discovery, now);
    for (i = 0; i < DISCOVERY_MAX_ROOMS && count < maximum; i++) {
        if (discovery->entries[i].used) {
            output[count++] = discovery->entries[i].room;
        }
    }
    LeaveCriticalSection(&discovery->lock);
    return count;
}
