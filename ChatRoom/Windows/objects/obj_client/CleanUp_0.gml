global.chat_input_blocked = false;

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
if (upload_buffer != noone && buffer_exists(upload_buffer)) {
    buffer_delete(upload_buffer);
    upload_buffer = noone;
}
if (download_buffer != noone && buffer_exists(download_buffer)) {
    buffer_delete(download_buffer);
    download_buffer = noone;
}

if (ds_exists(Talkstr_list, ds_type_list)) {
    ds_list_destroy(Talkstr_list);
    Talkstr_list = noone;
}

if (recv_buffer != noone && buffer_exists(recv_buffer)) {
    buffer_delete(recv_buffer);
    recv_buffer = noone;
}

if (recv_temp != noone && buffer_exists(recv_temp)) {
    buffer_delete(recv_temp);
    recv_temp = noone;
}

if (instance_exists(textbox_1)) {
    instance_destroy(textbox_1);
    textbox_1 = noone;
}
