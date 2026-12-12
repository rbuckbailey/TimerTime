#pragma once
#include <pebble.h>

#define MAX_SAVED_TIMERS 12
#define MAX_ACTIVE_TIMERS 8
#define PALETTE_SIZE 64
#define DEFAULT_PALETTE_COUNT 7
#define CUSTOM_FONT_GLYPH_WIDTH 32
#define CUSTOM_FONT_GLYPH_HEIGHT 48
#define CUSTOM_FONT_GLYPH_COUNT 11
#define CUSTOM_FONT_DATA_BYTES (CUSTOM_FONT_GLYPH_COUNT * CUSTOM_FONT_GLYPH_WIDTH * CUSTOM_FONT_GLYPH_HEIGHT / 8)
#define CUSTOM_FONT_CHUNK_DATA_BYTES 220
#define CUSTOM_FONT_CHUNK_COUNT ((CUSTOM_FONT_DATA_BYTES + CUSTOM_FONT_CHUNK_DATA_BYTES - 1) / CUSTOM_FONT_CHUNK_DATA_BYTES)

#if defined(PBL_ROUND)
#define TIMER_RING_BAND_PX 48
#else
#define TIMER_RING_BAND_PX 28
#endif

#define PERSIST_KEY_SETTINGS 1
#define PERSIST_KEY_SAVED 2
#define PERSIST_KEY_ACTIVE 3
#define PERSIST_KEY_CLOCK_FORMAT 4
#define PERSIST_KEY_RING_ORDER 5
#define PERSIST_KEY_ALARM_VIBE 6
#define PERSIST_KEY_SNOOZE_MINUTES 7
#define PERSIST_KEY_RING_DITHER 8
#define PERSIST_KEY_RING_DITHER_PERCENT 9
#define PERSIST_KEY_RING_BORDER_WIDTH 10
#define PERSIST_KEY_ACTIVE_VERSION 11
#define PERSIST_KEY_ALARM_FLASH 12
#define PERSIST_KEY_CLOCK_SIZE 13
#define PERSIST_KEY_CLOCK_ALIGN 14
#define PERSIST_KEY_RING_SORT_METRIC 15
#define PERSIST_KEY_LCD_REAL_LIGHT 16
#define PERSIST_KEY_PRIMARY_TINT 17
#define PERSIST_KEY_CUSTOM_FONT_CHUNK_BASE 18
#define PERSIST_KEY_CUSTOM_FONT_VALID 28
#define PERSIST_KEY_IMPORTED_FONT_SIZE 29
#define PERSIST_KEY_CLOCK_BOLD 30
#define PERSIST_KEY_CLOCK_TONE 31
#define PERSIST_KEY_TOUCH_PAUSE_TAP 32
#define PERSIST_KEY_TOUCH_SINGLE_TAP_DISMISS 33
#define PERSIST_KEY_STOPWATCH_ENABLED 34
#define PERSIST_KEY_STOPWATCH_MS 35
#define PERSIST_KEY_STOPWATCH_RING_ORDER 36
#define PERSIST_KEY_STOPWATCH_MONO_BORDER 37
#define PERSIST_KEY_STOPWATCH_STATE 38
#define PERSIST_KEY_STOPWATCH_BORDER_STYLE 39
#define PERSIST_KEY_SELECT_TIMEOUT 40
#define PERSIST_KEY_TIMER_SEGMENTED 41
#define PERSIST_KEY_TIMER_SEGMENTED_STYLE 42
#define PERSIST_KEY_TIMER_SEGMENTED_DIR 43
#define PERSIST_KEY_TIMER_SEGMENTED_MONO 44
#define PERSIST_KEY_ALARM_CONTROLS 45

#define SELECT_TIMEOUT_DEFAULT 30
#define SELECT_TIMEOUT_MAX 120

#define RING_BORDER_WIDTH_MIN 1
#define RING_BORDER_WIDTH_MAX 5
#define RING_BORDER_WIDTH_DEFAULT 3
#define CLOCK_SIZE_MIN 50
#define CLOCK_SIZE_MAX 100
#define CLOCK_SIZE_DEFAULT 100

#define ALARM_RESPONSE_TIMEOUT_SECONDS 15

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
  FONT_SEGMENTED_LCD = 1,
  FONT_IMPORTED = 2
} DigitFontStyle;

typedef enum {
  CLOCK_TONE_BRIGHT = 0,
  CLOCK_TONE_DARK
} ClockTone;

typedef enum {
  PRIMARY_TINT_WHITE = 0,
  PRIMARY_TINT_RED,
  PRIMARY_TINT_AMBER,
  PRIMARY_TINT_GREEN,
  PRIMARY_TINT_CYAN
} PrimaryTint;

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
  RING_ORDER_ASCENDING = 0,
  RING_ORDER_DESCENDING = 1
} RingOrder;

typedef enum {
  STOPWATCH_RING_SECONDS_OUTER = 0,
  STOPWATCH_RING_SECONDS_INNER = 1
} StopwatchRingOrder;

typedef enum {
  STOPWATCH_BORDER_BLACK_SOLID = 0,
  STOPWATCH_BORDER_SOLID_BLACK_DITHER = 1,
  STOPWATCH_BORDER_SOLID_WHITE_DITHER = 2
} StopwatchBorderStyle;

typedef enum {
  RING_SORT_PERCENT_COMPLETE = 0,
  RING_SORT_TIME_LEFT,
  RING_SORT_FULL_LENGTH
} RingSortMetric;

typedef enum {
  ALARM_VIBE_SHORT = 0,
  ALARM_VIBE_LONG = 1,
  ALARM_VIBE_DOUBLE = 2
} AlarmVibration;

typedef enum {
  ALARM_CONTROLS_PEBBLE_OS = 0,
  ALARM_CONTROLS_SWIPE_UP_DISMISS = 1,
  ALARM_CONTROLS_CLASSIC = 2
} AlarmControlLayout;

typedef enum {
  RING_DITHER_BLACK = 0,
  RING_DITHER_WHITE = 1
} RingDitherStyle;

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

typedef enum {
  CLOCK_ALIGN_INNER = 0,
  CLOCK_ALIGN_CENTER,
  CLOCK_ALIGN_OUTER
} ClockAlign;

typedef struct {
  uint32_t duration_sec;
  uint8_t color_idx;
} SavedTimer;

typedef struct {
  uint32_t id;
  uint32_t total_sec;
  uint32_t preset_duration_sec;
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

typedef struct {
  bool is_active;
  bool is_paused;
  time_t start_sec;
  uint16_t start_ms;
  uint64_t elapsed_ms;
  uint64_t last_lap_ms;
  uint16_t lap_count;
} StopwatchState;

typedef struct {
  GRect rect;
  int thickness;
  float progress;
  RingStartPos start_pos;
  RingDirection direction;
  RingDitherStyle dither_style;
  uint8_t dither_percent;
  uint8_t border_width;
  GColor color;
  bool is_segmented;
  bool is_countdown;
  uint8_t lit_segments;
  StopwatchBorderStyle stopwatch_border_style;
} RingMask;

typedef struct {
  RingMask rings[MAX_ACTIVE_TIMERS + 1];
  uint8_t count;
} RingMaskState;

// Palette & Helpers
GColor palette_get_color(const AppSettings *settings, uint8_t palette_idx);
const char *palette_get_name(uint8_t palette_idx);
uint8_t palette_next_available(const AppSettings *settings, const ActiveTimer *active, int active_count);
uint8_t palette_cycle_next(const AppSettings *settings, uint8_t palette_idx);

// Storage & Wakeups & Timeline Pins
void storage_init(AppSettings *settings, SavedTimer *saved, int *saved_count, ActiveTimer *active, int *active_count);
void storage_save_settings(const AppSettings *settings);
void storage_save_timers(const SavedTimer *saved, int saved_count, const ActiveTimer *active, int active_count);
void storage_save_all(const AppSettings *settings, const SavedTimer *saved, int saved_count, const ActiveTimer *active, int active_count);
void storage_schedule_next_wakeup(const ActiveTimer *active, int active_count);
void timeline_send_pin_action(uint8_t action, uint32_t timer_id, time_t target_ts, uint32_t total_sec);

// Digit & Icon Rendering
GSize render_time_digits_size(uint32_t seconds, GSize max_size);
GSize render_time_digits_aligned_size(uint32_t seconds, GSize max_size, uint8_t hour_digits);
void render_time_digits(GContext *ctx, uint32_t seconds, GRect box, DigitFontStyle style, GColor color, bool real_light);
void render_time_digits_aligned(GContext *ctx, uint32_t seconds, GRect box, DigitFontStyle style, GColor color, bool real_light, uint8_t hour_digits);
GSize render_stopwatch_digits_size(uint64_t elapsed_ms, uint8_t frac_digits, GSize max_size, int fixed_hour_digits);
void render_stopwatch_digits(GContext *ctx, uint64_t elapsed_ms, uint8_t frac_digits, GRect box, DigitFontStyle style, GColor color, bool real_light, int fixed_hour_digits);
void render_stopwatch_icon(GContext *ctx, GRect box, GColor color, bool real_light);
void render_digits_set_custom_font(const uint8_t *glyph_data, size_t length);
void render_digits_set_custom_font_size(uint8_t size_percent);
bool render_digits_has_custom_font(void);
GSize render_select_text_size(const char *text, int height, DigitFontStyle style);
void render_select_text(GContext *ctx, const char *text, GRect box, int height, DigitFontStyle style, GColor color, bool real_light);
bool render_digits_custom_font_matches(const uint8_t *glyph_data, size_t length);
uint32_t render_digits_custom_font_hash(void);
void render_edit_pencil_icon(GContext *ctx, GPoint center, GColor color);
void render_edge_clock(GContext *ctx, GRect bounds, EdgeClockPos pos, ClockFormat format, DigitFontStyle style, uint8_t size_percent, uint8_t border_width, ClockAlign alignment, const RingMaskState *ring_mask, bool real_light, bool bold, ClockTone tone);

// Ring & Screen Rendering
int render_stopwatch_ring_count(uint32_t elapsed_sec);
void render_stopwatch_rings(GContext *ctx, GRect bounds, uint32_t elapsed_sec, const AppSettings *settings, StopwatchRingOrder ring_order, bool monochrome, StopwatchBorderStyle border_style, RingDitherStyle dither_style, uint8_t dither_percent, uint8_t border_width, RingMaskState *mask);
void render_segmented_timer_rings(GContext *ctx, GRect bounds, uint32_t remaining_sec, GColor mono_color, bool monochrome, const AppSettings *settings, RingOrder ring_order, RingDirection direction, StopwatchBorderStyle border_style, RingDitherStyle dither_style, uint8_t dither_percent, uint8_t border_width, bool force_full_ring, RingMaskState *mask);
void render_active_rings(GContext *ctx, GRect bounds, const ActiveTimer *active, int active_count, const AppSettings *settings, RingOrder order, RingSortMetric metric, RingDitherStyle dither_style, uint8_t dither_percent, uint8_t border_width, time_t now, uint32_t preview_sec, uint8_t preview_color_idx, bool has_preview, RingMaskState *mask);
void render_rings_prepare_mask(GRect bounds, const ActiveTimer *active, int active_count, const AppSettings *settings, RingOrder order, RingSortMetric metric, RingDitherStyle dither_style, uint8_t dither_percent, uint8_t border_width, time_t now, uint32_t preview_sec, uint8_t preview_color_idx, bool has_preview, RingMaskState *mask);
GColor render_rings_color_at_point(const RingMaskState *mask, GPoint point);
GRect render_rings_get_inner_bounds(GRect bounds, int active_count, bool has_preview);
