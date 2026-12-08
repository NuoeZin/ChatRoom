draw_set_color(ui_paper_deep());
draw_rectangle(0, 0, 640, 400, false);
var modal_block = join_name_active || manual_ip_active || join_checking;

var server_count = ds_list_size(server_list);
var list_end_y = list_y + list_height;
var max_row = max(0, server_count - list_visible_rows);
list_scroll_row = clamp(list_scroll_row, 0, max_row);

draw_set_color(ui_paper());
draw_set_alpha(1);
draw_rectangle(list_x, list_y, list_x + list_width, list_end_y, false);

if (server_count == 0) {
    draw_set_color(ui_muted());
    draw_set_halign(fa_center);
    draw_set_valign(fa_middle);
    draw_text_mixed(320, 200, "正在搜索服务器...\n如果没有发现服务器，请点击右上角「手动连接」", font_mc, font1, 20);
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
} else {
    var btn_x = list_x + list_width - btn_width - btn_margin;
    var draw_row = 0;
    var row_h = (list_item_height > 0) ? list_item_height : 56;

    for (var i = 0; i < list_visible_rows; i++) {
        var idx = list_scroll_row + draw_row;
        if (idx >= server_count) break;

        var item_y = list_y + draw_row * row_h;
        var item_bottom = item_y + row_h;
        var b_y = item_y + (row_h - btn_height) * 0.5;

        var mouse_over = !modal_block && point_in_rectangle(mouse_x, mouse_y, list_x, item_y,
                                            list_x + list_width, item_bottom);
        var btn_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y, btn_x, b_y,
                                           btn_x + btn_width, b_y + btn_height);

        draw_set_color(mouse_over ? ui_hover() : ui_paper());
        draw_set_alpha(1);
        draw_rectangle(list_x + 1, item_y, list_x + list_width - 1, item_bottom, false);
        draw_set_alpha(1.0);

        var key = server_list[| idx];
        var ip = ds_map_exists(server_ip_map, key) ? ds_map_find_value(server_ip_map, key) : key;
        var port = ds_map_exists(server_port_map, key) ? ds_map_find_value(server_port_map, key) : 6510;
        var name = server_names[| idx];
        if (name == "") name = "(未命名房间)";
        var name_max_w = 268;
        if (string_width_mixed(name, font_mc, font1) > name_max_w) {
            while (string_length(name) > 0 &&
                   string_width_mixed(name + "...", font_mc, font1) > name_max_w) {
                name = string_delete(name, string_length(name), 1);
            }
            name += "...";
        }

        draw_set_font(font1);
        draw_set_color(ui_ink());
        draw_text_mixed(list_x + list_padding, item_y + 6, name, font_mc, font1, 20);

        draw_set_font(font1);
        draw_set_color(ui_muted());
        var ip_text = "IP: " + ip;
        if (port != 6510) {
            ip_text += ":" + string_format(port, 1, 0);
        }
        draw_text_mixed(list_x + list_padding, item_y + 31, ip_text, font_mc, font1, 20);

        if (string_length(key) == 20 && string_pos(":", key) == 0) {
            var dup_count = 0;
            for (var d = 0; d < server_count; d++) {
                if (server_names[| d] == server_names[| idx]) dup_count++;
            }

            if (dup_count > 1) {
                draw_set_font(font1);
                draw_set_color(ui_muted());
                draw_text_mixed(list_x + 180, item_y + 33,
                                "ID: " + string_copy(key, 1, 6), font_mc, font1, 20);
            }
        }

        if (ds_map_exists(server_player_counts, key)) {
            var pcount = ds_map_find_value(server_player_counts, key);
            if (pcount >= 0) {
                draw_set_font(font1);
                draw_set_color(ui_accent());
                draw_set_halign(fa_right);
                draw_text_mixed(btn_x - 16, item_y + 31, string(pcount), font_mc, font1, 20);
                draw_set_halign(fa_left);
            }
        }

        if (ds_map_exists(server_last_seen, key)) {
            var time_ago = current_time - ds_map_find_value(server_last_seen, key);
            draw_set_color(ui_muted());
            draw_set_font(font1);
            draw_set_halign(fa_right);
            if (time_ago < 10000) {
                draw_text_mixed(btn_x - 16, item_y + 9, "刚刚活跃", font_mc, font1, 20);
            } else {
                draw_text_mixed(btn_x - 16, item_y + 9, "活跃 " + string(time_ago div 1000) + " 秒前", font_mc, font1, 20);
            }
            draw_set_halign(fa_left);
        }

        draw_set_color(ui_line());
        draw_line(btn_x - 10, item_y + 9, btn_x - 10, item_bottom - 9);

        draw_ui_button(btn_x, b_y, btn_x + btn_width, b_y + btn_height,
                       "连接", btn_hover, 61, 86, 160);

        draw_set_color(ui_line());
        draw_line(list_x + 1, item_bottom, list_x + list_width - 1, item_bottom);

        draw_row++;
    }

    if (max_row > 0) {
        var sb_x = list_x + list_width - 4;
        var sb_top = list_y + 2;
        var sb_bottom = list_end_y - 2;
        var sb_h = sb_bottom - sb_top;
        var thumb_h = max(24, sb_h * list_visible_rows / server_count);
        var thumb_y = sb_top + (sb_h - thumb_h) * (list_scroll_row / max_row);

        draw_set_color(ui_paper_deep());
        draw_set_alpha(0.6);
        draw_rectangle(sb_x, sb_top, sb_x + 4, sb_bottom, false);
        draw_set_alpha(1.0);

        draw_set_color(ui_accent());
        draw_rectangle(sb_x, thumb_y, sb_x + 4, thumb_y + thumb_h, false);
    }
}

draw_set_color(ui_line());
draw_rectangle(list_x, list_y, list_x + list_width, list_end_y, true);

// ===== 标题栏（最后绘制，始终位于列表最前端）=====
draw_set_font(font1);
draw_set_color(ui_bar());
draw_set_alpha(1);
draw_rectangle(0, 0, 640, ui_title_bar_height(), false);

var back = ui_back_rect();
var back_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y, back[0], back[1], back[2], back[3]);
draw_ui_back_button(back_hover);

var refresh = ui_refresh_rect();
var refresh_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
    refresh[0], refresh[1], refresh[2], refresh[3]);
draw_ui_refresh_button(refresh_hover);

if (current_time < refresh_flash_until) {
    draw_set_halign(fa_left);
    draw_set_font(font1);
    draw_set_color(ui_accent());
    draw_text_mixed(74, 11, "已刷新", font_mc, font1, 20);
}

draw_set_color(ui_paper());
draw_set_halign(fa_center);
draw_text_mixed(320, 10, "聊天室列表", font_mc, font1, 20);
draw_set_halign(fa_left);

var manual_x1 = 528;
var manual_y1 = 5;
var manual_x2 = 632;
var manual_y2 = 30;
var manual_hover = !modal_block && point_in_rectangle(mouse_x, mouse_y,
    manual_x1, manual_y1, manual_x2, manual_y2);
draw_ui_button(manual_x1, manual_y1, manual_x2, manual_y2,
    "手动连接", manual_hover, 238, 238, 230);

draw_set_font(font1);
draw_set_color(ui_muted());
draw_set_halign(fa_center);
draw_text_mixed(320, 376, "发现 " + string(server_count) + " 个服务器  |  点击右侧「连接」按钮加入", font_mc, font1, 20);
draw_set_halign(fa_left);

draw_set_color(c_white);
draw_set_alpha(1.0);

if (join_checking) {
    draw_set_alpha(0.35);
    draw_set_color(ui_ink());
    draw_rectangle(0, 0, 640, 400, false);
    draw_set_alpha(1.0);

    draw_set_font(font1);
    draw_set_color(ui_ink());
    draw_set_halign(fa_center);
    var target_text = client_connect_server;
    if (client_connect_port != 6510) {
        target_text += ":" + string_format(client_connect_port, 1, 0);
    }
    draw_text_mixed(320, 195, "正在连接 " + target_text + " ...", font_mc, font1, 20);
    draw_set_color(ui_muted());
    draw_text_mixed(320, 218, "如果没有响应，将拒绝加入该房间", font_mc, font1, 20);
    draw_set_halign(fa_left);
}

if (join_name_active) {
    var rects = ui_name_dialog_rects();
    var ok_hover = point_in_rectangle(mouse_x, mouse_y,
        rects.ok[0], rects.ok[1], rects.ok[2], rects.ok[3]);
    var cancel_hover = point_in_rectangle(mouse_x, mouse_y,
        rects.cancel[0], rects.cancel[1], rects.cancel[2], rects.cancel[3]);
    draw_ui_name_dialog("加入聊天室", "请输入你的昵称（不能为空）",
                        join_name_text, join_name_error, ok_hover, cancel_hover);
}

if (manual_ip_active) {
    var ip_rects = ui_name_dialog_rects();
    var ip_ok_hover = point_in_rectangle(mouse_x, mouse_y,
        ip_rects.ok[0], ip_rects.ok[1], ip_rects.ok[2], ip_rects.ok[3]);
    var ip_cancel_hover = point_in_rectangle(mouse_x, mouse_y,
        ip_rects.cancel[0], ip_rects.cancel[1], ip_rects.cancel[2], ip_rects.cancel[3]);
    draw_ui_name_dialog("手动连接", "输入 IP 或 IP:端口（如 192.168.1.5:6510）",
                        manual_ip_text, manual_ip_error, ip_ok_hover, ip_cancel_hover);
}

draw_ui_notice();
