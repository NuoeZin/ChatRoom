draw_set_color(ui_paper_deep());
draw_rectangle(0, 0, room_width, room_height, false);
var modal_block = room_closed_active || info_active || auth_active
    || naming_active || file_confirm_active || transfer_panel_active;
draw_set_color(ui_bar());
draw_rectangle(0, 0, 640, ui_title_bar_height(), false);

var back = ui_back_rect();
var back_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
    back[0], back[1], back[2], back[3]);
if (!host_chat_window) draw_ui_back_button(back_hover);

var room_display = client_room_name;
if (!is_string(room_display) || room_display == "") {
    room_display = "聊天室";
}
var user_display = name;
if (!is_string(user_display) || user_display == "") {
    user_display = "未命名";
}

var title_text = room_display + "（" + user_display + "）";
var title_max_w = host_chat_window ? 600 : 540;
if (string_width_mixed(title_text, font_mc, font1) > title_max_w) {
    while (string_length(title_text) > 0 &&
           string_width_mixed(title_text + "...", font_mc, font1) > title_max_w) {
        title_text = string_delete(title_text, string_length(title_text), 1);
    }
    title_text += "...";
}

draw_set_font(font1);
draw_set_color(ui_paper());
draw_set_halign(fa_left);
draw_set_valign(fa_top);
draw_text_mixed(host_chat_window ? 14 : 44, 10, title_text, font_mc, font1, 20);

if (transfer_button_visible) {
    var transfer_rect = ui_chat_transfer_rect();
    var transfer_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
        transfer_rect[0], transfer_rect[1],
        transfer_rect[2], transfer_rect[3]);
    draw_ui_transfer_button(transfer_hover, transfer_attention);
}

var more_rect = ui_chat_more_rect();
var more_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
    more_rect[0], more_rect[1], more_rect[2], more_rect[3]);
draw_ui_more_button(more_hover);

draw_set_color(ui_paper());
draw_rectangle(15, 50, 625, 341, false);
draw_set_color(ui_line());
draw_rectangle(15, 50, 625, 341, true);

chat_file_click_rects = [];
var display_lines = [];
if (ds_exists(Talkstr_list, ds_type_list)) {
    var message_count = ds_list_size(Talkstr_list);
    var first_message = max(0, message_count - 300);
    for (var i = first_message; i < message_count; i++) {
        var message = Talkstr_list[| i];
        var kind = 4;
        var display_text = message;
        var file_id = "";
        var file_name = "";
        var file_size = 0;

        if (string_starts_with(message, "&file=")) {
            var fields = string_split(
                string_copy(message, 7, string_length(message) - 6), "|"
            );
            if (array_length(fields) >= 4) {
                file_id = fields[0];
                file_name = url_decode_utf8(fields[1]);
                file_size = real(fields[2]);
                var file_sender = url_decode_utf8(fields[3]);
                display_text = file_sender + ":【文件分享】 " + file_name
                             + " 点击可开始下载";
                kind = 3;
            }
        } else if (string_starts_with(message, "&coly=")) {
            display_text = string_copy(message, 7, string_length(message) - 6);
            kind = 1;
        } else if (string_pos(":", message) > 0) {
            kind = 2;
        }

        var continuation_indent = string_width_mixed("　　", font_mc, font1);
        var wrapped = chat_wrap_text(display_text, 588, continuation_indent);
        for (var li = 0; li < array_length(wrapped); li++) {
            var wrapped_text = wrapped[li];
            if (li > 0) wrapped_text = "　　" + wrapped_text;
            array_push(display_lines, {
                text: wrapped_text,
                kind: (li == 0) ? kind : (kind == 3 ? 3 : 4),
                file_id: file_id,
                file_name: file_name,
                file_size: file_size
            });
        }
    }
}

var visible_lines = 13;
var max_scroll = max(0, array_length(display_lines) - visible_lines);
chat_scroll = clamp(chat_scroll, 0, max_scroll);
var first_line = max(0, array_length(display_lines) - visible_lines - chat_scroll);
for (var line_idx = 0; line_idx < visible_lines; line_idx++) {
    var index = first_line + line_idx;
    if (index >= array_length(display_lines)) break;
    var item = display_lines[index];
    var y_pos = 55 + line_idx * 22;
    if (item.text == "") continue;

    var line_rect = [18, y_pos - 1, 612, y_pos + 17];
    var line_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
        line_rect[0], line_rect[1], line_rect[2], line_rect[3]);

    if (item.kind == 1) {
        draw_set_color(make_color_rgb(138, 106, 47));
        draw_text_mixed(20, y_pos, item.text, font_mc, font1, 20);
    } else if (item.kind == 3) {
        draw_set_color(line_hover ? ui_accent_dark() : ui_accent());
        draw_text_mixed(20, y_pos, item.text, font_mc, font1, 20);
        var underline_width = string_width_mixed(item.text, font_mc, font1);
        array_push(chat_file_click_rects, [
            20, y_pos, 20 + underline_width, y_pos + 17,
            item.file_id, item.file_name, item.file_size
        ]);
    } else if (item.kind == 2) {
        var colon_pos = string_pos(":", item.text);
        if (colon_pos > 0) {
            var user_part = string_copy(item.text, 1, colon_pos);
            var body_part = string_copy(
                item.text, colon_pos + 1, string_length(item.text) - colon_pos
            );
            draw_set_color(ui_muted());
            draw_text_mixed(20, y_pos, user_part, font_mc, font1, 20);
            var user_width = string_width_mixed(user_part, font_mc, font1);
            draw_set_color(ui_ink());
            draw_text_mixed(20 + user_width, y_pos, body_part, font_mc, font1, 20);
        } else {
            draw_set_color(ui_ink());
            draw_text_mixed(20, y_pos, item.text, font_mc, font1, 20);
        }
    } else {
        draw_set_color(ui_ink());
        draw_text_mixed(20, y_pos, item.text, font_mc, font1, 20);
    }
}

if (array_length(display_lines) == 0) {
    draw_set_color(ui_muted());
    draw_set_halign(fa_center);
    draw_set_valign(fa_middle);
    draw_text_mixed(320, 180, server_alive
        ? "已连接，开始聊天吧。\n滚轮可浏览历史消息"
        : "正尝试联机至房间。\n\n如果长时间没有响应，请返回后重连",
        font_mc, font1, 20);
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
}

if (max_scroll > 0) {
    draw_set_color(ui_paper_deep());
    draw_simple_rounded_rect(615, 55, 621, 337, 3, false);
    var track_h = 282;
    var thumb_h = max(28, track_h * visible_lines / array_length(display_lines));
    var thumb_y = 55 + (track_h - thumb_h) * (max_scroll - chat_scroll) / max_scroll;
    draw_set_color(ui_accent());
    draw_simple_rounded_rect(615, thumb_y, 621, thumb_y + thumb_h, 3, false);
}

draw_set_color(ui_ink());

draw_ui_notice();

if (file_confirm_active) {
    var file_confirm_rects = ui_name_dialog_rects();
    var confirm_ok_hover = point_in_rectangle(mouse_x, mouse_y,
        file_confirm_rects.ok[0], file_confirm_rects.ok[1],
        file_confirm_rects.ok[2], file_confirm_rects.ok[3]);
    var confirm_cancel_hover = point_in_rectangle(mouse_x, mouse_y,
        file_confirm_rects.cancel[0], file_confirm_rects.cancel[1],
        file_confirm_rects.cancel[2], file_confirm_rects.cancel[3]);
    draw_ui_confirm_dialog("可执行文件警告",
        "文件：" + file_confirm_name
        + "\n\n只下载你信任的文件，不要运行来源不明的程序",
        confirm_ok_hover, confirm_cancel_hover);
}

// 输入框自身绘制边框，这里只铺统一底色
draw_set_color(ui_field());
draw_simple_rounded_rect(8, 352, 630, 386, 8, false);

if (file_enabled) {
    var file_rect = ui_chat_file_rect();
    var file_visual = ui_chat_file_visual_rect();
    var file_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
        file_rect[0], file_rect[1], file_rect[2], file_rect[3]);
    draw_set_color(file_hover ? ui_hover() : ui_paper());
    draw_rectangle(file_visual[0], file_visual[1],
                   file_visual[2], file_visual[3], false);
    draw_set_color(file_hover ? ui_accent() : ui_line());
    draw_rectangle(file_visual[0], file_visual[1],
                   file_visual[2], file_visual[3], true);
    var plus_x = (file_visual[0] + file_visual[2]) * 0.5;
    var plus_y = (file_visual[1] + file_visual[3]) * 0.5;
    draw_set_color(file_hover ? ui_accent_dark() : ui_ink());
    draw_line_width(plus_x - 5, plus_y, plus_x + 5, plus_y, 2);
    draw_line_width(plus_x, plus_y - 5, plus_x, plus_y + 5, 2);
}

var send_rect = ui_chat_send_rect();
var send_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
    send_rect[0], send_rect[1], send_rect[2], send_rect[3]);
draw_ui_button(send_rect[0], send_rect[1], send_rect[2], send_rect[3],
               "发送", send_hover, 61, 86, 160);

if (transfer_panel_active) {
    draw_set_alpha(0.28);
    draw_set_color(ui_ink());
    draw_rectangle(0, 0, 640, 400, false);
    draw_set_alpha(1);

    var panel = ui_transfer_panel_rect();
    draw_set_color(ui_paper());
    draw_rectangle(panel[0], panel[1], panel[2], panel[3], false);
    draw_set_color(ui_line());
    draw_rectangle(panel[0], panel[1], panel[2], panel[3], true);

    draw_set_color(ui_ink());
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
    draw_text_mixed(panel[0] + 16, panel[1] + 12,
        "文件传输", font_mc, font1, 20);

    var transfer_percent = 0;
    if (transfer_type == "upload") {
        transfer_percent = upload_completed
            ? 100 : floor(upload_sent_bytes * 100 / max(1, upload_size));
    } else {
        transfer_percent = download_completed
            ? 100 : floor(download_received * 100 / max(1, download_size));
    }
    transfer_percent = clamp(transfer_percent, 0, 100);

    var type_label = transfer_type == "upload" ? "上传" : "下载";
    draw_set_color(ui_accent());
    draw_text_mixed(panel[0] + 16, panel[1] + 42,
        type_label + "  " + string(transfer_percent) + "%",
        font_mc, font1, 20);

    draw_set_color(ui_muted());
    draw_set_halign(fa_right);
    draw_text_mixed(panel[2] - 16, panel[1] + 42,
        transfer_status_text, font_mc, font1, 18);
    draw_set_halign(fa_left);

    var transfer_name = transfer_type == "upload" ? upload_name : download_name;
    var shown_name = transfer_name;
    while (string_length(shown_name) > 0
        && string_width_mixed(shown_name, font_mc, font1) > panel[2] - panel[0] - 32) {
        shown_name = string_delete(shown_name, string_length(shown_name), 1);
    }
    if (shown_name != transfer_name) shown_name += "...";
    draw_set_color(ui_ink());
    draw_text_mixed(panel[0] + 16, panel[1] + 66,
        shown_name, font_mc, font1, 20);

    var close_rect = ui_transfer_close_rect();
    var close_hover = point_in_rectangle(mouse_x, mouse_y,
        close_rect[0], close_rect[1], close_rect[2], close_rect[3]);
    draw_ui_button(close_rect[0], close_rect[1],
        close_rect[2], close_rect[3], "关闭", close_hover, 75, 78, 95);

    draw_set_color(ui_ink());
    draw_set_alpha(1);
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
}

if (auth_active) {
    var auth_rects = ui_name_dialog_rects();
    var auth_ok_hover = point_in_rectangle(mouse_x, mouse_y,
        auth_rects.ok[0], auth_rects.ok[1], auth_rects.ok[2], auth_rects.ok[3]);
    var auth_cancel_hover = point_in_rectangle(mouse_x, mouse_y,
        auth_rects.cancel[0], auth_rects.cancel[1],
        auth_rects.cancel[2], auth_rects.cancel[3]);
    draw_ui_name_dialog("房间密码", "该房间需要密码，输入后加入",
        string_repeat("*", string_length(auth_text)), auth_error,
        auth_ok_hover, auth_cancel_hover);
}

if (naming_active) {
    var rects = ui_name_dialog_rects();
    var ok_hover = point_in_rectangle(mouse_x, mouse_y,
        rects.ok[0], rects.ok[1], rects.ok[2], rects.ok[3]);
    var cancel_hover = point_in_rectangle(mouse_x, mouse_y,
        rects.cancel[0], rects.cancel[1], rects.cancel[2], rects.cancel[3]);
    draw_ui_name_dialog("设置昵称", "请输入你的昵称（不能为空）",
                        name_text, name_error, ok_hover, cancel_hover);
}

if (info_active) {
    draw_set_alpha(0.65);
    draw_set_color(c_black);
    draw_rectangle(0, 0, 640, 400, false);
    draw_set_alpha(1.0);

    var px1 = 90;
    var py1 = 70;
    var px2 = 550;
    var py2 = 350;

    draw_set_color(ui_paper());
    draw_rectangle(px1, py1, px2, py2, false);
    draw_set_color(ui_line());
    draw_rectangle(px1, py1, px2, py2, true);

    draw_set_font(font1);
    draw_set_color(ui_ink());
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
    draw_text_mixed(px1 + 20, py1 + 16, "房间信息", font_mc, font1, 20);

    draw_set_color(ui_line());
    draw_line(px1 + 16, py1 + 44, px2 - 16, py1 + 44);

    var info_room = client_room_name;
    if (!is_string(info_room) || info_room == "") info_room = "聊天室";
    if (string_length(info_room) > 20) info_room = string_copy(info_room, 1, 20) + "...";

    var info_id = client_room_id;
    if (!is_string(info_id) || info_id == "") {
        info_id = client_connect_server + ":" + string_format(client_connect_port, 1, 0);
    }

    var info_server = client_connect_server;
    if (client_connect_port != 6510) {
        info_server += ":" + string_format(client_connect_port, 1, 0);
    }

    var info_user = name;
    if (!is_string(info_user) || info_user == "") info_user = "未命名";

    var connected_seconds = max(0, (current_time - connect_time) / 1000);
    var connected_min = floor(connected_seconds / 60);
    var connected_sec = floor(connected_seconds % 60);

    var info_lines = [
        "房间名称: " + info_room,
        "房间标识: " + info_id,
        "服务器地址: " + info_server,
        "当前在线: " + string(max(1, online_count)) + " 人",
        "我的昵称: " + info_user,
        "连接状态: " + (server_alive ? "已连接" : "服务器无响应，发送已暂停"),
        "已连接时长: " + string_format(connected_min, 2, 0) + "分" + string_format(connected_sec, 2, 0) + "秒"
    ];

    var line_y = py1 + 58;
    for (var li = 0; li < array_length(info_lines); li++) {
        draw_text_mixed(px1 + 20, line_y + li * 22, info_lines[li], font_mc, font1, 22);
    }

    var close_rect = ui_info_close_rect();
    var close_hover = point_in_rectangle(mouse_x, mouse_y,
        close_rect[0], close_rect[1], close_rect[2], close_rect[3]);
    draw_ui_button(close_rect[0], close_rect[1], close_rect[2], close_rect[3],
                   "关闭", close_hover, 75, 78, 95);

    draw_set_color(ui_ink());
    draw_set_alpha(1);
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
}

if (room_closed_active) {
    draw_set_alpha(0.48);
    draw_set_color(ui_ink());
    draw_rectangle(0, 0, 640, 400, false);
    draw_set_alpha(1);

    draw_set_color(ui_paper());
    draw_rectangle(110, 110, 530, 292, false);
    draw_set_color(ui_line());
    draw_rectangle(110, 110, 530, 292, true);

    draw_set_color(ui_ink());
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
    draw_text_mixed(134, 132, "房间已关闭", font_mc, font1, 22);
    draw_set_color(ui_muted());
    draw_text_mixed(134, 174, room_closed_message, font_mc, font1, 20);
    draw_text_mixed(134, 204,
        host_chat_window
            ? "点击确认后将关闭当前窗口"
            : "点击确认后将返回房间列表",
        font_mc, font1, 18);

    var closed_ok = ui_room_closed_ok_rect();
    var closed_hover = point_in_rectangle(mouse_x, mouse_y,
        closed_ok[0], closed_ok[1], closed_ok[2], closed_ok[3]);
    draw_ui_button(closed_ok[0], closed_ok[1],
        closed_ok[2], closed_ok[3],
        "确认", closed_hover, 61, 86, 160);
}

draw_set_color(ui_ink());
draw_set_alpha(1);
