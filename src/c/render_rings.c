#include "timertime.h"
#include <math.h>
#include <stdlib.h>

static int32_t get_start_angle(RingStartPos pos) {
  switch (pos) {
    case RING_START_TOP:    return 0;
    case RING_START_RIGHT:  return TRIG_MAX_ANGLE / 4;
    case RING_START_BOTTOM: return TRIG_MAX_ANGLE / 2;
    case RING_START_LEFT:   return (3 * TRIG_MAX_ANGLE) / 4;
    default:                return 0;
  }
}

static GColor ring_dither_contrast(const RingMask *ring) {
  return ring->dither_style == RING_DITHER_WHITE ? GColorWhite : GColorBlack;
}

static bool ring_dither_uses_color(int x, int y, uint8_t percent) {
  static const uint8_t bayer[8][8] = {
    { 0, 32,  8, 40,  2, 34, 10, 42 },
    {48, 16, 56, 24, 50, 18, 58, 26 },
    {12, 44,  4, 36, 14, 46,  6, 38 },
    {60, 28, 52, 20, 62, 30, 54, 22 },
    { 3, 35, 11, 43,  1, 33,  9, 41 },
    {51, 19, 59, 27, 49, 17, 57, 25 },
    {15, 47,  7, 39, 13, 45,  5, 37 },
    {63, 31, 55, 23, 61, 29, 53, 21 }
  };
  return bayer[y & 7][x & 7] * 100 < percent * 64;
}

static GColor ring_dither_color(const RingMask *ring, int x, int y) {
  return ring_dither_uses_color(x, y, ring->dither_percent)
    ? ring->color : ring_dither_contrast(ring);
}

static int ring_effective_border_width(const RingMask *ring) {
  int width = (ring->border_width * ring->thickness + TIMER_RING_BAND_PX / 2) /
              TIMER_RING_BAND_PX;
  if (width < 1) width = 1;
  if (width > ring->thickness) width = ring->thickness;
  return width;
}

#if defined(PBL_ROUND)
static bool round_ring_progress_covers_point(const RingMask *ring, GPoint point);

static void draw_round_dither_track_range(GContext *ctx, const RingMask *ring,
                                          int center_x, int center_y, int dy,
                                          int start_x, int end_x,
                                          int inner_dither_radius,
                                          int outer_dither_radius,
                                          int inner_radius_squared,
                                          int outer_radius_squared) {
  for (int x = start_x; x <= end_x; x++) {
    int dx = x - center_x;
    int distance_squared = dx * dx + dy * dy;
    bool in_dither_area = inner_dither_radius < outer_dither_radius &&
      distance_squared <= outer_radius_squared &&
      (inner_dither_radius <= 0 || distance_squared >= inner_radius_squared);
    bool in_progress = in_dither_area &&
      round_ring_progress_covers_point(ring, GPoint(x, center_y + dy));
    GColor color = in_dither_area && !in_progress
      ? ring_dither_color(ring, x, center_y + dy) : ring->color;
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_rect(ctx, GRect(x, center_y + dy, 1, 1), 0, GCornerNone);
  }
}

static void draw_round_dither_track(GContext *ctx, const RingMask *ring) {
  int diameter = ring->rect.size.w < ring->rect.size.h ? ring->rect.size.w : ring->rect.size.h;
  int radius = diameter / 2;
  int inner_ring_radius = radius - ring->thickness;
  int border_width = ring_effective_border_width(ring);
  int outer_dither_radius = radius - border_width;
  int inner_dither_radius = radius - ring->thickness + border_width;
  int center_x = ring->rect.origin.x + ring->rect.size.w / 2;
  int center_y = ring->rect.origin.y + ring->rect.size.h / 2;
  int ring_radius_squared = radius * radius;
  int inner_ring_radius_squared = inner_ring_radius * inner_ring_radius;
  int outer_dither_radius_squared = outer_dither_radius * outer_dither_radius;
  int inner_radius_squared = inner_dither_radius * inner_dither_radius;

  for (int y = center_y - radius; y <= center_y + radius; y++) {
    int dy = y - center_y;
    int row_squared = ring_radius_squared - dy * dy;
    if (row_squared < 0) continue;
    int outer_dx = (int)sqrtf((float)row_squared);
    int inner_dx = -1;
    int inner_row_squared = inner_ring_radius_squared - dy * dy;
    if (inner_ring_radius > 0 && inner_row_squared > 0) {
      inner_dx = (int)ceilf(sqrtf((float)inner_row_squared));
    }
    if (inner_dx < 0) {
      draw_round_dither_track_range(ctx, ring, center_x, center_y, dy,
                                    center_x - outer_dx, center_x + outer_dx,
                                    inner_dither_radius, outer_dither_radius,
                                    inner_radius_squared, outer_dither_radius_squared);
    } else {
      draw_round_dither_track_range(ctx, ring, center_x, center_y, dy,
                                    center_x - outer_dx, center_x - inner_dx,
                                    inner_dither_radius, outer_dither_radius,
                                    inner_radius_squared, outer_dither_radius_squared);
      draw_round_dither_track_range(ctx, ring, center_x, center_y, dy,
                                    center_x + inner_dx, center_x + outer_dx,
                                    inner_dither_radius, outer_dither_radius,
                                    inner_radius_squared, outer_dither_radius_squared);
    }
  }
}

static void draw_round_timer_ring(GContext *ctx, const RingMask *ring) {
  // 1. Draw the track in one pass so redraws cannot expose a temporary solid fill.
  draw_round_dither_track(ctx, ring);

  // 2. Solid outer and inner borders
  int border_width = ring_effective_border_width(ring);
  graphics_context_set_fill_color(ctx, ring->color);
  graphics_fill_radial(ctx, ring->rect, GOvalScaleModeFitCircle, border_width, 0, TRIG_MAX_ANGLE);
  int inner_inset = ring->thickness - border_width;
  if (inner_inset < 0) inner_inset = 0;
  GRect inner_outline = grect_inset(ring->rect, GEdgeInsets(inner_inset));
  if (inner_outline.size.w > 4 && inner_outline.size.h > 4) {
    graphics_fill_radial(ctx, inner_outline, GOvalScaleModeFitCircle, border_width, 0, TRIG_MAX_ANGLE);
  }

  // 3. Filled portion representing remaining time
  if (ring->progress <= 0.001f) return;
  int32_t span = (int32_t)(ring->progress * TRIG_MAX_ANGLE);
  int32_t start = get_start_angle(ring->start_pos);
  int32_t a_start, a_end;
  if (ring->direction == RING_DIR_CW) {
    a_start = start;
    a_end = start + span;
  } else {
    a_start = start - span;
    a_end = start;
  }
  graphics_fill_radial(ctx, ring->rect, GOvalScaleModeFitCircle, ring->thickness, a_start, a_end);
}
#else
// Rectangular Pebble Time 2 (emery): perimeter rounded-box fill -> hollow outline
static bool round_rect_contains(GRect rect, int radius, GPoint point) {
  int left = rect.origin.x;
  int top = rect.origin.y;
  int right = left + rect.size.w - 1;
  int bottom = top + rect.size.h - 1;
  if (point.x < left || point.x > right || point.y < top || point.y > bottom) return false;
  if (radius * 2 > rect.size.w) radius = rect.size.w / 2;
  if (radius * 2 > rect.size.h) radius = rect.size.h / 2;
  int center_x = point.x < left + radius ? left + radius :
                 (point.x > right - radius ? right - radius : point.x);
  int center_y = point.y < top + radius ? top + radius :
                 (point.y > bottom - radius ? bottom - radius : point.y);
  int dx = point.x - center_x;
  int dy = point.y - center_y;
  return dx * dx + dy * dy <= radius * radius;
}

static bool round_rect_row_bounds(GRect rect, int radius, int y,
                                 int *start_x, int *end_x) {
  int left = rect.origin.x;
  int top = rect.origin.y;
  int right = left + rect.size.w - 1;
  int bottom = top + rect.size.h - 1;
  if (rect.size.w <= 0 || rect.size.h <= 0 || y < top || y > bottom) return false;
  if (radius * 2 > rect.size.w) radius = rect.size.w / 2;
  if (radius * 2 > rect.size.h) radius = rect.size.h / 2;

  int center_y = y < top + radius ? top + radius :
                 (y > bottom - radius ? bottom - radius : y);
  int dy = y - center_y;
  int row_squared = radius * radius - dy * dy;
  if (row_squared < 0) return false;
  int extent = (int)sqrtf((float)row_squared);
  *start_x = left + radius - extent;
  *end_x = right - radius + extent;
  if (*start_x < left) *start_x = left;
  if (*end_x > right) *end_x = right;
  return *start_x <= *end_x;
}

static bool rect_ring_track_covers_point(const RingMask *ring, GPoint point) {
  int border_width = ring_effective_border_width(ring);
  int inner_inset = ring->thickness - border_width;
  GRect outer = grect_inset(ring->rect, GEdgeInsets(border_width));
  GRect inner = grect_inset(ring->rect, GEdgeInsets(inner_inset));
  return outer.size.w > 4 && outer.size.h > 4 &&
         round_rect_contains(outer, 8 - border_width, point) &&
         (inner.size.w <= 4 || inner.size.h <= 4 ||
          !round_rect_contains(inner, 6, point));
}

static bool rect_ring_progress_covers(const RingMask *ring, GPoint point);

static void draw_rect_dither_track_range(GContext *ctx, const RingMask *ring,
                                        int y, int start_x, int end_x) {
  for (int x = start_x; x <= end_x; x++) {
    GPoint point = GPoint(x, y);
    bool in_dither_area = rect_ring_track_covers_point(ring, point);
    bool in_progress = in_dither_area && rect_ring_progress_covers(ring, point);
    GColor color = in_dither_area && !in_progress
      ? ring_dither_color(ring, x, y) : ring->color;
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_rect(ctx, GRect(x, y, 1, 1), 0, GCornerNone);
  }
}

static void draw_rect_dither_track(GContext *ctx, const RingMask *ring) {
  GRect inner = grect_inset(ring->rect,
                            GEdgeInsets(ring->thickness - 1));
  bool has_inner = inner.size.w > 4 && inner.size.h > 4;
  int top = ring->rect.origin.y;
  int bottom = top + ring->rect.size.h;
  for (int y = top; y < bottom; y++) {
    int outer_start;
    int outer_end;
    if (!round_rect_row_bounds(ring->rect, 8, y, &outer_start, &outer_end)) continue;

    int inner_start;
    int inner_end;
    if (!has_inner ||
        !round_rect_row_bounds(inner, 6, y, &inner_start, &inner_end)) {
      draw_rect_dither_track_range(ctx, ring, y, outer_start, outer_end);
      continue;
    }

    draw_rect_dither_track_range(ctx, ring, y, outer_start, inner_start - 1);
    draw_rect_dither_track_range(ctx, ring, y, inner_end + 1, outer_end);
  }
}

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

static void draw_rect_timer_box(GContext *ctx, const RingMask *ring) {
  // 1. Hollow outline base
  draw_rect_dither_track(ctx, ring);
  graphics_context_set_stroke_color(ctx, ring->color);
  int border_width = ring_effective_border_width(ring);
  for (int i = 0; i < border_width; i++) {
    GRect border = grect_inset(ring->rect, GEdgeInsets(i));
    graphics_draw_round_rect(ctx, border, 8 - i);
  }
  int inner_inset = ring->thickness - border_width;
  if (inner_inset < 0) inner_inset = 0;
  GRect inner_box = grect_inset(ring->rect, GEdgeInsets(inner_inset));
  if (inner_box.size.w > 4 && inner_box.size.h > 4) {
    for (int i = 0; i < border_width; i++) {
      GRect border = grect_inset(inner_box, GEdgeInsets(i));
      graphics_draw_round_rect(ctx, border, 6 - i);
    }
  }

  // 2. Filled segments along perimeter
  if (ring->progress <= 0.001f) return;
  graphics_context_set_fill_color(ctx, ring->color);
  int steps = (int)(ring->progress * 120.0f);
  if (steps < 1) steps = 1;
  int half_t = ring->thickness / 2;
  if (half_t < 1) half_t = 1;
  GRect inset_path = grect_inset(ring->rect, GEdgeInsets(half_t));
  for (int s = 0; s <= steps; s++) {
    float frac = (float)s / 120.0f;
    GPoint pt = perimeter_point_at_fraction(inset_path, frac, ring->start_pos, ring->direction);
    graphics_fill_rect(ctx, GRect(pt.x - half_t, pt.y - half_t, ring->thickness, ring->thickness), 1, GCornersAll);
  }
}
#endif

static uint32_t ring_time_remaining(const ActiveTimer *timer, time_t now) {
  if (timer->is_paused) return timer->paused_rem_sec;
  return timer->target_ts > now ? (uint32_t)(timer->target_ts - now) : 0;
}

static void get_ring_layout(int total_rings, int *ring_thickness, int *gap_px) {
  if (total_rings <= 0) {
    *ring_thickness = 0;
    *gap_px = 0;
    return;
  }
  const int total_band_px = TIMER_RING_BAND_PX;
  *gap_px = total_rings > 4 ? 1 : 2;
  *ring_thickness = (total_band_px - (total_rings - 1) * *gap_px) / total_rings;
  if (*ring_thickness < 3) *ring_thickness = 3;
}

GRect render_rings_get_inner_bounds(GRect bounds, int active_count, bool has_preview) {
  if (active_count < 0) active_count = 0;
  if (active_count > MAX_ACTIVE_TIMERS) active_count = MAX_ACTIVE_TIMERS;
  int total_rings = active_count + (has_preview ? 1 : 0);
  if (total_rings <= 0) return bounds;

  int ring_thickness;
  int gap_px;
  get_ring_layout(total_rings, &ring_thickness, &gap_px);
  int last_ring_inset = 2 + (total_rings - 1) * (ring_thickness + gap_px);
  int content_inset = last_ring_inset + ring_thickness + 2;
  return grect_inset(bounds, GEdgeInsets(content_inset));
}

typedef struct {
  const ActiveTimer *timer;
  uint32_t remaining;
  float percent_complete;
} RingOrderEntry;

void render_rings_prepare_mask(GRect bounds, const ActiveTimer *active, int active_count,
                               const AppSettings *settings, RingOrder order,
                               RingSortMetric metric,
                               RingDitherStyle dither_style, uint8_t dither_percent,
                               uint8_t border_width,
                               time_t now, uint32_t preview_sec,
                               uint8_t preview_color_idx, bool has_preview, RingMaskState *mask) {
  mask->count = 0;
  if (active_count < 0) active_count = 0;
  if (active_count > MAX_ACTIVE_TIMERS) active_count = MAX_ACTIVE_TIMERS;

  RingOrderEntry ordered[MAX_ACTIVE_TIMERS];
  for (int i = 0; i < active_count; i++) {
    ordered[i].timer = &active[i];
    ordered[i].remaining = ring_time_remaining(&active[i], now);
    uint32_t bounded_remaining = ordered[i].remaining;
    if (bounded_remaining > active[i].total_sec) {
      bounded_remaining = active[i].total_sec;
    }
    ordered[i].percent_complete = active[i].total_sec > 0
      ? 100.0f * (active[i].total_sec - bounded_remaining) / active[i].total_sec
      : 0.0f;
  }

  // Use one time snapshot so ring placement is independent of timer-list order.
  for (int i = 1; i < active_count; i++) {
    RingOrderEntry entry = ordered[i];
    int j = i - 1;
    while (j >= 0) {
      bool previous_greater;
      bool equal;
      if (metric == RING_SORT_TIME_LEFT) {
        previous_greater = ordered[j].remaining > entry.remaining;
        equal = ordered[j].remaining == entry.remaining;
      } else if (metric == RING_SORT_FULL_LENGTH) {
        previous_greater = ordered[j].timer->total_sec > entry.timer->total_sec;
        equal = ordered[j].timer->total_sec == entry.timer->total_sec;
      } else {
        previous_greater = ordered[j].percent_complete > entry.percent_complete;
        equal = ordered[j].percent_complete == entry.percent_complete;
      }
      bool move_previous = !equal && (order == RING_ORDER_ASCENDING
        ? previous_greater
        : !previous_greater);
      if (!move_previous) break;
      ordered[j + 1] = ordered[j];
      j--;
    }
    ordered[j + 1] = entry;
  }

  int total_rings = active_count + (has_preview ? 1 : 0);
  if (total_rings <= 0) return;

  int ring_thickness;
  int gap_px;
  get_ring_layout(total_rings, &ring_thickness, &gap_px);

  int current_inset = 2;
  for (int i = 0; i < active_count; i++) {
    const ActiveTimer *timer = ordered[i].timer;
    uint32_t rem = ordered[i].remaining;
    float progress = (timer->total_sec > 0) ? ((float)rem / (float)timer->total_sec) : 0.0f;
    if (progress > 1.0f) progress = 1.0f;

    RingMask *ring = &mask->rings[mask->count++];
    ring->rect = grect_inset(bounds, GEdgeInsets(current_inset));
    ring->thickness = ring_thickness;
    ring->progress = progress;
    ring->start_pos = (RingStartPos)settings->ring_start;
    ring->direction = (RingDirection)settings->ring_dir;
    ring->dither_style = dither_style;
    ring->dither_percent = dither_percent;
    ring->border_width = border_width;
    ring->color = palette_get_color(settings, timer->color_idx);
    current_inset += ring_thickness + gap_px;
  }

  if (has_preview) {
    RingMask *ring = &mask->rings[mask->count++];
    ring->rect = grect_inset(bounds, GEdgeInsets(current_inset));
    ring->thickness = ring_thickness;
    ring->progress = (preview_sec > 0) ? 1.0f : 0.0f;
    ring->start_pos = (RingStartPos)settings->ring_start;
    ring->direction = (RingDirection)settings->ring_dir;
    ring->dither_style = dither_style;
    ring->dither_percent = dither_percent;
    ring->border_width = border_width;
    ring->color = palette_get_color(settings, preview_color_idx);
  }
}

#if defined(PBL_ROUND)
static bool round_ring_track_covers_point(const RingMask *ring, GPoint point) {
  int diameter = ring->rect.size.w < ring->rect.size.h ? ring->rect.size.w : ring->rect.size.h;
  int radius = diameter / 2;
  int border_width = ring_effective_border_width(ring);
  int outer_dither_radius = radius - border_width;
  int inner_dither_radius = radius - ring->thickness + border_width;
  if (inner_dither_radius >= outer_dither_radius) return false;
  int center_x = ring->rect.origin.x + ring->rect.size.w / 2;
  int center_y = ring->rect.origin.y + ring->rect.size.h / 2;
  int dx = point.x - center_x;
  int dy = point.y - center_y;
  int distance_squared = dx * dx + dy * dy;
  return distance_squared <= outer_dither_radius * outer_dither_radius &&
         (inner_dither_radius <= 0 ||
          distance_squared >= inner_dither_radius * inner_dither_radius);
}

static bool round_ring_covers_point(const RingMask *ring, GPoint point) {
  int diameter = ring->rect.size.w < ring->rect.size.h ? ring->rect.size.w : ring->rect.size.h;
  int radius = diameter / 2;
  int center_x = ring->rect.origin.x + ring->rect.size.w / 2;
  int center_y = ring->rect.origin.y + ring->rect.size.h / 2;
  int dx = point.x - center_x;
  int dy = point.y - center_y;
  int distance_squared = dx * dx + dy * dy;
  int outer_radius_squared = radius * radius;
  int border_width = ring_effective_border_width(ring);
  int outer_border_inner_radius = radius - border_width;
  int inner_outline_radius = radius - ring->thickness + border_width;

  if ((outer_border_inner_radius > 0 &&
       distance_squared <= outer_radius_squared &&
       distance_squared >= outer_border_inner_radius * outer_border_inner_radius) ||
      (inner_outline_radius > 0 &&
       distance_squared <= inner_outline_radius * inner_outline_radius &&
       (inner_outline_radius <= border_width ||
        distance_squared >= (inner_outline_radius - border_width) *
                            (inner_outline_radius - border_width)))) {
    return true;
  }
  return round_ring_progress_covers_point(ring, point);
}

static bool round_ring_progress_covers_point(const RingMask *ring, GPoint point) {
  int diameter = ring->rect.size.w < ring->rect.size.h ? ring->rect.size.w : ring->rect.size.h;
  int radius = diameter / 2;
  int center_x = ring->rect.origin.x + ring->rect.size.w / 2;
  int center_y = ring->rect.origin.y + ring->rect.size.h / 2;
  int dx = point.x - center_x;
  int dy = point.y - center_y;
  int distance_squared = dx * dx + dy * dy;
  int outer_radius_squared = radius * radius;
  if (ring->progress <= 0.001f || distance_squared > outer_radius_squared) return false;
  int inner_radius = radius - ring->thickness;
  if (inner_radius > 0 && distance_squared < inner_radius * inner_radius) return false;

  int32_t angle = atan2_lookup(dx, -dy);
  while (angle < 0) angle += TRIG_MAX_ANGLE;
  while (angle >= TRIG_MAX_ANGLE) angle -= TRIG_MAX_ANGLE;
  int32_t start = get_start_angle(ring->start_pos);
  int32_t span = (int32_t)(ring->progress * TRIG_MAX_ANGLE);
  int32_t offset = ring->direction == RING_DIR_CW ?
    angle - start : start - angle;
  while (offset < 0) offset += TRIG_MAX_ANGLE;
  while (offset >= TRIG_MAX_ANGLE) offset -= TRIG_MAX_ANGLE;
  return offset <= span;
}
#else
static bool round_rect_outline_covers(GRect rect, int radius, GPoint point) {
  int left = rect.origin.x;
  int top = rect.origin.y;
  int right = left + rect.size.w - 1;
  int bottom = top + rect.size.h - 1;
  if (point.x < left || point.x > right || point.y < top || point.y > bottom) return false;
  if (radius * 2 > rect.size.w) radius = rect.size.w / 2;
  if (radius * 2 > rect.size.h) radius = rect.size.h / 2;

  if (((point.y == top || point.y == bottom) &&
       point.x >= left + radius && point.x <= right - radius) ||
      ((point.x == left || point.x == right) &&
       point.y >= top + radius && point.y <= bottom - radius)) {
    return true;
  }

  int center_x = point.x < left + radius ? left + radius : right - radius;
  int center_y = point.y < top + radius ? top + radius : bottom - radius;
  int dx = point.x - center_x;
  int dy = point.y - center_y;
  int distance_squared = dx * dx + dy * dy;
  int radius_squared = radius * radius;
  return distance_squared >= radius_squared - radius &&
         distance_squared <= radius_squared + radius;
}

static float start_fraction(RingStartPos start_pos) {
  switch (start_pos) {
    case RING_START_RIGHT: return 0.25f;
    case RING_START_BOTTOM: return 0.5f;
    case RING_START_LEFT: return 0.75f;
    default: return 0.0f;
  }
}

static bool progress_path_segment_covers(GPoint point, int x0, int y0, int x1, int y1,
                                         float fraction_start, float fraction_span,
                                         const RingMask *ring, int half_thickness) {
  int nearest_x = x0;
  int nearest_y = y0;
  float position = 0.0f;
  if (y0 == y1) {
    int low = x0 < x1 ? x0 : x1;
    int high = x0 > x1 ? x0 : x1;
    nearest_x = point.x < low ? low : (point.x > high ? high : point.x);
    position = x1 == x0 ? 0.0f : (float)(nearest_x - x0) / (float)(x1 - x0);
  } else {
    int low = y0 < y1 ? y0 : y1;
    int high = y0 > y1 ? y0 : y1;
    nearest_y = point.y < low ? low : (point.y > high ? high : point.y);
    position = y1 == y0 ? 0.0f : (float)(nearest_y - y0) / (float)(y1 - y0);
  }
  if (abs(point.x - nearest_x) > half_thickness ||
      abs(point.y - nearest_y) > half_thickness) return false;

  float path_fraction = fraction_start + fraction_span * position;
  float relative = ring->direction == RING_DIR_CW ?
    path_fraction - start_fraction(ring->start_pos) :
    start_fraction(ring->start_pos) - path_fraction;
  while (relative < 0.0f) relative += 1.0f;
  while (relative >= 1.0f) relative -= 1.0f;
  return relative <= ring->progress + (1.0f / 120.0f);
}

static bool rect_ring_progress_covers(const RingMask *ring, GPoint point) {
  if (ring->progress <= 0.001f) return false;
  int half_thickness = ring->thickness / 2;
  if (half_thickness < 1) half_thickness = 1;
  GRect path = grect_inset(ring->rect, GEdgeInsets(half_thickness));
  int center_x = path.origin.x + path.size.w / 2;
  int x0 = path.origin.x;
  int y0 = path.origin.y;
  int x1 = path.origin.x + path.size.w;
  int y1 = path.origin.y + path.size.h;
  return progress_path_segment_covers(point, center_x, y0, x1, y0, 0.0f, 0.125f,
                                      ring, half_thickness) ||
         progress_path_segment_covers(point, x1, y0, x1, y1, 0.125f, 0.25f,
                                      ring, half_thickness) ||
         progress_path_segment_covers(point, x1, y1, x0, y1, 0.375f, 0.25f,
                                      ring, half_thickness) ||
         progress_path_segment_covers(point, x0, y1, x0, y0, 0.625f, 0.25f,
                                      ring, half_thickness) ||
         progress_path_segment_covers(point, x0, y0, center_x, y0, 0.875f, 0.125f,
                                      ring, half_thickness);
}

static bool rect_ring_covers_point(const RingMask *ring, GPoint point) {
  int border_width = ring_effective_border_width(ring);
  for (int i = 0; i < border_width; i++) {
    GRect outer = grect_inset(ring->rect, GEdgeInsets(i));
    if (round_rect_outline_covers(outer, 8 - i, point)) return true;
  }
  int inner_inset = ring->thickness - border_width;
  if (inner_inset < 0) inner_inset = 0;
  GRect inner = grect_inset(ring->rect, GEdgeInsets(inner_inset));
  if (inner.size.w > 4 && inner.size.h > 4) {
    for (int i = 0; i < border_width; i++) {
      GRect border = grect_inset(inner, GEdgeInsets(i));
      if (round_rect_outline_covers(border, 6 - i, point)) return true;
    }
  }
  return rect_ring_progress_covers(ring, point);
}
#endif

GColor render_rings_color_at_point(const RingMaskState *mask, GPoint point) {
  GColor color = GColorBlack;
  for (int i = 0; i < mask->count; i++) {
#if defined(PBL_ROUND)
    bool solid = round_ring_covers_point(&mask->rings[i], point);
    bool track = round_ring_track_covers_point(&mask->rings[i], point);
#else
    bool solid = rect_ring_covers_point(&mask->rings[i], point);
    bool track = rect_ring_track_covers_point(&mask->rings[i], point);
#endif
    if (solid) {
      color = mask->rings[i].color;
    } else if (track) {
      color = ring_dither_color(&mask->rings[i], point.x, point.y);
    }
  }
  return color;
}

void render_active_rings(GContext *ctx, GRect bounds, const ActiveTimer *active, int active_count,
                         const AppSettings *settings, RingOrder order,
                         RingSortMetric metric,
                         RingDitherStyle dither_style, uint8_t dither_percent,
                         uint8_t border_width,
                         time_t now, uint32_t preview_sec,
                         uint8_t preview_color_idx, bool has_preview,
                         RingMaskState *mask) {
  render_rings_prepare_mask(bounds, active, active_count, settings, order, metric, dither_style,
                            dither_percent, border_width,
                            now, preview_sec,
                            preview_color_idx, has_preview, mask);
  for (int i = 0; i < mask->count; i++) {
    const RingMask *ring = &mask->rings[i];
#if defined(PBL_ROUND)
    draw_round_timer_ring(ctx, ring);
#else
    draw_rect_timer_box(ctx, ring);
#endif
  }
}
