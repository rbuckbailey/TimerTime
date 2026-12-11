module.exports = function configurePage() {
  var clay = this;

  clay.on(clay.EVENTS.AFTER_BUILD, function() {
    var managerItem = clay.getItemByMessageKey('KEY_MANAGER_DATA');
    var customFontItem = clay.getItemByMessageKey('KEY_CUSTOM_FONT_DATA');
    var fontStyleItem = clay.getItemByMessageKey('KEY_FONT_STYLE');
    var form = document.getElementById('main-form');
    if (!managerItem || !form) return;
    var submit = form.querySelector('button[type="submit"],input[type="submit"]');

    managerItem.hide();
    if (customFontItem) customFontItem.hide();

    var defaults = {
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
      '.timertime-manager{font-family:inherit;margin:14px 0;color:#fff}' +
      '.timertime-manager .tt-section{background:#484848;border-radius:4px;padding:12px;margin:12px 0;box-shadow:#2f2f2f 0 2px 4px}' +
      '.timertime-manager h2{margin:0 0 8px;font-size:16px;color:#fff}' +
      '.timertime-manager .tt-row{border:1px solid #666;background:#3a3a3a;border-radius:4px;padding:10px;margin:8px 0}' +
      '.timertime-manager .tt-palette-head{display:flex;align-items:center;gap:8px;margin-bottom:6px;font-size:13px;font-weight:bold}' +
      '.timertime-manager .tt-swatch-chip{display:inline-block;width:18px;height:18px;border-radius:3px;border:1px solid #fff;flex-shrink:0}' +
      '.timertime-manager label{display:block;font-size:13px;margin:6px 0;color:#eee}' +
      '.timertime-manager input,.timertime-manager select{box-sizing:border-box;width:100%;max-width:100%;padding:7px;margin-top:3px;border-radius:3px;border:1px solid #666;background:#2b2b2b;color:#fff}' +
      '.timertime-manager input[type="color"]{height:36px;padding:2px}' +
      '.timertime-manager .tt-duration{display:flex;gap:6px}' +
      '.timertime-manager .tt-duration label{flex:1}' +
      '.timertime-manager .tt-buttons{display:flex;flex-wrap:wrap;gap:6px;margin-top:8px}' +
      '.timertime-manager button{padding:7px 11px;border-radius:3px;border:1px solid #777;background:#5a5a5a;color:#fff;cursor:pointer}' +
      '.timertime-manager button:disabled{opacity:.4;cursor:default}' +
      '.timertime-manager .tt-swatch-trigger{display:flex;align-items:center;justify-content:space-between;width:100%;margin-top:4px;padding:8px 10px;border-radius:4px;border:1px solid #999;font-family:monospace;font-size:13px;font-weight:bold;text-align:left}' +
      '.timertime-manager .tt-swatch-trigger .tt-swatch-caret{font-family:inherit;font-size:11px;opacity:.85}' +
      '.timertime-manager .tt-swatch-grid{display:grid;grid-template-columns:repeat(4,1fr);gap:5px;margin-top:6px;padding:6px;background:#262626;border:1px solid #666;border-radius:4px}' +
      '.timertime-manager .tt-swatch-option{padding:8px 2px;border-radius:3px;border:2px solid rgba(255,255,255,.22);font-family:monospace;font-size:11px;font-weight:bold;text-align:center;line-height:1.1}' +
      '.timertime-manager .tt-swatch-option.tt-swatch-selected{border-color:#ff4700;box-shadow:0 0 0 2px #fff inset}' +
      '.timertime-manager .tt-note{font-size:12px;color:#ccc;margin:6px 0}' +
      '.timertime-manager.tt-unavailable{opacity:.55;pointer-events:none}' +
      '.timertime-manager .tt-warning{color:#ff8080;font-weight:bold;margin:8px 0}';
    document.head.appendChild(style);

    var timerSection = document.createElement('div');
    timerSection.className = 'tt-section';
    var paletteSection = document.createElement('div');
    paletteSection.className = 'tt-section';
    var timerList = document.createElement('div');
    var paletteList = document.createElement('div');
    var fontSection = document.createElement('div');
    var addTimer;
    var addColor;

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

    var fontSourceDatabase = 'timertime-imported-font';
    var fontSourceStore = 'font';

    function openFontSourceDatabase() {
      return new Promise(function(resolve, reject) {
        if (!window.indexedDB) {
          reject(new Error('IndexedDB is unavailable.'));
          return;
        }
        var request = window.indexedDB.open(fontSourceDatabase, 1);
        request.onupgradeneeded = function() {
          if (!request.result.objectStoreNames.contains(fontSourceStore)) {
            request.result.createObjectStore(fontSourceStore);
          }
        };
        request.onsuccess = function() {
          resolve(request.result);
        };
        request.onerror = function() {
          reject(request.error || new Error('Could not open font storage.'));
        };
      });
    }

    function saveImportedFontSource(file) {
      return openFontSourceDatabase().then(function(database) {
        return new Promise(function(resolve, reject) {
          var transaction = database.transaction(fontSourceStore, 'readwrite');
          transaction.objectStore(fontSourceStore).put({
            blob: file.blob || file,
            name: file.name,
            type: file.type || 'application/octet-stream'
          }, 'last-imported');
          transaction.oncomplete = function() {
            database.close();
            resolve();
          };
          transaction.onerror = function() {
            database.close();
            reject(transaction.error || new Error('Could not save the imported font.'));
          };
          transaction.onabort = function() {
            database.close();
            reject(transaction.error || new Error('Saving the imported font was aborted.'));
          };
        });
      });
    }

    function loadImportedFontSource() {
      return openFontSourceDatabase().then(function(database) {
        return new Promise(function(resolve, reject) {
          var transaction = database.transaction(fontSourceStore, 'readonly');
          var request = transaction.objectStore(fontSourceStore).get('last-imported');
          var savedFont = null;
          request.onsuccess = function() {
            savedFont = request.result || null;
          };
          transaction.oncomplete = function() {
            database.close();
            resolve(savedFont);
          };
          transaction.onerror = function() {
            database.close();
            reject(transaction.error || new Error('Could not load the saved font.'));
          };
          transaction.onabort = function() {
            database.close();
            reject(transaction.error || new Error('Loading the saved font was aborted.'));
          };
        });
      });
    }

    function getFontFamilyName(file) {
      var source = file.blob || file;
      var fallbackName = file.name.replace(/\.(ttf|otf)$/i, '');
      return new Promise(function(resolve) {
        var reader = new FileReader();
        reader.onerror = function() {
          console.warn('Could not read the font name; using its file name.');
          resolve(fallbackName);
        };
        reader.onload = function() {
          var buffer = reader.result;
          var view = new DataView(buffer);
          if (view.byteLength < 12) {
            console.warn('Font name table is unavailable; using the file name.');
            resolve(fallbackName);
            return;
          }
          var tableCount = view.getUint16(4, false);
          var nameOffset = -1;
          var nameLength = 0;
          for (var tableIndex = 0; tableIndex < tableCount; tableIndex++) {
            var tableOffset = 12 + tableIndex * 16;
            if (tableOffset + 16 > view.byteLength) break;
            if (String.fromCharCode(
                view.getUint8(tableOffset), view.getUint8(tableOffset + 1),
                view.getUint8(tableOffset + 2), view.getUint8(tableOffset + 3)) === 'name') {
              nameOffset = view.getUint32(tableOffset + 8, false);
              nameLength = view.getUint32(tableOffset + 12, false);
              break;
            }
          }

          var bestName = '';
          var bestScore = Infinity;
          if (nameOffset >= 0 && nameOffset + 6 <= view.byteLength &&
              nameOffset + nameLength <= view.byteLength) {
            var recordCount = view.getUint16(nameOffset + 2, false);
            var stringsOffset = nameOffset + view.getUint16(nameOffset + 4, false);
            for (var recordIndex = 0; recordIndex < recordCount; recordIndex++) {
              var recordOffset = nameOffset + 6 + recordIndex * 12;
              if (recordOffset + 12 > nameOffset + nameLength) break;
              var platform = view.getUint16(recordOffset, false);
              var language = view.getUint16(recordOffset + 4, false);
              var nameId = view.getUint16(recordOffset + 6, false);
              var length = view.getUint16(recordOffset + 8, false);
              var stringOffset = stringsOffset + view.getUint16(recordOffset + 10, false);
              if ((nameId !== 16 && nameId !== 1) ||
                  (platform !== 0 && platform !== 3) ||
                  stringOffset + length > view.byteLength || length < 2 || length % 2 !== 0) {
                continue;
              }
              var candidate = '';
              for (var charOffset = 0; charOffset < length; charOffset += 2) {
                candidate += String.fromCharCode(
                  view.getUint16(stringOffset + charOffset, false));
              }
              candidate = candidate.replace(/\0/g, '').trim();
              var score = (nameId === 16 ? 0 : 100) +
                (platform === 3 ? 0 : 10) +
                (language === 0x0409 ? 0 : language === 0 ? 1 : 2);
              if (candidate && score < bestScore) {
                bestName = candidate;
                bestScore = score;
              }
            }
          }
          if (!bestName) {
            console.warn('Font family name was not found; using the file name.');
          }
          resolve(bestName || fallbackName);
        };
        try {
          reader.readAsArrayBuffer(source);
        } catch (error) {
          console.warn('Could not read the font name; using its file name: ' + error);
          resolve(fallbackName);
        }
      });
    }

    function findFontStyleSelect() {
      var selects = form.querySelectorAll('select');
      for (var selectIndex = 0; selectIndex < selects.length; selectIndex++) {
        var options = selects[selectIndex].options;
        var hasDotMatrix = false;
        var hasSegmented = false;
        for (var optionIndex = 0; optionIndex < options.length; optionIndex++) {
          if (options[optionIndex].value === '0' &&
              options[optionIndex].textContent.indexOf('Dot-Matrix') === 0) {
            hasDotMatrix = true;
          } else if (options[optionIndex].value === '1' &&
              options[optionIndex].textContent.indexOf('Segmented LCD') === 0) {
            hasSegmented = true;
          }
        }
        if (hasDotMatrix && hasSegmented) return selects[selectIndex];
      }
      return null;
    }

    var selectedFontFile = null;
    var fontImportButton;
    var fontStyleSelect = findFontStyleSelect();

    function updateFontMenuLabel(fontName) {
      if (!fontStyleSelect) return;
      for (var optionIndex = 0; optionIndex < fontStyleSelect.options.length; optionIndex++) {
        var option = fontStyleSelect.options[optionIndex];
        if (option.value === '2') {
          option.textContent = fontName || 'Imported TTF/OTF';
          return;
        }
      }
    }

    function rasterizeImportedFont(file, status, weight, fontStyle) {
      status.textContent = 'Reading and rasterizing font...';
      if (submit) submit.disabled = true;
      function fail(message) {
        status.textContent = message;
        if (submit) submit.disabled = false;
        if (fontImportButton) fontImportButton.disabled = !selectedFontFile;
        if (fontInput) fontInput.disabled = false;
        if (weightSelect) weightSelect.disabled = false;
        if (styleSelect) styleSelect.disabled = false;
        if (fontSizeRange) fontSizeRange.disabled = false;
      }
      if (fontImportButton) fontImportButton.disabled = true;
      if (fontInput) fontInput.disabled = true;
      if (weightSelect) weightSelect.disabled = true;
      if (styleSelect) styleSelect.disabled = true;
      if (fontSizeRange) fontSizeRange.disabled = true;
      if (!customFontItem || !fontStyleItem) {
        fail('Imported fonts are unavailable in this configuration page.');
        return;
      }
      if (!submit) {
        fail('Could not find the settings submit button to import this font.');
        return;
      }
      if (!/\.(ttf|otf)$/i.test(file.name)) {
        fail('Choose a .ttf or .otf font file.');
        return;
      }
      if (typeof FontFace === 'undefined' || !document.fonts) {
        fail('This phone browser cannot load local fonts.');
        return;
      }

      var reader = new FileReader();
      var fontNamePromise = getFontFamilyName(file);
      reader.onerror = function() {
        fail('Could not read the selected font file.');
      };
      reader.onload = function() {
        var family = 'TimerTimeImport' + Date.now();
        var face = new FontFace(family, 'url("' + reader.result + '")');
        face.load().then(function(loadedFace) {
          document.fonts.add(loadedFace);
          var width = 128;
          var height = 192;
          var glyphs = '0123456789:';
          var canvas = document.createElement('canvas');
          canvas.width = width;
          canvas.height = height;
          var context = canvas.getContext('2d');
          if (!context) {
            fail('Could not rasterize the selected font.');
            return;
          }

          var fontPrefix = fontStyle === 'normal' ? '' : fontStyle + ' ';
          fontPrefix += weight + ' ';
          context.font = fontPrefix + '100px "' + family + '"';
          context.textAlign = 'center';
          context.textBaseline = 'alphabetic';
          var maxWidth = 0;
          var maxHeight = 0;
          for (var i = 0; i < 10; i++) {
            var metrics = context.measureText(glyphs.charAt(i));
            var glyphWidth = typeof metrics.actualBoundingBoxLeft === 'number' &&
              typeof metrics.actualBoundingBoxRight === 'number'
              ? metrics.actualBoundingBoxLeft + metrics.actualBoundingBoxRight
              : metrics.width;
            var glyphHeight = typeof metrics.actualBoundingBoxAscent === 'number' &&
              typeof metrics.actualBoundingBoxDescent === 'number'
              ? metrics.actualBoundingBoxAscent + metrics.actualBoundingBoxDescent
              : 100;
            if (glyphWidth > maxWidth) maxWidth = glyphWidth;
            if (glyphHeight > maxHeight) maxHeight = glyphHeight;
          }
          if (!maxWidth || !maxHeight) {
            fail('The selected font has no usable digit glyphs.');
            return;
          }

          var fontSize = 100 * Math.min((width - 8) / maxWidth, (height - 8) / maxHeight);
          context.font = fontPrefix + fontSize + 'px "' + family + '"';
          context.fillStyle = '#fff';
          var small = document.createElement('canvas');
          small.width = 32;
          small.height = 48;
          var smallContext = small.getContext('2d');
          if (!smallContext) {
            fail('Could not rasterize the selected font.');
            return;
          }
          var bitmap = new Array(11 * 192);
          for (var byteIndex = 0; byteIndex < bitmap.length; byteIndex++) bitmap[byteIndex] = 0;

          for (var glyphIndex = 0; glyphIndex < glyphs.length; glyphIndex++) {
            context.clearRect(0, 0, width, height);
            var glyphMetrics = context.measureText(glyphs.charAt(glyphIndex));
            var ascent = typeof glyphMetrics.actualBoundingBoxAscent === 'number'
              ? glyphMetrics.actualBoundingBoxAscent : fontSize * 0.8;
            var descent = typeof glyphMetrics.actualBoundingBoxDescent === 'number'
              ? glyphMetrics.actualBoundingBoxDescent : fontSize * 0.2;
            var baseline = (height + ascent - descent) / 2;
            context.fillText(glyphs.charAt(glyphIndex), width / 2, baseline);
            smallContext.clearRect(0, 0, 32, 48);
            smallContext.drawImage(canvas, 0, 0, 32, 48);
            var pixels = smallContext.getImageData(0, 0, 32, 48).data;
            for (var y = 0; y < 48; y++) {
              for (var x = 0; x < 32; x++) {
                var pixel = (y * 32 + x) * 4;
                if (pixels[pixel + 3] >= 32) {
                  var offset = glyphIndex * 192 + y * 4 + (x >> 3);
                  bitmap[offset] |= 1 << (7 - (x & 7));
                }
              }
            }
          }

          var binary = '';
          for (var dataIndex = 0; dataIndex < bitmap.length; dataIndex++) {
            binary += String.fromCharCode(bitmap[dataIndex]);
          }
          fontNamePromise.then(function(fontName) {
            customFontItem.set(JSON.stringify({
              version: 1,
              width: 32,
              height: 48,
              name: fontName,
              weight: weight,
              style: fontStyle,
              sizePercent: parseInt(fontSizeRange.value, 10),
              data: btoa(binary)
            }));
            fontStyleItem.set('2');
            updateFontMenuLabel(fontName);
            status.textContent = 'Saving ' + fontName + ' for future adjustments...';
            saveImportedFontSource(file).then(function() {
              status.textContent = 'Importing ' + fontName + ' to Pebble...';
              submit.click();
            }, function(error) {
              console.error('Could not save the original imported font: ' + error);
              status.textContent = 'The font was imported, but its source could not be saved. Select it again to make further changes.';
              submit.click();
            });
          });
        }).catch(function(error) {
          console.error('Could not load imported font: ' + error);
          fail('Could not load this font. Verify that it is a valid TTF or OTF file.');
        });
      };
      reader.readAsDataURL(file);
    }

    var fontHeading = document.createElement('h2');
    fontHeading.textContent = 'Adjust Imported Font';
    fontSection.className = 'timertime-manager';
    fontSection.appendChild(fontHeading);
    var fontNote = document.createElement('p');
    fontNote.className = 'tt-note';
    fontNote.textContent =
      'Choose a TTF or OTF file once; its source is saved on this device for later adjustments. Adjust weight, style, or display size (80%–120% in 1% steps), then import to rasterize digits 0–9 and the colon.';
    fontSection.appendChild(fontNote);
    var fontInput = document.createElement('input');
    fontInput.type = 'file';
    fontInput.accept = '.ttf,.otf,font/ttf,font/otf';
    fontInput.addEventListener('change', function() {
      selectedFontFile = fontInput.files && fontInput.files.length > 0
        ? fontInput.files[0] : null;
      fontImportButton.disabled = !selectedFontFile;
      fontStatus.textContent = selectedFontFile
        ? selectedFontFile.name + ' selected. Choose a weight and style, then import.'
        : 'No font file selected.';
    });
    fontSection.appendChild(label('Font file', fontInput));

    var savedFontOptions = {};
    if (customFontItem && customFontItem.get()) {
      try {
        savedFontOptions = JSON.parse(customFontItem.get());
      } catch (error) {
        console.error('Invalid imported font options: ' + error);
      }
    }
    updateFontMenuLabel(savedFontOptions.name);

    var weightSelect = document.createElement('select');
    [
      { value: '100', text: 'Thin (100)' },
      { value: '200', text: 'Extra-light (200)' },
      { value: '300', text: 'Light (300)' },
      { value: '400', text: 'Regular (400)' },
      { value: '500', text: 'Medium (500)' },
      { value: '600', text: 'Semi-bold (600)' },
      { value: '700', text: 'Bold (700)' },
      { value: '800', text: 'Extra-bold (800)' },
      { value: '900', text: 'Black (900)' }
    ].forEach(function(optionData) {
      var option = document.createElement('option');
      option.value = optionData.value;
      option.textContent = optionData.text;
      weightSelect.appendChild(option);
    });
    weightSelect.value = String(savedFontOptions.weight || '400');
    if (!weightSelect.value) weightSelect.value = '400';
    fontSection.appendChild(label('Weight', weightSelect));

    var styleSelect = document.createElement('select');
    [
      { value: 'normal', text: 'Normal' },
      { value: 'italic', text: 'Italic' },
      { value: 'oblique', text: 'Oblique' }
    ].forEach(function(optionData) {
      var option = document.createElement('option');
      option.value = optionData.value;
      option.textContent = optionData.text;
      styleSelect.appendChild(option);
    });
    styleSelect.value = savedFontOptions.style || 'normal';
    if (!styleSelect.value) styleSelect.value = 'normal';
    fontSection.appendChild(label('Style', styleSelect));

    var fontSizeRange = document.createElement('input');
    fontSizeRange.type = 'range';
    fontSizeRange.min = '80';
    fontSizeRange.max = '120';
    fontSizeRange.step = '1';
    fontSizeRange.value = String(savedFontOptions.sizePercent || 100);
    if (parseInt(fontSizeRange.value, 10) < 80 ||
        parseInt(fontSizeRange.value, 10) > 120) {
      fontSizeRange.value = '100';
    }
    var fontSizeNote = document.createElement('p');
    fontSizeNote.className = 'tt-note';
    function updateFontSize() {
      var sizePercent = parseInt(fontSizeRange.value, 10);
      fontSizeNote.textContent = 'Imported digit size: ' + sizePercent + '%';
      savedFontOptions.sizePercent = sizePercent;
      if (customFontItem) customFontItem.set(JSON.stringify(savedFontOptions));
    }
    fontSizeRange.addEventListener('input', updateFontSize);
    fontSection.appendChild(label('Size adjustment (1% steps)', fontSizeRange));
    fontSection.appendChild(fontSizeNote);
    updateFontSize();

    var fontStatus = document.createElement('p');
    fontStatus.className = 'tt-note';
    fontStatus.textContent = savedFontOptions.data
      ? 'Loading the saved font file for adjustments...'
      : 'No imported font selected.';
    fontSection.appendChild(fontStatus);
    fontImportButton = button('Import to Pebble', function() {
      if (!selectedFontFile) return;
      fontImportButton.disabled = true;
      rasterizeImportedFont(
        selectedFontFile, fontStatus, weightSelect.value, styleSelect.value);
    });
    fontImportButton.disabled = !selectedFontFile;
    fontSection.appendChild(fontImportButton);
    if (savedFontOptions.data) {
      loadImportedFontSource().then(function(savedFont) {
        if (!savedFont || !savedFont.blob || selectedFontFile) {
          if (!selectedFontFile) {
            fontStatus.textContent = 'Imported digits are saved. Select the original font file to adjust them.';
          }
          return;
        }
        selectedFontFile = savedFont;
        fontStatus.textContent = (savedFontOptions.name || savedFont.name) +
          ' loaded. Choose a weight and style, then import.';
        fontImportButton.disabled = false;
        if (!savedFontOptions.name) {
          getFontFamilyName(savedFont).then(function(fontName) {
            savedFontOptions.name = fontName;
            customFontItem.set(JSON.stringify(savedFontOptions));
            updateFontMenuLabel(fontName);
          });
        }
      }).catch(function(error) {
        console.error('Could not load the saved font source: ' + error);
        fontStatus.textContent = 'Imported digits are saved. Select the original font file to adjust them.';
      });
    }

    function contrastTextColor(hex) {
      var raw = (hex || '#000000').replace('#', '');
      var r = parseInt(raw.substring(0, 2), 16) || 0;
      var g = parseInt(raw.substring(2, 4), 16) || 0;
      var b = parseInt(raw.substring(4, 6), 16) || 0;
      return (r * 299 + g * 587 + b * 114) / 1000 >= 128 ? '#000000' : '#FFFFFF';
    }

    function createPebbleSwatchPicker(selectedHex, onSelect) {
      var container = document.createElement('div');
      var currentHex = quantizedHex(selectedHex);
      var open = false;

      var trigger = document.createElement('button');
      trigger.type = 'button';
      trigger.className = 'tt-swatch-trigger';
      var triggerHex = document.createElement('span');
      var triggerCaret = document.createElement('span');
      triggerCaret.className = 'tt-swatch-caret';
      trigger.appendChild(triggerHex);
      trigger.appendChild(triggerCaret);

      var grid = document.createElement('div');
      grid.className = 'tt-swatch-grid';
      grid.style.display = 'none';

      var swatchButtons = [];
      var channels = ['00', '55', 'AA', 'FF'];
      for (var red = 0; red < 4; red++) {
        for (var green = 0; green < 4; green++) {
          for (var blue = 0; blue < 4; blue++) {
            (function(hex) {
              var swatch = document.createElement('button');
              swatch.type = 'button';
              swatch.className = 'tt-swatch-option';
              swatch.textContent = hex;
              swatch.style.backgroundColor = hex;
              swatch.style.color = contrastTextColor(hex);
              swatch.setAttribute('data-hex', hex);
              swatch.addEventListener('click', function() {
                setValue(hex);
                setOpen(false);
                onSelect(hex);
              });
              swatchButtons.push({ hex: hex, element: swatch });
              grid.appendChild(swatch);
            })('#' + channels[red] + channels[green] + channels[blue]);
          }
        }
      }

      function updateVisual() {
        trigger.style.backgroundColor = currentHex;
        trigger.style.color = contrastTextColor(currentHex);
        triggerHex.textContent = currentHex;
        triggerCaret.textContent = open ? 'Close ▲' : 'Swatches ▼';
        for (var i = 0; i < swatchButtons.length; i++) {
          var item = swatchButtons[i];
          var isSelected = item.hex.toLowerCase() === currentHex.toLowerCase();
          item.element.className = isSelected
            ? 'tt-swatch-option tt-swatch-selected'
            : 'tt-swatch-option';
        }
      }

      function setOpen(nextOpen) {
        open = nextOpen;
        grid.style.display = open ? 'grid' : 'none';
        updateVisual();
      }

      function setValue(nextHex) {
        currentHex = quantizedHex(nextHex);
        updateVisual();
      }

      trigger.addEventListener('click', function() {
        setOpen(!open);
      });

      container.appendChild(trigger);
      container.appendChild(grid);
      updateVisual();
      return { element: container, setValue: setValue };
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
      if (addTimer) addTimer.disabled = state.timers.length >= 12;
    }

    function renderPalette() {
      while (paletteList.firstChild) paletteList.removeChild(paletteList.firstChild);
      var roleLabels = ['Seconds', 'Minutes', 'Hours'];
      state.palette.forEach(function(entry, index) {
        var row = document.createElement('div');
        row.className = 'tt-row';

        var effective = quantizedHex(entry.hex);
        var head = document.createElement('div');
        head.className = 'tt-palette-head';
        var chip = document.createElement('span');
        chip.className = 'tt-swatch-chip';
        chip.style.backgroundColor = effective;
        head.appendChild(chip);
        var orderText = '#' + (index + 1) + (index < roleLabels.length ? ' (' + roleLabels[index] + ')' : '');
        head.appendChild(document.createTextNode(orderText));
        row.appendChild(head);

        var name = document.createElement('input');
        name.type = 'text';
        name.maxLength = 24;
        name.value = entry.name || '';
        name.addEventListener('change', function() {
          entry.name = name.value.trim() || entry.hex;
          updateStoredState();
          renderTimers();
        });
        row.appendChild(label('Name', name));

        var swatchPicker = createPebbleSwatchPicker(effective, function(chosenHex) {
          entry.hex = chosenHex;
          hex.value = entry.hex;
          picker.value = entry.hex;
          chip.style.backgroundColor = entry.hex;
          updateStoredState();
        });
        row.appendChild(label('Supported Pebble color', swatchPicker.element));

        var picker = document.createElement('input');
        picker.type = 'color';
        picker.value = effective;
        picker.addEventListener('change', function() {
          entry.hex = picker.value;
          hex.value = entry.hex;
          var q = quantizedHex(entry.hex);
          swatchPicker.setValue(q);
          chip.style.backgroundColor = q;
          updateStoredState();
        });
        row.appendChild(label('Custom color picker', picker));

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
          var q = quantizedHex(entry.hex);
          swatchPicker.setValue(q);
          picker.value = q;
          chip.style.backgroundColor = q;
          updateStoredState();
        });
        row.appendChild(label('Hex color', hex));

        var controls = document.createElement('div');
        controls.className = 'tt-buttons';
        var moveUp = button('Move Up', function() {
          if (index === 0) return;
          state.palette.splice(index, 1);
          state.palette.splice(index - 1, 0, entry);
          updateStoredState();
          renderPalette();
          renderTimers();
        });
        moveUp.disabled = index === 0;
        controls.appendChild(moveUp);
        var moveDown = button('Move Down', function() {
          if (index === state.palette.length - 1) return;
          state.palette.splice(index, 1);
          state.palette.splice(index + 1, 0, entry);
          updateStoredState();
          renderPalette();
          renderTimers();
        });
        moveDown.disabled = index === state.palette.length - 1;
        controls.appendChild(moveDown);
        var deleteColor = button('Remove', function() {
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
      if (addColor) addColor.disabled = state.palette.length >= 64;
    }

    var timerHeading = document.createElement('h2');
    timerHeading.textContent = 'Saved Timer Presets';
    timerSection.appendChild(timerHeading);
    timerSection.appendChild(timerList);
    addTimer = button('Add timer', function() {
      if (state.timers.length >= 12) return;
      state.timers.push({ seconds: 300, color: state.palette[0].id });
      updateStoredState();
      renderTimers();
    });
    addTimer.disabled = state.timers.length >= 12;
    timerSection.appendChild(addTimer);

    var paletteHeading = document.createElement('h2');
    paletteHeading.textContent = 'Color Palette';
    paletteSection.appendChild(paletteHeading);
    var note = document.createElement('p');
    note.className = 'tt-note';
    note.textContent = 'Add, remove, or reorder colors below. The first three colors are used in order for Seconds, Minutes, and Hours on segmented borders. Pebble displays 64 colors (2 bits per channel); custom hex values are quantized.';
    paletteSection.appendChild(note);
    paletteSection.appendChild(paletteList);
    var paletteFooter = document.createElement('div');
    paletteFooter.className = 'tt-buttons';
    addColor = button('Add color', function() {
      if (state.palette.length >= 64) return;
      var used = {};
      state.palette.forEach(function(entry) { used[entry.id] = true; });
      var id = 0;
      while (used[id]) id++;
      state.palette.push({ id: id, name: 'Custom color', hex: '#555555' });
      updateStoredState();
      renderPalette();
      renderTimers();
    });
    addColor.disabled = state.palette.length >= 64;
    paletteFooter.appendChild(addColor);
    paletteFooter.appendChild(button('Restore default palette', function() {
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
    paletteSection.appendChild(paletteFooter);

    manager.appendChild(paletteSection);
    manager.appendChild(timerSection);
    if (state.managerSyncUnavailable) {
      manager.className += ' tt-unavailable';
      var warning = document.createElement('p');
      warning.className = 'tt-warning';
      warning.textContent = 'Connect the watch and reopen Settings to manage timers and colors.';
      manager.appendChild(warning);
    }

    function findExactTextElement(root, text) {
      var elements = root.querySelectorAll('*');
      for (var i = 0; i < elements.length; i++) {
        if (elements[i].textContent.trim() === text) return elements[i];
      }
      return null;
    }

    function placeFontSectionWithTypography() {
      var heading = findExactTextElement(form, 'Display & Typography');
      var fontLabel = findExactTextElement(form, 'Countdown Numeral Style');
      if (!heading || !fontLabel) return false;
      var ancestor = heading.parentElement;
      while (ancestor && ancestor !== form) {
        if (ancestor.contains(fontLabel)) {
          ancestor.appendChild(fontSection);
          return true;
        }
        ancestor = ancestor.parentElement;
      }
      return false;
    }

    var submitAnchor = submit;
    while (submitAnchor && submitAnchor.parentElement !== form) {
      submitAnchor = submitAnchor.parentElement;
    }
    if (submitAnchor) {
      if (!placeFontSectionWithTypography()) form.insertBefore(fontSection, submitAnchor);
      form.insertBefore(manager, submitAnchor);
    } else {
      if (!placeFontSectionWithTypography()) form.appendChild(fontSection);
      form.appendChild(manager);
    }

    renderTimers();
    renderPalette();
    updateStoredState();
  });
};
