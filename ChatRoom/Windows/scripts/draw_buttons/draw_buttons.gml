function draw_buttons(
    _hover_create, 
    _hover_join, 
    _button_pressed,
    _button1_x,
    _button1_y,
    _button2_x,
    _button2_y,
    _button_width,
    _button_height,
    _button_radius
) {
    var _btn1_right = _button1_x + _button_width;
    var _btn1_bottom = _button1_y + _button_height;
    var _btn2_right = _button2_x + _button_width;
    var _btn2_bottom = _button2_y + _button_height;
    var _btn1_center_x = _button1_x + _button_width / 2;
    var _btn1_center_y = _button1_y + _button_height / 2;
    var _btn2_center_x = _button2_x + _button_width / 2;
    var _btn2_center_y = _button2_y + _button_height / 2;

    draw_set_color(_hover_create ? make_color_rgb(92, 115, 180) : make_color_rgb(113, 134, 195));
    draw_rectangle(_button1_x, _button1_y, _btn1_right, _btn1_bottom, false);
    draw_set_font(font1);
    draw_set_halign(fa_center);
    draw_set_valign(fa_middle);
    draw_set_color(ui_paper());
    draw_text_mixed(_btn1_center_x, _btn1_center_y, "创建聊天室", font_mc, font1, 20);

    draw_set_color(_hover_join ? make_color_rgb(92, 115, 180) : make_color_rgb(113, 134, 195));
    draw_rectangle(_button2_x, _button2_y, _btn2_right, _btn2_bottom, false);
    draw_set_color(ui_paper());
    draw_text_mixed(_btn2_center_x, _btn2_center_y, "加入聊天室", font_mc, font1, 20);

    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
    draw_set_alpha(1);
}
