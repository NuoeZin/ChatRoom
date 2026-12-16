#include "app.h"
#include "client.h"
#include "discovery.h"
#include "host.h"
#include "resource.h"

#include <commdlg.h>
#include <shellapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windowsx.h>

enum Screen {
    SCR_MAIN = 0,
    SCR_SETTINGS,
    SCR_DISCOVER,
    SCR_SERVER,
    SCR_CHAT
};

enum Modal {
    MODAL_NONE = 0,
    MODAL_CREATE_NAME,
    MODAL_JOIN_ADDRESS,
    MODAL_JOIN_NAME,
    MODAL_SERVER_JOIN,
    MODAL_SERVER_CLOSE,
    MODAL_CHAT_NAME,
    MODAL_FILE_CONFIRM,
    MODAL_CHAT_INFO,
    MODAL_TRANSFER,
    MODAL_ROOM_CLOSED
};

enum {
    CHAT_SYSTEM = 1,
    CHAT_TEXT = 2,
    CHAT_FILE = 3,
    CHAT_OTHER = 4
};

#define MAX_CHAT_ENTRIES 500
#define MAX_UI_FILES 64
#define MAX_RETIRED_CLIENTS 32

typedef struct ChatEntry {
    wchar_t text[2048];
    int kind;
    wchar_t file_id[32];
    wchar_t file_name[160];
    wchar_t file_sender[64];
    uint64_t file_size;
} ChatEntry;

typedef struct UiFile {
    wchar_t id[32];
    wchar_t display[512];
    wchar_t name[160];
    wchar_t sender[64];
    wchar_t hash[65];
    uint64_t size;
} UiFile;

typedef struct WrappedLine {
    wchar_t text[600];
    int entry_index;
    int kind;
    int continuation;
} WrappedLine;

static HINSTANCE g_instance;
static HWND g_window;
static HFONT g_font;
static HFONT g_font_bold;
static HFONT g_font_small;
static HBRUSH g_background_brush;
static HBITMAP g_about_bitmap;
static int g_about_bitmap_width;
static int g_about_bitmap_height;
static int g_width = 640;
static int g_height = 400;
static int g_mouse_x = -1;
static int g_mouse_y = -1;
static int g_screen = SCR_MAIN;
static int g_modal = MODAL_NONE;
static int g_settings_tab;
static int g_server_tab;
static int g_member_scroll;
static int g_discovery_scroll;
static int g_chat_scroll;
static BOOL g_files_default = TRUE;
static BOOL g_host_chat_window;
static BOOL g_auto_client;

static wchar_t g_popup_input[4096];
static wchar_t g_popup_error[256];
static wchar_t g_chat_input[4096];
static wchar_t g_notice[512];
static DWORD g_notice_until;
static wchar_t g_settings_status[256];
static DWORD g_settings_status_until;

static RoomDiscovery *g_discovery;
static RoomHost *g_host;
static RoomClient *g_client;
static RoomClient *g_retired[MAX_RETIRED_CLIENTS];
static int g_retired_count;
static HANDLE g_host_chat_process;

static wchar_t g_server_room[160];
static wchar_t g_target_host[256];
static unsigned short g_target_port = 6510;
static wchar_t g_discovery_room[160];
static wchar_t g_discovery_id[32];
static wchar_t g_chat_room[160];
static wchar_t g_chat_room_id[32];
static wchar_t g_chat_server[256];
static unsigned short g_chat_port = 6510;
static wchar_t g_chat_name[64];
static BOOL g_chat_file_enabled;
static int g_online_count;
static BOOL g_server_alive;
static DWORD g_connect_time;

static ChatEntry g_chat_entries[MAX_CHAT_ENTRIES];
static int g_chat_count;
static UiFile g_ui_files[MAX_UI_FILES];
static int g_ui_file_count;
static wchar_t g_pending_file_id[32];
static wchar_t g_pending_file_name[160];
static uint64_t g_pending_file_size;
static wchar_t g_pending_echo[2048];
static BOOL g_pending_echo_valid;

static wchar_t g_transfer_name[160];
static wchar_t g_transfer_status[160];
static unsigned g_transfer_percent;
static BOOL g_transfer_upload;
static BOOL g_transfer_visible;
static BOOL g_transfer_attention;
static wchar_t g_closed_message[256];

static int max_int(int a, int b)
{
    return a > b ? a : b;
}

static int clamp_int(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}

static BOOL inside(int x, int y, int left, int top, int right, int bottom)
{
    return x >= left && x <= right && y >= top && y <= bottom;
}

static void copy_text(wchar_t *destination, size_t capacity,
                      const wchar_t *source)
{
    if (!capacity) {
        return;
    }
    wcsncpy(destination, source ? source : L"", capacity - 1);
    destination[capacity - 1] = L'\0';
}

static COLORREF rgb(unsigned red, unsigned green, unsigned blue)
{
    return RGB(red, green, blue);
}

static COLORREF col_paper(void)
{
    return rgb(238, 238, 230);
}

static COLORREF col_paper_deep(void)
{
    return rgb(224, 225, 216);
}

static COLORREF col_ink(void)
{
    return rgb(31, 34, 48);
}

static COLORREF col_muted(void)
{
    return rgb(97, 101, 122);
}

static COLORREF col_line(void)
{
    return rgb(191, 194, 204);
}

static COLORREF col_accent(void)
{
    return rgb(61, 86, 160);
}

static COLORREF col_accent_dark(void)
{
    return rgb(44, 65, 128);
}

static COLORREF col_bar_sub(void)
{
    return rgb(185, 178, 162);
}

static COLORREF col_field(void)
{
    return rgb(246, 246, 239);
}

static COLORREF col_hover(void)
{
    return rgb(220, 223, 233);
}

static void fill_rect(HDC dc, int left, int top, int right, int bottom,
                      COLORREF color)
{
    RECT rect;
    HBRUSH brush = CreateSolidBrush(color);
    SetRect(&rect, left, top, right, bottom);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

static void frame_rect(HDC dc, int left, int top, int right, int bottom,
                       COLORREF color)
{
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HPEN old = (HPEN)SelectObject(dc, pen);
    HBRUSH old_brush = (HBRUSH)SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, left, top, right + 1, bottom + 1);
    SelectObject(dc, old_brush);
    SelectObject(dc, old);
    DeleteObject(pen);
}

static void draw_line(HDC dc, int x1, int y1, int x2, int y2, int width,
                      COLORREF color)
{
    HPEN pen = CreatePen(PS_SOLID, width, color);
    HPEN old = (HPEN)SelectObject(dc, pen);
    MoveToEx(dc, x1, y1, NULL);
    LineTo(dc, x2, y2);
    SelectObject(dc, old);
    DeleteObject(pen);
}

static void draw_text(HDC dc, int x, int y, const wchar_t *text,
                      COLORREF color, HFONT font)
{
    HFONT old = (HFONT)SelectObject(dc, font ? font : g_font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    TextOutW(dc, x, y, text ? text : L"", text ? (int)wcslen(text) : 0);
    SelectObject(dc, old);
}

static int text_width(HDC dc, const wchar_t *text, HFONT font)
{
    SIZE size;
    HFONT old = (HFONT)SelectObject(dc, font ? font : g_font);
    GetTextExtentPoint32W(dc, text ? text : L"",
                          text ? (int)wcslen(text) : 0, &size);
    SelectObject(dc, old);
    return size.cx;
}

static void draw_text_clipped(HDC dc, int x, int y, int max_width,
                              const wchar_t *text, COLORREF color, HFONT font,
                              BOOL ellipsis)
{
    wchar_t shown[2048];
    size_t length;
    copy_text(shown, 2048, text);
    length = wcslen(shown);
    while (length && text_width(dc, shown, font) > max_width) {
        shown[--length] = L'\0';
    }
    if (ellipsis && text && wcscmp(shown, text) != 0 && length >= 3) {
        shown[length - 3] = L'.';
        shown[length - 2] = L'.';
        shown[length - 1] = L'.';
    }
    draw_text(dc, x, y, shown, color, font);
}

static void draw_text_aligned(HDC dc, int left, int top, int right,
                              int bottom, const wchar_t *text,
                              COLORREF color, HFONT font, UINT format)
{
    RECT rect;
    HFONT old = (HFONT)SelectObject(dc, font ? font : g_font);
    SetRect(&rect, left, top, right, bottom);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text ? text : L"", -1, &rect,
              format | DT_NOPREFIX | DT_SINGLELINE);
    SelectObject(dc, old);
}

static void draw_button(HDC dc, int left, int top, int right, int bottom,
                        const wchar_t *label, BOOL hover, int red, int green,
                        int blue, BOOL disabled)
{
    BOOL light = red + green + blue > 500;
    COLORREF base = rgb(red, green, blue);
    COLORREF fill;
    if (disabled) {
        fill = rgb(185, 178, 162);
        base = fill;
    } else if (light) {
        fill = hover ? col_hover() : base;
    } else {
        fill = hover ? col_accent_dark() : base;
    }
    fill_rect(dc, left, top, right, bottom, fill);
    frame_rect(dc, left, top, right, bottom, base);
    draw_text_aligned(dc, left, top, right, bottom, label,
                      disabled ? rgb(245, 245, 239)
                               : (light ? col_ink() : col_paper()),
                      g_font,
                      DT_CENTER | DT_VCENTER);
}

static void draw_back_icon(HDC dc, BOOL hover)
{
    COLORREF color = hover ? col_paper() : col_bar_sub();
    draw_line(dc, 26, 17, 17, 17, 2, color);
    draw_line(dc, 21, 13, 17, 17, 2, color);
    draw_line(dc, 21, 21, 17, 17, 2, color);
}

static void draw_more_icon(HDC dc, int left, int top, int right, int bottom,
                           BOOL hover)
{
    COLORREF color = hover ? col_paper() : col_bar_sub();
    HBRUSH brush = CreateSolidBrush(color);
    HBRUSH old = (HBRUSH)SelectObject(dc, brush);
    int cx = (left + right) / 2;
    int cy = (top + bottom) / 2;
    Ellipse(dc, cx - 8, cy - 2, cx - 4, cy + 2);
    Ellipse(dc, cx - 2, cy - 2, cx + 2, cy + 2);
    Ellipse(dc, cx + 4, cy - 2, cx + 8, cy + 2);
    SelectObject(dc, old);
    DeleteObject(brush);
}

static void draw_transfer_icon(HDC dc, BOOL hover, BOOL attention)
{
    COLORREF color = hover ? col_paper() : col_bar_sub();
    int cx = 578;
    int cy = 20;
    draw_line(dc, cx - 5, cy + 7, cx - 5, cy - 6, 2, color);
    draw_line(dc, cx - 5, cy - 8, cx - 9, cy - 4, 2, color);
    draw_line(dc, cx - 5, cy - 8, cx - 1, cy - 4, 2, color);
    draw_line(dc, cx + 5, cy - 7, cx + 5, cy + 6, 2, color);
    draw_line(dc, cx + 5, cy + 8, cx + 1, cy + 4, 2, color);
    draw_line(dc, cx + 5, cy + 8, cx + 9, cy + 4, 2, color);
    if (attention) {
        HBRUSH old;
        HBRUSH brush = CreateSolidBrush(col_accent());
        old = (HBRUSH)SelectObject(dc, brush);
        Ellipse(dc, cx + 7, cy - 13, cx + 12, cy - 8);
        SelectObject(dc, old);
        DeleteObject(brush);
    }
}

static void draw_refresh_icon(HDC dc, BOOL hover)
{
    COLORREF color = hover ? col_paper() : col_bar_sub();
    /* Match draw_ui_refresh_button(): two concentric hairline circles. */
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HPEN old_pen = (HPEN)SelectObject(dc, pen);
    HBRUSH old_brush =
        (HBRUSH)SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, 49, 11, 61, 23);
    Ellipse(dc, 50, 12, 60, 22);
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(pen);
}

static void draw_title_bar(HDC dc, const wchar_t *title, BOOL show_back,
                           BOOL show_refresh, BOOL show_more,
                           BOOL show_transfer)
{
    fill_rect(dc, 0, 0, g_width, 40, col_ink());
    if (show_back) {
        draw_back_icon(dc, inside(g_mouse_x, g_mouse_y, 8, 4, 34, 30));
    }
    if (show_refresh) {
        BOOL hover = inside(g_mouse_x, g_mouse_y, 42, 4, 68, 30);
        draw_refresh_icon(dc, hover);
    }
    if (show_transfer) {
        draw_transfer_icon(dc, inside(g_mouse_x, g_mouse_y, 562, 5, 594, 35),
                           g_transfer_attention);
    }
    if (show_more) {
        draw_more_icon(dc, 592, 4, 636, 36,
                       inside(g_mouse_x, g_mouse_y, 592, 4, 636, 36));
    }
    draw_text_clipped(dc, show_back ? 44 : 14, 10,
                      show_transfer ? (show_back ? 510 : 540) : 540, title,
                      col_paper(), g_font, TRUE);
}

static void draw_notice(HDC dc)
{
    if (!g_notice[0] || (LONG)(g_notice_until - GetTickCount()) <= 0) {
        return;
    }
    fill_rect(dc, 20, 46, 620, 82, col_paper());
    frame_rect(dc, 20, 46, 620, 82, col_accent());
    draw_text_aligned(dc, 30, 46, 610, 82, g_notice, col_ink(), g_font,
                      DT_CENTER | DT_VCENTER);
}

static void ui_notice(const wchar_t *text, unsigned duration_ms)
{
    copy_text(g_notice, 512, text);
    g_notice_until = GetTickCount() + duration_ms;
    if (g_window) {
        InvalidateRect(g_window, NULL, FALSE);
    }
}

static int wrap_text(HDC dc, const wchar_t *text, int max_width,
                      WrappedLine *lines, int maximum, int entry_index,
                      int kind)
{
    int line_count = 0;
    const wchar_t *paragraph = text;
    wchar_t current[600] = L"";
    int current_length = 0;
    while (line_count < maximum) {
        if (*paragraph == L'\0' || *paragraph == L'\n') {
            copy_text(lines[line_count].text, 600, current);
            lines[line_count].entry_index = entry_index;
            lines[line_count].kind = kind;
            lines[line_count].continuation = 0;
            line_count++;
            current[0] = L'\0';
            current_length = 0;
            if (*paragraph == L'\0') {
                break;
            }
            paragraph++;
            continue;
        }
        {
            wchar_t test[600];
            size_t char_length = 1;
            if (*paragraph >= 0xD800 && *paragraph <= 0xDBFF &&
                paragraph[1] >= 0xDC00 && paragraph[1] <= 0xDFFF) {
                char_length = 2;
            }
            copy_text(test, 600, current);
            wcsncat(test, paragraph, char_length);
            if (current_length && text_width(dc, test, g_font) > max_width) {
                copy_text(lines[line_count].text, 600, current);
                lines[line_count].entry_index = entry_index;
                lines[line_count].kind = kind;
                lines[line_count].continuation = line_count > 0;
                line_count++;
                current[0] = L'\0';
                current_length = 0;
                continue;
            }
            copy_text(current, 600, test);
            current_length = (int)wcslen(current);
            paragraph += char_length;
        }
    }
    return line_count;
}

static void clear_chat_entries(void)
{
    g_chat_count = 0;
    g_chat_scroll = 0;
    g_ui_file_count = 0;
    g_pending_echo_valid = FALSE;
    g_transfer_visible = FALSE;
    g_transfer_attention = FALSE;
    g_transfer_percent = 0;
}

static void add_chat_entry(const wchar_t *text, int kind)
{
    ChatEntry *entry;
    if (!text || !text[0]) {
        return;
    }
    if (g_chat_count == MAX_CHAT_ENTRIES) {
        memmove(g_chat_entries, g_chat_entries + 1,
                (MAX_CHAT_ENTRIES - 1) * sizeof(ChatEntry));
        g_chat_count--;
    }
    entry = &g_chat_entries[g_chat_count++];
    memset(entry, 0, sizeof(*entry));
    copy_text(entry->text, 2048, text);
    entry->kind = kind;
    g_chat_scroll = 0;
}

static int find_ui_file(const wchar_t *id)
{
    int i;
    for (i = 0; i < g_ui_file_count; i++) {
        if (!wcscmp(g_ui_files[i].id, id)) {
            return i;
        }
    }
    return -1;
}

static void parse_file_display(const wchar_t *display, wchar_t name[160],
                               wchar_t sender[64])
{
    const wchar_t *end = wcsstr(display, L"  (");
    const wchar_t *middle;
    size_t name_length;
    name[0] = L'\0';
    sender[0] = L'\0';
    if (!display) {
        return;
    }
    name_length = end ? (size_t)(end - display) : wcslen(display);
    if (name_length >= 160) {
        name_length = 159;
    }
    wcsncpy(name, display, name_length);
    name[name_length] = L'\0';
    middle = end ? wcsstr(end, L"· ") : NULL;
    if (middle) {
        const wchar_t *finish = wcschr(middle, L')');
        size_t sender_length = finish
                                   ? (size_t)(finish - middle - 2)
                                   : wcslen(middle + 2);
        if (sender_length >= 64) {
            sender_length = 63;
        }
        wcsncpy(sender, middle + 2, sender_length);
        sender[sender_length] = L'\0';
    }
}

static void settings_path(wchar_t path[MAX_PATH])
{
    GetModuleFileNameW(NULL, path, MAX_PATH);
    {
        wchar_t *slash = wcsrchr(path, L'\\');
        if (slash) {
            *(slash + 1) = L'\0';
        }
    }
    wcsncat(path, L"ChatRoom-x86.ini", MAX_PATH - wcslen(path) - 1);
}

static void settings_load(void)
{
    wchar_t path[MAX_PATH];
    settings_path(path);
    g_files_default =
        GetPrivateProfileIntW(L"general", L"file_enabled", 1, path) != 0;
}

static void settings_save(void)
{
    wchar_t path[MAX_PATH];
    settings_path(path);
    WritePrivateProfileStringW(L"general", L"file_enabled",
                               g_files_default ? L"1" : L"0", path);
    WritePrivateProfileStringW(L"general", L"font_mode", L"0", path);
}

static void draw_modal_shade(HDC dc)
{
    RECT all = {0, 0, 640, 400};
    HBRUSH shade = CreateSolidBrush(col_ink());
    HDC overlay = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, 640, 400);
    HBITMAP old_bitmap = (HBITMAP)SelectObject(overlay, bitmap);
    HBRUSH old_brush = (HBRUSH)SelectObject(overlay, shade);
    FillRect(overlay, &all, shade);
    SelectObject(overlay, old_brush);
    AlphaBlend(dc, 0, 0, 640, 400, overlay, 0, 0, 640, 400,
               (BLENDFUNCTION){AC_SRC_OVER, 0, 100, 0});
    SelectObject(overlay, old_bitmap);
    DeleteObject(bitmap);
    DeleteDC(overlay);
    DeleteObject(shade);
}

static void draw_name_dialog(HDC dc, const wchar_t *title,
                             const wchar_t *prompt)
{
    BOOL ok_hover = inside(g_mouse_x, g_mouse_y, 330, 246, 410, 282);
    BOOL cancel_hover = inside(g_mouse_x, g_mouse_y, 425, 246, 505, 282);
    int shown_width;
    draw_modal_shade(dc);
    fill_rect(dc, 110, 100, 530, 300, col_paper());
    frame_rect(dc, 110, 100, 530, 300, col_line());
    draw_text(dc, 134, 118, title, col_ink(), g_font_bold);
    draw_text_clipped(dc, 134, 146, 372, prompt, col_muted(), g_font, FALSE);
    fill_rect(dc, 134, 174, 506, 214, col_field());
    frame_rect(dc, 134, 174, 506, 214, col_line());
    draw_text_clipped(dc, 144, 183, 350, g_popup_input, col_ink(), g_font,
                      FALSE);
    shown_width = text_width(dc, g_popup_input, g_font);
    if (((GetTickCount() / 500) & 1) == 0 && shown_width < 350) {
        fill_rect(dc, 144 + shown_width, 183, 145 + shown_width, 205,
                  col_ink());
    }
    if (g_popup_error[0]) {
        draw_text_clipped(dc, 134, 224, 370, g_popup_error, rgb(190, 62, 72),
                          g_font, TRUE);
    }
    draw_button(dc, 330, 246, 410, 282, L"确定", ok_hover, 58, 120, 185,
                FALSE);
    draw_button(dc, 425, 246, 505, 282, L"取消", cancel_hover, 75, 78, 95,
                FALSE);
}

static void draw_main_screen(HDC dc)
{
    BOOL create_hover = inside(g_mouse_x, g_mouse_y, 135, 250, 295, 295);
    BOOL join_hover = inside(g_mouse_x, g_mouse_y, 345, 250, 505, 295);
    fill_rect(dc, 0, 0, 640, 400, col_paper_deep());
    draw_title_bar(dc, L"简易聊天室", FALSE, FALSE, TRUE, FALSE);
    fill_rect(dc, 32, 84, 608, 352, col_paper());
    frame_rect(dc, 32, 84, 608, 352, col_line());
    draw_text(dc, 58, 110, L"使用须知", col_accent(), g_font_bold);
    draw_text(dc, 58, 140, L"> 如果在聊天室中无法发送消息", col_muted(),
              g_font);
    draw_text(dc, 58, 162, L"> 可能是网络连接中断", col_muted(), g_font);
    draw_text(dc, 58, 184, L"> 或服务器暂时不可用", col_muted(), g_font);
    draw_button(dc, 135, 250, 295, 295, L"创建聊天室", create_hover, 61, 86,
                160, FALSE);
    draw_button(dc, 345, 250, 505, 295, L"加入聊天室", join_hover, 61, 86,
                160, FALSE);
    draw_text_aligned(dc, 440, 372, 622, 392, L"ChatRoom  |  v2.4",
                      col_muted(), g_font_small, DT_RIGHT | DT_VCENTER);
    draw_notice(dc);
}

static void draw_settings_screen(HDC dc)
{
    BOOL settings_selected = g_settings_tab == 0;
    fill_rect(dc, 0, 0, 640, 400, col_paper_deep());
    draw_title_bar(dc, L"设置", TRUE, FALSE, FALSE, FALSE);
    draw_button(dc, 44, 48, 156, 82, L"设置", g_settings_tab == 0,
                settings_selected ? 61 : 238, settings_selected ? 86 : 238,
                settings_selected ? 160 : 230, FALSE);
    draw_button(dc, 164, 48, 276, 82, L"关于", g_settings_tab == 1,
                g_settings_tab == 1 ? 61 : 238,
                g_settings_tab == 1 ? 86 : 238,
                g_settings_tab == 1 ? 160 : 230, FALSE);
    fill_rect(dc, 32, 92, 608, 392, col_paper());
    frame_rect(dc, 32, 92, 608, 392, col_line());
    if (g_settings_tab == 0) {
        draw_text(dc, 48, 106, L"字体", col_accent(), g_font_bold);
        draw_text(dc, 48, 128, L"Noto Sans CJK SC", col_ink(), g_font);
        draw_line(dc, 48, 158, 592, 158, 1, col_line());
        draw_text(dc, 48, 170, L"房间默认设置", col_accent(), g_font_bold);
        draw_text(dc, 48, 194, L"允许发送文件", col_ink(), g_font);
        fill_rect(dc, 538, 184, 562, 208, col_field());
        frame_rect(dc, 538, 184, 562, 208,
                   g_files_default ? col_accent() : col_line());
        if (g_files_default) {
            fill_rect(dc, 544, 190, 556, 202, col_accent());
        }
        draw_text(dc, 48, 246, L"房间文件", col_accent(), g_font_bold);
        draw_text(dc, 48, 270, L"临时占用：0 B", col_muted(), g_font);
        draw_button(dc, 460, 286, 592, 320, L"清理房间文件",
                    inside(g_mouse_x, g_mouse_y, 460, 286, 592, 320), 139, 61,
                    74, FALSE);
    } else {
        draw_text(dc, 48, 106, L"关于本软件", col_ink(), g_font_bold);
        draw_line(dc, 48, 134, 592, 134, 1, col_line());
        fill_rect(dc, 48, 144, 592, 362, col_field());
        frame_rect(dc, 48, 144, 592, 362, col_line());
        fill_rect(dc, 64, 160, 176, 310, col_paper());
        if (g_about_bitmap) {
            HDC source_dc = CreateCompatibleDC(dc);
            HBITMAP old_bitmap =
                (HBITMAP)SelectObject(source_dc, g_about_bitmap);
            SetStretchBltMode(dc, HALFTONE);
            SetBrushOrgEx(dc, 0, 0, NULL);
            StretchBlt(dc, 64, 160, 112, 150, source_dc, 0, 0,
                       g_about_bitmap_width, g_about_bitmap_height, SRCCOPY);
            SelectObject(source_dc, old_bitmap);
            DeleteDC(source_dc);
        } else {
            draw_text_aligned(dc, 64, 160, 176, 310, L"图片加载失败",
                              col_muted(), g_font, DT_CENTER | DT_VCENTER);
        }
        frame_rect(dc, 64, 160, 176, 310, col_line());
        draw_text(dc, 192, 168, L"无需中心服务器。任何一台设备都可以创建房间，",
                  col_muted(), g_font);
        draw_text(dc, 192, 190, L"同一局域网内的其他设备通过自动发现或",
                  col_muted(), g_font);
        draw_text(dc, 192, 212, L"手动输入地址加入", col_muted(), g_font);
        draw_text(dc, 192, 242, L"ChatRoom  |  v2.4", col_muted(),
                  g_font_small);
        draw_button(dc, 64, 320, 220, 354, L"GitHub 仓库",
                    inside(g_mouse_x, g_mouse_y, 64, 320, 220, 354), 238, 238,
                    230, FALSE);
    }
    if (g_settings_status[0] &&
        (LONG)(g_settings_status_until - GetTickCount()) > 0) {
        draw_text_aligned(dc, 120, 0, 520, 40, g_settings_status, col_paper(),
                          g_font_small, DT_CENTER | DT_VCENTER);
    }
}

static int compare_rooms(const void *left, const void *right)
{
    const DiscoveryRoom *a = (const DiscoveryRoom *)left;
    const DiscoveryRoom *b = (const DiscoveryRoom *)right;
    int result = _wcsicoll(a->name, b->name);
    if (!result) {
        result = wcscmp(a->address, b->address);
    }
    return result;
}

static int discovered_rooms(DiscoveryRoom rooms[DISCOVERY_MAX_ROOMS])
{
    int count = discovery_snapshot(g_discovery, rooms, DISCOVERY_MAX_ROOMS);
    qsort(rooms, (size_t)count, sizeof(DiscoveryRoom), compare_rooms);
    return count;
}

static void draw_discover_screen(HDC dc)
{
    DiscoveryRoom rooms[DISCOVERY_MAX_ROOMS];
    int count = discovered_rooms(rooms);
    int visible = 6;
    int row;
    g_discovery_scroll = clamp_int(g_discovery_scroll, 0,
                                   max_int(0, count - visible));
    fill_rect(dc, 0, 0, 640, 400, col_paper_deep());
    fill_rect(dc, 20, 40, 620, 380, col_paper());
    if (!count) {
        draw_text_aligned(dc, 70, 150, 570, 250,
                          L"正在搜索服务器...\n如果没有发现服务器，请点击右上角「手动连接」",
                          col_muted(), g_font, DT_CENTER | DT_VCENTER);
    }
    for (row = 0; row < visible && g_discovery_scroll + row < count; row++) {
        int index = g_discovery_scroll + row;
        int item_y = 40 + row * 56;
        int item_bottom = item_y + 56;
        BOOL hover = inside(g_mouse_x, g_mouse_y, 20, item_y, 620,
                            item_bottom);
        if (hover) {
            fill_rect(dc, 21, item_y, 619, item_bottom, col_hover());
        }
        draw_text_clipped(dc, 36, item_y + 6, 360, rooms[index].name, col_ink(),
                          g_font, TRUE);
        {
            wchar_t endpoint[128];
            _snwprintf(endpoint, 128, L"%ls:%u", rooms[index].address,
                       (unsigned)rooms[index].port);
            endpoint[127] = L'\0';
            draw_text_clipped(dc, 36, item_y + 31, 340, endpoint, col_muted(),
                              g_font, TRUE);
        }
        {
            wchar_t players[32];
            _snwprintf(players, 32, L"%u", rooms[index].players);
            players[31] = L'\0';
            draw_text_aligned(dc, 430, item_y + 9, 506, item_y + 31, players,
                              col_accent(), g_font,
                              DT_RIGHT | DT_VCENTER);
            draw_text_clipped(dc, 365, item_y + 9, 90, L"在线",
                              col_muted(), g_font_small, FALSE);
        }
        draw_button(dc, 522, item_y + 11, 606, item_y + 45, L"连接",
                    inside(g_mouse_x, g_mouse_y, 522, item_y + 11, 606,
                           item_y + 45),
                    61, 86, 160, FALSE);
        draw_line(dc, 21, item_bottom, 619, item_bottom, 1, col_line());
    }
    frame_rect(dc, 20, 40, 620, 380, col_line());
    draw_title_bar(dc, L"", TRUE, TRUE, FALSE, FALSE);
    draw_text_aligned(dc, 80, 0, 560, 40, L"聊天室列表", col_paper(), g_font,
                      DT_CENTER | DT_VCENTER);
    draw_button(dc, 528, 5, 632, 30, L"手动连接", FALSE, 238, 238, 230, FALSE);
    {
        wchar_t footer[128];
        _snwprintf(footer, 128,
                   L"发现 %d 个服务器  |  点击右侧「连接」按钮加入", count);
        footer[127] = L'\0';
        draw_text_aligned(dc, 100, 374, 540, 396, footer, col_muted(),
                          g_font_small, DT_CENTER | DT_VCENTER);
    }
}

static void draw_server_screen(HDC dc)
{
    wchar_t room[160] = L"";
    wchar_t id[32] = L"";
    int online = 0;
    BOOL files = FALSE;
    unsigned long long uptime = 0;
    HostMember members[64];
    int member_count;
    wchar_t uptime_text[48];
    BOOL process_running = FALSE;
    if (g_host) {
        host_snapshot(g_host, room, id, &online, &files, &uptime);
        member_count = host_member_snapshot(g_host, members, 64);
    } else {
        member_count = 0;
    }
    if (g_host_chat_process &&
        WaitForSingleObject(g_host_chat_process, 0) == WAIT_TIMEOUT) {
        process_running = TRUE;
    }
    _snwprintf(uptime_text, 48, L"运行时间 %02llu:%02llu:%02llu",
               uptime / 3600000ULL, (uptime / 60000ULL) % 60,
               (uptime / 1000ULL) % 60);
    uptime_text[47] = L'\0';
    fill_rect(dc, 0, 0, 640, 400, col_paper_deep());
    draw_title_bar(dc, room, TRUE, FALSE, FALSE, FALSE);
    {
        wchar_t count[48];
        _snwprintf(count, 48, L"ONLINE %d", online);
        count[47] = L'\0';
        draw_text_aligned(dc, 500, 10, 626, 30, count, col_bar_sub(),
                          g_font_small, DT_RIGHT | DT_VCENTER);
    }
    draw_button(dc, 20, 72, 132, 106, L"房间信息", g_server_tab == 0,
                g_server_tab == 0 ? 61 : 238, g_server_tab == 0 ? 86 : 238,
                g_server_tab == 0 ? 160 : 230, FALSE);
    draw_button(dc, 140, 72, 252, 106, L"成员列表", g_server_tab == 1,
                g_server_tab == 1 ? 61 : 238,
                g_server_tab == 1 ? 86 : 238,
                g_server_tab == 1 ? 160 : 230, FALSE);
    fill_rect(dc, 10, 114, 630, 338, col_paper());
    frame_rect(dc, 10, 114, 630, 338, col_line());
    if (g_server_tab == 0) {
        int y = 170;
        draw_text(dc, 28, 128, L"房间概况", col_accent(), g_font_bold);
        draw_text_aligned(dc, 400, 128, 612, 150, uptime_text, col_muted(),
                          g_font_small, DT_RIGHT | DT_VCENTER);
        draw_line(dc, 28, 154, 612, 154, 1, col_line());
        draw_text(dc, 28, y, L"房间名称", col_muted(), g_font);
        draw_text_clipped(dc, 142, y, 450, room, col_ink(), g_font, TRUE);
        y += 28;
        draw_text(dc, 28, y, L"房间标识", col_muted(), g_font);
        draw_text(dc, 142, y, id, col_ink(), g_font);
        y += 28;
        draw_text(dc, 28, y, L"本机连接", col_muted(), g_font);
        draw_text(dc, 142, y, L"127.0.0.1:6510", col_ink(), g_font);
        y += 28;
        draw_text(dc, 28, y, L"当前在线", col_muted(), g_font);
        {
            wchar_t line[32];
            _snwprintf(line, 32, L"%d 人", online);
            line[31] = L'\0';
            draw_text(dc, 142, y, line, col_ink(), g_font);
        }
        y += 28;
        draw_text(dc, 28, y, L"文件功能", col_muted(), g_font);
        draw_text(dc, 142, y, files ? L"已开启" : L"已关闭",
                  files ? col_accent() : col_muted(), g_font);
        y += 28;
        draw_text(dc, 28, y, L"运行状态", col_muted(), g_font);
        draw_text(dc, 142, y, L"房间已开启", col_accent(), g_font_bold);
    } else {
        wchar_t heading[64];
        int row;
        _snwprintf(heading, 64, L"在线成员 / %d", member_count);
        heading[63] = L'\0';
        draw_text(dc, 28, 128, heading, col_accent(), g_font_bold);
        draw_line(dc, 28, 154, 612, 154, 1, col_line());
        draw_text(dc, 28, 166, L"序号", col_muted(), g_font_small);
        draw_text(dc, 88, 166, L"用户名", col_muted(), g_font_small);
        draw_text(dc, 300, 166, L"IP地址", col_muted(), g_font_small);
        draw_line(dc, 28, 190, 612, 190, 1, col_line());
        g_member_scroll = clamp_int(g_member_scroll, 0,
                                    max_int(0, member_count - 6));
        for (row = 0; row < 6 && g_member_scroll + row < member_count; row++) {
            HostMember *member = &members[g_member_scroll + row];
            int y = 202 + row * 24;
            wchar_t number[24];
            if (row % 2 == 0) {
                fill_rect(dc, 26, y - 3, 614, y + 17, col_field());
            }
            _snwprintf(number, 24, L"#%d", g_member_scroll + row + 1);
            number[23] = L'\0';
            draw_text(dc, 28, y, number, col_muted(), g_font_small);
            draw_text_clipped(dc, 88, y, 200, member->name, col_ink(),
                              g_font_small, TRUE);
            draw_text_clipped(dc, 300, y, 290, member->address, col_muted(),
                              g_font_small, TRUE);
        }
        if (!member_count) {
            draw_text_aligned(dc, 150, 220, 490, 250, L"等待其他设备加入",
                              col_muted(), g_font, DT_CENTER | DT_VCENTER);
        }
    }
    draw_button(dc, 20, 350, 178, 378,
                process_running ? L"聊天窗口已打开" : L"加入房间",
                inside(g_mouse_x, g_mouse_y, 20, 350, 178, 378),
                process_running ? 185 : 113, process_running ? 178 : 134,
                process_running ? 162 : 195, process_running);
    draw_button(dc, 190, 350, 302, 378, L"关闭房间",
                inside(g_mouse_x, g_mouse_y, 190, 350, 302, 378), 139, 61, 74,
                FALSE);
}

static void draw_chat_screen(HDC dc)
{
    WrappedLine lines[160];
    int line_count = 0;
    int i;
    int visible_lines = 13;
    int first_line;
    int line_index;
    int click_file_entry = -1;
    wchar_t title[256];
    BOOL modal_block = g_modal != MODAL_NONE;

    fill_rect(dc, 0, 0, 640, 400, col_paper_deep());
    _snwprintf(title, 256, L"%ls（%ls）",
               g_chat_room[0] ? g_chat_room : L"聊天室",
               g_chat_name[0] ? g_chat_name : L"未命名");
    title[255] = L'\0';
    draw_title_bar(dc, title, !g_host_chat_window, FALSE, TRUE,
                   g_transfer_visible);

    fill_rect(dc, 15, 50, 625, 341, col_paper());
    frame_rect(dc, 15, 50, 625, 341, col_line());
    for (i = 0; i < g_chat_count && line_count < 160; i++) {
        ChatEntry *entry = &g_chat_entries[i];
        wchar_t display[2048];
        if (entry->kind == CHAT_FILE) {
            _snwprintf(display, 2048, L"%ls:【文件分享】 %ls 点击可开始下载",
                       entry->file_sender[0] ? entry->file_sender : L"访客",
                       entry->file_name);
            display[2047] = L'\0';
        } else {
            copy_text(display, 2048, entry->text);
        }
        line_count += wrap_text(dc, display, 588, lines + line_count,
                                160 - line_count, i, entry->kind);
    }
    g_chat_scroll = clamp_int(g_chat_scroll, 0,
                              max_int(0, line_count - visible_lines));
    first_line = max_int(0, line_count - visible_lines - g_chat_scroll);
    for (line_index = 0; line_index < visible_lines &&
                         first_line + line_index < line_count;
         line_index++) {
        WrappedLine *line = &lines[first_line + line_index];
        int y = 55 + line_index * 22;
        COLORREF color = col_ink();
        if (line->continuation) {
            draw_text(dc, 20, y, L"　　", col_ink(), g_font);
        }
        if (line->kind == CHAT_SYSTEM) {
            color = rgb(138, 106, 47);
            draw_text_clipped(dc, 20, y, 590, line->text, color, g_font, FALSE);
        } else if (line->kind == CHAT_FILE) {
            BOOL hover = !modal_block &&
                         inside(g_mouse_x, g_mouse_y, 20, y - 1, 600, y + 18);
            color = hover ? col_accent_dark() : col_accent();
            draw_text_clipped(dc, 20, y, 590, line->text, color, g_font, FALSE);
            if (hover) {
                click_file_entry = line->entry_index;
            }
        } else if (line->kind == CHAT_TEXT) {
            wchar_t *colon = wcschr(line->text, L':');
            if (colon) {
                wchar_t user[256];
                size_t count = (size_t)(colon - line->text + 1);
                if (count >= 256) {
                    count = 255;
                }
                wcsncpy(user, line->text, count);
                user[count] = L'\0';
                draw_text(dc, 20, y, user, col_muted(), g_font);
                draw_text(dc, 20 + text_width(dc, user, g_font), y,
                          colon + 1, col_ink(), g_font);
            } else {
                draw_text(dc, 20, y, line->text, col_ink(), g_font);
            }
        } else {
            draw_text_clipped(dc, 20, y, 590, line->text, col_ink(), g_font,
                              FALSE);
        }
    }
    if (!line_count) {
        draw_text_aligned(dc, 50, 135, 590, 250,
                          g_server_alive
                              ? L"已连接，开始聊天吧。\n滚轮可浏览历史消息"
                              : L"正尝试联机至房间。\n\n如果长时间没有响应，请返回后重连",
                          col_muted(), g_font, DT_CENTER | DT_VCENTER);
    }
    if (line_count > visible_lines) {
        int track = 282;
        int thumb = max_int(28, track * visible_lines / line_count);
        int max_scroll = line_count - visible_lines;
        int thumb_y =
            55 + (track - thumb) * (max_scroll - g_chat_scroll) / max_scroll;
        fill_rect(dc, 615, 55, 621, 337, col_paper_deep());
        fill_rect(dc, 615, thumb_y, 621, thumb_y + thumb, col_accent());
    }
    draw_notice(dc);

    fill_rect(dc, 8, 352, 630, 386, col_field());
    frame_rect(dc, 8, 352, 630, 386, col_line());
    {
        int input_right = g_chat_file_enabled ? 499 : 529;
        int text_left = 14;
        int available = input_right - text_left - 2;
        size_t start = 0;
        const wchar_t *shown = g_chat_input;
        while (shown[start] &&
               text_width(dc, shown + start, g_font) > available) {
            start++;
        }
        shown += start;
        draw_text(dc, text_left, 360, shown, col_ink(), g_font);
        if (!modal_block && ((GetTickCount() / 500) & 1) == 0) {
            int cursor_x = text_left + text_width(dc, shown, g_font);
            draw_line(dc, cursor_x, 360, cursor_x, 378, 1, col_ink());
        }
        /* Match textbox_fns' default one-pixel black control outline. */
        frame_rect(dc, 11, 355, input_right, 383, RGB(0, 0, 0));
    }
    if (g_chat_file_enabled) {
        BOOL hover = !modal_block &&
                     inside(g_mouse_x, g_mouse_y, 500, 352, 534, 386);
        fill_rect(dc, 506, 357, 530, 381, hover ? col_hover() : col_paper());
        frame_rect(dc, 506, 357, 530, 381,
                   hover ? col_accent() : col_line());
        draw_line(dc, 513, 369, 523, 369, 2,
                  hover ? col_accent_dark() : col_ink());
        draw_line(dc, 518, 364, 518, 374, 2,
                  hover ? col_accent_dark() : col_ink());
    }
    draw_button(dc, 536, 354, 628, 384, L"发送",
                !modal_block &&
                    inside(g_mouse_x, g_mouse_y, 536, 354, 628, 384),
                61, 86, 160, FALSE);

    if (g_modal == MODAL_FILE_CONFIRM) {
        wchar_t prompt[512];
        _snwprintf(prompt, 512,
                   L"文件：%ls\n只下载你信任的文件，不要运行来源不明的程序",
                   g_pending_file_name);
        prompt[511] = L'\0';
        {
            RECT all = {0, 0, 640, 400};
            HBRUSH brush = CreateSolidBrush(col_ink());
            HBRUSH old;
            HDC overlay = CreateCompatibleDC(dc);
            HBITMAP bitmap = CreateCompatibleBitmap(dc, 640, 400);
            HBITMAP old_bitmap = (HBITMAP)SelectObject(overlay, bitmap);
            old = (HBRUSH)SelectObject(overlay, brush);
            FillRect(overlay, &all, brush);
            SelectObject(overlay, old);
            AlphaBlend(dc, 0, 0, 640, 400, overlay, 0, 0, 640, 400,
                       (BLENDFUNCTION){AC_SRC_OVER, 0, 90, 0});
            SelectObject(overlay, old_bitmap);
            DeleteObject(bitmap);
            DeleteDC(overlay);
            DeleteObject(brush);
        }
        fill_rect(dc, 110, 110, 530, 292, col_paper());
        frame_rect(dc, 110, 110, 530, 292, col_line());
        draw_text(dc, 134, 132, L"可执行文件警告", col_ink(), g_font_bold);
        draw_text(dc, 134, 168, L"文件：", col_muted(), g_font);
        draw_text_clipped(dc, 180, 168, 320, g_pending_file_name, col_ink(),
                          g_font, TRUE);
        draw_text(dc, 134, 196, L"只下载你信任的文件，不要运行来源不明的程序",
                  col_muted(), g_font_small);
        draw_button(dc, 330, 246, 410, 282, L"确定",
                    inside(g_mouse_x, g_mouse_y, 330, 246, 410, 282), 61, 86,
                    160, FALSE);
        draw_button(dc, 425, 246, 505, 282, L"取消",
                    inside(g_mouse_x, g_mouse_y, 425, 246, 505, 282), 238, 238,
                    230, FALSE);
    } else if (g_modal == MODAL_CHAT_NAME) {
        draw_name_dialog(dc, L"设置昵称", L"请输入你的昵称（不能为空）");
    } else if (g_modal == MODAL_CHAT_INFO) {
        unsigned seconds =
            (GetTickCount() - g_connect_time) / 1000;
        wchar_t lines_info[7][512];
        int line = 0;
        RECT all = {0, 0, 640, 400};
        HBRUSH shade = CreateSolidBrush(col_ink());
        HBRUSH old;
        HDC overlay = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, 640, 400);
        HBITMAP old_bitmap = (HBITMAP)SelectObject(overlay, bitmap);
        old = (HBRUSH)SelectObject(overlay, shade);
        FillRect(overlay, &all, shade);
        SelectObject(overlay, old);
        AlphaBlend(dc, 0, 0, 640, 400, overlay, 0, 0, 640, 400,
                   (BLENDFUNCTION){AC_SRC_OVER, 0, 165, 0});
        SelectObject(overlay, old_bitmap);
        DeleteObject(bitmap);
        DeleteDC(overlay);
        DeleteObject(shade);
        fill_rect(dc, 90, 70, 550, 350, col_paper());
        frame_rect(dc, 90, 70, 550, 350, col_line());
        draw_text(dc, 110, 86, L"房间信息", col_ink(), g_font_bold);
        draw_line(dc, 106, 114, 534, 114, 1, col_line());
        _snwprintf(lines_info[line++], 512, L"房间名称: %ls",
                   g_chat_room[0] ? g_chat_room : L"聊天室");
        _snwprintf(lines_info[line++], 512, L"房间标识: %ls",
                   g_chat_room_id[0] ? g_chat_room_id : g_chat_server);
        _snwprintf(lines_info[line++], 512, L"服务器地址: %ls:%u",
                   g_chat_server, (unsigned)g_chat_port);
        _snwprintf(lines_info[line++], 512, L"当前在线: %d 人",
                   max_int(1, g_online_count));
        _snwprintf(lines_info[line++], 512, L"我的昵称: %ls",
                   g_chat_name[0] ? g_chat_name : L"未命名");
        _snwprintf(lines_info[line++], 512, L"连接状态: %ls",
                   g_server_alive ? L"已连接"
                                  : L"服务器无响应，发送已暂停");
        _snwprintf(lines_info[line++], 512, L"已连接时长: %02u分%02u秒",
                   seconds / 60, seconds % 60);
        for (line = 0; line < 7; line++) {
            lines_info[line][511] = L'\0';
            draw_text_clipped(dc, 110, 128 + line * 22, 420, lines_info[line],
                              col_ink(), g_font, TRUE);
        }
        draw_button(dc, 270, 300, 370, 332, L"关闭",
                    inside(g_mouse_x, g_mouse_y, 270, 300, 370, 332), 75, 78,
                    95, FALSE);
    } else if (g_modal == MODAL_TRANSFER) {
        RECT all = {0, 0, 640, 400};
        HBRUSH shade = CreateSolidBrush(col_ink());
        HBRUSH old;
        HDC overlay = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, 640, 400);
        HBITMAP old_bitmap = (HBITMAP)SelectObject(overlay, bitmap);
        old = (HBRUSH)SelectObject(overlay, shade);
        FillRect(overlay, &all, shade);
        SelectObject(overlay, old);
        AlphaBlend(dc, 0, 0, 640, 400, overlay, 0, 0, 640, 400,
                   (BLENDFUNCTION){AC_SRC_OVER, 0, 72, 0});
        SelectObject(overlay, old_bitmap);
        DeleteObject(bitmap);
        DeleteDC(overlay);
        DeleteObject(shade);
        fill_rect(dc, 286, 48, 622, 196, col_paper());
        frame_rect(dc, 286, 48, 622, 196, col_line());
        draw_text(dc, 302, 60, L"文件传输", col_ink(), g_font_bold);
        {
            wchar_t label[128];
            _snwprintf(label, 128, L"%ls  %u%%",
                       g_transfer_upload ? L"上传" : L"下载",
                       g_transfer_percent);
            label[127] = L'\0';
            draw_text(dc, 302, 90, label, col_accent(), g_font);
        }
        draw_text_aligned(dc, 420, 92, 606, 114, g_transfer_status,
                          col_muted(), g_font_small, DT_RIGHT | DT_VCENTER);
        draw_text_clipped(dc, 302, 114, 300, g_transfer_name, col_ink(), g_font,
                          TRUE);
        draw_button(dc, 546, 156, 606, 184, L"关闭",
                    inside(g_mouse_x, g_mouse_y, 546, 156, 606, 184), 75, 78,
                    95, FALSE);
    } else if (g_modal == MODAL_ROOM_CLOSED) {
        RECT all = {0, 0, 640, 400};
        HBRUSH shade = CreateSolidBrush(col_ink());
        HBRUSH old;
        HDC overlay = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, 640, 400);
        HBITMAP old_bitmap = (HBITMAP)SelectObject(overlay, bitmap);
        old = (HBRUSH)SelectObject(overlay, shade);
        FillRect(overlay, &all, shade);
        SelectObject(overlay, old);
        AlphaBlend(dc, 0, 0, 640, 400, overlay, 0, 0, 640, 400,
                   (BLENDFUNCTION){AC_SRC_OVER, 0, 122, 0});
        SelectObject(overlay, old_bitmap);
        DeleteObject(bitmap);
        DeleteDC(overlay);
        DeleteObject(shade);
        fill_rect(dc, 110, 110, 530, 292, col_paper());
        frame_rect(dc, 110, 110, 530, 292, col_line());
        draw_text(dc, 134, 132, L"房间已关闭", col_ink(), g_font_bold);
        draw_text(dc, 134, 174, g_closed_message, col_muted(), g_font);
        draw_text(dc, 134, 204,
                  g_host_chat_window ? L"点击确认后将关闭当前窗口"
                                     : L"点击确认后将返回房间列表",
                  col_muted(), g_font_small);
        draw_button(dc, 270, 244, 370, 276, L"确认",
                    inside(g_mouse_x, g_mouse_y, 270, 244, 370, 276), 61, 86,
                    160, FALSE);
    }
    (void)click_file_entry;
}

static void paint_window(HDC target)
{
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, g_width, g_height);
    HBITMAP old = (HBITMAP)SelectObject(dc, bitmap);
    int mouse_x = g_mouse_x;
    int mouse_y = g_mouse_y;
    /* Modal dialogs must block hover state on the page underneath them. */
    if (g_modal != MODAL_NONE && g_screen != SCR_CHAT) {
        g_mouse_x = g_mouse_y = -1;
    }
    switch (g_screen) {
    case SCR_MAIN:
        draw_main_screen(dc);
        break;
    case SCR_SETTINGS:
        draw_settings_screen(dc);
        break;
    case SCR_DISCOVER:
        draw_discover_screen(dc);
        break;
    case SCR_SERVER:
        draw_server_screen(dc);
        break;
    case SCR_CHAT:
        draw_chat_screen(dc);
        break;
    default:
        fill_rect(dc, 0, 0, 640, 400, col_paper_deep());
        break;
    }
    g_mouse_x = mouse_x;
    g_mouse_y = mouse_y;
    if (g_screen != SCR_CHAT && g_modal == MODAL_CREATE_NAME) {
        draw_name_dialog(dc, L"创建聊天室",
                         L"请为聊天室取一个名称（不能为空）");
    } else if (g_screen == SCR_DISCOVER &&
               g_modal == MODAL_JOIN_ADDRESS) {
        draw_name_dialog(dc, L"手动连接",
                         L"输入 IP 或 IP:端口（如 192.168.5.10:6510）");
    } else if (g_screen == SCR_DISCOVER &&
               g_modal == MODAL_JOIN_NAME) {
        draw_name_dialog(dc, L"加入聊天室",
                         L"请输入你的昵称（不能为空）");
    } else if (g_screen == SCR_SERVER &&
               g_modal == MODAL_SERVER_JOIN) {
        draw_name_dialog(dc, L"加入房间",
                         L"请输入房主昵称，留空默认使用「房主」");
    } else if (g_screen == SCR_SERVER &&
               g_modal == MODAL_SERVER_CLOSE) {
        draw_modal_shade(dc);
        fill_rect(dc, 150, 170, 490, 322, col_paper());
        frame_rect(dc, 150, 170, 490, 322, col_line());
        draw_text(dc, 174, 190, L"关闭房间", col_ink(), g_font_bold);
        draw_text(dc, 174, 224, L"返回主界面将关闭服务器进程，",
                  col_muted(), g_font_small);
        draw_text(dc, 174, 246, L"并断开所有在线连接。是否继续？",
                  col_muted(), g_font_small);
        draw_button(dc, 270, 272, 370, 304, L"关闭并返回",
                    inside(g_mouse_x, g_mouse_y, 270, 272, 370, 304), 139, 61,
                    74, FALSE);
        draw_button(dc, 378, 272, 478, 304, L"取消",
                    inside(g_mouse_x, g_mouse_y, 378, 272, 478, 304), 238, 238,
                    230, FALSE);
    }
    if (g_settings_status[0] &&
        (LONG)(g_settings_status_until - GetTickCount()) <= 0) {
        g_settings_status[0] = L'\0';
    }
    BitBlt(target, 0, 0, g_width, g_height, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

static void discard_events(void)
{
    AppEvent *event;
    while ((event = app_take_event()) != NULL) {
        free(event->text);
        free(event->aux);
        free(event);
    }
}

static void retire_client(void)
{
    if (g_client && g_retired_count < MAX_RETIRED_CLIENTS) {
        g_retired[g_retired_count++] = g_client;
    }
    g_client = NULL;
}

static void stop_client(void)
{
    if (g_client) {
        client_stop(g_client);
        retire_client();
    }
    discard_events();
}

static wchar_t *active_input_buffer(void)
{
    if (g_screen == SCR_CHAT && g_modal == MODAL_NONE) {
        return g_chat_input;
    }
    switch (g_modal) {
    case MODAL_CREATE_NAME:
    case MODAL_JOIN_ADDRESS:
    case MODAL_JOIN_NAME:
    case MODAL_SERVER_JOIN:
    case MODAL_CHAT_NAME:
        return g_popup_input;
    default:
        return NULL;
    }
}

static int active_input_limit(void)
{
    if (g_screen == SCR_CHAT && g_modal == MODAL_NONE) {
        return 2047;
    }
    switch (g_modal) {
    case MODAL_CREATE_NAME:
        return 30;
    case MODAL_JOIN_ADDRESS:
        return 64;
    default:
        return 15;
    }
}

static void input_append(const wchar_t *text)
{
    wchar_t *buffer = active_input_buffer();
    size_t current;
    size_t addition;
    int limit = active_input_limit();
    if (!buffer || !text) {
        return;
    }
    current = wcslen(buffer);
    addition = wcslen(text);
    if (current >= (size_t)limit) {
        return;
    }
    if (addition > (size_t)limit - current) {
        addition = (size_t)limit - current;
    }
    wcsncat(buffer, text, addition);
    if (g_modal == MODAL_CREATE_NAME || g_modal == MODAL_JOIN_ADDRESS ||
        g_modal == MODAL_JOIN_NAME || g_modal == MODAL_SERVER_JOIN ||
        g_modal == MODAL_CHAT_NAME) {
        g_popup_error[0] = L'\0';
    }
}

static void input_backspace(void)
{
    wchar_t *buffer = active_input_buffer();
    size_t length;
    if (!buffer) {
        return;
    }
    length = wcslen(buffer);
    if (!length) {
        return;
    }
    length--;
    if (length && buffer[length] >= 0xDC00 && buffer[length] <= 0xDFFF &&
        length > 0 && buffer[length - 1] >= 0xD800 &&
        buffer[length - 1] <= 0xDBFF) {
        length--;
    }
    buffer[length] = L'\0';
}

static void input_paste(void)
{
    HGLOBAL memory;
    const wchar_t *text;
    if (!active_input_buffer() || !OpenClipboard(g_window)) {
        return;
    }
    memory = GetClipboardData(CF_UNICODETEXT);
    text = memory ? (const wchar_t *)GlobalLock(memory) : NULL;
    if (text) {
        wchar_t clean[2048];
        size_t source = 0;
        size_t target = 0;
        while (text[source] && target + 1 < 2048) {
            if (text[source] != L'\r' && text[source] != L'\n') {
                clean[target++] = text[source];
            }
            source++;
        }
        clean[target] = L'\0';
        input_append(clean);
        GlobalUnlock(memory);
    }
    CloseClipboard();
    InvalidateRect(g_window, NULL, FALSE);
}

static void reset_discovery_state(void)
{
    g_discovery_scroll = 0;
    g_popup_input[0] = L'\0';
    g_popup_error[0] = L'\0';
}

static void start_chat_connection(const wchar_t *nickname,
                                  wchar_t error[256])
{
    wchar_t *raw = cr_sanitize_nickname(nickname);
    RoomClient *client;
    if (!raw || !raw[0]) {
        free(raw);
        copy_text(error, 256, L"昵称不能为空");
        return;
    }
    clear_chat_entries();
    g_chat_input[0] = L'\0';
    g_server_alive = TRUE;
    g_connect_time = GetTickCount();
    client = client_connect(g_target_host, g_target_port, raw);
    if (!client) {
        free(raw);
        copy_text(error, 256, L"无法连接到该房间，请重试");
        return;
    }
    g_client = client;
    copy_text(g_chat_name, 64, raw);
    free(raw);
    g_screen = SCR_CHAT;
    g_modal = MODAL_NONE;
    g_popup_error[0] = L'\0';
    discard_events();
    SetWindowTextW(g_window, L"ChatRoom");
}

static void submit_create_name(void)
{
    wchar_t trimmed[128];
    wchar_t error[256] = L"";
    wchar_t *room;
    copy_text(trimmed, 128, g_popup_input);
    cr_trim_wide(trimmed);
    if (!trimmed[0]) {
        copy_text(g_popup_error, 256, L"名称不能为空");
        return;
    }
    room = cr_sanitize_room_name(trimmed);
    if (!room) {
        copy_text(g_popup_error, 256, L"内存不足");
        return;
    }
    g_host = host_start(room, 6510, g_files_default, error, 256);
    if (!g_host) {
        copy_text(g_popup_error, 256, error[0] ? error : L"无法创建房间");
        free(room);
        return;
    }
    copy_text(g_server_room, 160, room);
    free(room);
    g_modal = MODAL_NONE;
    g_popup_input[0] = L'\0';
    g_server_tab = 0;
    g_member_scroll = 0;
    g_screen = SCR_SERVER;
}

static void submit_join_address(void)
{
    wchar_t buffer[128];
    wchar_t host[256];
    wchar_t *colon;
    unsigned long port = 6510;
    copy_text(buffer, 128, g_popup_input);
    cr_trim_wide(buffer);
    if (!buffer[0]) {
        copy_text(g_popup_error, 256, L"IP 不能为空");
        return;
    }
    copy_text(host, 256, buffer);
    colon = wcsrchr(host, L':');
    if (colon) {
        wchar_t *end = NULL;
        *colon++ = L'\0';
        port = wcstoul(colon, &end, 10);
        if (end == colon || *end || port < 1 || port > 65535) {
            copy_text(g_popup_error, 256, L"端口无效（1-65535）");
            return;
        }
    }
    cr_trim_wide(host);
    if (!host[0]) {
        copy_text(g_popup_error, 256, L"IP 不能为空");
        return;
    }
    copy_text(g_target_host, 256, host);
    g_target_port = (unsigned short)port;
    copy_text(g_discovery_room, 160, L"手动连接");
    {
        wchar_t id[64];
        _snwprintf(id, 64, L"%ls:%lu", host, port);
        id[63] = L'\0';
        copy_text(g_discovery_id, 32, id);
    }
    g_modal = MODAL_JOIN_NAME;
    g_popup_input[0] = L'\0';
    g_popup_error[0] = L'\0';
}

static void submit_join_name(void)
{
    wchar_t error[256] = L"";
    copy_text(g_chat_room, 160, g_discovery_room);
    copy_text(g_chat_room_id, 32, g_discovery_id);
    copy_text(g_chat_server, 256, g_target_host);
    g_chat_port = g_target_port;
    start_chat_connection(g_popup_input, error);
    if (error[0]) {
        copy_text(g_popup_error, 256, error);
    }
}

static void refresh_host_process_state(void)
{
    if (g_host_chat_process &&
        WaitForSingleObject(g_host_chat_process, 0) != WAIT_TIMEOUT) {
        CloseHandle(g_host_chat_process);
        g_host_chat_process = NULL;
    }
}

static void submit_server_join(void)
{
    wchar_t exe[MAX_PATH];
    wchar_t encoded[512];
    wchar_t command[MAX_PATH + 700];
    wchar_t *name;
    char *utf8;
    char *percent;
    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    refresh_host_process_state();
    if (g_host_chat_process) {
        g_modal = MODAL_NONE;
        return;
    }
    name = cr_sanitize_nickname(g_popup_input[0] ? g_popup_input : L"房主");
    if (!name || !name[0]) {
        free(name);
        copy_text(g_popup_error, 256, L"昵称不能为空");
        return;
    }
    utf8 = cr_wide_to_utf8(name);
    percent = cr_percent_encode(utf8);
    free(utf8);
    free(name);
    if (!percent) {
        copy_text(g_popup_error, 256, L"内存不足");
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, percent, -1, encoded, 512);
    free(percent);
    encoded[511] = L'\0';
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    _snwprintf(command, MAX_PATH + 700,
               L"\"%ls\" --host-chat 127.0.0.1 6510 %ls", exe, encoded);
    command[MAX_PATH + 699] = L'\0';
    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    memset(&process, 0, sizeof(process));
    if (!CreateProcessW(exe, command, NULL, NULL, FALSE, 0, NULL, NULL,
                        &startup, &process)) {
        copy_text(g_popup_error, 256, L"无法启动本机聊天窗口");
        return;
    }
    CloseHandle(process.hThread);
    g_host_chat_process = process.hProcess;
    g_modal = MODAL_NONE;
    g_popup_input[0] = L'\0';
}

static void close_host_and_return_main(void)
{
    refresh_host_process_state();
    if (g_host) {
        host_stop(g_host);
        g_host = NULL;
    }
    discard_events();
    g_server_room[0] = L'\0';
    g_modal = MODAL_NONE;
    g_screen = SCR_MAIN;
}

static wchar_t *file_part_name(const wchar_t *path)
{
    wchar_t *name = cr_path_basename(path);
    return name ? name : _wcsdup(L"文件");
}

static void begin_upload(void)
{
    OPENFILENAMEW dialog;
    wchar_t path[MAX_PATH] = L"";
    wchar_t initial_directory[MAX_PATH] = L"";
    wchar_t *name;
    memset(&dialog, 0, sizeof(dialog));
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = g_window;
    dialog.lpstrFilter = L"所有文件 (*.*)\0*.*\0\0";
    GetCurrentDirectoryW(MAX_PATH, initial_directory);
    dialog.lpstrInitialDir = initial_directory;
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&dialog)) {
        return;
    }
    name = file_part_name(path);
    copy_text(g_transfer_name, 160, name);
    copy_text(g_transfer_status, 160, L"等待服务器分配上传通道");
    g_transfer_upload = TRUE;
    g_transfer_percent = 0;
    g_transfer_visible = TRUE;
    g_transfer_attention = TRUE;
    free(name);
    if (!client_upload_file(g_client, path)) {
        copy_text(g_transfer_status, 160, L"无法开始上传");
    }
}

static const UiFile *find_file_meta(const wchar_t *id)
{
    int index = find_ui_file(id);
    return index >= 0 ? &g_ui_files[index] : NULL;
}

static BOOL dangerous_file_name(const wchar_t *name)
{
    static const wchar_t *extensions[] = {
        L".exe", L".bat", L".cmd", L".scr", L".msi",
        L".apk", L".js", L".vbs", L".lnk"
    };
    const wchar_t *dot = wcsrchr(name, L'.');
    size_t i;
    if (!dot) {
        return FALSE;
    }
    for (i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++) {
        if (!_wcsicmp(dot, extensions[i])) {
            return TRUE;
        }
    }
    return FALSE;
}

static void choose_download(const wchar_t *file_id, const wchar_t *file_name,
                            uint64_t file_size)
{
    OPENFILENAMEW dialog;
    wchar_t path[MAX_PATH];
    const UiFile *meta = find_file_meta(file_id);
    copy_text(path, MAX_PATH, file_name);
    memset(&dialog, 0, sizeof(dialog));
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = g_window;
    dialog.lpstrFilter = L"所有文件 (*.*)\0*.*\0\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetSaveFileNameW(&dialog)) {
        return;
    }
    copy_text(g_transfer_name, 160, file_name);
    copy_text(g_transfer_status, 160, L"正在连接下载通道");
    g_transfer_upload = FALSE;
    g_transfer_percent = 0;
    g_transfer_visible = TRUE;
    g_transfer_attention = TRUE;
    client_download_file(g_client, file_id, path, file_size,
                         meta ? meta->hash : L"");
}

static void start_download(const ChatEntry *entry, BOOL confirmed)
{
    if (!g_client || !entry || entry->kind != CHAT_FILE) {
        return;
    }
    if (dangerous_file_name(entry->file_name) && !confirmed) {
        copy_text(g_pending_file_id, 32, entry->file_id);
        copy_text(g_pending_file_name, 160, entry->file_name);
        g_pending_file_size = entry->file_size;
        g_modal = MODAL_FILE_CONFIRM;
        return;
    }
    choose_download(entry->file_id, entry->file_name, entry->file_size);
}

static void send_chat_input(void)
{
    wchar_t payload[2300];
    if (!g_client || !g_server_alive || !g_chat_input[0]) {
        return;
    }
    if (!client_send_chat(g_client, g_chat_input)) {
        ui_notice(L"消息过长或连接已断开", 2200);
        return;
    }
    _snwprintf(payload, 2300, L"%ls:%ls", g_chat_name, g_chat_input);
    payload[2299] = L'\0';
    copy_text(g_pending_echo, 2048, payload);
    g_pending_echo_valid = TRUE;
    add_chat_entry(payload, CHAT_TEXT);
    g_chat_input[0] = L'\0';
}

static void handle_room_closed(const wchar_t *message)
{
    copy_text(g_closed_message, 256,
              message && message[0] ? message : L"房间已经关闭");
    g_server_alive = FALSE;
    if (g_client) {
        client_stop(g_client);
        retire_client();
    }
    g_modal = MODAL_ROOM_CLOSED;
}

static void confirm_room_closed(void)
{
    g_modal = MODAL_NONE;
    if (g_host_chat_window) {
        DestroyWindow(g_window);
        return;
    }
    clear_chat_entries();
    reset_discovery_state();
    if (!g_discovery) {
        g_discovery = discovery_start();
    }
    g_screen = SCR_DISCOVER;
}

static void return_from_chat(void)
{
    stop_client();
    clear_chat_entries();
    reset_discovery_state();
    g_transfer_visible = FALSE;
    g_transfer_attention = FALSE;
    g_modal = MODAL_NONE;
    if (!g_discovery) {
        g_discovery = discovery_start();
    }
    g_screen = SCR_DISCOVER;
}

static void remove_ui_file_event(const wchar_t *id)
{
    int index = find_ui_file(id);
    int i;
    if (index < 0) {
        return;
    }
    for (i = index; i + 1 < g_ui_file_count; i++) {
        g_ui_files[i] = g_ui_files[i + 1];
    }
    g_ui_file_count--;
}

static void add_file_event(const wchar_t *metadata, const wchar_t *display)
{
    wchar_t *copy = _wcsdup(metadata ? metadata : L"");
    wchar_t *first;
    wchar_t *second;
    int index;
    UiFile *file;
    ChatEntry *entry;
    if (!copy) {
        return;
    }
    first = wcschr(copy, L'|');
    if (!first) {
        free(copy);
        return;
    }
    *first++ = L'\0';
    second = wcschr(first, L'|');
    if (!second) {
        free(copy);
        return;
    }
    *second++ = L'\0';
    index = find_ui_file(copy);
    if (index < 0) {
        if (g_ui_file_count >= MAX_UI_FILES) {
            free(copy);
            return;
        }
        index = g_ui_file_count++;
    }
    file = &g_ui_files[index];
    memset(file, 0, sizeof(*file));
    copy_text(file->id, 32, copy);
    copy_text(file->display, 512, display);
    file->size = _wcstoui64(first, NULL, 10);
    copy_text(file->hash, 65, second);
    parse_file_display(display, file->name, file->sender);
    if (g_chat_count == MAX_CHAT_ENTRIES) {
        memmove(g_chat_entries, g_chat_entries + 1,
                (MAX_CHAT_ENTRIES - 1) * sizeof(ChatEntry));
        g_chat_count--;
    }
    entry = &g_chat_entries[g_chat_count++];
    memset(entry, 0, sizeof(*entry));
    entry->kind = CHAT_FILE;
    copy_text(entry->file_id, 32, file->id);
    copy_text(entry->file_name, 160, file->name);
    copy_text(entry->file_sender, 64,
              file->sender[0] ? file->sender : L"访客");
    entry->file_size = file->size;
    g_chat_scroll = 0;
    free(copy);
}

static void drain_events(void)
{
    AppEvent *event;
    while ((event = app_take_event()) != NULL) {
        if (g_screen == SCR_CHAT) {
            switch (event->type) {
            case EV_STATUS:
                if (event->text && event->text[0]) {
                    ui_notice(event->text, 2600);
                }
                break;
            case EV_CHAT:
                if (event->text) {
                    if (g_pending_echo_valid &&
                        !wcscmp(g_pending_echo, event->text)) {
                        g_pending_echo_valid = FALSE;
                    } else if (wcsstr(event->text, L"已加入") ||
                               wcsstr(event->text, L"已离开")) {
                        add_chat_entry(event->text, CHAT_SYSTEM);
                    } else if (wcschr(event->text, L':')) {
                        add_chat_entry(event->text, CHAT_TEXT);
                    } else {
                        add_chat_entry(event->text, CHAT_OTHER);
                    }
                }
                break;
            case EV_COUNT:
                g_online_count = (int)event->value;
                g_server_alive = TRUE;
                break;
            case EV_ROOM_INFO:
                g_chat_file_enabled = event->value != 0;
                if (!g_chat_file_enabled) {
                    ui_notice(L"此房间未开启文件分享", 2200);
                }
                break;
            case EV_FILE:
                add_file_event(event->aux, event->text);
                break;
            case EV_FILE_REMOVE:
                if (event->aux) {
                    remove_ui_file_event(event->aux);
                }
                break;
            case EV_NAME_ERROR:
                copy_text(g_popup_input, 4096,
                          g_chat_name[0] ? g_chat_name : L"");
                copy_text(g_popup_error, 256,
                          event->text ? event->text : L"昵称被拒绝");
                g_modal = MODAL_CHAT_NAME;
                break;
            case EV_DISCONNECTED:
                handle_room_closed(event->text);
                break;
            case EV_TRANSFER:
                if (event->text) {
                    copy_text(g_transfer_name, 160, event->text);
                }
                if (event->aux) {
                    copy_text(g_transfer_status, 160, event->aux);
                }
                g_transfer_upload = (event->value & 0x10000U) != 0;
                g_transfer_percent = (unsigned)(event->value & 0xFFFFU);
                g_transfer_visible = TRUE;
                g_transfer_attention = g_modal != MODAL_TRANSFER;
                break;
            default:
                break;
            }
        } else if (event->type == EV_STATUS && event->text &&
                   g_screen == SCR_DISCOVER) {
            ui_notice(event->text, 2600);
        }
        free(event->text);
        free(event->aux);
        free(event);
    }
    if (g_window) {
        InvalidateRect(g_window, NULL, FALSE);
    }
}

static ChatEntry *chat_file_at_point(int x, int y)
{
    HDC dc = GetDC(g_window);
    WrappedLine lines[160];
    int line_count = 0;
    int i;
    int visible = 13;
    int first;
    int row;
    ChatEntry *result = NULL;
    for (i = 0; i < g_chat_count && line_count < 160; i++) {
        ChatEntry *entry = &g_chat_entries[i];
        wchar_t display[2048];
        if (entry->kind == CHAT_FILE) {
            _snwprintf(display, 2048, L"%ls:【文件分享】 %ls 点击可开始下载",
                       entry->file_sender[0] ? entry->file_sender : L"访客",
                       entry->file_name);
            display[2047] = L'\0';
        } else {
            copy_text(display, 2048, entry->text);
        }
        line_count += wrap_text(dc, display, 588, lines + line_count,
                                160 - line_count, i, entry->kind);
    }
    first = max_int(0, line_count - visible - g_chat_scroll);
    for (row = 0; row < visible && first + row < line_count; row++) {
        int line_index = first + row;
        int line_y = 55 + row * 22;
        if (lines[line_index].kind == CHAT_FILE &&
            inside(x, y, 20, line_y - 1, 600, line_y + 18)) {
            result = &g_chat_entries[lines[line_index].entry_index];
            break;
        }
    }
    ReleaseDC(g_window, dc);
    return result;
}

static void close_modal(void)
{
    switch (g_modal) {
    case MODAL_CREATE_NAME:
        g_modal = MODAL_NONE;
        g_screen = SCR_MAIN;
        break;
    case MODAL_JOIN_ADDRESS:
    case MODAL_SERVER_JOIN:
    case MODAL_FILE_CONFIRM:
        g_modal = MODAL_NONE;
        break;
    case MODAL_JOIN_NAME:
        g_modal = MODAL_NONE;
        break;
    case MODAL_CHAT_NAME:
        return_from_chat();
        break;
    case MODAL_SERVER_CLOSE:
    case MODAL_CHAT_INFO:
    case MODAL_TRANSFER:
        g_modal = MODAL_NONE;
        break;
    case MODAL_ROOM_CLOSED:
        confirm_room_closed();
        break;
    default:
        break;
    }
    g_popup_input[0] = L'\0';
    g_popup_error[0] = L'\0';
}

static void modal_ok(void)
{
    switch (g_modal) {
    case MODAL_CREATE_NAME:
        submit_create_name();
        break;
    case MODAL_JOIN_ADDRESS:
        submit_join_address();
        break;
    case MODAL_JOIN_NAME:
        submit_join_name();
        break;
    case MODAL_SERVER_JOIN:
        submit_server_join();
        break;
    case MODAL_SERVER_CLOSE:
        close_host_and_return_main();
        break;
    case MODAL_CHAT_NAME: {
        wchar_t *clean = cr_sanitize_nickname(g_popup_input);
        if (!clean || !clean[0]) {
            copy_text(g_popup_error, 256, L"昵称不能为空");
        } else if (!client_register_name(g_client, clean)) {
            copy_text(g_popup_error, 256, L"连接不可用");
        } else {
            copy_text(g_chat_name, 64, clean);
            g_modal = MODAL_NONE;
            g_popup_error[0] = L'\0';
        }
        free(clean);
        break;
    }
    case MODAL_FILE_CONFIRM: {
        int i;
        ChatEntry copy;
        memset(&copy, 0, sizeof(copy));
        copy.kind = CHAT_FILE;
        copy_text(copy.file_id, 32, g_pending_file_id);
        copy_text(copy.file_name, 160, g_pending_file_name);
        copy.file_size = g_pending_file_size;
        g_modal = MODAL_NONE;
        for (i = 0; i < g_chat_count; i++) {
            if (g_chat_entries[i].kind == CHAT_FILE &&
                !wcscmp(g_chat_entries[i].file_id, copy.file_id)) {
                start_download(&g_chat_entries[i], TRUE);
                break;
            }
        }
        break;
    }
    case MODAL_ROOM_CLOSED:
        confirm_room_closed();
        break;
    default:
        break;
    }
}

static void open_manual_connect(void)
{
    g_popup_input[0] = L'\0';
    g_popup_error[0] = L'\0';
    g_modal = MODAL_JOIN_ADDRESS;
}

static void open_join_name(const DiscoveryRoom *room)
{
    copy_text(g_target_host, 256, room->address);
    g_target_port = room->port;
    copy_text(g_discovery_room, 160, room->name);
    {
        wchar_t endpoint[96];
        _snwprintf(endpoint, 96, L"%ls:%u", room->address,
                   (unsigned)room->port);
        endpoint[95] = L'\0';
        copy_text(g_discovery_id, 32, endpoint);
    }
    g_popup_input[0] = L'\0';
    g_popup_error[0] = L'\0';
    g_modal = MODAL_JOIN_NAME;
}

static void handle_discovery_click(int x, int y)
{
    DiscoveryRoom rooms[DISCOVERY_MAX_ROOMS];
    int count = discovered_rooms(rooms);
    int row;
    if (inside(x, y, 8, 4, 34, 30)) {
        discovery_stop(g_discovery);
        g_discovery = NULL;
        g_screen = SCR_MAIN;
        return;
    }
    if (inside(x, y, 42, 4, 68, 30)) {
        ui_notice(L"已刷新", 1200);
        return;
    }
    if (inside(x, y, 528, 5, 632, 30)) {
        open_manual_connect();
        return;
    }
    for (row = 0; row < 6 && g_discovery_scroll + row < count; row++) {
        int item_y = 40 + row * 56;
        if (inside(x, y, 522, item_y + 11, 606, item_y + 45)) {
            open_join_name(&rooms[g_discovery_scroll + row]);
            return;
        }
    }
}

static void handle_settings_click(int x, int y)
{
    if (inside(x, y, 8, 4, 34, 30)) {
        settings_save();
        g_screen = SCR_MAIN;
        return;
    }
    if (inside(x, y, 44, 48, 156, 82)) {
        g_settings_tab = 0;
        return;
    }
    if (inside(x, y, 164, 48, 276, 82)) {
        g_settings_tab = 1;
        return;
    }
    if (g_settings_tab == 0 && inside(x, y, 48, 180, 592, 222)) {
        g_files_default = !g_files_default;
        settings_save();
        copy_text(g_settings_status, 256,
                  g_files_default ? L"新建房间将开启文件分享"
                                  : L"新建房间将关闭文件分享");
        g_settings_status_until = GetTickCount() + 1800;
        return;
    }
    if (g_settings_tab == 0 && inside(x, y, 460, 286, 592, 320)) {
        cr_clear_room_cache();
        copy_text(g_settings_status, 256, L"房间临时文件已清理");
        g_settings_status_until = GetTickCount() + 2200;
        return;
    }
    if (g_settings_tab == 1 && inside(x, y, 64, 320, 220, 354)) {
        const wchar_t *url = L"https://github.com/NuoeZin/ChatRoom";
        if (OpenClipboard(g_window)) {
            size_t bytes = (wcslen(url) + 1) * sizeof(wchar_t);
            HGLOBAL memory;
            EmptyClipboard();
            memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (memory) {
                void *target = GlobalLock(memory);
                memcpy(target, url, bytes);
                GlobalUnlock(memory);
                SetClipboardData(CF_UNICODETEXT, memory);
            }
            CloseClipboard();
        }
        copy_text(g_settings_status, 256, L"GitHub 地址已复制");
        g_settings_status_until = GetTickCount() + 1800;
    }
}

static void handle_server_click(int x, int y)
{
    if (inside(x, y, 8, 4, 34, 30)) {
        g_modal = MODAL_SERVER_CLOSE;
        return;
    }
    if (inside(x, y, 20, 72, 132, 106)) {
        g_server_tab = 0;
        return;
    }
    if (inside(x, y, 140, 72, 252, 106)) {
        g_server_tab = 1;
        return;
    }
    refresh_host_process_state();
    if (!g_host_chat_process && inside(x, y, 20, 350, 178, 378)) {
        g_popup_input[0] = L'\0';
        g_popup_error[0] = L'\0';
        g_modal = MODAL_SERVER_JOIN;
        return;
    }
    if (inside(x, y, 190, 350, 302, 378)) {
        g_modal = MODAL_SERVER_CLOSE;
    }
}

static void handle_chat_click(int x, int y)
{
    ChatEntry *file_entry;
    if (inside(x, y, 562, 5, 594, 35) && g_transfer_visible) {
        g_modal = MODAL_TRANSFER;
        g_transfer_attention = FALSE;
        {
            unsigned percent;
            BOOL upload;
            client_transfer_state(&percent, &upload);
            if (g_transfer_percent != percent) {
                g_transfer_percent = percent;
            }
            g_transfer_upload = upload;
        }
        return;
    }
    if (inside(x, y, 600, 5, 632, 35)) {
        g_modal = MODAL_CHAT_INFO;
        return;
    }
    if (inside(x, y, 8, 4, 34, 30) && !g_host_chat_window) {
        return_from_chat();
        return;
    }
    if (inside(x, y, 536, 354, 628, 384)) {
        send_chat_input();
        return;
    }
    if (g_chat_file_enabled && inside(x, y, 500, 352, 534, 386)) {
        begin_upload();
        return;
    }
    file_entry = chat_file_at_point(x, y);
    if (file_entry) {
        start_download(file_entry, FALSE);
    }
}

static void handle_click(int x, int y)
{
    if (g_modal != MODAL_NONE) {
        BOOL name_dialog = g_modal == MODAL_CREATE_NAME ||
                           g_modal == MODAL_JOIN_ADDRESS ||
                           g_modal == MODAL_JOIN_NAME ||
                           g_modal == MODAL_SERVER_JOIN ||
                           g_modal == MODAL_CHAT_NAME;
        BOOL confirm_dialog = g_modal == MODAL_FILE_CONFIRM;
        if ((name_dialog || confirm_dialog) &&
            inside(x, y, 330, 246, 410, 282)) {
            modal_ok();
            return;
        }
        if ((name_dialog || confirm_dialog) &&
            inside(x, y, 425, 246, 505, 282)) {
            close_modal();
            return;
        }
        if (g_modal == MODAL_SERVER_CLOSE) {
            if (inside(x, y, 270, 272, 370, 304)) {
                close_host_and_return_main();
            } else if (inside(x, y, 378, 272, 478, 304)) {
                g_modal = MODAL_NONE;
            }
            return;
        }
        if (g_modal == MODAL_CHAT_INFO && inside(x, y, 270, 300, 370, 332)) {
            g_modal = MODAL_NONE;
            return;
        }
        if (g_modal == MODAL_TRANSFER && inside(x, y, 546, 156, 606, 184)) {
            g_modal = MODAL_NONE;
            return;
        }
        if (g_modal == MODAL_ROOM_CLOSED && inside(x, y, 270, 244, 370, 276)) {
            confirm_room_closed();
        }
        return;
    }
    switch (g_screen) {
    case SCR_MAIN:
        if (inside(x, y, 592, 4, 636, 36)) {
            g_settings_tab = 0;
            g_screen = SCR_SETTINGS;
        } else if (inside(x, y, 135, 250, 295, 295)) {
            g_popup_input[0] = L'\0';
            g_popup_error[0] = L'\0';
            g_screen = SCR_SERVER;
            g_modal = MODAL_CREATE_NAME;
        } else if (inside(x, y, 345, 250, 505, 295)) {
            reset_discovery_state();
            if (!g_discovery) {
                g_discovery = discovery_start();
            }
            g_screen = SCR_DISCOVER;
        }
        break;
    case SCR_SETTINGS:
        handle_settings_click(x, y);
        break;
    case SCR_DISCOVER:
        handle_discovery_click(x, y);
        break;
    case SCR_SERVER:
        handle_server_click(x, y);
        break;
    case SCR_CHAT:
        handle_chat_click(x, y);
        break;
    }
}

static void handle_key_down(WPARAM key)
{
    if ((GetKeyState(VK_CONTROL) & 0x8000) && key == 'V') {
        input_paste();
        return;
    }
    if (key == VK_RETURN) {
        if (g_modal != MODAL_NONE &&
            g_modal != MODAL_CHAT_INFO &&
            g_modal != MODAL_TRANSFER) {
            modal_ok();
        } else if (g_screen == SCR_CHAT && g_modal == MODAL_NONE) {
            send_chat_input();
        }
        return;
    }
    if (key == VK_ESCAPE) {
        if (g_modal != MODAL_NONE) {
            close_modal();
        } else if (g_screen == SCR_SETTINGS) {
            settings_save();
            g_screen = SCR_MAIN;
        } else if (g_screen == SCR_DISCOVER) {
            discovery_stop(g_discovery);
            g_discovery = NULL;
            g_screen = SCR_MAIN;
        } else if (g_screen == SCR_SERVER && g_host) {
            g_modal = MODAL_SERVER_CLOSE;
        } else if (g_screen == SCR_CHAT && !g_host_chat_window) {
            return_from_chat();
        }
        return;
    }
    if (key == VK_BACK) {
        input_backspace();
    }
    InvalidateRect(g_window, NULL, FALSE);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message,
                                    WPARAM w_param, LPARAM l_param)
{
    switch (message) {
    case WM_CREATE:
        g_window = window;
        SetTimer(window, 1, 120, NULL);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        paint_window(dc);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_MOUSEMOVE:
        g_mouse_x = GET_X_LPARAM(l_param);
        g_mouse_y = GET_Y_LPARAM(l_param);
        InvalidateRect(window, NULL, FALSE);
        return 0;
    case WM_MOUSELEAVE:
        g_mouse_x = g_mouse_y = -1;
        InvalidateRect(window, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        g_mouse_x = GET_X_LPARAM(l_param);
        g_mouse_y = GET_Y_LPARAM(l_param);
        handle_click(g_mouse_x, g_mouse_y);
        InvalidateRect(window, NULL, FALSE);
        return 0;
    case WM_MOUSEWHEEL: {
        POINT point;
        int steps = GET_WHEEL_DELTA_WPARAM(w_param) / WHEEL_DELTA;
        point.x = GET_X_LPARAM(l_param);
        point.y = GET_Y_LPARAM(l_param);
        ScreenToClient(window, &point);
        if (g_screen == SCR_CHAT && g_modal == MODAL_NONE &&
            inside(point.x, point.y, 15, 50, 625, 341)) {
            g_chat_scroll += steps * 3;
        } else if (g_screen == SCR_SERVER && g_modal == MODAL_NONE &&
                   g_server_tab == 1 &&
                   inside(point.x, point.y, 10, 114, 630, 338)) {
            g_member_scroll -= steps * 2;
        } else if (g_screen == SCR_DISCOVER && g_modal == MODAL_NONE &&
                   inside(point.x, point.y, 20, 40, 620, 380)) {
            g_discovery_scroll -= steps;
        }
        InvalidateRect(window, NULL, FALSE);
        return 0;
    }
    case WM_CHAR: {
        wchar_t ch = (wchar_t)w_param;
        if (ch >= 32 && ch != 127) {
            wchar_t append[2] = {ch, L'\0'};
            input_append(append);
            InvalidateRect(window, NULL, FALSE);
        }
        return 0;
    }
    case WM_KEYDOWN:
        handle_key_down(w_param);
        return 0;
    case WM_TIMER:
        if (w_param == 1) {
            refresh_host_process_state();
            InvalidateRect(window, NULL, FALSE);
            return 0;
        }
        break;
    case APP_WM_NETWORK_EVENT:
        drain_events();
        return 0;
    case WM_CLOSE:
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        KillTimer(window, 1);
        if (g_client) {
            client_stop(g_client);
            retire_client();
        }
        discard_events();
        if (g_host) {
            host_stop(g_host);
            g_host = NULL;
        }
        discovery_stop(g_discovery);
        g_discovery = NULL;
        if (g_host_chat_process) {
            CloseHandle(g_host_chat_process);
            g_host_chat_process = NULL;
        }
        app_shutdown_events();
        if (g_font) DeleteObject(g_font);
        if (g_font_bold) DeleteObject(g_font_bold);
        if (g_font_small) DeleteObject(g_font_small);
        if (g_about_bitmap) DeleteObject(g_about_bitmap);
        if (g_background_brush) DeleteObject(g_background_brush);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

static void parse_automatic_client(const wchar_t *command_line)
{
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(command_line, &argc);
    int i;
    if (!argv) {
        return;
    }
    for (i = 1; i < argc; i++) {
        if (!wcscmp(argv[i], L"--host-chat") ||
            !wcscmp(argv[i], L"--auto-join")) {
            BOOL host_chat = !wcscmp(argv[i], L"--host-chat");
            if (i + 3 < argc) {
                copy_text(g_target_host, 256, argv[i + 1]);
                g_target_port = (unsigned short)_wtoi(argv[i + 2]);
                if (!g_target_port) {
                    g_target_port = 6510;
                }
                {
                    char *argument_utf8 = cr_wide_to_utf8(argv[i + 3]);
                    wchar_t *decoded =
                        cr_percent_decode(argument_utf8 ? argument_utf8 : "");
                    copy_text(g_popup_input, 4096,
                              decoded ? decoded : argv[i + 3]);
                    free(argument_utf8);
                    free(decoded);
                }
                g_host_chat_window = host_chat;
                g_auto_client = TRUE;
                copy_text(g_discovery_room, 160,
                          host_chat ? L"本机聊天室" : L"聊天室");
                copy_text(g_discovery_id, 32, g_target_host);
                copy_text(g_chat_room, 160, g_discovery_room);
                copy_text(g_chat_room_id, 32, g_discovery_id);
                copy_text(g_chat_server, 256, g_target_host);
                g_chat_port = g_target_port;
            }
            break;
        }
    }
    LocalFree(argv);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line,
                    int show_command)
{
    WNDCLASSEXW window_class;
    RECT rectangle;
    HWND window;
    MSG message;
    WSADATA winsock;
    wchar_t error[256] = L"";

    (void)previous;
    g_instance = instance;
    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0) {
        MessageBoxW(NULL, L"无法初始化 Winsock", L"ChatRoom",
                    MB_OK | MB_ICONERROR);
        return 1;
    }
    settings_load();
    (void)command_line;
    parse_automatic_client(GetCommandLineW());
    g_font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
    g_font_bold = CreateFontW(-15, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
    g_font_small = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
    g_about_bitmap = (HBITMAP)LoadImageW(
        instance, MAKEINTRESOURCEW(IDB_ABOUT_IMAGE), IMAGE_BITMAP, 0, 0,
        LR_CREATEDIBSECTION);
    if (g_about_bitmap) {
        BITMAP bitmap;
        if (GetObjectW(g_about_bitmap, sizeof(bitmap), &bitmap)) {
            g_about_bitmap_width = bitmap.bmWidth;
            g_about_bitmap_height = bitmap.bmHeight;
        }
    }
    g_background_brush = CreateSolidBrush(col_paper_deep());
    memset(&window_class, 0, sizeof(window_class));
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hIcon =
        LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON));
    window_class.hIconSm = window_class.hIcon;
    window_class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    window_class.hbrBackground = g_background_brush;
    window_class.lpszClassName = L"ChatRoomNativeWindow";
    if (!RegisterClassExW(&window_class)) {
        WSACleanup();
        return 1;
    }
    SetRect(&rectangle, 0, 0, 640, 400);
    AdjustWindowRectEx(&rectangle,
                       WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                           WS_MINIMIZEBOX,
                       FALSE, 0);
    window = CreateWindowExW(
        0, window_class.lpszClassName, L"ChatRoom",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, rectangle.right - rectangle.left,
        rectangle.bottom - rectangle.top, NULL, NULL, instance, NULL);
    if (!window) {
        WSACleanup();
        return 1;
    }
    app_set_target(window);
    ShowWindow(window, show_command);
    UpdateWindow(window);
    if (g_auto_client) {
        g_screen = SCR_CHAT;
        start_chat_connection(g_popup_input, error);
        if (error[0]) {
            if (g_host_chat_window) {
                handle_room_closed(error);
            } else {
                g_screen = SCR_DISCOVER;
                g_discovery = discovery_start();
                ui_notice(error, 3000);
            }
        }
    }

    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    WSACleanup();
    return (int)message.wParam;
}
