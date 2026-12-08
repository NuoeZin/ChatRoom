function draw_simple_rounded_rect(x1, y1, x2, y2, radius, filled) {
    if (radius <= 0) {
        draw_rectangle(x1, y1, x2, y2, filled);
        return;
    }
    
    var max_radius = min((x2 - x1) / 2, (y2 - y1) / 2);
    radius = min(radius, max_radius);
    
    if (radius <= 2) {
        draw_rectangle(x1, y1, x2, y2, filled);
    } else {
        draw_roundrect_ext(x1, y1, x2, y2, radius, radius, filled);
    }
}
