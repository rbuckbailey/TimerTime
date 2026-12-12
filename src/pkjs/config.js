module.exports = [
  {
    "type": "heading",
    "defaultValue": "TimerTime Settings"
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "Touch Controls"
      },
      {
        "type": "toggle",
        "messageKey": "KEY_TOUCH_PAUSE_TAP",
        "label": "Pause/Resume Timer by Tapping",
        "description": "On touch watches, tap a timer to feature it, then tap it again to pause or resume. Off by default.",
        "defaultValue": false
      },
      {
        "type": "toggle",
        "messageKey": "KEY_TOUCH_SINGLE_TAP_DISMISS",
        "label": "Dismiss Alarm with One Tap",
        "description": "By default, tapping the Dismiss area of the alarm requires a double-tap.",
        "defaultValue": false
      }
    ]
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "Display & Typography"
      },
      {
        "type": "select",
        "messageKey": "KEY_FONT_STYLE",
        "label": "Countdown Numeral Style",
        "defaultValue": "0",
        "options": [
          { "label": "Dot-Matrix (9-dot tall)", "value": "0" },
          { "label": "Segmented LCD", "value": "1" },
          { "label": "Imported TTF/OTF", "value": "2" }
        ]
      },
      {
        "type": "toggle",
        "messageKey": "KEY_LCD_REAL_LIGHT",
        "label": "Real Light LCD",
        "description": "Give lit segments, dots, and imported digits a bright halo with a pure-white core.",
        "defaultValue": false
      },
      {
        "type": "toggle",
        "messageKey": "KEY_CLOCK_BOLD",
        "label": "Bold Clock Digits",
        "description": "Thicken all clock digit styles for easier reading.",
        "defaultValue": true
      },
      {
        "type": "select",
        "messageKey": "KEY_CLOCK_TONE",
        "label": "Clock Tone",
        "description": "Choose a bright or dark clock. Segmented digits use a solid tone; other styles use a contrasting edge.",
        "defaultValue": "0",
        "options": [
          { "label": "Bright", "value": "0" },
          { "label": "Dark", "value": "1" }
        ]
      },
      {
        "type": "select",
        "messageKey": "KEY_PRIMARY_TINT",
        "label": "Primary Timer Tint",
        "description": "Tint the featured timer; secondary timers keep their configured palette colors.",
        "defaultValue": "0",
        "options": [
          { "label": "White", "value": "0" },
          { "label": "Red", "value": "1" },
          { "label": "Amber", "value": "2" },
          { "label": "Green", "value": "3" },
          { "label": "Cyan", "value": "4" }
        ]
      },
      {
        "type": "select",
        "messageKey": "KEY_CLOCK_POS",
        "label": "Edge Clock Position",
        "defaultValue": "0",
        "options": [
          { "label": "Top Edge (Breaks Rings)", "value": "0" },
          { "label": "Bottom Edge (Breaks Rings)", "value": "1" },
          { "label": "Off", "value": "2" }
        ]
      },
      {
        "type": "select",
        "messageKey": "KEY_CLOCK_FORMAT",
        "label": "Clock Time Format",
        "defaultValue": "0",
        "options": [
          { "label": "System preference", "value": "0" },
          { "label": "12-hour (h:mm)", "value": "1" },
          { "label": "24-hour (hh:mm)", "value": "2" }
        ]
      },
      {
        "type": "slider",
        "messageKey": "KEY_CLOCK_SIZE",
        "label": "Edge Clock Size (%)",
        "description": "100% fills the ring band with a small margin based on the configured ring border width.",
        "defaultValue": 100,
        "min": 50,
        "max": 100,
        "step": 5
      },
      {
        "type": "select",
        "messageKey": "KEY_CLOCK_ALIGN",
        "label": "Edge Clock Alignment",
        "defaultValue": "1",
        "options": [
          { "label": "Inner edge", "value": "0" },
          { "label": "Center", "value": "1" },
          { "label": "Outer edge", "value": "2" }
        ]
      }
    ]
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "Timer Ring Behavior"
      },
      {
        "type": "select",
        "messageKey": "KEY_RING_SORT_METRIC",
        "label": "Ring Sort Metric",
        "defaultValue": "0",
        "options": [
          { "label": "Percent Complete", "value": "0" },
          { "label": "Time Left", "value": "1" },
          { "label": "Full Length", "value": "2" }
        ]
      },
      {
        "type": "select",
        "messageKey": "KEY_RING_ORDER",
        "label": "Ring Order Direction",
        "description": "Sort the rings in ascending or descending order by the selected metric.",
        "defaultValue": "1",
        "options": [
          { "label": "Ascending", "value": "0" },
          { "label": "Descending", "value": "1" }
        ]
      },
      {
        "type": "select",
        "messageKey": "KEY_RING_DITHER",
        "label": "Unfilled Ring Dither",
        "defaultValue": "0",
        "options": [
          { "label": "Black + Timer Color", "value": "0" },
          { "label": "White + Timer Color", "value": "1" }
        ]
      },
      {
        "type": "slider",
        "messageKey": "KEY_RING_DITHER_PERCENT",
        "label": "Dither Timer Color (%)",
        "description": "Percentage of unfilled track pixels shown in the timer color; the rest use the selected black or white contrast.",
        "defaultValue": 50,
        "min": 0,
        "max": 100,
        "step": 1
      },
      {
        "type": "slider",
        "messageKey": "KEY_RING_BORDER_WIDTH",
        "label": "Ring Border Thickness (Pixels)",
        "description": "Thicker solid borders separate the timer-colored progress from the dimmed track.",
        "defaultValue": 3,
        "min": 1,
        "max": 5,
        "step": 1
      },
      {
        "type": "select",
        "messageKey": "KEY_RING_START",
        "label": "Ring Start Position",
        "defaultValue": "0",
        "options": [
          { "label": "Top (12 o'clock)", "value": "0" },
          { "label": "Right (3 o'clock)", "value": "1" },
          { "label": "Bottom (6 o'clock)", "value": "2" },
          { "label": "Left (9 o'clock)", "value": "3" }
        ]
      },
      {
        "type": "select",
        "messageKey": "KEY_RING_DIR",
        "label": "Countdown Direction",
        "defaultValue": "0",
        "options": [
          { "label": "Clockwise", "value": "0" },
          { "label": "Counter-Clockwise", "value": "1" }
        ]
      },
      {
        "type": "toggle",
        "messageKey": "KEY_TIMER_SEGMENTED",
        "label": "Segmented Timer Borders",
        "description": "Show the focused timer's remaining hours, minutes, and seconds on 60-segment border rings.",
        "defaultValue": false
      },
      {
        "type": "select",
        "messageKey": "KEY_TIMER_SEGMENTED_STYLE",
        "label": "Segmented Border Style",
        "description": "Choose how segmented timer rings display elapsed segments as time ticks down.",
        "defaultValue": "0",
        "options": [
          { "label": "Black -> Solid Color", "value": "0" },
          { "label": "Solid -> Black Dither", "value": "1" },
          { "label": "Solid -> White Dither", "value": "2" }
        ]
      },
      {
        "type": "select",
        "messageKey": "KEY_TIMER_SEGMENTED_DIR",
        "label": "Segmented Border Direction",
        "description": "Direction in which segmented timer rings lay out and tick down.",
        "defaultValue": "0",
        "options": [
          { "label": "Clockwise", "value": "0" },
          { "label": "Counter-Clockwise", "value": "1" }
        ]
      },
      {
        "type": "toggle",
        "messageKey": "KEY_TIMER_SEGMENTED_MONO",
        "label": "Monochrome Segmented Timer Borders",
        "description": "Use only the timer's color for all segmented rings instead of palette colors.",
        "defaultValue": false
      }
    ]
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "Stopwatch"
      },
      {
        "type": "toggle",
        "messageKey": "KEY_STOPWATCH_ENABLED",
        "label": "Enable Stopwatch",
        "description": "Show the stopwatch option on the timer selection wheel.",
        "defaultValue": true
      },
      {
        "type": "toggle",
        "messageKey": "KEY_STOPWATCH_MS",
        "label": "Millisecond Sensitivity",
        "description": "Display hundredths while running and full milliseconds when paused or lapped.",
        "defaultValue": false
      },
      {
        "type": "select",
        "messageKey": "KEY_STOPWATCH_RING_ORDER",
        "label": "Stopwatch Ring Order",
        "description": "Choose whether seconds appear on the outer ring or inner ring.",
        "defaultValue": "0",
        "options": [
          { "label": "Seconds Outer (Sec / Min / Hr)", "value": "0" },
          { "label": "Seconds Inner (Hr / Min / Sec)", "value": "1" }
        ]
      },
      {
        "type": "toggle",
        "messageKey": "KEY_STOPWATCH_MONO_BORDER",
        "label": "Monochrome Stopwatch Borders",
        "description": "Use only the first configured palette color for all stopwatch rings.",
        "defaultValue": false
      },
      {
        "type": "select",
        "messageKey": "KEY_STOPWATCH_BORDER_STYLE",
        "label": "Stopwatch Border Style",
        "description": "Choose whether segments start black and fill solid, or start solid and fill with black or white dither.",
        "defaultValue": "0",
        "options": [
          { "label": "Black -> Solid Color", "value": "0" },
          { "label": "Solid -> Black Dither", "value": "1" },
          { "label": "Solid -> White Dither", "value": "2" }
        ]
      }
    ]
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "Alerts & Timeline"
      },
      {
        "type": "select",
        "messageKey": "KEY_ALARM_CONTROLS",
        "label": "Alarm Controls",
        "description": "Choose how buttons, taps, and swipes map to Snooze, Repeat, and Dismiss on alarms (and Edit/Cancel on running timers). Back always dismisses.",
        "defaultValue": "0",
        "options": [
          { "label": "Pebble OS (Up: Snooze, Sel: Repeat, Down: Dismiss)", "value": "0" },
          { "label": "Swipe Up Dismiss (Up: Dismiss, Sel: Repeat, Down: Snooze)", "value": "1" },
          { "label": "Classic (Up: Repeat, Sel: Dismiss, Down: Snooze)", "value": "2" }
        ]
      },
      {
        "type": "select",
        "messageKey": "KEY_ALARM_VIBRATION",
        "label": "Alarm Vibration Pattern",
        "description": "Repeats the selected built-in pattern until the alarm is handled.",
        "defaultValue": "2",
        "options": [
          { "label": "Short Pulse", "value": "0" },
          { "label": "Long Pulse", "value": "1" },
          { "label": "Double Pulse", "value": "2" }
        ]
      },
      {
        "type": "toggle",
        "messageKey": "KEY_ALARM_FLASH",
        "label": "Flash Timer Ring",
        "description": "Flash the expired timer's ring white with each alarm vibration.",
        "defaultValue": true
      },
      {
        "type": "slider",
        "messageKey": "KEY_SNOOZE_MINUTES",
        "label": "Snooze Duration (Minutes)",
        "description": "Automatic snoozing deducts the 15-second response window from this duration.",
        "defaultValue": 1,
        "min": 1,
        "max": 15,
        "step": 1
      },
      {
        "type": "slider",
        "messageKey": "KEY_PIN_THRESHOLD",
        "label": "Timeline Pin Threshold (Minutes)",
        "description": "Timers longer than this duration push a Pebble Timeline pin (0 to disable).",
        "defaultValue": 30,
        "min": 0,
        "max": 120,
        "step": 5
      },
      {
        "type": "slider",
        "messageKey": "KEY_SELECT_TIMEOUT",
        "label": "Select Screen Timeout (Seconds)",
        "description": "Return to the watchface after inactivity on the select screen when nothing is running (0 to disable).",
        "defaultValue": 30,
        "min": 0,
        "max": 120,
        "step": 5
      }
    ]
  },
  {
    "type": "input",
    "messageKey": "KEY_CUSTOM_FONT_DATA",
    "label": "Imported digit font data",
    "defaultValue": "",
    "attributes": {
      "type": "hidden"
    }
  },
  {
    "type": "input",
    "messageKey": "KEY_MANAGER_DATA",
    "label": "Timer and palette data",
    "defaultValue": "",
    "attributes": {
      "type": "hidden"
    }
  },
  {
    "type": "submit",
    "defaultValue": "Save Settings"
  }
];
