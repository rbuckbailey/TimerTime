#include "timertime.h"
#include <math.h>

// 5x9 Dot-Matrix Glyph Bitmaps (each row is 5 bits, MSB on left)
static const uint8_t DOT_DIGITS[11][9] = {
  {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x11, 0x11, 0x0E}, // 0
  {0x04, 0x0C, 0x14, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1F}, // 1
  {0x0E, 0x11, 0x01, 0x01, 0x06, 0x08, 0x10, 0x10, 0x1F}, // 2
  {0x1F, 0x02, 0x04, 0x02, 0x06, 0x01, 0x01, 0x11, 0x0E}, // 3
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

static void draw_dot_glyph(GContext *ctx, int glyph_idx, GRect cell, GColor color) {
  graphics_context_set_fill_color(ctx, color);
  int dot_w = cell.size.w / 5;
  int dot_h = cell.size.h / 9;
  if (dot_w < 1) dot_w = 1;
  if (dot_h < 1) dot_h = 1;
  int radius = (dot_w > 2 && dot_h > 2) ? (dot_w / 2) : 0;

  for (int r = 0; r < 9; r++) {
    uint8_t row = DOT_DIGITS[glyph_idx][r];
    for (int c = 0; c < 5; c++) {
      if (row & (1 << (4 - c))) {
        int px = cell.origin.x + c * dot_w;
        int py = cell.origin.y + r * dot_h;
        if (radius > 0) {
          graphics_fill_circle(ctx, GPoint(px + dot_w / 2, py + dot_h / 2), radius);
        } else {
          graphics_fill_rect(ctx, GRect(px, py, dot_w, dot_h), 0, GCornerNone);
        }
      }
    }
  }
}

static void draw_lcd_glyph(GContext *ctx, int glyph_idx, GRect cell, GColor color) {
  graphics_context_set_fill_color(ctx, color);
  if (glyph_idx == 10) {
    // Colon
    int sz = cell.size.w / 3;
    if (sz < 2) sz = 2;
    graphics_fill_rect(ctx, GRect(cell.origin.x + sz, cell.origin.y + cell.size.h / 3 - sz / 2, sz, sz), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(cell.origin.x + sz, cell.origin.y + (2 * cell.size.h) / 3 - sz / 2, sz, sz), 0, GCornerNone);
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

  if (mask & 0x01) graphics_fill_rect(ctx, GRect(x + 1, y, w - 2, t), 1, GCornersAll);                  // A
  if (mask & 0x02) graphics_fill_rect(ctx, GRect(x + w - t, y + 1, t, half_h - 1), 1, GCornersAll);     // B
  if (mask & 0x04) graphics_fill_rect(ctx, GRect(x + w - t, y + half_h, t, half_h - 1), 1, GCornersAll);// C
  if (mask & 0x08) graphics_fill_rect(ctx, GRect(x + 1, y + h - t, w - 2, t), 1, GCornersAll);          // D
  if (mask & 0x10) graphics_fill_rect(ctx, GRect(x, y + half_h, t, half_h - 1), 1, GCornersAll);        // E
  if (mask & 0x20) graphics_fill_rect(ctx, GRect(x, y + 1, t, half_h - 1), 1, GCornersAll);             // F
  if (mask & 0x40) graphics_fill_rect(ctx, GRect(x + 1, y + half_h - t / 2, w - 2, t), 1, GCornersAll); // G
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
  int char_w = (box.size.w - total_gaps) / count;
  if (char_w < 4) char_w = 4;
  int char_h = box.size.h;
  if (char_h > char_w * 2) char_h = char_w * 2;

  int total_w = count * char_w + total_gaps;
  int start_x = box.origin.x + (box.size.w - total_w) / 2;
  int start_y = box.origin.y + (box.size.h - char_h) / 2;

  for (int i = 0; i < count; i++) {
    GRect cell = GRect(start_x + i * (char_w + gap), start_y, char_w, char_h);
    if (style == FONT_DOT_MATRIX) {
      draw_dot_glyph(ctx, glyphs[i], cell, color);
    } else {
      draw_lcd_glyph(ctx, glyphs[i], cell, color);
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

void render_edge_clock(GContext *ctx, GRect bounds, EdgeClockPos pos, GColor color, ClockFormat format) {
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

  GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  int len = (int)strlen(buf);

#if defined(PBL_ROUND)
  // Follow the circular screen rim with per-character polar placement and clear backing
  GPoint center = grect_center_point(&bounds);
  int radius = (bounds.size.w / 2) - 10;
  // Clear a small arc notch so the clock cleanly interrupts the timer rings
  int32_t notch_center = (pos == CLOCK_POS_TOP) ? 0 : TRIG_MAX_ANGLE / 2;
  int32_t notch_span = (TRIG_MAX_ANGLE * 26) / 360;
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_radial(ctx, grect_inset(bounds, GEdgeInsets(0)), GOvalScaleModeFitCircle, 24,
                       notch_center - notch_span, notch_center + notch_span);

  graphics_context_set_text_color(ctx, color);
  int32_t step_angle = (TRIG_MAX_ANGLE * 7) / 360;
  int32_t start_angle = notch_center - ((len - 1) * step_angle) / 2;
  if (pos == CLOCK_POS_BOTTOM) {
    start_angle = notch_center + ((len - 1) * step_angle) / 2;
    step_angle = -step_angle;
  }

  char ch[2] = {0, 0};
  for (int i = 0; i < len; i++) {
    ch[0] = buf[i];
    int32_t a = start_angle + i * step_angle;
    int x = center.x + (sin_lookup(a) * radius) / TRIG_MAX_RATIO - 5;
    int y = center.y - (cos_lookup(a) * radius) / TRIG_MAX_RATIO - 8;
    graphics_draw_text(ctx, ch, font, GRect(x, y, 12, 16), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }
#else
  // Rectangular Emery display: hug top or bottom edge and break the perimeter box
  int box_w = 46;
  int box_h = 18;
  int x = (bounds.size.w - box_w) / 2;
  int y = (pos == CLOCK_POS_TOP) ? 1 : (bounds.size.h - box_h - 1);
  GRect notch = GRect(x, y, box_w, box_h);
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, notch, 2, GCornersAll);
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, buf, font, GRect(x, y - 2, box_w, box_h + 2), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
#endif
}
