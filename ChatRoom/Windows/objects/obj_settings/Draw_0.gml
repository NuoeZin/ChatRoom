draw_set_color(ui_paper_deep());
draw_rectangle(0, 0, 640, 400, false);

draw_set_color(ui_bar());
draw_rectangle(0, 0, 640, ui_title_bar_height(), false);
var back = ui_back_rect();
var back_hover = point_in_rectangle(mouse_x, mouse_y,
    back[0], back[1], back[2], back[3]);
draw_ui_back_button(back_hover);
draw_set_font(font1);
draw_set_color(ui_paper());
draw_set_halign(fa_left);
draw_set_valign(fa_top);
draw_text_mixed(44, 9, "设置", font_mc, font1, 20);

var tab_rects = [settings_tab_rect, about_tab_rect];
var tab_names = ["设置", "关于"];
for (var tab_i = 0; tab_i < 2; tab_i++) {
    var tr = tab_rects[tab_i];
    var selected = settings_tab == tab_i;
    var tab_hover = point_in_rectangle(mouse_x, mouse_y,
        tr[0], tr[1], tr[2], tr[3]);
    draw_set_color(selected ? ui_accent() : (tab_hover ? ui_hover() : ui_paper()));
    draw_rectangle(tr[0], tr[1], tr[2], tr[3], false);
    draw_set_color(selected ? ui_accent_dark() : ui_line());
    draw_rectangle(tr[0], tr[1], tr[2], tr[3], true);
    draw_set_color(selected ? ui_paper() : ui_ink());
    draw_set_halign(fa_center);
    draw_set_valign(fa_middle);
    draw_text_mixed((tr[0] + tr[2]) * 0.5, (tr[1] + tr[3]) * 0.5,
        tab_names[tab_i], font_mc, font1, 20);
}

draw_set_color(ui_paper());
draw_rectangle(32, 92, 608, 392, false);
draw_set_color(ui_line());
draw_rectangle(32, 92, 608, 392, true);
draw_set_halign(fa_left);
draw_set_valign(fa_top);

if (settings_tab == 0) {
    draw_set_color(ui_accent());
    draw_text_mixed(48, 106, "字体", font_mc, font1, 20);
    draw_set_color(ui_ink());
    draw_text_mixed(48, 128, "Noto Sans CJK SC", font_mc, font1, 20);
    draw_set_color(ui_line());
    draw_line(48, 158, 592, 158);

    draw_set_color(ui_accent());
    draw_text_mixed(48, 170, "房间默认设置", font_mc, font1, 20);
    draw_set_color(ui_ink());
    draw_text_mixed(48, 194, "允许发送文件", font_mc, font1, 20);

    var file_on = global.settings_file_enabled;
    draw_set_color(ui_field());
    draw_rectangle(538, 184, 562, 208, false);
    draw_set_color(file_on ? ui_accent() : ui_line());
    draw_rectangle(538, 184, 562, 208, true);
    if (file_on) {
        draw_set_color(ui_accent());
        draw_rectangle(544, 190, 556, 202, false);
    }

    draw_set_color(ui_muted());
    draw_text_mixed(48, 228, "留空密码时，其他设备可以直接加入房间",
        font_mc, font1, 18);
    draw_set_color(ui_ink());
    draw_text_mixed(48, 270, "房间密码", font_mc, font1, 20);
    draw_set_color(ui_field());
    draw_rectangle(176, 258, 592, 294, false);
    draw_set_color(settings_password_editing ? ui_accent() : ui_line());
    draw_rectangle(176, 258, 592, 294, true);
    var password_value = "";
    if (global.settings_room_password != "") {
        password_value = string_repeat("*", string_length(global.settings_room_password));
    }
    draw_set_color(ui_ink());
    draw_text_mixed(188, 268, password_value, font_mc, font1, 20);
    if (settings_password_editing && ((current_time div 500) mod 2 == 0)) {
        var cx = 188 + string_width_mixed(password_value, font_mc, font1);
        draw_rectangle(cx, 266, cx + 1, 286, false);
    }

    draw_set_color(ui_accent());
    draw_text_mixed(48, 312, "房间文件", font_mc, font1, 20);
    var usage = settings_directory_size(working_directory + "chatroom_files");
    draw_set_color(ui_muted());
    draw_text_mixed(48, 336, "临时占用：" + settings_format_size(usage),
        font_mc, font1, 20);

    var clear_hover = point_in_rectangle(mouse_x, mouse_y,
        settings_clear_rect[0], settings_clear_rect[1],
        settings_clear_rect[2], settings_clear_rect[3]);
    draw_ui_button(settings_clear_rect[0], settings_clear_rect[1],
        settings_clear_rect[2], settings_clear_rect[3],
        "清理房间文件", clear_hover, 139, 61, 74);
} else {
    draw_set_color(ui_ink());
    draw_text_mixed(48, 106, "关于本软件", font_mc, font1, 22);
    draw_set_color(ui_line());
    draw_line(48, 134, 592, 134);

    draw_set_color(ui_field());
    draw_rectangle(48, 144, 592, 362, false);
    draw_set_color(ui_line());
    draw_rectangle(48, 144, 592, 362, true);

    var img_x = 64;
    var img_y = 160;
    var img_width = 112;
    var img_height = 150;
    if (settings_about_img >= 0 && sprite_exists(settings_about_img)) {
        var iw = sprite_get_width(settings_about_img);
        var ih = sprite_get_height(settings_about_img);
        var img_scale = min(img_width / iw, img_height / ih);
        var dw = iw * img_scale;
        var dh = ih * img_scale;
        draw_sprite_ext(settings_about_img, 0,
            img_x + (img_width - dw) * 0.5,
            img_y + (img_height - dh) * 0.5,
            img_scale, img_scale, 0, c_white, 1);
    } else {
        draw_set_color(ui_paper());
        draw_rectangle(img_x, img_y,
            img_x + img_width, img_y + img_height, false);
        draw_set_color(ui_muted());
        draw_set_halign(fa_center);
        draw_set_valign(fa_middle);
        draw_text_mixed(img_x + img_width * 0.5, img_y + img_height * 0.5,
            "图片加载失败", font_mc, font1, 20);
    }

    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
    draw_set_color(ui_muted());
    draw_text_mixed(192, 160,
        "无需中心服务器。任何一台设备都可以创建房间，\n"
        + "同一局域网内的其他设备通过自动发现或\n"
        + "手动输入地址加入",
        font_mc, font1, 20
    );
    draw_set_color(make_color_rgb(97, 101, 122));
    draw_text_mixed(192, 232, "ChatRoom  |  v2.4", font_mc, font1, 18);

    var repo_hover = point_in_rectangle(mouse_x, mouse_y,
        settings_repo_rect[0], settings_repo_rect[1],
        settings_repo_rect[2], settings_repo_rect[3]);
    draw_set_color(repo_hover ? ui_hover() : ui_paper());
    draw_rectangle(settings_repo_rect[0], settings_repo_rect[1],
        settings_repo_rect[2], settings_repo_rect[3], false);
    draw_set_color(repo_hover ? ui_accent() : ui_line());
    draw_rectangle(settings_repo_rect[0], settings_repo_rect[1],
        settings_repo_rect[2], settings_repo_rect[3], true);
    draw_set_color(ui_ink());
    draw_set_halign(fa_center);
    draw_set_valign(fa_middle);
    draw_text_mixed((settings_repo_rect[0] + settings_repo_rect[2]) * 0.5,
        (settings_repo_rect[1] + settings_repo_rect[3]) * 0.5,
        "GitHub 仓库", font_mc, font1, 20);
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
}

if (current_time < settings_status_until) {
    draw_set_halign(fa_center);
    draw_set_valign(fa_middle);
    draw_set_color(ui_paper());
    draw_text_mixed(320, 20, settings_status, font_mc, font1, 18);
    draw_set_valign(fa_top);
}

draw_set_color(ui_ink());
draw_set_halign(fa_left);
draw_set_valign(fa_top);
