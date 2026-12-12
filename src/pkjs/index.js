var Clay = require('pebble-clay');
var clayConfig = require('./config');
var configurePage = require('./config-editor');
var clay = new Clay(clayConfig, configurePage, { autoHandleEvents: false });

var TIMELINE_API_URL = 'https://timeline-api.rebble.io/v1/user/pins/';
var openingConfiguration = false;
var managerSnapshotReady = false;
var watchCustomFontHash = null;
var configurationFallback;

Pebble.addEventListener('showConfiguration', function() {
  openingConfiguration = true;
  managerSnapshotReady = false;
  watchCustomFontHash = null;
  configurationFallback = setTimeout(function() {
    markManagerDataUnavailable();
    openConfiguration();
  }, 2000);
  Pebble.sendAppMessage({ KEY_REQUEST_MANAGER: 1 }, function() {
    console.log('Requested saved timer and palette data');
  }, function(error) {
    console.error('Could not request saved timer and palette data: ' + JSON.stringify(error));
    markManagerDataUnavailable();
    openConfiguration();
  });
});

function openConfiguration() {
  if (!openingConfiguration) return;
  openingConfiguration = false;
  if (configurationFallback) clearTimeout(configurationFallback);
  Pebble.openURL(clay.generateUrl());
}

function getSettingValue(settings, key, defaultValue) {
  var setting = settings[key];
  if (setting && typeof setting === 'object' &&
      Object.prototype.hasOwnProperty.call(setting, 'value')) {
    setting = setting.value;
  }
  return setting === undefined || setting === null ? defaultValue : setting;
}

function getIntegerSetting(settings, key, defaultValue) {
  var value = parseInt(getSettingValue(settings, key, defaultValue), 10);
  if (isNaN(value)) {
    console.error('Invalid configuration value for ' + key);
    return defaultValue;
  }
  return value;
}

function getBooleanSetting(settings, key, defaultValue) {
  var value = getSettingValue(settings, key, defaultValue);
  if (value === true || value === 1 || value === '1' || value === 'true') return 1;
  if (value === false || value === 0 || value === '0' || value === 'false') return 0;
  console.error('Invalid configuration value for ' + key);
  return defaultValue ? 1 : 0;
}

function buildCustomFontChunks(settings) {
  var encoded = getSettingValue(settings, 'KEY_CUSTOM_FONT_DATA', '');
  if (!encoded) return { chunks: [], hash: 0, sizePercent: 100 };

  var fontData;
  try {
    fontData = JSON.parse(encoded);
  } catch (error) {
    console.error('Invalid imported font data: ' + error);
    return { chunks: [], hash: null, sizePercent: 100 };
  }
  var sizePercent = parseInt(fontData && fontData.sizePercent, 10);
  if (isNaN(sizePercent)) sizePercent = 100;
  if (sizePercent < 80 || sizePercent > 120) {
    console.error('Invalid imported font size adjustment');
    sizePercent = 100;
  }
  if (fontData && !fontData.data) {
    return { chunks: [], hash: 0, sizePercent: sizePercent };
  }
  if (!fontData || fontData.version !== 1 || fontData.width !== 32 ||
      fontData.height !== 48 || typeof fontData.data !== 'string') {
    console.error('Unsupported imported font data');
    return { chunks: [], hash: null, sizePercent: sizePercent };
  }

  var bytes = decodeBase64(fontData.data);
  if (!bytes || bytes.length !== 2112) {
    console.error('Imported font has an invalid bitmap size');
    return { chunks: [], hash: null, sizePercent: sizePercent };
  }

  var hash = 2166136261;
  for (var byteIndex = 0; byteIndex < bytes.length; byteIndex++) {
    hash = Math.imul(hash ^ bytes[byteIndex], 16777619);
  }
  hash = hash >>> 0;
  if (hash === 0) hash = 1;

  var chunkSize = 220;
  var chunkCount = Math.ceil(bytes.length / chunkSize);
  var chunks = [];
  for (var index = 0; index < chunkCount; index++) {
    var start = index * chunkSize;
    var chunk = [index, chunkCount];
    for (var offset = start; offset < Math.min(start + chunkSize, bytes.length); offset++) {
      chunk.push(bytes[offset]);
    }
    chunks.push(chunk);
  }
  return { chunks: chunks, hash: hash, sizePercent: sizePercent };
}

function decodeBase64(encoded) {
  if (!/^[A-Za-z0-9+/]+={0,2}$/.test(encoded)) return null;
  var alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  var bytes = [];
  var buffer = 0;
  var bits = 0;
  for (var i = 0; i < encoded.length; i++) {
    var character = encoded.charAt(i);
    if (character === '=') break;
    var value = alphabet.indexOf(character);
    if (value < 0) return null;
    buffer = (buffer << 6) | value;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      bytes.push((buffer >> bits) & 255);
      buffer &= (1 << bits) - 1;
    }
  }
  return bytes;
}

function sendCustomFontChunks(chunks, index, callback) {
  if (index >= chunks.length) {
    callback();
    return;
  }
  Pebble.sendAppMessage({ KEY_CUSTOM_FONT_CHUNK: chunks[index] }, function() {
    sendCustomFontChunks(chunks, index + 1, callback);
  }, function(error) {
    console.error('Failed to send imported font data: ' + JSON.stringify(error));
    callback();
  });
}

function buildManagerMessage(settings) {
  var managerData = getSettingValue(settings, 'KEY_MANAGER_DATA', '');
  var manager;
  try {
    manager = JSON.parse(managerData);
  } catch (error) {
    console.error('Invalid timer and palette settings: ' + error);
    return null;
  }
  if (!manager || !Array.isArray(manager.timers) || !Array.isArray(manager.palette) ||
      manager.palette.length < 1 || manager.palette.length > 64 ||
      manager.timers.length > 12) {
    console.error('Invalid timer and palette settings');
    return null;
  }

  var colors = [];
  var order = [];
  var usedIds = {};
  for (var i = 0; i < 64; i++) colors.push(0xc0);
  for (var j = 0; j < manager.palette.length; j++) {
    var entry = manager.palette[j];
    if (!entry || !isInteger(entry.id) || entry.id < 0 || entry.id >= 64 ||
        usedIds[entry.id]) {
      console.error('Invalid or duplicate palette color ID');
      return null;
    }
    var packed = hexToPacked(entry.hex);
    if (packed < 0) {
      console.error('Invalid palette color: ' + entry.hex);
      return null;
    }
    usedIds[entry.id] = true;
    colors[entry.id] = packed;
    order.push(entry.id);
  }

  var presets = [manager.timers.length];
  for (var k = 0; k < manager.timers.length; k++) {
    var timer = manager.timers[k];
    if (!timer || !isInteger(timer.seconds) || timer.seconds <= 0 ||
        timer.seconds > 4294967295 || !usedIds[timer.color]) {
      console.error('Invalid saved timer preset');
      return null;
    }
    presets.push((timer.seconds >>> 24) & 255);
    presets.push((timer.seconds >>> 16) & 255);
    presets.push((timer.seconds >>> 8) & 255);
    presets.push(timer.seconds & 255);
    presets.push(timer.color);
  }

  return {
    KEY_PALETTE_COLORS: colors,
    KEY_PALETTE_ORDER: order,
    KEY_PALETTE_COUNT: order.length,
    KEY_PRESET_DATA: presets
  };
}

Pebble.addEventListener('webviewclosed', function(e) {
  if (!e || !e.response) return;
  var settings = clay.getSettings(e.response, false);
  var customFont = buildCustomFontChunks(settings);
  var customFontChunks = customFont.chunks;
  if (customFont.hash !== null && watchCustomFontHash !== null &&
      customFont.hash === watchCustomFontHash) {
    customFontChunks = [];
  }
  var dict = {
    KEY_FONT_STYLE: getIntegerSetting(settings, 'KEY_FONT_STYLE', 0),
    KEY_RING_ORDER: getIntegerSetting(settings, 'KEY_RING_ORDER', 1),
    KEY_RING_SORT_METRIC: getIntegerSetting(settings, 'KEY_RING_SORT_METRIC', 0),
    KEY_RING_DITHER: getIntegerSetting(settings, 'KEY_RING_DITHER', 0),
    KEY_RING_DITHER_PERCENT: getIntegerSetting(settings, 'KEY_RING_DITHER_PERCENT', 50),
    KEY_RING_BORDER_WIDTH: getIntegerSetting(settings, 'KEY_RING_BORDER_WIDTH', 3),
    KEY_RING_START: getIntegerSetting(settings, 'KEY_RING_START', 0),
    KEY_RING_DIR: getIntegerSetting(settings, 'KEY_RING_DIR', 0),
    KEY_CLOCK_POS: getIntegerSetting(settings, 'KEY_CLOCK_POS', 0),
    KEY_CLOCK_FORMAT: getIntegerSetting(settings, 'KEY_CLOCK_FORMAT', 0),
    KEY_CLOCK_SIZE: getIntegerSetting(settings, 'KEY_CLOCK_SIZE', 100),
    KEY_CLOCK_ALIGN: getIntegerSetting(settings, 'KEY_CLOCK_ALIGN', 1),
    KEY_PIN_THRESHOLD: getIntegerSetting(settings, 'KEY_PIN_THRESHOLD', 30),
    KEY_ALARM_VIBRATION: getIntegerSetting(settings, 'KEY_ALARM_VIBRATION', 2),
    KEY_ALARM_CONTROLS: getIntegerSetting(settings, 'KEY_ALARM_CONTROLS', 0),
    KEY_SNOOZE_MINUTES: getIntegerSetting(settings, 'KEY_SNOOZE_MINUTES', 1),
    KEY_ALARM_FLASH: getBooleanSetting(settings, 'KEY_ALARM_FLASH', true),
    KEY_LCD_REAL_LIGHT: getBooleanSetting(settings, 'KEY_LCD_REAL_LIGHT', false),
    KEY_CLOCK_BOLD: getBooleanSetting(settings, 'KEY_CLOCK_BOLD', true),
    KEY_CLOCK_TONE: getIntegerSetting(settings, 'KEY_CLOCK_TONE', 0),
    KEY_IMPORTED_FONT_SIZE: customFont.sizePercent,
    KEY_PRIMARY_TINT: getIntegerSetting(settings, 'KEY_PRIMARY_TINT', 0),
    KEY_TOUCH_PAUSE_TAP: getBooleanSetting(settings, 'KEY_TOUCH_PAUSE_TAP', false),
    KEY_TOUCH_SINGLE_TAP_DISMISS: getBooleanSetting(
      settings, 'KEY_TOUCH_SINGLE_TAP_DISMISS', false),
    KEY_STOPWATCH_ENABLED: getBooleanSetting(settings, 'KEY_STOPWATCH_ENABLED', true),
    KEY_STOPWATCH_MS: getBooleanSetting(settings, 'KEY_STOPWATCH_MS', false),
    KEY_STOPWATCH_RING_ORDER: getIntegerSetting(settings, 'KEY_STOPWATCH_RING_ORDER', 0),
    KEY_STOPWATCH_MONO_BORDER: getBooleanSetting(
      settings, 'KEY_STOPWATCH_MONO_BORDER', false),
    KEY_STOPWATCH_BORDER_STYLE: getIntegerSetting(
      settings, 'KEY_STOPWATCH_BORDER_STYLE', 0),
    KEY_SELECT_TIMEOUT: getIntegerSetting(settings, 'KEY_SELECT_TIMEOUT', 30),
    KEY_TIMER_SEGMENTED: getBooleanSetting(settings, 'KEY_TIMER_SEGMENTED', false),
    KEY_TIMER_SEGMENTED_STYLE: getIntegerSetting(
      settings, 'KEY_TIMER_SEGMENTED_STYLE', 0),
    KEY_TIMER_SEGMENTED_DIR: getIntegerSetting(
      settings, 'KEY_TIMER_SEGMENTED_DIR', 0),
    KEY_TIMER_SEGMENTED_MONO: getBooleanSetting(
      settings, 'KEY_TIMER_SEGMENTED_MONO', false)
  };
  var managerDict = null;

  if (managerSnapshotReady) {
    managerDict = buildManagerMessage(settings);
  } else {
    console.error('Timer and palette changes were not saved because watch data could not be synced');
  }

  sendCustomFontChunks(customFontChunks, 0, function() {
    Pebble.sendAppMessage(dict, function() {
      console.log('Saved app settings');
      if (!managerDict) return;
      Pebble.sendAppMessage(managerDict, function() {
        console.log('Saved timer and palette settings');
      }, function(error) {
        console.error('Failed to send timer and palette settings: ' + JSON.stringify(error));
      });
    }, function(error) {
      console.error('Failed to send app settings to the watch: ' + JSON.stringify(error));
    });
  });
});

Pebble.addEventListener('appmessage', function(e) {
  var payload = e.payload;
  if (!payload) return;

  if (payload.KEY_PALETTE_COLORS && payload.KEY_PALETTE_ORDER &&
      payload.KEY_PRESET_DATA) {
    if (syncManagerData(payload) && openingConfiguration) {
      managerSnapshotReady = true;
      watchCustomFontHash = typeof payload.KEY_CUSTOM_FONT_HASH === 'number'
        ? payload.KEY_CUSTOM_FONT_HASH >>> 0
        : null;
      openConfiguration();
    }
  }

  if (!payload.KEY_PIN_ACTION) return;

  var action = payload.KEY_PIN_ACTION;
  var pinId = 'timertime-' + payload.KEY_PIN_ID;

  Pebble.getTimelineToken(function(token) {
    var xhr = new XMLHttpRequest();
    if (action === 2) {
      xhr.open('DELETE', TIMELINE_API_URL + pinId);
      xhr.setRequestHeader('X-User-Token', token);
      xhr.send();
    } else if (action === 1) {
      var targetDate = new Date(payload.KEY_PIN_TIMESTAMP * 1000).toISOString();
      var pin = {
        id: pinId,
        time: targetDate,
        layout: {
          type: 'genericPin',
          title: payload.KEY_PIN_TITLE || 'TimerTime Alert',
          tinyIcon: 'system://images/ALARM_CLOCK'
        }
      };
      xhr.open('PUT', TIMELINE_API_URL + pinId);
      xhr.setRequestHeader('Content-Type', 'application/json');
      xhr.setRequestHeader('X-User-Token', token);
      xhr.send(JSON.stringify(pin));
    }
  }, function(err) {
    console.error('Timeline token error: ' + err);
  });
});

function toByteArray(value) {
  if (Array.isArray(value)) return value;
  if (typeof ArrayBuffer !== 'undefined' && value instanceof ArrayBuffer) {
    return Array.prototype.slice.call(new Uint8Array(value));
  }
  if (value && value.buffer && typeof ArrayBuffer !== 'undefined') {
    return Array.prototype.slice.call(new Uint8Array(value.buffer, value.byteOffset || 0, value.byteLength));
  }
  return [];
}

function syncManagerData(payload) {
  var state = defaultManagerData();
  try {
    var stored = JSON.parse(localStorage.getItem('clay-settings') || '{}');
    var managerData = stored.KEY_MANAGER_DATA;
    if (managerData && typeof managerData === 'object' && managerData.value !== undefined) {
      managerData = managerData.value;
    }
    var previous = JSON.parse(managerData || '{}');
    if (Array.isArray(previous.timers) && Array.isArray(previous.palette)) state = previous;
  } catch (error) {
    console.error('Could not read saved timer and palette settings: ' + error);
  }

  var presetBytes = toByteArray(payload.KEY_PRESET_DATA);
  if (presetBytes.length > 0) {
    var count = presetBytes[0];
    if (count <= 12 && presetBytes.length === 1 + count * 5) {
      state.timers = [];
      for (var i = 0; i < count; i++) {
        var offset = 1 + i * 5;
        var seconds = (presetBytes[offset] * 16777216) +
          (presetBytes[offset + 1] * 65536) +
          (presetBytes[offset + 2] * 256) +
          presetBytes[offset + 3];
        state.timers.push({ seconds: seconds, color: presetBytes[offset + 4] });
      }
    } else {
      console.error('Received invalid saved timer data from the watch');
      return false;
    }
  } else {
    console.error('Received empty saved timer data from the watch');
    return false;
  }

  var colorBytes = toByteArray(payload.KEY_PALETTE_COLORS);
  var order = toByteArray(payload.KEY_PALETTE_ORDER);
  if (colorBytes.length === 64 && order.length > 0 && order.length <= 64 &&
      Number(payload.KEY_PALETTE_COUNT) === order.length) {
    var oldById = {};
    var seenIds = {};
    state.palette.forEach(function(entry) { oldById[entry.id] = entry; });
    state.palette = [];
    for (var j = 0; j < order.length; j++) {
      var id = order[j];
      if (id >= 64 || seenIds[id]) {
        console.error('Received invalid palette ID from the watch');
        return false;
      }
      seenIds[id] = true;
      var hex = argbToHex(colorBytes[id]);
      var old = oldById[id];
      var name = 'Custom color';
      if (old && hexToPacked(old.hex) === colorBytes[id]) {
        hex = old.hex;
        name = old.name || name;
      }
      state.palette.push({ id: id, name: name, hex: hex });
    }
  } else {
    console.error('Received invalid palette data from the watch');
    return false;
  }

  for (var k = 0; k < state.timers.length; k++) {
    var timer = state.timers[k];
    if (!isInteger(timer.seconds) || timer.seconds <= 0 || timer.seconds > 4294967295 ||
        !seenIds[timer.color]) {
      console.error('Received invalid timer preset from the watch');
      return false;
    }
  }

  delete state.managerSyncUnavailable;
  clay.setSettings({ KEY_MANAGER_DATA: JSON.stringify(state) });
  return true;
}

function markManagerDataUnavailable() {
  var state = defaultManagerData();
  try {
    var stored = JSON.parse(localStorage.getItem('clay-settings') || '{}');
    var managerData = stored.KEY_MANAGER_DATA;
    if (managerData && typeof managerData === 'object' && managerData.value !== undefined) {
      managerData = managerData.value;
    }
    var previous = JSON.parse(managerData || '{}');
    if (Array.isArray(previous.timers) && Array.isArray(previous.palette)) state = previous;
  } catch (error) {
    console.error('Could not read saved timer and palette settings: ' + error);
  }
  state.managerSyncUnavailable = true;
  clay.setSettings({ KEY_MANAGER_DATA: JSON.stringify(state) });
}

function defaultManagerData() {
  return {
    timers: [
      { seconds: 60, color: 0 },
      { seconds: 180, color: 1 },
      { seconds: 300, color: 2 },
      { seconds: 600, color: 4 }
    ],
    palette: [
      { id: 0, name: 'Goldenrod', hex: '#FFAA00' },
      { id: 1, name: 'Pickle', hex: '#658828' },
      { id: 2, name: 'Teal', hex: '#005555' },
      { id: 4, name: 'Burgundy', hex: '#AA5555' },
      { id: 5, name: 'Avocado', hex: '#AAAA55' },
      { id: 6, name: 'Tangerine', hex: '#FF5500' },
      { id: 7, name: 'Cobalt', hex: '#5555FF' }
    ]
  };
}

function hexToPacked(hex) {
  var match = /^#?([0-9a-f]{6})$/i.exec(hex || '');
  if (!match) return -1;
  var red = parseInt(match[1].substring(0, 2), 16) >> 6;
  var green = parseInt(match[1].substring(2, 4), 16) >> 6;
  var blue = parseInt(match[1].substring(4, 6), 16) >> 6;
  return 0xc0 | (red << 4) | (green << 2) | blue;
}

function isInteger(value) {
  return typeof value === 'number' && isFinite(value) && Math.floor(value) === value;
}

function argbToHex(argb) {
  var levels = ['00', '55', 'AA', 'FF'];
  return '#' + levels[(argb >> 4) & 3] + levels[(argb >> 2) & 3] + levels[argb & 3];
}
