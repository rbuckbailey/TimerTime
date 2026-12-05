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
        "defaultValue": "Display & Typography"
      },
      {
        "type": "select",
        "messageKey": "KEY_FONT_STYLE",
        "label": "Countdown Numeral Style",
        "defaultValue": "0",
        "options": [
          { "label": "Dot-Matrix (9-dot tall)", "value": "0" },
          { "label": "Segmented LCD", "value": "1" }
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
        "messageKey": "KEY_RING_ORDER",
        "label": "Timer Ring Order",
        "defaultValue": "1",
        "options": [
          { "label": "Ascending (lowest remaining on edge)", "value": "0" },
          { "label": "Descending (highest remaining on edge)", "value": "1" }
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
      }
    ]
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "Timer Alerts"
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
        "type": "slider",
        "messageKey": "KEY_SNOOZE_MINUTES",
        "label": "Snooze Duration (Minutes)",
        "description": "Automatic snoozing deducts the 15-second response window from this duration.",
        "defaultValue": 1,
        "min": 1,
        "max": 15,
        "step": 1
      }
    ]
  },
  {
    "type": "section",
    "items": [
      {
        "type": "slider",
        "messageKey": "KEY_PIN_THRESHOLD",
        "label": "Timeline Pin Threshold (Minutes)",
        "description": "Timers longer than this duration push a Pebble Timeline pin (0 to disable).",
        "defaultValue": 30,
        "min": 0,
        "max": 120,
        "step": 5
      }
    ]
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
