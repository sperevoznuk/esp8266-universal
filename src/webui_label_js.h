#pragma once

const char WEBUI_LABEL_JS[] PROGMEM = R"rawliteral(
// ============================================================
//  Этикетка устройства: генерация PDF на клиенте.
//  Векторный текст со встроенным TrueType-subset шрифтом
//  (Liberation Sans: ASCII + Latin-1 + кириллица), без внешних библиотек.
//  Ширина этикетки фиксирована (90 мм), высота — по содержимому.
//  Использует из app.js: channels, rules, sensorNames, pinNames,
//  sanitizeFileName().
// ============================================================
const LABEL_WIDTH_MM = 90;
const LABEL_MM_TO_PT = 72 / 25.4;
const LABEL_FONT_ALIAS = 'AAAAAA+LiberationSans';
const LABEL_FONT_URL = '/label-font.bin';

let labelFontCache = null;

// Загрузка и разбор бинарного ассета шрифта (метрики + таблица Unicode->GID/ширина + TTF)
async function loadLabelFont() {
    if (labelFontCache) return labelFontCache;
    const res = await fetch(LABEL_FONT_URL);
    if (!res.ok) throw new Error('не удалось загрузить шрифт этикетки (' + LABEL_FONT_URL + ')');
    const buf = await res.arrayBuffer();
    const dv = new DataView(buf);
    const meta = {
        upem: dv.getUint16(0, true),
        ascent: dv.getInt16(2, true),
        descent: dv.getInt16(4, true),
        capHeight: dv.getInt16(6, true),
        xMin: dv.getInt16(8, true), yMin: dv.getInt16(10, true),
        xMax: dv.getInt16(12, true), yMax: dv.getInt16(14, true),
        mapCount: dv.getUint16(16, true)
    };
    const map = new Map();
    let off = 18;
    for (let i = 0; i < meta.mapCount; i++, off += 6) {
        map.set(dv.getUint16(off, true), {
            gid: dv.getUint16(off + 2, true),
            w: dv.getUint16(off + 4, true)
        });
    }
    labelFontCache = { meta: meta, map: map, ttf: new Uint8Array(buf, off) };
    return labelFontCache;
}

// --- Текст и метрики ---

function labelCleanText(s) {
    return String(s == null ? '' : s)
        .replace(/[\r\n\t]+/g, ' ')
        .replace(/\u00A0/g, ' ')
        .replace(/ {2,}/g, ' ')
        .trim();
}

function labelFallbackGlyph(font) {
    return font.map.get(0x3F) || { gid: 0, w: 0 }; // '?'
}

function labelGlyphs(str, font) {
    const fb = labelFallbackGlyph(font);
    const gids = [];
    for (const ch of String(str)) {
        const g = font.map.get(ch.codePointAt(0));
        gids.push(g ? g.gid : fb.gid);
    }
    return gids;
}

// Ширина строки в pt при заданном кегле (по таблице ширин шрифта)
function labelTextWidth(str, size, font) {
    const fb = labelFallbackGlyph(font);
    let units = 0;
    for (const ch of String(str)) {
        const g = font.map.get(ch.codePointAt(0));
        units += g ? g.w : fb.w;
    }
    return units * size / font.meta.upem;
}

function labelHexString(str, font) {
    let hex = '';
    for (const gid of labelGlyphs(str, font)) {
        hex += ('000' + gid.toString(16).toUpperCase()).slice(-4);
    }
    return '<' + hex + '>';
}

function labelTruncate(str, size, maxW, font) {
    if (labelTextWidth(str, size, font) <= maxW) return str;
    const ell = '…';
    const chars = Array.from(str);
    while (chars.length > 1 && labelTextWidth(chars.join('') + ell, size, font) > maxW) chars.pop();
    return chars.join('') + ell;
}

// Подгонка одной строки: сначала уменьшаем кегль, потом обрезаем с «…»
function labelFitLine(text, size, minSize, maxW, font) {
    let s = size;
    while (s > minSize && labelTextWidth(text, s, font) > maxW) s -= 0.25;
    return { text: labelTruncate(text, s, maxW, font), size: s };
}
// Перенос текста по словам; слово длиннее строки режется по символам
function labelWrapText(text, size, maxW, font) {
    const words = labelCleanText(text).split(' ').filter(function (w) { return w.length > 0; });
    const lines = [];
    let cur = '';
    for (const word of words) {
        const candidate = cur ? cur + ' ' + word : word;
        if (labelTextWidth(candidate, size, font) <= maxW) { cur = candidate; continue; }
        if (cur) { lines.push(cur); cur = ''; }
        if (labelTextWidth(word, size, font) <= maxW) { cur = word; continue; }
        const rest = Array.from(word);
        while (rest.length) {
            let take = rest.length;
            while (take > 1 && labelTextWidth(rest.slice(0, take).join(''), size, font) > maxW) take--;
            if (take === rest.length) { cur = rest.join(''); rest.length = 0; }
            else { lines.push(rest.slice(0, take).join('')); rest.splice(0, take); }
        }
    }
    if (cur) lines.push(cur);
    return lines.length ? lines : [''];
}

// --- Данные этикетки из текущего состояния интерфейса и /api/status ---

function labelSensorName(rom) {
    const list = Array.isArray(sensorNames) ? sensorNames : [];
    for (const sn of list) {
        if (sn.rom === rom && labelCleanText(sn.name)) return labelCleanText(sn.name);
    }
    return rom || '?';
}

function labelSensorTypeName(type) {
    if (typeof sensorLabel === 'function') {
        const l = sensorLabel(type);
        if (l) return l;
    }
    return type || 'Датчик';
}

async function getLabelData() {
    let st = {};
    try {
        const res = await fetch('/api/status', { cache: 'no-store' });
        if (res.ok) st = await res.json();
    } catch (e) { console.warn('label: /api/status недоступен', e); }

    const elVal = function (id) {
        const el = document.getElementById(id);
        return (el && el.value != null) ? labelCleanText(el.value) : '';
    };
    const elChecked = function (id) {
        const el = document.getElementById(id);
        return !!(el && el.checked);
    };

    const deviceName = elVal('deviceName') || 'ESP8266';
    const fwShort = st.fw || '';
    const fwBuild = st.fwBuild || '';
    const ip = st.ip || location.hostname || '';
    const mac = st.mac || '';

    const wifi = elVal('wifiSsid') || st.ssid || '';
    const mqttServer = elVal('mqttServer');
    const mqttPort = elVal('mqttPort') || '1883';
    const mqtt = (elChecked('mqttEnabled') && mqttServer) ? (mqttServer + ':' + mqttPort) : '';
    const serverUrl = elVal('serverUrl');

    const chs = Array.isArray(channels) ? channels : [];
    const pinLabel = function (pin) { return pinNames[pin] || ('GPIO' + pin); };
    const pinFull = function (pin) {
        const pn = pinNames[pin];
        return pn ? pn + ' (GPIO' + pin + ')' : 'GPIO' + pin;
    };

    const channelNames = {};
    const relayNames = {};
    chs.forEach(function (c) {
        const n = labelCleanText(c.name);
        if (n) channelNames[c.pin] = n;
        if (c.type === 'relay') relayNames[c.pin] = n;
    });

    // Каждый канал — отдельной строкой, сортировка по пину (D0…D7): D6 (GPIO12) — Реле «Котёл»
    const pinSortKey = function (pin) {
        const pn = pinNames[pin];
        if (pn) {
            const m = /(\d+)/.exec(pn);
            if (m) return parseInt(m[1], 10);
        }
        return 100 + pin;
    };
    const chsSorted = chs.slice().sort(function (a, b) {
        return pinSortKey(a.pin) - pinSortKey(b.pin);
    });
    const channelLines = chsSorted.map(function (c) {
        const name = labelCleanText(c.name);
        let typeText;
        if (c.type === 'relay') typeText = 'Реле';
        else if (c.type === 'button') typeText = 'Кнопка';
        else if (c.type === 'sensor') typeText = 'Датчик ' + labelSensorTypeName(c.sensorType);
        else typeText = c.type || 'Канал';
        const right = name ? typeText + ' «' + name + '»' : typeText;
        return pinFull(c.pin) + ' — ' + right;
    });

    // Датчики: ROM → имя, offset (секция мелким шрифтом)
    const sensorRows = (Array.isArray(sensorNames) ? sensorNames : []).map(function (sn) {
        const off = Number(sn.offset) || 0;
        return {
            rom: String(sn.rom || '').toLowerCase(),
            name: labelCleanText(sn.name),
            offset: off === 0 ? '0' : ((off > 0 ? '+' : '') + off.toFixed(1))
        };
    });

    // Правила: имя, условие (датчики/кнопки), исполнители, состояние
    const rs = Array.isArray(rules) ? rules : [];
    const ruleLines = rs.map(function (r, idx) {
        const rname = labelCleanText(r.name) || ('Правило ' + (idx + 1));
        const comb = r.combine === 'or' ? ' ИЛИ ' : '; ';
        let cond = '';
        if (r.condType === 'sensor') {
            cond = (r.sensors || []).map(function (sc) {
                const sname = labelSensorName(sc.rom);
                const op = sc.mode ? '≤' : '≥';
                const unit = sc.type === 'hum' ? '%' : '°C';
                const t = Number(sc.target);
                const tStr = isNaN(t) ? String(sc.target) : t.toFixed(1);
                return sname + ' ' + op + tStr + unit;
            }).join(comb);
        } else {
            const typeWord = r.condType === 'relay' ? 'Реле' : 'Кнопка';
            cond = (r.sourcePins || []).map(function (p) {
                const n = channelNames[p];
                return n ? typeWord + ' «' + n + '»' : typeWord + ' ' + pinLabel(p);
            }).join(comb);
        }
        if (!cond) cond = '—';
        const acts = (r.actuators || []).map(function (p) {
            return relayNames[p] || pinLabel(p);
        }).join('+') || '—';
        return rname + ': ' + cond + ' → ' + acts;
    });

    return {
        deviceName: deviceName,
        fwShort: fwShort, fwBuild: fwBuild,
        ip: ip, mac: mac,
        wifi: wifi, mqtt: mqtt, serverUrl: serverUrl,
        channelLines: channelLines,
        sensors: sensorRows,
        rules: ruleLines
    };
}
// --- Сборка PDF ---

function labelNum(n) {
    return String(Math.round(n * 1000) / 1000);
}

function labelLatin1(str) {
    const out = new Uint8Array(str.length);
    for (let i = 0; i < str.length; i++) out[i] = str.charCodeAt(i) & 0xFF;
    return out;
}

// Потоковый объект: << dict /Length N >> stream ... endstream
function labelStreamPdf(dict, dataBytes) {
    const head = labelLatin1('<< ' + dict + ' /Length ' + dataBytes.length + ' >>\nstream\n');
    const tail = labelLatin1('\nendstream');
    const out = new Uint8Array(head.length + dataBytes.length + tail.length);
    out.set(head, 0);
    out.set(dataBytes, head.length);
    out.set(tail, head.length + dataBytes.length);
    return out;
}

// Склейка объектов PDF с xref-таблицей и trailer
function labelBuildPdf(objects) {
    const chunks = [];
    let len = 0;
    const push = function (data) {
        const b = (typeof data === 'string') ? labelLatin1(data) : data;
        chunks.push(b);
        len += b.length;
    };
    push('%PDF-1.4\n%\xE2\xE3\xCF\xD3\n');
    const offsets = [0];
    objects.forEach(function (body, idx) {
        offsets.push(len);
        push((idx + 1) + ' 0 obj\n');
        push(body);
        push('\nendobj\n');
    });
    const xrefPos = len;
    let xref = 'xref\n0 ' + (objects.length + 1) + '\n0000000000 65535 f \n';
    for (let i = 1; i <= objects.length; i++) {
        xref += ('000000000' + offsets[i]).slice(-10) + ' 00000 n \n';
    }
    xref += 'trailer\n<< /Size ' + (objects.length + 1) + ' /Root 1 0 R >>\nstartxref\n' + xrefPos + '\n%%EOF\n';
    push(xref);
    const out = new Uint8Array(len);
    let pos = 0;
    for (const c of chunks) { out.set(c, pos); pos += c.length; }
    return out;
}

function labelBuildToUnicode(font) {
    const seen = {};
    const pairs = [];
    [...font.map.entries()].forEach(function (entry) {
        const cp = entry[0], g = entry[1];
        if (seen[g.gid]) return;
        seen[g.gid] = true;
        pairs.push([g.gid, cp]);
    });
    pairs.sort(function (a, b) { return a[0] - b[0]; });
    const bf = pairs.map(function (p) {
        return '<' + ('000' + p[0].toString(16).toUpperCase()).slice(-4) + '> <' +
               ('000' + p[1].toString(16).toUpperCase()).slice(-4) + '>';
    });
    const blocks = [];
    for (let i = 0; i < bf.length; i += 100) {
        const part = bf.slice(i, i + 100);
        blocks.push(part.length + ' beginbfchar\n' + part.join('\n') + '\nendbfchar');
    }
    return '/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n' +
        '/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n' +
        '/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n' +
        '1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n' +
        blocks.join('\n') + '\nendcmap\nCMapName currentdict /CMap defineresource pop\nend\nend';
}

function labelWidthsArray(font) {
    const seen = {};
    const scale = 1000 / font.meta.upem;
    const parts = [];
    [...font.map.entries()].forEach(function (entry) {
        const g = entry[1];
        if (seen[g.gid]) return;
        seen[g.gid] = true;
        parts.push(g.gid + ' [' + Math.round(g.w * scale) + ']');
    });
    return '[ ' + parts.join(' ') + ' ]';
}
// Основная функция: раскладка этикетки (ширина 90 мм, высота по контенту) и сборка PDF
function buildLabelPdf(data, font) {
    const W = LABEL_WIDTH_MM * LABEL_MM_TO_PT;
    const padX = 4 * LABEL_MM_TO_PT;
    const padY = 3.5 * LABEL_MM_TO_PT;
    const maxW = W - padX * 2;

    const items = [];
    const addText = function (text, size, opts) {
        opts = opts || {};
        const lines = opts.noWrap ? [text] : labelWrapText(text, size, maxW, font);
        items.push({
            type: 'text', lines: lines, size: size,
            bold: !!opts.bold, gray: !!opts.gray,
            align: opts.align || 'left',
            lineFactor: opts.lineFactor || 1.32,
            gapBefore: opts.gapBefore || 0
        });
    };
    const addRule = function () {
        items.push({ type: 'rule', gapBefore: 2.4, gapAfter: 2.4 });
    };
    // Шапка: имя + версия (по центру), подзаголовок с датой сборки
    const titleText = data.deviceName + (data.fwShort ? '  v' + data.fwShort : '');
    const titleFit = labelFitLine(titleText, 13, 7, maxW, font);
    addText(titleFit.text, titleFit.size, { bold: true, noWrap: true, align: 'center', lineFactor: 1.25 });
    const subParts = ['ESP8266 Universal'];
    if (data.fwBuild) subParts.push('сборка ' + data.fwBuild);
    addText(subParts.join(' • '), 6.8, { gray: true, noWrap: true, align: 'center', lineFactor: 1.35 });
    addRule();

    // Сеть: Wi-Fi / MQTT / сервер телеметрии
    const netParts = [];
    if (data.wifi) netParts.push('Wi-Fi: ' + data.wifi);
    if (data.mqtt) netParts.push('MQTT: ' + data.mqtt);
    if (netParts.length === 1 || (netParts.length > 1 && labelTextWidth(netParts.join('   '), 8.2, font) <= maxW)) {
        addText(netParts.join('   '), 8.2, { noWrap: true });
    } else {
        netParts.forEach(function (p) { addText(p, 8.2, { noWrap: true }); });
    }
    if (data.ip) addText('IP: ' + data.ip, 8.2, { noWrap: true });
    if (data.serverUrl) addText('Сервер: ' + data.serverUrl, 8.2);
    addRule();

    // Каналы: каждый с новой строки
    if (data.channelLines.length) {
        data.channelLines.forEach(function (line) { addText(line, 8.2); });
    } else {
        addText('Каналы не настроены', 8.2, { gray: true, noWrap: true });
    }

    // Датчики (мелким шрифтом: ROM → имя, offset) и правила
    if (data.sensors.length || data.rules.length) {
        addRule();
        if (data.sensors.length) {
            const sSize = 6.8;
            const indent = 2.0 * LABEL_MM_TO_PT;
            addText('ДАТЧИКИ (ROM → имя, offset):', sSize, { bold: true, noWrap: true, lineFactor: 1.35 });
            let romW = 0;
            data.sensors.forEach(function (row) { romW = Math.max(romW, labelTextWidth(row.rom, sSize, font)); });
            const nameX = padX + indent + romW + 1.6 * LABEL_MM_TO_PT;
            data.sensors.forEach(function (row) {
                const offW = labelTextWidth(row.offset, sSize, font);
                const maxNameW = (W - padX) - offW - 1.2 * LABEL_MM_TO_PT - nameX;
                items.push({
                    type: 'cols', size: sSize, lineFactor: 1.35, gapBefore: 0,
                    parts: [
                        { text: row.rom, x: padX + indent },
                        { text: labelTruncate(row.name || '—', sSize, Math.max(maxNameW, 8), font), x: nameX },
                        { text: row.offset, x: W - padX, right: true }
                    ]
                });
            });
        }
        if (data.rules.length) {
            addText('ПРАВИЛА (' + data.rules.length + ')', 7.2,
                { bold: true, noWrap: true, lineFactor: 1.35, gapBefore: data.sensors.length ? 2.2 : 0 });
            data.rules.forEach(function (r) {
                addText(r, 8.0);
            });
        }
    }

    // Раскладка по вертикали (pt, сверху вниз)
    const asc = font.meta.ascent / font.meta.upem;
    const desc = font.meta.descent / font.meta.upem;
    let cursor = padY;
    items.forEach(function (it) {
        cursor += it.gapBefore || 0;
        if (it.type === 'rule') {
            it.y = cursor + 0.25;
            cursor += 0.5 + (it.gapAfter || 0);
        } else {
            it.lineH = it.size * it.lineFactor;
            it.baselineOff = (it.lineH - (asc - desc) * it.size) / 2 + asc * it.size;
            it.yTop = cursor;
            cursor += it.lineH * (it.lines ? it.lines.length : 1);
        }
    });
    const H = cursor + padY;

    // Контент страницы
    const ops = [];
    const inset = 1.1 * LABEL_MM_TO_PT;
    ops.push('q 0.55 G 0.5 w ' + labelNum(inset) + ' ' + labelNum(inset) + ' ' +
             labelNum(W - inset * 2) + ' ' + labelNum(H - inset * 2) + ' re S Q');

    items.forEach(function (it) {
        if (it.type === 'rule') {
            const y = H - it.y;
            ops.push('0.72 G 0.4 w ' + labelNum(padX) + ' ' + labelNum(y) + ' m ' +
                     labelNum(W - padX) + ' ' + labelNum(y) + ' l S');
            return;
        }
        if (it.type === 'cols') {
            const y = H - (it.yTop + it.baselineOff);
            it.parts.forEach(function (part) {
                const pw = labelTextWidth(part.text, it.size, font);
                const px = part.right ? (part.x - pw) : part.x;
                ops.push('q 0 g BT /F1 ' + labelNum(it.size) + ' Tf ' + labelNum(px) + ' ' + labelNum(y) +
                         ' Td ' + labelHexString(part.text, font) + ' Tj ET Q');
            });
            return;
        }
        const fillG = it.gray ? '0.42 g' : '0 g';
        const strokeG = it.gray ? '0.42 G' : '0 G';
        it.lines.forEach(function (line, i) {
            const baseTop = it.yTop + i * it.lineH + it.baselineOff;
            const y = H - baseTop;
            const x = it.align === 'center'
                ? (W - labelTextWidth(line, it.size, font)) / 2
                : padX;
            let op = 'q ' + fillG + ' BT /F1 ' + labelNum(it.size) + ' Tf ';
            if (it.bold) op += strokeG + ' 2 Tr ' + labelNum(it.size * 0.028) + ' w ';
            op += labelNum(x) + ' ' + labelNum(y) + ' Td ' + labelHexString(line, font) + ' Tj ET Q';
            ops.push(op);
        });
    });

    const contentStream = labelStreamPdf('', labelLatin1(ops.join('\n')));
    const fontFile = labelStreamPdf('/Length1 ' + font.ttf.length, font.ttf);
    const toUnicode = labelStreamPdf('', labelLatin1(labelBuildToUnicode(font)));
    const bbox = [font.meta.xMin, font.meta.yMin, font.meta.xMax, font.meta.yMax].join(' ');

    const objects = [
        labelLatin1('<< /Type /Catalog /Pages 2 0 R >>'),
        labelLatin1('<< /Type /Pages /Kids [3 0 R] /Count 1 >>'),
        labelLatin1('<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ' + labelNum(W) + ' ' + labelNum(H) + ']' +
            ' /Resources << /Font << /F1 8 0 R >> >> /Contents 4 0 R >>'),
        contentStream,
        labelLatin1('<< /Type /FontDescriptor /FontName /' + LABEL_FONT_ALIAS +
            ' /Flags 4 /FontBBox [' + bbox + '] /ItalicAngle 0' +
            ' /Ascent ' + font.meta.ascent + ' /Descent ' + font.meta.descent +
            ' /CapHeight ' + font.meta.capHeight + ' /StemV 80 /FontFile2 6 0 R >>'),
        fontFile,
        labelLatin1('<< /Type /Font /Subtype /CIDFontType2 /BaseFont /' + LABEL_FONT_ALIAS +
            ' /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >>' +
            ' /FontDescriptor 5 0 R /DW 1000 /W ' + labelWidthsArray(font) +
            ' /CIDToGIDMap /Identity >>'),
        labelLatin1('<< /Type /Font /Subtype /Type0 /BaseFont /' + LABEL_FONT_ALIAS +
            ' /Encoding /Identity-H /DescendantFonts [7 0 R] /ToUnicode 9 0 R >>'),
        toUnicode
    ];
    return labelBuildPdf(objects);
}

// --- Кнопка «Этикетка» на вкладке «Конфиг» ---

async function downloadLabelPdf() {
    try {
        const results = await Promise.all([loadLabelFont(), getLabelData()]);
        const font = results[0], data = results[1];
        const pdf = buildLabelPdf(data, font);

        const dev = sanitizeFileName(data.deviceName) || 'esp8266';
        const fwFile = data.fwShort ? ('v' + data.fwShort + (data.fwBuild ? '-' + data.fwBuild : '')) : '';
        const blob = new Blob([pdf], { type: 'application/pdf' });
        const url = URL.createObjectURL(blob);
        const a = document.createElement('a');
        a.href = url;
        a.download = 'label_' + dev + (fwFile ? '_' + sanitizeFileName(fwFile) : '') + '.pdf';
        document.body.appendChild(a);
        a.click();
        a.remove();
        setTimeout(function () { URL.revokeObjectURL(url); }, 2000);
    } catch (e) {
        console.error(e);
        alert('Ошибка генерации этикетки: ' + (e && e.message ? e.message : e));
    }
}
)rawliteral";
