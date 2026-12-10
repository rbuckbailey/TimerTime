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
static SavedTimer s_saved[MAX_SAVED_TIMERS];
static int s_saved_count = 0;

static ActiveTimer s_active[MAX_ACTIVE_TIMERS];
static int s_active_count = 0;
static uint32_t s_next_timer_id = 1;
static int s_featured_active_idx = -1;

static AppScreenState s_screen = SCREEN_SELECT;

// Timer Select state (0 = '+', 1..s_saved_count = saved presets)
static int s_select_index = 0;
static float s_select_rotation = 0.0f;
static float s_select_rotation_target = 0.0f;
static float s_select_rotation_velocity = 0.0f;
static AppTimer *s_select_animation_timer;
static bool s_select_action_menu_open = false;
static bool s_select_suppress_repeats = false;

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
static uint8_t s_snooze_minutes = 1;
static bool s_alarm_flash_enabled = true;
static bool s_alarm_flash_active = false;
static AppTimer *s_alarm_flash_timer;
static bool s_touch_pause_on_tap = false;
static bool s_touch_single_tap_dismiss = false;

#if defined(PBL_TOUCH)
static GRect s_running_touch_bounds[MAX_ACTIVE_TIMERS];
static GRect s_screen_bounds;
static bool s_touch_is_down = false;
static bool s_touch_non_navigational = false;
static bool s_touch_long_press_fired = false;
static bool s_touch_ignore_next_tap = false;
static GPoint s_touch_start_point;
static AppTimer *s_touch_hold_timer;
static AppTimer *s_alarm_dismiss_timer;
static int32_t s_wheel_last_angle = 0;
static int s_wheel_start_radius = 0;
static bool s_wheel_tracking = false;
static bool s_wheel_drag_moved = false;
static void cancel_alarm_double_tap(void);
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

static void show_running_timers(void) {
  if (s_active_count <= 0) return;
  s_timer_action_menu_open = false;
  s_timer_action_idx = -1;
  s_screen = SCREEN_RUNNING;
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

static int select_item_count(void) {
  return s_saved_count + 1 + (s_active_count > 0 ? 1 : 0);
}

static int select_view_timers_index(void) {
  return s_saved_count + 1;
}

static bool select_item_is_view_timers(int index) {
  return s_active_count > 0 && index == select_view_timers_index();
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
  cancel_alarm_double_tap();
#endif
  stop_select_animation(true);
  stop_alarm_flash();
  s_timer_action_menu_open = false;
  s_timer_action_idx = -1;
  s_alarm_timer_valid = timer != NULL;
  if (timer) {
    s_alarm_timer = *timer;
    s_alarm_color_idx = timer->color_idx;
  }
  s_alarm_started_at = now;
  s_alarm_ringing = true;
  play_alarm_vibration();
  mark_canvas_dirty();
}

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

static void move_featured_timer(int direction, time_t now) {
  if (s_active_count < 2) return;
  int order[MAX_ACTIVE_TIMERS];
  get_active_timer_order(now, order);
  int selected_idx = get_featured_active_index(now);
  int selected_pos = 0;
  while (selected_pos < s_active_count && order[selected_pos] != selected_idx) {
    selected_pos++;
  }
  if (selected_pos >= s_active_count) selected_pos = 0;
  int next_pos = (selected_pos + direction + s_active_count) % s_active_count;
  s_featured_active_idx = order[next_pos];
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
  s_timer_action_menu_open = false;
  s_screen = SCREEN_RUNNING;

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
  cancel_alarm_double_tap();
#endif
  stop_alarm_flash();
  s_alarm_ringing = false;
  s_alarm_timer_valid = false;
  vibes_cancel();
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
  cancel_alarm_double_tap();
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
  cancel_alarm_double_tap();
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
    s_screen = SCREEN_SELECT;
    s_select_index = 0;
    s_select_action_menu_open = false;
    sync_select_rotation();
  }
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

#define SELECT_LABEL_MAX (MAX_SAVED_TIMERS + 2)
#define SELECT_LABEL_GAP 3
#define SELECT_FONT_MIN_HEIGHT 18

typedef struct {
  char text[16];
  GSize size;
  GColor color;
  int half_diagonal;
  bool view_timers;
} SelectLabel;

typedef struct {
  bool valid;
  bool has_custom_font;
  bool all_labels_fit;
  bool has_view_timers;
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
  GRect inner_bounds = render_rings_get_inner_bounds(bounds, s_active_count, false);
  int min_dimension = inner_bounds.size.w < inner_bounds.size.h
    ? inner_bounds.size.w : inner_bounds.size.h;
  int safe_radius = min_dimension / 2;
  int total_items = select_item_count();
  DigitFontStyle font_style = (DigitFontStyle)s_settings.font_style;
  bool has_custom_font = render_digits_has_custom_font();
  SelectLayoutCache *layout = &s_select_layout;
  bool layout_changed = !layout->valid ||
    !grect_equal(&layout->inner_bounds, &inner_bounds) ||
    layout->safe_radius != safe_radius ||
    layout->total_items != total_items ||
    layout->has_view_timers != (s_active_count > 0) ||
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
    layout->has_view_timers = s_active_count > 0;
    layout->selected = s_select_index;
    layout->font_style = font_style;
    layout->has_custom_font = has_custom_font;
    layout->custom_font_size_percent = s_imported_font_size_percent;
    for (int i = 0; i < total_items; i++) {
      layout->labels[i].view_timers = select_item_is_view_timers(i);
      if (i == 0) {
        snprintf(layout->labels[i].text, sizeof(layout->labels[i].text), "+");
      } else if (layout->labels[i].view_timers) {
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
    if (i == 0 || layout->labels[i].view_timers) {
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
#if defined(PBL_TOUCH)
    const char *prompt = "Tap/SEL: Save+Run\nTap/DOWN: Once";
#else
    const char *prompt = "UP/SEL: Save+Run\nDOWN: Once Only";
#endif
    graphics_draw_text(ctx, prompt, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(center.x - 50, center.y - 20, 100, 40),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  } else {
    char hint[32];
    if (s_color_flash_ticks > 0) {
      snprintf(hint, sizeof(hint), "Color: %s", palette_get_name(s_edit_color_idx));
    } else {
 #if defined(PBL_TOUCH)
      snprintf(hint, sizeof(hint), "Hold time: Palette");
 #else
      snprintf(hint, sizeof(hint), "Hold SEL: Color");
 #endif
    }
    graphics_context_set_text_color(ctx, active_col);
    graphics_draw_text(ctx, hint, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(center.x - 56, center.y + 18, 112, 18), GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  }
  if (s_creator_palette_open) draw_creator_palette(ctx, bounds);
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

static void draw_running_screen(GContext *ctx, GRect bounds, time_t now) {
  if (s_active_count <= 0) return;

#if defined(PBL_TOUCH)
  memset(s_running_touch_bounds, 0, sizeof(s_running_touch_bounds));
#endif
  GPoint center = grect_center_point(&bounds);
  GRect inner_bounds = render_rings_get_inner_bounds(bounds, s_active_count, false);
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
  int order[MAX_ACTIVE_TIMERS];
  get_active_timer_order(now, order);
  int featured_idx = get_featured_active_index(now);
  int featured_pos = 0;
  while (featured_pos < s_active_count && order[featured_pos] != featured_idx) {
    featured_pos++;
  }
  if (featured_pos >= s_active_count) featured_pos = 0;
  featured_idx = order[featured_pos];
  ActiveTimer *feat = &s_active[featured_idx];

  uint32_t feat_rem = get_remaining_sec(feat, now);
  GColor feat_col = feat->is_paused ? GColorDarkGray : get_primary_tint_color();
  bool feat_real_light = s_lcd_real_light && !feat->is_paused;

  if (s_active_count == 1) {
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
  } else {
    int row_gap = 2;
    int usable_height = content.size.h - row_gap * (s_active_count - 1);
    int row_unit = usable_height / (s_active_count + 1);
    if (row_unit < 1) row_unit = 1;
    int featured_height = row_unit * 2;
    GRect featured_box = GRect(content.origin.x, content.origin.y,
                               content.size.w, featured_height);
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

    int secondary_width = content.size.w * 4 / 5;
    if (secondary_width < 1) secondary_width = content.size.w;
    int secondary_x = content.origin.x + (content.size.w - secondary_width) / 2;
    int row_y = content.origin.y + featured_height + row_gap;
    int secondary_row = 0;
    int secondary_count = s_active_count - 1;
    int secondary_height = usable_height - featured_height;
    int secondary_row_height = secondary_height / secondary_count;
    int taller_rows = secondary_height % secondary_count;
    uint32_t max_secondary_hours = 0;
    for (int i = 0; i < s_active_count; i++) {
      int idx = order[i];
      if (idx == featured_idx) continue;
      uint32_t hours = s_active[idx].total_sec / 3600;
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
    for (int i = 0; i < s_active_count; i++) {
      int idx = order[i];
      if (idx == featured_idx) continue;

      int row_height = secondary_row_height + (probe_row < taller_rows ? 1 : 0);
      if (row_height < 1) break;
      GRect probe = GRect(secondary_x, probe_y, secondary_width, secondary_row_height);
      GRect fitted = fit_running_box_to_circle(
        get_remaining_sec(&s_active[idx], now), probe, center, circle_radius,
        hour_digits);
      if (fitted.size.w > 0 && fitted.size.w < common_secondary_width) {
        common_secondary_width = fitted.size.w;
      }
      probe_y += row_height + row_gap;
      probe_row++;
    }
#endif
    for (int i = 0; i < s_active_count; i++) {
      int idx = order[i];
      if (idx == featured_idx) continue;

      int row_height = secondary_row_height + (secondary_row < taller_rows ? 1 : 0);
      if (row_height < 1) break;

      ActiveTimer *timer = &s_active[idx];
      uint32_t remaining = get_remaining_sec(timer, now);
      GColor color = timer->is_paused ? GColorDarkGray :
        palette_get_color(&s_settings, timer->color_idx);
      GRect row = GRect(secondary_x, row_y, common_secondary_width,
                        secondary_row_height);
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
      row_y += row_height + row_gap;
      secondary_row++;
    }
  }

  // 3. Running Timer Action Menu
  if (s_timer_action_menu_open) {
    GRect modal = running_action_menu_bounds(center);
    draw_device_popup_shape(ctx, modal, GColorBlack, GColorWhite, 18, true);
    graphics_context_set_text_color(ctx, GColorWhite);
    const char *pause_resume = "Pause";
    if (s_timer_action_idx >= 0 && s_timer_action_idx < s_active_count &&
        s_active[s_timer_action_idx].is_paused) {
      pause_resume = "Resume";
    }
    char menu_text[64];
#if defined(PBL_TOUCH)
    snprintf(menu_text, sizeof(menu_text), "Swipe up: Cancel\nTap: %s\nSwipe down: Edit",
             pause_resume);
#else
    snprintf(menu_text, sizeof(menu_text), "UP: Cancel\nSEL: %s\nDOWN: Edit",
             pause_resume);
#endif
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

  // Always render active concentric timer rings on EVERY screen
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

  RingMaskState ring_mask;
  render_active_rings(ctx, bounds, render_active, render_active_count, ring_settings,
                      s_ring_order, s_ring_sort_metric,
                      s_ring_dither_style, s_ring_dither_percent, s_ring_border_width, now,
                      preview_sec, s_edit_color_idx, has_preview_ring, &ring_mask);

  render_edge_clock(ctx, bounds, (EdgeClockPos)s_settings.clock_pos, s_clock_format,
                    (DigitFontStyle)s_settings.font_style, s_clock_size,
                    s_ring_border_width, s_clock_align, &ring_mask,
                    s_lcd_real_light, s_clock_bold, s_clock_tone);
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
#if defined(PBL_TOUCH)
    graphics_draw_text(ctx, "Swipe up / tap\nRepeat",
                       fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(center.x - 56, center.y - 53, 112, 34),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    graphics_draw_text(ctx, "TIME'S UP!\nDouble-tap center",
                       fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(center.x - 56, center.y - 17, 112, 34),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    graphics_draw_text(ctx, "Swipe down / tap\nSnooze",
                       fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(center.x - 56, center.y + 19, 112, 34),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
#else
    graphics_draw_text(ctx, "TIME'S UP!\nUP: Repeat\nDOWN: Snooze\nSEL/BACK: Dismiss",
                       fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(center.x - 56, center.y - 36, 112, 72),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
#endif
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
  s_timer_action_idx = idx;
  s_timer_action_menu_open = true;
  vibes_short_pulse();
  mark_canvas_dirty();
}

static void up_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (should_ignore_alarm_repeat(recognizer)) return;
  if (s_select_suppress_repeats) {
    if (click_is_repeating(recognizer)) return;
    s_select_suppress_repeats = false;
  }
  if (s_alarm_ringing) {
    s_alarm_action_suppress_repeats = true;
    repeat_alarm_timer();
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
      // UP = Cancel timer without deleting its saved preset
      int idx = s_timer_action_idx >= 0 ? s_timer_action_idx :
        get_featured_active_index(time(NULL));
      remove_active_timer(idx);
    } else if (s_active_count > 1) {
      move_featured_timer(-1, time(NULL));
    }
  }
  mark_canvas_dirty();
}

static void down_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (should_ignore_alarm_repeat(recognizer)) return;
  if (s_select_suppress_repeats) {
    if (click_is_repeating(recognizer)) return;
    s_select_suppress_repeats = false;
  }
  if (s_alarm_ringing) {
    s_alarm_action_suppress_repeats = true;
    snooze_alarm(false);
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
      // DOWN edits the selected running timer.
      int idx = s_timer_action_idx >= 0 ? s_timer_action_idx :
        get_featured_active_index(time(NULL));
      s_timer_action_menu_open = false;
      s_timer_action_idx = -1;
      open_creator_edit_active(idx);
      return;
    } else if (s_active_count > 1) {
      move_featured_timer(1, time(NULL));
    }
  }
  mark_canvas_dirty();
}

static void select_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (s_alarm_ringing) { dismiss_alarm_if_ringing(); return; }

  if (s_screen == SCREEN_SELECT) {
    if (s_select_action_menu_open) {
      s_select_action_menu_open = false;
      mark_canvas_dirty();
      return;
    } else if (s_select_index == 0) {
      open_creator_new();
    } else if (select_item_is_view_timers(s_select_index)) {
      show_running_timers();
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
      // SELECT pauses or resumes the selected running timer.
      int idx = s_timer_action_idx >= 0 ? s_timer_action_idx :
        get_featured_active_index(time(NULL));
      s_timer_action_menu_open = false;
      s_timer_action_idx = -1;
      toggle_active_timer(idx);
    } else {
      toggle_active_timer(get_featured_active_index(time(NULL)));
    }
  }
  mark_canvas_dirty();
}

static void select_long_click_handler(ClickRecognizerRef recognizer, void *context) {
  if (s_alarm_ringing) { dismiss_alarm_if_ringing(); return; }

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
  } else if (s_screen == SCREEN_RUNNING && s_active_count > 0) {
    // Long-press SELECT opens the action menu for running or paused timers.
    open_timer_action_menu(get_featured_active_index(time(NULL)));
  }
}

static void back_click_handler(ClickRecognizerRef recognizer, void *context) {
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
        ((s_active_count > 0) ? SCREEN_RUNNING : SCREEN_SELECT);
      if (s_screen == SCREEN_SELECT) sync_select_rotation();
    }
    mark_canvas_dirty();
  } else if (s_screen == SCREEN_RUNNING) {
    if (s_timer_action_menu_open) {
      s_timer_action_menu_open = false;
      s_timer_action_idx = -1;
    } else {
      // Return to Timer Select without stopping running timers
      s_select_index = s_active_count > 0
        ? select_view_timers_index() : 0;
      s_screen = SCREEN_SELECT;
      s_select_action_menu_open = false;
      sync_select_rotation();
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
#define ALARM_DOUBLE_TAP_MS 450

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

static void cancel_alarm_double_tap(void) {
  if (s_alarm_dismiss_timer) {
    app_timer_cancel(s_alarm_dismiss_timer);
    s_alarm_dismiss_timer = NULL;
  }
}

static void alarm_double_tap_timeout(void *context) {
  (void)context;
  s_alarm_dismiss_timer = NULL;
}

static void handle_alarm_center_tap(void) {
  if (s_touch_single_tap_dismiss) {
    cancel_alarm_double_tap();
    dismiss_alarm_if_ringing();
    return;
  }
  if (s_alarm_dismiss_timer) {
    cancel_alarm_double_tap();
    dismiss_alarm_if_ringing();
    return;
  }
  s_alarm_dismiss_timer = app_timer_register(ALARM_DOUBLE_TAP_MS,
                                              alarm_double_tap_timeout, NULL);
  if (!s_alarm_dismiss_timer) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not schedule alarm double-tap detection");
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
  GPoint center = touch_screen_center();
  if (s_alarm_ringing) {
    GRect popup = GRect(center.x - 58, center.y - 58, 116, 116);
    if (!touch_point_in_device_popup(point, popup, 18)) {
      cancel_alarm_double_tap();
      return;
    }
    int dy = point.y - center.y;
    if (dy < -18) {
      cancel_alarm_double_tap();
      repeat_alarm_timer();
    } else if (dy > 18) {
      cancel_alarm_double_tap();
      snooze_alarm(false);
    } else {
      handle_alarm_center_tap();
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
    if (index < 0) return;
    s_select_index = index;
    sync_select_rotation();
    if (index == 0) open_creator_new();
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
      if (!touch_point_in_device_popup(point, popup, 18)) return;
      if (point.y < center.y) save_and_run_creator_timer();
      else {
        uint32_t duration = (uint32_t)(s_edit_hours * 3600 +
                                       s_edit_minutes * 60 + s_edit_seconds);
        s_prompt_save_or_once = false;
        start_timer_instance(duration, s_edit_color_idx, true);
      }
      return;
    }
    int start_x = center.x - 57;
    int field_y = center.y - 22;
    CreatorField fields[] = {
      CREATOR_FIELD_HOURS, CREATOR_FIELD_MINUTES, CREATOR_FIELD_SECONDS
    };
    for (int i = 0; i < 3; i++) {
      GRect field = GRect(start_x + i * 40, field_y, 34, 36);
      if (touch_point_in_rect(point, field)) {
        s_creator_field = fields[i];
        s_show_zero_warning = false;
        mark_canvas_dirty();
        return;
      }
    }
    return;
  }

  if (s_screen == SCREEN_RUNNING) {
    if (s_timer_action_menu_open) {
      GRect popup = running_action_menu_bounds(center);
      if (!touch_point_in_device_popup(point, popup, 18)) {
        s_timer_action_menu_open = false;
        s_timer_action_idx = -1;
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
    int idx = touch_running_timer_at_point(point);
    if (idx < 0) return;
    if (idx != get_featured_active_index(time(NULL))) {
      s_featured_active_idx = idx;
      mark_canvas_dirty();
    } else if (s_touch_pause_on_tap) {
      toggle_active_timer(idx);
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
    int idx = touch_running_timer_at_point(point);
    if (idx >= 0) open_timer_action_menu(idx);
  }
}

static void touch_hold_timeout(void *context) {
  (void)context;
  s_touch_hold_timer = NULL;
  if (!s_touch_is_down || s_touch_non_navigational) return;
  s_touch_long_press_fired = true;
  s_touch_ignore_next_tap = true;
  handle_touch_long_press(s_touch_start_point);
}

static void touch_service_handler(const TouchEvent *event, void *context) {
  (void)context;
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
    if (!s_touch_is_down) return;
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
  if (s_touch_ignore_next_tap || s_touch_long_press_fired) {
    s_touch_ignore_next_tap = false;
    s_touch_long_press_fired = false;
    return;
  }
  handle_touch_tap(tap_recognizer_get_tap_point(recognizer));
}

static void touch_swipe_recognizer_handler(const Recognizer *recognizer,
                                           RecognizerEvent event) {
  if (event != RecognizerEvent_Completed || s_touch_non_navigational) return;
  SwipeDirection direction = swipe_recognizer_get_direction(recognizer);
  if (s_alarm_ringing) {
    if (direction == SwipeDirection_Up) {
      cancel_alarm_double_tap();
      repeat_alarm_timer();
    } else if (direction == SwipeDirection_Down) {
      cancel_alarm_double_tap();
      snooze_alarm(false);
    }
    return;
  }
  if (s_screen == SCREEN_SELECT || s_creator_palette_open) return;
  if (s_screen == SCREEN_RUNNING) {
    if (s_timer_action_menu_open) {
      if (direction == SwipeDirection_Up) handle_timer_action_tap(0);
      else if (direction == SwipeDirection_Down) handle_timer_action_tap(2);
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
    dict_find(iter, MESSAGE_KEY_KEY_SNOOZE_MINUTES) ||
    dict_find(iter, MESSAGE_KEY_KEY_ALARM_FLASH) ||
    dict_find(iter, MESSAGE_KEY_KEY_LCD_REAL_LIGHT) ||
    dict_find(iter, MESSAGE_KEY_KEY_IMPORTED_FONT_SIZE) ||
    dict_find(iter, MESSAGE_KEY_KEY_CLOCK_BOLD) ||
    dict_find(iter, MESSAGE_KEY_KEY_CLOCK_TONE) ||
    dict_find(iter, MESSAGE_KEY_KEY_PRIMARY_TINT) ||
    dict_find(iter, MESSAGE_KEY_KEY_TOUCH_PAUSE_TAP) ||
    dict_find(iter, MESSAGE_KEY_KEY_TOUCH_SINGLE_TAP_DISMISS);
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

  if (s_active_count > 0) {
    s_screen = SCREEN_RUNNING;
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
  stop_alarm_flash();
#if defined(PBL_TOUCH)
  if (s_touch_hold_timer) app_timer_cancel(s_touch_hold_timer);
  if (s_alarm_dismiss_timer) app_timer_cancel(s_alarm_dismiss_timer);
  touch_service_unsubscribe();
  app_touch_navigation_enable(false);
#endif
  storage_save_all(&s_settings, s_saved, s_saved_count, s_active, s_active_count);
  storage_schedule_next_wakeup(s_active, s_active_count);
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
