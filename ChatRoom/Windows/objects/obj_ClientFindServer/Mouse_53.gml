if (join_name_active || manual_ip_active || join_checking) exit;

var back = ui_back_rect();
if (point_in_rectangle(mouse_x, mouse_y, back[0], back[1], back[2], back[3])) {
    stop_listening();
    room_goto(RoomMain);
}
else if (point_in_rectangle(mouse_x, mouse_y, 42, 4, 68, 30)) {
    room_restart();
}
else if (point_in_rectangle(mouse_x, mouse_y, 528, 5, 632, 30)) {
    manual_ip_active = true;
    manual_ip_text = "";
    manual_ip_error = "";
}
else if (point_in_rectangle(mouse_x, mouse_y, list_x, list_y,
                            list_x + list_width, list_y + list_height)) {
    var view_row = floor((mouse_y - list_y) / list_item_height);
    var item_index = list_scroll_row + view_row;
    var server_count = ds_list_size(server_list);

    if (view_row >= 0 && view_row < list_visible_rows &&
        item_index >= 0 && item_index < server_count) {

        var item_y = list_y + view_row * list_item_height;
        var btn_x = list_x + list_width - btn_width - btn_margin;
        var btn_y = item_y + (list_item_height - btn_height) * 0.5;

        if (point_in_rectangle(mouse_x, mouse_y,
                               btn_x, btn_y, btn_x + btn_width, btn_y + btn_height)) {
            var key = server_list[| item_index];
            var last_seen = ds_map_exists(server_last_seen, key) ? ds_map_find_value(server_last_seen, key) : 0;

            if (current_time - last_seen > 3000) {
                ui_notify("该房间已经关闭或失去响应，请点击刷新按钮后重试");
            } else {
                join_name_target_ip = ds_map_exists(server_ip_map, key) ? ds_map_find_value(server_ip_map, key) : key;
                join_name_target_port = ds_map_exists(server_port_map, key) ? ds_map_find_value(server_port_map, key) : 6510;
                client_room_name = server_names[| item_index];
                client_room_id = key;
                client_room_players = ds_map_exists(server_player_counts, key) ? ds_map_find_value(server_player_counts, key) : 0;
                join_name_active = true;
                join_name_text = "";
                join_name_error = "";
            }
        }
    }
}
