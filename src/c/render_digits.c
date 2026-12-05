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

static void draw_dot_glyph(GContext *ctx, int glyph_idx, GRect cell, GColor color,
                           const RingMaskState *ring_mask) {
  int dot_size = cell.size.w / 5;
  int row_dot_size = cell.size.h / 9;
  if (dot_size > row_dot_size) dot_size = row_dot_size;
  if (dot_size < 1) return;
  int radius = dot_size > 2 ? (dot_size - 1) / 2 : 0;

  graphics_context_set_fill_color(ctx, color);
  for (int r = 0; r < 9; r++) {
    uint8_t row = DOT_DIGITS[glyph_idx][r];
    for (int c = 0; c < 5; c++) {
      if (row & (1 << (4 - c))) {
        int slot_x = cell.origin.x + c * cell.size.w / 5;
        int slot_y = cell.origin.y + r * cell.size.h / 9;
        int slot_w = cell.origin.x + (c + 1) * cell.size.w / 5 - slot_x;
        int slot_h = cell.origin.y + (r + 1) * cell.size.h / 9 - slot_y;
        int px = slot_x + (slot_w - dot_size) / 2;
        int py = slot_y + (slot_h - dot_size) / 2;
        int center_x = px + dot_size / 2;
        int center_y = py + dot_size / 2;
        if (!ring_mask && radius > 0) {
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
          draw_clock_rect(ctx, GRect(px, py, dot_size, dot_size), color, ring_mask, false);
        }
      }
    }
  }
}

static void draw_lcd_glyph(GContext *ctx, int glyph_idx, GRect cell, GColor color,
                           const RingMaskState *ring_mask) {
  graphics_context_set_fill_color(ctx, color);
  if (glyph_idx == 10) {
    // Colon
    int sz = cell.size.w / 3;
    if (sz < 2) sz = 2;
    draw_clock_rect(ctx, GRect(cell.origin.x + sz, cell.origin.y + cell.size.h / 3 - sz / 2, sz, sz),
                    color, ring_mask, false);
    draw_clock_rect(ctx, GRect(cell.origin.x + sz, cell.origin.y + (2 * cell.size.h) / 3 - sz / 2, sz, sz),
                    color, ring_mask, false);
    return;
  }

  uint8_t mask = LCD_DIGITS[glyph_idx];
  int t = cell.size.h / 9;
  if (t < 2) t = 2;
  int w = cell.size.w;
  int h = cell.size.h;
  int x = cell.origin.x;
  int y = cell.origin.y;
  int half_h = h / 2;

  if (mask & 0x01) draw_clock_rect(ctx, GRect(x + 1, y, w - 2, t), color, ring_mask, true);                  // A
  if (mask & 0x02) draw_clock_rect(ctx, GRect(x + w - t, y + 1, t, half_h - 1), color, ring_mask, true);     // B
  if (mask & 0x04) draw_clock_rect(ctx, GRect(x + w - t, y + half_h, t, half_h - 1), color, ring_mask, true);// C
  if (mask & 0x08) draw_clock_rect(ctx, GRect(x + 1, y + h - t, w - 2, t), color, ring_mask, true);          // D
  if (mask & 0x10) draw_clock_rect(ctx, GRect(x, y + half_h, t, half_h - 1), color, ring_mask, true);        // E
  if (mask & 0x20) draw_clock_rect(ctx, GRect(x, y + 1, t, half_h - 1), color, ring_mask, true);             // F
  if (mask & 0x40) draw_clock_rect(ctx, GRect(x + 1, y + half_h - t / 2, w - 2, t), color, ring_mask, true);// G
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

void render_time_digits(GContext *ctx, uint32_t seconds, GRect box, DigitFontStyle style, GColor color) {
  int glyphs[16];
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

  int gap = 2;
  int total_gaps = (count - 1) * gap;
  int max_char_w = (box.size.w - total_gaps) / count;
  if (max_char_w < 1) return;
  int char_h = box.size.h;
  int max_char_h = max_char_w * 9 / 5;
  if (char_h > max_char_h) char_h = max_char_h;
  int char_w = char_h * 5 / 9;
  if (char_w < 1 || char_h < 1) return;

  int total_w = count * char_w + total_gaps;
  int start_x = box.origin.x + (box.size.w - total_w) / 2;
  int start_y = box.origin.y + (box.size.h - char_h) / 2;

  for (int i = 0; i < count; i++) {
    GRect cell = GRect(start_x + i * (char_w + gap), start_y, char_w, char_h);
    if (style == FONT_DOT_MATRIX) {
      draw_dot_glyph(ctx, glyphs[i], cell, color, NULL);
    } else {
      draw_lcd_glyph(ctx, glyphs[i], cell, color, NULL);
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

static void render_clock_glyphs(GContext *ctx, GRect bounds, EdgeClockPos pos,
                                const char *text, DigitFontStyle style, const RingMaskState *ring_mask) {
  int glyphs[5];
  int count = 0;
  for (int i = 0; text[i] && count < 5; i++) {
    glyphs[count++] = text[i] == ':' ? 10 : text[i] - '0';
  }
  if (count == 0) return;

  int cell_h = TIMER_RING_BAND_PX - 8;
  if (cell_h > 20) cell_h = 20;
  int cell_w = cell_h * 5 / 9;
  if (cell_w < 8) cell_w = 8;
  int gap = 2;

#if defined(PBL_ROUND)
  GPoint center = grect_center_point(&bounds);
  int radius = (bounds.size.w < bounds.size.h ? bounds.size.w : bounds.size.h) / 2 -
               TIMER_RING_BAND_PX / 2 - 2;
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
    if (style == FONT_DOT_MATRIX) {
      draw_dot_glyph(ctx, glyphs[i], cell, GColorWhite, ring_mask);
    } else {
      draw_lcd_glyph(ctx, glyphs[i], cell, GColorWhite, ring_mask);
    }
  }
#else
  int total_w = count * cell_w + (count - 1) * gap;
  int start_x = bounds.origin.x + (bounds.size.w - total_w) / 2;
  int band_y = pos == CLOCK_POS_TOP ? bounds.origin.y + 2 :
               bounds.origin.y + bounds.size.h - TIMER_RING_BAND_PX - 2;
  int y = band_y + (TIMER_RING_BAND_PX - cell_h) / 2;
  for (int i = 0; i < count; i++) {
    GRect cell = GRect(start_x + i * (cell_w + gap), y, cell_w, cell_h);
    if (style == FONT_DOT_MATRIX) {
      draw_dot_glyph(ctx, glyphs[i], cell, GColorWhite, ring_mask);
    } else {
      draw_lcd_glyph(ctx, glyphs[i], cell, GColorWhite, ring_mask);
    }
  }
#endif
}

void render_edge_clock(GContext *ctx, GRect bounds, EdgeClockPos pos, ClockFormat format,
                       DigitFontStyle style, const RingMaskState *ring_mask) {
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

  render_clock_glyphs(ctx, bounds, pos, buf, style, ring_mask);
}
