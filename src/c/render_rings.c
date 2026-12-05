#include "timertime.h"

static int32_t get_start_angle(RingStartPos pos) {
  switch (pos) {
    case RING_START_TOP:    return 0;
    case RING_START_RIGHT:  return TRIG_MAX_ANGLE / 4;
    case RING_START_BOTTOM: return TRIG_MAX_ANGLE / 2;
    case RING_START_LEFT:   return (3 * TRIG_MAX_ANGLE) / 4;
    default:                return 0;
  }
}

#if defined(PBL_ROUND)
static void draw_round_timer_ring(GContext *ctx, GRect ring_rect, int thickness, float progress, RingStartPos start_pos, RingDirection dir, GColor color) {
  // 1. Hollow outline base (1px outer and inner border in original color)
  graphics_context_set_fill_color(ctx, color);
  graphics_fill_radial(ctx, ring_rect, GOvalScaleModeFitCircle, 1, 0, TRIG_MAX_ANGLE);
  GRect inner_outline = grect_inset(ring_rect, GEdgeInsets(thickness - 1));
  if (inner_outline.size.w > 4 && inner_outline.size.h > 4) {
    graphics_fill_radial(ctx, inner_outline, GOvalScaleModeFitCircle, 1, 0, TRIG_MAX_ANGLE);
  }

  // 2. Filled portion representing remaining time
  if (progress <= 0.001f) return;
  int32_t span = (int32_t)(progress * TRIG_MAX_ANGLE);
  int32_t start = get_start_angle(start_pos);
  int32_t a_start, a_end;
  if (dir == RING_DIR_CW) {
    a_start = start;
    a_end = start + span;
  } else {
    a_start = start - span;
    a_end = start;
  }
  graphics_fill_radial(ctx, ring_rect, GOvalScaleModeFitCircle, thickness, a_start, a_end);
}
#else
// Rectangular Pebble Time 2 (emery): perimeter rounded-box fill -> hollow outline
static GPoint perimeter_point_at_fraction(GRect r, float frac, RingStartPos start_pos, RingDirection dir) {
  float offset = 0.0f;
  switch (start_pos) {
    case RING_START_TOP:    offset = 0.0f; break;
    case RING_START_RIGHT:  offset = 0.25f; break;
    case RING_START_BOTTOM: offset = 0.50f; break;
    case RING_START_LEFT:   offset = 0.75f; break;
  }
  float f = (dir == RING_DIR_CW) ? (offset + frac) : (offset - frac);
  while (f < 0.0f) f += 1.0f;
  while (f >= 1.0f) f -= 1.0f;

  // Map 0..1 around perimeter starting at top-center (0.0)
  int cx = r.origin.x + r.size.w / 2;
  int cy = r.origin.y + r.size.h / 2;
  int x0 = r.origin.x;
  int y0 = r.origin.y;
  int x1 = r.origin.x + r.size.w;
  int y1 = r.origin.y + r.size.h;

  if (f < 0.125f) {
    float t = f / 0.125f;
    return GPoint(cx + (int)(t * (x1 - cx)), y0);
  } else if (f < 0.375f) {
    float t = (f - 0.125f) / 0.25f;
    return GPoint(x1, y0 + (int)(t * (y1 - y0)));
  } else if (f < 0.625f) {
    float t = (f - 0.375f) / 0.25f;
    return GPoint(x1 - (int)(t * (x1 - x0)), y1);
  } else if (f < 0.875f) {
    float t = (f - 0.625f) / 0.25f;
    return GPoint(x0, y1 - (int)(t * (y1 - y0)));
  } else {
    float t = (f - 0.875f) / 0.125f;
    return GPoint(x0 + (int)(t * (cx - x0)), y0);
  }
}

static void draw_rect_timer_box(GContext *ctx, GRect box_rect, int thickness, float progress, RingStartPos start_pos, RingDirection dir, GColor color) {
  // 1. Hollow outline base
  graphics_context_set_stroke_color(ctx, color);
  graphics_draw_round_rect(ctx, box_rect, 8);
  GRect inner_box = grect_inset(box_rect, GEdgeInsets(thickness - 1));
  if (inner_box.size.w > 4 && inner_box.size.h > 4) {
    graphics_draw_round_rect(ctx, inner_box, 6);
  }

  // 2. Filled segments along perimeter
  if (progress <= 0.001f) return;
  graphics_context_set_fill_color(ctx, color);
  int steps = (int)(progress * 120.0f);
  if (steps < 1) steps = 1;
  int half_t = thickness / 2;
  if (half_t < 1) half_t = 1;
  GRect inset_path = grect_inset(box_rect, GEdgeInsets(half_t));
  for (int s = 0; s <= steps; s++) {
    float frac = (float)s / 120.0f;
    GPoint pt = perimeter_point_at_fraction(inset_path, frac, start_pos, dir);
    graphics_fill_rect(ctx, GRect(pt.x - half_t, pt.y - half_t, thickness, thickness), 1, GCornersAll);
  }
}
#endif

void render_active_rings(GContext *ctx, GRect bounds, const ActiveTimer *active, int active_count, const AppSettings *settings, time_t now, uint32_t preview_sec, uint8_t preview_color_idx, bool has_preview) {
  int total_rings = active_count + (has_preview ? 1 : 0);
  if (total_rings <= 0) return;

  // Divide the available band among running timers with 1-2px gap
  const int total_band_px = TIMER_RING_BAND_PX;
  const int gap_px = (total_rings > 4) ? 1 : 2;
  int ring_thickness = (total_band_px - (total_rings - 1) * gap_px) / total_rings;
  if (ring_thickness < 3) ring_thickness = 3;

  int current_inset = 2;

  for (int i = 0; i < active_count; i++) {
    uint32_t rem = 0;
    if (active[i].is_paused) {
      rem = active[i].paused_rem_sec;
    } else if (active[i].target_ts > now) {
      rem = (uint32_t)(active[i].target_ts - now);
    }
    float progress = (active[i].total_sec > 0) ? ((float)rem / (float)active[i].total_sec) : 0.0f;
    if (progress > 1.0f) progress = 1.0f;

    GRect r = grect_inset(bounds, GEdgeInsets(current_inset));
    GColor col = palette_get_color(settings, active[i].color_idx);

#if defined(PBL_ROUND)
    draw_round_timer_ring(ctx, r, ring_thickness, progress, (RingStartPos)settings->ring_start, (RingDirection)settings->ring_dir, col);
#else
    draw_rect_timer_box(ctx, r, ring_thickness, progress, (RingStartPos)settings->ring_start, (RingDirection)settings->ring_dir, col);
#endif
    current_inset += ring_thickness + gap_px;
  }

  // Optional inner preview ring when creating/editing a timer
  if (has_preview) {
    GRect r = grect_inset(bounds, GEdgeInsets(current_inset));
    GColor col = palette_get_color(settings, preview_color_idx);
    float prog = (preview_sec > 0) ? 1.0f : 0.0f;
#if defined(PBL_ROUND)
    draw_round_timer_ring(ctx, r, ring_thickness, prog, (RingStartPos)settings->ring_start, (RingDirection)settings->ring_dir, col);
#else
    draw_rect_timer_box(ctx, r, ring_thickness, prog, (RingStartPos)settings->ring_start, (RingDirection)settings->ring_dir, col);
#endif
  }
}
