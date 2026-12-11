#include "timertime.h"
#include <math.h>

// 5x9 Dot-Matrix Glyph Bitmaps (each row is 5 bits, MSB on left)
#define GLYPH_COLON 10
#define GLYPH_H 11
#define GLYPH_M 12
#define GLYPH_S 13
#define GLYPH_PLUS 14
#define GLYPH_DOT 15

static const uint8_t DOT_DIGITS[16][9] = {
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
  {0x00, 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00, 0x00}, // : (index 10)
  {0x10, 0x10, 0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11}, // h (index 11)
  {0x00, 0x00, 0x00, 0x00, 0x0A, 0x15, 0x15, 0x15, 0x15}, // m (index 12)
  {0x00, 0x00, 0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E}, // s (index 13)
  {0x00, 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00, 0x00}, // + (index 14)
  {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}  // . (index 15)
};

// 7-Segment bitmask: bit0=A(top), bit1=B(TR), bit2=C(BR), bit3=D(bot), bit4=E(BL), bit5=F(TL), bit6=G(mid)
static const uint8_t LCD_DIGITS[10] = {
  0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

static uint8_t s_custom_font_data[CUSTOM_FONT_DATA_BYTES];
static bool s_custom_font_loaded = false;
static uint8_t s_custom_font_size_percent = 100;

void render_digits_set_custom_font(const uint8_t *glyph_data, size_t length) {
  if (!glyph_data || length != sizeof(s_custom_font_data)) {
    s_custom_font_loaded = false;
    return;
  }
  memcpy(s_custom_font_data, glyph_data, sizeof(s_custom_font_data));
  s_custom_font_loaded = true;
}

void render_digits_set_custom_font_size(uint8_t size_percent) {
  if (size_percent < 80) size_percent = 80;
  if (size_percent > 120) size_percent = 120;
  s_custom_font_size_percent = size_percent;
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
  (void)ring_mask;
  (void)point;
  return fallback;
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

static GColor dim_lcd_color(GColor color, bool real_light) {
  int divisor = real_light ? 4 : 2;
  return GColorFromRGB((color.r * 85) / divisor,
                       (color.g * 85) / divisor,
                       (color.b * 85) / divisor);
}

static GColor get_lcd_pixel_color(const RingMaskState *ring_mask, GPoint point,
                                  GColor color, bool unlit, bool real_light,
                                  bool core) {
  (void)ring_mask;
  (void)point;
  if (!ring_mask) {
    if (core) return GColorWhite;
    if (unlit) return dim_lcd_color(color, real_light);
    return real_light && color.argb == GColorWhite.argb ? GColorLightGray : color;
  }
  if (core) return color;
  if (unlit) return dim_lcd_color(color, real_light);
  return real_light && color.argb == GColorWhite.argb ? GColorLightGray : color;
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
        GColor background = render_rings_color_at_point(ring_mask, point);
        if (unlit && background.argb != GColorBlack.argb) continue;
        graphics_context_set_fill_color(ctx,
          get_lcd_pixel_color(ring_mask, point, color, unlit, real_light, core));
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
                           const RingMaskState *ring_mask, bool real_light, int weight) {
  int dot_size = cell.size.w / 5;
  int row_dot_size = cell.size.h / 9;
  if (dot_size > row_dot_size) dot_size = row_dot_size;
  if (dot_size < 1) return;
  int base_dot_size = dot_size;
  int pitch_x = (cell.size.w - dot_size) / 4;
  int pitch_y = (cell.size.h - dot_size) / 8;
  if (pitch_x < 1) pitch_x = 1;
  if (pitch_y < 1) pitch_y = 1;
  dot_size += weight;
  int grid_w = base_dot_size + 4 * pitch_x;
  int grid_h = base_dot_size + 8 * pitch_y;
  int start_x = cell.origin.x + (cell.size.w - grid_w) / 2;
  int start_y = cell.origin.y + (cell.size.h - grid_h) / 2;
  int radius = dot_size > 2 ? (dot_size - 1) / 2 : 0;

  for (int r = 0; r < 9; r++) {
    uint8_t row = DOT_DIGITS[glyph_idx][r];
    for (int c = 0; c < 5; c++) {
      if (row & (1 << (4 - c))) {
        int center_x = start_x + c * pitch_x + (base_dot_size - 1) / 2;
        int center_y = start_y + r * pitch_y + (base_dot_size - 1) / 2;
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
          draw_clock_rect(ctx,
            GRect(center_x - (dot_size - 1) / 2,
                  center_y - (dot_size - 1) / 2, dot_size, dot_size),
            color, ring_mask, false);
        }
      }
    }
  }
}

static void draw_lcd_segment_with_light(GContext *ctx, GRect rect, bool horizontal,
                                        GColor color, const RingMaskState *ring_mask,
                                        bool unlit, bool real_light) {
  draw_lcd_segment(ctx, rect, horizontal, color, ring_mask, unlit, real_light, false);
  if (real_light && !unlit) {
    GRect core = rect;
    if (horizontal) {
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
    draw_lcd_segment(ctx, core, horizontal, GColorWhite, ring_mask, false, true, true);
  }
}

static void draw_lcd_7seg_mask(GContext *ctx, uint8_t mask, GRect cell, GColor color,
                               const RingMaskState *ring_mask, bool real_light,
                               int weight, bool lit_only, int base_t, int gap,
                               bool bold_one) {
  int w = cell.size.w;
  int h = cell.size.h;
  int x = cell.origin.x;
  int y = cell.origin.y;
  int half_h = h / 2;
  int horizontal_x = x + base_t + gap;
  int horizontal_w = w - 2 * (base_t + gap);
  int middle_y = y + half_h;
  int upper_y = y + base_t + gap;
  int upper_h = middle_y - base_t / 2 - gap - upper_y;
  int lower_y = middle_y + base_t / 2 + gap;
  int lower_h = y + h - base_t - gap - lower_y;
  GRect segments[7] = {
    GRect(horizontal_x, y, horizontal_w, base_t),
    GRect(x + w - base_t, upper_y, base_t, upper_h),
    GRect(x + w - base_t, lower_y, base_t, lower_h),
    GRect(horizontal_x, y + h - base_t, horizontal_w, base_t),
    GRect(x, lower_y, base_t, lower_h),
    GRect(x, upper_y, base_t, upper_h),
    GRect(horizontal_x, middle_y - base_t / 2, horizontal_w, base_t)
  };
  // Keep the 1's narrow bars distinct after bolding.
  if (bold_one && weight > 0) {
    segments[1].size.h += 2;
    segments[2].origin.y -= 2;
    segments[2].size.h += 2;
  }
  if (weight > 0) {
    segments[0].size.h += weight;
    segments[1].origin.x -= weight;
    segments[1].size.w += weight;
    segments[2].origin.x -= weight;
    segments[2].size.w += weight;
    segments[3].origin.y -= weight;
    segments[3].size.h += weight;
    segments[4].size.w += weight;
    segments[5].size.w += weight;
    segments[6].origin.y -= weight / 2;
    segments[6].size.h += weight;
  }
  static const bool horizontal[7] = {
    true, false, false, true, false, false, true
  };

  for (int i = 0; i < 7; i++) {
    bool unlit = (mask & (1 << i)) == 0;
    if (lit_only && unlit) continue;
    if (unlit && real_light && !ring_mask) continue;
    draw_lcd_segment_with_light(ctx, segments[i], horizontal[i], color, ring_mask,
                                unlit, real_light);
  }
}

static void draw_lcd_glyph(GContext *ctx, int glyph_idx, GRect cell, GColor color,
                           const RingMaskState *ring_mask, bool real_light, int weight,
                           bool lit_only) {
  if (glyph_idx == GLYPH_COLON) {
    // Colon
    int base_size = cell.size.w / 3;
    if (base_size < 2) base_size = 2;
    int sz = base_size + weight;
    if (sz > cell.size.w / 2) sz = cell.size.w / 2;
    int x = cell.origin.x + (cell.size.w - sz) / 2;
    GRect dots[2] = {
      GRect(x, cell.origin.y + cell.size.h / 3 - sz / 2, sz, sz),
      GRect(x, cell.origin.y + (2 * cell.size.h) / 3 - sz / 2, sz, sz)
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
        draw_clock_rect(ctx, core, color, ring_mask, false);
      }
    }
    return;
  }

  if (glyph_idx == GLYPH_DOT) {
    int base_size = cell.size.w / 3;
    if (base_size < 2) base_size = 2;
    int sz = base_size + weight;
    if (sz > cell.size.w / 2) sz = cell.size.w / 2;
    if (sz < 2) sz = 2;
    int x = cell.origin.x + (cell.size.w - sz) / 2;
    int y = cell.origin.y + cell.size.h - sz;
    GRect dot = GRect(x, y, sz, sz);
    GColor surface = real_light && color.argb == GColorWhite.argb ?
      GColorLightGray : color;
    draw_clock_rect(ctx, dot, surface, ring_mask, false);
    if (real_light) {
      GRect core = dot;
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
    return;
  }

  int base_t = cell.size.h / 9;
  if (base_t < 2) base_t = 2;
  int max_base_t = cell.size.w / 3;
  if (max_base_t < 1) max_base_t = 1;
  if (base_t > max_base_t) base_t = max_base_t;
  int gap = base_t / 2;
  if (gap < 1) gap = 1;

  if (glyph_idx == GLYPH_H) {
    draw_lcd_7seg_mask(ctx, 0x74, cell, color, ring_mask, real_light, weight,
                       true, base_t, gap, false);
    return;
  }

  if (glyph_idx == GLYPH_M) {
    int t = cell.size.h / 9;
    if (t < 2) t = 2;
    int max_t = (cell.size.w - 4) / 3;
    if (max_t < 2) max_t = 2;
    if (t > max_t) t = max_t;
    int m_gap = t >= 6 ? 2 : 1;
    int x = cell.origin.x;
    int y = cell.origin.y;
    int w = cell.size.w;
    int h = cell.size.h;
    int mid_y = y + h / 2;
    int mid_x = x + (w - t) / 2;
    int leg_y = mid_y + t / 2 + m_gap;
    if (y + h - leg_y < 2) leg_y = mid_y + t / 2;
    int leg_h = y + h - leg_y;
    int lx = x + t + m_gap;
    int lw = mid_x - m_gap - lx;
    if (lw < 2) {
      lx = x + t;
      lw = mid_x - lx;
    }
    int rx = mid_x + t + m_gap;
    int rw = (x + w - t) - m_gap - rx;
    if (rw < 2) {
      rx = mid_x + t;
      rw = (x + w - t) - rx;
    }
    draw_lcd_segment_with_light(ctx, GRect(x, leg_y, t, leg_h), false,
                                color, ring_mask, false, real_light);
    draw_lcd_segment_with_light(ctx, GRect(mid_x, leg_y, t, leg_h), false,
                                color, ring_mask, false, real_light);
    draw_lcd_segment_with_light(ctx, GRect(x + w - t, leg_y, t, leg_h), false,
                                color, ring_mask, false, real_light);
    draw_lcd_segment_with_light(ctx, GRect(lx, mid_y - t / 2, lw, t), true,
                                color, ring_mask, false, real_light);
    draw_lcd_segment_with_light(ctx, GRect(rx, mid_y - t / 2, rw, t), true,
                                color, ring_mask, false, real_light);
    return;
  }

  if (glyph_idx == GLYPH_S) {
    int s_h = (cell.size.h * 58 + 50) / 100;
    if (s_h < 12) s_h = 12;
    if (s_h > cell.size.h) s_h = cell.size.h;
    GRect s_box = GRect(cell.origin.x, cell.origin.y + cell.size.h - s_h,
                        cell.size.w, s_h);
    int s_t = s_h / 6;
    if (s_t < 2) s_t = 2;
    if (s_t > base_t) s_t = base_t;
    int max_s_t = s_box.size.w / 3;
    if (max_s_t < 1) max_s_t = 1;
    if (s_t > max_s_t) s_t = max_s_t;
    int s_gap = s_t / 2;
    if (s_gap < 1) s_gap = 1;
    while (s_gap > 0) {
      int half_h = s_box.size.h / 2;
      int upper_h = half_h - s_t / 2 - s_gap - (s_t + s_gap);
      int lower_h = s_box.size.h - s_t - s_gap - (half_h + s_t / 2 + s_gap);
      if (upper_h >= 2 && lower_h >= 2) break;
      s_gap--;
    }
    draw_lcd_7seg_mask(ctx, 0x6D, s_box, color, ring_mask, real_light, weight,
                       true, s_t, s_gap, false);
    return;
  }

  if (glyph_idx == GLYPH_PLUS) {
    int arm = cell.size.w < cell.size.h ? cell.size.w : cell.size.h;
    int t = base_t;
    if (t > arm / 3) t = arm / 3;
    if (t < 2) t = 2;
    int cx = cell.origin.x + cell.size.w / 2;
    int cy = cell.origin.y + cell.size.h / 2;
    draw_lcd_segment_with_light(ctx, GRect(cx - arm / 2, cy - t / 2, arm, t),
                                true, color, ring_mask, false, real_light);
    draw_lcd_segment_with_light(ctx, GRect(cx - t / 2, cy - arm / 2, t, arm),
                                false, color, ring_mask, false, real_light);
    return;
  }

  if (glyph_idx < 0 || glyph_idx > 9) return;
  draw_lcd_7seg_mask(ctx, LCD_DIGITS[glyph_idx], cell, color, ring_mask,
                     real_light, weight, lit_only, base_t, gap,
                     glyph_idx == 1);
}

static bool custom_glyph_pixel_is_set(int glyph_idx, int x, int y) {
  size_t bit = (size_t)glyph_idx * CUSTOM_FONT_GLYPH_WIDTH *
    CUSTOM_FONT_GLYPH_HEIGHT + (size_t)y * CUSTOM_FONT_GLYPH_WIDTH + x;
  return (s_custom_font_data[bit / 8] & (1 << (7 - (bit % 8)))) != 0;
}

static bool custom_glyph_pixel_is_set_dilated(int glyph_idx, int x, int y,
                                              int radius) {
  for (int dy = -radius; dy <= radius; dy++) {
    for (int dx = -radius; dx <= radius; dx++) {
      int source_x = x + dx;
      int source_y = y + dy;
      if (source_x >= 0 && source_x < CUSTOM_FONT_GLYPH_WIDTH &&
          source_y >= 0 && source_y < CUSTOM_FONT_GLYPH_HEIGHT &&
          custom_glyph_pixel_is_set(glyph_idx, source_x, source_y)) {
        return true;
      }
    }
  }
  return false;
}

static bool custom_glyph_pixel_is_set_at_size(int glyph_idx, int x, int y,
                                              int width, int height, int dilation) {
  int source_x_start = x * CUSTOM_FONT_GLYPH_WIDTH / width;
  int source_x_end = ((x + 1) * CUSTOM_FONT_GLYPH_WIDTH + width - 1) / width;
  int source_y_start = y * CUSTOM_FONT_GLYPH_HEIGHT / height;
  int source_y_end = ((y + 1) * CUSTOM_FONT_GLYPH_HEIGHT + height - 1) / height;
  if (source_x_end <= source_x_start) source_x_end = source_x_start + 1;
  if (source_y_end <= source_y_start) source_y_end = source_y_start + 1;
  if (source_x_end > CUSTOM_FONT_GLYPH_WIDTH) {
    source_x_end = CUSTOM_FONT_GLYPH_WIDTH;
  }
  if (source_y_end > CUSTOM_FONT_GLYPH_HEIGHT) {
    source_y_end = CUSTOM_FONT_GLYPH_HEIGHT;
  }

  for (int source_y = source_y_start; source_y < source_y_end; source_y++) {
    for (int source_x = source_x_start; source_x < source_x_end; source_x++) {
      bool set = dilation > 0
        ? custom_glyph_pixel_is_set_dilated(glyph_idx, source_x, source_y, dilation)
        : custom_glyph_pixel_is_set(glyph_idx, source_x, source_y);
      if (set) return true;
    }
  }
  return false;
}

static void draw_custom_glyph_layer(GContext *ctx, int glyph_idx, GRect cell,
                                    GColor color, const RingMaskState *ring_mask,
                                    bool real_light, bool core, int dilation) {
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
  width = width * s_custom_font_size_percent / 100;
  height = height * s_custom_font_size_percent / 100;
  if (width < 1 || height < 1) return;
  int start_x = glyph_box.origin.x + (glyph_box.size.w - width) / 2;
  int start_y = glyph_box.origin.y + (glyph_box.size.h - height) / 2;

  if (!ring_mask) {
    graphics_context_set_fill_color(
      ctx, get_lcd_pixel_color(NULL, GPoint(0, 0), color, false, real_light, core));
    for (int y = 0; y < height; y++) {
      int screen_y = start_y + y;
      if (screen_y < cell.origin.y || screen_y >= cell.origin.y + cell.size.h) continue;
      int run_start = -1;
      for (int x = 0; x <= width; x++) {
        bool set = false;
        if (x < width) {
          set = custom_glyph_pixel_is_set_at_size(
            glyph_idx, x, y, width, height, dilation);
        }
        if (set && run_start < 0) {
          run_start = x;
        } else if (!set && run_start >= 0) {
          int run_x = start_x + run_start;
          int run_end = start_x + x;
          if (run_x < cell.origin.x) run_x = cell.origin.x;
          if (run_end > cell.origin.x + cell.size.w) {
            run_end = cell.origin.x + cell.size.w;
          }
          if (run_end > run_x) {
            graphics_fill_rect(ctx, GRect(run_x, screen_y, run_end - run_x, 1),
                               0, GCornerNone);
          }
          run_start = -1;
        }
      }
    }
    return;
  }

  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      bool set = custom_glyph_pixel_is_set_at_size(
        glyph_idx, x, y, width, height, dilation);
      if (!set) continue;
      GPoint point = GPoint(start_x + x, start_y + y);
      if (point.x < cell.origin.x || point.x >= cell.origin.x + cell.size.w ||
          point.y < cell.origin.y || point.y >= cell.origin.y + cell.size.h) {
        continue;
      }
      graphics_context_set_fill_color(
        ctx, get_lcd_pixel_color(ring_mask, point, color, false, real_light, core));
      graphics_fill_rect(ctx, GRect(point.x, point.y, 1, 1), 0, GCornerNone);
    }
  }
}

static void draw_custom_glyph(GContext *ctx, int glyph_idx, GRect cell, GColor color,
                              const RingMaskState *ring_mask, bool real_light,
                              int dilation) {
  draw_custom_glyph_layer(ctx, glyph_idx, cell, color, ring_mask, real_light,
                          false, dilation);
  if (real_light) {
    draw_custom_glyph_layer(ctx, glyph_idx, cell, GColorWhite, ring_mask,
                            true, true, 0);
  }
}

static void draw_geometric_glyph_pass(GContext *ctx, int glyph_idx, GRect cell,
                                      GColor color, int stroke_w, int outer_pad) {
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_stroke_width(ctx, stroke_w);

  int lx = cell.origin.x + outer_pad;
  int rx = cell.origin.x + cell.size.w - 1 - outer_pad;
  int top_y = cell.origin.y + outer_pad;
  int bot_y = cell.origin.y + cell.size.h - 1 - outer_pad;
  if (rx < lx) rx = lx;
  if (bot_y < top_y) bot_y = top_y;

  if (glyph_idx == GLYPH_PLUS) {
    int cx = cell.origin.x + cell.size.w / 2;
    int cy = cell.origin.y + cell.size.h / 2;
    int half_arm = (cell.size.w < cell.size.h ? cell.size.w : cell.size.h) / 2 - outer_pad;
    if (half_arm < 2) half_arm = 2;
    graphics_draw_line(ctx, GPoint(cx - half_arm, cy), GPoint(cx + half_arm, cy));
    graphics_draw_line(ctx, GPoint(cx, cy - half_arm), GPoint(cx, cy + half_arm));
  } else if (glyph_idx == GLYPH_H) {
    int xh = (cell.size.h * 58 + 50) / 100;
    int arch_top = cell.origin.y + cell.size.h - xh + outer_pad;
    int arch_r = (rx - lx) / 3;
    if (arch_r < 2) arch_r = 2;
    if (arch_r > (rx - lx) / 2) arch_r = (rx - lx) / 2;
    int arch_mid = arch_top + arch_r;
    if (arch_mid > bot_y) arch_mid = bot_y;
    graphics_draw_line(ctx, GPoint(lx, top_y), GPoint(lx, bot_y));
    graphics_draw_line(ctx, GPoint(lx, arch_mid), GPoint(lx + arch_r, arch_top));
    graphics_draw_line(ctx, GPoint(lx + arch_r, arch_top), GPoint(rx - arch_r, arch_top));
    graphics_draw_line(ctx, GPoint(rx - arch_r, arch_top), GPoint(rx, arch_mid));
    graphics_draw_line(ctx, GPoint(rx, arch_mid), GPoint(rx, bot_y));
  } else if (glyph_idx == GLYPH_M) {
    int mx = (lx + rx) / 2;
    int xh = (cell.size.h * 58 + 50) / 100;
    int arch_top = cell.origin.y + cell.size.h - xh + outer_pad;
    int arch_r = (mx - lx) / 3;
    if (arch_r < 2) arch_r = 2;
    if (arch_r > (mx - lx) / 2) arch_r = (mx - lx) / 2;
    int arch_mid = arch_top + arch_r;
    if (arch_mid > bot_y) arch_mid = bot_y;
    graphics_draw_line(ctx, GPoint(lx, arch_top), GPoint(lx, bot_y));
    graphics_draw_line(ctx, GPoint(lx, arch_mid), GPoint(lx + arch_r, arch_top));
    graphics_draw_line(ctx, GPoint(lx + arch_r, arch_top), GPoint(mx - arch_r, arch_top));
    graphics_draw_line(ctx, GPoint(mx - arch_r, arch_top), GPoint(mx, arch_mid));
    graphics_draw_line(ctx, GPoint(mx, arch_mid), GPoint(mx, bot_y));
    graphics_draw_line(ctx, GPoint(mx, arch_mid), GPoint(mx + arch_r, arch_top));
    graphics_draw_line(ctx, GPoint(mx + arch_r, arch_top), GPoint(rx - arch_r, arch_top));
    graphics_draw_line(ctx, GPoint(rx - arch_r, arch_top), GPoint(rx, arch_mid));
    graphics_draw_line(ctx, GPoint(rx, arch_mid), GPoint(rx, bot_y));
  } else if (glyph_idx == GLYPH_S) {
    int cx = (lx + rx) / 2;
    int xh = (cell.size.h * 58 + 50) / 100;
    int s_top = cell.origin.y + cell.size.h - xh + outer_pad;
    int mid_y = (s_top + bot_y) / 2;
    int r = (mid_y - s_top) / 3;
    if (r < 1) r = 1;
    GPoint pts[9] = {
      GPoint(rx, s_top + r),
      GPoint(cx, s_top),
      GPoint(lx, s_top + r),
      GPoint(lx, mid_y - r),
      GPoint(cx, mid_y),
      GPoint(rx, mid_y + r),
      GPoint(rx, bot_y - r),
      GPoint(cx, bot_y),
      GPoint(lx, bot_y - r)
    };
    for (int i = 0; i < 8; i++) {
      graphics_draw_line(ctx, pts[i], pts[i + 1]);
    }
  }
}

static void draw_geometric_glyph(GContext *ctx, int glyph_idx, GRect cell,
                                 GColor color, bool real_light) {
  int stroke_w = cell.size.h / 8;
  if (stroke_w < 2) stroke_w = 2;
  int max_stroke = glyph_idx == GLYPH_M
    ? (cell.size.w - 4) / 3
    : cell.size.w / 3;
  if (max_stroke < 2) max_stroke = 2;
  if (stroke_w > max_stroke) stroke_w = max_stroke;
  int outer_pad = stroke_w / 2;

  GColor surface = real_light && color.argb == GColorWhite.argb
    ? GColorLightGray : color;
  draw_geometric_glyph_pass(ctx, glyph_idx, cell, surface, stroke_w, outer_pad);
  if (real_light) {
    int core_w = stroke_w > 3 ? stroke_w - 2 : 1;
    draw_geometric_glyph_pass(ctx, glyph_idx, cell, GColorWhite, core_w, outer_pad);
  }
  graphics_context_set_stroke_width(ctx, 1);
}

static int select_char_to_glyph(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch == ':') return GLYPH_COLON;
  if (ch == 'h') return GLYPH_H;
  if (ch == 'm') return GLYPH_M;
  if (ch == 's') return GLYPH_S;
  if (ch == '+') return GLYPH_PLUS;
  return -1;
}

static DigitFontStyle effective_font_style(DigitFontStyle style) {
  if (style == FONT_IMPORTED && s_custom_font_loaded) return FONT_IMPORTED;
  if (style == FONT_SEGMENTED_LCD) return FONT_SEGMENTED_LCD;
  return FONT_DOT_MATRIX;
}

static int select_glyph_width(int glyph_idx, int height, DigitFontStyle style) {
  int width;
  if (style == FONT_IMPORTED && glyph_idx >= 0 && glyph_idx < CUSTOM_FONT_GLYPH_COUNT) {
    width = height * CUSTOM_FONT_GLYPH_WIDTH / CUSTOM_FONT_GLYPH_HEIGHT;
  } else if (glyph_idx == GLYPH_M && style != FONT_DOT_MATRIX) {
    width = height * 7 / 9;
  } else {
    width = height * 5 / 9;
  }
  return width < 1 ? 1 : width;
}

static int select_glyph_gap(int height) {
  int gap = height / 12;
  return gap < 2 ? 2 : gap;
}

GSize render_select_text_size(const char *text, int height, DigitFontStyle style) {
  if (!text || !text[0] || height < 1) return GSize(0, 0);
  DigitFontStyle effective = effective_font_style(style);
  int gap = select_glyph_gap(height);
  int width = 0;
  int drawn = 0;
  for (int i = 0; text[i]; i++) {
    int glyph = select_char_to_glyph(text[i]);
    if (glyph < 0) continue;
    if (drawn > 0) width += gap;
    width += select_glyph_width(glyph, height, effective);
    drawn++;
  }
  return drawn > 0 ? GSize(width, height) : GSize(0, 0);
}

void render_select_text(GContext *ctx, const char *text, GRect box, int height,
                        DigitFontStyle style, GColor color, bool real_light) {
  if (!text || !text[0] || height < 1) return;
  DigitFontStyle effective = effective_font_style(style);
  GSize size = render_select_text_size(text, height, effective);
  if (size.w < 1 || size.h < 1) return;

  int gap = select_glyph_gap(height);
  int cursor_x = box.origin.x + (box.size.w - size.w) / 2;
  int start_y = box.origin.y + (box.size.h - height) / 2;

  for (int i = 0; text[i]; i++) {
    int glyph = select_char_to_glyph(text[i]);
    if (glyph < 0) continue;
    int glyph_w = select_glyph_width(glyph, height, effective);
    GRect cell = GRect(cursor_x, start_y, glyph_w, height);
    if (effective == FONT_IMPORTED) {
      if (glyph < CUSTOM_FONT_GLYPH_COUNT) {
        draw_custom_glyph(ctx, glyph, cell, color, NULL, real_light, 0);
      } else {
        draw_geometric_glyph(ctx, glyph, cell, color, real_light);
      }
    } else if (effective == FONT_SEGMENTED_LCD) {
      draw_lcd_glyph(ctx, glyph, cell, color, NULL, real_light, 0, false);
    } else {
      draw_dot_glyph(ctx, glyph, cell, color, NULL, real_light, 0);
    }
    cursor_x += glyph_w + gap;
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

static void append_padded_number(int *glyphs, int *count, uint32_t value, int width) {
  int digits[10];
  int digit_count = 0;
  do {
    digits[digit_count++] = value % 10;
    value /= 10;
  } while (value > 0);

  while (digit_count < width) {
    glyphs[(*count)++] = 0;
    width--;
  }
  while (digit_count > 0) {
    glyphs[(*count)++] = digits[--digit_count];
  }
}

static void append_two_digits(int *glyphs, int *count, uint32_t value) {
  glyphs[(*count)++] = (value / 10) % 10;
  glyphs[(*count)++] = value % 10;
}

static int build_time_glyphs(uint32_t seconds, int *glyphs, int fixed_hour_digits) {
  int count = 0;
  uint32_t hrs = seconds / 3600;
  uint32_t mins = (seconds % 3600) / 60;
  uint32_t secs = seconds % 60;

  if (fixed_hour_digits >= 0) {
    if (fixed_hour_digits > 0) {
      append_padded_number(glyphs, &count, hrs, fixed_hour_digits);
      glyphs[count++] = 10;
    } else {
      if (mins < 10) {
        glyphs[count++] = -1;
        glyphs[count++] = mins;
      } else {
        append_two_digits(glyphs, &count, mins);
      }
      glyphs[count++] = 10;
    }
    if (fixed_hour_digits > 0) {
      append_two_digits(glyphs, &count, mins);
      glyphs[count++] = 10;
    }
    append_two_digits(glyphs, &count, secs);
  } else if (hrs > 0) {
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

static GSize measure_time_value(uint32_t seconds, GSize max_size, int fixed_hour_digits) {
  int glyphs[16];
  int count = build_time_glyphs(seconds, glyphs, fixed_hour_digits);
  int char_w, char_h, total_w;
  if (!measure_time_digits(count, max_size, &char_w, &char_h, &total_w)) {
    return GSize(0, 0);
  }
  return GSize(total_w, char_h);
}

GSize render_time_digits_size(uint32_t seconds, GSize max_size) {
  return measure_time_value(seconds, max_size, -1);
}

GSize render_time_digits_aligned_size(uint32_t seconds, GSize max_size,
                                      uint8_t hour_digits) {
  return measure_time_value(seconds, max_size, hour_digits);
}

static void render_glyph_sequence(GContext *ctx, const int *glyphs, int count, GRect box,
                                  DigitFontStyle style, GColor color, bool real_light) {
  int char_w, char_h, total_w;
  if (!measure_time_digits(count, box.size, &char_w, &char_h, &total_w)) return;

  int gap = 2;
  int start_x = box.origin.x + (box.size.w - total_w) / 2;
  int start_y = box.origin.y + (box.size.h - char_h) / 2;

  for (int i = 0; i < count; i++) {
    GRect cell = GRect(start_x + i * (char_w + gap), start_y, char_w, char_h);
    if (glyphs[i] < 0) {
      if (real_light && style == FONT_SEGMENTED_LCD) {
        graphics_context_set_fill_color(ctx, GColorBlack);
        graphics_fill_rect(ctx, cell, 0, GCornerNone);
      }
      continue;
    }
    if (style == FONT_IMPORTED && s_custom_font_loaded) {
      if (glyphs[i] < CUSTOM_FONT_GLYPH_COUNT) {
        draw_custom_glyph(ctx, glyphs[i], cell, color, NULL, real_light, 0);
      } else {
        draw_lcd_glyph(ctx, glyphs[i], cell, color, NULL, real_light, 0, false);
      }
    } else if (style == FONT_DOT_MATRIX || style == FONT_IMPORTED) {
      draw_dot_glyph(ctx, glyphs[i], cell, color, NULL, real_light, 0);
    } else {
      if (real_light) {
        graphics_context_set_fill_color(ctx, GColorBlack);
        graphics_fill_rect(ctx, cell, 0, GCornerNone);
      }
      draw_lcd_glyph(ctx, glyphs[i], cell, color, NULL, real_light, 0, false);
    }
  }
}

static void render_time_digits_internal(GContext *ctx, uint32_t seconds, GRect box,
                                        DigitFontStyle style, GColor color,
                                        bool real_light, int fixed_hour_digits) {
  int glyphs[16];
  int count = build_time_glyphs(seconds, glyphs, fixed_hour_digits);
  render_glyph_sequence(ctx, glyphs, count, box, style, color, real_light);
}

void render_time_digits(GContext *ctx, uint32_t seconds, GRect box, DigitFontStyle style,
                        GColor color, bool real_light) {
  render_time_digits_internal(ctx, seconds, box, style, color, real_light, -1);
}

void render_time_digits_aligned(GContext *ctx, uint32_t seconds, GRect box,
                                DigitFontStyle style, GColor color, bool real_light,
                                uint8_t hour_digits) {
  render_time_digits_internal(ctx, seconds, box, style, color, real_light, hour_digits);
}

static int build_stopwatch_glyphs(uint64_t elapsed_ms, uint8_t frac_digits,
                                  int *glyphs, int fixed_hour_digits) {
  int count = 0;
  uint32_t total_sec = (uint32_t)(elapsed_ms / 1000ULL);
  uint32_t ms = (uint32_t)(elapsed_ms % 1000ULL);
  uint32_t hrs = total_sec / 3600;
  uint32_t mins = (total_sec % 3600) / 60;
  uint32_t secs = total_sec % 60;

  if (fixed_hour_digits >= 0) {
    if (fixed_hour_digits > 0) {
      append_padded_number(glyphs, &count, hrs, fixed_hour_digits);
      glyphs[count++] = GLYPH_COLON;
      append_two_digits(glyphs, &count, mins);
      glyphs[count++] = GLYPH_COLON;
    } else if (hrs > 0) {
      append_number(glyphs, &count, hrs);
      glyphs[count++] = GLYPH_COLON;
      append_two_digits(glyphs, &count, mins);
      glyphs[count++] = GLYPH_COLON;
    } else {
      if (mins < 10) {
        glyphs[count++] = -1;
        glyphs[count++] = mins;
      } else {
        append_two_digits(glyphs, &count, mins);
      }
      glyphs[count++] = GLYPH_COLON;
    }
    append_two_digits(glyphs, &count, secs);
  } else if (hrs > 0) {
    append_number(glyphs, &count, hrs);
    glyphs[count++] = GLYPH_COLON;
    append_two_digits(glyphs, &count, mins);
    glyphs[count++] = GLYPH_COLON;
    append_two_digits(glyphs, &count, secs);
  } else {
    append_number(glyphs, &count, mins);
    glyphs[count++] = GLYPH_COLON;
    append_two_digits(glyphs, &count, secs);
  }

  if (frac_digits == 2) {
    glyphs[count++] = GLYPH_DOT;
    append_two_digits(glyphs, &count, ms / 10);
  } else if (frac_digits == 3) {
    glyphs[count++] = GLYPH_DOT;
    append_padded_number(glyphs, &count, ms, 3);
  }

  return count;
}

GSize render_stopwatch_digits_size(uint64_t elapsed_ms, uint8_t frac_digits,
                                   GSize max_size, int fixed_hour_digits) {
  int glyphs[16];
  int count = build_stopwatch_glyphs(elapsed_ms, frac_digits, glyphs, fixed_hour_digits);
  int char_w, char_h, total_w;
  if (!measure_time_digits(count, max_size, &char_w, &char_h, &total_w)) {
    return GSize(0, 0);
  }
  return GSize(total_w, char_h);
}

void render_stopwatch_digits(GContext *ctx, uint64_t elapsed_ms, uint8_t frac_digits,
                             GRect box, DigitFontStyle style, GColor color,
                             bool real_light, int fixed_hour_digits) {
  int glyphs[16];
  int count = build_stopwatch_glyphs(elapsed_ms, frac_digits, glyphs, fixed_hour_digits);
  render_glyph_sequence(ctx, glyphs, count, box, style, color, real_light);
}

static void draw_stopwatch_icon_pass(GContext *ctx, int cx, int cy, int radius,
                                     int stem_h, int crown_half, int stroke_w,
                                     GColor color) {
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_fill_color(ctx, color);
  graphics_context_set_stroke_width(ctx, stroke_w);

  // Watch body
  graphics_draw_circle(ctx, GPoint(cx, cy), radius);

  // Top stem and crown pusher
  int top_y = cy - radius - stem_h;
  graphics_draw_line(ctx, GPoint(cx, cy - radius), GPoint(cx, top_y));
  graphics_draw_line(ctx, GPoint(cx - crown_half, top_y),
                     GPoint(cx + crown_half, top_y));

  // Side pusher at ~45 deg upper-right
  int diag_in = (radius * 71) / 100;
  int diag_out = ((radius + stem_h) * 71) / 100;
  if (diag_out <= diag_in) diag_out = diag_in + 1;
  graphics_draw_line(ctx, GPoint(cx + diag_in, cy - diag_in),
                     GPoint(cx + diag_out, cy - diag_out));

  // Stopwatch hand pointing upper-right (~1:30)
  int hand_x = (radius * 45) / 100;
  int hand_y = (radius * 55) / 100;
  if (hand_x < 2) hand_x = 2;
  if (hand_y < 2) hand_y = 2;
  graphics_draw_line(ctx, GPoint(cx, cy), GPoint(cx + hand_x, cy - hand_y));

  if (radius >= 6) {
    int dot_r = stroke_w > 1 ? stroke_w - 1 : 1;
    graphics_fill_circle(ctx, GPoint(cx, cy), dot_r);
  }
}

void render_stopwatch_icon(GContext *ctx, GRect box, GColor color, bool real_light) {
  int size = box.size.w < box.size.h ? box.size.w : box.size.h;
  if (size < 8) return;

  int stroke_w = size >= 40 ? 3 : (size >= 18 ? 2 : 1);
  int stem_h = size / 6;
  if (stem_h < 2) stem_h = 2;
  int radius = (size - stem_h - stroke_w - 2) / 2;
  if (radius < 3) radius = 3;
  int crown_half = radius / 2;
  if (crown_half < 2) crown_half = 2;

  int cx = box.origin.x + box.size.w / 2;
  int cy = box.origin.y + (box.size.h + stem_h) / 2;

  GColor surface = real_light && color.argb == GColorWhite.argb
    ? GColorLightGray : color;
  draw_stopwatch_icon_pass(ctx, cx, cy, radius, stem_h, crown_half, stroke_w, surface);
  if (real_light && stroke_w >= 2) {
    int core_w = stroke_w > 2 ? stroke_w - 2 : 1;
    draw_stopwatch_icon_pass(ctx, cx, cy, radius, stem_h, crown_half, core_w, GColorWhite);
  }
  graphics_context_set_stroke_width(ctx, 1);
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

static void draw_clock_glyph(GContext *ctx, int glyph_idx, GRect cell,
                             DigitFontStyle style, const RingMaskState *ring_mask,
                             bool real_light, bool bold, ClockTone tone) {
  GColor foreground = tone == CLOCK_TONE_DARK ? GColorBlack : GColorWhite;
  GColor outline = tone == CLOCK_TONE_DARK ? GColorWhite : GColorBlack;
  bool use_real_light = real_light && tone == CLOCK_TONE_BRIGHT;
  int weight = bold ? 2 : 0;

  if (style == FONT_SEGMENTED_LCD) {
    int lcd_weight = glyph_idx == 1 && weight > 0 ? 1 : weight;
    draw_lcd_glyph(ctx, glyph_idx, cell, foreground, ring_mask,
                   use_real_light, lcd_weight, false);
    return;
  }

  if (style == FONT_IMPORTED && s_custom_font_loaded) {
    draw_custom_glyph(ctx, glyph_idx, cell, outline, ring_mask, false, weight + 2);
    draw_custom_glyph(ctx, glyph_idx, cell, foreground, ring_mask,
                      use_real_light, weight);
  } else if (style == FONT_DOT_MATRIX || style == FONT_IMPORTED) {
    draw_dot_glyph(ctx, glyph_idx, cell, foreground, ring_mask, false, weight);
  }
}

static void render_clock_glyphs(GContext *ctx, GRect bounds, EdgeClockPos pos,
                                const char *text, DigitFontStyle style,
                                uint8_t size_percent, uint8_t border_width,
                                ClockAlign alignment, const RingMaskState *ring_mask,
                                bool real_light, bool bold, ClockTone tone) {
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
  int inset = (border_width + 1) / 2;
  int available_h = TIMER_RING_BAND_PX - 2 * inset;
  if (available_h < 9) available_h = 9;
  int cell_h = available_h * size_percent / 100;
  if (cell_h < 9) cell_h = 9;
  int cell_w = cell_h * 5 / 9;
  if (cell_w < 5) cell_w = 5;
  int gap = 2 * size_percent / CLOCK_SIZE_MAX;
  if (gap < 1) gap = 1;
  int total_w;
  int start_x;
  int y;

#if defined(PBL_ROUND)
  GPoint center = grect_center_point(&bounds);
  int outer_radius = (bounds.size.w < bounds.size.h ? bounds.size.w : bounds.size.h) / 2 - 2;
  int inner_radius = outer_radius - TIMER_RING_BAND_PX;
  int outer_limit = outer_radius - inset;
  int inner_limit = inner_radius + inset;
  const int outline_margin = 2;
  bool fits_ring_space = false;
  float radial_center = 0;

  while (cell_h >= 9) {
    cell_w = cell_h * 5 / 9;
    if (cell_w < 5) cell_w = 5;
    total_w = count * cell_w + (count - 1) * gap;
    int half_width = (total_w + 1) / 2 + outline_margin;
    int half_height = (cell_h + 1) / 2 + outline_margin;
    if (half_width >= outer_limit) {
      cell_h--;
      continue;
    }

    float outer_y_limit = sqrtf((float)(outer_limit * outer_limit -
                                        half_width * half_width));
    float min_center = inner_limit + half_height;
    float max_center = outer_y_limit - half_height;
    if (min_center <= max_center) {
      if (alignment == CLOCK_ALIGN_OUTER) {
        radial_center = max_center;
      } else if (alignment == CLOCK_ALIGN_INNER) {
        radial_center = min_center;
      } else {
        radial_center = (min_center + max_center) / 2.0f;
      }
      fits_ring_space = true;
      break;
    }
    cell_h--;
  }
  if (!fits_ring_space) return;
  cell_w = cell_h * 5 / 9;
  if (cell_w < 5) cell_w = 5;
  total_w = count * cell_w + (count - 1) * gap;
  start_x = center.x - total_w / 2;
  int y_center = pos == CLOCK_POS_TOP
    ? center.y - (int)(radial_center + 0.5f)
    : center.y + (int)(radial_center + 0.5f);
  y = y_center - cell_h / 2;
#else
  total_w = count * cell_w + (count - 1) * gap;
  start_x = bounds.origin.x + (bounds.size.w - total_w) / 2;
  int band_y = pos == CLOCK_POS_TOP ? bounds.origin.y + 2 :
               bounds.origin.y + bounds.size.h - TIMER_RING_BAND_PX - 2;
  y = band_y + (TIMER_RING_BAND_PX - cell_h) / 2;
  if (alignment == CLOCK_ALIGN_OUTER) {
    y = pos == CLOCK_POS_TOP
      ? band_y + inset
      : band_y + TIMER_RING_BAND_PX - inset - cell_h;
  } else if (alignment == CLOCK_ALIGN_INNER) {
    y = pos == CLOCK_POS_TOP
      ? band_y + TIMER_RING_BAND_PX - inset - cell_h
      : band_y + inset;
  }
#endif

  for (int i = 0; i < count; i++) {
    GRect cell = GRect(start_x + i * (cell_w + gap), y, cell_w, cell_h);
    draw_clock_glyph(ctx, glyphs[i], cell, style, ring_mask,
                     real_light, bold, tone);
  }
}

void render_edge_clock(GContext *ctx, GRect bounds, EdgeClockPos pos, ClockFormat format,
                       DigitFontStyle style, uint8_t size_percent,
                       uint8_t border_width, ClockAlign alignment,
                       const RingMaskState *ring_mask, bool real_light, bool bold,
                       ClockTone tone) {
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
                      alignment, ring_mask, real_light, bold, tone);
}
