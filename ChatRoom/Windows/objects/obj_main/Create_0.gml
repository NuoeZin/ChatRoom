randomize();

// 房主页面的“进入聊天室”会启动第二个进程，并通过命令行参数直接进入本机房间
var auto_join = false;
var host_chat_window = false;
var auto_host = "127.0.0.1";
var auto_port = 6510;
var auto_name = "房主";
var arg_count = parameter_count();
for (var arg_i = 0; arg_i < arg_count; arg_i++) {
    if (parameter_string(arg_i) == "--auto-join") {
        auto_join = true;
        if (arg_i + 1 < arg_count) auto_host = parameter_string(arg_i + 1);
        if (arg_i + 2 < arg_count) auto_port = real(parameter_string(arg_i + 2));
        if (arg_i + 3 < arg_count) auto_name = parameter_string(arg_i + 3);
        break;
    }
    if (parameter_string(arg_i) == "--host-chat") {
        auto_join = true;
        host_chat_window = true;
        if (arg_i + 1 < arg_count) auto_host = parameter_string(arg_i + 1);
        if (arg_i + 2 < arg_count) auto_port = real(parameter_string(arg_i + 2));
        if (arg_i + 3 < arg_count) auto_name = url_decode_utf8(parameter_string(arg_i + 3));
        break;
    }
}
if (auto_join) {
    global.client_connect_server = auto_host;
    global.client_connect_port = auto_port;
    global.client_pending_name = auto_name;
    global.client_room_name = "本机聊天室";
    global.client_room_id = "";
    global.client_room_players = 1;
    global.host_chat_window = host_chat_window;
    room_goto(host_chat_window ? RoomHostChat : RoomC);
    exit;
}
global.host_chat_window = false;

globalvar font1;
globalvar font_mc;

// 字体只在进程内加载一次，返回主界面时复用已有全局字体
ui_ensure_fonts();
font_mc = global.font_universal;
font1 = global.font_universal;
settings_load();
settings_apply_font();

// 兼容旧版本事件中可能残留的字体变量名，避免出现
// “Variable obj_main.font_small not set before reading it.”
font_small = font_mc;
font_title = font_mc;
font_mc_title = font_mc;
font_mc_small = font_mc;
font_mc_large = font_mc;
font_item_name = font_mc;
font_item_info = font_mc;
font_item_title = font_mc;
font_item_small = font_mc;

globalvar client_connect_server;
globalvar client_connect_port;
client_connect_port = 6510;
globalvar client_pending_name;
client_pending_name = "";

globalvar client_room_name;
client_room_name = "聊天室";
globalvar client_room_id;
client_room_id = "";
globalvar client_room_players;
client_room_players = 0;
globalvar chat_input_blocked;
chat_input_blocked = false;

hover_create = false;
hover_join = false;
button_pressed = false;

bg_width = sprite_get_width(spr_background);
bg_height = sprite_get_height(spr_background);
scale_x = 640 / bg_width;
scale_y = 400 / bg_height;

button_width = 160;
button_height = 45;
button_y = 250;
button_gap = 50;
button1_x = (640 - (button_width * 2 + button_gap)) / 2;
button2_x = button1_x + button_width + button_gap;

button1_left = button1_x;
button1_right = button1_x + button_width;
button1_top = button_y;
button1_bottom = button_y + button_height;

button2_left = button2_x;
button2_right = button2_x + button_width;
button2_top = button_y;
button2_bottom = button_y + button_height;

color_button_normal = make_colour_rgb(70, 130, 180);      // 钢蓝色
color_button_hover = make_colour_rgb(120, 180, 230);      // 更浅的悬停色（变淡效果）
color_button_pressed = make_colour_rgb(50, 100, 150);     // 深钢蓝色
color_button_border = make_colour_rgb(40, 80, 120);       // 边框颜色
color_button_text = make_colour_rgb(240, 248, 255);       // 爱丽丝蓝（文字颜色）

color_title = make_colour_rgb(64, 64, 64);               // 标题深灰色
color_text = make_colour_rgb(220, 220, 220);             // 正文浅灰色
color_version = make_colour_rgb(150, 150, 150);          // 版本信息灰色

button_alpha_normal = 1.0;
button_alpha_hover = 1.0;
button_alpha_pressed = 1.0;
text_bg_alpha = 0.6;            // 文字背景透明度（降低以减少绘制负载）

button_radius = 8;

if (!sprite_exists(spr_background)) {
    show_debug_message("警告：背景精灵 spr_background 不存在！");
}

performance_counter = 0;

more_active = false;
more_copied_until = 0;
more_url = "https://github.com/NuoeZin/ChatRoom";
more_img = -1;
about_img_loaded = false;
