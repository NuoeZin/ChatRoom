if (mouse_check_button_pressed(mb_left)) {
    var more_rect = ui_more_rect();
    if (point_in_rectangle(mouse_x, mouse_y, more_rect[0], more_rect[1], more_rect[2], more_rect[3])) {
        room_goto(RoomSettings);
        exit;
    }
}

hover_create = (mouse_x >= button1_left && mouse_x <= button1_right && 
               mouse_y >= button1_top && mouse_y <= button1_bottom);
               
hover_join = (mouse_x >= button2_left && mouse_x <= button2_right && 
             mouse_y >= button2_top && mouse_y <= button2_bottom);

if (mouse_check_button_pressed(mb_left)) {
    button_pressed = true;
    
    if (hover_create) {
        alarm[0] = 5; // 5帧后跳转，提供视觉反馈
    } else if (hover_join) {
        alarm[0] = 5; // 5帧后跳转，提供视觉反馈
    }
}

if (mouse_check_button_released(mb_left)) {
    button_pressed = false;
}

