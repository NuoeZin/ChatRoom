draw_set_color(ui_paper_deep());
draw_rectangle(0, 0, 640, 400, false);

draw_set_color(ui_bar());
draw_rectangle(0, 0, 640, ui_title_bar_height(), false);
draw_set_font(font1);
draw_set_color(ui_paper());
draw_set_halign(fa_left);
draw_set_valign(fa_top);
draw_text_mixed(26, 10, "简易聊天室", font_mc, font1, 20);

var more_rect = ui_more_rect();
var more_hover = point_in_rectangle(mouse_x, mouse_y,
    more_rect[0], more_rect[1], more_rect[2], more_rect[3]);
draw_ui_more_button(more_hover);

draw_set_color(ui_paper());
draw_rectangle(32, 84, 608, 352, false);
draw_set_color(ui_line());
draw_rectangle(32, 84, 608, 352, true);

draw_set_color(ui_accent());
draw_text_mixed(58, 110, "使用须知", font_mc, font1, 20);
draw_set_color(ui_muted());
draw_text_mixed(58, 140,
    "> 如果在聊天室中无法发送消息\n"
    + "> 可能是网络连接中断\n"
    + "> 或服务器暂时不可用",
    font_mc, font1, 22
);

draw_buttons(
    hover_create,
    hover_join,
    button_pressed,
    button1_x,
    button_y,
    button2_x,
    button_y,
    button_width,
    button_height,
    button_radius
);

draw_set_halign(fa_right);
draw_set_color(make_color_rgb(97, 101, 122));
draw_text_mixed(622, 374, "ChatRoom  |  v2.4", font_mc, font1, 16);
draw_set_halign(fa_left);
draw_set_color(ui_ink());
