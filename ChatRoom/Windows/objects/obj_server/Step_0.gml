if (room_closing) {
    if (current_time >= room_close_at) server_finish_close();
    exit;
}

if (naming_active) {
    name_text = ui_name_dialog_update_text(name_text, name_max_length);

    var rects = ui_name_dialog_rects();
    var ok_click = mouse_check_button_pressed(mb_left) &&
        point_in_rectangle(mouse_x, mouse_y, rects.ok[0], rects.ok[1], rects.ok[2], rects.ok[3]);
    var cancel_click = mouse_check_button_pressed(mb_left) &&
        point_in_rectangle(mouse_x, mouse_y, rects.cancel[0], rects.cancel[1], rects.cancel[2], rects.cancel[3]);
    if (ok_click || keyboard_check_pressed(vk_enter)) {
        var trimmed = string_trim(name_text);
        trimmed = string_replace_all(trimmed, "|", "");
        trimmed = string_replace_all(trimmed, "\0", "");
        if (string_length(trimmed) > 30) trimmed = string_copy(trimmed, 1, 30);

        if (trimmed == "") {
            name_error = "名称不能为空";
        } else {
            servername = trimmed;
            name_error = "";

            var id_chars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
            var id_len = string_length(id_chars);
            room_id = "";
            for (var n = 0; n < 20; n++) {
                room_id += string_char_at(id_chars, irandom(id_len - 1) + 1);
            }

            broadcast_buffer = buffer_create(256, buffer_fixed, 1);
            myself = network_create_server_raw(network_socket_tcp, 6510, 20);
            broadcast_socket = network_create_socket(network_socket_udp);

            socket_list = ds_list_create();
            name_list = ds_list_create();
            ip_list = ds_list_create();
            auth_list = ds_list_create();
            recv_buffers = ds_map_create();
            recv_lengths = ds_map_create();
            last_seen = ds_list_create();
            connection_states = ds_map_create();
            pending_uploads = ds_map_create();
            room_files = ds_map_create();
            file_receive_buffers = ds_map_create();
            file_receive_lengths = ds_map_create();
            transfer_file_ids = ds_map_create();
            transfer_cleanup_times = ds_map_create();
            host_window_sockets = ds_map_create();
            host_window_count = 0;
            room_file_dir = working_directory + "chatroom_files";
            if (!directory_exists(room_file_dir)) directory_create(room_file_dir);

            room_start_time = current_time;
            member_scroll_row = 0;

            server_started = true;
            naming_active = false;
            alarm_set(0, 20);
        }
    } else if (cancel_click || keyboard_check_pressed(vk_escape)) {
        instance_destroy();
        room_goto(RoomMain);
        exit;
    }

    exit; // 弹窗期间不处理其它逻辑
}

if (room_modal == 1) {
    var confirm_ok = mouse_check_button_pressed(mb_left) &&
        point_in_rectangle(mouse_x, mouse_y,
            room_confirm_ok_rect[0], room_confirm_ok_rect[1],
            room_confirm_ok_rect[2], room_confirm_ok_rect[3]);
    var confirm_cancel = mouse_check_button_pressed(mb_left) &&
        point_in_rectangle(mouse_x, mouse_y,
            room_confirm_cancel_rect[0], room_confirm_cancel_rect[1],
            room_confirm_cancel_rect[2], room_confirm_cancel_rect[3]);
    if (confirm_ok || keyboard_check_pressed(vk_enter)) {
        server_close_and_return_main();
    } else if (confirm_cancel || keyboard_check_pressed(vk_escape)) {
        room_modal = 0;
    }
    exit;
}

if (room_modal == 2) {
    join_room_name = ui_name_dialog_update_text(join_room_name, 15);
    var join_rects = ui_name_dialog_rects();
    var join_ok = mouse_check_button_pressed(mb_left) &&
        point_in_rectangle(mouse_x, mouse_y,
            join_rects.ok[0], join_rects.ok[1],
            join_rects.ok[2], join_rects.ok[3]);
    var join_cancel = mouse_check_button_pressed(mb_left) &&
        point_in_rectangle(mouse_x, mouse_y,
            join_rects.cancel[0], join_rects.cancel[1],
            join_rects.cancel[2], join_rects.cancel[3]);
    if (join_ok || keyboard_check_pressed(vk_enter)) {
        var guest_name = server_sanitize_name(join_room_name);
        if (guest_name == "") guest_name = "房主";
        var exe_path = working_directory + "ChatRoom.exe";
        if (!file_exists(exe_path)) {
            for (var launch_arg = 0; launch_arg < parameter_count(); launch_arg++) {
                var launch_value = parameter_string(launch_arg);
                if (string_lower(filename_ext(launch_value)) == ".win") {
                    exe_path = filename_dir(launch_value) + "ChatRoom.exe";
                    break;
                }
            }
        }
        if (file_exists(exe_path)) {
            room_modal = 0;
            host_window_launch_pending = true;
            host_window_launch_until = current_time + 5000;
            var launch_command = "cmd.exe /c start \"\" \"" + exe_path
                + "\" --host-chat 127.0.0.1 6510 "
                + url_encode_utf8(guest_name);
            // 通过短生命周期 cmd/start 拉起窗口，避免同步启动调用阻塞房主界面
            external_call(global.win_exec_external, launch_command, 0);
        } else {
            join_room_error = "无法找到 ChatRoom.exe，请从发行包运行";
        }
    } else if (join_cancel || keyboard_check_pressed(vk_escape)) {
        room_modal = 0;
        join_room_name = "";
        join_room_error = "";
    }
    exit;
}

if (mouse_check_button_pressed(mb_left)) {
    var back_rect = ui_back_rect();
    if (point_in_rectangle(mouse_x, mouse_y,
        back_rect[0], back_rect[1], back_rect[2], back_rect[3])) {
        room_modal = 1;
        exit;
    }
}

if (mouse_check_button_pressed(mb_left)) {
    if (point_in_rectangle(mouse_x, mouse_y,
        room_info_tab_rect[0], room_info_tab_rect[1],
        room_info_tab_rect[2], room_info_tab_rect[3])) {
        room_tab = 0;
        exit;
    }
    if (point_in_rectangle(mouse_x, mouse_y,
        room_members_tab_rect[0], room_members_tab_rect[1],
        room_members_tab_rect[2], room_members_tab_rect[3])) {
        room_tab = 1;
        exit;
    }
}

if (mouse_check_button_pressed(mb_left) &&
    host_window_count == 0 && !host_window_launch_pending &&
    point_in_rectangle(mouse_x, mouse_y,
        join_room_rect[0], join_room_rect[1],
        join_room_rect[2], join_room_rect[3])) {
    room_modal = 2;
    join_room_name = "";
    join_room_error = "";
    exit;
}

if (mouse_check_button_pressed(mb_left) &&
    point_in_rectangle(mouse_x, mouse_y,
        close_room_rect[0], close_room_rect[1],
        close_room_rect[2], close_room_rect[3])) {
    room_modal = 1;
    exit;
}

if (keyboard_check_pressed(vk_escape)) {
    room_modal = 1;
    exit;
}

if (host_window_launch_pending && current_time >= host_window_launch_until) {
    host_window_launch_pending = false;
}

var _content_y = 114;
var _content_height = 224;
var _visible_rows = 6;
var _user_count = server_registered_count();
var _max_row = max(0, _user_count - _visible_rows);

if (room_tab == 1 && point_in_rectangle(mouse_x, mouse_y, 10, _content_y,
                       room_width - 10, _content_y + _content_height)) {
    if (mouse_wheel_up())   member_scroll_row -= 2;   // 成员行较矮，一次滚 2 行
    if (mouse_wheel_down()) member_scroll_row += 2;
}

member_scroll_row = clamp(member_scroll_row, 0, _max_row);

// 上传端可能发送完数据后立即关闭套接字延迟清理，确保尚未投递的
// network_type_data 事件仍能写入文件
if (ds_exists(transfer_cleanup_times, ds_type_map)) {
    var cleanup_socket = ds_map_find_first(transfer_cleanup_times);
    while (!is_undefined(cleanup_socket)) {
        var next_socket = ds_map_find_next(transfer_cleanup_times, cleanup_socket);
        var cleanup_at = ds_map_find_value(transfer_cleanup_times, cleanup_socket);
        if (current_time >= cleanup_at) {
            var cleanup_file_id = ds_map_find_value(transfer_file_ids, cleanup_socket);
            var cleanup_upload = ds_map_find_value(pending_uploads, cleanup_file_id);
            if (!is_undefined(cleanup_upload)
                && !is_undefined(cleanup_upload.owner)) {
                server_send_text(cleanup_upload.owner, "&fileno=文件上传连接中断");
                ds_map_delete(pending_uploads, cleanup_file_id);
            }
            server_cleanup_transfer_socket(cleanup_socket);
        }
        cleanup_socket = next_socket;
    }
}

// 客户端每 3 秒心跳；30 秒没有任何数据视为空闲连接
if (server_started && ds_exists(last_seen, ds_type_list)) {
    for (var idle_i = ds_list_size(last_seen) - 1; idle_i >= 0; idle_i--) {
        if (current_time - last_seen[| idle_i] > 30000) {
            network_destroy(socket_list[| idle_i]);
        }
    }
}
