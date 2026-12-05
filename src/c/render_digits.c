#include "timertime.h"
#include <math.h>

// 5x9 Dot-Matrix Glyph Bitmaps (each row is 5 bits, MSB on left)
static const uint8_t DOT_DIGITS[11][9] = {
  {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x11, 0x11, 0x0E}, // 0
  {0x04, 0x0C, 0x14, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1F}, // 1
  {0x0E, 0x11, 0x01, 0x01, 0x06, 0x08, 0x10, 0x10, 0x1F}, // 2
  {0x0E, 0x11, 0x01, 0x01, 0x06, 0x01, 0x01, 0x11, 0x0E}, // 3
  {0x02, 0x06, 0x0A, 0x12, 0x12, 0x1F, 0x02, 0x02, 0x02}, // 4
  {0x1F, 0x10, 0x10, 0x1E, 0x01, 0x01, 0x01, 0x11, 0x0E}, // 5
  {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 6
  {0x1F, 0x01, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08, 0x08}, // 7
  {0x0E, 0x11, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x11, 0x0E}, // 8
  {0x0E, 0x11, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x02, 0x0C}, // 9
  {0x00, 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00, 0x00}  // : (index 10)
};

// 7-Segment bitmask: bit0=A(top), bit1=B(TR), bit2=C(BR), bit3=D(bot), bit4=E(BL), bit5=F(TL), bit6=G(mid)
static const uint8_t LCD_DIGITS[10] = {
  0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

static uint8_t s_custom_font_data[CUSTOM_FONT_DATA_BYTES];
static bool s_custom_font_loaded = false;

void render_digits_set_custom_font(const uint8_t *glyph_data, size_t length) {
  if (!glyph_data || length != sizeof(s_custom_font_data)) {
    s_custom_font_loaded = false;
    return;
  }
  memcpy(s_custom_font_data, glyph_data, sizeof(s_custom_font_data));
  s_custom_font_loaded = true;
}

bool render_digits_has_custom_font(void) {
  return s_custom_font_loaded;
}

bool render_digits_custom_font_matches(const uint8_t *glyph_data, size_t length) {
  return s_custom_font_loaded && glyph_data &&
    length == sizeof(s_custom_font_data) &&
    memcmp(s_custom_font_data, glyph_data, sizeof(s_custom_font_data)) == 0;
}

uint32_t render_digits_custom_font_hash(void) {
  if (!s_custom_font_loaded) return 0;
  uint32_t hash = 2166136261u;
  for (size_t i = 0; i < sizeof(s_custom_font_data); i++) {
    hash ^= s_custom_font_data[i];
    hash *= 16777619u;
  }
  return hash == 0 ? 1 : hash;
}

static GColor get_clock_pixel_color(const RingMaskState *ring_mask, GPoint point, GColor fallback) {
  if (!ring_mask) return fallback;
  return render_rings_color_at_point(ring_mask, point).argb == GColorBlack.argb ?
    GColorWhite : GColorBlack;
}

static void draw_clock_rect(GContext *ctx, GRect rect, GColor fallback,
                            const RingMaskState *ring_mask, bool rounded) {
  if (!ring_mask) {
    graphics_context_set_fill_color(ctx, fallback);
    graphics_fill_rect(ctx, rect, rounded ? 1 : 0, rounded ? GCornersAll : GCornerNone);
    return;
  }
  for (int y = rect.origin.y; y < rect.origin.y + rect.size.h; y++) {
    for (int x = rect.origin.x; x < rect.origin.x + rect.size.w; x++) {
      if (rounded && rect.size.w > 2 && rect.size.h > 2 &&
          (x == rect.origin.x || x == rect.origin.x + rect.size.w - 1) &&
          (y == rect.origin.y || y == rect.origin.y + rect.size.h - 1)) continue;
      GPoint point = GPoint(x, y);
      graphics_context_set_fill_color(ctx, get_clock_pixel_color(ring_mask, point, fallback));
      graphics_fill_rect(ctx, GRect(x, y, 1, 1), 0, GCornerNone);
    }
  }
}

static GColor dim_lcd_color(GColor color) {
  return GColorFromRGB((color.r * 85) / 2,
                       (color.g * 85) / 2,
                       (color.b * 85) / 2);
}

static GColor get_lcd_pixel_color(const RingMaskState *ring_mask, GPoint point,
                                  GColor color, bool unlit, bool real_light,
                                  bool core) {
  if (!ring_mask) {
    if (core) return GColorWhite;
    if (unlit) return dim_lcd_color(color);
    return real_light && color.argb == GColorWhite.argb ? GColorLightGray : color;
  }
  GColor background = render_rings_color_at_point(ring_mask, point);
  GColor contrast = background.argb == GColorBlack.argb ? GColorWhite : GColorBlack;
  if (core) return contrast;
  if (unlit) return dim_lcd_color(contrast);
  if (real_light) {
    return background.argb == GColorBlack.argb ? GColorLightGray : GColorDarkGray;
  }
  return contrast;
}

static void draw_lcd_segment(GContext *ctx, GRect rect, bool horizontal,
                             GColor color, const RingMaskState *ring_mask,
                             bool unlit, bool real_light, bool core) {
  if (rect.size.w <= 0 || rect.size.h <= 0) return;

  int tip = (horizontal ? rect.size.h : rect.size.w) / 2;
  if (tip < 1) tip = 1;
  int x = rect.origin.x;
  int y = rect.origin.y;
  int w = rect.size.w;
  int h = rect.size.h;
  GPoint points[6];
  if (horizontal) {
    points[0] = GPoint(x, y + h / 2);
    points[1] = GPoint(x + tip, y);
    points[2] = GPoint(x + w - tip, y);
    points[3] = GPoint(x + w, y + h / 2);
    points[4] = GPoint(x + w - tip, y + h);
    points[5] = GPoint(x + tip, y + h);
  } else {
    points[0] = GPoint(x + w / 2, y);
    points[1] = GPoint(x + w, y + tip);
    points[2] = GPoint(x + w, y + h - tip);
    points[3] = GPoint(x + w / 2, y + h);
    points[4] = GPoint(x, y + h - tip);
    points[5] = GPoint(x, y + tip);
  }

  int min_y = points[0].y;
  int max_y = points[0].y;
  for (int i = 1; i < 6; i++) {
    if (points[i].y < min_y) min_y = points[i].y;
    if (points[i].y > max_y) max_y = points[i].y;
  }
  if (!ring_mask) {
    graphics_context_set_fill_color(ctx, get_lcd_pixel_color(
      NULL, GPoint(0, 0), color, unlit, real_light, core));
  }

  for (int row = min_y; row < max_y; row++) {
    float scan_y = row + 0.5f;
    float min_x = (float)(x + w);
    float max_x = (float)x;
    int intersections = 0;
    for (int i = 0; i < 6; i++) {
      GPoint first = points[i];
      GPoint second = points[(i + 1) % 6];
      if ((first.y <= scan_y && second.y > scan_y) ||
          (second.y <= scan_y && first.y > scan_y)) {
        float cross_x = first.x + (scan_y - first.y) *
          (second.x - first.x) / (second.y - first.y);
        if (cross_x < min_x) min_x = cross_x;
        if (cross_x > max_x) max_x = cross_x;
        intersections++;
      }
    }
    if (intersections < 2) continue;

    int first_x = (int)ceilf(min_x - 0.5f);
    int last_x = (int)floorf(max_x - 0.5f);
    if (last_x < first_x) continue;
    if (!ring_mask) {
      graphics_fill_rect(ctx, GRect(first_x, row, last_x - first_x + 1, 1),
                         0, GCornerNone);
    } else {
      for (int px = first_x; px <= last_x; px++) {
        GPoint point = GPoint(px, row);
        graphics_context_set_fill_color(
          ctx, get_lcd_pixel_color(ring_mask, point, color, unlit,
                                   real_light, core));
        graphics_fill_rect(ctx, GRect(px, row, 1, 1), 0, GCornerNone);
      }
    }
  }
}

static void draw_dot_layer(GContext *ctx, int center_x, int center_y, int dot_size,
                           GColor color, const RingMaskState *ring_mask, bool core) {
  int radius = dot_size > 2 ? (dot_size - 1) / 2 : 0;
  bool square = !core && dot_size < 3;
  if (core && radius > 0) radius--;

  if (!ring_mask) {
    graphics_context_set_fill_color(
      ctx, get_lcd_pixel_color(NULL, GPoint(0, 0), color, false, true, core));
    if (square) {
      graphics_fill_rect(ctx,
        GRect(center_x - (dot_size - 1) / 2,
              center_y - (dot_size - 1) / 2, dot_size, dot_size),
        0, GCornerNone);
    } else if (radius > 0) {
      graphics_fill_circle(ctx, GPoint(center_x, center_y), radius);
    } else {
      graphics_fill_rect(ctx, GRect(center_x, center_y, 1, 1), 0, GCornerNone);
    }
    return;
  }

  int extent = square ? (dot_size - 1) / 2 : radius;
  for (int y = center_y - extent; y <= center_y + extent; y++) {
    for (int x = center_x - extent; x <= center_x + extent; x++) {
      int dx = x - center_x;
      int dy = y - center_y;
      if (!square && dx * dx + dy * dy > radius * radius) continue;
      GPoint point = GPoint(x, y);
      graphics_context_set_fill_color(
        ctx, get_lcd_pixel_color(ring_mask, point, color, false, true, core));
      graphics_fill_rect(ctx, GRect(x, y, 1, 1), 0, GCornerNone);
    }
  }
}

static void draw_dot_glyph(GContext *ctx, int glyph_idx, GRect cell, GColor color,
                           const RingMaskState *ring_mask, bool real_light) {
  int dot_size = cell.size.w / 5;
  int row_dot_size = cell.size.h / 9;
  if (dot_size > row_dot_size) dot_size = row_dot_size;
  if (dot_size < 1) return;
  int pitch_x = (cell.size.w - dot_size) / 4;
  int pitch_y = (cell.size.h - dot_size) / 8;
  if (pitch_x < dot_size) pitch_x = dot_size;
  if (pitch_y < dot_size) pitch_y = dot_size;
  int grid_w = dot_size + 4 * pitch_x;
  int grid_h = dot_size + 8 * pitch_y;
  int start_x = cell.origin.x + (cell.size.w - grid_w) / 2;
  int start_y = cell.origin.y + (cell.size.h - grid_h) / 2;
  int radius = dot_size > 2 ? (dot_size - 1) / 2 : 0;

  for (int r = 0; r < 9; r++) {
    uint8_t row = DOT_DIGITS[glyph_idx][r];
    for (int c = 0; c < 5; c++) {
      if (row & (1 << (4 - c))) {
        int px = start_x + c * pitch_x;
        int py = start_y + r * pitch_y;
        int center_x = px + (dot_size - 1) / 2;
        int center_y = py + (dot_size - 1) / 2;
        if (real_light) {
          draw_dot_layer(ctx, center_x, center_y, dot_size, color, ring_mask, false);
          draw_dot_layer(ctx, center_x, center_y, dot_size, color, ring_mask, true);
        } else if (!ring_mask && radius > 0) {
          graphics_context_set_fill_color(ctx, color);
          graphics_fill_circle(ctx, GPoint(center_x, center_y), radius);
        } else if (ring_mask && radius > 0) {
          for (int y = center_y - radius; y <= center_y + radius; y++) {
            for (int x = center_x - radius; x <= center_x + radius; x++) {
              int dx = x - center_x;
              int dy = y - center_y;
              if (dx * dx + dy * dy > radius * radius) continue;
              GPoint point = GPoint(x, y);
              graphics_context_set_fill_color(ctx, get_clock_pixel_color(ring_mask, point, color));
              graphics_fill_rect(ctx, GRect(x, y, 1, 1), 0, GCornerNone);
            }
          }
        } else {
          graphics_context_set_fill_color(ctx, color);
          draw_clock_rect(ctx, GRect(px, py, dot_size, dot_size), color, ring_mask, false);
        }
      }
    }
  }
}

static void draw_lcd_glyph(GContext *ctx, int glyph_idx, GRect cell, GColor color,
                           const RingMaskState *ring_mask, bool real_light) {
  if (glyph_idx == 10) {
    // Colon
    int sz = cell.size.w / 3;
    if (sz < 2) sz = 2;
    GRect dots[2] = {
      GRect(cell.origin.x + sz, cell.origin.y + cell.size.h / 3 - sz / 2, sz, sz),
      GRect(cell.origin.x + sz, cell.origin.y + (2 * cell.size.h) / 3 - sz / 2, sz, sz)
    };
    GColor surface = real_light && color.argb == GColorWhite.argb ?
      GColorLightGray : color;
    for (int i = 0; i < 2; i++) {
      draw_clock_rect(ctx, dots[i], surface, ring_mask, false);
      if (real_light) {
        GRect core = dots[i];
        if (core.size.w > 2) {
          core.origin.x++;
          core.size.w -= 2;
        }
        if (core.size.h > 2) {
          core.origin.y++;
          core.size.h -= 2;
        }
        draw_clock_rect(ctx, core, GColorWhite, ring_mask, false);
      }
    }
    return;
  }

  uint8_t mask = LCD_DIGITS[glyph_idx];
  int t = cell.size.h / 9;
  if (t < 2) t = 2;
  int w = cell.size.w;
  int h = cell.size.h;
  int x = cell.origin.x;
  int y = cell.origin.y;
  int max_t = (w - 2) / 4;
  if (max_t < 1) max_t = 1;
  if (t > max_t) t = max_t;
  int gap = t / 2;
  if (gap < 1) gap = 1;
  int half_h = h / 2;
  int horizontal_x = x + t + gap;
  int horizontal_w = w - 2 * (t + gap);
  int middle_y = y + half_h;
  int upper_y = y + t + gap;
  int upper_h = middle_y - t / 2 - gap - upper_y;
  int lower_y = middle_y + t / 2 + gap;
  int lower_h = y + h - t - gap - lower_y;
  GRect segments[7] = {
    GRect(horizontal_x, y, horizontal_w, t),
    GRect(x + w - t, upper_y, t, upper_h),
    GRect(x + w - t, lower_y, t, lower_h),
    GRect(horizontal_x, y + h - t, horizontal_w, t),
    GRect(x, lower_y, t, lower_h),
    GRect(x, upper_y, t, upper_h),
    GRect(horizontal_x, middle_y - t / 2, horizontal_w, t)
  };
  static const bool horizontal[7] = {
    true, false, false, true, false, false, true
  };

  for (int i = 0; i < 7; i++) {
    bool unlit = (mask & (1 << i)) == 0;
    draw_lcd_segment(ctx, segments[i], horizontal[i], color, ring_mask,
                     unlit, real_light, false);
    if (real_light && !unlit) {
      GRect core = segments[i];
      if (horizontal[i]) {
        if (core.size.w > 2) {
          core.origin.x++;
          core.size.w -= 2;
        }
        core.origin.y += core.size.h / 2;
        core.size.h = 1;
      } else {
        if (core.size.h > 2) {
          core.origin.y++;
          core.size.h -= 2;
        }
        core.origin.x += core.size.w / 2;
        core.size.w = 1;
      }
      draw_lcd_segment(ctx, core, horizontal[i], GColorWhite, ring_mask,
                       false, true, true);
    }
  }
}

static bool custom_glyph_pixel_is_set(int glyph_idx, int x, int y) {
  size_t bit = (size_t)glyph_idx * CUSTOM_FONT_GLYPH_WIDTH *
    CUSTOM_FONT_GLYPH_HEIGHT + (size_t)y * CUSTOM_FONT_GLYPH_WIDTH + x;
  return (s_custom_font_data[bit / 8] & (1 << (7 - (bit % 8)))) != 0;
}

static void draw_custom_glyph_layer(GContext *ctx, int glyph_idx, GRect cell,
                                    GColor color, const RingMaskState *ring_mask,
                                    bool real_light, bool core) {
  GRect glyph_box = cell;
  if (core) {
    if (glyph_box.size.w > 2) {
      glyph_box.origin.x++;
      glyph_box.size.w -= 2;
    }
    if (glyph_box.size.h > 2) {
      glyph_box.origin.y++;
      glyph_box.size.h -= 2;
    }
  }

  float scale_x = (float)glyph_box.size.w / CUSTOM_FONT_GLYPH_WIDTH;
  float scale_y = (float)glyph_box.size.h / CUSTOM_FONT_GLYPH_HEIGHT;
  float scale = scale_x < scale_y ? scale_x : scale_y;
  int width = (int)(CUSTOM_FONT_GLYPH_WIDTH * scale);
  int height = (int)(CUSTOM_FONT_GLYPH_HEIGHT * scale);
  if (width < 1 || height < 1) return;
  int start_x = glyph_box.origin.x + (glyph_box.size.w - width) / 2;
  int start_y = glyph_box.origin.y + (glyph_box.size.h - height) / 2;

  if (!ring_mask) {
    graphics_context_set_fill_color(
      ctx, get_lcd_pixel_color(NULL, GPoint(0, 0), color, false, real_light, core));
    for (int y = 0; y < height; y++) {
      int source_y = y * CUSTOM_FONT_GLYPH_HEIGHT / height;
      int run_start = -1;
      for (int x = 0; x <= width; x++) {
        bool set = false;
        if (x < width) {
          int source_x = x * CUSTOM_FONT_GLYPH_WIDTH / width;
          set = custom_glyph_pixel_is_set(glyph_idx, source_x, source_y);
        }
        if (set && run_start < 0) {
          run_start = x;
        } else if (!set && run_start >= 0) {
          graphics_fill_rect(ctx,
            GRect(start_x + run_start, start_y + y, x - run_start, 1),
            0, GCornerNone);
          run_start = -1;
        }
      }
    }
    return;
  }

  for (int y = 0; y < height; y++) {
    int source_y = y * CUSTOM_FONT_GLYPH_HEIGHT / height;
    for (int x = 0; x < width; x++) {
      int source_x = x * CUSTOM_FONT_GLYPH_WIDTH / width;
      if (!custom_glyph_pixel_is_set(glyph_idx, source_x, source_y)) continue;
      GPoint point = GPoint(start_x + x, start_y + y);
      graphics_context_set_fill_color(
        ctx, get_lcd_pixel_color(ring_mask, point, color, false, real_light, core));
      graphics_fill_rect(ctx, GRect(point.x, point.y, 1, 1), 0, GCornerNone);
    }
  }
}

static void draw_custom_glyph(GContext *ctx, int glyph_idx, GRect cell, GColor color,
                              const RingMaskState *ring_mask, bool real_light) {
  draw_custom_glyph_layer(ctx, glyph_idx, cell, color, ring_mask, real_light, false);
  if (real_light) {
    draw_custom_glyph_layer(ctx, glyph_idx, cell, GColorWhite, ring_mask, true, true);
  }
}

static void append_number(int *glyphs, int *count, uint32_t value) {
  int digits[10];
  int digit_count = 0;
  do {
    digits[digit_count++] = value % 10;
    value /= 10;
  } while (value > 0);

  while (digit_count > 0) {
    glyphs[(*count)++] = digits[--digit_count];
  }
}

static void append_two_digits(int *glyphs, int *count, uint32_t value) {
  glyphs[(*count)++] = (value / 10) % 10;
  glyphs[(*count)++] = value % 10;
}

static int build_time_glyphs(uint32_t seconds, int *glyphs) {
  int count = 0;
  uint32_t hrs = seconds / 3600;
  uint32_t mins = (seconds % 3600) / 60;
  uint32_t secs = seconds % 60;

  if (hrs > 0) {
    append_number(glyphs, &count, hrs);
    glyphs[count++] = 10; // :
    append_two_digits(glyphs, &count, mins);
    glyphs[count++] = 10; // :
    append_two_digits(glyphs, &count, secs);
  } else if (mins > 0) {
    append_number(glyphs, &count, mins);
    glyphs[count++] = 10; // :
    append_two_digits(glyphs, &count, secs);
  } else {
    append_number(glyphs, &count, secs);
  }

  return count;
}

static bool measure_time_digits(int count, GSize box, int *char_w, int *char_h,
                                int *total_w) {
  if (count <= 0) return false;
  int gap = 2;
  int total_gaps = (count - 1) * gap;
  int max_char_w = (box.w - total_gaps) / count;
  if (max_char_w < 1) return false;
  *char_h = box.h;
  int max_char_h = max_char_w * 9 / 5;
  if (*char_h > max_char_h) *char_h = max_char_h;
  *char_w = *char_h * 5 / 9;
  if (*char_w < 1 || *char_h < 1) return false;
  *total_w = count * *char_w + total_gaps;
  return true;
}

GSize render_time_digits_size(uint32_t seconds, GSize max_size) {
  int glyphs[16];
  int count = build_time_glyphs(seconds, glyphs);
  int char_w, char_h, total_w;
  if (!measure_time_digits(count, max_size, &char_w, &char_h, &total_w)) {
    return GSize(0, 0);
  }
  return GSize(total_w, char_h);
}

void render_time_digits(GContext *ctx, uint32_t seconds, GRect box, DigitFontStyle style,
                        GColor color, bool real_light) {
  int glyphs[16];
  int count = build_time_glyphs(seconds, glyphs);
  int char_w, char_h, total_w;
  if (!measure_time_digits(count, box.size, &char_w, &char_h, &total_w)) return;

  int gap = 2;
  int start_x = box.origin.x + (box.size.w - total_w) / 2;
  int start_y = box.origin.y + (box.size.h - char_h) / 2;

  for (int i = 0; i < count; i++) {
    GRect cell = GRect(start_x + i * (char_w + gap), start_y, char_w, char_h);
    if (style == FONT_IMPORTED && s_custom_font_loaded) {
      draw_custom_glyph(ctx, glyphs[i], cell, color, NULL, real_light);
    } else if (style == FONT_DOT_MATRIX || style == FONT_IMPORTED) {
      draw_dot_glyph(ctx, glyphs[i], cell, color, NULL, real_light);
    } else {
      draw_lcd_glyph(ctx, glyphs[i], cell, color, NULL, real_light);
    }
  }
}

void render_edit_pencil_icon(GContext *ctx, GPoint center, GColor color) {
  // 9x9 Pixel-Pencil icon
  static const uint16_t PENCIL_MAP[9] = {
    0x006, // ......XX.
    0x00F, // .....XXXX
    0x01E, // ....XXXX.
    0x03C, // ...XXXX..
    0x078, // ..XXXX...
    0x0F0, // .XXXX....
    0x1E0, // XXXX.....
    0x1C0, // XXX......
    0x180  // XX.......
  };
  graphics_context_set_fill_color(ctx, color);
  int ox = center.x - 4;
  int oy = center.y - 4;
  for (int r = 0; r < 9; r++) {
    for (int c = 0; c < 9; c++) {
      if (PENCIL_MAP[r] & (1 << (8 - c))) {
        graphics_fill_rect(ctx, GRect(ox + c, oy + r, 1, 1), 0, GCornerNone);
      }
    }
  }
}

#if defined(PBL_ROUND)
// Include the end glyphs' radial projection so they stay inside the ring band.
static int clock_glyph_radial_extent(int count, int cell_w, int cell_h, int gap, int radius) {
  int pitch = cell_w + gap;
  int32_t step_angle = (int32_t)(TRIG_MAX_ANGLE * pitch /
                                 (6.2831853f * radius));
  int32_t outer_offset = ((count - 1) * step_angle) / 2;
  int32_t cosine = cos_lookup(outer_offset);
  int32_t sine = sin_lookup(outer_offset);
  if (cosine < 0) cosine = -cosine;
  if (sine < 0) sine = -sine;
  int32_t extent = cosine * cell_h + sine * cell_w;
  return (extent + 2 * TRIG_MAX_RATIO - 1) / (2 * TRIG_MAX_RATIO);
}
#endif

static void render_clock_glyphs(GContext *ctx, GRect bounds, EdgeClockPos pos,
                                const char *text, DigitFontStyle style,
                                uint8_t size_percent, uint8_t border_width,
                                ClockAlign alignment, const RingMaskState *ring_mask,
                                bool real_light) {
  int glyphs[5];
  int count = 0;
  for (int i = 0; text[i] && count < 5; i++) {
    glyphs[count++] = text[i] == ':' ? 10 : text[i] - '0';
  }
  if (count == 0) return;

  if (size_percent < CLOCK_SIZE_MIN) size_percent = CLOCK_SIZE_MIN;
  if (size_percent > CLOCK_SIZE_MAX) size_percent = CLOCK_SIZE_MAX;
  if (border_width < RING_BORDER_WIDTH_MIN) border_width = RING_BORDER_WIDTH_MIN;
  if (border_width > RING_BORDER_WIDTH_MAX) border_width = RING_BORDER_WIDTH_MAX;
  const int margin = 2;
  int inset = border_width + margin;
  int available_h = TIMER_RING_BAND_PX - 2 * inset;
  if (available_h < 9) available_h = 9;
  int cell_h = available_h * size_percent / 100;
  if (cell_h < 9) cell_h = 9;
  int cell_w = cell_h * 5 / 9;
  if (cell_w < 5) cell_w = 5;
  int gap = 2 * size_percent / CLOCK_SIZE_MAX;
  if (gap < 1) gap = 1;

#if defined(PBL_ROUND)
  GPoint center = grect_center_point(&bounds);
  int base_radius = (bounds.size.w < bounds.size.h ? bounds.size.w : bounds.size.h) / 2 -
                    TIMER_RING_BAND_PX / 2 - 2;
  if (base_radius < 1) return;
  int align_offset = 0;
  bool fits_ring_band = false;
  while (cell_h >= 9) {
    cell_w = cell_h * 5 / 9;
    if (cell_w < 5) cell_w = 5;
    int radial_extent = clock_glyph_radial_extent(count, cell_w, cell_h,
                                                  gap, base_radius);
    if (radial_extent <= available_h / 2) {
      align_offset = available_h / 2 - radial_extent;
      if (alignment == CLOCK_ALIGN_CENTER) {
        align_offset = 0;
      } else {
        for (int i = 0; i < 3; i++) {
          int test_radius = alignment == CLOCK_ALIGN_OUTER
            ? base_radius + align_offset : base_radius - align_offset;
          if (test_radius < 1) break;
          radial_extent = clock_glyph_radial_extent(count, cell_w, cell_h,
                                                    gap, test_radius);
          if (radial_extent > available_h / 2) break;
          align_offset = available_h / 2 - radial_extent;
        }
      }
      int aligned_extent = clock_glyph_radial_extent(
        count, cell_w, cell_h, gap,
        alignment == CLOCK_ALIGN_OUTER ? base_radius + align_offset :
        (alignment == CLOCK_ALIGN_INNER ? base_radius - align_offset : base_radius));
      if (aligned_extent <= available_h / 2) {
        fits_ring_band = true;
        break;
      }
    }
    cell_h--;
  }
  if (!fits_ring_band) return;
  cell_w = cell_h * 5 / 9;
  if (cell_w < 5) cell_w = 5;
  int radius = alignment == CLOCK_ALIGN_OUTER ? base_radius + align_offset :
    (alignment == CLOCK_ALIGN_INNER ? base_radius - align_offset : base_radius);
  if (radius < 1) return;
  int pitch = cell_w + gap;
  int32_t step_angle = (int32_t)(TRIG_MAX_ANGLE * pitch / (6.2831853f * radius));
  int32_t center_angle = pos == CLOCK_POS_TOP ? 0 : TRIG_MAX_ANGLE / 2;
  int direction = pos == CLOCK_POS_TOP ? 1 : -1;

  for (int i = 0; i < count; i++) {
    int32_t offset = ((2 * i - (count - 1)) * step_angle) / 2;
    int32_t angle = center_angle + direction * offset;
    int x = center.x + (sin_lookup(angle) * radius) / TRIG_MAX_RATIO;
    int y = center.y - (cos_lookup(angle) * radius) / TRIG_MAX_RATIO;
    GRect cell = GRect(x - cell_w / 2, y - cell_h / 2, cell_w, cell_h);
    if (style == FONT_IMPORTED && s_custom_font_loaded) {
      draw_custom_glyph(ctx, glyphs[i], cell, GColorWhite, ring_mask, real_light);
    } else if (style == FONT_DOT_MATRIX || style == FONT_IMPORTED) {
      draw_dot_glyph(ctx, glyphs[i], cell, GColorWhite, ring_mask, real_light);
    } else {
      draw_lcd_glyph(ctx, glyphs[i], cell, GColorWhite, ring_mask, real_light);
    }
  }
#else
  int total_w = count * cell_w + (count - 1) * gap;
  int start_x = bounds.origin.x + (bounds.size.w - total_w) / 2;
  int band_y = pos == CLOCK_POS_TOP ? bounds.origin.y + 2 :
               bounds.origin.y + bounds.size.h - TIMER_RING_BAND_PX - 2;
  int y = band_y + (TIMER_RING_BAND_PX - cell_h) / 2;
  if (alignment == CLOCK_ALIGN_OUTER) {
    y = pos == CLOCK_POS_TOP
      ? band_y + inset
      : band_y + TIMER_RING_BAND_PX - inset - cell_h;
  } else if (alignment == CLOCK_ALIGN_INNER) {
    y = pos == CLOCK_POS_TOP
      ? band_y + TIMER_RING_BAND_PX - inset - cell_h
      : band_y + inset;
  }
  for (int i = 0; i < count; i++) {
    GRect cell = GRect(start_x + i * (cell_w + gap), y, cell_w, cell_h);
    if (style == FONT_IMPORTED && s_custom_font_loaded) {
      draw_custom_glyph(ctx, glyphs[i], cell, GColorWhite, ring_mask, real_light);
    } else if (style == FONT_DOT_MATRIX || style == FONT_IMPORTED) {
      draw_dot_glyph(ctx, glyphs[i], cell, GColorWhite, ring_mask, real_light);
    } else {
      draw_lcd_glyph(ctx, glyphs[i], cell, GColorWhite, ring_mask, real_light);
    }
  }
#endif
}

void render_edge_clock(GContext *ctx, GRect bounds, EdgeClockPos pos, ClockFormat format,
                       DigitFontStyle style, uint8_t size_percent,
                       uint8_t border_width, ClockAlign alignment,
                       const RingMaskState *ring_mask, bool real_light) {
  if (pos == CLOCK_POS_OFF) return;

  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  char buf[8];
  bool use_24h = format == CLOCK_FORMAT_24H ||
    (format == CLOCK_FORMAT_SYSTEM && clock_is_24h_style());
  strftime(buf, sizeof(buf), use_24h ? "%H:%M" : "%I:%M", t);
  if (!use_24h && buf[0] == '0') {
    memmove(buf, buf + 1, strlen(buf));
  }

  render_clock_glyphs(ctx, bounds, pos, buf, style, size_percent, border_width,
                      alignment, ring_mask, real_light);
}
