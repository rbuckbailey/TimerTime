#include "timertime.h"

static Window *s_main_window;
static Layer *s_canvas_layer;

static AppSettings s_settings;
static ClockFormat s_clock_format = CLOCK_FORMAT_SYSTEM;
static RingOrder s_ring_order = RING_ORDER_DESCENDING;
static RingDitherStyle s_ring_dither_style = RING_DITHER_BLACK;
static uint8_t s_ring_dither_percent = 50;
static uint8_t s_ring_border_width = RING_BORDER_WIDTH_DEFAULT;
static SavedTimer s_saved[MAX_SAVED_TIMERS];
static int s_saved_count = 0;

static ActiveTimer s_active[MAX_ACTIVE_TIMERS];
static int s_active_count = 0;
static uint32_t s_next_timer_id = 1;

static AppScreenState s_screen = SCREEN_SELECT;

// Timer Select state (0 = '+', 1..s_saved_count = saved presets)
static int s_select_index = 0;
static bool s_confirm_delete_preset = false;

// Creator / Editor state
static CreatorField s_creator_field = CREATOR_FIELD_MINUTES;
static int s_edit_hours = 0;
static int s_edit_minutes = 5;
static int s_edit_seconds = 0;
static uint8_t s_edit_color_idx = 0;
static int s_editing_active_idx = -1; // >= 0 if editing an existing running timer
static bool s_show_zero_warning = false;
static bool s_prompt_save_or_once = false;
static uint8_t s_color_flash_ticks = 0;

// Running Screen state
static int s_featured_offset = 0;       // Manual spin offset via UP/DOWN
static uint8_t s_edit_icon_ttl = 0;     // Countdown ticks before pixel-pencil fades out
static bool s_paused_menu_open = false; // Cancel / Delete / Resume overlay

// Alarm banner state
static bool s_alarm_ringing = false;
static bool s_alarm_action_suppress_repeats = false;
static uint8_t s_alarm_color_idx = 0;
static ActiveTimer s_alarm_timer;
static bool s_alarm_timer_valid = false;
static time_t s_alarm_started_at = 0;
static AlarmVibration s_alarm_vibration = ALARM_VIBE_DOUBLE;
static uint8_t s_snooze_minutes = 1;

static uint32_t get_remaining_sec(const ActiveTimer *t, time_t now) {
  if (t->is_paused) return t->paused_rem_sec;
  if (t->target_ts <= now) return 0;
  return (uint32_t)(t->target_ts - now);
}

static void play_alarm_vibration(void) {
  switch (s_alarm_vibration) {
    case ALARM_VIBE_SHORT:
      vibes_short_pulse();
      break;
    case ALARM_VIBE_LONG:
      vibes_long_pulse();
      break;
    case ALARM_VIBE_DOUBLE:
    default:
      vibes_double_pulse();
      break;
  }
}

static void start_alarm(const ActiveTimer *timer, time_t now) {
  s_alarm_timer_valid = timer != NULL;
  if (timer) {
    s_alarm_timer = *timer;
    s_alarm_color_idx = timer->color_idx;
  }
  s_alarm_started_at = now;
  s_alarm_ringing = true;
  play_alarm_vibration();
  if (s_canvas_layer) layer_mark_dirty(s_canvas_layer);
}

static void sort_active_timers_ascending(time_t now) {
  for (int i = 0; i < s_active_count - 1; i++) {
    for (int j = 0; j < s_active_count - i - 1; j++) {
      uint32_t r1 = get_remaining_sec(&s_active[j], now);
      uint32_t r2 = get_remaining_sec(&s_active[j + 1], now);
      if (r1 > r2) {
        ActiveTimer tmp = s_active[j];
        s_active[j] = s_active[j + 1];
        s_active[j + 1] = tmp;
      }
    }
  }
}

static bool duration_exists_in_saved(uint32_t sec) {
  for (int i = 0; i < s_saved_count; i++) {
    if (s_saved[i].duration_sec == sec) return true;
  }
  return false;
}

static void add_or_update_saved_preset(uint32_t sec, uint8_t color_idx) {
  for (int i = 0; i < s_saved_count; i++) {
    if (s_saved[i].duration_sec == sec) {
      s_saved[i].color_idx = color_idx;
      return;
    }
  }
  if (s_saved_count >= MAX_SAVED_TIMERS) {
    s_saved_count = MAX_SAVED_TIMERS - 1;
  }
  int pos = s_saved_count;
  for (int i = 0; i < s_saved_count; i++) {
    if (s_saved[i].duration_sec > sec) {
      pos = i;
      break;
    }
  }
  for (int i = s_saved_count; i > pos; i--) {
    s_saved[i] = s_saved[i - 1];
  }
  s_saved[pos].duration_sec = sec;
  s_saved[pos].color_idx = color_idx;
  s_saved_count++;
}

static void delete_saved_preset(int preset_idx) {
  if (preset_idx < 0 || preset_idx >= s_saved_count) return;
  for (int i = preset_idx; i < s_saved_count - 1; i++) {
    s_saved[i] = s_saved[i + 1];
  }
  s_saved_count--;
  if (s_select_index > s_saved_count) {
    s_select_index = s_saved_count;
  }
  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
}

static void start_timer_instance(uint32_t duration_sec, uint8_t color_idx, bool is_once_only) {
  if (duration_sec == 0) return;
  time_t now = time(NULL);

  if (s_editing_active_idx >= 0 && s_editing_active_idx < s_active_count) {
    ActiveTimer *t = &s_active[s_editing_active_idx];
    t->total_sec = duration_sec;
    t->target_ts = now + duration_sec;
    t->paused_rem_sec = duration_sec;
    t->is_paused = false;
    t->is_once_only = is_once_only;
    t->color_idx = color_idx;
    if (s_settings.pin_threshold_min > 0 && duration_sec >= (uint32_t)s_settings.pin_threshold_min * 60) {
      timeline_send_pin_action(1, t->id, t->target_ts, t->total_sec);
      t->pin_sent = true;
    }
  } else if (s_active_count < MAX_ACTIVE_TIMERS) {
    ActiveTimer *t = &s_active[s_active_count++];
    t->id = s_next_timer_id++;
    t->total_sec = duration_sec;
    t->target_ts = now + duration_sec;
    t->paused_rem_sec = duration_sec;
    t->is_paused = false;
    t->is_once_only = is_once_only;
    t->color_idx = color_idx;
    t->pin_sent = false;

    if (s_settings.pin_threshold_min > 0 && duration_sec >= (uint32_t)s_settings.pin_threshold_min * 60) {
      timeline_send_pin_action(1, t->id, t->target_ts, t->total_sec);
      t->pin_sent = true;
    }
  }

  s_editing_active_idx = -1;
  s_featured_offset = 0;
  s_edit_icon_ttl = 6; // Display pixel-pencil edit button for 6 seconds
  s_paused_menu_open = false;
  s_screen = SCREEN_RUNNING;

  sort_active_timers_ascending(now);
  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
  storage_schedule_next_wakeup(s_active, s_active_count);
  layer_mark_dirty(s_canvas_layer);
}

static void stop_alarm(void) {
  s_alarm_ringing = false;
  s_alarm_timer_valid = false;
  vibes_cancel();
  layer_mark_dirty(s_canvas_layer);
}

static void repeat_alarm_timer(void) {
  if (!s_alarm_timer_valid || s_alarm_timer.total_sec == 0) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Cannot repeat alarm: expired timer data is unavailable");
    stop_alarm();
    return;
  }

  ActiveTimer timer = s_alarm_timer;
  s_alarm_ringing = false;
  s_alarm_timer_valid = false;
  vibes_cancel();
  s_editing_active_idx = -1;
  start_timer_instance(timer.total_sec, timer.color_idx, timer.is_once_only);
}

static void snooze_alarm(bool subtract_response_time) {
  if (!s_alarm_ringing) return;

  uint32_t duration = (uint32_t)s_snooze_minutes * 60;
  if (subtract_response_time) {
    time_t now = time(NULL);
    uint32_t elapsed = now > s_alarm_started_at ?
      (uint32_t)(now - s_alarm_started_at) : 0;
    duration = elapsed >= duration ? 1 : duration - elapsed;
  }

  uint8_t color_idx = s_alarm_color_idx;
  s_alarm_ringing = false;
  s_alarm_timer_valid = false;
  vibes_cancel();
  s_editing_active_idx = -1;
  start_timer_instance(duration, color_idx, true);
}

static void remove_active_timer(int idx) {
  if (idx < 0 || idx >= s_active_count) return;
  if (s_active[idx].pin_sent) {
    timeline_send_pin_action(2, s_active[idx].id, 0, 0);
  }
  if (s_editing_active_idx == idx) {
    s_editing_active_idx = -1;
  } else if (s_editing_active_idx > idx) {
    s_editing_active_idx--;
  }
  for (int i = idx; i < s_active_count - 1; i++) {
    s_active[i] = s_active[i + 1];
  }
  s_active_count--;
  if (s_active_count == 0) {
    s_featured_offset = 0;
    s_paused_menu_open = false;
    s_screen = SCREEN_SELECT;
    s_select_index = 0;
  } else {
    s_featured_offset %= s_active_count;
  }
  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
  storage_schedule_next_wakeup(s_active, s_active_count);
}

static void open_creator_new(void) {
  s_editing_active_idx = -1;
  s_creator_field = CREATOR_FIELD_MINUTES;
  s_edit_hours = 0;
  s_edit_minutes = 5;
  s_edit_seconds = 0;
  s_edit_color_idx = palette_next_available(&s_settings, s_active, s_active_count);
  s_show_zero_warning = false;
  s_prompt_save_or_once = false;
  s_screen = SCREEN_CREATOR;
  layer_mark_dirty(s_canvas_layer);
}

static void open_creator_edit_active(int active_idx) {
  if (active_idx < 0 || active_idx >= s_active_count) return;
  time_t now = time(NULL);
  uint32_t rem = get_remaining_sec(&s_active[active_idx], now);
  s_editing_active_idx = active_idx;
  s_creator_field = CREATOR_FIELD_MINUTES;
  s_edit_hours = rem / 3600;
  s_edit_minutes = (rem % 3600) / 60;
  s_edit_seconds = rem % 60;
  s_edit_color_idx = s_active[active_idx].color_idx;
  s_show_zero_warning = false;
  s_prompt_save_or_once = false;
  s_screen = SCREEN_CREATOR;
  layer_mark_dirty(s_canvas_layer);
}

// --- Drawing Helpers ---

static void format_short_label(uint32_t sec, char *buf, size_t len) {
  if (sec >= 3600) {
    uint32_t h = sec / 3600;
    uint32_t m = (sec % 3600) / 60;
    if (m > 0) snprintf(buf, len, "%luh%lu", (unsigned long)h, (unsigned long)m);
    else snprintf(buf, len, "%luh", (unsigned long)h);
  } else if (sec >= 60) {
    uint32_t m = sec / 60;
    uint32_t s = sec % 60;
    if (s > 0) snprintf(buf, len, "%lu:%02lu", (unsigned long)m, (unsigned long)s);
    else snprintf(buf, len, "%lum", (unsigned long)m);
  } else {
    snprintf(buf, len, "%lus", (unsigned long)sec);
  }
}

static void draw_select_screen(GContext *ctx, GRect bounds) {
  GPoint center = grect_center_point(&bounds);
  int ring_radius = (bounds.size.w < bounds.size.h ? bounds.size.w : bounds.size.h) / 2 - 42;
  if (ring_radius < 36) ring_radius = 36;

  int total_items = s_saved_count + 1; // Index 0 is '+'
  GFont font_item = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  GFont font_sub = fonts_get_system_font(FONT_KEY_GOTHIC_14);

  for (int i = 0; i < total_items; i++) {
    int32_t angle = (TRIG_MAX_ANGLE * i) / total_items;
    int ix = center.x + (sin_lookup(angle) * ring_radius) / TRIG_MAX_RATIO;
    int iy = center.y - (cos_lookup(angle) * ring_radius) / TRIG_MAX_RATIO;

    bool selected = (i == s_select_index);
    GColor item_col = (i == 0) ? GColorWhite : palette_get_color(&s_settings, s_saved[i - 1].color_idx);

    if (selected) {
      graphics_context_set_stroke_color(ctx, item_col);
      graphics_context_set_stroke_width(ctx, 2);
      graphics_draw_circle(ctx, GPoint(ix, iy), 18);
      graphics_context_set_stroke_width(ctx, 1);
    }

    char label[12];
    if (i == 0) {
      snprintf(label, sizeof(label), "+");
    } else {
      format_short_label(s_saved[i - 1].duration_sec, label, sizeof(label));
    }

    graphics_context_set_text_color(ctx, item_col);
    graphics_draw_text(ctx, label, font_item, GRect(ix - 22, iy - 12, 44, 22), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }

  // Center status / prompt
  graphics_context_set_text_color(ctx, GColorLightGray);
  if (s_confirm_delete_preset && s_select_index > 0) {
    graphics_draw_text(ctx, "Delete Preset?\nSEL: Yes  BACK: No", font_sub,
                       GRect(center.x - 52, center.y - 18, 104, 38), GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  } else if (s_active_count > 0) {
    char running_hint[24];
    snprintf(running_hint, sizeof(running_hint), "%d Running\n(SEL to Start)", s_active_count);
    graphics_draw_text(ctx, running_hint, font_sub,
                       GRect(center.x - 48, center.y - 18, 96, 36), GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  } else {
    graphics_draw_text(ctx, s_select_index == 0 ? "New Timer" : "Start Timer", font_sub,
                       GRect(center.x - 45, center.y - 10, 90, 20), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }
}

static void draw_creator_screen(GContext *ctx, GRect bounds) {
  GPoint center = grect_center_point(&bounds);
  GFont font_lbl = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
  GFont font_num = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);

  GColor active_col = palette_get_color(&s_settings, s_edit_color_idx);

  // Field indicator
  const char *field_title = "MINUTES";
  if (s_creator_field == CREATOR_FIELD_HOURS) field_title = "HOURS";
  else if (s_creator_field == CREATOR_FIELD_SECONDS) field_title = "SECONDS";

  graphics_context_set_text_color(ctx, active_col);
  graphics_draw_text(ctx, field_title, font_lbl, GRect(center.x - 50, center.y - 44, 100, 18),
                     GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  // HH:MM:SS interactive columns
  int col_w = 34;
  int start_x = center.x - (col_w * 3 + 12) / 2;
  int y = center.y - 20;

  int vals[3] = {s_edit_hours, s_edit_minutes, s_edit_seconds};
  CreatorField fields[3] = {CREATOR_FIELD_HOURS, CREATOR_FIELD_MINUTES, CREATOR_FIELD_SECONDS};

  for (int i = 0; i < 3; i++) {
    int x = start_x + i * (col_w + 6);
    bool is_curr = (s_creator_field == fields[i]);
    if (is_curr) {
      graphics_context_set_stroke_color(ctx, active_col);
      graphics_draw_round_rect(ctx, GRect(x, y, col_w, 32), 4);
    }
    char num_buf[6];
    snprintf(num_buf, sizeof(num_buf), "%02d", vals[i]);
    graphics_context_set_text_color(ctx, is_curr ? GColorWhite : GColorLightGray);
    graphics_draw_text(ctx, num_buf, font_num, GRect(x, y - 1, col_w, 30),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }

  // Color / Hint / Overlays
  if (s_show_zero_warning) {
    graphics_context_set_fill_color(ctx, GColorBulgarianRose);
    graphics_fill_rect(ctx, GRect(center.x - 56, center.y + 18, 112, 22), 4, GCornersAll);
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, "Set time > 0s!", font_lbl, GRect(center.x - 54, center.y + 19, 108, 20),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  } else if (s_prompt_save_or_once) {
    graphics_context_set_fill_color(ctx, GColorDarkGray);
    graphics_fill_rect(ctx, GRect(center.x - 62, center.y - 28, 124, 58), 6, GCornersAll);
    graphics_context_set_stroke_color(ctx, active_col);
    graphics_draw_round_rect(ctx, GRect(center.x - 62, center.y - 28, 124, 58), 6);
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, "SEL: Save & Run\nDOWN: Once Only", font_lbl,
                       GRect(center.x - 58, center.y - 22, 116, 46), GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  } else {
    char hint[32];
    if (s_color_flash_ticks > 0) {
      snprintf(hint, sizeof(hint), "Color: %s", palette_get_name(s_edit_color_idx));
    } else {
      snprintf(hint, sizeof(hint), "Hold SEL: Color");
    }
    graphics_context_set_text_color(ctx, active_col);
    graphics_draw_text(ctx, hint, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(center.x - 56, center.y + 18, 112, 18), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }
}

static void draw_running_screen(GContext *ctx, GRect bounds, time_t now) {
  if (s_active_count <= 0) return;

  GPoint center = grect_center_point(&bounds);
  int featured_idx = s_featured_offset % s_active_count;
  ActiveTimer *feat = &s_active[featured_idx];

  uint32_t feat_rem = get_remaining_sec(feat, now);
  GColor feat_col = feat->is_paused ? GColorLightGray : GColorWhite;

  // 1. Featured Timer (Largest Numerals at Top/Center)
  GRect main_box;
  if (s_active_count == 1) {
    int box_w = bounds.size.w - 2 * (TIMER_RING_BAND_PX + 8);
    int box_h = (box_w * 2) / 5;
    main_box = GRect(center.x - box_w / 2, center.y - box_h / 2, box_w, box_h);
  } else {
    main_box = GRect(center.x - 48, center.y - 34, 96, 30);
  }
  render_time_digits(ctx, feat_rem, main_box, (DigitFontStyle)s_settings.font_style, feat_col);

  // Temporary fading pixel-pencil edit icon
  if (s_edit_icon_ttl > 0 && !s_paused_menu_open) {
    GColor pencil_col = (s_edit_icon_ttl > 2) ? palette_get_color(&s_settings, feat->color_idx) : GColorDarkGray;
    render_edit_pencil_icon(ctx, GPoint(center.x, main_box.origin.y - 10), pencil_col);
  }

  // 2. Secondary Timer(s)
  if (s_active_count == 2) {
    int second_idx = (featured_idx + 1) % s_active_count;
    ActiveTimer *sec_t = &s_active[second_idx];
    uint32_t rem2 = get_remaining_sec(sec_t, now);
    GColor col2 = sec_t->is_paused ? GColorLightGray : palette_get_color(&s_settings, sec_t->color_idx);
    GRect sub_box = GRect(center.x - 36, center.y + 8, 72, 20);
    render_time_digits(ctx, rem2, sub_box, (DigitFontStyle)s_settings.font_style, col2);
  } else if (s_active_count >= 3) {
    // Remaining timers arranged clockwise inside the inner ring in ascending order
    int rem_count = s_active_count - 1;
    int sub_radius = (bounds.size.w < bounds.size.h ? bounds.size.w : bounds.size.h) / 2 - 54;
    if (sub_radius < 22) sub_radius = 22;

    for (int k = 0; k < rem_count; k++) {
      int idx = (featured_idx + 1 + k) % s_active_count;
      ActiveTimer *sub_t = &s_active[idx];
      uint32_t r_sec = get_remaining_sec(sub_t, now);
      GColor c_sub = sub_t->is_paused ? GColorLightGray : palette_get_color(&s_settings, sub_t->color_idx);

      // Distribute from 90 deg (right) through 180 (bottom) to 270 (left) clockwise
      int32_t arc_start = TRIG_MAX_ANGLE / 4;
      int32_t arc_span = TRIG_MAX_ANGLE / 2;
      int32_t angle = (rem_count == 1)
        ? (TRIG_MAX_ANGLE / 2)
        : (arc_start + (k * arc_span) / (rem_count - 1));

      int sx = center.x + (sin_lookup(angle) * sub_radius) / TRIG_MAX_RATIO;
      int sy = center.y - (cos_lookup(angle) * sub_radius) / TRIG_MAX_RATIO + 8;

      GRect mini_box = GRect(sx - 24, sy - 8, 48, 14);
      render_time_digits(ctx, r_sec, mini_box, (DigitFontStyle)s_settings.font_style, c_sub);
    }
  }

  // 3. Paused Timer Action Menu ("Cancel / Delete / Resume")
  if (s_paused_menu_open) {
    GRect modal = GRect(center.x - 58, center.y - 34, 116, 68);
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, modal, 6, GCornersAll);
    graphics_context_set_stroke_color(ctx, GColorWhite);
    graphics_draw_round_rect(ctx, modal, 6);

    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, "UP: Cancel Timer\nSEL: Resume\nDOWN: Delete",
                       fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(modal.origin.x + 4, modal.origin.y + 6, modal.size.w - 8, modal.size.h - 10),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  }
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  time_t now = time(NULL);

  // Always render active concentric timer rings on EVERY screen
  uint32_t preview_sec = (uint32_t)(s_edit_hours * 3600 + s_edit_minutes * 60 + s_edit_seconds);
  render_active_rings(ctx, bounds, s_active, s_active_count, &s_settings, s_ring_order,
                      s_ring_dither_style, s_ring_dither_percent, s_ring_border_width, now,
                      preview_sec, s_edit_color_idx, (s_screen == SCREEN_CREATOR));

  RingMaskState ring_mask;
  render_rings_prepare_mask(bounds, s_active, s_active_count, &s_settings, s_ring_order,
                            s_ring_dither_style, s_ring_dither_percent, s_ring_border_width, now,
                            preview_sec, s_edit_color_idx, (s_screen == SCREEN_CREATOR),
                            &ring_mask);
  render_edge_clock(ctx, bounds, (EdgeClockPos)s_settings.clock_pos, s_clock_format,
                    (DigitFontStyle)s_settings.font_style, &ring_mask);

  if (s_alarm_ringing) {
    GPoint center = grect_center_point(&bounds);
    graphics_context_set_fill_color(ctx, palette_get_color(&s_settings, s_alarm_color_idx));
    graphics_fill_circle(ctx, center, 58);
    graphics_context_set_text_color(ctx, GColorBlack);
    graphics_draw_text(ctx, "TIME'S UP!\nUP: Repeat\nDOWN: Snooze\nSEL/BACK: Dismiss",
                       fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(center.x - 56, center.y - 36, 112, 72),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    return;
  }

  switch (s_screen) {
    case SCREEN_SELECT:
      draw_select_screen(ctx, bounds);
      break;
    case SCREEN_CREATOR:
      draw_creator_screen(ctx, bounds);
      break;
    case SCREEN_RUNNING:
      draw_running_screen(ctx, bounds, now);
      break;
  }
}

// --- Button Handlers ---

static void dismiss_alarm_if_ringing(void) {
  if (s_alarm_ringing) {
    stop_alarm();
  }
}

static bool should_ignore_alarm_repeat(ClickRecognizerRef recognizer) {
  bool repeating = click_recognizer_is_repeating(recognizer);
  if (s_alarm_ringing) return repeating;
  if (s_alarm_action_suppress_repeats && repeating) return true;
  if (!repeating) s_alarm_action_suppress_repeats = false;
  return false;
}

static void up_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (should_ignore_alarm_repeat(recognizer)) return;
  if (s_alarm_ringing) {
    s_alarm_action_suppress_repeats = true;
    repeat_alarm_timer();
    return;
  }

  if (s_screen == SCREEN_SELECT) {
    s_confirm_delete_preset = false;
    int total = s_saved_count + 1;
    s_select_index = (s_select_index - 1 + total) % total;
  } else if (s_screen == SCREEN_CREATOR) {
    s_show_zero_warning = false;
    if (s_prompt_save_or_once) return;
    if (s_creator_field == CREATOR_FIELD_MINUTES) s_edit_minutes = (s_edit_minutes + 1) % 60;
    else if (s_creator_field == CREATOR_FIELD_HOURS) s_edit_hours = (s_edit_hours + 1) % 24;
    else if (s_creator_field == CREATOR_FIELD_SECONDS) s_edit_seconds = (s_edit_seconds + 1) % 60;
  } else if (s_screen == SCREEN_RUNNING) {
    if (s_paused_menu_open) {
      // UP = Cancel / Reset paused timer
      int idx = s_featured_offset % s_active_count;
      s_active[idx].paused_rem_sec = s_active[idx].total_sec;
      s_paused_menu_open = false;
      storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
    } else if (s_active_count > 1) {
      s_featured_offset = (s_featured_offset - 1 + s_active_count) % s_active_count;
    }
  }
  layer_mark_dirty(s_canvas_layer);
}

static void down_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (should_ignore_alarm_repeat(recognizer)) return;
  if (s_alarm_ringing) {
    s_alarm_action_suppress_repeats = true;
    snooze_alarm(false);
    return;
  }

  if (s_screen == SCREEN_SELECT) {
    s_confirm_delete_preset = false;
    int total = s_saved_count + 1;
    s_select_index = (s_select_index + 1) % total;
  } else if (s_screen == SCREEN_CREATOR) {
    s_show_zero_warning = false;
    if (s_prompt_save_or_once) {
      // DOWN = Run Once Only without saving preset
      uint32_t total_sec = (uint32_t)(s_edit_hours * 3600 + s_edit_minutes * 60 + s_edit_seconds);
      s_prompt_save_or_once = false;
      start_timer_instance(total_sec, s_edit_color_idx, true);
      return;
    }
    if (s_creator_field == CREATOR_FIELD_MINUTES) s_edit_minutes = (s_edit_minutes + 59) % 60;
    else if (s_creator_field == CREATOR_FIELD_HOURS) s_edit_hours = (s_edit_hours + 23) % 24;
    else if (s_creator_field == CREATOR_FIELD_SECONDS) s_edit_seconds = (s_edit_seconds + 59) % 60;
  } else if (s_screen == SCREEN_RUNNING) {
    if (s_paused_menu_open) {
      // DOWN = Delete timer
      int idx = s_featured_offset % s_active_count;
      s_paused_menu_open = false;
      remove_active_timer(idx);
    } else if (s_active_count > 1) {
      s_featured_offset = (s_featured_offset + 1) % s_active_count;
    }
  }
  layer_mark_dirty(s_canvas_layer);
}

static void select_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (s_alarm_ringing) { dismiss_alarm_if_ringing(); return; }

  if (s_screen == SCREEN_SELECT) {
    if (s_confirm_delete_preset && s_select_index > 0) {
      delete_saved_preset(s_select_index - 1);
      s_confirm_delete_preset = false;
    } else if (s_select_index == 0) {
      open_creator_new();
    } else {
      SavedTimer preset = s_saved[s_select_index - 1];
      start_timer_instance(preset.duration_sec, preset.color_idx, false);
    }
  } else if (s_screen == SCREEN_CREATOR) {
    if (s_prompt_save_or_once) {
      // SELECT = Save preset & Start
      uint32_t total_sec = (uint32_t)(s_edit_hours * 3600 + s_edit_minutes * 60 + s_edit_seconds);
      add_or_update_saved_preset(total_sec, s_edit_color_idx);
      s_prompt_save_or_once = false;
      start_timer_instance(total_sec, s_edit_color_idx, false);
      return;
    }

    if (s_creator_field == CREATOR_FIELD_HOURS) {
      s_creator_field = CREATOR_FIELD_MINUTES;
    } else if (s_creator_field == CREATOR_FIELD_MINUTES) {
      s_creator_field = CREATOR_FIELD_SECONDS;
    } else if (s_creator_field == CREATOR_FIELD_SECONDS) {
      uint32_t total_sec = (uint32_t)(s_edit_hours * 3600 + s_edit_minutes * 60 + s_edit_seconds);
      if (total_sec == 0) {
        s_show_zero_warning = true;
        vibes_short_pulse();
      } else if (s_editing_active_idx >= 0 || duration_exists_in_saved(total_sec)) {
        start_timer_instance(total_sec, s_edit_color_idx, false);
      } else {
        s_prompt_save_or_once = true;
      }
    }
  } else if (s_screen == SCREEN_RUNNING) {
    int idx = s_featured_offset % s_active_count;
    ActiveTimer *t = &s_active[idx];
    time_t now = time(NULL);

    if (s_paused_menu_open) {
      // SELECT in paused menu = Resume
      t->is_paused = false;
      t->target_ts = now + t->paused_rem_sec;
      s_paused_menu_open = false;
      if (s_settings.pin_threshold_min > 0 && t->paused_rem_sec >= (uint32_t)s_settings.pin_threshold_min * 60) {
        timeline_send_pin_action(1, t->id, t->target_ts, t->total_sec);
        t->pin_sent = true;
      }
      storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
      storage_schedule_next_wakeup(s_active, s_active_count);
    } else if (!t->is_paused) {
      // Pause running timer
      t->paused_rem_sec = get_remaining_sec(t, now);
      t->is_paused = true;
      if (t->pin_sent) {
        timeline_send_pin_action(2, t->id, 0, 0);
        t->pin_sent = false;
      }
      storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
      storage_schedule_next_wakeup(s_active, s_active_count);
    } else {
      // Open Cancel / Delete / Resume menu for already-paused timer
      s_paused_menu_open = true;
    }
  }
  layer_mark_dirty(s_canvas_layer);
}

static void select_long_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (s_alarm_ringing) { dismiss_alarm_if_ringing(); return; }

  if (s_screen == SCREEN_CREATOR) {
    // Long-press SELECT cycles through the user's configured 1970s color palette
    s_edit_color_idx = palette_cycle_next(&s_settings, s_edit_color_idx);
    s_color_flash_ticks = 3;
    vibes_short_pulse();
    layer_mark_dirty(s_canvas_layer);
  } else if (s_screen == SCREEN_SELECT && s_select_index > 0) {
    s_confirm_delete_preset = !s_confirm_delete_preset;
    vibes_short_pulse();
    layer_mark_dirty(s_canvas_layer);
  } else if (s_screen == SCREEN_RUNNING && s_active_count > 0 && !s_paused_menu_open) {
    // Edit featured running timer
    open_creator_edit_active(s_featured_offset % s_active_count);
  }
}

static void back_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (s_alarm_ringing) { dismiss_alarm_if_ringing(); return; }

  if (s_screen == SCREEN_CREATOR) {
    if (s_prompt_save_or_once) {
      s_prompt_save_or_once = false;
    } else if (s_creator_field == CREATOR_FIELD_SECONDS) {
      s_creator_field = CREATOR_FIELD_MINUTES;
    } else if (s_creator_field == CREATOR_FIELD_MINUTES) {
      s_creator_field = CREATOR_FIELD_HOURS;
    } else {
      // From HOURS, BACK cancels and returns to previous screen
      s_editing_active_idx = -1;
      s_screen = (s_active_count > 0) ? SCREEN_RUNNING : SCREEN_SELECT;
    }
    layer_mark_dirty(s_canvas_layer);
  } else if (s_screen == SCREEN_RUNNING) {
    if (s_paused_menu_open) {
      // BACK cancels the menu and keeps timer paused
      s_paused_menu_open = false;
    } else {
      // Return to Timer Select without stopping running timers
      s_select_index = 0;
      s_screen = SCREEN_SELECT;
    }
    layer_mark_dirty(s_canvas_layer);
  } else if (s_screen == SCREEN_SELECT) {
    if (s_confirm_delete_preset) {
      s_confirm_delete_preset = false;
      layer_mark_dirty(s_canvas_layer);
    } else {
      // Exit app; persistent timestamps + Wakeup keep timers alive
      window_stack_pop_all(true);
    }
  }
}

static void click_config_provider(void *context) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 120, up_click_handler);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 120, down_click_handler);
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click_handler);
  window_long_click_subscribe(BUTTON_ID_SELECT, 450, select_long_click_handler, NULL);
  window_single_click_subscribe(BUTTON_ID_BACK, back_click_handler);
}

// --- Tick & AppMessage ---

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  time_t now = time(NULL);
  bool alarm_was_ringing = s_alarm_ringing;

  if (s_edit_icon_ttl > 0) s_edit_icon_ttl--;
  if (s_color_flash_ticks > 0) s_color_flash_ticks--;

  bool triggered = false;
  ActiveTimer expired_timer = {0};
  for (int i = s_active_count - 1; i >= 0; i--) {
    if (!s_active[i].is_paused && s_active[i].target_ts <= now) {
      if (!triggered) expired_timer = s_active[i];
      remove_active_timer(i);
      triggered = true;
    }
  }

  bool started_alarm = triggered && !alarm_was_ringing;
  if (started_alarm) {
    start_alarm(&expired_timer, now);
  }

  if (s_alarm_ringing) {
    uint32_t elapsed = now > s_alarm_started_at ?
      (uint32_t)(now - s_alarm_started_at) : 0;
    if (elapsed >= ALARM_RESPONSE_TIMEOUT_SECONDS) {
      snooze_alarm(true);
    } else if (!started_alarm) {
      play_alarm_vibration();
    }
  } else if (!triggered && s_active_count > 1 && s_featured_offset == 0) {
    sort_active_timers_ascending(now);
  }

  layer_mark_dirty(s_canvas_layer);
}

static bool palette_contains(const uint8_t *order, uint8_t count, uint8_t color_idx) {
  for (uint8_t i = 0; i < count; i++) {
    if (order[i] == color_idx) return true;
  }
  return false;
}

static void send_manager_snapshot(void) {
  DictionaryIterator *iter;
  AppMessageResult result = app_message_outbox_begin(&iter);
  if (result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not start settings snapshot: %d", (int)result);
    return;
  }

  uint8_t presets[1 + MAX_SAVED_TIMERS * 5];
  presets[0] = (uint8_t)s_saved_count;
  for (int i = 0; i < s_saved_count; i++) {
    uint32_t duration = s_saved[i].duration_sec;
    uint8_t offset = 1 + i * 5;
    presets[offset] = (uint8_t)(duration >> 24);
    presets[offset + 1] = (uint8_t)(duration >> 16);
    presets[offset + 2] = (uint8_t)(duration >> 8);
    presets[offset + 3] = (uint8_t)duration;
    presets[offset + 4] = s_saved[i].color_idx;
  }

  dict_write_data(iter, MESSAGE_KEY_KEY_PALETTE_COLORS,
                  s_settings.palette_colors, PALETTE_SIZE);
  dict_write_data(iter, MESSAGE_KEY_KEY_PALETTE_ORDER,
                  s_settings.palette_order, s_settings.palette_count);
  dict_write_uint8(iter, MESSAGE_KEY_KEY_PALETTE_COUNT, s_settings.palette_count);
  dict_write_data(iter, MESSAGE_KEY_KEY_PRESET_DATA, presets, 1 + s_saved_count * 5);
  result = app_message_outbox_send();
  if (result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not send settings snapshot: %d", (int)result);
  }
}

static void apply_manager_settings(DictionaryIterator *iter) {
  Tuple *t_colors = dict_find(iter, MESSAGE_KEY_KEY_PALETTE_COLORS);
  Tuple *t_order = dict_find(iter, MESSAGE_KEY_KEY_PALETTE_ORDER);
  Tuple *t_count = dict_find(iter, MESSAGE_KEY_KEY_PALETTE_COUNT);
  Tuple *t_presets = dict_find(iter, MESSAGE_KEY_KEY_PRESET_DATA);
  if (!t_colors && !t_order && !t_count && !t_presets) return;

  if (!t_colors || t_colors->type != TUPLE_BYTE_ARRAY || t_colors->length != PALETTE_SIZE ||
      !t_order || t_order->type != TUPLE_BYTE_ARRAY ||
      !t_count || t_count->value->uint8 == 0 || t_count->value->uint8 > PALETTE_SIZE ||
      t_order->length != t_count->value->uint8 ||
      !t_presets || t_presets->type != TUPLE_BYTE_ARRAY || t_presets->length < 1) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected incomplete timer and palette settings");
    return;
  }

  uint8_t count = t_count->value->uint8;
  const uint8_t *order = t_order->value->data;
  for (uint8_t i = 0; i < count; i++) {
    if (order[i] >= PALETTE_SIZE || palette_contains(order, i, order[i])) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid palette order");
      return;
    }
  }

  const uint8_t *preset_data = t_presets->value->data;
  uint8_t preset_count = preset_data[0];
  if (preset_count > MAX_SAVED_TIMERS || t_presets->length != 1 + preset_count * 5) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid timer preset data");
    return;
  }

  SavedTimer updated[MAX_SAVED_TIMERS] = {0};
  for (uint8_t i = 0; i < preset_count; i++) {
    uint8_t offset = 1 + i * 5;
    uint32_t duration = ((uint32_t)preset_data[offset] << 24) |
                        ((uint32_t)preset_data[offset + 1] << 16) |
                        ((uint32_t)preset_data[offset + 2] << 8) |
                        (uint32_t)preset_data[offset + 3];
    uint8_t color_idx = preset_data[offset + 4];
    if (duration == 0 || !palette_contains(order, count, color_idx)) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid timer preset");
      return;
    }
    updated[i].duration_sec = duration;
    updated[i].color_idx = color_idx;
  }

  memcpy(s_settings.palette_colors, t_colors->value->data, PALETTE_SIZE);
  memset(s_settings.palette_order, 0, sizeof(s_settings.palette_order));
  memcpy(s_settings.palette_order, order, count);
  s_settings.palette_count = count;
  memcpy(s_saved, updated, sizeof(updated));
  s_saved_count = preset_count;

  uint8_t replacement = s_settings.palette_order[0];
  for (int i = 0; i < s_active_count; i++) {
    if (!palette_contains(s_settings.palette_order, count, s_active[i].color_idx)) {
      s_active[i].color_idx = replacement;
    }
  }
  if (!palette_contains(s_settings.palette_order, count, s_alarm_color_idx)) {
    s_alarm_color_idx = replacement;
  }
}

static void inbox_received_callback(DictionaryIterator *iter, void *context) {
  if (dict_find(iter, MESSAGE_KEY_KEY_REQUEST_MANAGER)) {
    send_manager_snapshot();
    return;
  }

  Tuple *t_font = dict_find(iter, MESSAGE_KEY_KEY_FONT_STYLE);
  if (t_font) s_settings.font_style = (uint8_t)t_font->value->int32;

  Tuple *t_ring_order = dict_find(iter, MESSAGE_KEY_KEY_RING_ORDER);
  if (t_ring_order) {
    int32_t order = t_ring_order->value->int32;
    if (order >= RING_ORDER_ASCENDING && order <= RING_ORDER_DESCENDING) {
      s_ring_order = (RingOrder)order;
      persist_write_int(PERSIST_KEY_RING_ORDER, order);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid timer ring order: %ld", (long)order);
    }
  }

  Tuple *t_ring_dither = dict_find(iter, MESSAGE_KEY_KEY_RING_DITHER);
  if (t_ring_dither) {
    int32_t style = t_ring_dither->value->int32;
    if (style >= RING_DITHER_BLACK && style <= RING_DITHER_WHITE) {
      s_ring_dither_style = (RingDitherStyle)style;
      persist_write_int(PERSIST_KEY_RING_DITHER, style);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid ring dither style: %ld", (long)style);
    }
  }

  Tuple *t_ring_dither_percent = dict_find(iter, MESSAGE_KEY_KEY_RING_DITHER_PERCENT);
  if (t_ring_dither_percent) {
    int32_t percent = t_ring_dither_percent->value->int32;
    if (percent >= 0 && percent <= 100) {
      s_ring_dither_percent = (uint8_t)percent;
      persist_write_int(PERSIST_KEY_RING_DITHER_PERCENT, percent);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid ring dither percentage: %ld", (long)percent);
    }
  }

  Tuple *t_ring_border_width = dict_find(iter, MESSAGE_KEY_KEY_RING_BORDER_WIDTH);
  if (t_ring_border_width) {
    int32_t width = t_ring_border_width->value->int32;
    if (width >= RING_BORDER_WIDTH_MIN && width <= RING_BORDER_WIDTH_MAX) {
      s_ring_border_width = (uint8_t)width;
      persist_write_int(PERSIST_KEY_RING_BORDER_WIDTH, width);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid ring border width: %ld", (long)width);
    }
  }

  Tuple *t_alarm_vibration = dict_find(iter, MESSAGE_KEY_KEY_ALARM_VIBRATION);
  if (t_alarm_vibration) {
    int32_t pattern = t_alarm_vibration->value->int32;
    if (pattern >= ALARM_VIBE_SHORT && pattern <= ALARM_VIBE_DOUBLE) {
      s_alarm_vibration = (AlarmVibration)pattern;
      persist_write_int(PERSIST_KEY_ALARM_VIBE, pattern);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid alarm vibration: %ld", (long)pattern);
    }
  }

  Tuple *t_snooze = dict_find(iter, MESSAGE_KEY_KEY_SNOOZE_MINUTES);
  if (t_snooze) {
    int32_t minutes = t_snooze->value->int32;
    if (minutes >= 1 && minutes <= 15) {
      s_snooze_minutes = (uint8_t)minutes;
      persist_write_int(PERSIST_KEY_SNOOZE_MINUTES, minutes);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid snooze duration: %ld", (long)minutes);
    }
  }

  Tuple *t_start = dict_find(iter, MESSAGE_KEY_KEY_RING_START);
  if (t_start) s_settings.ring_start = (uint8_t)t_start->value->int32;

  Tuple *t_dir = dict_find(iter, MESSAGE_KEY_KEY_RING_DIR);
  if (t_dir) s_settings.ring_dir = (uint8_t)t_dir->value->int32;

  Tuple *t_clock = dict_find(iter, MESSAGE_KEY_KEY_CLOCK_POS);
  if (t_clock) s_settings.clock_pos = (uint8_t)t_clock->value->int32;

  Tuple *t_pin = dict_find(iter, MESSAGE_KEY_KEY_PIN_THRESHOLD);
  if (t_pin) s_settings.pin_threshold_min = (uint16_t)t_pin->value->int32;

  Tuple *t_clock_format = dict_find(iter, MESSAGE_KEY_KEY_CLOCK_FORMAT);
  if (t_clock_format) {
    int32_t format = t_clock_format->value->int32;
    if (format >= CLOCK_FORMAT_SYSTEM && format <= CLOCK_FORMAT_24H) {
      s_clock_format = (ClockFormat)format;
      persist_write_int(PERSIST_KEY_CLOCK_FORMAT, format);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid clock format: %ld", (long)format);
    }
  }

  apply_manager_settings(iter);

  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
  layer_mark_dirty(s_canvas_layer);
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_canvas_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas_layer, canvas_update_proc);
  layer_add_child(root, s_canvas_layer);
}

static void window_unload(Window *window) {
  layer_destroy(s_canvas_layer);
}

static void init(void) {
  storage_init(&s_settings, s_saved, &s_saved_count, s_active, &s_active_count);
  if (persist_exists(PERSIST_KEY_CLOCK_FORMAT)) {
    int format = persist_read_int(PERSIST_KEY_CLOCK_FORMAT);
    if (format >= CLOCK_FORMAT_SYSTEM && format <= CLOCK_FORMAT_24H) {
      s_clock_format = (ClockFormat)format;
    }
  }
  if (persist_exists(PERSIST_KEY_RING_ORDER)) {
    int order = persist_read_int(PERSIST_KEY_RING_ORDER);
    if (order >= RING_ORDER_ASCENDING && order <= RING_ORDER_DESCENDING) {
      s_ring_order = (RingOrder)order;
    }
  }
  if (persist_exists(PERSIST_KEY_RING_DITHER)) {
    int style = persist_read_int(PERSIST_KEY_RING_DITHER);
    if (style >= RING_DITHER_BLACK && style <= RING_DITHER_WHITE) {
      s_ring_dither_style = (RingDitherStyle)style;
    }
  }
  if (persist_exists(PERSIST_KEY_RING_DITHER_PERCENT)) {
    int percent = persist_read_int(PERSIST_KEY_RING_DITHER_PERCENT);
    if (percent >= 0 && percent <= 100) {
      s_ring_dither_percent = (uint8_t)percent;
    }
  }
  if (persist_exists(PERSIST_KEY_RING_BORDER_WIDTH)) {
    int width = persist_read_int(PERSIST_KEY_RING_BORDER_WIDTH);
    if (width >= RING_BORDER_WIDTH_MIN && width <= RING_BORDER_WIDTH_MAX) {
      s_ring_border_width = (uint8_t)width;
    }
  }
  if (persist_exists(PERSIST_KEY_ALARM_VIBE)) {
    int pattern = persist_read_int(PERSIST_KEY_ALARM_VIBE);
    if (pattern >= ALARM_VIBE_SHORT && pattern <= ALARM_VIBE_DOUBLE) {
      s_alarm_vibration = (AlarmVibration)pattern;
    }
  }
  if (persist_exists(PERSIST_KEY_SNOOZE_MINUTES)) {
    int minutes = persist_read_int(PERSIST_KEY_SNOOZE_MINUTES);
    if (minutes >= 1 && minutes <= 15) {
      s_snooze_minutes = (uint8_t)minutes;
    }
  }

  if (s_active_count > 0) {
    s_screen = SCREEN_RUNNING;
  } else {
    s_screen = SCREEN_SELECT;
    s_select_index = 0; // Default to '+'
  }

  s_main_window = window_create();
  window_set_click_config_provider(s_main_window, click_config_provider);
  window_set_window_handlers(s_main_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload
  });
  window_stack_push(s_main_window, true);

  tick_timer_service_subscribe(SECOND_UNIT, tick_handler);
  app_message_register_inbox_received(inbox_received_callback);
  app_message_open(256, 256);

  if (launch_reason() == APP_LAUNCH_WAKEUP) {
    WakeupId id = 0;
    int32_t cookie = 0;
    wakeup_get_launch_event(&id, &cookie);
    ActiveTimer expired_timer = {0};
    int expired_index = -1;
    time_t now = time(NULL);
    for (int i = 0; i < s_active_count; i++) {
      if (s_active[i].id == (uint32_t)cookie) {
        expired_timer = s_active[i];
        expired_index = i;
        break;
      }
    }
    if (expired_index < 0) {
      for (int i = 0; i < s_active_count; i++) {
        if (!s_active[i].is_paused && s_active[i].target_ts <= now) {
          expired_timer = s_active[i];
          expired_index = i;
          APP_LOG(APP_LOG_LEVEL_WARNING, "Wakeup cookie did not match; using expired timer");
          break;
        }
      }
    }
    if (expired_index >= 0) {
      remove_active_timer(expired_index);
      start_alarm(&expired_timer, now);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Wakeup timer data was unavailable for alarm");
      start_alarm(NULL, now);
    }
  }
}

static void deinit(void) {
  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
  storage_schedule_next_wakeup(s_active, s_active_count);
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
