function string_limit(str, max_length) {
    if (!is_string(str)) return "";
    
    var str_len = string_length(str);
    if (str_len <= max_length) {
        return str;
    } else {
        return string_copy(str, 1, max_length - 3) + "...";
    }
}
