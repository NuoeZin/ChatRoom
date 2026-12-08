if (room_closed_active) {
    var closed_ok = ui_room_closed_ok_rect();
    if (keyboard_check_pressed(vk_enter)
        || (mouse_check_button_pressed(mb_left)
            && point_in_rectangle(mouse_x, mouse_y,
                closed_ok[0], closed_ok[1], closed_ok[2], closed_ok[3]))) {
        if (host_chat_window) {
            game_end();
        } else {
            global.chat_input_blocked = false;
            room_goto(RoomCchoose);
        }
    }
    exit;
}

if (socket != noone) {
    if (current_time - last_server_response > heartbeat_timeout_ms) {
        server_alive = false;
        show_room_closed("与房间的连接已经中断");
    }
    if (current_time - last_heartbeat_sent >= heartbeat_interval_ms) {
        send_heartbeat();
    }
}

if (download_ready && download_buffer != noone) {
    download_ready = false;
    file_dialog_active = true;
    var save_path = get_save_filename("所有文件|*.*", download_name);
    file_dialog_active = false;
    last_server_response = current_time;
    last_heartbeat_sent = current_time;
    if (save_path != "") {
        buffer_save(download_buffer, save_path);
        download_saved_path = save_path;
        download_completed = true;
        download_failed = false;
        transfer_type = "download";
        transfer_status_text = "下载完成";
        transfer_button_visible = true;
        transfer_attention = !transfer_panel_active;
        ui_notify("文件已保存：" + save_path);
    } else {
        download_completed = false;
        download_failed = true;
        transfer_status_text = "已取消保存";
    }
    buffer_delete(download_buffer);
    download_buffer = noone;
    download_received = 0;
    download_size = 0;
    download_request_id = "";
    if (download_socket != noone) {
        network_destroy(download_socket);
        download_socket = noone;
    }
}

if (file_confirm_active) {
    var confirm_rects = ui_name_dialog_rects();
    var confirm_ok = mouse_check_button_pressed(mb_left) &&
        point_in_rectangle(mouse_x, mouse_y,
            confirm_rects.ok[0], confirm_rects.ok[1],
            confirm_rects.ok[2], confirm_rects.ok[3]);
    var confirm_cancel = mouse_check_button_pressed(mb_left) &&
        point_in_rectangle(mouse_x, mouse_y,
            confirm_rects.cancel[0], confirm_rects.cancel[1],
            confirm_rects.cancel[2], confirm_rects.cancel[3]);
    if (confirm_ok || keyboard_check_pressed(vk_enter)) {
        file_confirm_active = false;
        start_file_download(file_confirm_id, file_confirm_name, file_confirm_size, true);
    } else if (confirm_cancel || keyboard_check_pressed(vk_escape)) {
        file_confirm_active = false;
    }
    exit;
}

// 如果旧版房主没有 hello，连接后稍等片刻再按旧协议注册
if (registration_pending && !registration_sent && !auth_active) {
    send_name_registration();
}

// 部分 GameMaker Runtime 不会为出站 raw socket 提供可匹配的 connect 事件，
// 因此连接发起后短暂等待再发送握手；正常情况下 connect 事件会先行触发
if (upload_socket != noone) {
    if (!upload_handshake_sent && current_time - upload_connect_at >= 300) {
        send_upload_payload();
    } else if (upload_handshake_sent && !upload_completed) {
        send_upload_payload();
    }
}
if (download_socket != noone && !download_handshake_sent
    && current_time - download_connect_at >= 300) {
    send_download_request();
}
if (download_socket != noone && download_handshake_sent
    && !download_completed) {
    transfer_type = "download";
    transfer_status_text = "正在下载";
}

if (info_active) {
    global.chat_input_blocked = true;
    var close_rect = ui_info_close_rect();

    if (keyboard_check_pressed(vk_escape) ||
        (mouse_check_button_pressed(mb_left) &&
         point_in_rectangle(mouse_x, mouse_y, close_rect[0], close_rect[1], close_rect[2], close_rect[3]))) {
        info_active = false;
        global.chat_input_blocked = false;
        create_chat_textbox(chat_draft);
        chat_draft = "";
    }

    exit;
}

if (auth_active) {
    auth_text = ui_name_dialog_update_text(auth_text, 128);
    var auth_rects = ui_name_dialog_rects();
    var auth_ok = mouse_check_button_pressed(mb_left) &&
        point_in_rectangle(mouse_x, mouse_y,
            auth_rects.ok[0], auth_rects.ok[1],
            auth_rects.ok[2], auth_rects.ok[3]);
    var auth_cancel = mouse_check_button_pressed(mb_left) &&
        point_in_rectangle(mouse_x, mouse_y,
            auth_rects.cancel[0], auth_rects.cancel[1],
            auth_rects.cancel[2], auth_rects.cancel[3]);
    if (auth_ok || keyboard_check_pressed(vk_enter)) {
        if (auth_text == "") {
            auth_error = "请输入房间密码";
        } else if (client_send_protocol("&auth=" + auth_text)) {
            auth_error = "";
        }
    } else if (auth_cancel || keyboard_check_pressed(vk_escape)) {
        global.chat_input_blocked = false;
if (socket != noone && !file_dialog_active) {
            network_destroy(socket);
            socket = noone;
        }
        room_goto(RoomCchoose);
    }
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
        var trimmed = sanitize_client_name(name_text);

        if (trimmed == "") {
            name_error = "昵称不能为空";
        } else {
            name = trimmed;
            name_error = "";
            create_chat_textbox("");
            naming_active = false;
            registration_sent = false;
            send_name_registration();
            return_pressed = false;
            exit;
        }
    } else if (cancel_click || keyboard_check_pressed(vk_escape)) {
        global.chat_input_blocked = false;
        if (socket != noone) {
            network_destroy(socket);
            socket = noone;
        }
        if (ds_exists(Talkstr_list, ds_type_list)) {
            ds_list_destroy(Talkstr_list);
            Talkstr_list = noone;
        }
        room_goto(RoomCchoose);
        exit;
    }

    exit;
}

if (transfer_panel_active) {
    if (keyboard_check_pressed(vk_escape)) {
        close_transfer_panel();
        exit;
    }
    if (mouse_check_button_pressed(mb_left)) {
        var close_transfer = ui_transfer_close_rect();
        var transfer_button = ui_chat_transfer_rect();
        var transfer_panel = ui_transfer_panel_rect();

        if (point_in_rectangle(mouse_x, mouse_y,
                close_transfer[0], close_transfer[1],
                close_transfer[2], close_transfer[3])
            || point_in_rectangle(mouse_x, mouse_y,
                transfer_button[0], transfer_button[1],
                transfer_button[2], transfer_button[3])) {
            close_transfer_panel();
            exit;
        }

        if (!point_in_rectangle(mouse_x, mouse_y,
                transfer_panel[0], transfer_panel[1],
                transfer_panel[2], transfer_panel[3])) {
            close_transfer_panel();
            exit;
        }
    }
    exit;
}

if (point_in_rectangle(mouse_x, mouse_y, 15, 50, 625, 341)) {
    if (mouse_wheel_up()) chat_scroll += 3;
    if (mouse_wheel_down()) chat_scroll = max(0, chat_scroll - 3);
}

if (mouse_check_button_pressed(mb_left)) {
    for (var fi = 0; fi < array_length(chat_file_click_rects); fi++) {
        var fr = chat_file_click_rects[fi];
        if (point_in_rectangle(mouse_x, mouse_y, fr[0], fr[1], fr[2], fr[3])) {
            start_file_download(fr[4], fr[5], fr[6]);
            exit;
        }
    }
}

if (mouse_check_button_pressed(mb_left)) {
    if (transfer_button_visible) {
        var transfer_rect = ui_chat_transfer_rect();
        if (point_in_rectangle(mouse_x, mouse_y,
            transfer_rect[0], transfer_rect[1],
            transfer_rect[2], transfer_rect[3])) {
            open_transfer_panel();
            exit;
        }
    }
    var more_rect = ui_chat_more_rect();
    if (point_in_rectangle(mouse_x, mouse_y, more_rect[0], more_rect[1], more_rect[2], more_rect[3])) {
        info_active = true;
        global.chat_input_blocked = true;
        chat_draft = instance_exists(textbox_1) ? textbox_return(textbox_1) : "";
        if (instance_exists(textbox_1)) {
            instance_destroy(textbox_1);
            textbox_1 = noone;
        }
        exit;
    }
}

if (!host_chat_window && mouse_check_button_pressed(mb_left)) {
    var back = ui_back_rect();
    if (point_in_rectangle(mouse_x, mouse_y, back[0], back[1], back[2], back[3])) {
        global.chat_input_blocked = false;
        if (socket != noone) {
            network_destroy(socket);
            socket = noone;
        }
        if (ds_exists(Talkstr_list, ds_type_list)) {
            ds_list_destroy(Talkstr_list);
            Talkstr_list = noone;
        }
        room_goto(RoomCchoose);
        exit;
    }
}

if (mouse_check_button_pressed(mb_left)) {
    if (file_enabled) {
        var file_rect = ui_chat_file_rect();
        if (point_in_rectangle(mouse_x, mouse_y,
            file_rect[0], file_rect[1], file_rect[2], file_rect[3])) {
            start_file_upload();
            exit;
        }
    }
    var send_rect = ui_chat_send_rect();
    if (point_in_rectangle(mouse_x, mouse_y, send_rect[0], send_rect[1], send_rect[2], send_rect[3])) {
        send_chat_message();
        exit;
    }
}

// Enter 由 textbox 在消费输入前直接回调 send_chat_message；这里保留 Alt+S
if (keyboard_check(vk_alt) && keyboard_check_pressed(ord("S"))) {
    send_chat_message();
}
