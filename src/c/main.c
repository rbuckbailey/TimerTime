#include "timertime.h"
#include <math.h>

static Window *s_main_window;
static Layer *s_background_layer;
static Layer *s_canvas_layer;

static void mark_canvas_dirty(void) {
  if (s_background_layer) layer_mark_dirty(s_background_layer);
  if (s_canvas_layer) layer_mark_dirty(s_canvas_layer);
}

static void mark_animation_frame_dirty(void) {
  if (s_canvas_layer) layer_mark_dirty(s_canvas_layer);
}

static AppSettings s_settings;
static uint8_t s_custom_font_rx[CUSTOM_FONT_DATA_BYTES];
static uint8_t s_custom_font_rx_next_chunk = 0;
static bool s_custom_font_rx_active = false;
static ClockFormat s_clock_format = CLOCK_FORMAT_SYSTEM;
static uint8_t s_clock_size = CLOCK_SIZE_DEFAULT;
static ClockAlign s_clock_align = CLOCK_ALIGN_CENTER;
static ClockTone s_clock_tone = CLOCK_TONE_BRIGHT;
static bool s_lcd_real_light = false;
static uint8_t s_imported_font_size_percent = 100;
static bool s_clock_bold = true;
static PrimaryTint s_primary_tint = PRIMARY_TINT_WHITE;
static RingOrder s_ring_order = RING_ORDER_DESCENDING;
static RingSortMetric s_ring_sort_metric = RING_SORT_PERCENT_COMPLETE;
static RingDitherStyle s_ring_dither_style = RING_DITHER_BLACK;
static uint8_t s_ring_dither_percent = 50;
static uint8_t s_ring_border_width = RING_BORDER_WIDTH_DEFAULT;
static bool s_timer_segmented = false;
static StopwatchBorderStyle s_timer_segmented_style = STOPWATCH_BORDER_BLACK_SOLID;
static RingDirection s_timer_segmented_dir = RING_DIR_CW;
static bool s_timer_segmented_mono = false;
static SavedTimer s_saved[MAX_SAVED_TIMERS];
static int s_saved_count = 0;

static ActiveTimer s_active[MAX_ACTIVE_TIMERS];
static int s_active_count = 0;
static uint32_t s_next_timer_id = 1;
static int s_featured_active_idx = -1;

// Stopwatch settings and state
static bool s_stopwatch_enabled = true;
static bool s_stopwatch_ms_enabled = false;
static StopwatchRingOrder s_stopwatch_ring_order = STOPWATCH_RING_SECONDS_OUTER;
static bool s_stopwatch_mono_border = false;
static StopwatchBorderStyle s_stopwatch_border_style = STOPWATCH_BORDER_BLACK_SOLID;
static StopwatchState s_stopwatch = {0};
static bool s_featured_is_stopwatch = false;
static bool s_timer_action_is_stopwatch = false;
static bool s_border_shows_stopwatch = false;
static AppTimer *s_stopwatch_ms_timer = NULL;
static uint32_t s_stopwatch_last_drawn_sec = 0;

static AppScreenState s_screen = SCREEN_SELECT;

// Timer Select state (0 = '+', 1..s_saved_count = saved presets)
static int s_select_index = 0;
static float s_select_rotation = 0.0f;
static float s_select_rotation_target = 0.0f;
static float s_select_rotation_velocity = 0.0f;
static AppTimer *s_select_animation_timer;
static bool s_select_action_menu_open = false;
static bool s_select_suppress_repeats = false;
static uint16_t s_select_timeout_sec = SELECT_TIMEOUT_DEFAULT;
static uint16_t s_select_idle_sec = 0;

static void reset_select_idle_timeout(void) {
  s_select_idle_sec = 0;
}

// Creator / Editor state
static CreatorField s_creator_field = CREATOR_FIELD_MINUTES;
static int s_edit_hours = 0;
static int s_edit_minutes = 5;
static int s_edit_seconds = 0;
static uint8_t s_edit_color_idx = 0;
static int s_editing_active_idx = -1; // >= 0 if editing an existing running timer
static int s_editing_saved_idx = -1;
static bool s_show_zero_warning = false;
static bool s_prompt_save_or_once = false;
static uint8_t s_color_flash_ticks = 0;

// Running Screen state
static bool s_timer_action_menu_open = false;
static int s_timer_action_idx = -1;
static bool s_creator_palette_open = false;

// Alarm banner state
static bool s_alarm_ringing = false;
static bool s_alarm_action_suppress_repeats = false;
static uint8_t s_alarm_color_idx = 0;
static ActiveTimer s_alarm_timer;
static bool s_alarm_timer_valid = false;
static time_t s_alarm_started_at = 0;
static AlarmVibration s_alarm_vibration = ALARM_VIBE_DOUBLE;
static AlarmControlLayout s_alarm_controls = ALARM_CONTROLS_PEBBLE_OS;
static uint8_t s_snooze_minutes = 1;
static bool s_alarm_flash_enabled = true;
static bool s_alarm_flash_active = false;
static AppTimer *s_alarm_flash_timer;
static bool s_touch_pause_on_tap = false;
static bool s_touch_single_tap_dismiss = false;

#if defined(PBL_TOUCH)
static GRect s_running_touch_bounds[MAX_ACTIVE_TIMERS];
static GRect s_stopwatch_touch_bounds;
static GRect s_screen_bounds;
static bool s_touch_is_down = false;
static bool s_touch_non_navigational = false;
static bool s_touch_long_press_fired = false;
static bool s_touch_ignore_next_tap = false;
static GPoint s_touch_start_point;
static AppTimer *s_touch_hold_timer;
typedef struct {
  AppScreenState screen;
  bool alarm_ringing;
  bool select_action_menu_open;
  bool timer_action_menu_open;
  bool creator_palette_open;
  bool prompt_save_or_once;
  int target;
  GPoint point;
} TouchDoubleTapState;
static AppTimer *s_touch_double_tap_timer;
static TouchDoubleTapState s_touch_double_tap_state;
static int32_t s_wheel_last_angle = 0;
static int s_wheel_start_radius = 0;
static bool s_wheel_tracking = false;
static bool s_wheel_drag_moved = false;
static void cancel_touch_double_tap(void);
#endif

static void stop_alarm_flash(void) {
  if (s_alarm_flash_timer) {
    app_timer_cancel(s_alarm_flash_timer);
    s_alarm_flash_timer = NULL;
  }
  s_alarm_flash_active = false;
}

static void alarm_flash_timeout(void *context) {
  (void)context;
  s_alarm_flash_timer = NULL;
  s_alarm_flash_active = false;
  mark_canvas_dirty();
}

static void update_stopwatch_ms_timer(void);

static void save_stopwatch_state(void) {
  if (s_stopwatch.is_active) {
    persist_write_data(PERSIST_KEY_STOPWATCH_STATE, &s_stopwatch, sizeof(s_stopwatch));
  } else {
    persist_delete(PERSIST_KEY_STOPWATCH_STATE);
  }
}

static uint64_t stopwatch_get_elapsed_ms(const StopwatchState *sw,
                                         time_t now_sec, uint16_t now_ms) {
  if (!sw->is_active) return 0;
  if (sw->is_paused) return sw->elapsed_ms;
  int64_t diff_ms = ((int64_t)now_sec - (int64_t)sw->start_sec) * 1000LL +
                    ((int64_t)now_ms - (int64_t)sw->start_ms);
  if (diff_ms < 0) diff_ms = 0;
  return sw->elapsed_ms + (uint64_t)diff_ms;
}

static uint64_t stopwatch_get_elapsed_ms_now(void) {
  if (!s_stopwatch.is_active) return 0;
  if (s_stopwatch.is_paused) return s_stopwatch.elapsed_ms;
  time_t now_sec = 0;
  uint16_t now_ms = 0;
  time_ms(&now_sec, &now_ms);
  return stopwatch_get_elapsed_ms(&s_stopwatch, now_sec, now_ms);
}

static uint8_t stopwatch_frac_digits(bool for_lap) {
  if (!s_stopwatch_ms_enabled) return 0;
  return (for_lap || s_stopwatch.is_paused) ? 3 : 2;
}

static bool should_draw_stopwatch_borders(void) {
  if (s_screen == SCREEN_CREATOR || s_alarm_ringing) return false;
  if (!s_stopwatch.is_active) return false;
  if (s_active_count == 0) return true;
  return s_border_shows_stopwatch;
}

static int get_featured_active_index(time_t now);
static uint32_t get_remaining_sec(const ActiveTimer *t, time_t now);

static bool get_segmented_timer_display(time_t now, uint32_t *out_sec,
                                        GColor *out_color, bool *out_force_full) {
  if (s_alarm_ringing && s_alarm_timer_valid) {
    *out_sec = 0;
    *out_force_full = true;
    *out_color = (s_alarm_flash_enabled && s_alarm_flash_active)
      ? GColorWhite : palette_get_color(&s_settings, s_alarm_color_idx);
    return true;
  }
  if (s_screen == SCREEN_CREATOR) {
    *out_sec = (uint32_t)(s_edit_hours * 3600 + s_edit_minutes * 60 + s_edit_seconds);
    *out_force_full = false;
    *out_color = palette_get_color(&s_settings, s_edit_color_idx);
    return true;
  }
  if (s_active_count > 0) {
    int idx = get_featured_active_index(now);
    if (idx >= 0 && idx < s_active_count) {
      *out_sec = get_remaining_sec(&s_active[idx], now);
      *out_force_full = false;
      *out_color = palette_get_color(&s_settings, s_active[idx].color_idx);
      return true;
    }
  }
  return false;
}

static int get_background_ring_count(void) {
  if (should_draw_stopwatch_borders()) {
    uint32_t elapsed_sec = (uint32_t)(stopwatch_get_elapsed_ms_now() / 1000ULL);
    return render_stopwatch_ring_count(elapsed_sec);
  }
  if (s_timer_segmented) {
    uint32_t sec = 0;
    GColor color = GColorWhite;
    bool force_full = false;
    if (get_segmented_timer_display(time(NULL), &sec, &color, &force_full)) {
      return force_full ? 1 : render_stopwatch_ring_count(sec);
    }
    return 0;
  }
  return s_active_count;
}

static void stopwatch_ms_tick(void *context) {
  (void)context;
  s_stopwatch_ms_timer = NULL;
  if (!s_stopwatch_ms_enabled || !s_stopwatch.is_active || s_stopwatch.is_paused ||
      s_screen != SCREEN_RUNNING || s_alarm_ringing) {
    return;
  }

  uint64_t elapsed_ms = stopwatch_get_elapsed_ms_now();
  uint32_t cur_sec = (uint32_t)(elapsed_ms / 1000ULL);
  if (cur_sec != s_stopwatch_last_drawn_sec) {
    s_stopwatch_last_drawn_sec = cur_sec;
    mark_canvas_dirty();
  } else {
    mark_animation_frame_dirty();
  }

  s_stopwatch_ms_timer = app_timer_register(50, stopwatch_ms_tick, NULL);
}

static void update_stopwatch_ms_timer(void) {
  bool needed = s_stopwatch_ms_enabled && s_stopwatch.is_active &&
    !s_stopwatch.is_paused && s_screen == SCREEN_RUNNING && !s_alarm_ringing;
  if (needed && !s_stopwatch_ms_timer) {
    s_stopwatch_ms_timer = app_timer_register(50, stopwatch_ms_tick, NULL);
  } else if (!needed && s_stopwatch_ms_timer) {
    app_timer_cancel(s_stopwatch_ms_timer);
    s_stopwatch_ms_timer = NULL;
  }
}

static void show_running_timers(void) {
  if (s_active_count <= 0 && !s_stopwatch.is_active) return;
  s_timer_action_menu_open = false;
  s_timer_action_idx = -1;
  s_timer_action_is_stopwatch = false;
  if (s_active_count == 0 && s_stopwatch.is_active) {
    s_featured_is_stopwatch = true;
    s_border_shows_stopwatch = true;
  } else {
    s_border_shows_stopwatch = s_featured_is_stopwatch && s_stopwatch.is_active;
  }
  s_screen = SCREEN_RUNNING;
  update_stopwatch_ms_timer();
  mark_canvas_dirty();
}

static void start_alarm_flash(void) {
  stop_alarm_flash();
  s_alarm_flash_active = true;
  uint32_t duration_ms = s_alarm_vibration == ALARM_VIBE_SHORT ? 180 :
    (s_alarm_vibration == ALARM_VIBE_LONG ? 600 : 400);
  s_alarm_flash_timer = app_timer_register(duration_ms, alarm_flash_timeout, NULL);
  if (!s_alarm_flash_timer) {
    s_alarm_flash_active = false;
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule alarm ring flash");
  }
  mark_canvas_dirty();
}

static uint32_t get_remaining_sec(const ActiveTimer *t, time_t now) {
  if (t->is_paused) return t->paused_rem_sec;
  if (t->target_ts <= now) return 0;
  return (uint32_t)(t->target_ts - now);
}

static bool has_running_items(void) {
  return s_active_count > 0 || s_stopwatch.is_active;
}

static int select_item_count(void) {
  return s_saved_count + 1 + (has_running_items() ? 1 : 0) +
    (s_stopwatch_enabled ? 1 : 0);
}

static int select_view_timers_index(void) {
  return s_saved_count + 1;
}

static bool select_item_is_view_timers(int index) {
  return has_running_items() && index == select_view_timers_index();
}

static int select_stopwatch_index(void) {
  return s_saved_count + 1 + (has_running_items() ? 1 : 0);
}

static bool select_item_is_stopwatch(int index) {
  return s_stopwatch_enabled && index == select_stopwatch_index();
}

#define SELECT_ROTATION_INTERVAL_MS 20

static void stop_select_animation(bool snap_to_target) {
  if (s_select_animation_timer) {
    app_timer_cancel(s_select_animation_timer);
    s_select_animation_timer = NULL;
  }
  s_select_rotation_velocity = 0.0f;
  if (snap_to_target) s_select_rotation = s_select_rotation_target;
}

static void sync_select_rotation(void) {
  stop_select_animation(false);
  s_select_rotation = (float)s_select_index;
  s_select_rotation_target = s_select_rotation;
}

static void select_animation_tick(void *context) {
  s_select_animation_timer = NULL;
  if (s_screen != SCREEN_SELECT || s_select_action_menu_open) return;

  float error = s_select_rotation_target - s_select_rotation;
  s_select_rotation_velocity = s_select_rotation_velocity * 0.62f + error * 0.22f;
  s_select_rotation += s_select_rotation_velocity;
  if (error > -0.005f && error < 0.005f &&
      s_select_rotation_velocity > -0.005f && s_select_rotation_velocity < 0.005f) {
    s_select_rotation = (float)s_select_index;
    s_select_rotation_target = s_select_rotation;
    s_select_rotation_velocity = 0.0f;
    mark_animation_frame_dirty();
    return;
  }

  mark_animation_frame_dirty();
  s_select_animation_timer = app_timer_register(SELECT_ROTATION_INTERVAL_MS,
                                                 select_animation_tick, NULL);
  if (!s_select_animation_timer) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not continue timer selection animation");
    s_select_rotation = s_select_rotation_target;
    s_select_rotation_velocity = 0.0f;
    mark_animation_frame_dirty();
  }
}

static void start_select_animation(void) {
  if (s_select_animation_timer) return;
  s_select_animation_timer = app_timer_register(SELECT_ROTATION_INTERVAL_MS,
                                                 select_animation_tick, NULL);
  if (!s_select_animation_timer) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not start timer selection animation");
    sync_select_rotation();
    mark_canvas_dirty();
  }
}

static void move_select_selection(int direction) {
  int total = select_item_count();
  s_select_index = (s_select_index + direction + total) % total;
  s_select_rotation_target += (float)direction;
  start_select_animation();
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
  if (s_alarm_flash_enabled) start_alarm_flash();
  else stop_alarm_flash();
}

static void start_alarm(const ActiveTimer *timer, time_t now) {
#if defined(PBL_TOUCH)
  cancel_touch_double_tap();
#endif
  stop_select_animation(true);
  stop_alarm_flash();
  s_timer_action_menu_open = false;
  s_timer_action_idx = -1;
  s_timer_action_is_stopwatch = false;
  s_alarm_timer_valid = timer != NULL;
  if (timer) {
    s_alarm_timer = *timer;
    s_alarm_color_idx = timer->color_idx;
  }
  s_alarm_started_at = now;
  s_alarm_ringing = true;
  update_stopwatch_ms_timer();
  play_alarm_vibration();
  mark_canvas_dirty();
}

typedef struct {
  bool is_stopwatch;
  int timer_idx;
} RunningItem;

static void get_active_timer_order(time_t now, int *order) {
  for (int i = 0; i < s_active_count; i++) order[i] = i;
  for (int i = 1; i < s_active_count; i++) {
    int current = order[i];
    int j = i - 1;
    while (j >= 0 &&
           get_remaining_sec(&s_active[order[j]], now) >
             get_remaining_sec(&s_active[current], now)) {
      order[j + 1] = order[j];
      j--;
    }
    order[j + 1] = current;
  }
}

static int build_running_items(time_t now, RunningItem *items) {
  int count = 0;
  int order[MAX_ACTIVE_TIMERS];
  get_active_timer_order(now, order);
  for (int i = 0; i < s_active_count; i++) {
    items[count].is_stopwatch = false;
    items[count].timer_idx = order[i];
    count++;
  }
  if (s_stopwatch.is_active) {
    items[count].is_stopwatch = true;
    items[count].timer_idx = -1;
    count++;
  }
  return count;
}

static int get_featured_active_index(time_t now) {
  if (s_active_count <= 0) return -1;
  if (s_featured_active_idx >= 0 && s_featured_active_idx < s_active_count) {
    return s_featured_active_idx;
  }

  int order[MAX_ACTIVE_TIMERS];
  get_active_timer_order(now, order);
  s_featured_active_idx = order[0];
  return order[0];
}

static RunningItem get_featured_running_item(time_t now) {
  if (s_featured_is_stopwatch && s_stopwatch.is_active) {
    return (RunningItem){ .is_stopwatch = true, .timer_idx = -1 };
  }
  if (s_active_count > 0) {
    s_featured_is_stopwatch = false;
    return (RunningItem){ .is_stopwatch = false, .timer_idx = get_featured_active_index(now) };
  }
  if (s_stopwatch.is_active) {
    s_featured_is_stopwatch = true;
    return (RunningItem){ .is_stopwatch = true, .timer_idx = -1 };
  }
  return (RunningItem){ .is_stopwatch = false, .timer_idx = -1 };
}

static void move_featured_item(int direction, time_t now) {
  RunningItem items[MAX_ACTIVE_TIMERS + 1];
  int total = build_running_items(now, items);
  if (total < 2) return;
  RunningItem featured = get_featured_running_item(now);
  int selected_pos = 0;
  while (selected_pos < total) {
    if (items[selected_pos].is_stopwatch == featured.is_stopwatch &&
        (featured.is_stopwatch || items[selected_pos].timer_idx == featured.timer_idx)) {
      break;
    }
    selected_pos++;
  }
  if (selected_pos >= total) selected_pos = 0;
  int next_pos = (selected_pos + direction + total) % total;
  if (items[next_pos].is_stopwatch) {
    s_featured_is_stopwatch = true;
    s_border_shows_stopwatch = true;
  } else {
    s_featured_is_stopwatch = false;
    s_featured_active_idx = items[next_pos].timer_idx;
    s_border_shows_stopwatch = false;
  }
}

static void open_or_start_stopwatch(void) {
  stop_select_animation(true);
  s_select_action_menu_open = false;
  s_creator_palette_open = false;
  s_timer_action_menu_open = false;
  s_timer_action_idx = -1;
  s_timer_action_is_stopwatch = false;

  if (!s_stopwatch.is_active) {
    time_t now_sec = 0;
    uint16_t now_ms = 0;
    time_ms(&now_sec, &now_ms);
    s_stopwatch.is_active = true;
    s_stopwatch.is_paused = false;
    s_stopwatch.start_sec = now_sec;
    s_stopwatch.start_ms = now_ms;
    s_stopwatch.elapsed_ms = 0;
    s_stopwatch.last_lap_ms = 0;
    s_stopwatch.lap_count = 0;
    s_stopwatch_last_drawn_sec = 0;
    save_stopwatch_state();
  }

  s_featured_is_stopwatch = true;
  s_border_shows_stopwatch = true;
  s_screen = SCREEN_RUNNING;
  update_stopwatch_ms_timer();
  mark_canvas_dirty();
}

static void toggle_stopwatch(void) {
  if (!s_stopwatch.is_active) return;
  time_t now_sec = 0;
  uint16_t now_ms = 0;
  time_ms(&now_sec, &now_ms);
  if (s_stopwatch.is_paused) {
    s_stopwatch.start_sec = now_sec;
    s_stopwatch.start_ms = now_ms;
    s_stopwatch.is_paused = false;
  } else {
    s_stopwatch.elapsed_ms = stopwatch_get_elapsed_ms(&s_stopwatch, now_sec, now_ms);
    s_stopwatch.is_paused = true;
  }
  save_stopwatch_state();
  update_stopwatch_ms_timer();
  mark_canvas_dirty();
}

static void record_stopwatch_lap(void) {
  if (!s_stopwatch.is_active) return;
  s_stopwatch.last_lap_ms = stopwatch_get_elapsed_ms_now();
  s_stopwatch.lap_count++;
  vibes_short_pulse();
  save_stopwatch_state();
  mark_canvas_dirty();
}

static void reset_stopwatch(void) {
  if (!s_stopwatch.is_active) return;
  s_stopwatch.is_paused = true;
  s_stopwatch.elapsed_ms = 0;
  s_stopwatch.last_lap_ms = 0;
  s_stopwatch.lap_count = 0;
  s_stopwatch_last_drawn_sec = 0;
  save_stopwatch_state();
  update_stopwatch_ms_timer();
  mark_canvas_dirty();
}

static void close_stopwatch(void) {
  s_timer_action_menu_open = false;
  s_timer_action_idx = -1;
  s_timer_action_is_stopwatch = false;
  memset(&s_stopwatch, 0, sizeof(s_stopwatch));
  s_featured_is_stopwatch = false;
  s_border_shows_stopwatch = false;
  save_stopwatch_state();
  if (s_active_count == 0) {
    s_featured_active_idx = -1;
    s_screen = SCREEN_SELECT;
    s_select_index = 0;
    s_select_action_menu_open = false;
    reset_select_idle_timeout();
    sync_select_rotation();
  }
  update_stopwatch_ms_timer();
  mark_canvas_dirty();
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

static void remove_saved_preset_at(int preset_idx) {
  for (int i = preset_idx; i < s_saved_count - 1; i++) {
    s_saved[i] = s_saved[i + 1];
  }
  s_saved_count--;
}

static void clear_active_preset_references(uint32_t duration_sec) {
  for (int i = 0; i < s_active_count; i++) {
    if (s_active[i].preset_duration_sec == duration_sec) {
      s_active[i].preset_duration_sec = 0;
    }
  }
}

static void save_edited_saved_preset(int preset_idx, uint32_t sec, uint8_t color_idx) {
  if (preset_idx < 0 || preset_idx >= s_saved_count || sec == 0) return;
  uint32_t previous_duration = s_saved[preset_idx].duration_sec;
  remove_saved_preset_at(preset_idx);
  add_or_update_saved_preset(sec, color_idx);
  for (int i = 0; i < s_active_count; i++) {
    if (s_active[i].preset_duration_sec == previous_duration) {
      s_active[i].preset_duration_sec = sec;
    }
  }
  for (int i = 0; i < s_saved_count; i++) {
    if (s_saved[i].duration_sec == sec) {
      s_select_index = i + 1;
      break;
    }
  }
  s_editing_saved_idx = -1;
  s_screen = SCREEN_SELECT;
  sync_select_rotation();
  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
}

static void delete_saved_preset(int preset_idx) {
  if (preset_idx < 0 || preset_idx >= s_saved_count) return;
  uint32_t duration_sec = s_saved[preset_idx].duration_sec;
  remove_saved_preset_at(preset_idx);
  clear_active_preset_references(duration_sec);
  if (s_select_index > s_saved_count) {
    s_select_index = s_saved_count;
  }
  s_select_action_menu_open = false;
  sync_select_rotation();
  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
}

static void start_timer_instance(uint32_t duration_sec, uint8_t color_idx, bool is_once_only) {
  if (duration_sec == 0) return;
  stop_select_animation(true);
  s_select_action_menu_open = false;
  s_creator_palette_open = false;
  s_timer_action_idx = -1;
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
    t->preset_duration_sec = !is_once_only && duration_exists_in_saved(duration_sec)
      ? duration_sec : 0;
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
  s_editing_saved_idx = -1;
  s_featured_active_idx = -1;
  s_featured_is_stopwatch = false;
  s_border_shows_stopwatch = false;
  s_timer_action_menu_open = false;
  s_timer_action_is_stopwatch = false;
  s_screen = SCREEN_RUNNING;
  update_stopwatch_ms_timer();

  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
  storage_schedule_next_wakeup(s_active, s_active_count);
  mark_canvas_dirty();
}

static void save_and_run_creator_timer(void) {
  uint32_t total_sec = (uint32_t)(s_edit_hours * 3600 +
                                  s_edit_minutes * 60 + s_edit_seconds);
  if (total_sec == 0) {
    s_prompt_save_or_once = false;
    s_show_zero_warning = true;
    vibes_short_pulse();
    mark_canvas_dirty();
    return;
  }
  add_or_update_saved_preset(total_sec, s_edit_color_idx);
  s_prompt_save_or_once = false;
  start_timer_instance(total_sec, s_edit_color_idx, false);
}

static void stop_alarm(void) {
#if defined(PBL_TOUCH)
  cancel_touch_double_tap();
#endif
  stop_alarm_flash();
  s_alarm_ringing = false;
  s_alarm_timer_valid = false;
  vibes_cancel();
  update_stopwatch_ms_timer();
  mark_canvas_dirty();
}

static void repeat_alarm_timer(void) {
  if (!s_alarm_timer_valid || s_alarm_timer.total_sec == 0) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Cannot repeat alarm: expired timer data is unavailable");
    stop_alarm();
    return;
  }

  ActiveTimer timer = s_alarm_timer;
#if defined(PBL_TOUCH)
  cancel_touch_double_tap();
#endif
  stop_alarm_flash();
  s_alarm_ringing = false;
  s_alarm_timer_valid = false;
  vibes_cancel();
  s_editing_active_idx = -1;
  start_timer_instance(timer.total_sec, timer.color_idx, timer.is_once_only);
}

static void snooze_alarm(bool subtract_response_time) {
  if (!s_alarm_ringing) return;

#if defined(PBL_TOUCH)
  cancel_touch_double_tap();
#endif
  stop_alarm_flash();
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

typedef enum {
  ALARM_ACTION_SNOOZE = 0,
  ALARM_ACTION_REPEAT,
  ALARM_ACTION_DISMISS
} AlarmAction;

static AlarmAction alarm_action_for_top(void) {
  switch (s_alarm_controls) {
    case ALARM_CONTROLS_SWIPE_UP_DISMISS: return ALARM_ACTION_DISMISS;
    case ALARM_CONTROLS_CLASSIC: return ALARM_ACTION_REPEAT;
    case ALARM_CONTROLS_PEBBLE_OS:
    default: return ALARM_ACTION_SNOOZE;
  }
}

static AlarmAction alarm_action_for_center(void) {
  switch (s_alarm_controls) {
    case ALARM_CONTROLS_CLASSIC: return ALARM_ACTION_DISMISS;
    case ALARM_CONTROLS_SWIPE_UP_DISMISS:
    case ALARM_CONTROLS_PEBBLE_OS:
    default: return ALARM_ACTION_REPEAT;
  }
}

static AlarmAction alarm_action_for_bottom(void) {
  switch (s_alarm_controls) {
    case ALARM_CONTROLS_SWIPE_UP_DISMISS:
    case ALARM_CONTROLS_CLASSIC: return ALARM_ACTION_SNOOZE;
    case ALARM_CONTROLS_PEBBLE_OS:
    default: return ALARM_ACTION_DISMISS;
  }
}

static const char *alarm_action_label(AlarmAction action) {
  switch (action) {
    case ALARM_ACTION_SNOOZE: return "Snooze";
    case ALARM_ACTION_REPEAT: return "Repeat";
    case ALARM_ACTION_DISMISS:
    default: return "Dismiss";
  }
}

static void perform_alarm_action(AlarmAction action) {
  switch (action) {
    case ALARM_ACTION_SNOOZE:
      snooze_alarm(false);
      break;
    case ALARM_ACTION_REPEAT:
      repeat_alarm_timer();
      break;
    case ALARM_ACTION_DISMISS:
    default:
      if (s_alarm_ringing) stop_alarm();
      break;
  }
}

static void remove_active_timer(int idx) {
  if (idx < 0 || idx >= s_active_count) return;
  s_timer_action_menu_open = false;
  s_timer_action_idx = -1;
  if (s_featured_active_idx == idx) s_featured_active_idx = -1;
  else if (s_featured_active_idx > idx) s_featured_active_idx--;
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
    s_featured_active_idx = -1;
    s_timer_action_menu_open = false;
    s_timer_action_is_stopwatch = false;
    if (s_stopwatch.is_active) {
      s_featured_is_stopwatch = true;
      s_border_shows_stopwatch = true;
    } else {
      s_screen = SCREEN_SELECT;
      s_select_index = 0;
      s_select_action_menu_open = false;
      reset_select_idle_timeout();
      sync_select_rotation();
    }
  }
  update_stopwatch_ms_timer();
  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
  storage_schedule_next_wakeup(s_active, s_active_count);
  mark_canvas_dirty();
}

static void open_creator_new(void) {
  stop_select_animation(true);
  s_select_action_menu_open = false;
  s_creator_palette_open = false;
  s_editing_active_idx = -1;
  s_editing_saved_idx = -1;
  s_creator_field = CREATOR_FIELD_MINUTES;
  s_edit_hours = 0;
  s_edit_minutes = 5;
  s_edit_seconds = 0;
  s_edit_color_idx = palette_next_available(&s_settings, s_active, s_active_count);
  s_show_zero_warning = false;
  s_prompt_save_or_once = false;
  s_screen = SCREEN_CREATOR;
  update_stopwatch_ms_timer();
  mark_canvas_dirty();
}

static void open_creator_edit_saved(int saved_idx) {
  if (saved_idx < 0 || saved_idx >= s_saved_count) return;
  stop_select_animation(true);
  s_select_action_menu_open = false;
  s_creator_palette_open = false;
  s_editing_active_idx = -1;
  s_editing_saved_idx = saved_idx;
  s_creator_field = CREATOR_FIELD_MINUTES;
  s_edit_hours = s_saved[saved_idx].duration_sec / 3600;
  s_edit_minutes = (s_saved[saved_idx].duration_sec % 3600) / 60;
  s_edit_seconds = s_saved[saved_idx].duration_sec % 60;
  s_edit_color_idx = s_saved[saved_idx].color_idx;
  s_show_zero_warning = false;
  s_prompt_save_or_once = false;
  s_screen = SCREEN_CREATOR;
  update_stopwatch_ms_timer();
  mark_canvas_dirty();
}

static void open_creator_edit_active(int active_idx) {
  if (active_idx < 0 || active_idx >= s_active_count) return;
  s_creator_palette_open = false;
  s_editing_saved_idx = -1;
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
  update_stopwatch_ms_timer();
  mark_canvas_dirty();
}

// --- Drawing Helpers ---

static void format_short_label(uint32_t sec, char *buf, size_t len) {
  if (sec >= 3600) {
    uint32_t h = sec / 3600;
    uint32_t m = (sec % 3600) / 60;
    if (m > 0) snprintf(buf, len, "%luh%lum", (unsigned long)h, (unsigned long)m);
    else snprintf(buf, len, "%luh", (unsigned long)h);
  } else if (sec >= 60) {
    uint32_t m = sec / 60;
    uint32_t s = sec % 60;
    if (s > 0) snprintf(buf, len, "%lum%lus", (unsigned long)m, (unsigned long)s);
    else snprintf(buf, len, "%lum", (unsigned long)m);
  } else {
    snprintf(buf, len, "%lus", (unsigned long)sec);
  }
}

#define SELECT_LABEL_MAX (MAX_SAVED_TIMERS + 3)
#define SELECT_LABEL_GAP 3
#define SELECT_FONT_MIN_HEIGHT 18

typedef struct {
  char text[16];
  GSize size;
  GColor color;
  int half_diagonal;
  bool view_timers;
  bool is_stopwatch;
} SelectLabel;

typedef struct {
  bool valid;
  bool has_custom_font;
  bool all_labels_fit;
  bool has_view_timers;
  bool has_stopwatch;
  DigitFontStyle font_style;
  uint8_t custom_font_size_percent;
  GRect inner_bounds;
  int safe_radius;
  int total_items;
  int selected;
  uint32_t durations[MAX_SAVED_TIMERS];
  SelectLabel labels[SELECT_LABEL_MAX];
  bool visible[SELECT_LABEL_MAX];
  int font_height;
  int ring_radius;
  int max_half_diagonal;
} SelectLayoutCache;

static SelectLayoutCache s_select_layout;

static int select_label_half_diagonal(GSize size) {
  float half_w = size.w / 2.0f;
  float half_h = size.h / 2.0f;
  return (int)(sqrtf(half_w * half_w + half_h * half_h) + 0.5f);
}

static int select_max_ring_radius(const SelectLabel *labels, int total_items,
                                  GRect inner_bounds, int safe_radius) {
  int radius = safe_radius;
#if !defined(PBL_ROUND)
  int half_w_bounds = inner_bounds.size.w / 2;
  int half_h_bounds = inner_bounds.size.h / 2;
#else
  (void)inner_bounds;
#endif
  for (int i = 0; i < total_items; i++) {
#if defined(PBL_ROUND)
    int item_radius = safe_radius - labels[i].half_diagonal - 2;
#else
    int radius_x = half_w_bounds - (labels[i].size.w + 1) / 2 - 2;
    int radius_y = half_h_bounds - (labels[i].size.h + 1) / 2 - 2;
    int item_radius = radius_x < radius_y ? radius_x : radius_y;
#endif
    if (item_radius < radius) radius = item_radius;
  }
  return radius > 0 ? radius : 0;
}

static bool select_label_pair_overlaps(const SelectLabel *a, const SelectLabel *b,
                                       int32_t chord) {
  int32_t min_dx = (a->size.w + b->size.w + 1) / 2 + SELECT_LABEL_GAP;
  int32_t min_dy = (a->size.h + b->size.h + 1) / 2 + SELECT_LABEL_GAP;
  return chord * chord < min_dx * min_dx + min_dy * min_dy;
}

static bool select_labels_fit(const SelectLabel *labels, int total_items, int radius) {
  for (int i = 0; i < total_items; i++) {
    for (int j = i + 1; j < total_items; j++) {
      int slots = j - i;
      if (slots > total_items / 2) slots = total_items - slots;
      int32_t half_angle = (TRIG_MAX_ANGLE * slots) / (2 * total_items);
      int32_t chord = (2 * radius * sin_lookup(half_angle)) / TRIG_MAX_RATIO;
      if (select_label_pair_overlaps(&labels[i], &labels[j], chord)) {
        return false;
      }
    }
  }
  return true;
}

static GSize measure_select_label(const SelectLabel *label, int font_height,
                                  DigitFontStyle style) {
  if (label->view_timers) {
    int icon_h = (font_height * 3) / 4;
    if (icon_h < 18) icon_h = 18;
    int icon_w = (icon_h * 4) / 3;
    return GSize(icon_w, icon_h);
  }
  if (label->is_stopwatch) {
    int icon_size = (font_height * 4) / 5;
    if (icon_size < 18) icon_size = 18;
    return GSize(icon_size, icon_size);
  }
  return render_select_text_size(label->text, font_height, style);
}

static void measure_select_labels(SelectLabel *labels, int total_items, int font_height,
                                  DigitFontStyle style) {
  for (int i = 0; i < total_items; i++) {
    labels[i].size = measure_select_label(&labels[i], font_height, style);
    labels[i].half_diagonal = select_label_half_diagonal(labels[i].size);
  }
}

static bool select_label_overlaps(const SelectLabel *labels, const bool *visible,
                                  int total_items, int radius, int candidate) {
  for (int i = 0; i < total_items; i++) {
    if (!visible[i]) continue;
    int slots = candidate - i;
    if (slots < 0) slots = -slots;
    if (slots > total_items / 2) slots = total_items - slots;
    int32_t half_angle = (TRIG_MAX_ANGLE * slots) / (2 * total_items);
    int32_t chord = (2 * radius * sin_lookup(half_angle)) / TRIG_MAX_RATIO;
    if (select_label_pair_overlaps(&labels[candidate], &labels[i], chord)) {
      return true;
    }
  }
  return false;
}

static int choose_select_label_height(SelectLabel *labels, int total_items,
                                      GRect inner_bounds, int safe_radius,
                                      int *ring_radius, bool *all_labels_fit,
                                      DigitFontStyle style) {
  int min_height = SELECT_FONT_MIN_HEIGHT;
  if (min_height > safe_radius / 2) min_height = safe_radius / 2;
  if (min_height < 9) min_height = 9;
  int max_height = (safe_radius * 2) / 3;
  if (max_height < min_height) max_height = min_height;
  int min_ring_radius = safe_radius / 4;
  if (min_ring_radius < 16) min_ring_radius = 16;

  int low = min_height;
  int high = max_height;
  int best_height = 0;
  int best_radius = 0;
  while (low <= high) {
    int mid = (low + high) / 2;
    measure_select_labels(labels, total_items, mid, style);
    int radius = select_max_ring_radius(labels, total_items, inner_bounds, safe_radius);
    if (radius >= min_ring_radius && select_labels_fit(labels, total_items, radius)) {
      best_height = mid;
      best_radius = radius;
      low = mid + 1;
    } else {
      high = mid - 1;
    }
  }

  if (best_height > 0) {
    measure_select_labels(labels, total_items, best_height, style);
    *ring_radius = best_radius;
    *all_labels_fit = true;
    return best_height;
  }

  int chosen_height = min_height;
  measure_select_labels(labels, total_items, chosen_height, style);
  int radius = select_max_ring_radius(labels, total_items, inner_bounds, safe_radius);
  while (radius < min_ring_radius && chosen_height > 12) {
    chosen_height--;
    measure_select_labels(labels, total_items, chosen_height, style);
    radius = select_max_ring_radius(labels, total_items, inner_bounds, safe_radius);
  }
  *ring_radius = radius;
  *all_labels_fit = false;
  return chosen_height;
}

static void choose_select_label_visibility(int total_items, int selected, int ring_radius,
                                           bool all_labels_fit, bool *visible,
                                           const SelectLabel *labels) {
  for (int i = 0; i < total_items; i++) {
    visible[i] = all_labels_fit;
  }
  if (all_labels_fit) return;

  for (int i = 0; i < total_items; i++) visible[i] = false;
  visible[selected] = true;
  for (int distance = 1; distance < total_items; distance++) {
    int before = (selected - distance + total_items) % total_items;
    int after = (selected + distance) % total_items;
    if (!select_label_overlaps(labels, visible, total_items, ring_radius, before)) {
      visible[before] = true;
    }
    if (after != before &&
        !select_label_overlaps(labels, visible, total_items, ring_radius, after)) {
      visible[after] = true;
    }
  }
}

static void draw_select_label(GContext *ctx, const SelectLabel *label, int font_height,
                              GRect box, GColor color, DigitFontStyle style,
                              bool real_light) {
  if (label->view_timers) {
    int center_x = box.origin.x + box.size.w / 2;
    int center_y = box.origin.y + box.size.h / 2;
    int rx = box.size.w / 2 - 2;
    int ry = box.size.h / 2 - 2;
    if (rx < 10) rx = 10;
    if (ry < 6) ry = 6;
    int clock_r = (ry * 2) / 3;
    if (clock_r < 4) clock_r = 4;
    int stroke_w = font_height >= 36 ? 3 : (font_height >= 24 ? 2 : 1);
    graphics_context_set_stroke_color(ctx, color);
    graphics_context_set_stroke_width(ctx, stroke_w);
    graphics_draw_line(ctx, GPoint(center_x - rx, center_y),
                       GPoint(center_x, center_y - ry));
    graphics_draw_line(ctx, GPoint(center_x, center_y - ry),
                       GPoint(center_x + rx, center_y));
    graphics_draw_line(ctx, GPoint(center_x - rx, center_y),
                       GPoint(center_x, center_y + ry));
    graphics_draw_line(ctx, GPoint(center_x, center_y + ry),
                       GPoint(center_x + rx, center_y));
    graphics_draw_circle(ctx, GPoint(center_x, center_y), clock_r);
    int hand_up = (clock_r * 3) / 4;
    if (hand_up < 3) hand_up = 3;
    int hand_x = clock_r / 2;
    if (hand_x < 2) hand_x = 2;
    int hand_y = clock_r / 4;
    if (hand_y < 1) hand_y = 1;
    graphics_draw_line(ctx, GPoint(center_x, center_y),
                       GPoint(center_x, center_y - hand_up));
    graphics_draw_line(ctx, GPoint(center_x, center_y),
                       GPoint(center_x + hand_x, center_y + hand_y));
    graphics_context_set_stroke_width(ctx, 1);
    return;
  }
  if (label->is_stopwatch) {
    render_stopwatch_icon(ctx, box, color, real_light);
    return;
  }

  render_select_text(ctx, label->text, box, font_height, style, color, real_light);
}

static void draw_device_popup_shape(GContext *ctx, GRect bounds, GColor fill,
                                    GColor outline, int corner_radius,
                                    bool draw_outline) {
#if defined(PBL_ROUND)
  GPoint center = grect_center_point(&bounds);
  int radius = (bounds.size.w < bounds.size.h
    ? bounds.size.w : bounds.size.h) / 2;
  graphics_context_set_fill_color(ctx, fill);
  graphics_fill_circle(ctx, center, radius);
  if (draw_outline) {
    graphics_context_set_stroke_color(ctx, outline);
    graphics_draw_circle(ctx, center, radius);
  }
#else
  graphics_context_set_fill_color(ctx, fill);
  graphics_fill_rect(ctx, bounds, corner_radius, GCornersAll);
  if (draw_outline) {
    graphics_context_set_stroke_color(ctx, outline);
    graphics_draw_round_rect(ctx, bounds, corner_radius);
  }
#endif
}

static void draw_select_screen(GContext *ctx, GRect bounds) {
  GPoint center = grect_center_point(&bounds);
  GRect inner_bounds = render_rings_get_inner_bounds(bounds, get_background_ring_count(), false);
  int min_dimension = inner_bounds.size.w < inner_bounds.size.h
    ? inner_bounds.size.w : inner_bounds.size.h;
  int safe_radius = min_dimension / 2;
  int total_items = select_item_count();
  DigitFontStyle font_style = (DigitFontStyle)s_settings.font_style;
  bool has_custom_font = render_digits_has_custom_font();
  bool show_view_timers = has_running_items();
  SelectLayoutCache *layout = &s_select_layout;
  bool layout_changed = !layout->valid ||
    !grect_equal(&layout->inner_bounds, &inner_bounds) ||
    layout->safe_radius != safe_radius ||
    layout->total_items != total_items ||
    layout->has_view_timers != show_view_timers ||
    layout->has_stopwatch != s_stopwatch_enabled ||
    layout->font_style != font_style ||
    layout->has_custom_font != has_custom_font ||
    layout->custom_font_size_percent != s_imported_font_size_percent;
  if (!layout_changed) {
    for (int i = 0; i < s_saved_count; i++) {
      if (layout->durations[i] != s_saved[i].duration_sec) {
        layout_changed = true;
        break;
      }
    }
  }

  if (layout_changed) {
    layout->inner_bounds = inner_bounds;
    layout->safe_radius = safe_radius;
    layout->total_items = total_items;
    layout->has_view_timers = show_view_timers;
    layout->has_stopwatch = s_stopwatch_enabled;
    layout->selected = s_select_index;
    layout->font_style = font_style;
    layout->has_custom_font = has_custom_font;
    layout->custom_font_size_percent = s_imported_font_size_percent;
    for (int i = 0; i < total_items; i++) {
      layout->labels[i].view_timers = select_item_is_view_timers(i);
      layout->labels[i].is_stopwatch = select_item_is_stopwatch(i);
      if (i == 0) {
        snprintf(layout->labels[i].text, sizeof(layout->labels[i].text), "+");
      } else if (layout->labels[i].view_timers || layout->labels[i].is_stopwatch) {
        layout->labels[i].text[0] = '\0';
      } else {
        SavedTimer *timer = &s_saved[i - 1];
        format_short_label(timer->duration_sec, layout->labels[i].text,
                           sizeof(layout->labels[i].text));
        layout->durations[i - 1] = timer->duration_sec;
      }
    }
    layout->font_height = choose_select_label_height(
      layout->labels, total_items, inner_bounds, safe_radius,
      &layout->ring_radius, &layout->all_labels_fit, font_style);
    layout->max_half_diagonal = 0;
    for (int i = 0; i < total_items; i++) {
      if (layout->labels[i].half_diagonal > layout->max_half_diagonal) {
        layout->max_half_diagonal = layout->labels[i].half_diagonal;
      }
    }
    layout->valid = true;
  }
  if (layout_changed || layout->selected != s_select_index) {
    choose_select_label_visibility(total_items, s_select_index, layout->ring_radius,
                                   layout->all_labels_fit, layout->visible,
                                   layout->labels);
    layout->selected = s_select_index;
  }

  for (int i = 0; i < total_items; i++) {
    if (i == 0 || layout->labels[i].view_timers || layout->labels[i].is_stopwatch) {
      layout->labels[i].color = GColorWhite;
    } else {
      layout->labels[i].color = palette_get_color(&s_settings, s_saved[i - 1].color_idx);
      if (layout->labels[i].color.argb == GColorBlack.argb) {
        layout->labels[i].color = GColorLightGray;
      }
    }
  }

  SelectLabel *labels = layout->labels;
  bool *visible = layout->visible;
  int ring_radius = layout->ring_radius;
  int font_height = layout->font_height;
  GFont font_popup = fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);

  for (int i = 0; i < total_items; i++) {
    if (!visible[i]) continue;
    float item_offset = (float)i - s_select_rotation;
    float half_ring = (float)total_items / 2.0f;
    while (item_offset >= half_ring) item_offset -= total_items;
    while (item_offset < -half_ring) item_offset += total_items;
    int32_t angle = (int32_t)(TRIG_MAX_ANGLE * item_offset / total_items);
    while (angle < 0) angle += TRIG_MAX_ANGLE;
    while (angle >= TRIG_MAX_ANGLE) angle -= TRIG_MAX_ANGLE;
    int ix = center.x + (sin_lookup(angle) * ring_radius) / TRIG_MAX_RATIO;
    int iy = center.y - (cos_lookup(angle) * ring_radius) / TRIG_MAX_RATIO;
    GRect text_box = GRect(ix - labels[i].size.w / 2, iy - labels[i].size.h / 2,
                           labels[i].size.w, labels[i].size.h);

    draw_select_label(ctx, &labels[i], font_height, text_box,
                      i == s_select_index ? GColorWhite : labels[i].color,
                      font_style, s_lcd_real_light);
  }

  if (s_select_action_menu_open && s_select_index > 0) {
    int menu_radius = safe_radius - 2;
    if (menu_radius > 34) menu_radius = 34;
    if (menu_radius < 1) menu_radius = 1;
    GRect menu = GRect(center.x - menu_radius, center.y - menu_radius,
                       menu_radius * 2, menu_radius * 2);
    draw_device_popup_shape(ctx, menu, GColorDarkGray, GColorWhite,
                            menu_radius / 4, true);
    graphics_context_set_text_color(ctx, GColorWhite);
    int menu_text_width = menu_radius * 2 - 4;
    graphics_draw_text(ctx, "EDIT ^", font_popup,
                       GRect(center.x - menu_text_width / 2, center.y - 16,
                             menu_text_width, 18),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
    graphics_draw_text(ctx, "DELETE v", font_popup,
                       GRect(center.x - menu_text_width / 2, center.y + 1,
                             menu_text_width, 18),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }
}

typedef struct {
  float x;
  float y;
} PalettePoint;

typedef struct {
  GPoint center;
  int radius;
  int outline_width;
} PaletteSwatch;

static int build_palette_swatches(GRect bounds, PaletteSwatch *swatches) {
  int count = s_settings.palette_count;
  if (count < 1 || count > PALETTE_SIZE) return 0;

  PalettePoint points[PALETTE_SIZE];
  float min_spacing = 1.0f;
  if (count == 1) {
    points[0] = (PalettePoint){0.0f, 0.0f};
  } else if (count == 2) {
    points[0] = (PalettePoint){-0.5f, 0.0f};
    points[1] = (PalettePoint){0.5f, 0.0f};
  } else if (count <= 6) {
    float step = 6.28318530718f / count;
    for (int i = 0; i < count; i++) {
      float angle = -1.57079632679f + step * i;
      points[i] = (PalettePoint){cosf(angle), sinf(angle)};
    }
    min_spacing = 2.0f * sinf(3.14159265359f / count);
  } else if (count <= 12) {
    points[0] = (PalettePoint){0.0f, 0.0f};
    int outer_count = count - 1;
    float step = 6.28318530718f / outer_count;
    for (int i = 0; i < outer_count; i++) {
      float angle = -1.57079632679f + step * i;
      points[i + 1] = (PalettePoint){cosf(angle), sinf(angle)};
    }
    min_spacing = 2.0f * sinf(3.14159265359f / outer_count);
    if (min_spacing > 1.0f) min_spacing = 1.0f;
  } else {
    points[0] = (PalettePoint){0.0f, 0.0f};
    int point_count = 1;
    static const int8_t direction_q[6] = {1, 1, 0, -1, -1, 0};
    static const int8_t direction_r[6] = {0, -1, -1, 0, 1, 1};
    for (int ring = 1; point_count < count; ring++) {
      PalettePoint ring_points[30];
      int ring_count = 0;
      int q = -ring;
      int r = ring;
      for (int side = 0; side < 6; side++) {
        for (int step = 0; step < ring; step++) {
          ring_points[ring_count++] = (PalettePoint){
            (float)q + (float)r * 0.5f,
            (float)r * 0.86602540378f
          };
          q += direction_q[side];
          r += direction_r[side];
        }
      }
      int take = count - point_count;
      if (take > ring_count) take = ring_count;
      for (int i = 0; i < take; i++) {
        int ring_index = ((2 * i + 1) * ring_count) / (2 * take);
        points[point_count++] = ring_points[ring_index];
      }
    }
  }

#if !defined(PBL_ROUND)
  if (count != 7) {
    float best_radius = -1.0f;
    PalettePoint candidate[PALETTE_SIZE];
    for (int rows = 1; rows <= count; rows++) {
      int base_row_count = count / rows;
      int extra_rows = count % rows;
      for (int orientation = 0; orientation < 2; orientation++) {
        int point_count = 0;
        for (int row = 0; row < rows; row++) {
          int row_count = base_row_count + (row < extra_rows ? 1 : 0);
          for (int column = 0; column < row_count; column++) {
            float x = column - (row_count - 1) / 2.0f;
            float y = row - (rows - 1) / 2.0f;
            candidate[point_count++] = orientation == 0
              ? (PalettePoint){x, y} : (PalettePoint){y, x};
          }
        }

        float candidate_mean_x = 0.0f;
        float candidate_mean_y = 0.0f;
        for (int i = 0; i < count; i++) {
          candidate_mean_x += candidate[i].x;
          candidate_mean_y += candidate[i].y;
        }
        candidate_mean_x /= count;
        candidate_mean_y /= count;

        float candidate_max_x = 0.0f;
        float candidate_max_y = 0.0f;
        for (int i = 0; i < count; i++) {
          float x = fabsf(candidate[i].x - candidate_mean_x);
          float y = fabsf(candidate[i].y - candidate_mean_y);
          if (x > candidate_max_x) candidate_max_x = x;
          if (y > candidate_max_y) candidate_max_y = y;
        }
        float half_width = bounds.size.w / 2.0f - 1.0f;
        float half_height = bounds.size.h / 2.0f - 1.0f;
        float scale_x = half_width / (candidate_max_x + 0.5f);
        float scale_y = half_height / (candidate_max_y + 0.5f);
        float candidate_scale = scale_x < scale_y ? scale_x : scale_y;
        float candidate_radius = candidate_scale * 0.5f;
        if (candidate_radius > best_radius) {
          best_radius = candidate_radius;
          memcpy(points, candidate, count * sizeof(PalettePoint));
        }
      }
    }
    min_spacing = 1.0f;
  }
#endif

  float mean_x = 0.0f;
  float mean_y = 0.0f;
  for (int i = 0; i < count; i++) {
    mean_x += points[i].x;
    mean_y += points[i].y;
  }
  mean_x /= count;
  mean_y /= count;

  float max_x = 0.0f;
  float max_y = 0.0f;
  float max_radius = 0.0f;
  for (int i = 0; i < count; i++) {
    points[i].x -= mean_x;
    points[i].y -= mean_y;
    float x = fabsf(points[i].x);
    float y = fabsf(points[i].y);
    if (x > max_x) max_x = x;
    if (y > max_y) max_y = y;
    float radius = sqrtf(x * x + y * y);
    if (radius > max_radius) max_radius = radius;
  }

  float scale;
#if defined(PBL_ROUND)
  float container_radius = (bounds.size.w < bounds.size.h
    ? bounds.size.w : bounds.size.h) / 2.0f - 2.0f;
  scale = (container_radius - 1.0f) / (max_radius + min_spacing / 2.0f);
#else
  float half_width = bounds.size.w / 2.0f - 1.0f;
  float half_height = bounds.size.h / 2.0f - 1.0f;
  float scale_x = half_width / (max_x + min_spacing / 2.0f);
  float scale_y = half_height / (max_y + min_spacing / 2.0f);
  scale = scale_x < scale_y ? scale_x : scale_y;
#endif

  GPoint origin = grect_center_point(&bounds);
  int max_swatch_radius = (int)floorf(scale * min_spacing / 2.0f);
  if (max_swatch_radius < 1) max_swatch_radius = 1;
  int padding = max_swatch_radius / 16;
  if (max_swatch_radius >= 6 && padding < 1) padding = 1;
  int swatch_radius = max_swatch_radius - padding;
  if (swatch_radius < 1) swatch_radius = 1;
  int outline_width = swatch_radius / 12;
  if (outline_width < 1) outline_width = 1;
  for (int i = 0; i < count; i++) {
    swatches[i].center = GPoint(origin.x + (int)roundf(points[i].x * scale),
                                origin.y + (int)roundf(points[i].y * scale));
    swatches[i].radius = swatch_radius;
    swatches[i].outline_width = outline_width;
  }
  return count;
}

static void draw_creator_palette(GContext *ctx, GRect bounds) {
#if defined(PBL_ROUND)
  GPoint center = grect_center_point(&bounds);
  int background_radius = (bounds.size.w < bounds.size.h
    ? bounds.size.w : bounds.size.h) / 2;
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_circle(ctx, center, background_radius);
#else
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);
#endif

  PaletteSwatch swatches[PALETTE_SIZE];
  int count = build_palette_swatches(bounds, swatches);
  for (int i = 0; i < count; i++) {
    bool selected = s_settings.palette_order[i] == s_edit_color_idx;
    int outline_width = swatches[i].outline_width;
    if (selected && swatches[i].radius >= 16) {
      int selected_outline_width = swatches[i].radius / 8;
      if (selected_outline_width > outline_width) {
        outline_width = selected_outline_width;
      }
    }
    int inner_radius = swatches[i].radius - outline_width;
    if (inner_radius < 0) inner_radius = 0;
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_circle(ctx, swatches[i].center, swatches[i].radius);
    graphics_context_set_fill_color(ctx, palette_get_color(
      &s_settings, s_settings.palette_order[i]));
    graphics_fill_circle(ctx, swatches[i].center, inner_radius);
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
    GRect warning = GRect(center.x - 48, center.y - 48, 96, 96);
    draw_device_popup_shape(ctx, warning, GColorBulgarianRose, GColorWhite, 16, true);
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, "Set time > 0s!", font_lbl, GRect(center.x - 44, center.y - 9, 88, 18),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  } else if (s_prompt_save_or_once) {
    GRect popup = GRect(center.x - 56, center.y - 56, 112, 112);
    draw_device_popup_shape(ctx, popup, GColorDarkGray, active_col, 18, true);
    graphics_context_set_text_color(ctx, GColorWhite);
    bool show_touch_hints = false;
#if defined(PBL_TOUCH)
    show_touch_hints = touch_service_is_enabled();
#endif
    const char *prompt = show_touch_hints
      ? "Tap/SEL: Save+Run\nTap/DOWN: Once"
      : "UP/SEL: Save+Run\nDOWN: Once Only";
    graphics_draw_text(ctx, prompt, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(center.x - 50, center.y - 20, 100, 40),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  } else {
    char hint[32];
    if (s_color_flash_ticks > 0) {
      snprintf(hint, sizeof(hint), "Color: %s", palette_get_name(s_edit_color_idx));
    } else {
      bool show_touch_hints = false;
#if defined(PBL_TOUCH)
      show_touch_hints = touch_service_is_enabled();
#endif
      snprintf(hint, sizeof(hint),
               show_touch_hints ? "Hold time: Palette" : "Hold SEL: Color");
    }
    graphics_context_set_text_color(ctx, active_col);
    graphics_draw_text(ctx, hint, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(center.x - 56, center.y + 18, 112, 18), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }
  if (s_creator_palette_open) draw_creator_palette(ctx, bounds);
}

static void measure_stopwatch_row_layout(uint64_t elapsed_ms, uint8_t frac_digits,
                                         GSize max_size, int fixed_hour_digits,
                                         bool with_icon, int *out_icon_size,
                                         int *out_icon_gap, GSize *out_digits_size) {
  if (!with_icon) {
    *out_icon_size = 0;
    *out_icon_gap = 0;
    *out_digits_size = render_stopwatch_digits_size(elapsed_ms, frac_digits,
                                                    max_size, fixed_hour_digits);
    return;
  }

  int gap = max_size.h >= 24 ? 4 : 3;
  int est_icon = (max_size.h * 3) / 4;
  if (est_icon < 10) est_icon = 10;
  if (est_icon > max_size.h) est_icon = max_size.h;
  if (est_icon + gap >= max_size.w) {
    est_icon = max_size.w / 4;
    if (est_icon < 8) est_icon = 8;
  }

  int digit_max_w = max_size.w - est_icon - gap;
  if (digit_max_w < 1) {
    *out_icon_size = 0;
    *out_icon_gap = 0;
    *out_digits_size = GSize(0, 0);
    return;
  }

  GSize dsize = render_stopwatch_digits_size(elapsed_ms, frac_digits,
                                             GSize(digit_max_w, max_size.h),
                                             fixed_hour_digits);
  if (dsize.w < 1 || dsize.h < 1) {
    *out_icon_size = 0;
    *out_icon_gap = 0;
    *out_digits_size = GSize(0, 0);
    return;
  }

  int icon_size = dsize.h;
  if (icon_size < 10) icon_size = 10;
  if (icon_size > max_size.h) icon_size = max_size.h;
  if (icon_size != est_icon && max_size.w - icon_size - gap > 0) {
    dsize = render_stopwatch_digits_size(elapsed_ms, frac_digits,
                                         GSize(max_size.w - icon_size - gap, max_size.h),
                                         fixed_hour_digits);
    if (dsize.h > 0 && dsize.h < icon_size) {
      icon_size = dsize.h < 10 ? 10 : dsize.h;
    }
  }
  *out_icon_size = icon_size;
  *out_icon_gap = gap;
  *out_digits_size = dsize;
}

static void draw_stopwatch_row(GContext *ctx, uint64_t elapsed_ms, uint8_t frac_digits,
                               GRect box, GColor color, bool real_light,
                               int fixed_hour_digits, bool with_icon) {
  if (!with_icon) {
    render_stopwatch_digits(ctx, elapsed_ms, frac_digits, box,
                            (DigitFontStyle)s_settings.font_style, color,
                            real_light, fixed_hour_digits);
    return;
  }

  int icon_size = 0;
  int icon_gap = 0;
  GSize dsize = GSize(0, 0);
  measure_stopwatch_row_layout(elapsed_ms, frac_digits, box.size, fixed_hour_digits,
                               true, &icon_size, &icon_gap, &dsize);
  if (dsize.w < 1 || dsize.h < 1) return;

  int total_w = icon_size + icon_gap + dsize.w;
  int start_x = box.origin.x + (box.size.w - total_w) / 2;
  int icon_y = box.origin.y + (box.size.h - icon_size) / 2;
  render_stopwatch_icon(ctx, GRect(start_x, icon_y, icon_size, icon_size),
                        color, real_light);
  render_stopwatch_digits(ctx, elapsed_ms, frac_digits,
                          GRect(start_x + icon_size + icon_gap, box.origin.y,
                                dsize.w, box.size.h),
                          (DigitFontStyle)s_settings.font_style, color,
                          real_light, fixed_hour_digits);
}

#if defined(PBL_ROUND)
static GRect fit_running_box_to_circle(uint32_t seconds, GRect box,
                                      GPoint center, int radius, int hour_digits) {
  for (int width = box.size.w; width > 0; width--) {
    GSize digits = hour_digits < 0
      ? render_time_digits_size(seconds, GSize(width, box.size.h))
      : render_time_digits_aligned_size(seconds, GSize(width, box.size.h),
                                        (uint8_t)hour_digits);
    if (digits.w < 1 || digits.h < 1) continue;

    int glyph_top = box.origin.y + (box.size.h - digits.h) / 2;
    int glyph_bottom = glyph_top + digits.h - 1;
    int top_offset = glyph_top - center.y;
    if (top_offset < 0) top_offset = -top_offset;
    int bottom_offset = glyph_bottom - center.y;
    if (bottom_offset < 0) bottom_offset = -bottom_offset;
    int max_offset = top_offset > bottom_offset ? top_offset : bottom_offset;
    if (max_offset >= radius) continue;

    float remaining = (float)(radius * radius - max_offset * max_offset);
    int arc_width = (int)(2.0f * sqrtf(remaining)) - 2;
    if (digits.w <= arc_width) {
      box.size.w = width;
      box.origin.x = center.x - width / 2;
      return box;
    }
  }
  box.size.w = 0;
  return box;
}

static GRect fit_stopwatch_box_to_circle(uint64_t elapsed_ms, uint8_t frac_digits,
                                         GRect box, GPoint center, int radius,
                                         int hour_digits, bool with_icon) {
  for (int width = box.size.w; width > 0; width--) {
    int icon_size = 0;
    int icon_gap = 0;
    GSize digits = GSize(0, 0);
    measure_stopwatch_row_layout(elapsed_ms, frac_digits, GSize(width, box.size.h),
                                 hour_digits, with_icon, &icon_size, &icon_gap, &digits);
    if (digits.w < 1 || digits.h < 1) continue;

    int total_w = (with_icon ? icon_size + icon_gap : 0) + digits.w;
    int total_h = icon_size > digits.h ? icon_size : digits.h;
    int glyph_top = box.origin.y + (box.size.h - total_h) / 2;
    int glyph_bottom = glyph_top + total_h - 1;
    int top_offset = glyph_top - center.y;
    if (top_offset < 0) top_offset = -top_offset;
    int bottom_offset = glyph_bottom - center.y;
    if (bottom_offset < 0) bottom_offset = -bottom_offset;
    int max_offset = top_offset > bottom_offset ? top_offset : bottom_offset;
    if (max_offset >= radius) continue;

    float remaining = (float)(radius * radius - max_offset * max_offset);
    int arc_width = (int)(2.0f * sqrtf(remaining)) - 2;
    if (total_w <= arc_width) {
      box.size.w = width;
      box.origin.x = center.x - width / 2;
      return box;
    }
  }
  box.size.w = 0;
  return box;
}
#endif

static GColor get_primary_tint_color(void) {
  switch (s_primary_tint) {
    case PRIMARY_TINT_RED: return GColorRed;
    case PRIMARY_TINT_AMBER: return GColorChromeYellow;
    case PRIMARY_TINT_GREEN: return GColorGreen;
    case PRIMARY_TINT_CYAN: return GColorCyan;
    case PRIMARY_TINT_WHITE:
    default: return GColorWhite;
  }
}

static GRect running_action_menu_bounds(GPoint center) {
  return GRect(center.x - 58, center.y - 58, 116, 116);
}

static void format_stopwatch_lap_text(uint16_t lap_num, uint64_t lap_ms,
                                      bool show_ms, char *buf, size_t len) {
  uint32_t total_sec = (uint32_t)(lap_ms / 1000ULL);
  uint32_t ms = (uint32_t)(lap_ms % 1000ULL);
  uint32_t hrs = total_sec / 3600;
  uint32_t mins = (total_sec % 3600) / 60;
  uint32_t secs = total_sec % 60;
  if (hrs > 0) {
    if (show_ms) {
      snprintf(buf, len, "L%u %lu:%02lu:%02lu.%03lu", (unsigned)lap_num,
               (unsigned long)hrs, (unsigned long)mins, (unsigned long)secs,
               (unsigned long)ms);
    } else {
      snprintf(buf, len, "L%u %lu:%02lu:%02lu", (unsigned)lap_num,
               (unsigned long)hrs, (unsigned long)mins, (unsigned long)secs);
    }
  } else {
    if (show_ms) {
      snprintf(buf, len, "L%u %lu:%02lu.%03lu", (unsigned)lap_num,
               (unsigned long)mins, (unsigned long)secs, (unsigned long)ms);
    } else {
      snprintf(buf, len, "L%u %lu:%02lu", (unsigned)lap_num,
               (unsigned long)mins, (unsigned long)secs);
    }
  }
}

static bool running_action_cancel_on_top(void) {
  return s_alarm_controls == ALARM_CONTROLS_SWIPE_UP_DISMISS;
}

static void perform_running_action_cancel_or_close(void) {
  if (s_timer_action_is_stopwatch) {
    close_stopwatch();
    return;
  }
  int idx = s_timer_action_idx >= 0 ? s_timer_action_idx :
    get_featured_active_index(time(NULL));
  remove_active_timer(idx);
  mark_canvas_dirty();
}

static void perform_running_action_edit_or_reset(void) {
  if (s_timer_action_is_stopwatch) {
    s_timer_action_menu_open = false;
    s_timer_action_is_stopwatch = false;
    s_timer_action_idx = -1;
    reset_stopwatch();
    return;
  }
  int idx = s_timer_action_idx >= 0 ? s_timer_action_idx :
    get_featured_active_index(time(NULL));
  s_timer_action_menu_open = false;
  s_timer_action_idx = -1;
  open_creator_edit_active(idx);
}

static void draw_running_screen(GContext *ctx, GRect bounds, time_t now) {
  RunningItem items[MAX_ACTIVE_TIMERS + 1];
  int total_running = build_running_items(now, items);
  if (total_running <= 0) return;

#if defined(PBL_TOUCH)
  memset(s_running_touch_bounds, 0, sizeof(s_running_touch_bounds));
  s_stopwatch_touch_bounds = GRectZero;
#endif
  GPoint center = grect_center_point(&bounds);
  GRect inner_bounds = render_rings_get_inner_bounds(bounds, get_background_ring_count(), false);
#if defined(PBL_ROUND)
  int circle_radius = (inner_bounds.size.w < inner_bounds.size.h
    ? inner_bounds.size.w : inner_bounds.size.h) / 2 - 6;
  if (circle_radius < 1) return;
  int vertical_padding = circle_radius > 6 ? 6 : 0;
  int content_height = 2 * (circle_radius - vertical_padding);
  GRect content = GRect(center.x - circle_radius,
                        center.y - content_height / 2,
                        circle_radius * 2, content_height);
#else
  GRect content = grect_inset(inner_bounds, GEdgeInsets(6));
#endif
  RunningItem featured = get_featured_running_item(now);
  uint64_t sw_elapsed_ms = s_stopwatch.is_active ? stopwatch_get_elapsed_ms_now() : 0;
  uint8_t sw_frac = stopwatch_frac_digits(false);

  if (total_running == 1) {
    if (featured.is_stopwatch) {
      GColor sw_col = s_stopwatch.is_paused ? GColorDarkGray : get_primary_tint_color();
      bool sw_real_light = s_lcd_real_light && !s_stopwatch.is_paused;
      bool has_lap = s_stopwatch.lap_count > 0;
#if defined(PBL_ROUND)
      int main_h = has_lap ? (circle_radius * 3) / 4 : circle_radius;
      int main_y = has_lap ? (center.y - main_h / 2 - 12) : (center.y - main_h / 2);
      GRect main_box = GRect(center.x - circle_radius, main_y,
                             circle_radius * 2, main_h);
      main_box = fit_stopwatch_box_to_circle(sw_elapsed_ms, sw_frac, main_box,
                                             center, circle_radius, -1, false);
#else
      GRect main_box = has_lap
        ? GRect(content.origin.x, content.origin.y, content.size.w, (content.size.h * 2) / 3)
        : content;
#endif
      if (main_box.size.w > 0) {
#if defined(PBL_TOUCH)
        s_stopwatch_touch_bounds = main_box;
#endif
        draw_stopwatch_row(ctx, sw_elapsed_ms, sw_frac, main_box, sw_col,
                           sw_real_light, -1, false);
      }
      if (has_lap) {
        char lap_buf[32];
        format_stopwatch_lap_text(s_stopwatch.lap_count, s_stopwatch.last_lap_ms,
                                  s_stopwatch_ms_enabled, lap_buf, sizeof(lap_buf));
        GColor lap_col = palette_get_color(&s_settings, s_settings.palette_order[0]);
        if (lap_col.argb == GColorBlack.argb) lap_col = GColorLightGray;
        graphics_context_set_text_color(ctx, lap_col);
        int lap_y = main_box.origin.y + main_box.size.h + 2;
        GRect lap_box = GRect(content.origin.x, lap_y, content.size.w, 22);
        graphics_draw_text(ctx, lap_buf, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                           lap_box, GTextOverflowModeTrailingEllipsis,
                           GTextAlignmentCenter, NULL);
      }
    } else {
      int featured_idx = featured.timer_idx;
      ActiveTimer *feat = &s_active[featured_idx];
      uint32_t feat_rem = get_remaining_sec(feat, now);
      GColor feat_col = feat->is_paused ? GColorDarkGray : get_primary_tint_color();
      bool feat_real_light = s_lcd_real_light && !feat->is_paused;
#if defined(PBL_ROUND)
      GRect main_box = GRect(center.x - circle_radius,
                             center.y - circle_radius / 2,
                             circle_radius * 2, circle_radius);
      main_box = fit_running_box_to_circle(feat_rem, main_box, center, circle_radius, -1);
#else
      GRect main_box = content;
#endif
      if (main_box.size.w > 0) {
#if defined(PBL_TOUCH)
        s_running_touch_bounds[featured_idx] = main_box;
#endif
        render_time_digits(ctx, feat_rem, main_box,
                           (DigitFontStyle)s_settings.font_style, feat_col,
                           feat_real_light);
      }
    }
  } else {
    int row_gap = 2;
    int usable_height = content.size.h - row_gap * (total_running - 1);
    int row_unit = usable_height / (total_running + 1);
    if (row_unit < 1) row_unit = 1;
    int featured_height = row_unit * 2;
    GRect featured_box = GRect(content.origin.x, content.origin.y,
                               content.size.w, featured_height);

    if (featured.is_stopwatch) {
      GColor feat_col = s_stopwatch.is_paused ? GColorDarkGray : get_primary_tint_color();
      bool feat_real_light = s_lcd_real_light && !s_stopwatch.is_paused;
#if defined(PBL_ROUND)
      featured_box = fit_stopwatch_box_to_circle(sw_elapsed_ms, sw_frac, featured_box,
                                                 center, circle_radius, -1, true);
#endif
      if (featured_box.size.w > 0) {
#if defined(PBL_TOUCH)
        s_stopwatch_touch_bounds = featured_box;
#endif
        draw_stopwatch_row(ctx, sw_elapsed_ms, sw_frac, featured_box, feat_col,
                           feat_real_light, -1, true);
      }
    } else {
      int featured_idx = featured.timer_idx;
      ActiveTimer *feat = &s_active[featured_idx];
      uint32_t feat_rem = get_remaining_sec(feat, now);
      GColor feat_col = feat->is_paused ? GColorDarkGray : get_primary_tint_color();
      bool feat_real_light = s_lcd_real_light && !feat->is_paused;
#if defined(PBL_ROUND)
      featured_box = fit_running_box_to_circle(feat_rem, featured_box, center,
                                               circle_radius, -1);
#endif
      if (featured_box.size.w > 0) {
#if defined(PBL_TOUCH)
        s_running_touch_bounds[featured_idx] = featured_box;
#endif
        render_time_digits(ctx, feat_rem, featured_box,
                           (DigitFontStyle)s_settings.font_style, feat_col,
                           feat_real_light);
      }
    }

    int secondary_width = content.size.w * 4 / 5;
    if (secondary_width < 1) secondary_width = content.size.w;
    int secondary_x = content.origin.x + (content.size.w - secondary_width) / 2;
    int row_y = content.origin.y + featured_height + row_gap;
    int secondary_row = 0;
    int secondary_count = total_running - 1;
    int secondary_height = usable_height - featured_height;
    int secondary_row_height = secondary_height / secondary_count;
    int taller_rows = secondary_height % secondary_count;
    uint32_t max_secondary_hours = 0;
    for (int i = 0; i < total_running; i++) {
      if (items[i].is_stopwatch == featured.is_stopwatch &&
          (featured.is_stopwatch || items[i].timer_idx == featured.timer_idx)) {
        continue;
      }
      uint32_t hours = items[i].is_stopwatch
        ? (uint32_t)(sw_elapsed_ms / 3600000ULL)
        : s_active[items[i].timer_idx].total_sec / 3600;
      if (hours > max_secondary_hours) max_secondary_hours = hours;
    }
    int hour_digits = 0;
    while (max_secondary_hours > 0) {
      hour_digits++;
      max_secondary_hours /= 10;
    }
    int common_secondary_width = secondary_width;
#if defined(PBL_ROUND)
    int probe_y = row_y;
    int probe_row = 0;
    for (int i = 0; i < total_running; i++) {
      if (items[i].is_stopwatch == featured.is_stopwatch &&
          (featured.is_stopwatch || items[i].timer_idx == featured.timer_idx)) {
        continue;
      }
      int row_height = secondary_row_height + (probe_row < taller_rows ? 1 : 0);
      if (row_height < 1) break;
      GRect probe = GRect(secondary_x, probe_y, secondary_width, secondary_row_height);
      GRect fitted;
      if (items[i].is_stopwatch) {
        fitted = fit_stopwatch_box_to_circle(sw_elapsed_ms, sw_frac, probe,
                                             center, circle_radius,
                                             sw_frac > 0 ? -1 : hour_digits, true);
      } else {
        fitted = fit_running_box_to_circle(
          get_remaining_sec(&s_active[items[i].timer_idx], now), probe, center,
          circle_radius, hour_digits);
      }
      if (fitted.size.w > 0 && fitted.size.w < common_secondary_width) {
        common_secondary_width = fitted.size.w;
      }
      probe_y += row_height + row_gap;
      probe_row++;
    }
#endif
    for (int i = 0; i < total_running; i++) {
      if (items[i].is_stopwatch == featured.is_stopwatch &&
          (featured.is_stopwatch || items[i].timer_idx == featured.timer_idx)) {
        continue;
      }

      int row_height = secondary_row_height + (secondary_row < taller_rows ? 1 : 0);
      if (row_height < 1) break;

      GRect row = GRect(secondary_x, row_y, common_secondary_width,
                        secondary_row_height);
      if (items[i].is_stopwatch) {
        GColor sw_col = s_stopwatch.is_paused ? GColorDarkGray :
          palette_get_color(&s_settings, s_settings.palette_order[0]);
        if (!s_stopwatch.is_paused && sw_col.argb == GColorBlack.argb) {
          sw_col = GColorLightGray;
        }
        int sw_hour_digits = sw_frac > 0 ? -1 : hour_digits;
#if defined(PBL_ROUND)
        GRect fitted = fit_stopwatch_box_to_circle(sw_elapsed_ms, sw_frac, row,
                                                   center, circle_radius,
                                                   sw_hour_digits, true);
        if (fitted.size.w == 0) {
          row_y += row_height + row_gap;
          secondary_row++;
          continue;
        }
        row = fitted;
#endif
        if (row.size.w > 0) {
#if defined(PBL_TOUCH)
          s_stopwatch_touch_bounds = row;
#endif
          draw_stopwatch_row(ctx, sw_elapsed_ms, sw_frac, row, sw_col,
                             s_lcd_real_light && !s_stopwatch.is_paused,
                             sw_hour_digits, true);
        }
      } else {
        int idx = items[i].timer_idx;
        ActiveTimer *timer = &s_active[idx];
        uint32_t remaining = get_remaining_sec(timer, now);
        GColor color = timer->is_paused ? GColorDarkGray :
          palette_get_color(&s_settings, timer->color_idx);
#if defined(PBL_ROUND)
        GRect fitted = fit_running_box_to_circle(remaining, row, center,
                                                 circle_radius, hour_digits);
        if (fitted.size.w == 0) {
          row_y += row_height + row_gap;
          secondary_row++;
          continue;
        }
        row.origin.x = center.x - common_secondary_width / 2;
#endif
        if (row.size.w > 0) {
#if defined(PBL_TOUCH)
          s_running_touch_bounds[idx] = row;
#endif
          render_time_digits_aligned(ctx, remaining, row,
                                     (DigitFontStyle)s_settings.font_style, color,
                                     s_lcd_real_light && !timer->is_paused,
                                     (uint8_t)hour_digits);
        }
      }
      row_y += row_height + row_gap;
      secondary_row++;
    }
  }

  // 3. Running Timer / Stopwatch Action Menu
  if (s_timer_action_menu_open) {
    GRect modal = running_action_menu_bounds(center);
    draw_device_popup_shape(ctx, modal, GColorBlack, GColorWhite, 18, true);
    graphics_context_set_text_color(ctx, GColorWhite);
    const char *pause_resume = "Pause";
    if (s_timer_action_is_stopwatch) {
      if (s_stopwatch.is_paused) pause_resume = "Resume";
    } else if (s_timer_action_idx >= 0 && s_timer_action_idx < s_active_count &&
               s_active[s_timer_action_idx].is_paused) {
      pause_resume = "Resume";
    }
    bool show_touch_hints = false;
#if defined(PBL_TOUCH)
    show_touch_hints = touch_service_is_enabled();
#endif
    bool cancel_on_top = running_action_cancel_on_top();
    const char *top_action = s_timer_action_is_stopwatch
      ? (cancel_on_top ? "Close" : "Reset")
      : (cancel_on_top ? "Cancel" : "Edit");
    const char *bottom_action = s_timer_action_is_stopwatch
      ? (cancel_on_top ? "Reset" : "Close")
      : (cancel_on_top ? "Edit" : "Cancel");
    char menu_text[64];
    if (show_touch_hints) {
      snprintf(menu_text, sizeof(menu_text), "Swipe up: %s\nTap: %s\nSwipe down: %s",
               top_action, pause_resume, bottom_action);
    } else {
      snprintf(menu_text, sizeof(menu_text), "UP: %s\nSEL: %s\nDOWN: %s",
               top_action, pause_resume, bottom_action);
    }
    graphics_draw_text(ctx, menu_text, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(modal.origin.x + 6, center.y - 30,
                             modal.size.w - 12, 60),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  }
}

static void draw_canvas_background(GContext *ctx, GRect bounds) {
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  time_t now = time(NULL);
  RingMaskState ring_mask;

  if (should_draw_stopwatch_borders()) {
    uint32_t elapsed_sec = (uint32_t)(stopwatch_get_elapsed_ms_now() / 1000ULL);
    s_stopwatch_last_drawn_sec = elapsed_sec;
    render_stopwatch_rings(ctx, bounds, elapsed_sec, &s_settings,
                           s_stopwatch_ring_order, s_stopwatch_mono_border,
                           s_stopwatch_border_style,
                           s_ring_dither_style, s_ring_dither_percent,
                           s_ring_border_width, &ring_mask);
  } else if (s_timer_segmented) {
    uint32_t seg_sec = 0;
    GColor seg_color = GColorWhite;
    bool force_full = false;
    if (get_segmented_timer_display(now, &seg_sec, &seg_color, &force_full)) {
      render_segmented_timer_rings(ctx, bounds, seg_sec, seg_color,
                                   s_timer_segmented_mono, &s_settings,
                                   s_ring_order, s_timer_segmented_dir,
                                   s_timer_segmented_style,
                                   s_ring_dither_style, s_ring_dither_percent,
                                   s_ring_border_width, force_full, &ring_mask);
    } else {
      ring_mask.count = 0;
    }
  } else {
    // Render active concentric timer rings
    uint32_t preview_sec = (uint32_t)(s_edit_hours * 3600 + s_edit_minutes * 60 + s_edit_seconds);
    ActiveTimer ring_timers[MAX_ACTIVE_TIMERS];
    const ActiveTimer *render_active = s_active;
    int render_active_count = s_active_count;
    bool has_preview_ring = s_screen == SCREEN_CREATOR;
    bool editing_active = s_screen == SCREEN_CREATOR &&
      s_editing_active_idx >= 0 && s_editing_active_idx < s_active_count;
    // The expired timer leaves the active list, but its ring remains visible during the alarm.
    bool include_alarm_ring = s_alarm_ringing && s_alarm_timer_valid &&
      render_active_count < MAX_ACTIVE_TIMERS;
    if (editing_active || include_alarm_ring) {
      for (int i = 0; i < s_active_count; i++) {
        ring_timers[i] = s_active[i];
      }
      render_active = ring_timers;
    }
    if (editing_active) {
      ActiveTimer *edited = &ring_timers[s_editing_active_idx];
      edited->total_sec = preview_sec;
      edited->paused_rem_sec = preview_sec;
      edited->is_paused = true;
      edited->color_idx = s_edit_color_idx;
      has_preview_ring = false;
    }
    int alarm_ring_index = -1;
    if (include_alarm_ring) {
      alarm_ring_index = render_active_count;
      ring_timers[render_active_count++] = s_alarm_timer;
    }

    AppSettings flash_settings;
    const AppSettings *ring_settings = &s_settings;
    if (alarm_ring_index >= 0 && s_alarm_flash_enabled && s_alarm_flash_active) {
      bool used_palette_indices[PALETTE_SIZE] = {false};
      for (int i = 0; i < render_active_count; i++) {
        used_palette_indices[ring_timers[i].color_idx % PALETTE_SIZE] = true;
      }
      if (has_preview_ring) {
        used_palette_indices[s_edit_color_idx % PALETTE_SIZE] = true;
      }
      for (uint8_t i = 0; i < PALETTE_SIZE; i++) {
        if (!used_palette_indices[i]) {
          flash_settings = s_settings;
          flash_settings.palette_colors[i] = 0xff;
          ring_timers[alarm_ring_index].color_idx = i;
          ring_settings = &flash_settings;
          break;
        }
      }
    }

    render_active_rings(ctx, bounds, render_active, render_active_count, ring_settings,
                        s_ring_order, s_ring_sort_metric,
                        s_ring_dither_style, s_ring_dither_percent, s_ring_border_width, now,
                        preview_sec, s_edit_color_idx, has_preview_ring, &ring_mask);
  }

  if (s_screen != SCREEN_SELECT || s_alarm_ringing) {
    render_edge_clock(ctx, bounds, (EdgeClockPos)s_settings.clock_pos, s_clock_format,
                      (DigitFontStyle)s_settings.font_style, s_clock_size,
                      s_ring_border_width, s_clock_align, &ring_mask,
                      s_lcd_real_light, s_clock_bold, s_clock_tone);
  }
}

static void background_update_proc(Layer *layer, GContext *ctx) {
  draw_canvas_background(ctx, layer_get_bounds(layer));
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  time_t now = time(NULL);

  if (s_alarm_ringing) {
    GPoint center = grect_center_point(&bounds);
    GRect popup = GRect(center.x - 58, center.y - 58, 116, 116);
    draw_device_popup_shape(ctx, popup,
                            palette_get_color(&s_settings, s_alarm_color_idx),
                            GColorBlack, 18, false);
    graphics_context_set_text_color(ctx, GColorBlack);
    bool show_touch_hints = false;
#if defined(PBL_TOUCH)
    show_touch_hints = touch_service_is_enabled();
#endif
    if (show_touch_hints) {
      AlarmAction top_action = alarm_action_for_top();
      AlarmAction center_action = alarm_action_for_center();
      AlarmAction bottom_action = alarm_action_for_bottom();
      char top_buf[32];
      char center_buf[32];
      char bottom_buf[32];
      if (top_action == ALARM_ACTION_DISMISS && !s_touch_single_tap_dismiss) {
        snprintf(top_buf, sizeof(top_buf), "Swipe / 2x tap\nDismiss");
      } else {
        snprintf(top_buf, sizeof(top_buf), "Swipe up / tap\n%s",
                 alarm_action_label(top_action));
      }
      if (center_action == ALARM_ACTION_DISMISS && s_touch_single_tap_dismiss) {
        snprintf(center_buf, sizeof(center_buf), "TIME'S UP!\nTap: Dismiss");
      } else {
        snprintf(center_buf, sizeof(center_buf), "TIME'S UP!\n2x tap: %s",
                 alarm_action_label(center_action));
      }
      if (bottom_action == ALARM_ACTION_DISMISS && !s_touch_single_tap_dismiss) {
        snprintf(bottom_buf, sizeof(bottom_buf), "Swipe / 2x tap\nDismiss");
      } else {
        snprintf(bottom_buf, sizeof(bottom_buf), "Swipe down / tap\n%s",
                 alarm_action_label(bottom_action));
      }
      graphics_draw_text(ctx, top_buf,
                         fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                         GRect(center.x - 56, center.y - 53, 112, 34),
                         GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
      graphics_draw_text(ctx, center_buf,
                         fonts_get_system_font(FONT_KEY_GOTHIC_14),
                         GRect(center.x - 56, center.y - 17, 112, 34),
                         GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
      graphics_draw_text(ctx, bottom_buf,
                         fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                         GRect(center.x - 56, center.y + 19, 112, 34),
                         GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    } else {
      const char *btn_text =
        s_alarm_controls == ALARM_CONTROLS_SWIPE_UP_DISMISS
          ? "TIME'S UP!\nUP/BACK: Dismiss\nSEL: Repeat\nDOWN: Snooze"
          : (s_alarm_controls == ALARM_CONTROLS_CLASSIC
               ? "TIME'S UP!\nUP: Repeat\nDOWN: Snooze\nSEL/BACK: Dismiss"
               : "TIME'S UP!\nUP: Snooze\nSEL: Repeat\nDOWN/BACK: Dismiss");
      graphics_draw_text(ctx, btn_text,
                         fonts_get_system_font(FONT_KEY_GOTHIC_14),
                         GRect(center.x - 56, center.y - 36, 112, 72),
                         GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    }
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

static bool click_is_repeating(ClickRecognizerRef recognizer) {
  return recognizer && click_recognizer_is_repeating(recognizer);
}

static bool should_ignore_alarm_repeat(ClickRecognizerRef recognizer) {
  bool repeating = click_is_repeating(recognizer);
  if (s_alarm_ringing) return repeating;
  if (s_alarm_action_suppress_repeats && repeating) return true;
  if (!repeating) s_alarm_action_suppress_repeats = false;
  return false;
}

static void toggle_active_timer(int idx) {
  if (idx < 0 || idx >= s_active_count) return;
  ActiveTimer *timer = &s_active[idx];
  time_t now = time(NULL);
  if (timer->is_paused) {
    timer->is_paused = false;
    timer->target_ts = now + timer->paused_rem_sec;
    if (s_settings.pin_threshold_min > 0 &&
        timer->paused_rem_sec >= (uint32_t)s_settings.pin_threshold_min * 60) {
      timeline_send_pin_action(1, timer->id, timer->target_ts, timer->total_sec);
      timer->pin_sent = true;
    }
  } else {
    timer->paused_rem_sec = get_remaining_sec(timer, now);
    timer->is_paused = true;
    if (timer->pin_sent) {
      timeline_send_pin_action(2, timer->id, 0, 0);
      timer->pin_sent = false;
    }
  }
  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
  storage_schedule_next_wakeup(s_active, s_active_count);
  mark_canvas_dirty();
}

static void open_timer_action_menu(int idx) {
  if (idx < 0 || idx >= s_active_count) return;
  s_featured_active_idx = idx;
  s_featured_is_stopwatch = false;
  s_border_shows_stopwatch = false;
  s_timer_action_is_stopwatch = false;
  s_timer_action_idx = idx;
  s_timer_action_menu_open = true;
  vibes_short_pulse();
  mark_canvas_dirty();
}

static void open_stopwatch_action_menu(void) {
  if (!s_stopwatch.is_active) return;
  s_featured_is_stopwatch = true;
  s_border_shows_stopwatch = true;
  s_timer_action_is_stopwatch = true;
  s_timer_action_idx = -1;
  s_timer_action_menu_open = true;
  vibes_short_pulse();
  mark_canvas_dirty();
}

static void up_click_handler(ClickRecognizerRef recognizer, void *context) {
#if defined(PBL_TOUCH)
  cancel_touch_double_tap();
#endif
  reset_select_idle_timeout();
  if (should_ignore_alarm_repeat(recognizer)) return;
  if (s_select_suppress_repeats) {
    if (click_is_repeating(recognizer)) return;
    s_select_suppress_repeats = false;
  }
  if (s_alarm_ringing) {
    s_alarm_action_suppress_repeats = true;
    perform_alarm_action(alarm_action_for_top());
    return;
  }

  if (s_screen == SCREEN_SELECT) {
    if (s_select_action_menu_open && s_select_index > 0) {
      s_select_action_menu_open = false;
      s_select_suppress_repeats = true;
      open_creator_edit_saved(s_select_index - 1);
      return;
    }
    move_select_selection(-1);
    return;
  } else if (s_screen == SCREEN_CREATOR) {
    s_show_zero_warning = false;
    if (s_prompt_save_or_once) {
      if (click_is_repeating(recognizer)) return;
      save_and_run_creator_timer();
      return;
    }
    if (s_creator_field == CREATOR_FIELD_MINUTES) s_edit_minutes = (s_edit_minutes + 1) % 60;
    else if (s_creator_field == CREATOR_FIELD_HOURS) s_edit_hours = (s_edit_hours + 1) % 24;
    else if (s_creator_field == CREATOR_FIELD_SECONDS) s_edit_seconds = (s_edit_seconds + 1) % 60;
  } else if (s_screen == SCREEN_RUNNING) {
    if (s_timer_action_menu_open) {
      if (click_is_repeating(recognizer)) return;
      s_select_suppress_repeats = true;
      if (running_action_cancel_on_top()) {
        perform_running_action_cancel_or_close();
      } else {
        perform_running_action_edit_or_reset();
      }
      return;
    } else if (s_active_count + (s_stopwatch.is_active ? 1 : 0) > 1) {
      move_featured_item(-1, time(NULL));
    }
  }
  mark_canvas_dirty();
}

static void down_click_handler(ClickRecognizerRef recognizer, void *context) {
#if defined(PBL_TOUCH)
  cancel_touch_double_tap();
#endif
  reset_select_idle_timeout();
  if (should_ignore_alarm_repeat(recognizer)) return;
  if (s_select_suppress_repeats) {
    if (click_is_repeating(recognizer)) return;
    s_select_suppress_repeats = false;
  }
  if (s_alarm_ringing) {
    s_alarm_action_suppress_repeats = true;
    perform_alarm_action(alarm_action_for_bottom());
    return;
  }

  if (s_screen == SCREEN_SELECT) {
    if (s_select_action_menu_open && s_select_index > 0) {
      s_select_suppress_repeats = true;
      delete_saved_preset(s_select_index - 1);
      mark_canvas_dirty();
      return;
    }
    move_select_selection(1);
    return;
  } else if (s_screen == SCREEN_CREATOR) {
    s_show_zero_warning = false;
    if (s_prompt_save_or_once) {
      if (click_is_repeating(recognizer)) return;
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
    if (s_timer_action_menu_open) {
      if (click_is_repeating(recognizer)) return;
      s_select_suppress_repeats = true;
      if (running_action_cancel_on_top()) {
        perform_running_action_edit_or_reset();
      } else {
        perform_running_action_cancel_or_close();
      }
      return;
    } else if (s_active_count + (s_stopwatch.is_active ? 1 : 0) > 1) {
      move_featured_item(1, time(NULL));
    } else if (s_stopwatch.is_active && s_active_count == 0) {
      if (click_is_repeating(recognizer)) return;
      if (!s_stopwatch.is_paused) {
        record_stopwatch_lap();
      } else {
        reset_stopwatch();
      }
      return;
    }
  }
  mark_canvas_dirty();
}

static void select_click_handler(ClickRecognizerRef recognizer, void *context) {
#if defined(PBL_TOUCH)
  cancel_touch_double_tap();
#endif
  reset_select_idle_timeout();
  if (s_alarm_ringing) {
    perform_alarm_action(alarm_action_for_center());
    return;
  }

  if (s_screen == SCREEN_SELECT) {
    if (s_select_action_menu_open) {
      s_select_action_menu_open = false;
      mark_canvas_dirty();
      return;
    } else if (s_select_index == 0) {
      open_creator_new();
    } else if (select_item_is_stopwatch(s_select_index)) {
      open_or_start_stopwatch();
      return;
    } else if (select_item_is_view_timers(s_select_index)) {
      show_running_timers();
      return;
    } else if (s_select_index > 0 && s_select_index <= s_saved_count) {
      SavedTimer preset = s_saved[s_select_index - 1];
      start_timer_instance(preset.duration_sec, preset.color_idx, false);
    }
  } else if (s_screen == SCREEN_CREATOR) {
    if (s_prompt_save_or_once) {
      save_and_run_creator_timer();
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
      } else if (s_editing_saved_idx >= 0 && s_editing_saved_idx < s_saved_count) {
        save_edited_saved_preset(s_editing_saved_idx, total_sec, s_edit_color_idx);
        s_prompt_save_or_once = false;
        mark_canvas_dirty();
        return;
      } else if (s_editing_active_idx >= 0 || duration_exists_in_saved(total_sec)) {
        start_timer_instance(total_sec, s_edit_color_idx, false);
      } else {
        s_prompt_save_or_once = true;
      }
    }
  } else if (s_screen == SCREEN_RUNNING) {
    if (s_timer_action_menu_open) {
      if (s_timer_action_is_stopwatch) {
        s_timer_action_menu_open = false;
        s_timer_action_is_stopwatch = false;
        s_timer_action_idx = -1;
        toggle_stopwatch();
        return;
      }
      // SELECT pauses or resumes the selected running timer.
      int idx = s_timer_action_idx >= 0 ? s_timer_action_idx :
        get_featured_active_index(time(NULL));
      s_timer_action_menu_open = false;
      s_timer_action_idx = -1;
      toggle_active_timer(idx);
    } else {
      RunningItem featured = get_featured_running_item(time(NULL));
      if (featured.is_stopwatch) {
        toggle_stopwatch();
        return;
      }
      toggle_active_timer(featured.timer_idx);
    }
  }
  mark_canvas_dirty();
}

static void select_long_click_handler(ClickRecognizerRef recognizer, void *context) {
#if defined(PBL_TOUCH)
  cancel_touch_double_tap();
#endif
  reset_select_idle_timeout();
  if (s_alarm_ringing) {
    perform_alarm_action(alarm_action_for_center());
    return;
  }

  if (s_screen == SCREEN_CREATOR) {
    // Long-press SELECT cycles through the user's configured 1970s color palette
    s_edit_color_idx = palette_cycle_next(&s_settings, s_edit_color_idx);
    s_color_flash_ticks = 3;
    vibes_short_pulse();
    mark_canvas_dirty();
  } else if (s_screen == SCREEN_SELECT &&
             s_select_index > 0 && s_select_index <= s_saved_count) {
    stop_select_animation(true);
    s_select_action_menu_open = true;
    vibes_short_pulse();
    mark_canvas_dirty();
  } else if (s_screen == SCREEN_RUNNING && has_running_items()) {
    // Long-press SELECT opens the action menu for running or paused timers / stopwatch.
    RunningItem featured = get_featured_running_item(time(NULL));
    if (featured.is_stopwatch) {
      open_stopwatch_action_menu();
    } else {
      open_timer_action_menu(featured.timer_idx);
    }
  }
}

static void back_click_handler(ClickRecognizerRef recognizer, void *context) {
#if defined(PBL_TOUCH)
  cancel_touch_double_tap();
#endif
  reset_select_idle_timeout();
  if (s_alarm_ringing) { dismiss_alarm_if_ringing(); return; }

  if (s_screen == SCREEN_CREATOR) {
    if (s_creator_palette_open) {
      s_creator_palette_open = false;
    } else if (s_prompt_save_or_once) {
      s_prompt_save_or_once = false;
    } else if (s_creator_field == CREATOR_FIELD_SECONDS) {
      s_creator_field = CREATOR_FIELD_MINUTES;
    } else if (s_creator_field == CREATOR_FIELD_MINUTES) {
      s_creator_field = CREATOR_FIELD_HOURS;
    } else {
      // From HOURS, BACK cancels and returns to previous screen
      bool editing_saved = s_editing_saved_idx >= 0;
      s_editing_active_idx = -1;
      s_editing_saved_idx = -1;
      s_screen = editing_saved ? SCREEN_SELECT :
        (has_running_items() ? SCREEN_RUNNING : SCREEN_SELECT);
      if (s_screen == SCREEN_SELECT) sync_select_rotation();
      update_stopwatch_ms_timer();
    }
    mark_canvas_dirty();
  } else if (s_screen == SCREEN_RUNNING) {
    if (s_timer_action_menu_open) {
      s_timer_action_menu_open = false;
      s_timer_action_idx = -1;
      s_timer_action_is_stopwatch = false;
    } else {
      // Return to Timer Select without stopping running timers or stopwatch
      s_select_index = has_running_items()
        ? select_view_timers_index() : 0;
      s_screen = SCREEN_SELECT;
      s_select_action_menu_open = false;
      sync_select_rotation();
      update_stopwatch_ms_timer();
    }
    mark_canvas_dirty();
  } else if (s_screen == SCREEN_SELECT) {
    if (s_select_action_menu_open) {
      s_select_action_menu_open = false;
      mark_canvas_dirty();
    } else {
      // Exit app; persistent timestamps + Wakeup keep timers alive
      stop_select_animation(true);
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

#if defined(PBL_TOUCH)
#define TOUCH_LONG_PRESS_MS 550
#define TOUCH_DOUBLE_TAP_MS 450
#define TOUCH_DOUBLE_TAP_MAX_DIST 44

typedef enum {
  ALARM_TAP_OUTSIDE = 0,
  ALARM_TAP_TOP,
  ALARM_TAP_CENTER,
  ALARM_TAP_BOTTOM
} AlarmTapZone;

static bool touch_point_in_rect(GPoint point, GRect rect) {
  return point.x >= rect.origin.x && point.x < rect.origin.x + rect.size.w &&
    point.y >= rect.origin.y && point.y < rect.origin.y + rect.size.h;
}

static bool touch_point_in_device_popup(GPoint point, GRect bounds,
                                        int corner_radius) {
#if defined(PBL_ROUND)
  GPoint center = grect_center_point(&bounds);
  int radius = (bounds.size.w < bounds.size.h
    ? bounds.size.w : bounds.size.h) / 2;
  int dx = point.x - center.x;
  int dy = point.y - center.y;
  return dx * dx + dy * dy <= radius * radius;
#else
  if (!touch_point_in_rect(point, bounds)) return false;
  int half_width = bounds.size.w / 2;
  int half_height = bounds.size.h / 2;
  int dx = point.x - (bounds.origin.x + half_width);
  int dy = point.y - (bounds.origin.y + half_height);
  if (dx < 0) dx = -dx;
  if (dy < 0) dy = -dy;
  if (dx <= half_width - corner_radius ||
      dy <= half_height - corner_radius) return true;
  int corner_x = dx - (half_width - corner_radius);
  int corner_y = dy - (half_height - corner_radius);
  return corner_x * corner_x + corner_y * corner_y <=
    corner_radius * corner_radius;
#endif
}

static GPoint touch_screen_center(void) {
  return grect_center_point(&s_screen_bounds);
}

static int touch_distance(GPoint a, GPoint b) {
  int dx = a.x - b.x;
  int dy = a.y - b.y;
  return (int)sqrtf((float)(dx * dx + dy * dy));
}

static int32_t touch_point_angle(GPoint point) {
  GPoint center = touch_screen_center();
  // Match the selection wheel's clockwise order from 12 o'clock.
  int32_t angle = atan2_lookup(point.x - center.x, center.y - point.y);
  while (angle < 0) angle += TRIG_MAX_ANGLE;
  while (angle >= TRIG_MAX_ANGLE) angle -= TRIG_MAX_ANGLE;
  return angle;
}

static int touch_select_index_at_point(GPoint point) {
  if (!s_select_layout.valid || s_select_layout.total_items <= 0) return -1;
  GPoint center = touch_screen_center();
  int radius = touch_distance(point, center);
  int min_radius = s_select_layout.ring_radius - s_select_layout.max_half_diagonal;
  int half_ring = s_select_layout.ring_radius / 2;
  if (min_radius > half_ring) min_radius = half_ring;
  if (min_radius < 12) min_radius = 12;
#if defined(PBL_ROUND)
  if (radius < min_radius || radius > s_select_layout.safe_radius) return -1;
#else
  if (radius < min_radius || !touch_point_in_rect(point, s_select_layout.inner_bounds)) return -1;
#endif

  int32_t angle = touch_point_angle(point);
  float item = ((float)angle * s_select_layout.total_items / TRIG_MAX_ANGLE) +
    s_select_rotation;
  int selected = ((int)floorf(item + 0.5f)) % s_select_layout.total_items;
  if (selected < 0) selected += s_select_layout.total_items;
  if (!s_select_layout.visible[selected]) return -1;
  return selected;
}

static bool touch_stopwatch_at_point(GPoint point) {
  return s_stopwatch.is_active && touch_point_in_rect(point, s_stopwatch_touch_bounds);
}

static int touch_running_timer_at_point(GPoint point) {
  for (int i = 0; i < s_active_count; i++) {
    if (touch_point_in_rect(point, s_running_touch_bounds[i])) return i;
  }
  return -1;
}

static int touch_palette_index_at_point(GPoint point) {
  PaletteSwatch swatches[PALETTE_SIZE];
  int count = build_palette_swatches(s_screen_bounds, swatches);
  for (int i = 0; i < count; i++) {
    if (touch_distance(point, swatches[i].center) <= swatches[i].radius) return i;
  }
  return -1;
}

static int touch_creator_field_at_point(GPoint point) {
  GPoint center = touch_screen_center();
  int start_x = center.x - 57;
  int field_y = center.y - 22;
  for (int i = 0; i < 3; i++) {
    GRect field = GRect(start_x + i * 40, field_y, 34, 36);
    if (touch_point_in_rect(point, field)) return i;
  }
  return -1;
}

static AlarmTapZone touch_alarm_zone_at_point(GPoint point) {
  GPoint center = touch_screen_center();
  GRect popup = GRect(center.x - 58, center.y - 58, 116, 116);
  if (!touch_point_in_device_popup(point, popup, 18)) return ALARM_TAP_OUTSIDE;
  int dy = point.y - center.y;
  if (dy < -18) return ALARM_TAP_TOP;
  if (dy > 18) return ALARM_TAP_BOTTOM;
  return ALARM_TAP_CENTER;
}

static bool alarm_zone_requires_double_tap(AlarmTapZone zone) {
  switch (zone) {
    case ALARM_TAP_TOP:
      return alarm_action_for_top() == ALARM_ACTION_DISMISS && !s_touch_single_tap_dismiss;
    case ALARM_TAP_BOTTOM:
      return alarm_action_for_bottom() == ALARM_ACTION_DISMISS && !s_touch_single_tap_dismiss;
    case ALARM_TAP_CENTER:
      return !(alarm_action_for_center() == ALARM_ACTION_DISMISS && s_touch_single_tap_dismiss);
    case ALARM_TAP_OUTSIDE:
    default:
      return true;
  }
}

static void cancel_touch_double_tap(void) {
  if (s_touch_double_tap_timer) {
    app_timer_cancel(s_touch_double_tap_timer);
    s_touch_double_tap_timer = NULL;
  }
}

static void touch_double_tap_timeout(void *context) {
  (void)context;
  s_touch_double_tap_timer = NULL;
}

static int touch_current_double_tap_target(GPoint point) {
  if (s_alarm_ringing) return (int)touch_alarm_zone_at_point(point);
  if (s_screen == SCREEN_SELECT) {
    if (s_select_action_menu_open) return -2;
    return touch_select_index_at_point(point);
  }
  if (s_screen == SCREEN_CREATOR) {
    if (s_creator_palette_open) return -2;
    if (s_prompt_save_or_once) {
      GPoint center = touch_screen_center();
      GRect popup = GRect(center.x - 56, center.y - 56, 112, 112);
      return touch_point_in_device_popup(point, popup, 18) ? 0 : -1;
    }
    return touch_creator_field_at_point(point);
  }
  if (s_screen == SCREEN_RUNNING) {
    if (s_timer_action_menu_open) return -2;
    if (touch_stopwatch_at_point(point)) return MAX_ACTIVE_TIMERS;
    return touch_running_timer_at_point(point);
  }
  return -1;
}

static bool touch_matches_pending_double_tap(GPoint point) {
  if (!s_touch_double_tap_timer) return false;
  if (s_touch_double_tap_state.screen != s_screen ||
      s_touch_double_tap_state.alarm_ringing != s_alarm_ringing ||
      s_touch_double_tap_state.select_action_menu_open != s_select_action_menu_open ||
      s_touch_double_tap_state.timer_action_menu_open != s_timer_action_menu_open ||
      s_touch_double_tap_state.creator_palette_open != s_creator_palette_open ||
      s_touch_double_tap_state.prompt_save_or_once != s_prompt_save_or_once) {
    return false;
  }

  int target = touch_current_double_tap_target(point);
  if (s_alarm_ringing) {
    AlarmTapZone zone = (AlarmTapZone)target;
    if (!alarm_zone_requires_double_tap(zone)) return false;
    if (zone != (AlarmTapZone)s_touch_double_tap_state.target) return false;
    if (zone == ALARM_TAP_OUTSIDE) {
      return touch_distance(point, s_touch_double_tap_state.point) <= TOUCH_DOUBLE_TAP_MAX_DIST;
    }
    return true;
  }
  if (s_screen == SCREEN_SELECT) {
    if (s_select_action_menu_open || target >= 0) return false;
    return touch_distance(point, s_touch_double_tap_state.point) <= TOUCH_DOUBLE_TAP_MAX_DIST;
  }
  if (s_screen == SCREEN_CREATOR) {
    if (s_creator_palette_open) return false;
    if (s_prompt_save_or_once) {
      if (target >= 0) return false;
      return touch_distance(point, s_touch_double_tap_state.point) <= TOUCH_DOUBLE_TAP_MAX_DIST;
    }
    if (target >= 0 && s_touch_double_tap_state.target >= 0 &&
        target != s_touch_double_tap_state.target) {
      return false;
    }
    return touch_distance(point, s_touch_double_tap_state.point) <= TOUCH_DOUBLE_TAP_MAX_DIST;
  }
  if (s_screen == SCREEN_RUNNING) {
    if (s_timer_action_menu_open) return false;
    if (target >= 0 && s_touch_double_tap_state.target >= 0 &&
        target != s_touch_double_tap_state.target) {
      return false;
    }
    return touch_distance(point, s_touch_double_tap_state.point) <= TOUCH_DOUBLE_TAP_MAX_DIST;
  }
  return false;
}

static void arm_touch_double_tap(GPoint point, int target) {
  cancel_touch_double_tap();
  s_touch_double_tap_state = (TouchDoubleTapState){
    .screen = s_screen,
    .alarm_ringing = s_alarm_ringing,
    .select_action_menu_open = s_select_action_menu_open,
    .timer_action_menu_open = s_timer_action_menu_open,
    .creator_palette_open = s_creator_palette_open,
    .prompt_save_or_once = s_prompt_save_or_once,
    .target = target,
    .point = point,
  };
  s_touch_double_tap_timer = app_timer_register(TOUCH_DOUBLE_TAP_MS,
                                                 touch_double_tap_timeout, NULL);
  if (!s_touch_double_tap_timer) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule touch double-tap detection");
  }
}

static void handle_timer_action_tap(int action) {
  if (action == 0) {
    up_click_handler(NULL, NULL);
  } else if (action == 1) {
    select_click_handler(NULL, NULL);
  } else {
    down_click_handler(NULL, NULL);
  }
}

static void handle_touch_tap(GPoint point) {
  if (touch_matches_pending_double_tap(point)) {
    int matched_target = s_touch_double_tap_state.target;
    cancel_touch_double_tap();
    if (s_alarm_ringing && matched_target == ALARM_TAP_TOP) {
      perform_alarm_action(alarm_action_for_top());
    } else if (s_alarm_ringing && matched_target == ALARM_TAP_BOTTOM) {
      perform_alarm_action(alarm_action_for_bottom());
    } else {
      select_click_handler(NULL, NULL);
    }
    return;
  }
  cancel_touch_double_tap();

  GPoint center = touch_screen_center();
  if (s_alarm_ringing) {
    AlarmTapZone zone = touch_alarm_zone_at_point(point);
    if (alarm_zone_requires_double_tap(zone)) {
      arm_touch_double_tap(point, (int)zone);
    } else if (zone == ALARM_TAP_TOP) {
      perform_alarm_action(alarm_action_for_top());
    } else if (zone == ALARM_TAP_BOTTOM) {
      perform_alarm_action(alarm_action_for_bottom());
    } else if (zone == ALARM_TAP_CENTER) {
      perform_alarm_action(alarm_action_for_center());
    }
    return;
  }

  if (s_screen == SCREEN_SELECT) {
    if (s_select_action_menu_open) {
      int menu_radius = s_select_layout.safe_radius - 2;
      if (menu_radius > 34) menu_radius = 34;
      if (menu_radius < 1) menu_radius = 1;
      GRect menu = GRect(center.x - menu_radius, center.y - menu_radius,
                         menu_radius * 2, menu_radius * 2);
      if (!touch_point_in_device_popup(point, menu, menu_radius / 4)) {
        s_select_action_menu_open = false;
        mark_canvas_dirty();
      } else if (s_select_index > 0 && point.y < center.y) {
        up_click_handler(NULL, NULL);
      } else if (s_select_index > 0 && point.y >= center.y) {
        down_click_handler(NULL, NULL);
      } else {
        s_select_action_menu_open = false;
        mark_canvas_dirty();
      }
      return;
    }
    int index = touch_select_index_at_point(point);
    if (index < 0) {
      arm_touch_double_tap(point, -1);
      return;
    }
    s_select_index = index;
    sync_select_rotation();
    if (index == 0) open_creator_new();
    else if (select_item_is_stopwatch(index)) open_or_start_stopwatch();
    else if (select_item_is_view_timers(index)) show_running_timers();
    else if (index > 0 && index <= s_saved_count) {
      SavedTimer preset = s_saved[index - 1];
      start_timer_instance(preset.duration_sec, preset.color_idx, false);
    }
    return;
  }

  if (s_screen == SCREEN_CREATOR) {
    if (s_creator_palette_open) {
      int palette_index = touch_palette_index_at_point(point);
      if (palette_index >= 0) {
        s_edit_color_idx = s_settings.palette_order[palette_index];
        s_creator_palette_open = false;
        s_color_flash_ticks = 3;
        mark_canvas_dirty();
      } else {
        s_creator_palette_open = false;
        mark_canvas_dirty();
      }
      return;
    }
    if (s_prompt_save_or_once) {
      GRect popup = GRect(center.x - 56, center.y - 56, 112, 112);
      if (!touch_point_in_device_popup(point, popup, 18)) {
        arm_touch_double_tap(point, -1);
        return;
      }
      if (point.y < center.y) save_and_run_creator_timer();
      else {
        uint32_t duration = (uint32_t)(s_edit_hours * 3600 +
                                       s_edit_minutes * 60 + s_edit_seconds);
        s_prompt_save_or_once = false;
        start_timer_instance(duration, s_edit_color_idx, true);
      }
      return;
    }
    CreatorField fields[] = {
      CREATOR_FIELD_HOURS, CREATOR_FIELD_MINUTES, CREATOR_FIELD_SECONDS
    };
    int field_idx = touch_creator_field_at_point(point);
    if (field_idx >= 0) {
      s_creator_field = fields[field_idx];
      s_show_zero_warning = false;
      mark_canvas_dirty();
    }
    arm_touch_double_tap(point, field_idx);
    return;
  }

  if (s_screen == SCREEN_RUNNING) {
    if (s_timer_action_menu_open) {
      GRect popup = running_action_menu_bounds(center);
      if (!touch_point_in_device_popup(point, popup, 18)) {
        s_timer_action_menu_open = false;
        s_timer_action_idx = -1;
        s_timer_action_is_stopwatch = false;
        mark_canvas_dirty();
      } else if (point.y < center.y - popup.size.h / 6) {
        handle_timer_action_tap(0);
      } else if (point.y < center.y + popup.size.h / 6) {
        handle_timer_action_tap(1);
      } else {
        handle_timer_action_tap(2);
      }
      return;
    }
    if (touch_stopwatch_at_point(point)) {
      RunningItem featured = get_featured_running_item(time(NULL));
      if (!featured.is_stopwatch) {
        s_featured_is_stopwatch = true;
        s_border_shows_stopwatch = true;
        mark_canvas_dirty();
        arm_touch_double_tap(point, MAX_ACTIVE_TIMERS);
      } else if (s_touch_pause_on_tap) {
        toggle_stopwatch();
      } else {
        arm_touch_double_tap(point, MAX_ACTIVE_TIMERS);
      }
      return;
    }
    int idx = touch_running_timer_at_point(point);
    if (idx < 0) {
      arm_touch_double_tap(point, -1);
      return;
    }
    RunningItem featured = get_featured_running_item(time(NULL));
    if (featured.is_stopwatch || idx != featured.timer_idx) {
      s_featured_is_stopwatch = false;
      s_featured_active_idx = idx;
      s_border_shows_stopwatch = false;
      mark_canvas_dirty();
      arm_touch_double_tap(point, idx);
    } else if (s_touch_pause_on_tap) {
      toggle_active_timer(idx);
    } else {
      arm_touch_double_tap(point, idx);
    }
  }
}

static void handle_touch_long_press(GPoint point) {
  if (s_alarm_ringing) return;
  if (s_screen == SCREEN_SELECT) {
    int index = touch_select_index_at_point(point);
    if (index > 0 && index <= s_saved_count) {
      s_select_index = index;
      sync_select_rotation();
      s_select_action_menu_open = true;
      vibes_short_pulse();
      mark_canvas_dirty();
    }
  } else if (s_screen == SCREEN_CREATOR && !s_prompt_save_or_once) {
    GPoint center = touch_screen_center();
    if (point.x >= center.x - 60 && point.x <= center.x + 60 &&
        point.y >= center.y - 28 && point.y <= center.y + 18) {
      s_creator_palette_open = true;
      mark_canvas_dirty();
    }
  } else if (s_screen == SCREEN_RUNNING && !s_timer_action_menu_open) {
    if (touch_stopwatch_at_point(point)) {
      open_stopwatch_action_menu();
      return;
    }
    int idx = touch_running_timer_at_point(point);
    if (idx >= 0) open_timer_action_menu(idx);
  }
}

static void touch_hold_timeout(void *context) {
  (void)context;
  s_touch_hold_timer = NULL;
  if (!s_touch_is_down || s_touch_non_navigational) return;
  cancel_touch_double_tap();
  s_touch_long_press_fired = true;
  s_touch_ignore_next_tap = true;
  handle_touch_long_press(s_touch_start_point);
}

static void touch_service_handler(const TouchEvent *event, void *context) {
  (void)context;
  if (!event->non_navigational) reset_select_idle_timeout();
  if (event->type == TouchEvent_Touchdown) {
    if (s_touch_hold_timer) {
      app_timer_cancel(s_touch_hold_timer);
      s_touch_hold_timer = NULL;
    }
    s_touch_non_navigational = event->non_navigational;
    s_touch_is_down = !event->non_navigational;
    s_touch_ignore_next_tap = false;
    s_touch_long_press_fired = false;
    s_touch_start_point = GPoint(event->x, event->y);
    s_wheel_tracking = false;
    s_wheel_drag_moved = false;
    if (!s_touch_is_down) {
      cancel_touch_double_tap();
      return;
    }
    s_touch_hold_timer = app_timer_register(TOUCH_LONG_PRESS_MS,
                                             touch_hold_timeout, NULL);
    if (!s_touch_hold_timer) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule touch long-press detection");
    }
    if (s_screen == SCREEN_SELECT && !s_select_action_menu_open &&
        s_select_layout.valid) {
      GPoint center = touch_screen_center();
      s_wheel_start_radius = touch_distance(s_touch_start_point, center);
      int radius_delta = s_wheel_start_radius - s_select_layout.ring_radius;
      if (radius_delta < 0) radius_delta = -radius_delta;
      int wheel_tolerance = s_select_layout.max_half_diagonal;
      if (wheel_tolerance < 35) wheel_tolerance = 35;
      s_wheel_tracking = s_select_layout.total_items > 1 &&
        radius_delta <= wheel_tolerance && s_wheel_start_radius >= 20;
      if (s_wheel_tracking) {
        stop_select_animation(false);
        s_select_rotation_target = s_select_rotation;
        s_wheel_last_angle = touch_point_angle(s_touch_start_point);
      }
    }
    return;
  }

  if (event->type == TouchEvent_PositionUpdate) {
    if (!s_touch_is_down || s_touch_non_navigational) return;
    GPoint point = GPoint(event->x, event->y);
    if (touch_distance(point, s_touch_start_point) > 12 && s_touch_hold_timer) {
      app_timer_cancel(s_touch_hold_timer);
      s_touch_hold_timer = NULL;
    }
    if (s_wheel_tracking && s_screen == SCREEN_SELECT &&
        !s_select_action_menu_open && s_select_layout.valid) {
      GPoint center = touch_screen_center();
      int radius = touch_distance(point, center);
      int radius_delta = radius - s_wheel_start_radius;
      if (radius_delta < 0) radius_delta = -radius_delta;
      if (radius_delta <= 35 && radius >= 25) {
        int32_t angle = touch_point_angle(point);
        int32_t delta = angle - s_wheel_last_angle;
        if (delta > TRIG_MAX_ANGLE / 2) delta -= TRIG_MAX_ANGLE;
        else if (delta < -TRIG_MAX_ANGLE / 2) delta += TRIG_MAX_ANGLE;
        s_wheel_last_angle = angle;
        if (delta != 0) {
          s_select_rotation -= (float)delta * s_select_layout.total_items /
            (float)TRIG_MAX_ANGLE;
          s_select_rotation_target = s_select_rotation;
          s_select_rotation_velocity = 0.0f;
          int selected = (int)floorf(s_select_rotation + 0.5f);
          selected %= s_select_layout.total_items;
          if (selected < 0) selected += s_select_layout.total_items;
          s_select_index = selected;
          s_wheel_drag_moved = true;
          s_touch_ignore_next_tap = true;
          cancel_touch_double_tap();
          mark_animation_frame_dirty();
        }
      } else {
        s_wheel_tracking = false;
      }
    }
    return;
  }

  if (event->type == TouchEvent_Liftoff) {
    if (s_touch_hold_timer) {
      app_timer_cancel(s_touch_hold_timer);
      s_touch_hold_timer = NULL;
    }
    if (s_touch_non_navigational) s_touch_ignore_next_tap = true;
    s_touch_is_down = false;
    s_wheel_tracking = false;
    if (s_wheel_drag_moved && s_screen == SCREEN_SELECT &&
        !s_select_action_menu_open) {
      int total = select_item_count();
      int selected = (int)floorf(s_select_rotation + 0.5f);
      selected %= total;
      if (selected < 0) selected += total;
      s_select_index = selected;
      float target = (float)selected;
      while (target - s_select_rotation > total / 2.0f) target -= total;
      while (target - s_select_rotation < -total / 2.0f) target += total;
      s_select_rotation_target = target;
      s_touch_ignore_next_tap = true;
      if (fabsf(target - s_select_rotation) > 0.005f) {
        start_select_animation();
      } else {
        s_select_rotation = target;
        mark_animation_frame_dirty();
      }
    }
  }
}

static void touch_tap_recognizer_handler(const Recognizer *recognizer,
                                         RecognizerEvent event) {
  if (event != RecognizerEvent_Completed || s_touch_non_navigational) return;
  if (!touch_service_is_enabled()) {
    cancel_touch_double_tap();
    return;
  }
  reset_select_idle_timeout();
  if (s_touch_ignore_next_tap || s_touch_long_press_fired) {
    s_touch_ignore_next_tap = false;
    s_touch_long_press_fired = false;
    cancel_touch_double_tap();
    return;
  }
  handle_touch_tap(tap_recognizer_get_tap_point(recognizer));
}

static void touch_swipe_recognizer_handler(const Recognizer *recognizer,
                                           RecognizerEvent event) {
  if (event != RecognizerEvent_Completed || s_touch_non_navigational) return;
  cancel_touch_double_tap();
  reset_select_idle_timeout();
  SwipeDirection direction = swipe_recognizer_get_direction(recognizer);
  if (s_alarm_ringing) {
    if (direction == SwipeDirection_Up) {
      perform_alarm_action(alarm_action_for_top());
    } else if (direction == SwipeDirection_Down) {
      perform_alarm_action(alarm_action_for_bottom());
    }
    return;
  }
  if (s_screen == SCREEN_SELECT || s_creator_palette_open) return;
  if (s_screen == SCREEN_RUNNING) {
    if (s_timer_action_menu_open) {
      if (direction == SwipeDirection_Up) handle_timer_action_tap(0);
      else if (direction == SwipeDirection_Down) handle_timer_action_tap(2);
    } else if (direction == SwipeDirection_Left || direction == SwipeDirection_Right) {
      if (s_stopwatch.is_active && s_active_count > 0) {
        s_border_shows_stopwatch = !s_border_shows_stopwatch;
        mark_canvas_dirty();
      }
    } else if (direction == SwipeDirection_Up) {
      up_click_handler(NULL, NULL);
    } else if (direction == SwipeDirection_Down) {
      down_click_handler(NULL, NULL);
    }
    return;
  }
  if (s_screen == SCREEN_CREATOR) {
    if (s_prompt_save_or_once) return;
    if (direction == SwipeDirection_Up) up_click_handler(NULL, NULL);
    else if (direction == SwipeDirection_Down) down_click_handler(NULL, NULL);
    else if (!s_prompt_save_or_once &&
             (direction == SwipeDirection_Left || direction == SwipeDirection_Right)) {
      CreatorField fields[] = {
        CREATOR_FIELD_HOURS, CREATOR_FIELD_MINUTES, CREATOR_FIELD_SECONDS
      };
      int index = 0;
      while (index < 3 && fields[index] != s_creator_field) index++;
      if (index >= 3) index = 0;
      int step = direction == SwipeDirection_Left ? -1 : 1;
      s_creator_field = fields[(index + step + 3) % 3];
      s_show_zero_warning = false;
      mark_canvas_dirty();
    }
  }
}

static void attach_touch_recognizers(Window *window) {
  Recognizer *tap = tap_recognizer_create(touch_tap_recognizer_handler, NULL);
  Recognizer *swipe = swipe_recognizer_create(
    touch_swipe_recognizer_handler, NULL,
    SwipeDirection_Up | SwipeDirection_Down |
    SwipeDirection_Left | SwipeDirection_Right);
  if (!tap) APP_LOG(APP_LOG_LEVEL_ERROR, "Could not create touch tap recognizer");
  else window_attach_recognizer(window, tap);
  if (!swipe) APP_LOG(APP_LOG_LEVEL_ERROR, "Could not create touch swipe recognizer");
  else window_attach_recognizer(window, swipe);
}
#endif

// --- Tick & AppMessage ---

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  time_t now = time(NULL);
  bool alarm_was_ringing = s_alarm_ringing;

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
  }

  bool touch_active = false;
#if defined(PBL_TOUCH)
  touch_active = s_touch_is_down;
#endif
  if (s_screen == SCREEN_SELECT && !has_running_items() && !s_alarm_ringing &&
      !touch_active && s_select_timeout_sec > 0) {
    s_select_idle_sec++;
    if (s_select_idle_sec >= s_select_timeout_sec) {
      stop_select_animation(true);
      window_stack_pop_all(true);
      return;
    }
  } else {
    s_select_idle_sec = 0;
  }

  if (s_screen == SCREEN_SELECT && s_select_animation_timer &&
      !triggered && !s_alarm_ringing) {
    mark_animation_frame_dirty();
  } else {
    mark_canvas_dirty();
  }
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
  dict_write_uint32(iter, MESSAGE_KEY_KEY_CUSTOM_FONT_HASH,
                    render_digits_custom_font_hash());
  result = app_message_outbox_send();
  if (result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not send settings snapshot: %d", (int)result);
  }
}

static bool apply_manager_settings(DictionaryIterator *iter) {
  Tuple *t_colors = dict_find(iter, MESSAGE_KEY_KEY_PALETTE_COLORS);
  Tuple *t_order = dict_find(iter, MESSAGE_KEY_KEY_PALETTE_ORDER);
  Tuple *t_count = dict_find(iter, MESSAGE_KEY_KEY_PALETTE_COUNT);
  Tuple *t_presets = dict_find(iter, MESSAGE_KEY_KEY_PRESET_DATA);
  if (!t_colors && !t_order && !t_count && !t_presets) return false;

  if (!t_colors || t_colors->type != TUPLE_BYTE_ARRAY || t_colors->length != PALETTE_SIZE ||
      !t_order || t_order->type != TUPLE_BYTE_ARRAY ||
      !t_count || t_count->value->uint8 == 0 || t_count->value->uint8 > PALETTE_SIZE ||
      t_order->length != t_count->value->uint8 ||
      !t_presets || t_presets->type != TUPLE_BYTE_ARRAY || t_presets->length < 1) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected incomplete timer and palette settings");
    return false;
  }

  uint8_t count = t_count->value->uint8;
  const uint8_t *order = t_order->value->data;
  for (uint8_t i = 0; i < count; i++) {
    if (order[i] >= PALETTE_SIZE || palette_contains(order, i, order[i])) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid palette order");
      return false;
    }
  }

  const uint8_t *preset_data = t_presets->value->data;
  uint8_t preset_count = preset_data[0];
  if (preset_count > MAX_SAVED_TIMERS || t_presets->length != 1 + preset_count * 5) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid timer preset data");
    return false;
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
      return false;
    }
    updated[i].duration_sec = duration;
    updated[i].color_idx = color_idx;
  }

  uint8_t updated_order[PALETTE_SIZE] = {0};
  memcpy(updated_order, order, count);
  bool changed = s_settings.palette_count != count ||
    memcmp(s_settings.palette_colors, t_colors->value->data, PALETTE_SIZE) != 0 ||
    memcmp(s_settings.palette_order, updated_order, sizeof(updated_order)) != 0 ||
    s_saved_count != preset_count;
  if (!changed) {
    for (uint8_t i = 0; i < preset_count; i++) {
      if (s_saved[i].duration_sec != updated[i].duration_sec ||
          s_saved[i].color_idx != updated[i].color_idx) {
        changed = true;
        break;
      }
    }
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
      changed = true;
    }
  }
  if (!palette_contains(s_settings.palette_order, count, s_alarm_color_idx)) {
    s_alarm_color_idx = replacement;
  }
  if (s_select_index > s_saved_count) s_select_index = s_saved_count;
  s_select_action_menu_open = false;
  sync_select_rotation();
  return changed;
}

static void reset_custom_font_transfer(void) {
  s_custom_font_rx_active = false;
  s_custom_font_rx_next_chunk = 0;
}

static void receive_custom_font_chunk(Tuple *tuple) {
  if (tuple->type != TUPLE_BYTE_ARRAY || tuple->length < 3) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected malformed imported font chunk");
    reset_custom_font_transfer();
    return;
  }

  const uint8_t *chunk = tuple->value->data;
  uint8_t index = chunk[0];
  uint8_t count = chunk[1];
  if (count != CUSTOM_FONT_CHUNK_COUNT || index >= count) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected imported font chunk index");
    reset_custom_font_transfer();
    return;
  }
  if (index == 0) {
    s_custom_font_rx_active = true;
    s_custom_font_rx_next_chunk = 0;
  }
  if (!s_custom_font_rx_active || index != s_custom_font_rx_next_chunk) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected out-of-order imported font chunk");
    reset_custom_font_transfer();
    return;
  }

  size_t offset = (size_t)index * CUSTOM_FONT_CHUNK_DATA_BYTES;
  size_t expected = CUSTOM_FONT_DATA_BYTES - offset;
  if (expected > CUSTOM_FONT_CHUNK_DATA_BYTES) expected = CUSTOM_FONT_CHUNK_DATA_BYTES;
  if (tuple->length != expected + 2) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected imported font chunk size");
    reset_custom_font_transfer();
    return;
  }
  memcpy(s_custom_font_rx + offset, chunk + 2, expected);
  s_custom_font_rx_next_chunk++;

  if (s_custom_font_rx_next_chunk == CUSTOM_FONT_CHUNK_COUNT) {
    reset_custom_font_transfer();
    if (render_digits_custom_font_matches(s_custom_font_rx, sizeof(s_custom_font_rx))) {
      return;
    }
    persist_delete(PERSIST_KEY_CUSTOM_FONT_VALID);
    for (uint8_t chunk_index = 0; chunk_index < CUSTOM_FONT_CHUNK_COUNT; chunk_index++) {
      size_t chunk_offset = (size_t)chunk_index * CUSTOM_FONT_CHUNK_DATA_BYTES;
      size_t chunk_size = sizeof(s_custom_font_rx) - chunk_offset;
      if (chunk_size > CUSTOM_FONT_CHUNK_DATA_BYTES) {
        chunk_size = CUSTOM_FONT_CHUNK_DATA_BYTES;
      }
      int bytes = persist_write_data(PERSIST_KEY_CUSTOM_FONT_CHUNK_BASE + chunk_index,
                                     s_custom_font_rx + chunk_offset, chunk_size);
      if (bytes != (int)chunk_size) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Could not persist imported font chunk %d: %d",
                (int)chunk_index, bytes);
        return;
      }
    }
    status_t status = persist_write_int(PERSIST_KEY_CUSTOM_FONT_VALID, 1);
    if (status != S_SUCCESS) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Could not mark imported font as saved: %d", (int)status);
      return;
    }
    render_digits_set_custom_font(s_custom_font_rx, sizeof(s_custom_font_rx));
    mark_canvas_dirty();
  }
}

static void inbox_received_callback(DictionaryIterator *iter, void *context) {
  reset_select_idle_timeout();
  Tuple *t_custom_font_chunk = dict_find(iter, MESSAGE_KEY_KEY_CUSTOM_FONT_CHUNK);
  if (t_custom_font_chunk) {
    receive_custom_font_chunk(t_custom_font_chunk);
    return;
  }

  if (dict_find(iter, MESSAGE_KEY_KEY_REQUEST_MANAGER)) {
    send_manager_snapshot();
    return;
  }

  Tuple *t_font = dict_find(iter, MESSAGE_KEY_KEY_FONT_STYLE);
  if (t_font) {
    int32_t style = t_font->value->int32;
    if (style == FONT_IMPORTED && !render_digits_has_custom_font()) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected imported font selection without glyph data");
    } else if (style >= FONT_DOT_MATRIX && style <= FONT_IMPORTED) {
      s_settings.font_style = (uint8_t)style;
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid font style: %ld", (long)style);
    }
  }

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

  Tuple *t_ring_sort_metric = dict_find(iter, MESSAGE_KEY_KEY_RING_SORT_METRIC);
  if (t_ring_sort_metric) {
    int32_t metric = t_ring_sort_metric->value->int32;
    if (metric >= RING_SORT_PERCENT_COMPLETE && metric <= RING_SORT_FULL_LENGTH) {
      s_ring_sort_metric = (RingSortMetric)metric;
      persist_write_int(PERSIST_KEY_RING_SORT_METRIC, metric);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid ring sort metric: %ld", (long)metric);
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

  Tuple *t_alarm_flash = dict_find(iter, MESSAGE_KEY_KEY_ALARM_FLASH);
  if (t_alarm_flash) {
    int32_t enabled = t_alarm_flash->value->int32;
    if (enabled == 0 || enabled == 1) {
      s_alarm_flash_enabled = enabled == 1;
      persist_write_int(PERSIST_KEY_ALARM_FLASH, enabled);
      if (!s_alarm_flash_enabled) stop_alarm_flash();
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid alarm flash setting: %ld", (long)enabled);
    }
  }

  Tuple *t_lcd_real_light = dict_find(iter, MESSAGE_KEY_KEY_LCD_REAL_LIGHT);
  if (t_lcd_real_light) {
    int32_t enabled = t_lcd_real_light->value->int32;
    if (enabled == 0 || enabled == 1) {
      s_lcd_real_light = enabled == 1;
      persist_write_int(PERSIST_KEY_LCD_REAL_LIGHT, enabled);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid real-light setting: %ld", (long)enabled);
    }
  }

  Tuple *t_imported_font_size = dict_find(iter, MESSAGE_KEY_KEY_IMPORTED_FONT_SIZE);
  if (t_imported_font_size) {
    int32_t size_percent = t_imported_font_size->value->int32;
    if (size_percent >= 80 && size_percent <= 120) {
      s_imported_font_size_percent = (uint8_t)size_percent;
      render_digits_set_custom_font_size(s_imported_font_size_percent);
      persist_write_int(PERSIST_KEY_IMPORTED_FONT_SIZE, size_percent);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected imported font size: %ld", (long)size_percent);
    }
  }

  Tuple *t_clock_bold = dict_find(iter, MESSAGE_KEY_KEY_CLOCK_BOLD);
  if (t_clock_bold) {
    int32_t enabled = t_clock_bold->value->int32;
    if (enabled == 0 || enabled == 1) {
      s_clock_bold = enabled == 1;
      persist_write_int(PERSIST_KEY_CLOCK_BOLD, enabled);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid bold clock setting: %ld", (long)enabled);
    }
  }

  Tuple *t_clock_tone = dict_find(iter, MESSAGE_KEY_KEY_CLOCK_TONE);
  if (t_clock_tone) {
    int32_t tone = t_clock_tone->value->int32;
    if (tone >= CLOCK_TONE_BRIGHT && tone <= CLOCK_TONE_DARK) {
      s_clock_tone = (ClockTone)tone;
      persist_write_int(PERSIST_KEY_CLOCK_TONE, tone);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid clock tone: %ld", (long)tone);
    }
  }

  Tuple *t_primary_tint = dict_find(iter, MESSAGE_KEY_KEY_PRIMARY_TINT);
  if (t_primary_tint) {
    int32_t tint = t_primary_tint->value->int32;
    if (tint >= PRIMARY_TINT_WHITE && tint <= PRIMARY_TINT_CYAN) {
      s_primary_tint = (PrimaryTint)tint;
      persist_write_int(PERSIST_KEY_PRIMARY_TINT, tint);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid primary timer tint: %ld", (long)tint);
    }
  }

  Tuple *t_alarm_controls = dict_find(iter, MESSAGE_KEY_KEY_ALARM_CONTROLS);
  if (t_alarm_controls) {
    int32_t layout = t_alarm_controls->value->int32;
    if (layout >= ALARM_CONTROLS_PEBBLE_OS && layout <= ALARM_CONTROLS_CLASSIC) {
      s_alarm_controls = (AlarmControlLayout)layout;
      persist_write_int(PERSIST_KEY_ALARM_CONTROLS, layout);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid alarm control layout: %ld", (long)layout);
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

  Tuple *t_touch_pause_tap = dict_find(iter, MESSAGE_KEY_KEY_TOUCH_PAUSE_TAP);
  if (t_touch_pause_tap) {
    int32_t enabled = t_touch_pause_tap->value->int32;
    if (enabled == 0 || enabled == 1) {
      s_touch_pause_on_tap = enabled == 1;
      persist_write_int(PERSIST_KEY_TOUCH_PAUSE_TAP, enabled);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid touch pause setting: %ld", (long)enabled);
    }
  }

  Tuple *t_touch_single_tap_dismiss =
    dict_find(iter, MESSAGE_KEY_KEY_TOUCH_SINGLE_TAP_DISMISS);
  if (t_touch_single_tap_dismiss) {
    int32_t enabled = t_touch_single_tap_dismiss->value->int32;
    if (enabled == 0 || enabled == 1) {
      s_touch_single_tap_dismiss = enabled == 1;
      persist_write_int(PERSIST_KEY_TOUCH_SINGLE_TAP_DISMISS, enabled);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid single-tap alarm setting: %ld",
              (long)enabled);
    }
  }

  Tuple *t_stopwatch_enabled = dict_find(iter, MESSAGE_KEY_KEY_STOPWATCH_ENABLED);
  if (t_stopwatch_enabled) {
    int32_t enabled = t_stopwatch_enabled->value->int32;
    if (enabled == 0 || enabled == 1) {
      s_stopwatch_enabled = enabled == 1;
      persist_write_int(PERSIST_KEY_STOPWATCH_ENABLED, enabled);
      if (s_select_index >= select_item_count()) {
        s_select_index = 0;
        sync_select_rotation();
      }
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid stopwatch enable setting: %ld",
              (long)enabled);
    }
  }

  Tuple *t_stopwatch_ms = dict_find(iter, MESSAGE_KEY_KEY_STOPWATCH_MS);
  if (t_stopwatch_ms) {
    int32_t enabled = t_stopwatch_ms->value->int32;
    if (enabled == 0 || enabled == 1) {
      s_stopwatch_ms_enabled = enabled == 1;
      persist_write_int(PERSIST_KEY_STOPWATCH_MS, enabled);
      update_stopwatch_ms_timer();
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid stopwatch ms setting: %ld",
              (long)enabled);
    }
  }

  Tuple *t_stopwatch_ring_order = dict_find(iter, MESSAGE_KEY_KEY_STOPWATCH_RING_ORDER);
  if (t_stopwatch_ring_order) {
    int32_t order = t_stopwatch_ring_order->value->int32;
    if (order >= STOPWATCH_RING_SECONDS_OUTER && order <= STOPWATCH_RING_SECONDS_INNER) {
      s_stopwatch_ring_order = (StopwatchRingOrder)order;
      persist_write_int(PERSIST_KEY_STOPWATCH_RING_ORDER, order);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid stopwatch ring order: %ld",
              (long)order);
    }
  }

  Tuple *t_stopwatch_mono_border = dict_find(iter, MESSAGE_KEY_KEY_STOPWATCH_MONO_BORDER);
  if (t_stopwatch_mono_border) {
    int32_t enabled = t_stopwatch_mono_border->value->int32;
    if (enabled == 0 || enabled == 1) {
      s_stopwatch_mono_border = enabled == 1;
      persist_write_int(PERSIST_KEY_STOPWATCH_MONO_BORDER, enabled);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid stopwatch monochrome setting: %ld",
              (long)enabled);
    }
  }

  Tuple *t_stopwatch_border_style = dict_find(iter, MESSAGE_KEY_KEY_STOPWATCH_BORDER_STYLE);
  if (t_stopwatch_border_style) {
    int32_t style = t_stopwatch_border_style->value->int32;
    if (style >= STOPWATCH_BORDER_BLACK_SOLID &&
        style <= STOPWATCH_BORDER_SOLID_WHITE_DITHER) {
      s_stopwatch_border_style = (StopwatchBorderStyle)style;
      persist_write_int(PERSIST_KEY_STOPWATCH_BORDER_STYLE, style);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid stopwatch border style: %ld",
              (long)style);
    }
  }

  Tuple *t_select_timeout = dict_find(iter, MESSAGE_KEY_KEY_SELECT_TIMEOUT);
  if (t_select_timeout) {
    int32_t seconds = t_select_timeout->value->int32;
    if (seconds >= 0 && seconds <= SELECT_TIMEOUT_MAX) {
      s_select_timeout_sec = (uint16_t)seconds;
      persist_write_int(PERSIST_KEY_SELECT_TIMEOUT, seconds);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid select timeout: %ld",
              (long)seconds);
    }
  }

  Tuple *t_timer_segmented = dict_find(iter, MESSAGE_KEY_KEY_TIMER_SEGMENTED);
  if (t_timer_segmented) {
    int32_t enabled = t_timer_segmented->value->int32;
    if (enabled == 0 || enabled == 1) {
      s_timer_segmented = enabled == 1;
      persist_write_int(PERSIST_KEY_TIMER_SEGMENTED, enabled);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid segmented timer setting: %ld",
              (long)enabled);
    }
  }

  Tuple *t_timer_segmented_style = dict_find(iter, MESSAGE_KEY_KEY_TIMER_SEGMENTED_STYLE);
  if (t_timer_segmented_style) {
    int32_t style = t_timer_segmented_style->value->int32;
    if (style >= STOPWATCH_BORDER_BLACK_SOLID &&
        style <= STOPWATCH_BORDER_SOLID_WHITE_DITHER) {
      s_timer_segmented_style = (StopwatchBorderStyle)style;
      persist_write_int(PERSIST_KEY_TIMER_SEGMENTED_STYLE, style);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid segmented timer border style: %ld",
              (long)style);
    }
  }

  Tuple *t_timer_segmented_dir = dict_find(iter, MESSAGE_KEY_KEY_TIMER_SEGMENTED_DIR);
  if (t_timer_segmented_dir) {
    int32_t dir = t_timer_segmented_dir->value->int32;
    if (dir >= RING_DIR_CW && dir <= RING_DIR_CCW) {
      s_timer_segmented_dir = (RingDirection)dir;
      persist_write_int(PERSIST_KEY_TIMER_SEGMENTED_DIR, dir);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid segmented timer direction: %ld",
              (long)dir);
    }
  }

  Tuple *t_timer_segmented_mono = dict_find(iter, MESSAGE_KEY_KEY_TIMER_SEGMENTED_MONO);
  if (t_timer_segmented_mono) {
    int32_t enabled = t_timer_segmented_mono->value->int32;
    if (enabled == 0 || enabled == 1) {
      s_timer_segmented_mono = enabled == 1;
      persist_write_int(PERSIST_KEY_TIMER_SEGMENTED_MONO, enabled);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid segmented timer mono setting: %ld",
              (long)enabled);
    }
  }

  Tuple *t_start = dict_find(iter, MESSAGE_KEY_KEY_RING_START);
  if (t_start) {
    int32_t start = t_start->value->int32;
    if (start >= RING_START_TOP && start <= RING_START_LEFT) {
      s_settings.ring_start = (uint8_t)start;
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid ring start position: %ld", (long)start);
    }
  }

  Tuple *t_dir = dict_find(iter, MESSAGE_KEY_KEY_RING_DIR);
  if (t_dir) {
    int32_t direction = t_dir->value->int32;
    if (direction >= RING_DIR_CW && direction <= RING_DIR_CCW) {
      s_settings.ring_dir = (uint8_t)direction;
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid ring direction: %ld", (long)direction);
    }
  }

  Tuple *t_clock = dict_find(iter, MESSAGE_KEY_KEY_CLOCK_POS);
  if (t_clock) {
    int32_t position = t_clock->value->int32;
    if (position >= CLOCK_POS_TOP && position <= CLOCK_POS_OFF) {
      s_settings.clock_pos = (uint8_t)position;
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid clock position: %ld", (long)position);
    }
  }

  Tuple *t_pin = dict_find(iter, MESSAGE_KEY_KEY_PIN_THRESHOLD);
  if (t_pin) {
    int32_t threshold = t_pin->value->int32;
    if (threshold >= 0 && threshold <= 120) {
      s_settings.pin_threshold_min = (uint16_t)threshold;
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid timeline pin threshold: %ld", (long)threshold);
    }
  }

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

  Tuple *t_clock_size = dict_find(iter, MESSAGE_KEY_KEY_CLOCK_SIZE);
  if (t_clock_size) {
    int32_t size = t_clock_size->value->int32;
    if (size >= CLOCK_SIZE_MIN && size <= CLOCK_SIZE_MAX) {
      s_clock_size = (uint8_t)size;
      persist_write_int(PERSIST_KEY_CLOCK_SIZE, size);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid clock size: %ld", (long)size);
    }
  }

  Tuple *t_clock_align = dict_find(iter, MESSAGE_KEY_KEY_CLOCK_ALIGN);
  if (t_clock_align) {
    int32_t alignment = t_clock_align->value->int32;
    if (alignment >= CLOCK_ALIGN_INNER && alignment <= CLOCK_ALIGN_OUTER) {
      s_clock_align = (ClockAlign)alignment;
      persist_write_int(PERSIST_KEY_CLOCK_ALIGN, alignment);
    } else {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Rejected invalid clock alignment: %ld", (long)alignment);
    }
  }

  bool settings_payload = dict_find(iter, MESSAGE_KEY_KEY_FONT_STYLE) ||
    dict_find(iter, MESSAGE_KEY_KEY_RING_ORDER) ||
    dict_find(iter, MESSAGE_KEY_KEY_RING_SORT_METRIC) ||
    dict_find(iter, MESSAGE_KEY_KEY_RING_DITHER) ||
    dict_find(iter, MESSAGE_KEY_KEY_RING_DITHER_PERCENT) ||
    dict_find(iter, MESSAGE_KEY_KEY_RING_BORDER_WIDTH) ||
    dict_find(iter, MESSAGE_KEY_KEY_RING_START) ||
    dict_find(iter, MESSAGE_KEY_KEY_RING_DIR) ||
    dict_find(iter, MESSAGE_KEY_KEY_CLOCK_POS) ||
    dict_find(iter, MESSAGE_KEY_KEY_CLOCK_FORMAT) ||
    dict_find(iter, MESSAGE_KEY_KEY_CLOCK_SIZE) ||
    dict_find(iter, MESSAGE_KEY_KEY_CLOCK_ALIGN) ||
    dict_find(iter, MESSAGE_KEY_KEY_PIN_THRESHOLD) ||
    dict_find(iter, MESSAGE_KEY_KEY_ALARM_VIBRATION) ||
    dict_find(iter, MESSAGE_KEY_KEY_ALARM_CONTROLS) ||
    dict_find(iter, MESSAGE_KEY_KEY_SNOOZE_MINUTES) ||
    dict_find(iter, MESSAGE_KEY_KEY_ALARM_FLASH) ||
    dict_find(iter, MESSAGE_KEY_KEY_LCD_REAL_LIGHT) ||
    dict_find(iter, MESSAGE_KEY_KEY_IMPORTED_FONT_SIZE) ||
    dict_find(iter, MESSAGE_KEY_KEY_CLOCK_BOLD) ||
    dict_find(iter, MESSAGE_KEY_KEY_CLOCK_TONE) ||
    dict_find(iter, MESSAGE_KEY_KEY_PRIMARY_TINT) ||
    dict_find(iter, MESSAGE_KEY_KEY_TOUCH_PAUSE_TAP) ||
    dict_find(iter, MESSAGE_KEY_KEY_TOUCH_SINGLE_TAP_DISMISS) ||
    dict_find(iter, MESSAGE_KEY_KEY_STOPWATCH_ENABLED) ||
    dict_find(iter, MESSAGE_KEY_KEY_STOPWATCH_MS) ||
    dict_find(iter, MESSAGE_KEY_KEY_STOPWATCH_RING_ORDER) ||
    dict_find(iter, MESSAGE_KEY_KEY_STOPWATCH_MONO_BORDER) ||
    dict_find(iter, MESSAGE_KEY_KEY_STOPWATCH_BORDER_STYLE) ||
    dict_find(iter, MESSAGE_KEY_KEY_SELECT_TIMEOUT) ||
    dict_find(iter, MESSAGE_KEY_KEY_TIMER_SEGMENTED) ||
    dict_find(iter, MESSAGE_KEY_KEY_TIMER_SEGMENTED_STYLE) ||
    dict_find(iter, MESSAGE_KEY_KEY_TIMER_SEGMENTED_DIR) ||
    dict_find(iter, MESSAGE_KEY_KEY_TIMER_SEGMENTED_MONO);
  bool manager_applied = apply_manager_settings(iter);
  if (manager_applied) {
    storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
  } else if (settings_payload) {
    storage_save_settings(&s_settings);
  }
  mark_canvas_dirty();
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  s_screen_bounds = bounds;
#if defined(PBL_TOUCH)
  attach_touch_recognizers(window);
#endif
  s_background_layer = layer_create(bounds);
  s_canvas_layer = layer_create(bounds);
  if (!s_background_layer || !s_canvas_layer) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not create timer display layers");
    if (s_background_layer) {
      layer_destroy(s_background_layer);
      s_background_layer = NULL;
    }
    if (s_canvas_layer) {
      layer_destroy(s_canvas_layer);
      s_canvas_layer = NULL;
    }
    return;
  }
  layer_set_update_proc(s_background_layer, background_update_proc);
  layer_set_update_proc(s_canvas_layer, canvas_update_proc);
  layer_add_child(root, s_background_layer);
  layer_add_child(root, s_canvas_layer);
}

static void window_unload(Window *window) {
  if (s_background_layer) layer_destroy(s_background_layer);
  if (s_canvas_layer) layer_destroy(s_canvas_layer);
  s_background_layer = NULL;
  s_canvas_layer = NULL;
}

static void init(void) {
  storage_init(&s_settings, s_saved, &s_saved_count, s_active, &s_active_count);
  if (persist_exists(PERSIST_KEY_CUSTOM_FONT_VALID) &&
      persist_read_int(PERSIST_KEY_CUSTOM_FONT_VALID) == 1) {
    bool valid_font = true;
    for (uint8_t chunk_index = 0; chunk_index < CUSTOM_FONT_CHUNK_COUNT; chunk_index++) {
      size_t chunk_offset = (size_t)chunk_index * CUSTOM_FONT_CHUNK_DATA_BYTES;
      size_t chunk_size = sizeof(s_custom_font_rx) - chunk_offset;
      if (chunk_size > CUSTOM_FONT_CHUNK_DATA_BYTES) {
        chunk_size = CUSTOM_FONT_CHUNK_DATA_BYTES;
      }
      int bytes = persist_read_data(PERSIST_KEY_CUSTOM_FONT_CHUNK_BASE + chunk_index,
                                   s_custom_font_rx + chunk_offset, chunk_size);
      if (bytes != (int)chunk_size) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Invalid persisted imported font chunk %d: %d",
                (int)chunk_index, bytes);
        valid_font = false;
        break;
      }
    }
    if (valid_font) {
      render_digits_set_custom_font(s_custom_font_rx, sizeof(s_custom_font_rx));
    } else {
      persist_delete(PERSIST_KEY_CUSTOM_FONT_VALID);
    }
  }
  if (persist_exists(PERSIST_KEY_CLOCK_FORMAT)) {
    int format = persist_read_int(PERSIST_KEY_CLOCK_FORMAT);
    if (format >= CLOCK_FORMAT_SYSTEM && format <= CLOCK_FORMAT_24H) {
      s_clock_format = (ClockFormat)format;
    }
  }
  if (persist_exists(PERSIST_KEY_CLOCK_SIZE)) {
    int size = persist_read_int(PERSIST_KEY_CLOCK_SIZE);
    if (size >= CLOCK_SIZE_MIN && size <= CLOCK_SIZE_MAX) {
      s_clock_size = (uint8_t)size;
    }
  }
  if (persist_exists(PERSIST_KEY_CLOCK_ALIGN)) {
    int alignment = persist_read_int(PERSIST_KEY_CLOCK_ALIGN);
    if (alignment >= CLOCK_ALIGN_INNER && alignment <= CLOCK_ALIGN_OUTER) {
      s_clock_align = (ClockAlign)alignment;
    }
  }
  if (persist_exists(PERSIST_KEY_LCD_REAL_LIGHT)) {
    int enabled = persist_read_int(PERSIST_KEY_LCD_REAL_LIGHT);
    if (enabled == 0 || enabled == 1) {
      s_lcd_real_light = enabled == 1;
    }
  }
  if (persist_exists(PERSIST_KEY_IMPORTED_FONT_SIZE)) {
    int size_percent = persist_read_int(PERSIST_KEY_IMPORTED_FONT_SIZE);
    if (size_percent >= 80 && size_percent <= 120) {
      s_imported_font_size_percent = (uint8_t)size_percent;
      render_digits_set_custom_font_size(s_imported_font_size_percent);
    }
  }
  if (persist_exists(PERSIST_KEY_CLOCK_BOLD)) {
    int enabled = persist_read_int(PERSIST_KEY_CLOCK_BOLD);
    if (enabled == 0 || enabled == 1) {
      s_clock_bold = enabled == 1;
    }
  }
  if (persist_exists(PERSIST_KEY_CLOCK_TONE)) {
    int tone = persist_read_int(PERSIST_KEY_CLOCK_TONE);
    if (tone >= CLOCK_TONE_BRIGHT && tone <= CLOCK_TONE_DARK) {
      s_clock_tone = (ClockTone)tone;
    }
  }
  if (persist_exists(PERSIST_KEY_PRIMARY_TINT)) {
    int tint = persist_read_int(PERSIST_KEY_PRIMARY_TINT);
    if (tint >= PRIMARY_TINT_WHITE && tint <= PRIMARY_TINT_CYAN) {
      s_primary_tint = (PrimaryTint)tint;
    }
  }
  if (persist_exists(PERSIST_KEY_RING_ORDER)) {
    int order = persist_read_int(PERSIST_KEY_RING_ORDER);
    if (order >= RING_ORDER_ASCENDING && order <= RING_ORDER_DESCENDING) {
      s_ring_order = (RingOrder)order;
    }
  }
  if (persist_exists(PERSIST_KEY_RING_SORT_METRIC)) {
    int metric = persist_read_int(PERSIST_KEY_RING_SORT_METRIC);
    if (metric >= RING_SORT_PERCENT_COMPLETE && metric <= RING_SORT_FULL_LENGTH) {
      s_ring_sort_metric = (RingSortMetric)metric;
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
  if (persist_exists(PERSIST_KEY_ALARM_CONTROLS)) {
    int layout = persist_read_int(PERSIST_KEY_ALARM_CONTROLS);
    if (layout >= ALARM_CONTROLS_PEBBLE_OS && layout <= ALARM_CONTROLS_CLASSIC) {
      s_alarm_controls = (AlarmControlLayout)layout;
    }
  }
  if (persist_exists(PERSIST_KEY_ALARM_FLASH)) {
    int enabled = persist_read_int(PERSIST_KEY_ALARM_FLASH);
    if (enabled == 0 || enabled == 1) {
      s_alarm_flash_enabled = enabled == 1;
    }
  }
  if (persist_exists(PERSIST_KEY_SNOOZE_MINUTES)) {
    int minutes = persist_read_int(PERSIST_KEY_SNOOZE_MINUTES);
    if (minutes >= 1 && minutes <= 15) {
      s_snooze_minutes = (uint8_t)minutes;
    }
  }
  if (persist_exists(PERSIST_KEY_TOUCH_PAUSE_TAP)) {
    int enabled = persist_read_int(PERSIST_KEY_TOUCH_PAUSE_TAP);
    if (enabled == 0 || enabled == 1) s_touch_pause_on_tap = enabled == 1;
  }
  if (persist_exists(PERSIST_KEY_TOUCH_SINGLE_TAP_DISMISS)) {
    int enabled = persist_read_int(PERSIST_KEY_TOUCH_SINGLE_TAP_DISMISS);
    if (enabled == 0 || enabled == 1) s_touch_single_tap_dismiss = enabled == 1;
  }
  if (persist_exists(PERSIST_KEY_STOPWATCH_ENABLED)) {
    int enabled = persist_read_int(PERSIST_KEY_STOPWATCH_ENABLED);
    if (enabled == 0 || enabled == 1) s_stopwatch_enabled = enabled == 1;
  }
  if (persist_exists(PERSIST_KEY_STOPWATCH_MS)) {
    int enabled = persist_read_int(PERSIST_KEY_STOPWATCH_MS);
    if (enabled == 0 || enabled == 1) s_stopwatch_ms_enabled = enabled == 1;
  }
  if (persist_exists(PERSIST_KEY_STOPWATCH_RING_ORDER)) {
    int order = persist_read_int(PERSIST_KEY_STOPWATCH_RING_ORDER);
    if (order >= STOPWATCH_RING_SECONDS_OUTER && order <= STOPWATCH_RING_SECONDS_INNER) {
      s_stopwatch_ring_order = (StopwatchRingOrder)order;
    }
  }
  if (persist_exists(PERSIST_KEY_STOPWATCH_MONO_BORDER)) {
    int enabled = persist_read_int(PERSIST_KEY_STOPWATCH_MONO_BORDER);
    if (enabled == 0 || enabled == 1) s_stopwatch_mono_border = enabled == 1;
  }
  if (persist_exists(PERSIST_KEY_STOPWATCH_BORDER_STYLE)) {
    int style = persist_read_int(PERSIST_KEY_STOPWATCH_BORDER_STYLE);
    if (style >= STOPWATCH_BORDER_BLACK_SOLID &&
        style <= STOPWATCH_BORDER_SOLID_WHITE_DITHER) {
      s_stopwatch_border_style = (StopwatchBorderStyle)style;
    }
  }
  if (persist_exists(PERSIST_KEY_SELECT_TIMEOUT)) {
    int seconds = persist_read_int(PERSIST_KEY_SELECT_TIMEOUT);
    if (seconds >= 0 && seconds <= SELECT_TIMEOUT_MAX) {
      s_select_timeout_sec = (uint16_t)seconds;
    }
  }
  if (persist_exists(PERSIST_KEY_TIMER_SEGMENTED)) {
    int enabled = persist_read_int(PERSIST_KEY_TIMER_SEGMENTED);
    if (enabled == 0 || enabled == 1) s_timer_segmented = enabled == 1;
  }
  if (persist_exists(PERSIST_KEY_TIMER_SEGMENTED_STYLE)) {
    int style = persist_read_int(PERSIST_KEY_TIMER_SEGMENTED_STYLE);
    if (style >= STOPWATCH_BORDER_BLACK_SOLID &&
        style <= STOPWATCH_BORDER_SOLID_WHITE_DITHER) {
      s_timer_segmented_style = (StopwatchBorderStyle)style;
    }
  }
  if (persist_exists(PERSIST_KEY_TIMER_SEGMENTED_DIR)) {
    int dir = persist_read_int(PERSIST_KEY_TIMER_SEGMENTED_DIR);
    if (dir >= RING_DIR_CW && dir <= RING_DIR_CCW) {
      s_timer_segmented_dir = (RingDirection)dir;
    }
  }
  if (persist_exists(PERSIST_KEY_TIMER_SEGMENTED_MONO)) {
    int enabled = persist_read_int(PERSIST_KEY_TIMER_SEGMENTED_MONO);
    if (enabled == 0 || enabled == 1) s_timer_segmented_mono = enabled == 1;
  }
  if (persist_exists(PERSIST_KEY_STOPWATCH_STATE)) {
    StopwatchState stored = {0};
    int bytes = persist_read_data(PERSIST_KEY_STOPWATCH_STATE, &stored, sizeof(stored));
    if (bytes == (int)sizeof(stored) && stored.is_active) {
      s_stopwatch = stored;
    }
  }

  if (s_active_count > 0 || s_stopwatch.is_active) {
    s_screen = SCREEN_RUNNING;
    if (s_active_count == 0 && s_stopwatch.is_active) {
      s_featured_is_stopwatch = true;
      s_border_shows_stopwatch = true;
    }
  } else {
    s_screen = SCREEN_SELECT;
    s_select_index = 0; // Default to '+'
  }

  s_main_window = window_create();
  window_set_click_config_provider(s_main_window, click_config_provider);
#if defined(PBL_TOUCH)
  app_touch_navigation_enable(true);
  window_set_touch_bridge_disabled(s_main_window, true);
  touch_service_subscribe(touch_service_handler, NULL);
#endif
  window_set_window_handlers(s_main_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload
  });
  window_stack_push(s_main_window, true);

  tick_timer_service_subscribe(SECOND_UNIT, tick_handler);
  app_message_register_inbox_received(inbox_received_callback);
  app_message_open(768, 512);
  update_stopwatch_ms_timer();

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
  stop_alarm_flash();
  if (s_stopwatch_ms_timer) {
    app_timer_cancel(s_stopwatch_ms_timer);
    s_stopwatch_ms_timer = NULL;
  }
#if defined(PBL_TOUCH)
  if (s_touch_hold_timer) app_timer_cancel(s_touch_hold_timer);
  cancel_touch_double_tap();
  touch_service_unsubscribe();
  app_touch_navigation_enable(false);
#endif
  save_stopwatch_state();
  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
  storage_schedule_next_wakeup(s_active, s_active_count);
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
