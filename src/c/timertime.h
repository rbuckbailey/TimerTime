#pragma once
#include <pebble.h>

#define MAX_SAVED_TIMERS 12
#define MAX_ACTIVE_TIMERS 8
#define PALETTE_SIZE 64
#define DEFAULT_PALETTE_COUNT 8

#if defined(PBL_ROUND)
#define TIMER_RING_BAND_PX 48
#else
#define TIMER_RING_BAND_PX 28
#endif

#define PERSIST_KEY_SETTINGS 1
#define PERSIST_KEY_SAVED 2
#define PERSIST_KEY_ACTIVE 3
#define PERSIST_KEY_CLOCK_FORMAT 4

typedef enum {
  SCREEN_SELECT = 0,
  SCREEN_CREATOR,
  SCREEN_RUNNING
} AppScreenState;

typedef enum {
  CREATOR_FIELD_MINUTES = 0,
  CREATOR_FIELD_HOURS,
  CREATOR_FIELD_SECONDS
} CreatorField;

typedef enum {
  FONT_DOT_MATRIX = 0,
  FONT_SEGMENTED_LCD = 1
} DigitFontStyle;

typedef enum {
  RING_START_TOP = 0,
  RING_START_RIGHT = 1,
  RING_START_BOTTOM = 2,
  RING_START_LEFT = 3
} RingStartPos;

typedef enum {
  RING_DIR_CW = 0,
  RING_DIR_CCW = 1
} RingDirection;

typedef enum {
  CLOCK_POS_TOP = 0,
  CLOCK_POS_BOTTOM = 1,
  CLOCK_POS_OFF = 2
} EdgeClockPos;

typedef enum {
  CLOCK_FORMAT_SYSTEM = 0,
  CLOCK_FORMAT_12H,
  CLOCK_FORMAT_24H
} ClockFormat;

typedef struct {
  uint32_t duration_sec;
  uint8_t color_idx;
} SavedTimer;

typedef struct {
  uint32_t id;
  uint32_t total_sec;
  time_t target_ts;
  uint32_t paused_rem_sec;
  bool is_paused;
  bool is_once_only;
  bool pin_sent;
  uint8_t color_idx;
} ActiveTimer;

typedef struct {
  uint8_t font_style;
  uint8_t ring_start;
  uint8_t ring_dir;
  uint8_t clock_pos;
  uint16_t pin_threshold_min;
  uint8_t palette_order[PALETTE_SIZE];
  uint8_t palette_colors[PALETTE_SIZE];
  uint8_t palette_count;
} AppSettings;

// Palette & Helpers
GColor palette_get_color(const AppSettings *settings, uint8_t palette_idx);
const char *palette_get_name(uint8_t palette_idx);
uint8_t palette_next_available(const AppSettings *settings, const ActiveTimer *active, int active_count);
uint8_t palette_cycle_next(const AppSettings *settings, uint8_t palette_idx);

// Storage & Wakeups & Timeline Pins
void storage_init(AppSettings *settings, SavedTimer *saved, int *saved_count, ActiveTimer *active, int *active_count);
void storage_save_all(const AppSettings *settings, const SavedTimer *saved, int saved_count, const ActiveTimer *active, int active_count);
void storage_schedule_next_wakeup(const ActiveTimer *active, int active_count);
void timeline_send_pin_action(uint8_t action, uint32_t timer_id, time_t target_ts, uint32_t total_sec);

// Digit & Icon Rendering
void render_time_digits(GContext *ctx, uint32_t seconds, GRect box, DigitFontStyle style, GColor color);
void render_edit_pencil_icon(GContext *ctx, GPoint center, GColor color);
void render_edge_clock(GContext *ctx, GRect bounds, EdgeClockPos pos, GColor color, ClockFormat format);

// Ring & Screen Rendering
void render_active_rings(GContext *ctx, GRect bounds, const ActiveTimer *active, int active_count, const AppSettings *settings, time_t now, uint32_t preview_sec, uint8_t preview_color_idx, bool has_preview);
