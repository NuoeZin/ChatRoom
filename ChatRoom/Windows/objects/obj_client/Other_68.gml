map = async_load;
type = ds_map_find_value(map, "type");
var buf;

if (type == network_type_connect) {
    var connected_socket = ds_map_find_value(map, "socket");
    if (is_undefined(connected_socket)) {
        connected_socket = ds_map_find_value(map, "id");
    }
    if (connected_socket == socket) {
        send_heartbeat();
        exit;
    }
    if (connected_socket == upload_socket) {
        exit;
    }
    if (connected_socket == download_socket) {
        send_download_request();
        exit;
    }
}

if(type == network_type_data) {
    var event_socket = ds_map_find_value(map, "id");
    buf = ds_map_find_value(map, "buffer");

    if (event_socket == download_socket) {
        if (buffer_exists(buf) && download_buffer != noone) {
            var bytes = buffer_get_size(buf);
            var copy_bytes = min(bytes, download_size - download_received);
            if (copy_bytes > 0) {
                buffer_copy(buf, 0, copy_bytes, download_buffer, download_received);
                download_received += copy_bytes;
            }
            if (download_received >= download_size) download_ready = true;
        }
        exit;
    }
    if (event_socket == upload_socket) exit;
    if (event_socket != socket) exit;
    
    if (!is_undefined(buf) && buffer_exists(buf)) {
        var _size = buffer_get_size(buf);
        if (_size <= 0) exit;

        if (recv_buffer == noone || !buffer_exists(recv_buffer)) {
            recv_buffer = buffer_create(20000, buffer_fixed, 1);
            recv_temp = buffer_create(20000, buffer_fixed, 1);
            recv_start = 0;
            recv_end = 0;
        }

        var required = recv_end + _size;
        if (required > buffer_get_size(recv_buffer)) {
            var new_size = buffer_get_size(recv_buffer);
            while (new_size < required) new_size *= 2;
            buffer_resize(recv_buffer, new_size);
            buffer_resize(recv_temp, new_size);
        }

        buffer_copy(buf, 0, _size, recv_buffer, recv_end);
        recv_end += _size;

        // TCP 是字节流：一次事件可能包含半条、一条或多条消息
        while (recv_start < recv_end) {
            var nul_at = -1;
            for (var scan = recv_start; scan < recv_end; scan++) {
                if (buffer_peek(recv_buffer, scan, buffer_u8) == 0) {
                    nul_at = scan;
                    break;
                }
            }

            if (nul_at < 0) break;
            if (nul_at == recv_start) {
                recv_start++;
                continue;
            }

            buffer_seek(recv_buffer, buffer_seek_start, recv_start);
            getmes = buffer_read(recv_buffer, buffer_string);
            recv_start = nul_at + 1;
            process_server_message(getmes);

            // 跳过定长帧尾部的 NUL 填充
            while (recv_start < recv_end &&
                   buffer_peek(recv_buffer, recv_start, buffer_u8) == 0) {
                recv_start++;
            }
        }

        var remaining = recv_end - recv_start;
        if (remaining > 0 && recv_start > 0) {
            buffer_copy(recv_buffer, recv_start, remaining, recv_temp, 0);
            buffer_copy(recv_temp, 0, remaining, recv_buffer, 0);
        }
        recv_start = 0;
        recv_end = remaining;
    }
}

if(type == network_type_disconnect) {
    var disconnected_socket = ds_map_find_value(map, "socket");
    if (is_undefined(disconnected_socket)) {
        disconnected_socket = ds_map_find_value(map, "id");
    }
    if (disconnected_socket == upload_socket) {
        if (!upload_completed && upload_size > 0) {
            upload_failed = true;
            transfer_type = "upload";
            transfer_status_text = "上传连接中断";
            transfer_attention = !transfer_panel_active;
            ui_notify("文件上传连接中断");
        }
        reset_upload_transport();
        exit;
    }
    if (disconnected_socket == download_socket) {
        if (download_received >= download_size && download_size > 0) {
            download_ready = true;
        } else {
            download_failed = true;
            transfer_type = "download";
            transfer_status_text = "下载失败或已取消";
            transfer_attention = !transfer_panel_active;
            ui_notify("文件下载失败或已取消");
            if (download_buffer != noone && buffer_exists(download_buffer)) {
                buffer_delete(download_buffer);
            }
            download_buffer = noone;
        }
        download_socket = noone;
        exit;
    }
    if (disconnected_socket != socket) exit;
    if (socket == noone) exit;

    show_room_closed("房间已经关闭");
}
