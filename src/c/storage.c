#include "timertime.h"

typedef struct {
  uint8_t font_style;
  uint8_t ring_start;
  uint8_t ring_dir;
  uint8_t clock_pos;
  uint16_t pin_threshold_min;
  uint8_t palette_order[8];
} LegacyAppSettings;

typedef struct {
  uint32_t id;
  uint32_t total_sec;
  time_t target_ts;
  uint32_t paused_rem_sec;
  bool is_paused;
  bool is_once_only;
  bool pin_sent;
  uint8_t color_idx;
} LegacyActiveTimer;

static const uint8_t s_default_palette_colors[] = {
  0xf8, // Goldenrod #FFAA00
  0xd8, // Pickle #55AA00 (quantized from #658828)
  0xc6, // Teal #005555
  0xe4, // Burnt Orange #AA5500
  0xe6, // Burgundy #AA5555
  0xe9, // Avocado #AAAA55
  0xf4, // Tangerine #FF5500
  0xd7  // Cobalt #5555FF
};
static const uint8_t s_default_palette_order[DEFAULT_PALETTE_COUNT] = {
  0, 1, 2, 4, 5, 6, 7
};

static void set_default_palette(AppSettings *settings) {
  settings->palette_count = DEFAULT_PALETTE_COUNT;
  memset(settings->palette_order, 0, sizeof(settings->palette_order));
  memset(settings->palette_colors, 0, sizeof(settings->palette_colors));
  memcpy(settings->palette_order, s_default_palette_order,
         sizeof(s_default_palette_order));
  memcpy(settings->palette_colors, s_default_palette_colors,
         sizeof(s_default_palette_colors));
}

static uint8_t migrate_legacy_color(uint8_t idx) {
  if (idx == 5) return 0;
  if (idx == 6) return 5;
  if (idx == 7) return 6;
  return idx;
}

GColor palette_get_color(const AppSettings *settings, uint8_t idx) {
  uint8_t packed = settings->palette_colors[idx % PALETTE_SIZE];
  return GColorFromRGB(((packed >> 4) & 0x03) * 85,
                       ((packed >> 2) & 0x03) * 85,
                       (packed & 0x03) * 85);
}

const char *palette_get_name(uint8_t idx) {
  static const char *names[] = {
    "Goldenrod", "Pickle", "Teal", "Burnt Orange",
    "Burgundy", "Avocado", "Tangerine", "Cobalt"
  };
  return idx < sizeof(names) / sizeof(names[0]) ? names[idx] : "Custom";
}

uint8_t palette_cycle_next(const AppSettings *settings, uint8_t idx) {
  if (settings->palette_count == 0) return 0;
  uint8_t selected = settings->palette_count - 1;
  for (uint8_t i = 0; i < settings->palette_count; i++) {
    if (settings->palette_order[i] == idx) {
      selected = i;
      break;
    }
  }
  return settings->palette_order[(selected + 1) % settings->palette_count];
}

uint8_t palette_next_available(const AppSettings *settings, const ActiveTimer *active, int active_count) {
  if (settings->palette_count == 0) return 0;
  for (int i = 0; i < settings->palette_count; i++) {
    uint8_t candidate = settings->palette_order[i];
    bool in_use = false;
    for (int j = 0; j < active_count; j++) {
      if (active[j].color_idx == candidate) {
        in_use = true;
        break;
      }
    }
    if (!in_use) {
      return candidate;
    }
  }
  return settings->palette_order[active_count % settings->palette_count];
}

static bool palette_settings_valid(const AppSettings *settings) {
  if (settings->palette_count == 0 || settings->palette_count > PALETTE_SIZE) return false;
  for (uint8_t i = 0; i < settings->palette_count; i++) {
    if (settings->palette_order[i] >= PALETTE_SIZE) return false;
    for (uint8_t j = 0; j < i; j++) {
      if (settings->palette_order[j] == settings->palette_order[i]) return false;
    }
  }
  return true;
}

static void insert_sorted_preset(SavedTimer *saved, int *saved_count, uint32_t sec, uint8_t color_idx) {
  if (*saved_count >= MAX_SAVED_TIMERS) return;
  int pos = *saved_count;
  for (int i = 0; i < *saved_count; i++) {
    if (saved[i].duration_sec > sec) {
      pos = i;
      break;
    }
  }
  for (int i = *saved_count; i > pos; i--) {
    saved[i] = saved[i - 1];
  }
  saved[pos].duration_sec = sec;
  saved[pos].color_idx = color_idx;
  (*saved_count)++;
}

void storage_init(AppSettings *settings, SavedTimer *saved, int *saved_count, ActiveTimer *active, int *active_count) {
  settings->font_style = FONT_DOT_MATRIX;
  settings->ring_start = RING_START_TOP;
  settings->ring_dir = RING_DIR_CW;
  settings->clock_pos = CLOCK_POS_TOP;
  settings->pin_threshold_min = 30;
  set_default_palette(settings);

  bool migrate = false;
  if (persist_exists(PERSIST_KEY_SETTINGS)) {
    AppSettings stored = {0};
    int bytes = persist_read_data(PERSIST_KEY_SETTINGS, &stored, sizeof(stored));
    if (bytes >= (int)sizeof(AppSettings)) {
      *settings = stored;
    } else if (bytes >= (int)sizeof(LegacyAppSettings)) {
      LegacyAppSettings legacy = {0};
      persist_read_data(PERSIST_KEY_SETTINGS, &legacy, sizeof(legacy));
      settings->font_style = legacy.font_style;
      settings->ring_start = legacy.ring_start;
      settings->ring_dir = legacy.ring_dir;
      settings->clock_pos = legacy.clock_pos;
      settings->pin_threshold_min = legacy.pin_threshold_min;
      settings->palette_count = sizeof(legacy.palette_order);
      for (uint8_t i = 0; i < sizeof(legacy.palette_order); i++) {
        uint8_t color = legacy.palette_order[i];
        settings->palette_order[i] = color == 5 ? 7 : migrate_legacy_color(color);
      }
      migrate = true;
    }
  }

  if (!palette_settings_valid(settings)) {
    set_default_palette(settings);
    migrate = true;
  }

  if (settings->font_style > FONT_IMPORTED) {
    settings->font_style = FONT_DOT_MATRIX;
    migrate = true;
  }
  if (settings->ring_start > RING_START_LEFT) {
    settings->ring_start = RING_START_TOP;
    migrate = true;
  }
  if (settings->ring_dir > RING_DIR_CCW) {
    settings->ring_dir = RING_DIR_CW;
    migrate = true;
  }
  if (settings->clock_pos > CLOCK_POS_OFF) {
    settings->clock_pos = CLOCK_POS_TOP;
    migrate = true;
  }
  if (settings->pin_threshold_min > 120) {
    settings->pin_threshold_min = 30;
    migrate = true;
  }

  *saved_count = 0;
  if (persist_exists(PERSIST_KEY_SAVED)) {
    int bytes = persist_read_data(PERSIST_KEY_SAVED, saved, sizeof(SavedTimer) * MAX_SAVED_TIMERS);
    *saved_count = bytes / sizeof(SavedTimer);
    if (*saved_count > MAX_SAVED_TIMERS) *saved_count = MAX_SAVED_TIMERS;
  } else {
    // Seed helpful starter presets in ascending order
    insert_sorted_preset(saved, saved_count, 60, 0);    // 1m
    insert_sorted_preset(saved, saved_count, 180, 1);   // 3m
    insert_sorted_preset(saved, saved_count, 300, 2);   // 5m
    insert_sorted_preset(saved, saved_count, 600, 4);   // 10m
  }

  *active_count = 0;
  if (persist_exists(PERSIST_KEY_ACTIVE)) {
    if (persist_exists(PERSIST_KEY_ACTIVE_VERSION) &&
        persist_read_int(PERSIST_KEY_ACTIVE_VERSION) >= 1) {
      int bytes = persist_read_data(PERSIST_KEY_ACTIVE, active,
                                    sizeof(ActiveTimer) * MAX_ACTIVE_TIMERS);
      *active_count = bytes / sizeof(ActiveTimer);
      if (*active_count > MAX_ACTIVE_TIMERS) *active_count = MAX_ACTIVE_TIMERS;
    } else {
      LegacyActiveTimer legacy[MAX_ACTIVE_TIMERS] = {0};
      int bytes = persist_read_data(PERSIST_KEY_ACTIVE, legacy,
                                    sizeof(legacy));
      *active_count = bytes / sizeof(LegacyActiveTimer);
      if (*active_count > MAX_ACTIVE_TIMERS) *active_count = MAX_ACTIVE_TIMERS;
      for (int i = 0; i < *active_count; i++) {
        active[i].id = legacy[i].id;
        active[i].total_sec = legacy[i].total_sec;
        active[i].target_ts = legacy[i].target_ts;
        active[i].paused_rem_sec = legacy[i].paused_rem_sec;
        active[i].is_paused = legacy[i].is_paused;
        active[i].is_once_only = legacy[i].is_once_only;
        active[i].pin_sent = legacy[i].pin_sent;
        active[i].color_idx = legacy[i].color_idx;
        for (int preset_idx = 0; preset_idx < *saved_count; preset_idx++) {
          if (!active[i].is_once_only &&
              saved[preset_idx].duration_sec == active[i].total_sec) {
            active[i].preset_duration_sec = active[i].total_sec;
            break;
          }
        }
      }
      migrate = true;
    }
  }

  if (migrate) {
    for (int i = 0; i < *saved_count; i++) {
      saved[i].color_idx = migrate_legacy_color(saved[i].color_idx);
    }
    for (int i = 0; i < *active_count; i++) {
      active[i].color_idx = migrate_legacy_color(active[i].color_idx);
    }
    storage_save_all(settings, saved, *saved_count, active, *active_count);
  }
}

void storage_save_settings(const AppSettings *settings) {
  persist_write_data(PERSIST_KEY_SETTINGS, settings, sizeof(AppSettings));
}

void storage_save_timers(const SavedTimer *saved, int saved_count,
                         const ActiveTimer *active, int active_count) {
  if (saved_count > 0) {
    persist_write_data(PERSIST_KEY_SAVED, saved, sizeof(SavedTimer) * saved_count);
  } else {
    persist_delete(PERSIST_KEY_SAVED);
  }
  if (active_count > 0) {
    persist_write_data(PERSIST_KEY_ACTIVE, active, sizeof(ActiveTimer) * active_count);
  } else {
    persist_delete(PERSIST_KEY_ACTIVE);
  }
  persist_write_int(PERSIST_KEY_ACTIVE_VERSION, 1);
}

void storage_save_all(const AppSettings *settings, const SavedTimer *saved, int saved_count,
                      const ActiveTimer *active, int active_count) {
  storage_save_settings(settings);
  storage_save_timers(saved, saved_count, active, active_count);
}

void storage_schedule_next_wakeup(const ActiveTimer *active, int active_count) {
  wakeup_cancel_all();
  time_t earliest = 0;
  int earliest_idx = -1;
  for (int i = 0; i < active_count; i++) {
    if (!active[i].is_paused && active[i].target_ts > 0) {
      if (earliest == 0 || active[i].target_ts < earliest) {
        earliest = active[i].target_ts;
        earliest_idx = i;
      }
    }
  }
  if (earliest_idx >= 0) {
    time_t now = time(NULL);
    if (earliest <= now) {
      earliest = now + 2;
    }
    wakeup_schedule(earliest, (int32_t)active[earliest_idx].id, true);
  }
}

void timeline_send_pin_action(uint8_t action, uint32_t timer_id, time_t target_ts, uint32_t total_sec) {
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) {
    return;
  }
  dict_write_uint8(iter, MESSAGE_KEY_KEY_PIN_ACTION, action); // 1 = upsert, 2 = delete
  dict_write_uint32(iter, MESSAGE_KEY_KEY_PIN_ID, timer_id);
  dict_write_int32(iter, MESSAGE_KEY_KEY_PIN_TIMESTAMP, (int32_t)target_ts);

  char title_buf[32];
  uint32_t hrs = total_sec / 3600;
  uint32_t mins = (total_sec % 3600) / 60;
  uint32_t secs = total_sec % 60;
  if (hrs > 0) {
    snprintf(title_buf, sizeof(title_buf), "Timer (%luh %lum)", (unsigned long)hrs, (unsigned long)mins);
  } else if (secs > 0) {
    snprintf(title_buf, sizeof(title_buf), "Timer (%lum %lus)", (unsigned long)mins, (unsigned long)secs);
  } else {
    snprintf(title_buf, sizeof(title_buf), "Timer (%lum)", (unsigned long)mins);
  }
  dict_write_cstring(iter, MESSAGE_KEY_KEY_PIN_TITLE, title_buf);
  app_message_outbox_send();
}
