servername = "";
room_id = "";
server_started = false;
naming_active = true;
name_text = "";
name_error = "";
name_max_length = 30;

ui_ensure_fonts();
settings_load();

broadcast_buffer = noone;
myself = noone;
broadcast_socket = noone;
socket_list = noone;
name_list = noone;
ip_list = noone;
auth_list = noone;
recv_buffers = noone;
recv_lengths = noone;
last_seen = noone;
connection_states = noone;
pending_uploads = noone;
room_files = noone;
file_receive_buffers = noone;
file_receive_lengths = noone;
transfer_file_ids = noone;
transfer_cleanup_times = noone;
host_window_sockets = noone;
host_window_count = 0;
host_window_launch_pending = false;
host_window_launch_until = 0;
room_file_dir = "";
room_closing = false;
room_close_at = 0;

sendmes = "";
getmes = "";

room_start_time = current_time;

member_scroll_row = 0;
join_room_rect = [20, 350, 178, 378];
close_room_rect = [190, 350, 302, 378];
room_tab = 0;
room_info_tab_rect = [20, 72, 132, 106];
room_members_tab_rect = [140, 72, 252, 106];
room_modal = 0; // 0 无，1 关闭确认，2 加入房间昵称
join_room_name = "";
join_room_error = "";
room_confirm_ok_rect = [270, 272, 370, 304];
room_confirm_cancel_rect = [378, 272, 478, 304];

if (!variable_global_exists("win_exec_external")) {
    global.win_exec_external = external_define(
        "kernel32.dll", "WinExec", dll_stdcall, ty_real, 2,
        ty_string, ty_real
    );
}

server_close_and_return_main = function() {
    if (room_closing) return;
    room_closing = true;
    room_close_at = current_time + 300;
    server_broadcast_text("&roomclosed=1");
    room_modal = 0;
};

server_finish_close = function() {
    if (ds_exists(socket_list, ds_type_list)) {
        for (var close_i = 0; close_i < ds_list_size(socket_list); close_i++) {
            network_destroy(socket_list[| close_i]);
        }
    }
    if (myself != noone) network_destroy(myself);
    if (broadcast_socket != noone) network_destroy(broadcast_socket);

    if (ds_exists(room_files, ds_type_map)) {
        var file_key = ds_map_find_first(room_files);
        while (!is_undefined(file_key)) {
            var room_file = ds_map_find_value(room_files, file_key);
            if (!is_undefined(room_file) && file_exists(room_file.path)) {
                file_delete(room_file.path);
            }
            file_key = ds_map_find_next(room_files, file_key);
        }
        ds_map_destroy(room_files);
    }
    if (ds_exists(file_receive_buffers, ds_type_map)) {
        var buffer_key = ds_map_find_first(file_receive_buffers);
        while (!is_undefined(buffer_key)) {
            var receive_buffer = ds_map_find_value(file_receive_buffers, buffer_key);
            if (buffer_exists(receive_buffer)) buffer_delete(receive_buffer);
            buffer_key = ds_map_find_next(file_receive_buffers, buffer_key);
        }
        ds_map_destroy(file_receive_buffers);
    }
    if (ds_exists(pending_uploads, ds_type_map)) ds_map_destroy(pending_uploads);
    if (ds_exists(file_receive_lengths, ds_type_map)) ds_map_destroy(file_receive_lengths);
    if (ds_exists(transfer_file_ids, ds_type_map)) ds_map_destroy(transfer_file_ids);
    if (ds_exists(transfer_cleanup_times, ds_type_map)) ds_map_destroy(transfer_cleanup_times);
    if (ds_exists(host_window_sockets, ds_type_map)) ds_map_destroy(host_window_sockets);
    if (ds_exists(connection_states, ds_type_map)) ds_map_destroy(connection_states);

    // 本对象是持久对象；退出房间时必须主动销毁，否则旧房间状态会
    // 跟随进入主界面，并阻止下次创建房间时显示命名弹窗
    instance_destroy();
    room_goto(RoomMain);
};

server_sanitize_name = function(_value) {
    var value = string_trim(_value);
    value = string_replace_all(value, "\0", "");
    value = string_replace_all(value, "\r", "");
    value = string_replace_all(value, "\n", "");
    value = string_replace_all(value, ":", "");
    value = string_replace_all(value, "|", "");
    while (string_starts_with(value, "&")) {
        value = string_trim(string_delete(value, 1, 1));
    }
    if (string_length(value) > 15) value = string_copy(value, 1, 12) + "...";
    return value;
};

server_send_text = function(_target, _text) {
    if (!ds_exists(socket_list, ds_type_list)) return;
    if (ds_list_find_index(socket_list, _target) < 0) return;
    var size = string_byte_length(_text) + 1;
    var buf = buffer_create(size, buffer_fixed, 1);
    buffer_write(buf, buffer_string, _text);
    network_send_raw(_target, buf, size);
    buffer_delete(buf);
};

server_broadcast_text = function(_text) {
    if (!ds_exists(socket_list, ds_type_list)) return;
    var sent_sockets = ds_map_create();
    for (var i = 0; i < ds_list_size(socket_list); i++) {
        var target_socket = socket_list[| i];
        if (!ds_map_exists(sent_sockets, target_socket)) {
            ds_map_add(sent_sockets, target_socket, true);
            server_send_text(target_socket, _text);
        }
    }
    ds_map_destroy(sent_sockets);
};

server_registered_count = function() {
    var count = 0;
    if (ds_exists(name_list, ds_type_list)) {
        for (var i = 0; i < ds_list_size(name_list); i++) {
            if (name_list[| i] != "") count++;
        }
    }
    return count;
};

server_duplicate_name = function(_idx, _name) {
    for (var i = 0; i < ds_list_size(name_list); i++) {
        if (i != _idx && name_list[| i] != ""
            && string_lower(name_list[| i]) == string_lower(_name)) return true;
    }
    return false;
};

server_make_id = function(_length) {
    var chars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    var result = "";
    for (var i = 0; i < _length; i++) {
        result += string_char_at(chars, irandom(string_length(chars) - 1) + 1);
    }
    return result;
};

server_file_offer = function(_csock, _body) {
    if (!global.settings_file_enabled) {
        server_send_text(_csock, "&fileno=房间未开启文件分享");
        return;
    }
    var fields = string_split(_body, "|");
    if (array_length(fields) < 2) {
        server_send_text(_csock, "&fileno=文件信息不完整");
        return;
    }

    var file_name = filename_name(url_decode_utf8(fields[0]));
    file_name = string_replace_all(file_name, "|", "");
    file_name = string_replace_all(file_name, "\0", "");
    var file_size = real(fields[1]);
    if (file_name == "" || file_size <= 0) {
        server_send_text(_csock, "&fileno=文件信息无效");
        return;
    }
    if (file_size > 10 * 1024 * 1024) {
        server_send_text(_csock, "&fileno=单个文件不能超过 10 MB");
        return;
    }
    if (ds_map_size(room_files) >= 20) {
        server_send_text(_csock, "&fileno=房间文件数量已达上限");
        return;
    }

    var file_id = server_make_id(20);
    var token = server_make_id(32);
    var owner_idx = ds_list_find_index(socket_list, _csock);
    var sender = owner_idx >= 0 ? name_list[| owner_idx] : "访客";
    ds_map_add(pending_uploads, file_id, {
        token: token,
        name: file_name,
        size: floor(file_size),
        owner: _csock,
        sender: sender
    });
    server_send_text(_csock, "&fileok=" + file_id + "|" + token);
};

server_detach_socket = function(_csock) {
    var idx = ds_list_find_index(socket_list, _csock);
    if (idx < 0) return;
    ds_list_delete(socket_list, idx);
    ds_list_delete(name_list, idx);
    ds_list_delete(ip_list, idx);
    ds_list_delete(auth_list, idx);
    ds_list_delete(last_seen, idx);
};

server_begin_download = function(_csock, _file_id) {
    var record = ds_map_find_value(room_files, _file_id);
    if (is_undefined(record) || !file_exists(record.path)) {
        network_destroy(_csock);
        return;
    }
    var data = buffer_load(record.path);
    if (data == -1 || !buffer_exists(data)) {
        network_destroy(_csock);
        return;
    }
    network_send_raw(_csock, data, buffer_get_size(data));
    buffer_delete(data);
    server_detach_socket(_csock);
    ds_map_replace(connection_states, _csock, "download");
};

server_cleanup_transfer_socket = function(_csock) {
    if (ds_map_exists(transfer_cleanup_times, _csock)) {
        ds_map_delete(transfer_cleanup_times, _csock);
    }
    if (ds_map_exists(file_receive_buffers, _csock)) {
        var data = ds_map_find_value(file_receive_buffers, _csock);
        if (buffer_exists(data)) buffer_delete(data);
        ds_map_delete(file_receive_buffers, _csock);
    }
    if (ds_map_exists(file_receive_lengths, _csock)) {
        ds_map_delete(file_receive_lengths, _csock);
    }
    if (ds_map_exists(transfer_file_ids, _csock)) {
        ds_map_delete(transfer_file_ids, _csock);
    }
    if (ds_map_exists(connection_states, _csock)) {
        ds_map_delete(connection_states, _csock);
    }
    if (ds_map_exists(recv_buffers, _csock)) {
        var stream = ds_map_find_value(recv_buffers, _csock);
        if (buffer_exists(stream)) buffer_delete(stream);
        ds_map_delete(recv_buffers, _csock);
    }
    if (ds_map_exists(recv_lengths, _csock)) {
        ds_map_delete(recv_lengths, _csock);
    }
};

server_finalize_upload = function(_csock) {
    var file_id = ds_map_find_value(transfer_file_ids, _csock);
    var pending = ds_map_find_value(pending_uploads, file_id);
    var data = ds_map_find_value(file_receive_buffers, _csock);
    var received = ds_map_find_value(file_receive_lengths, _csock);
    if (is_undefined(pending) || is_undefined(data) || !buffer_exists(data)
        || received != pending.size) {
        if (is_undefined(pending) || is_undefined(pending.owner)) {
            network_destroy(_csock);
        } else {
            server_send_text(pending.owner, "&fileno=文件上传不完整");
            network_destroy(_csock);
        }
        server_cleanup_transfer_socket(_csock);
        return;
    }

    if (!directory_exists(room_file_dir)) directory_create(room_file_dir);
    var file_path = room_file_dir + "/" + room_id + "_" + file_id + ".bin";
    buffer_save(data, file_path);
    if (!file_exists(file_path)) {
        server_send_text(pending.owner, "&fileno=无法保存上传文件");
        network_destroy(_csock);
        server_cleanup_transfer_socket(_csock);
        return;
    }

    ds_map_add(room_files, file_id, {
        name: pending.name,
        size: pending.size,
        sender: pending.sender,
        path: file_path
    });
    ds_map_delete(pending_uploads, file_id);
    server_broadcast_text("&file=" + file_id + "|"
        + url_encode_utf8(pending.name) + "|" + string(pending.size) + "|"
        + url_encode_utf8(pending.sender) + "|");
    server_send_text(pending.owner, "&fileupok=" + file_id);
    network_destroy(_csock);
    server_cleanup_transfer_socket(_csock);
    alarm_set(0, 1);
};

server_begin_upload = function(_csock, _handshake, _stream_buffer, _total_size, _data_offset) {
    var auth = string_split(string_copy(_handshake, 5,
        string_length(_handshake) - 4), "|");
    if (array_length(auth) < 2) {
        network_destroy(_csock);
        return;
    }
    var file_id = auth[0];
    var pending = ds_map_find_value(pending_uploads, file_id);
    if (is_undefined(pending) || pending.token != auth[1]) {
        network_destroy(_csock);
        return;
    }

    server_detach_socket(_csock);
    var upload_data = buffer_create(pending.size, buffer_grow, 1);
    var remainder = min(max(0, _total_size - _data_offset),
        pending.size);
    if (remainder > 0) {
        buffer_copy(_stream_buffer, _data_offset, remainder, upload_data, 0);
    }
    ds_map_add(file_receive_buffers, _csock, upload_data);
    ds_map_add(file_receive_lengths, _csock, remainder);
    ds_map_add(transfer_file_ids, _csock, file_id);
    ds_map_replace(connection_states, _csock, "upload");
    if (remainder >= pending.size) server_finalize_upload(_csock);
};

server_append_upload = function(_csock, _incoming) {
    var file_id = ds_map_find_value(transfer_file_ids, _csock);
    var pending = ds_map_find_value(pending_uploads, file_id);
    var data = ds_map_find_value(file_receive_buffers, _csock);
    if (is_undefined(pending) || is_undefined(data) || !buffer_exists(data)) {
        network_destroy(_csock);
        return;
    }
    var received = ds_map_find_value(file_receive_lengths, _csock);
    var incoming_size = buffer_get_size(_incoming);
    var copy_size = min(incoming_size, pending.size - received);
    if (copy_size > 0) {
        if (received + copy_size > buffer_get_size(data)) {
            buffer_resize(data, received + copy_size);
        }
        buffer_copy(_incoming, 0, copy_size, data, received);
        received += copy_size;
        ds_map_replace(file_receive_lengths, _csock, received);
    }
    if (received >= pending.size) server_finalize_upload(_csock);
};

server_process_message = function(_csock, _message) {
    var idx = ds_list_find_index(socket_list, _csock);
    if (idx < 0 || _message == "") return;
    if (string_byte_length(_message) > 2000) return;
    last_seen[| idx] = current_time;

    if (_message == "&discover=1") {
        server_send_text(_csock, "&sern=" + servername + "|"
            + string(server_registered_count()) + "|6510|" + room_id);
        network_destroy(_csock);
        return;
    }

    if (_message == "&hostwindow=1") {
        if (!ds_map_exists(host_window_sockets, _csock)) {
            ds_map_add(host_window_sockets, _csock, true);
            host_window_count++;
        }
        host_window_launch_pending = false;
        return;
    }

    if (string_starts_with(_message, "&ping=")) {
        server_send_text(_csock, "&pong=" + string_copy(
            _message, 7, string_length(_message) - 6
        ));
        return;
    }

    if (!auth_list[| idx]) {
        if (string_starts_with(_message, "&auth=")) {
            if (global.settings_room_password == ""
                || string_copy(_message, 7, string_length(_message) - 6)
                   == global.settings_room_password) {
                auth_list[| idx] = true;
                server_send_text(_csock, "&authok=1");
            } else {
                server_send_text(_csock, "&autherr=房间密码错误");
            }
        }
        return;
    }

    if (name_list[| idx] == "") {
        if (string_starts_with(_message, "&name=")) {
            var gotname = server_sanitize_name(
                string_copy(_message, 7, string_length(_message) - 6)
            );
            if (gotname == "") {
                server_send_text(_csock, "&nameerr=昵称不能为空");
                return;
            }
            if (server_duplicate_name(idx, gotname)) {
                server_send_text(_csock, "&nameerr=昵称已被使用，请重填");
                return;
            }
            name_list[| idx] = gotname;
            server_broadcast_text("&coly=" + gotname + "已加入");
            server_send_text(_csock, "&count=" + string(server_registered_count()));
            server_send_text(_csock,
                "&roominfo=file=" + (global.settings_file_enabled ? "1" : "0")
                + ",password="
                + (global.settings_room_password == "" ? "0" : "1"));
            alarm_set(0, 1);
        }
        return;
    }

    if (string_starts_with(_message, "&")) {
        if (string_starts_with(_message, "&cap=file1")) {
        } else if (string_starts_with(_message, "&fileoffer=")) {
            server_file_offer(_csock, string_copy(
                _message, 12, string_length(_message) - 11
            ));
        }
        return;
    }

    var colon = string_pos(":", _message);
    var content = (colon > 0)
        ? string_copy(_message, colon + 1, string_length(_message) - colon)
        : _message;
    if (content == "") return;
    server_broadcast_text(name_list[| idx] + ":" + content);
};
