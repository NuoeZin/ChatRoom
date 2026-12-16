# ChatRoom x86 Native

`x86` is a native C11 / Win32 implementation of ChatRoom for Windows 7 32-bit.
It contains both the client and the embedded room host in one PE32 executable and
uses the same TCP/UDP v2.4 protocol as the other ChatRoom clients and RoomServer.

The source tree intentionally does not contain batch scripts, generated objects,
local configuration, downloaded files, or prebuilt binaries. Build commands below
are valid for any 32-bit MinGW-w64 toolchain.

## Features

- Original-style 640x400 multi-page UI: main, settings/about, room discovery,
  room host, chat, and modal dialogs.
- UDP room discovery on port 6511 and TCP chat on port 6510.
- Manual hostname, IPv4 address, and `host:port` connections, including internet
  hosts that resolve through DNS.
- Embedded room host with room information and member-list tabs.
- Text protocol compatibility with small frames and legacy 10000-byte frames.
- File sharing through separate TCP transfer connections with SHA-256 checks.
- Win7 system DLL dependencies only; the GCC runtime is linked statically.
- Win7 DPI-aware manifest, common controls, original application icon, and
  embedded about illustration.

## Source Layout

```text
x86/
  app.manifest             Windows 7 manifest
  resource.rc              Icon, bitmap, manifest, and version resources
  assets/                  Embedded icon and about illustration
  src/
    app.h                  Shared event, UTF-8, framing, and socket APIs
    common.c               Framing, UTF-8, SHA-256, random tokens, sockets
    discovery.c/.h         UDP discovery
    host.c/.h              Embedded TCP room host
    client.c/.h            TCP chat and file-transfer client
    main.c                 Win32 UI, state machine, and GDI rendering
    resource.h             Resource identifiers
  tests/                   Protocol and UI smoke tests
```

## Build Requirements

- MinGW-w64 GCC targeting `i686-w64-mingw32` (MSVCRT toolchain recommended)
- MinGW `windres` and `objdump`
- Windows 7 SDK headers are not required; MinGW supplies the Win32 headers

On MSYS2, the required package is:

```sh
pacman -S mingw-w64-i686-gcc
```

## Generic Build

Run these commands from the repository's `x86` directory. On an MSYS2
`mingw32` shell, use `gcc` and `windres` directly. On another host, set `CC`
and `RC` to the prefixed i686 cross tools.

```sh
CC=gcc
RC=windres

mkdir -p build

"$RC" -F pe-i386 -O coff -I . resource.rc -o build/resource.o

"$CC" -m32 -std=c11 -O2 -Wall -Wextra -Wpedantic \
  -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DNTDDI_VERSION=0x06010000 \
  -DUNICODE -D_UNICODE \
  src/common.c src/discovery.c src/host.c src/client.c src/main.c \
  build/resource.o -o ChatRoom-x86.exe \
  -mwindows -municode -static-libgcc \
  -Wl,--major-subsystem-version,6,--minor-subsystem-version,1 \
  -lws2_32 -lcomctl32 -lcomdlg32 -ladvapi32 -lshell32 -lmsimg32

"$CC" -dumpmachine
"$CC" -v 2>&1 | tail -n 1
```

The first `-dumpmachine` line must contain `i686` or `mingw32`. The linker
options explicitly set the PE subsystem to Windows 7 (`6.1`) and statically
link GCC support code. The output imports only Win7-era system DLLs.

To inspect the generated image with MinGW binutils:

```sh
objdump -f ChatRoom-x86.exe
objdump -p ChatRoom-x86.exe | grep -E 'Magic|MajorSubsystemVersion|DLL Name'
```

Expected format:

```text
file format pei-i386
Magic                   010b (PE32)
MajorSubsystemVersion   6
MinorSubsystemVersion   1
```

## Tests

The smoke tests expect `ChatRoom-x86.exe` in this `x86` directory.

```sh
python tests/smoke_host.py
python tests/smoke_client.py
```

- `smoke_host.py` drives the native UI to create a room, then verifies
  discovery, registration, text, fixed frames, file upload, and download.
- `smoke_client.py` starts the repository's Python `RoomServer`, joins it
  through the native UI, and verifies text and file-transfer paths.

Both tests require Python 3 and a working 32-bit GCC. They create and remove
their own temporary files and close the processes they start.

## Protocol

| Port | Protocol | Purpose |
|---|---|---|
| 6510/TCP | TCP | Chat, discovery probe, and file-transfer connections |
| 6511/UDP | UDP | LAN discovery broadcasts |

The protocol uses UTF-8 NUL-terminated messages. The room connection is
plaintext LAN/Internet TCP and does not provide TLS, authentication, or
encryption.
