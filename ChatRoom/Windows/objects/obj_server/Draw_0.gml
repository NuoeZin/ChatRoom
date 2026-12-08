draw_set_font(font1);

if (naming_active) {
    draw_set_color(ui_paper_deep());
    draw_rectangle(0, 0, 640, 400, false);
    var naming_rects = ui_name_dialog_rects();
    var naming_ok = point_in_rectangle(mouse_x, mouse_y,
        naming_rects.ok[0], naming_rects.ok[1],
        naming_rects.ok[2], naming_rects.ok[3]);
    var naming_cancel = point_in_rectangle(mouse_x, mouse_y,
        naming_rects.cancel[0], naming_rects.cancel[1],
        naming_rects.cancel[2], naming_rects.cancel[3]);
    draw_ui_name_dialog("创建聊天室", "请为聊天室取一个名称（不能为空）",
        name_text, name_error, naming_ok, naming_cancel);
    exit;
}

draw_set_color(ui_paper_deep());
draw_rectangle(0, 0, room_width, room_height, false);
var modal_block = naming_active || room_modal != 0 || room_closing;
draw_set_color(ui_bar());
draw_rectangle(0, 0, room_width, ui_title_bar_height(), false);
var back_rect = ui_back_rect();
var back_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
    back_rect[0], back_rect[1], back_rect[2], back_rect[3]);
draw_ui_back_button(back_hover);

var member_rows = [];
for (var member_i = 0; member_i < ds_list_size(name_list); member_i++) {
    if (name_list[| member_i] != "") {
        array_push(member_rows, [name_list[| member_i], ip_list[| member_i]]);
    }
}
var user_count = array_length(member_rows);
var uptime_seconds = (current_time - room_start_time) / 1000;
var uptime_str =
    string_format(floor(uptime_seconds / 3600), 2, 0) + ":"
    + string_format(floor((uptime_seconds % 3600) / 60), 2, 0) + ":"
    + string_format(floor(uptime_seconds % 60), 2, 0);

draw_set_color(ui_paper());
draw_set_halign(fa_left);
draw_text_mixed(44, 10, servername, font_mc, font1, 20);
draw_set_color(ui_bar_sub());
draw_set_halign(fa_right);
draw_text_mixed(626, 10, "ONLINE " + string(user_count), font_mc, font1, 18);

var room_tabs = [
    [room_info_tab_rect, "房间信息"],
    [room_members_tab_rect, "成员列表"]
];
for (var tab_i = 0; tab_i < 2; tab_i++) {
    var tr = room_tabs[tab_i][0];
    var selected = room_tab == tab_i;
    var hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
        tr[0], tr[1], tr[2], tr[3]);
    draw_set_color(selected ? ui_accent() : (hover ? ui_hover() : ui_paper()));
    draw_rectangle(tr[0], tr[1], tr[2], tr[3], false);
    draw_set_color(selected ? ui_accent_dark() : ui_line());
    draw_rectangle(tr[0], tr[1], tr[2], tr[3], true);
    draw_set_color(selected ? ui_paper() : ui_ink());
    draw_set_halign(fa_center);
    draw_set_valign(fa_middle);
    draw_text_mixed((tr[0] + tr[2]) * 0.5, (tr[1] + tr[3]) * 0.5,
        room_tabs[tab_i][1], font_mc, font1, 20);
}

draw_set_color(ui_paper());
draw_rectangle(10, 114, 630, 338, false);
draw_set_color(ui_line());
draw_rectangle(10, 114, 630, 338, true);
draw_set_halign(fa_left);
draw_set_valign(fa_top);

if (room_tab == 0) {
    draw_set_color(ui_accent());
    draw_text_mixed(28, 128, "房间概况", font_mc, font1, 20);
    draw_set_halign(fa_right);
    draw_set_color(ui_muted());
    draw_text_mixed(612, 128, "运行时间 " + uptime_str, font_mc, font1, 18);
    draw_set_halign(fa_left);
    draw_set_color(ui_line());
    draw_line(28, 154, 612, 154);

    var row_y = 170;
    var gap = 28;
    draw_set_color(ui_muted());
    draw_text_mixed(28, row_y, "房间名称", font_mc, font1, 20);
    draw_set_color(ui_ink());
    draw_text_mixed(142, row_y, servername, font_mc, font1, 20);

    row_y += gap;
    draw_set_color(ui_muted());
    draw_text_mixed(28, row_y, "房间标识", font_mc, font1, 20);
    draw_set_color(ui_ink());
    draw_text_mixed(142, row_y, room_id, font_mc, font1, 20);

    row_y += gap;
    draw_set_color(ui_muted());
    draw_text_mixed(28, row_y, "本机连接", font_mc, font1, 20);
    draw_set_color(ui_ink());
    draw_text_mixed(142, row_y, "127.0.0.1:6510", font_mc, font1, 20);

    row_y += gap;
    draw_set_color(ui_muted());
    draw_text_mixed(28, row_y, "当前在线", font_mc, font1, 20);
    draw_set_color(ui_ink());
    draw_text_mixed(142, row_y, string(user_count) + " 人", font_mc, font1, 20);

    row_y += gap;
    draw_set_color(ui_muted());
    draw_text_mixed(28, row_y, "文件功能", font_mc, font1, 20);
    draw_set_color(global.settings_file_enabled ? ui_accent() : ui_muted());
    draw_text_mixed(142, row_y,
        global.settings_file_enabled ? "已开启" : "已关闭", font_mc, font1, 20);

    row_y += gap;
    draw_set_color(ui_muted());
    draw_text_mixed(28, row_y, "运行状态", font_mc, font1, 20);
    draw_set_color(ui_accent());
    draw_text_mixed(142, row_y, "房间已开启", font_mc, font1, 20);

} else {
    draw_set_color(ui_accent());
    draw_text_mixed(28, 128, "在线成员 / " + string(user_count), font_mc, font1, 20);
    draw_set_color(ui_line());
    draw_line(28, 154, 612, 154);

    var table_y = 166;
    draw_set_color(ui_muted());
    draw_text_mixed(28, table_y, "序号", font_mc, font1, 18);
    draw_text_mixed(88, table_y, "用户名", font_mc, font1, 18);
    draw_text_mixed(300, table_y, "IP地址", font_mc, font1, 18);
    draw_set_color(ui_line());
    draw_line(28, table_y + 24, 612, table_y + 24);

    var visible_rows = 6;
    var max_row = max(0, user_count - visible_rows);
    member_scroll_row = clamp(member_scroll_row, 0, max_row);
    for (var row_i = 0; row_i < visible_rows; row_i++) {
        var member_idx = member_scroll_row + row_i;
        if (member_idx >= user_count) break;
        var roster_y = table_y + 36 + row_i * 24;
        if (row_i % 2 == 0) {
            draw_set_color(ui_field());
            draw_rectangle(26, roster_y - 3, 614, roster_y + 17, false);
        }
        draw_set_color(ui_muted());
        draw_text_mixed(28, roster_y, "#" + string(member_idx + 1), font_mc, font1, 18);
        draw_set_color(ui_ink());
        draw_text_mixed(88, roster_y, member_rows[member_idx][0], font_mc, font1, 18);
        draw_set_color(ui_muted());
        draw_text_mixed(300, roster_y, member_rows[member_idx][1], font_mc, font1, 18);
    }
    if (user_count == 0) {
        draw_set_color(ui_muted());
        draw_set_halign(fa_center);
        draw_text_mixed(320, 230, "等待其他设备加入", font_mc, font1, 20);
        draw_set_halign(fa_left);
    }
}

var join_disabled = host_window_count > 0 || host_window_launch_pending;
var join_hover = !modal_block && !join_disabled && point_in_rectangle(mouse_x, mouse_y,
    join_room_rect[0], join_room_rect[1],
    join_room_rect[2], join_room_rect[3]);
draw_ui_button(join_room_rect[0], join_room_rect[1],
    join_room_rect[2], join_room_rect[3],
    join_disabled ? "聊天窗口已打开" : "加入房间",
    join_hover, join_disabled ? 185 : 113,
    join_disabled ? 178 : 134, join_disabled ? 162 : 195);

var close_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
    close_room_rect[0], close_room_rect[1],
    close_room_rect[2], close_room_rect[3]);
draw_ui_button(close_room_rect[0], close_room_rect[1],
    close_room_rect[2], close_room_rect[3],
    "关闭房间", close_hover, 139, 61, 74);
draw_set_color(ui_ink());
draw_set_alpha(1);
draw_set_valign(fa_top);

if (room_modal == 1) {
    draw_set_alpha(0.35);
    draw_set_color(ui_ink());
    draw_rectangle(0, 0, 640, 400, false);
    draw_set_alpha(1);
    draw_set_color(ui_paper());
    draw_rectangle(150, 170, 490, 322, false);
    draw_set_color(ui_line());
    draw_rectangle(150, 170, 490, 322, true);
    draw_set_color(ui_ink());
    draw_set_halign(fa_left);
    draw_text_mixed(174, 190, "关闭房间", font_mc, font1, 22);
    draw_set_color(ui_muted());
    draw_text_mixed(174, 224,
        "返回主界面将关闭服务器进程，\n"
        + "并断开所有在线连接。是否继续？",
        font_mc, font1, 18);
    var confirm_ok_hover = point_in_rectangle(mouse_x, mouse_y,
        room_confirm_ok_rect[0], room_confirm_ok_rect[1],
        room_confirm_ok_rect[2], room_confirm_ok_rect[3]);
    var confirm_cancel_hover = point_in_rectangle(mouse_x, mouse_y,
        room_confirm_cancel_rect[0], room_confirm_cancel_rect[1],
        room_confirm_cancel_rect[2], room_confirm_cancel_rect[3]);
    draw_ui_button(room_confirm_ok_rect[0], room_confirm_ok_rect[1],
        room_confirm_ok_rect[2], room_confirm_ok_rect[3],
        "关闭并返回", confirm_ok_hover, 139, 61, 74);
    draw_ui_button(room_confirm_cancel_rect[0], room_confirm_cancel_rect[1],
        room_confirm_cancel_rect[2], room_confirm_cancel_rect[3],
        "取消", confirm_cancel_hover, 238, 238, 230);
} else if (room_modal == 2) {
    var join_dialog_rects = ui_name_dialog_rects();
    var join_ok_hover = point_in_rectangle(mouse_x, mouse_y,
        join_dialog_rects.ok[0], join_dialog_rects.ok[1],
        join_dialog_rects.ok[2], join_dialog_rects.ok[3]);
    var join_cancel_hover = point_in_rectangle(mouse_x, mouse_y,
        join_dialog_rects.cancel[0], join_dialog_rects.cancel[1],
        join_dialog_rects.cancel[2], join_dialog_rects.cancel[3]);
    draw_ui_name_dialog("加入房间", "请输入房主昵称，留空默认使用「房主」",
        join_room_name, join_room_error, join_ok_hover, join_cancel_hover);
}
