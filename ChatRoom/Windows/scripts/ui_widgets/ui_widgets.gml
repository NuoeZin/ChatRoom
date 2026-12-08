function add_font_r(file, size, bold, last_code) {
    if (is_undefined(last_code)) last_code = 0xFFFF;

    var f = font_add("resources/" + file, size, bold, false, 0, last_code);
    if (f < 0) f = font_add("datafiles/resources/" + file, size, bold, false, 0, last_code);
    if (f < 0) f = font_add(file, size, bold, false, 0, last_code);
    if (f < 0) f = font_add("datafiles/" + file, size, bold, false, 0, last_code);

    // 极端情况下（resources 丢失）回退到系统字体，尽量保证程序仍可运行
    if (f < 0) {
        var windir = environment_get_variable("WINDIR");
        if (windir != "") {
            f = font_add(windir + "/Fonts/msyh.ttc", size, bold, false, 0, last_code);
            if (f < 0) f = font_add(windir + "/Fonts/simhei.ttf", size, bold, false, 0, last_code);
        }
    }

    return f;
}

function ui_load_embedded_universal_font() {
    var path = embedded_noto_font_path();
    if (path != "" && file_exists(path)) {
        var f = font_add(path, 12, false, false, 0, 0xFFFF);
        if (f >= 0) return f;
    }

    // 极少数环境无法解析缓存文件时，使用系统中文字体兜底
    var windir = environment_get_variable("WINDIR");
    if (windir != "") {
        var fallback = font_add(windir + "/Fonts/msyh.ttc", 12, false, false, 0, 0xFFFF);
        if (fallback >= 0) return fallback;
        fallback = font_add(windir + "/Fonts/simhei.ttf", 12, false, false, 0, 0xFFFF);
        if (fallback >= 0) return fallback;
    }
    return -1;
}

function ui_script_key_for_code(code) {
    if ((code >= 0x0600 && code <= 0x06FF)
        || (code >= 0x0750 && code <= 0x077F)
        || (code >= 0x08A0 && code <= 0x08FF)
        || (code >= 0xFB50 && code <= 0xFDFF)
        || (code >= 0xFE70 && code <= 0xFEFF)) return "arabic";
    if (code >= 0x0590 && code <= 0x05FF) return "hebrew";
    if ((code >= 0x0900 && code <= 0x097F)
        || (code >= 0xA8E0 && code <= 0xA8FF)) return "devanagari";
    if (code >= 0x0E00 && code <= 0x0E7F) return "thai";
    if (code >= 0x0980 && code <= 0x09FF) return "bengali";
    if (code >= 0x10A0 && code <= 0x10FF) return "georgian";
    if ((code >= 0x0C00 && code <= 0x0C7F)) return "telugu";
    return "";
}

function ui_script_font_for_code(code) {
    var key = ui_script_key_for_code(code);
    if (key == "") return -1;
    if (!variable_global_exists("script_fonts")) {
        global.script_fonts = ds_map_create();
    }
    if (ds_map_exists(global.script_fonts, key)) {
        return global.script_fonts[? key];
    }

    var path = embedded_script_font_path(key);
    var f = -1;
    if (path != "" && file_exists(path)) {
        f = font_add(path, 12, false, false, 0, 0xFFFF);
    }
    ds_map_add(global.script_fonts, key, f);
    return f;
}

function ui_ensure_fonts() {
    if (!variable_global_exists("font_universal")
        || global.font_universal < 0) {
        global.font_universal = ui_load_embedded_universal_font();
    }
    global.font_mc = global.font_universal;
    global.font1 = global.font_universal;
    global.font_cn = global.font_universal;
    global.font_latin = global.font_universal;
}

function ui_latin_font() {
    ui_ensure_fonts();
    return global.font_universal;
}

function ui_cn_font() {
    ui_ensure_fonts();
    return global.font_universal;
}

function font_char_mode(code) {
    if (code >= 0x20 && code <= 0x024F) return 1;        // ASCII、拉丁扩展
    if (code >= 0x0370 && code <= 0x052F) return 1;      // 希腊、西里尔字母
    if (code >= 0x1100 && code <= 0x11FF) return 1;      // 韩文 Jamo
    if (code >= 0x3130 && code <= 0x318F) return 1;      // 韩文兼容 Jamo
    if (code >= 0xAC00 && code <= 0xD7AF) return 1;      // 韩文音节
    if (code >= 0x3400 && code <= 0x4DBF) return 0;      // CJK 扩展 A
    if (code >= 0x4E00 && code <= 0x9FFF) return 0;      // CJK 统一表意文字
    if (code >= 0xF900 && code <= 0xFAFF) return 0;      // CJK 兼容表意文字
    if (code >= 0x20000 && code <= 0x2FA1F) return 0;    // CJK 扩展 B 及以上
    if (code >= 0x3000 && code <= 0x303F) return 0;      // 中文标点
    if (code >= 0xFF00 && code <= 0xFFEF) return 0;      // 全角字符
    if (code >= 0x2000 && code <= 0x2BFF) return 0;      // 常用符号
    return 2;
}

function font_char_uses_mc(code) {
    return font_char_mode(code) == 0;
}

function font_for_char(code, font_mc, font_fallback) {
    ui_ensure_fonts();
    var script_font = ui_script_font_for_code(code);
    if (script_font >= 0) return script_font;
    return global.font_universal >= 0 ? global.font_universal : font_mc;
}

function string_width_mixed(text, font_mc, font_cn) {
    if (text == "") return 0;

    var old_font = draw_get_font();
    var total = 0;
    var len = string_length(text);
    var current_font = -1;
    var run = "";

    for (var i = 1; i <= len; i++) {
        var ch = string_char_at(text, i);
        var char_font = font_for_char(string_ord_at(text, i), font_mc, font_cn);

        if (char_font != current_font && run != "") {
            draw_set_font(current_font);
            total += string_width(run);
            run = "";
        }

        current_font = char_font;
        run += ch;
    }

    if (run != "") {
        draw_set_font(current_font);
        total += string_width(run);
    }

    draw_set_font(old_font);
    return total;
}

function draw_text_mixed(x, y, text, font_mc, font_cn, line_height) {
    if (text == "") return;

    var old_font = draw_get_font();
    var old_halign = draw_get_halign();
    var old_valign = draw_get_valign();
    var lines = string_split(text, "\n");
    var line_count = array_length(lines);
    var single_line = (line_count == 1);
    var draw_y = y;

    if (!single_line) {
        if (old_valign == fa_middle) {
            draw_y = y - (line_count * line_height) * 0.5;
        } else if (old_valign == fa_bottom) {
            draw_y = y - line_count * line_height;
        }
    }

    for (var li = 0; li < line_count; li++) {
        var line = lines[li];
        var total_w = string_width_mixed(line, font_mc, font_cn);
        var start_x = x;

        if (old_halign == fa_center) {
            start_x = x - total_w * 0.5;
        } else if (old_halign == fa_right) {
            start_x = x - total_w;
        }

        var cx = start_x;
        var len = string_length(line);
        var current_font = -1;
        var run = "";

        draw_set_halign(fa_left);
        draw_set_valign(single_line ? old_valign : fa_top);
        for (var i = 1; i <= len; i++) {
            var ch = string_char_at(line, i);
            var char_font = font_for_char(string_ord_at(line, i), font_mc, font_cn);

            if (char_font != current_font && run != "") {
                draw_set_font(current_font);
                draw_text(cx, single_line ? y : draw_y + li * line_height, run);
                cx += string_width(run);
                run = "";
            }

            current_font = char_font;
            run += ch;
        }

        if (run != "") {
            draw_set_font(current_font);
            draw_text(cx, single_line ? y : draw_y + li * line_height, run);
        }
        draw_set_halign(fa_left);
    }

    draw_set_font(old_font);
    draw_set_halign(old_halign);
    draw_set_valign(old_valign);
}

function is_cjk_code(code) {
    return (code >= 0x3400 && code <= 0x4DBF) ||
           (code >= 0x4E00 && code <= 0x9FFF) ||
           (code >= 0xF900 && code <= 0xFAFF) ||
           (code >= 0x20000 && code <= 0x2FA1F);
}

function ensure_pinyin_map() {
    if (variable_global_exists("pinyin_map")) {
        if (global.pinyin_map != -1) return;
    }

    global.pinyin_map = ds_map_create();

    // 用 buffer_load 一次性读入，比逐行 file_text_read_string 快很多
    var paths = [
        "resources/pinyin.txt",
        "datafiles/resources/pinyin.txt",
        "pinyin.txt",
        "datafiles/pinyin.txt"
    ];
    var text = embedded_pinyin_text();

    if (text == "") {
        for (var font_file_idx = 0; font_file_idx < array_length(paths); font_file_idx++) {
            if (!file_exists(paths[font_file_idx])) continue;

            var loaded = buffer_load(paths[font_file_idx]);
            if (loaded == -1) continue;

            var buf_size = buffer_get_size(loaded);
            var buf = buffer_create(buf_size + 1, buffer_grow, 1);
            buffer_copy(loaded, 0, buf_size, buf, 0);
            buffer_delete(loaded);

            // buffer_string 需要 \0 结尾
            buffer_seek(buf, buffer_seek_start, buf_size);
            buffer_write(buf, buffer_u8, 0);
            buffer_seek(buf, buffer_seek_start, 0);
            text = buffer_read(buf, buffer_string);
            buffer_delete(buf);
            break;
        }
    }

    if (text == "") {
        show_debug_message("pinyin.txt 未找到，中文将按字符码排序");
        return;
    }

    var lines = string_split(text, "\n");
    var line_count = array_length(lines);

    for (var li = 0; li < line_count; li++) {
        var line = string_replace_all(lines[li], "\r", "");
        if (line == "") continue;

        var tab = string_pos("\t", line);
        if (tab <= 0) continue;

        var ch = string_copy(line, 1, tab - 1);
        var py = string_copy(line, tab + 1, string_length(line) - tab);

        if (ch != "" && py != "") {
            ds_map_add(global.pinyin_map, ch, py);
        }
    }
}

function pinyin_sort_key(text) {
    ensure_pinyin_map();

    var key = "";
    var len = string_length(text);

    for (var i = 1; i <= len; i++) {
        var ch = string_char_at(text, i);
        var code = string_ord_at(text, i);

        if (is_cjk_code(code)) {
            var py = ds_map_find_value(global.pinyin_map, ch);
            if (is_undefined(py) || py == "") {
                py = string_lower(ch);
            }
            key += py;
        } else {
            key += string_lower(ch);
        }
    }

    return key;
}

function sort_key_less(a, b) {
    var n = min(string_length(a), string_length(b));

    for (var i = 1; i <= n; i++) {
        var ca = string_ord_at(a, i);
        var cb = string_ord_at(b, i);
        if (ca < cb) return true;
        if (ca > cb) return false;
    }

    return string_length(a) < string_length(b);
}

function ui_back_rect() {
    return [8, 4, 34, 30];
}

function ui_title_bar_height() {
    return 40;
}

function draw_ui_back_button(hover) {
    var r = ui_back_rect();

    var cx = (r[0] + r[2]) * 0.5;
    var cy = (r[1] + r[3]) * 0.5;
    draw_set_color(hover ? ui_paper() : ui_bar_sub());
    draw_line_width(cx + 5, cy, cx - 4, cy, 2);
    draw_line_width(cx - 1, cy - 4, cx - 5, cy, 2);
    draw_line_width(cx - 1, cy + 4, cx - 5, cy, 2);

    draw_set_color(c_white);
}

function ui_refresh_rect() {
    return [42, 4, 68, 30];
}

function draw_ui_refresh_button(hover) {
    var r = ui_refresh_rect();
    var icon_color = hover ? ui_paper() : ui_bar_sub();
    var cx = (r[0] + r[2]) * 0.5;
    var cy = (r[1] + r[3]) * 0.5;
    draw_set_color(icon_color);
    draw_circle(cx, cy, 5.8, true);
    draw_circle(cx, cy, 4.8, true);
    draw_set_color(c_white);
}

function ui_more_rect() {
    return [592, 4, 636, 36];
}

function ui_chat_more_rect() {
    return [600, 5, 632, 35];
}

function ui_chat_transfer_rect() {
    return [562, 5, 594, 35];
}

function ui_transfer_panel_rect() {
    return [286, 48, 622, 196];
}

function ui_transfer_close_rect() {
    return [546, 156, 606, 184];
}

function ui_room_closed_ok_rect() {
    return [270, 244, 370, 276];
}

function ui_about_link_rect() {
    return [232, 130, 600, 158];
}

function ui_about_close_rect() {
    return [496, 306, 584, 338];
}

function draw_ui_more_button(hover) {
    var r = ui_more_rect();

    var cx = (r[0] + r[2]) * 0.5;
    var cy = (r[1] + r[3]) * 0.5;
    draw_set_color(hover ? ui_paper() : ui_bar_sub());
    draw_circle(cx - 6, cy, 2.2, false);
    draw_circle(cx, cy, 2.2, false);
    draw_circle(cx + 6, cy, 2.2, false);

    draw_set_color(c_white);
}

function draw_ui_transfer_button(hover, attention) {
    var r = ui_chat_transfer_rect();
    var cx = (r[0] + r[2]) * 0.5;
    var cy = (r[1] + r[3]) * 0.5;
    var color = hover ? ui_paper() : ui_bar_sub();

    draw_set_color(color);
    draw_line_width(cx - 5, cy + 7, cx - 5, cy - 6, 2);
    draw_line_width(cx - 5, cy - 8, cx - 9, cy - 4, 2);
    draw_line_width(cx - 5, cy - 8, cx - 1, cy - 4, 2);

    draw_line_width(cx + 5, cy - 7, cx + 5, cy + 6, 2);
    draw_line_width(cx + 5, cy + 8, cx + 1, cy + 4, 2);
    draw_line_width(cx + 5, cy + 8, cx + 9, cy + 4, 2);

    if (attention) {
        draw_set_color(ui_accent());
        draw_circle(cx + 10, cy - 10, 2.4, false);
    }
    draw_set_color(c_white);
}

function ui_chat_send_rect() {
    return [536, 354, 628, 384];
}

function ui_chat_file_rect() {
    return [500, 352, 534, 386];
}

function ui_chat_file_visual_rect() {
    return [506, 357, 530, 381];
}

function ui_info_close_rect() {
    return [270, 300, 370, 332];
}

function draw_ui_button(x1, y1, x2, y2, label, hover, base_r, base_g, base_b) {
    var light = (base_r + base_g + base_b) > 500;
    var fill = light
        ? (hover ? ui_hover() : make_color_rgb(base_r, base_g, base_b))
        : (hover ? ui_accent_dark() : make_color_rgb(base_r, base_g, base_b));
    draw_set_color(fill);
    draw_rectangle(x1, y1, x2, y2, false);
    draw_set_color(light ? ui_line() : make_color_rgb(base_r, base_g, base_b));
    draw_rectangle(x1, y1, x2, y2, true);

    draw_set_font(font1);
    draw_set_color(light ? ui_ink() : ui_paper());
    draw_set_halign(fa_center);
    draw_set_valign(fa_middle);
    draw_text_mixed((x1 + x2) * 0.5, (y1 + y2) * 0.5, label, font_mc, font1, 20);
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
    draw_set_color(ui_ink());
}

function ui_name_dialog_rects() {
    var panel = [110, 100, 530, 300];
    var field = [panel[0] + 24, panel[1] + 74, panel[2] - 24, panel[1] + 114];
    var ok = [panel[2] - 200, panel[3] - 54, panel[2] - 120, panel[3] - 18];
    var cancel = [panel[2] - 105, panel[3] - 54, panel[2] - 25, panel[3] - 18];
    return { panel: panel, field: field, ok: ok, cancel: cancel };
}

function ui_name_dialog_update_text(text, max_chars) {
    var typed = keyboard_string;
    if (typed != "") {
        typed = string_replace_all(string_replace_all(typed, "\r", ""), "\n", "");
        text += typed;
        keyboard_string = "";
    }

    // 支持 Ctrl+V 粘贴（也方便输入法不可用时输入中文）
    if (keyboard_check(vk_control) && keyboard_check_pressed(ord("V"))) {
        var clip = clipboard_has_text() ? clipboard_get_text() : "";
        if (clip != "") {
            clip = string_replace_all(string_replace_all(clip, "\r", ""), "\n", "");
            text += clip;
        }
    }

    if (string_length(text) > max_chars) {
        text = string_copy(text, 1, max_chars);
    }

    if (keyboard_check_pressed(vk_backspace) && string_length(text) > 0) {
        text = string_delete(text, string_length(text), 1);
    }

    return text;
}

function draw_ui_name_dialog(title, prompt, text, error, ok_hover, cancel_hover) {
    var r = ui_name_dialog_rects();
    var p = r.panel;
    var f = r.field;

    draw_set_alpha(0.35);
    draw_set_color(ui_ink());
    draw_rectangle(0, 0, 640, 400, false);
    draw_set_alpha(1);

    draw_set_color(ui_paper());
    draw_rectangle(p[0], p[1], p[2], p[3], false);
    draw_set_color(ui_line());
    draw_rectangle(p[0], p[1], p[2], p[3], true);

    draw_set_font(font1);
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
    draw_set_color(ui_ink());
    draw_text_mixed(p[0] + 24, p[1] + 18, title, font_mc, font1, 20);

    draw_set_color(ui_muted());
    draw_text_mixed(p[0] + 24, p[1] + 46, prompt, font_mc, font1, 20);

    draw_set_color(ui_field());
    draw_rectangle(f[0], f[1], f[2], f[3], false);
    draw_set_color(ui_line());
    draw_rectangle(f[0], f[1], f[2], f[3], true);

    draw_set_color(ui_ink());
    var shown = text;
    var max_w = (f[2] - f[0]) - 20;
    while (string_length(shown) > 0 && string_width_mixed(shown, font_mc, font1) > max_w) {
        shown = string_delete(shown, 1, 1);
    }
    draw_text_mixed(f[0] + 10, f[1] + 11, shown, font_mc, font1, 20);

    if (((current_time div 500) mod 2) == 0) {
        var cx = f[0] + 10 + string_width_mixed(shown, font_mc, font1);
        draw_rectangle(cx, f[1] + 9, cx + 1, f[3] - 9, false);
    }

    if (error != "") {
        draw_set_color(make_color_rgb(255, 130, 130));
        draw_text_mixed(p[0] + 24, p[1] + 124, error, font_mc, font1, 20);
    }

    draw_ui_button(r.ok[0], r.ok[1], r.ok[2], r.ok[3], "确定", ok_hover, 58, 120, 185);
    draw_ui_button(r.cancel[0], r.cancel[1], r.cancel[2], r.cancel[3], "取消", cancel_hover, 75, 78, 95);

    draw_set_color(c_white);
    draw_set_alpha(1);
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
}

function settings_load() {
    if (variable_global_exists("settings_loaded") && global.settings_loaded) return;

    global.settings_loaded = true;
    global.settings_font_mode = 0;
    global.settings_file_enabled = true;
    global.settings_room_password = "";

    if (!file_exists("chatroom_settings.ini")) return;
    ini_open("chatroom_settings.ini");
    global.settings_font_mode = ini_read_real("general", "font_mode", 0);
    global.settings_file_enabled = ini_read_real("general", "file_enabled", 1) != 0;
    global.settings_room_password = ini_read_string("room", "password", "");
    ini_close();

    if (string_length(global.settings_room_password) > 128) {
        global.settings_room_password = string_copy(global.settings_room_password, 1, 128);
    }
}

function settings_save() {
    settings_load();
    ini_open("chatroom_settings.ini");
    ini_write_real("general", "font_mode", global.settings_font_mode);
    ini_write_real("general", "file_enabled", global.settings_file_enabled ? 1 : 0);
    ini_write_string("room", "password", global.settings_room_password);
    ini_close();
}

function settings_apply_font() {
    ui_ensure_fonts();
    global.font_mc = global.font_universal;
    global.font1 = global.font_universal;
    global.font_cn = global.font_universal;
    global.font_latin = global.font_universal;
}

function url_encode_utf8(text) {
    var result = "";
    var byte_count = string_byte_length(text);
    for (var i = 1; i <= byte_count; i++) {
        var value = string_byte_at(text, i);
        var safe = (value >= 48 && value <= 57)
                || (value >= 65 && value <= 90)
                || (value >= 97 && value <= 122)
                || value == 45 || value == 46 || value == 95 || value == 126;
        if (safe) {
            result += chr(value);
        } else {
            var hex = "0123456789ABCDEF";
            result += "%" + string_char_at(hex, (value div 16) + 1)
                    + string_char_at(hex, (value mod 16) + 1);
        }
    }
    return result;
}

function url_decode_utf8(text) {
    var buf = buffer_create(max(1, string_length(text) + 1), buffer_grow, 1);
    var i = 1;
    while (i <= string_length(text)) {
        var ch = string_char_at(text, i);
        if (ch == "%") {
            if (i + 2 > string_length(text)) {
                buffer_delete(buf);
                return "";
            }
            var hi = string_pos(string_upper(string_char_at(text, i + 1)), "0123456789ABCDEF") - 1;
            var lo = string_pos(string_upper(string_char_at(text, i + 2)), "0123456789ABCDEF") - 1;
            if (hi < 0 || lo < 0) {
                buffer_delete(buf);
                return "";
            }
            buffer_write(buf, buffer_u8, hi * 16 + lo);
            i += 3;
        } else if (ch == "+") {
            buffer_write(buf, buffer_u8, 32);
            i++;
        } else {
            buffer_write(buf, buffer_u8, ord(ch));
            i++;
        }
    }
    buffer_write(buf, buffer_u8, 0);
    buffer_seek(buf, buffer_seek_start, 0);
    var result = buffer_read(buf, buffer_string);
    buffer_delete(buf);
    return result;
}

function settings_format_size(bytes) {
    if (bytes >= 1024 * 1024) return string_format(bytes / 1024 / 1024, 1, 1) + " MB";
    if (bytes >= 1024) return string_format(bytes / 1024, 1, 1) + " KB";
    return string(bytes) + " B";
}

function settings_directory_size(path) {
    var total = 0;
    var full = path + "/*";
    var items = [];
    var item = file_find_first(full, fa_directory | fa_readonly | fa_hidden | fa_sysfile);
    while (item != "") {
        array_push(items, item);
        item = file_find_next();
    }
    file_find_close();

    for (var i = 0; i < array_length(items); i++) {
        var child_name = items[i];
        if (directory_exists(path + "/" + child_name)) {
            total += settings_directory_size(path + "/" + child_name);
        } else {
            var child_file = file_bin_open(path + "/" + child_name, 0);
            if (child_file >= 0) {
                total += file_bin_size(child_file);
                file_bin_close(child_file);
            }
        }
    }
    return total;
}

function settings_delete_directory(path) {
    var full = path + "/*";
    var items = [];
    var item = file_find_first(full, fa_directory | fa_readonly | fa_hidden | fa_sysfile);
    while (item != "") {
        array_push(items, item);
        item = file_find_next();
    }
    file_find_close();

    for (var i = 0; i < array_length(items); i++) {
        var child_name = items[i];
        var child = path + "/" + child_name;
        if (directory_exists(child)) {
            settings_delete_directory(child);
            directory_destroy(child);
        } else {
            file_delete(child);
        }
    }
}

function settings_clear_room_files() {
    var dir = working_directory + "chatroom_files";
    if (directory_exists(dir)) {
        settings_delete_directory(dir);
    }
    file_delete(dir + "/uploads.bin");
}
function ui_paper() { return make_color_rgb(238, 238, 230); }
function ui_paper_deep() { return make_color_rgb(224, 225, 216); }
function ui_ink() { return make_color_rgb(31, 34, 48); }
function ui_muted() { return make_color_rgb(97, 101, 122); }
function ui_line() { return make_color_rgb(191, 194, 204); }
function ui_accent() { return make_color_rgb(61, 86, 160); }
function ui_accent_dark() { return make_color_rgb(44, 65, 128); }
function ui_bar() { return make_color_rgb(31, 34, 48); }
function ui_bar_sub() { return make_color_rgb(185, 178, 162); }
function ui_field() { return make_color_rgb(246, 246, 239); }
function ui_hover() { return make_color_rgb(220, 223, 233); }
function ui_danger() { return make_color_rgb(139, 61, 74); }

function ui_notify(text, duration_ms = 2600) {
    global.ui_notice_text = string_replace_all(
        string_replace_all(string(text), "\r", " "), "\n", "  "
    );
    global.ui_notice_until = current_time + duration_ms;
}

function draw_ui_notice() {
    if (!variable_global_exists("ui_notice_text")
        || current_time >= global.ui_notice_until
        || global.ui_notice_text == "") return;

    draw_set_alpha(0.94);
    draw_set_color(ui_paper());
    draw_rectangle(20, 46, 620, 82, false);
    draw_set_color(ui_accent());
    draw_rectangle(20, 46, 620, 82, true);
    draw_set_alpha(1);
    draw_set_color(ui_ink());
    draw_set_font(font1);
    draw_set_halign(fa_center);
    draw_set_valign(fa_middle);
    var notice_text = global.ui_notice_text;
    while (string_length(notice_text) > 0
        && string_width_mixed(notice_text, font_mc, font1) > 580) {
        notice_text = string_delete(notice_text, string_length(notice_text), 1);
    }
    if (notice_text != global.ui_notice_text) notice_text += "...";
    draw_text_mixed(320, 64, notice_text, font_mc, font1, 16);
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
}

function draw_ui_confirm_dialog(title, prompt, ok_hover, cancel_hover) {
    draw_set_alpha(0.35);
    draw_set_color(ui_ink());
    draw_rectangle(0, 0, 640, 400, false);
    draw_set_alpha(1);
    draw_set_color(ui_paper());
    draw_rectangle(110, 110, 530, 292, false);
    draw_set_color(ui_line());
    draw_rectangle(110, 110, 530, 292, true);
    draw_set_color(ui_ink());
    draw_set_halign(fa_left);
    draw_set_valign(fa_top);
    draw_text_mixed(134, 132, title, font_mc, font1, 22);
    draw_set_color(ui_muted());
    draw_text_mixed(134, 168, prompt, font_mc, font1, 20);
    var buttons = ui_name_dialog_rects();
    draw_ui_button(buttons.ok[0], buttons.ok[1],
        buttons.ok[2], buttons.ok[3], "确定", ok_hover, 61, 86, 160);
    draw_ui_button(buttons.cancel[0], buttons.cancel[1],
        buttons.cancel[2], buttons.cancel[3], "取消", cancel_hover, 238, 238, 230);
}
