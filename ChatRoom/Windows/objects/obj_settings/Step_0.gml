if (keyboard_check_pressed(vk_escape)) {
    settings_password_editing = false;
    settings_save();
    room_goto(RoomMain);
    exit;
}

if (mouse_check_button_pressed(mb_left)) {
    var back = ui_back_rect();
    if (point_in_rectangle(mouse_x, mouse_y,
        back[0], back[1], back[2], back[3])) {
        settings_password_editing = false;
        settings_save();
        room_goto(RoomMain);
        exit;
    }

    if (point_in_rectangle(mouse_x, mouse_y,
        settings_tab_rect[0], settings_tab_rect[1],
        settings_tab_rect[2], settings_tab_rect[3])) {
        settings_tab = 0;
        settings_password_editing = false;
        exit;
    }

    if (point_in_rectangle(mouse_x, mouse_y,
        about_tab_rect[0], about_tab_rect[1],
        about_tab_rect[2], about_tab_rect[3])) {
        settings_tab = 1;
        settings_password_editing = false;
        if (!settings_about_loaded) {
            if (!variable_global_exists("about_img")) {
                global.about_img = load_embedded_my_drink();
            }
            settings_about_img = global.about_img;
            settings_about_loaded = true;
        }
        exit;
    }

    if (settings_tab == 0 && point_in_rectangle(mouse_x, mouse_y,
        settings_file_rect[0], settings_file_rect[1],
        settings_file_rect[2], settings_file_rect[3])) {
        global.settings_file_enabled = !global.settings_file_enabled;
        settings_save();
        settings_status = global.settings_file_enabled
            ? "新建房间将开启文件分享" : "新建房间将关闭文件分享";
        settings_status_until = current_time + 1800;
        exit;
    }

    if (settings_tab == 0 && point_in_rectangle(mouse_x, mouse_y,
        settings_password_rect[0], settings_password_rect[1],
        settings_password_rect[2], settings_password_rect[3])) {
        settings_password_editing = true;
        keyboard_string = "";
        exit;
    }

    if (settings_tab == 0 && point_in_rectangle(mouse_x, mouse_y,
        settings_clear_rect[0], settings_clear_rect[1],
        settings_clear_rect[2], settings_clear_rect[3])) {
        settings_clear_room_files();
        settings_status = "房间临时文件已清理";
        settings_status_until = current_time + 2200;
        exit;
    }

    if (settings_tab == 1 && point_in_rectangle(mouse_x, mouse_y,
        settings_repo_rect[0], settings_repo_rect[1],
        settings_repo_rect[2], settings_repo_rect[3])) {
        clipboard_set_text(settings_repo_url);
        settings_status = "GitHub 地址已复制";
        settings_status_until = current_time + 1800;
        exit;
    }

    settings_password_editing = false;
}

if (settings_password_editing) {
    var typed = keyboard_string;
    if (typed != "") {
        typed = string_replace_all(string_replace_all(typed, "\r", ""), "\n", "");
        global.settings_room_password += typed;
        keyboard_string = "";
    }
    if (keyboard_check(vk_control) && keyboard_check_pressed(ord("V"))) {
        var clip = clipboard_has_text() ? clipboard_get_text() : "";
        clip = string_replace_all(string_replace_all(clip, "\r", ""), "\n", "");
        global.settings_room_password += clip;
    }
    if (string_length(global.settings_room_password) > 128) {
        global.settings_room_password = string_copy(global.settings_room_password, 1, 128);
    }
    if (keyboard_check_pressed(vk_backspace)
        && string_length(global.settings_room_password) > 0) {
        global.settings_room_password = string_delete(
            global.settings_room_password,
            string_length(global.settings_room_password),
            1
        );
    }
    settings_save();
}
