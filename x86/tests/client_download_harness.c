/*
 * Test-only entry point that calls the same client_download_file() used by
 * the GUI, without automating a Windows Save dialog. Build as a 32-bit console
 * executable together with src/common.c.
 */
#include "../src/client.c"

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>

int wmain(int argc, wchar_t **argv)
{
    RoomClient fake;
    WSADATA winsock;
    uint64_t size;
    DWORD started;

    if (argc != 5) {
        fputs("usage: harness id size sha256 output-path\n", stderr);
        return 2;
    }
    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0) {
        return 3;
    }
    memset(&fake, 0, sizeof(fake));
    wcscpy(fake.host, L"127.0.0.1");
    fake.port = 6510;
    size = _wcstoui64(argv[2], NULL, 10);
    DeleteFileW(argv[4]);
    client_download_file(&fake, argv[1], argv[4], size, argv[3]);
    started = GetTickCount();
    while ((DWORD)(GetTickCount() - started) < 10000) {
        DWORD attributes = GetFileAttributesW(argv[4]);
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            Sleep(100);
            WSACleanup();
            return 0;
        }
        Sleep(50);
    }
    WSACleanup();
    return 1;
}
