if (!server_started) exit;

var map = async_load;
var type = ds_map_find_value(map, "type");

if (type == network_type_connect) {
    var client = ds_map_find_value(map, "socket");
    var ip = ds_map_find_value(map, "ip");

    // GameMaker 可能复用刚关闭连接的 socket ID此时旧列表项尚未收到
    // disconnect 事件，不能把新连接直接判成重复连接而忽略
    if (ds_list_find_index(socket_list, client) >= 0) {
        if (ds_map_exists(host_window_sockets, client)) {
            ds_map_delete(host_window_sockets, client);
            host_window_count = max(0, host_window_count - 1);
        }
        server_cleanup_transfer_socket(client);
        server_detach_socket(client);
    }

    ds_list_add(socket_list, client);
    ds_list_add(ip_list, ip);
    ds_list_add(name_list, "");
    ds_list_add(auth_list, global.settings_room_password == "");
    ds_list_add(last_seen, current_time);
    ds_map_add(connection_states, client, "new");

    var recv_buffer = buffer_create(20000, buffer_grow, 1);
    ds_map_add(recv_buffers, client, recv_buffer);
    ds_map_add(recv_lengths, client, 0);

    alarm_set(0, 1);
}

if (type == network_type_data) {
    var csock = ds_map_find_value(map, "id");
    var incoming = ds_map_find_value(map, "buffer");
    if (!buffer_exists(incoming)) exit;
    var incoming_size = buffer_get_size(incoming);
    if (incoming_size <= 0) exit;

    var connection_state = ds_map_find_value(connection_states, csock);
    if (connection_state == "upload") {
        server_append_upload(csock, incoming);
        exit;
    }
    if (connection_state == "download") exit;

    var idx = ds_list_find_index(socket_list, csock);
    if (idx < 0) exit;

    var stream_buffer = ds_map_find_value(recv_buffers, csock);
    if (stream_buffer == undefined || !buffer_exists(stream_buffer)) {
        stream_buffer = buffer_create(20000, buffer_grow, 1);
        ds_map_replace(recv_buffers, csock, stream_buffer);
    }

    var pending_size = ds_map_find_value(recv_lengths, csock);
    if (pending_size == undefined) pending_size = 0;
    var required_size = pending_size + incoming_size;
    if (required_size > buffer_get_size(stream_buffer)) {
        buffer_resize(stream_buffer, required_size + 1024);
    }
    buffer_copy(incoming, 0, incoming_size, stream_buffer, pending_size);
    var total_size = required_size;

    // 新连接的第一帧决定它是聊天连接、上传连接还是下载连接
    if (is_undefined(connection_state) || connection_state == "new") {
        var first_nul = -1;
        for (var first_scan = 0; first_scan < total_size; first_scan++) {
            if (buffer_peek(stream_buffer, first_scan, buffer_u8) == 0) {
                first_nul = first_scan;
                break;
            }
        }
        if (first_nul >= 0) {
            buffer_seek(stream_buffer, buffer_seek_start, 0);
            var first_message = buffer_read(stream_buffer, buffer_string);
            if (string_starts_with(first_message, "&up=")) {
                server_begin_upload(
                    csock, first_message, stream_buffer, total_size, first_nul + 1
                );
                if (ds_map_exists(recv_buffers, csock)) {
                    var classified_stream = ds_map_find_value(recv_buffers, csock);
                    if (buffer_exists(classified_stream)) buffer_delete(classified_stream);
                    ds_map_delete(recv_buffers, csock);
                    ds_map_delete(recv_lengths, csock);
                }
                exit;
            }
            if (string_starts_with(first_message, "&down=")) {
                var download_id = string_copy(
                    first_message, 7, string_length(first_message) - 6
                );
                server_cleanup_transfer_socket(csock);
                server_begin_download(csock, download_id);
                exit;
            }
            ds_map_replace(connection_states, csock, "chat");
            server_send_text(csock, "&hello=v24");
            if (global.settings_room_password != "") {
                server_send_text(csock, "&authreq=1");
            }
        }
    }

    if (total_size > 65536) {
        // 处理完完整帧后仍超过上限，说明存在超长半包
        var last_nul = -1;
        for (var check_i = total_size - 1; check_i >= 0; check_i--) {
            if (buffer_peek(stream_buffer, check_i, buffer_u8) == 0) {
                last_nul = check_i;
                break;
            }
        }
        if (last_nul < 0) {
            network_destroy(csock);
            exit;
        }
    }

    var consumed = 0;
    while (consumed < total_size) {
        var nul_at = -1;
        for (var scan = consumed; scan < total_size; scan++) {
            if (buffer_peek(stream_buffer, scan, buffer_u8) == 0) {
                nul_at = scan;
                break;
            }
        }
        if (nul_at < 0) break;

        if (nul_at > consumed) {
            buffer_seek(stream_buffer, buffer_seek_start, consumed);
            var message = buffer_read(stream_buffer, buffer_string);
            server_process_message(csock, message);
        }
        consumed = nul_at + 1;

        // GameMaker 旧客户端会发送 10000 字节定长帧，跳过尾部补零
        while (consumed < total_size
            && buffer_peek(stream_buffer, consumed, buffer_u8) == 0) {
            consumed++;
        }
    }

    var remaining = total_size - consumed;
    if (remaining > 0 && consumed > 0) {
        var temp = buffer_create(remaining, buffer_fixed, 1);
        buffer_copy(stream_buffer, consumed, remaining, temp, 0);
        buffer_copy(temp, 0, remaining, stream_buffer, 0);
        buffer_delete(temp);
    }
    if (remaining > 20000) {
        network_destroy(csock);
        exit;
    }
    ds_map_replace(recv_lengths, csock, remaining);
}

if (type == network_type_disconnect) {
    var dead_socket = ds_map_find_value(map, "socket");
    if (ds_map_exists(host_window_sockets, dead_socket)) {
        ds_map_delete(host_window_sockets, dead_socket);
        host_window_count = max(0, host_window_count - 1);
    }
    var dead_state = ds_map_find_value(connection_states, dead_socket);
    if (dead_state == "upload") {
        ds_map_replace(transfer_cleanup_times, dead_socket, current_time + 1000);
    } else if (dead_state == "download") {
        server_cleanup_transfer_socket(dead_socket);
    }

    var index = ds_list_find_index(socket_list, dead_socket);
    if (index >= 0) {
        var exit_name = name_list[| index];
        if (ds_map_exists(recv_buffers, dead_socket)) {
            var dead_buffer = ds_map_find_value(recv_buffers, dead_socket);
            if (buffer_exists(dead_buffer)) buffer_delete(dead_buffer);
            ds_map_delete(recv_buffers, dead_socket);
            ds_map_delete(recv_lengths, dead_socket);
        }
        if (exit_name != "") {
            server_broadcast_text("&coly=" + exit_name + "已离开");
        }
        ds_list_delete(socket_list, index);
        ds_list_delete(name_list, index);
        ds_list_delete(ip_list, index);
        ds_list_delete(auth_list, index);
        ds_list_delete(last_seen, index);
    }
    if (ds_map_exists(connection_states, dead_socket)) {
        ds_map_delete(connection_states, dead_socket);
    }
    alarm_set(0, 1);
}
