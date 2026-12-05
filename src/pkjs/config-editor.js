module.exports = function configurePage() {
  var clay = this;

  clay.on(clay.EVENTS.AFTER_BUILD, function() {
    var managerItem = clay.getItemByMessageKey('KEY_MANAGER_DATA');
    var form = document.getElementById('main-form');
    if (!managerItem || !form) return;

    managerItem.hide();

    var defaults = {
      timers: [
        { seconds: 60, color: 0 },
        { seconds: 180, color: 1 },
        { seconds: 300, color: 2 },
        { seconds: 600, color: 3 }
      ],
      palette: [
        { id: 0, name: 'Goldenrod', hex: '#FFAA00' },
        { id: 1, name: 'Pickle', hex: '#658828' },
        { id: 2, name: 'Teal', hex: '#005555' },
        { id: 3, name: 'Burnt Orange', hex: '#AA5500' },
        { id: 4, name: 'Burgundy', hex: '#AA5555' },
        { id: 5, name: 'Avocado', hex: '#AAAA55' },
        { id: 6, name: 'Tangerine', hex: '#FF5500' },
        { id: 7, name: 'Cobalt', hex: '#5555FF' }
      ]
    };
    var state;

    var savedState = managerItem.get();
    if (savedState) {
      try {
        state = JSON.parse(savedState);
      } catch (error) {
        console.error('Invalid saved timer and palette data: ' + error);
      }
    }

    if (!state || !Array.isArray(state.timers) || !Array.isArray(state.palette)) {
      state = defaults;
    }

    state.palette = state.palette.filter(function(entry, index, entries) {
      return entry && entry.id >= 0 && entry.id < 64 &&
        entries.map(function(candidate) { return candidate.id; }).indexOf(entry.id) === index &&
        /^#?[0-9a-f]{6}$/i.test(entry.hex || '');
    }).slice(0, 64);
    if (state.palette.length === 0) state.palette = defaults.palette.slice();

    state.timers = state.timers.filter(function(timer) {
      return timer && timer.seconds > 0 && timer.seconds <= 4294967295 &&
        state.palette.some(function(entry) { return entry.id === timer.color; });
    }).slice(0, 12);

    var manager = document.createElement('section');
    manager.className = 'timertime-manager';
    var style = document.createElement('style');
    style.textContent =
      '.timertime-manager{font-family:inherit;margin:18px 0}' +
      '.timertime-manager h2{margin:18px 0 8px}' +
      '.timertime-manager .tt-row{border:1px solid #ccc;border-radius:4px;padding:10px;margin:8px 0}' +
      '.timertime-manager label{display:block;font-size:13px;margin:6px 0}' +
      '.timertime-manager input,.timertime-manager select{box-sizing:border-box;max-width:100%;padding:7px}' +
      '.timertime-manager .tt-duration{display:flex;gap:6px}' +
      '.timertime-manager .tt-duration label{flex:1}' +
      '.timertime-manager .tt-buttons{display:flex;gap:6px;margin-top:8px}' +
      '.timertime-manager button{padding:7px 10px}' +
      '.timertime-manager .tt-note{font-size:12px;color:#666}' +
      '.timertime-manager.tt-unavailable{opacity:.55;pointer-events:none}' +
      '.timertime-manager .tt-warning{color:#a00;font-weight:bold}';
    document.head.appendChild(style);

    var timerSection = document.createElement('div');
    var paletteSection = document.createElement('div');
    var timerList = document.createElement('div');
    var paletteList = document.createElement('div');

    function button(label, handler) {
      var element = document.createElement('button');
      element.type = 'button';
      element.textContent = label;
      element.addEventListener('click', handler);
      return element;
    }

    function label(text, input) {
      var element = document.createElement('label');
      element.appendChild(document.createTextNode(text));
      if (input) element.appendChild(input);
      return element;
    }

    function colorOptions(select, selectedHex) {
      var channels = ['00', '55', 'AA', 'FF'];
      for (var red = 0; red < 4; red++) {
        for (var green = 0; green < 4; green++) {
          for (var blue = 0; blue < 4; blue++) {
            var hex = '#' + channels[red] + channels[green] + channels[blue];
            var option = document.createElement('option');
            option.value = hex;
            option.textContent = hex;
            if (hex.toLowerCase() === selectedHex.toLowerCase()) option.selected = true;
            select.appendChild(option);
          }
        }
      }
    }

    function quantizedHex(hex) {
      var channels = ['00', '55', 'AA', 'FF'];
      var raw = hex.replace('#', '');
      return '#' +
        channels[parseInt(raw.substring(0, 2), 16) >> 6] +
        channels[parseInt(raw.substring(2, 4), 16) >> 6] +
        channels[parseInt(raw.substring(4, 6), 16) >> 6];
    }

    function updateStoredState() {
      managerItem.set(JSON.stringify(state));
    }

    function renderTimers() {
      while (timerList.firstChild) timerList.removeChild(timerList.firstChild);
      state.timers.forEach(function(timer, index) {
        var row = document.createElement('div');
        row.className = 'tt-row';
        var hours = Math.floor(timer.seconds / 3600);
        var minutes = Math.floor((timer.seconds % 3600) / 60);
        var seconds = timer.seconds % 60;
        var duration = document.createElement('div');
        duration.className = 'tt-duration';

        [
          { title: 'Hours', value: hours, factor: 3600 },
          { title: 'Minutes', value: minutes, factor: 60 },
          { title: 'Seconds', value: seconds, factor: 1 }
        ].forEach(function(part) {
          var input = document.createElement('input');
          input.type = 'number';
          input.min = '0';
          input.max = part.factor === 3600 ? '1193046' : '59';
          input.step = '1';
          input.value = part.value;
          input.addEventListener('change', function() {
            var value = parseInt(input.value, 10);
            if (isNaN(value) || value < 0) value = 0;
            if (part.factor !== 3600 && value > 59) value = 59;
            var updated = timer.seconds - part.value * part.factor + value * part.factor;
            if (updated > 0 && updated <= 4294967295) {
              timer.seconds = updated;
              part.value = value;
              updateStoredState();
            } else {
              input.value = part.value;
            }
          });
          duration.appendChild(label(part.title, input));
        });
        row.appendChild(duration);

        var color = document.createElement('select');
        state.palette.forEach(function(entry) {
          var option = document.createElement('option');
          option.value = entry.id;
          option.textContent = entry.name || entry.hex;
          if (entry.id === timer.color) option.selected = true;
          color.appendChild(option);
        });
        color.addEventListener('change', function() {
          timer.color = parseInt(color.value, 10);
          updateStoredState();
        });
        row.appendChild(label('Color', color));
        row.appendChild(button('Delete timer', function() {
          state.timers.splice(index, 1);
          updateStoredState();
          renderTimers();
        }));
        timerList.appendChild(row);
      });
    }

    function renderPalette() {
      while (paletteList.firstChild) paletteList.removeChild(paletteList.firstChild);
      state.palette.forEach(function(entry, index) {
        var row = document.createElement('div');
        row.className = 'tt-row';

        var name = document.createElement('input');
        name.type = 'text';
        name.maxLength = 24;
        name.value = entry.name || '';
        name.addEventListener('change', function() {
          entry.name = name.value.trim() || entry.hex;
          updateStoredState();
        });
        row.appendChild(label('Name', name));

        var select = document.createElement('select');
        var effective = quantizedHex(entry.hex);
        colorOptions(select, effective);
        select.addEventListener('change', function() {
          entry.hex = select.value;
          hex.value = entry.hex;
          picker.value = entry.hex;
          updateStoredState();
        });
        row.appendChild(label('Supported Pebble color', select));

        var picker = document.createElement('input');
        picker.type = 'color';
        picker.value = effective;
        picker.addEventListener('change', function() {
          entry.hex = picker.value;
          hex.value = entry.hex;
          select.value = quantizedHex(entry.hex);
          updateStoredState();
        });
        row.appendChild(label('Color swatch', picker));

        var hex = document.createElement('input');
        hex.type = 'text';
        hex.maxLength = 7;
        hex.value = entry.hex;
        hex.addEventListener('change', function() {
          if (!/^#?[0-9a-f]{6}$/i.test(hex.value)) {
            hex.value = entry.hex;
            return;
          }
          entry.hex = hex.value.charAt(0) === '#' ? hex.value : '#' + hex.value;
          select.value = quantizedHex(entry.hex);
          picker.value = select.value;
          updateStoredState();
        });
        row.appendChild(label('Hex color', hex));

        var controls = document.createElement('div');
        controls.className = 'tt-buttons';
        var moveUp = button('Up', function() {
          if (index === 0) return;
          state.palette.splice(index, 1);
          state.palette.splice(index - 1, 0, entry);
          updateStoredState();
          renderPalette();
        });
        moveUp.disabled = index === 0;
        controls.appendChild(moveUp);
        var moveDown = button('Down', function() {
          if (index === state.palette.length - 1) return;
          state.palette.splice(index, 1);
          state.palette.splice(index + 1, 0, entry);
          updateStoredState();
          renderPalette();
        });
        moveDown.disabled = index === state.palette.length - 1;
        controls.appendChild(moveDown);
        var deleteColor = button('Delete color', function() {
          if (state.palette.length <= 1) return;
          var replacement = state.palette[index === 0 ? 1 : 0].id;
          state.palette.splice(index, 1);
          state.timers.forEach(function(timer) {
            if (timer.color === entry.id) timer.color = replacement;
          });
          updateStoredState();
          renderPalette();
          renderTimers();
        });
        deleteColor.disabled = state.palette.length <= 1;
        controls.appendChild(deleteColor);
        row.appendChild(controls);
        paletteList.appendChild(row);
      });
    }

    var timerHeading = document.createElement('h2');
    timerHeading.textContent = 'Saved Timer Presets';
    timerSection.appendChild(timerHeading);
    timerSection.appendChild(timerList);
    var addTimer = button('Add timer', function() {
      if (state.timers.length >= 12) return;
      state.timers.push({ seconds: 300, color: state.palette[0].id });
      updateStoredState();
      renderTimers();
      addTimer.disabled = state.timers.length >= 12;
    });
    addTimer.disabled = state.timers.length >= 12;
    timerSection.appendChild(addTimer);

    var paletteHeading = document.createElement('h2');
    paletteHeading.textContent = 'Color Palette';
    paletteSection.appendChild(paletteHeading);
    var note = document.createElement('p');
    note.className = 'tt-note';
    note.textContent = 'Pebble displays 64 colors (2 bits per channel). Custom hex values are quantized down to supported channel levels.';
    paletteSection.appendChild(note);
    paletteSection.appendChild(paletteList);
    var addColor = button('Add color', function() {
      if (state.palette.length >= 64) return;
      var used = {};
      state.palette.forEach(function(entry) { used[entry.id] = true; });
      var id = 0;
      while (used[id]) id++;
      state.palette.push({ id: id, name: 'Custom color', hex: '#555555' });
      updateStoredState();
      renderPalette();
      renderTimers();
      addColor.disabled = state.palette.length >= 64;
    });
    addColor.disabled = state.palette.length >= 64;
    paletteSection.appendChild(addColor);
    paletteSection.appendChild(button('Restore default palette', function() {
      var valid = {};
      defaults.palette.forEach(function(entry) { valid[entry.id] = true; });
      state.palette = defaults.palette.map(function(entry) {
        return { id: entry.id, name: entry.name, hex: entry.hex };
      });
      state.timers.forEach(function(timer) {
        if (!valid[timer.color]) timer.color = state.palette[0].id;
      });
      updateStoredState();
      renderPalette();
      renderTimers();
    }));

    manager.appendChild(timerSection);
    manager.appendChild(paletteSection);
    if (state.managerSyncUnavailable) {
      manager.className += ' tt-unavailable';
      var warning = document.createElement('p');
      warning.className = 'tt-warning';
      warning.textContent = 'Connect the watch and reopen Settings to manage timers and colors.';
      manager.appendChild(warning);
    }
    var submit = form.querySelector('button[type="submit"],input[type="submit"]');
    if (submit) form.insertBefore(manager, submit);
    else form.appendChild(manager);

    renderTimers();
    renderPalette();
    updateStoredState();
  });
};
