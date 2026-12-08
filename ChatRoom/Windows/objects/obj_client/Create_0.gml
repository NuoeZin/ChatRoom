ui_ensure_fonts();

socket = noone;
Talkstr_list = noone;
textbox_1 = noone;
return_pressed = false;
chat_scroll = 0;
chat_file_click_rects = [];
name = "";
sendmes = "";
getmes = "";
file_enabled = false;
file_button_hover = false;
file_dialog_active = false;
host_chat_window = variable_global_exists("host_chat_window") && global.host_chat_window;
host_window_registered = false;

auth_active = false;
auth_text = "";
auth_error = "";
registration_pending = false;
registration_sent = false;
hello_received = false;

upload_socket = noone;
upload_connect_at = 0;
upload_handshake_sent = false;
upload_path = "";
upload_name = "";
upload_size = 0;
upload_file_id = "";
upload_token = "";
upload_buffer = noone;
upload_sent_bytes = 0;
upload_last_send_at = 0;
upload_completed = false;
upload_failed = false;
download_socket = noone;
download_connect_at = 0;
download_handshake_sent = false;
download_request_id = "";
download_name = "";
download_size = 0;
download_received = 0;
download_buffer = noone;
download_ready = false;
download_saved_path = "";
download_completed = false;
download_failed = false;
file_confirm_active = false;
file_confirm_id = "";
file_confirm_name = "";
file_confirm_size = 0;
transfer_button_visible = false;
transfer_attention = false;
transfer_panel_active = false;
transfer_type = "";
transfer_status_text = "";
room_closed_active = false;
room_closed_message = "";

// 自己发送的消息先立即显示，稍后丢弃服务器返回的同一条回显
local_echo_payloads = [];
local_echo_times = [];
local_echo_timeout_ms = 15000;

server_alive = false;
last_server_response = current_time;
last_heartbeat_sent = current_time;
heartbeat_interval_ms = 3000;
heartbeat_timeout_ms = 9000;
recv_buffer = noone;
recv_temp = noone;
recv_start = 0;
recv_end = 0;

naming_active = false;
name_text = "";
name_error = "";
name_max_length = 15;

info_active = false;
online_count = 0;
connect_time = current_time;
chat_draft = "";

if (!variable_global_exists("win_exec_external")) {
    global.win_exec_external = external_define(
        "kernel32.dll", "WinExec", dll_stdcall, ty_real, 2,
        ty_string, ty_real
    );
}

if (!variable_global_exists("client_room_name")) global.client_room_name = "聊天室";
if (!variable_global_exists("client_room_id")) global.client_room_id = "";
if (!variable_global_exists("client_room_players")) global.client_room_players = 0;
if (!variable_global_exists("chat_input_blocked")) global.chat_input_blocked = false;
global.chat_input_blocked = false;
online_count = max(0, client_room_players);

create_chat_textbox = function(_text) {
    if (is_undefined(_text)) _text = "";
    if (instance_exists(textbox_1)) {
        instance_destroy(textbox_1);
    }
    var input_width = file_enabled ? 486 : 516;
    textbox_1 = textbox_create(12, 356, input_width, 26, _text, "输入消息，Enter 发送", 200, true, false);
    textbox_set_font(textbox_1, font_mc, ui_ink(), 20, 1.5);
    with (textbox_1) {
        submit_owner = other.id;
        curt.fo = true;
        draw.dc = 30;
        draw.re = true;
        keyboard_string = "";
    }
};

transfer_is_active = function() {
    return upload_socket != noone || download_socket != noone;
};

open_transfer_panel = function() {
    if (!transfer_button_visible || transfer_panel_active) return;
    transfer_panel_active = true;
    transfer_attention = false;
    global.chat_input_blocked = true;
    chat_draft = instance_exists(textbox_1) ? textbox_return(textbox_1) : "";
    if (instance_exists(textbox_1)) {
        instance_destroy(textbox_1);
        textbox_1 = noone;
    }
};

close_transfer_panel = function() {
    if (!transfer_panel_active) return;
    transfer_panel_active = false;
    global.chat_input_blocked = false;
    if (!info_active && !auth_active && !naming_active && !file_confirm_active) {
        create_chat_textbox(chat_draft);
        chat_draft = "";
    }
};

show_room_closed = function(_message) {
    if (room_closed_active) return;
    room_closed_active = true;
    room_closed_message = _message == "" ? "房间已经关闭" : _message;
    server_alive = false;
    global.chat_input_blocked = true;
    if (socket != noone) {
        network_destroy(socket);
        socket = noone;
    }
    if (upload_socket != noone) {
        network_destroy(upload_socket);
        upload_socket = noone;
    }
    if (download_socket != noone) {
        network_destroy(download_socket);
        download_socket = noone;
    }
};

chat_append_message = function(_message) {
    if (!ds_exists(Talkstr_list, ds_type_list)) {
        Talkstr_list = ds_list_create();
    }
    ds_list_add(Talkstr_list, _message);
    if (ds_list_size(Talkstr_list) > 500) {
        ds_list_delete(Talkstr_list, 0);
    }
    if (chat_scroll <= 1) chat_scroll = 0;
};

client_send_protocol = function(_text) {
    if (socket == noone || !server_alive) return false;
    var payload_size = string_byte_length(_text) + 1;
    var buf = buffer_create(payload_size, buffer_fixed, 1);
    buffer_write(buf, buffer_string, _text);
    network_send_raw(socket, buf, payload_size);
    buffer_delete(buf);
    return true;
};

sanitize_client_name = function(_text) {
    var value = string_trim(_text);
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

send_name_registration = function() {
    if (socket == noone || registration_sent || name == "") return;
    if (!hello_received && current_time - connect_time < 700) return;
    registration_sent = client_send_protocol("&name=" + name);
    registration_pending = registration_sent;
};

chat_wrap_text = function(_text, _max_width, _continuation_indent) {
    if (is_undefined(_continuation_indent)) _continuation_indent = 0;
    var result = [];
    var paragraphs = string_split(_text, "\n");
    for (var p = 0; p < array_length(paragraphs); p++) {
        var current = "";
        var paragraph = paragraphs[p];
        if (paragraph == "") {
            array_push(result, "");
        } else {
            for (var i = 1; i <= string_length(paragraph); i++) {
                var ch = string_char_at(paragraph, i);
                var test = current + ch;
                var available_width = _max_width
                    - ((array_length(result) > 0) ? _continuation_indent : 0);
                if (current != "" &&
                    string_width_mixed(test, font_mc, font1) > available_width) {
                    array_push(result, current);
                    current = ch;
                } else {
                    current = test;
                }
            }
            if (current != "") array_push(result, current);
        }
    }
    if (array_length(result) == 0) array_push(result, "");
    return result;
};

send_download_request = function() {
    if (download_socket == noone || download_handshake_sent) return;
    var down = "&down=" + download_request_id;
    var down_size = string_byte_length(down) + 1;
    var down_buffer = buffer_create(down_size, buffer_fixed, 1);
    buffer_write(down_buffer, buffer_string, down);
    network_send_raw(download_socket, down_buffer, down_size);
    buffer_delete(down_buffer);
    download_handshake_sent = true;
};

send_upload_payload = function() {
    if (upload_socket == noone || upload_completed
        || upload_buffer == noone || !buffer_exists(upload_buffer)
        || upload_size <= 0) return;

    if (!upload_handshake_sent) {
        var handshake = "&up=" + upload_file_id + "|" + upload_token;
        var handshake_size = string_byte_length(handshake) + 1;
        var handshake_buffer = buffer_create(handshake_size, buffer_fixed, 1);
        buffer_write(handshake_buffer, buffer_string, handshake);
        network_send_raw(upload_socket, handshake_buffer, handshake_size);
        buffer_delete(handshake_buffer);
        upload_handshake_sent = true;
        upload_sent_bytes = 0;
        upload_last_send_at = current_time;
        transfer_status_text = "正在上传";
        return;
    }

    if (upload_sent_bytes >= upload_size) return;
    if (current_time - upload_last_send_at < 10) return;

    var chunk_size = min(32 * 1024, upload_size - upload_sent_bytes);
    var chunk = buffer_create(chunk_size, buffer_fixed, 1);
    buffer_copy(upload_buffer, upload_sent_bytes, chunk_size, chunk, 0);
    network_send_raw(upload_socket, chunk, chunk_size);
    buffer_delete(chunk);
    upload_sent_bytes += chunk_size;
    upload_last_send_at = current_time;
    if (upload_sent_bytes >= upload_size) {
        transfer_status_text = "等待服务器确认";
    }
};

start_file_download = function(_file_id, _display_name, _size, _confirmed) {
    if (is_undefined(_confirmed)) _confirmed = false;
    if (_file_id == "" || _size <= 0) return;
    var ext = string_lower(filename_ext(_display_name));
    var dangerous = ext == ".exe" || ext == ".bat" || ext == ".cmd"
                 || ext == ".scr" || ext == ".msi" || ext == ".apk"
                 || ext == ".js" || ext == ".vbs" || ext == ".lnk";
    if (dangerous && !_confirmed) {
        file_confirm_active = true;
        file_confirm_id = _file_id;
        file_confirm_name = _display_name;
        file_confirm_size = _size;
        return;
    }
    if (download_socket != noone) {
        ui_notify("已有文件正在下载，请稍候");
        return;
    }
    download_name = _display_name;
    download_request_id = _file_id;
    download_handshake_sent = false;
    download_size = _size;
    download_received = 0;
    download_ready = false;
    download_completed = false;
    download_failed = false;
    download_saved_path = "";
    transfer_type = "download";
    transfer_status_text = "正在连接下载通道";
    transfer_button_visible = true;
    transfer_attention = !transfer_panel_active;
    download_buffer = buffer_create(_size + 1, buffer_grow, 1);
    download_socket = network_create_socket(network_socket_tcp);
    download_connect_at = current_time;
    network_set_config(network_config_connect_timeout, 10000);
    var result = network_connect_raw(download_socket, client_connect_server, client_connect_port);
    if (result < 0) {
        buffer_delete(download_buffer);
        download_buffer = noone;
        network_destroy(download_socket);
        download_socket = noone;
        download_failed = true;
        transfer_status_text = "下载通道连接失败";
        ui_notify("无法开始下载文件");
        return;
    }
};

start_file_upload_path = function(path) {
    if (!file_enabled) return;
    if (upload_socket != noone) {
        ui_notify("已有文件正在上传，请稍候");
        return;
    }
    if (path == "") return;
    if (upload_buffer != noone && buffer_exists(upload_buffer)) {
        buffer_delete(upload_buffer);
    }
    upload_buffer = buffer_load(path);
    if (upload_buffer == noone || !buffer_exists(upload_buffer)) {
        upload_buffer = noone;
        ui_notify("无法读取该文件");
        return;
    }
    var size = buffer_get_size(upload_buffer);
    if (size <= 0) {
        buffer_delete(upload_buffer);
        upload_buffer = noone;
        ui_notify("文件不能为空");
        return;
    }
    if (size > 10 * 1024 * 1024) {
        buffer_delete(upload_buffer);
        upload_buffer = noone;
        ui_notify("单个文件不能超过 10 MB");
        return;
    }
    upload_path = path;
    upload_name = filename_name(path);
    upload_size = size;
    upload_sent_bytes = 0;
    upload_completed = false;
    upload_failed = false;
    transfer_type = "upload";
    transfer_status_text = "等待服务器分配上传通道";
    transfer_button_visible = true;
    transfer_attention = !transfer_panel_active;
    var offer = "&fileoffer=" + url_encode_utf8(upload_name)
            + "|" + string(size) + "|";
    if (!client_send_protocol(offer)) {
        upload_failed = true;
        transfer_status_text = "服务器连接不可用";
        ui_notify("服务器连接不可用");
    }
};

reset_upload_transport = function() {
    if (upload_socket != noone) {
        network_destroy(upload_socket);
        upload_socket = noone;
    }
    if (upload_buffer != noone && buffer_exists(upload_buffer)) {
        buffer_delete(upload_buffer);
    }
    upload_buffer = noone;
    upload_file_id = "";
    upload_token = "";
    upload_handshake_sent = false;
    upload_sent_bytes = 0;
    upload_last_send_at = 0;
};

start_file_upload = function() {
    file_dialog_active = true;
    var path = get_open_filename("所有文件|*.*", "");
    file_dialog_active = false;
    last_server_response = current_time;
    last_heartbeat_sent = current_time;
    if (path != "") start_file_upload_path(path);
};

process_server_message = function(_message) {
    last_server_response = current_time;
    server_alive = true;

    if (_message == "") return;
    if (string_starts_with(_message, "&pong=")) return;
    if (string_starts_with(_message, "&sern=")) return;
    if (string_starts_with(_message, "&hello=")) {
        hello_received = true;
        return;
    }
    if (string_starts_with(_message, "&authreq=")) {
        auth_active = true;
        auth_text = "";
        auth_error = "";
        naming_active = false;
        return;
    }
    if (string_starts_with(_message, "&authok=")) {
        auth_active = false;
        send_name_registration();
        return;
    }
    if (string_starts_with(_message, "&autherr=")) {
        auth_active = true;
        auth_error = string_copy(_message, 10, string_length(_message) - 9);
        return;
    }
    if (string_starts_with(_message, "&nameerr=")) {
        registration_sent = false;
        registration_pending = false;
        naming_active = true;
        name_text = name;
        name_error = string_copy(_message, 10, string_length(_message) - 9);
        return;
    }
    if (string_starts_with(_message, "&roominfo=")) {
        var was_enabled = file_enabled;
        file_enabled = string_pos("file=1", _message) > 0;
        if (file_enabled) client_send_protocol("&cap=file1");
        if (file_enabled != was_enabled && instance_exists(textbox_1)) {
            create_chat_textbox(textbox_return(textbox_1));
        }
        return;
    }
    if (string_starts_with(_message, "&count=")) {
        var count_text = string_copy(_message, 8, string_length(_message) - 7);
        var server_count = real(count_text);
        if (is_real(server_count)) online_count = max(0, floor(server_count));
        if (host_chat_window && !host_window_registered) {
            host_window_registered = client_send_protocol("&hostwindow=1");
        }
        return;
    }
    if (string_starts_with(_message, "&coly=")) {
        if (string_pos("已加入", _message) > 0) {
            online_count++;
        } else if (string_pos("已离开", _message) > 0) {
            online_count = max(0, online_count - 1);
        }
        chat_append_message(_message);
        return;
    }
    if (string_starts_with(_message, "&file=")) {
        chat_append_message(_message);
        return;
    }
    if (string_starts_with(_message, "&fileok=")) {
        var body = string_copy(_message, 9, string_length(_message) - 8);
        var split = string_pos("|", body);
        if (split > 0) {
            upload_file_id = string_copy(body, 1, split - 1);
            upload_token = string_copy(body, split + 1, string_length(body) - split);
            upload_socket = network_create_socket(network_socket_tcp);
            upload_connect_at = current_time;
            upload_handshake_sent = false;
            upload_sent_bytes = 0;
            transfer_type = "upload";
            transfer_status_text = "正在连接上传通道";
            transfer_button_visible = true;
            transfer_attention = !transfer_panel_active;
            var result = network_connect_raw(
                upload_socket, client_connect_server, client_connect_port
            );
            if (result < 0) {
                network_destroy(upload_socket);
                upload_socket = noone;
                upload_failed = true;
                transfer_status_text = "无法连接上传通道";
                ui_notify("无法连接文件上传通道");
            }
        }
        return;
    }
    if (string_starts_with(_message, "&fileno=")) {
        reset_upload_transport();
        upload_failed = true;
        upload_completed = false;
        transfer_status_text = "文件发送失败";
        ui_notify("文件发送失败："
            + string_copy(_message, 9, string_length(_message) - 8));
        return;
    }
    if (string_starts_with(_message, "&fileupok=")) {
        reset_upload_transport();
        upload_completed = true;
        upload_failed = false;
        upload_sent_bytes = upload_size;
        transfer_type = "upload";
        transfer_status_text = "上传完成";
        transfer_button_visible = true;
        transfer_attention = !transfer_panel_active;
        return;
    }
    if (string_starts_with(_message, "&filedel=")) return;
    if (string_starts_with(_message, "&roomclosed=")) {
        show_room_closed("房主已经关闭房间");
        return;
    }

    // 未知 & 命令绝不能进入聊天内容
    if (string_starts_with(_message, "&")) return;

    var locally_displayed = false;
    var echo_count = array_length(local_echo_payloads);
    for (var i = 0; i < echo_count; i++) {
        if (local_echo_payloads[i] == _message &&
            current_time - local_echo_times[i] <= local_echo_timeout_ms) {
            array_delete(local_echo_payloads, i, 1);
            array_delete(local_echo_times, i, 1);
            locally_displayed = true;
            break;
        }
    }

    if (!locally_displayed) chat_append_message(_message);
};

// 发送轻量心跳，服务器会回复 &pong=
send_heartbeat = function() {
    if (socket == noone) return;

    var payload = "&ping=" + string(current_time);
    client_send_protocol(payload);

    last_heartbeat_sent = current_time;
};

send_chat_message = function() {
    if (!instance_exists(textbox_1)) return;
    var msg = textbox_return(textbox_1);
    if (msg == "") return;
    if (socket == noone) return;
    if (!server_alive ||
        current_time - last_server_response > heartbeat_timeout_ms) {
        server_alive = false;
        return;
    }

    var payload = name + ":" + msg;
    client_send_protocol(payload);

    array_push(local_echo_payloads, payload);
    array_push(local_echo_times, current_time);
    chat_append_message(payload);

    create_chat_textbox("");
};

if (socket != noone) {
    network_destroy(socket);
    socket = noone;
}

if (ds_exists(Talkstr_list, ds_type_list)) {
    ds_list_destroy(Talkstr_list);
    Talkstr_list = noone;
}

if (instance_exists(textbox_1)) {
    instance_destroy(textbox_1);
    textbox_1 = noone;
}

socket = network_create_socket(network_socket_tcp);
network_set_config(network_config_connect_timeout, 10000);

if (!is_string(client_connect_server) || client_connect_server == "") {
    ui_notify("服务器地址无效！");
    room_goto(RoomCchoose);
    exit;
}

var connect_port = 6510;
if (variable_global_exists("client_connect_port") && is_real(client_connect_port) && client_connect_port > 0) {
    connect_port = client_connect_port;
}
connect = network_connect_raw(socket, client_connect_server, connect_port);

if (connect < 0) {
    ui_notify("连接服务器失败！请检查服务器地址或网络连接");
    room_goto(RoomCchoose);
} else {
    connect_time = current_time;
    last_server_response = current_time;
    last_heartbeat_sent = current_time;
    server_alive = true;
    recv_buffer = buffer_create(20000, buffer_fixed, 1);
    recv_temp = buffer_create(20000, buffer_fixed, 1);
    recv_start = 0;
    recv_end = 0;
    Talkstr_list = ds_list_create();
    sendmes = "";
    getmes = "";
    return_pressed = false;

    // 从房间列表带入昵称：直接发送并进入聊天，跳过本房间的昵称弹窗
    var pending_name = "";
    if (variable_global_exists("client_pending_name") && is_string(global.client_pending_name)) {
        pending_name = string_trim(global.client_pending_name);
    }

    if (pending_name != "") {
        name = sanitize_client_name(pending_name);
        global.client_pending_name = "";
        registration_pending = true;
        registration_sent = false;
        naming_active = (name == "");
        create_chat_textbox("");
    } else {
        // 兜底：没有带入昵称时，仍在聊天界面弹出昵称设置
        naming_active = true;
        name_text = "";
        name_error = "";
    }
}
