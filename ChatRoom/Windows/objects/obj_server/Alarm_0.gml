if (!server_started) exit;

var player_count = server_registered_count();
var broadcast_data = "&sern=" + servername + "|" + string(player_count) + "|6510|" + room_id;

buffer_seek(broadcast_buffer, buffer_seek_start, 0);
buffer_write(broadcast_buffer, buffer_string, broadcast_data);

network_send_broadcast(broadcast_socket, 6511, broadcast_buffer, buffer_tell(broadcast_buffer));
alarm_set(0, 60);
