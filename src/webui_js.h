#pragma once

const char WEBUI_JS[] PROGMEM = R"rawliteral(
  const pinNames = {16:"D0", 5:"D1", 4:"D2", 0:"D3", 2:"D4", 14:"D5", 12:"D6", 13:"D7"};
        let channels = [];
        let rules = [];
        let sensorNames = [];
        let availableSensors = [];
        let sensorTypes = [];
        let editChannelIndex = -1;
        let editRuleIndex = -1;
        let wifiSsid = '';
        let wifiPass = '';

        // --- Уведомления (Toast) ---
        function showNotification(msg, showRebootBtn) {
            const container = document.getElementById('toastContainer');
            if (showRebootBtn) container.innerHTML = '';
            const toast = document.createElement('div');
            toast.className = 'toast info';
            let html = `<span class="toast-msg">${msg}</span>`;
            if (showRebootBtn) html += `<button class="toast-btn" onclick="rebootDevice()">🔄 Перезагрузить</button>`;
            html += `<button class="toast-close" onclick="dismissToast(this)">✕</button>`;
            toast.innerHTML = html;
            container.appendChild(toast);
            if (!showRebootBtn) {
                setTimeout(() => {
                    if (toast.parentNode) {
                        toast.style.animation = 'toastOut 0.3s ease';
                        setTimeout(() => { if (toast.parentNode) toast.remove(); }, 300);
                    }
                }, 5000);
            }
        }

        function dismissToast(btn) {
            const toast = btn.closest('.toast');
            if (toast) { toast.style.animation = 'toastOut 0.3s ease'; setTimeout(() => { if (toast.parentNode) toast.remove(); }, 300); }
        }

        // --- СБОР ПОЛНОГО КОНФИГА (для сохранения) ---
        function getFullConfig() {
            return {
                channels, rules, sensorNames,
                deviceName: document.getElementById('deviceName').value.trim(),
                serverUrl: document.getElementById('serverUrl').value.trim(),
                period: parseInt(document.getElementById('periodSelect').value) || 0,
                ssid: document.getElementById('wifiSsid').value.trim(),
                pass: document.getElementById('wifiPass').value,
                // --- MQTT ---
                mqttEnabled: document.getElementById('mqttEnabled').checked,
                mqttServer: document.getElementById('mqttServer').value.trim(),
                mqttPort: parseInt(document.getElementById('mqttPort').value) || 1883,
                mqttUser: document.getElementById('mqttUser').value.trim(),
                mqttPass: document.getElementById('mqttPass').value,
                mqttTempPeriod: parseInt(document.getElementById('mqttTempPeriod').value) || 30
            };
        }

        // --- Фильтрация списка пинов (скрытие занятых) ---
        function populatePinDropdown() {
            const select = document.getElementById('newPin');
            const usedPins = channels.map(c => c.pin);
            if (editChannelIndex >= 0) {
                const curPin = channels[editChannelIndex].pin;
                const idx = usedPins.indexOf(curPin);
                if (idx >= 0) usedPins.splice(idx, 1);
            }
            const oldPh = document.getElementById('newPinPlaceholder');
            if (oldPh) oldPh.remove();
            
            let anyVisible = false;
            for (let opt of select.options) {
                const val = parseInt(opt.value);
                if (isNaN(val)) continue;
                const isUsed = usedPins.includes(val);
                opt.disabled = isUsed;
                opt.style.display = isUsed ? 'none' : '';
                if (isUsed && opt.selected) opt.selected = false;
                if (!isUsed) anyVisible = true;
            }
            if (!anyVisible && editChannelIndex < 0) {
                const ph = document.createElement('option');
                ph.value = '';
                ph.disabled = true;
                ph.selected = true;
                ph.textContent = '— Все пины заняты —';
                ph.id = 'newPinPlaceholder';
                select.insertBefore(ph, select.firstChild);
            }
        }

        // --- Переключение вкладок ---
        function switchTab(btn, name) {
            document.querySelectorAll('.tabs button').forEach(b => b.classList.remove('active'));
            btn.classList.add('active');
            document.querySelectorAll('.tab-content').forEach(t => t.classList.remove('active'));
            document.getElementById('tab' + name.charAt(0).toUpperCase() + name.slice(1)).classList.add('active');
            if (name === 'sensorsTab') populateSensorRomDropdown();
        }

        function getSensorName(rom) {
            const found = sensorNames.find(sn => sn.rom === rom);
            return found ? found.name : '';
        }

        // --- Метаданные датчиков из реестра прошивки (kind/unit), без анализа суффиксов id ---
        function sensorLabel(type) {
            const t = sensorTypes.find(x => x.type === type);
            return t ? t.label : (type || '');
        }

        function unitByKind(kind) {
            return kind === 'hum' ? '%' : '°C';
        }

        function sensorMeta(rom) {
            return availableSensors.find(s => s.rom === rom) || null;
        }

        function sensorUnit(rom) {
            const m = sensorMeta(rom);
            return (m && m.unit) ? m.unit : '';
        }

        function sensorKind(rom, fallback) {
            const m = sensorMeta(rom);
            return (m && m.kind) ? m.kind : (fallback || 'temp');
        }

        function populateSensorRomDropdown() {
            const sel = document.getElementById('newSensorRom');
            if (sel && sel.disabled) return;
            const currentRoms = sensorNames.map(sn => sn.rom);
            const available = availableSensors.filter(s => !currentRoms.includes(s.rom));
            sel.innerHTML = '';
            if (available.length === 0) {
                sel.innerHTML = '<option value="">— Нет датчиков —</option>';
            } else {
                available.forEach(s => {
                    const label = getSensorName(s.rom) ? getSensorName(s.rom) + ' (' + s.rom + ')' : s.rom;
                    sel.innerHTML += `<option value="${s.rom}">${label}</option>`;
                });
            }
            renderSensorNames();
        }

        function renderSensorNames() {
            const tbody = document.querySelector('#sensorNamesTable tbody');
            tbody.innerHTML = '';
            sensorNames.forEach((sn, i) => {
                const offsetStr = sn.offset > 0 ? '+' + Number(sn.offset).toFixed(1) : Number(sn.offset).toFixed(1);
                tbody.innerHTML += `<tr>
                    <td style="font-family:monospace;font-size:12px;">${sn.rom}</td>
                    <td>${sn.name}</td>
                    <td><b>${offsetStr}</b></td>
                    <td>
                        <button class="edit" onclick="openSensorForm('${sn.rom}')">Изменить</button>
                        <button class="del" onclick="removeSensorName(${i})">Удалить</button>
                    </td>
                </tr>`;
            });
            if (sensorNames.length === 0) {
                tbody.innerHTML = '<tr><td colspan="4" style="text-align:center;color:#888;">Имена не заданы</td></tr>';
            }
        }

        function openSensorForm(rom) {
            document.getElementById('sensorForm').style.display = 'block';
            document.getElementById('addSensorBtn').style.display = 'none';
            document.getElementById('sensorFormTitle').textContent = rom ? 'Изменение датчика' : 'Добавление датчика';
            const sel = document.getElementById('newSensorRom');
            const currentRoms = sensorNames.map(sn => sn.rom);
            let available = availableSensors.filter(s => !currentRoms.includes(s.rom) || s.rom === rom);
            if (rom && !available.some(s => s.rom === rom)) available.push({ rom });
            sel.innerHTML = '';
            if (available.length === 0) {
                sel.innerHTML = '<option value="">— Нет датчиков —</option>';
            } else {
                available.forEach(s => {
                    const label = getSensorName(s.rom) ? getSensorName(s.rom) + ' (' + s.rom + ')' : s.rom;
                    sel.innerHTML += `<option value="${s.rom}">${label}</option>`;
                });
            }
            if (rom) {
                const sn = sensorNames.find(x => x.rom === rom);
                sel.value = rom;
                sel.disabled = true;
                document.getElementById('newSensorName').value = sn ? sn.name : '';
                document.getElementById('newSensorOffset').value = sn ? sn.offset : 0.0;
            } else {
                sel.disabled = false;
                document.getElementById('newSensorName').value = '';
                document.getElementById('newSensorOffset').value = '0.0';
            }
        }

        function closeSensorForm() {
            const form = document.getElementById('sensorForm');
            if (form) form.style.display = 'none';
            const btn = document.getElementById('addSensorBtn');
            if (btn) btn.style.display = 'block';
            const sel = document.getElementById('newSensorRom');
            if (sel) sel.disabled = false;
            populateSensorRomDropdown();
        }

        function saveSensorName() {
            const rom = document.getElementById('newSensorRom').value;
            const name = document.getElementById('newSensorName').value.trim();
            const offset = parseFloat(document.getElementById('newSensorOffset').value) || 0.0;
            if (!rom) { alert('Нет доступных датчиков!'); return; }
            if (!name) { alert('Введите имя датчика!'); return; }
            const existing = sensorNames.findIndex(sn => sn.rom === rom);
            let action = 'добавлено';
            if (existing >= 0) {
                sensorNames[existing].name = name;
                sensorNames[existing].offset = offset;
                action = 'обновлено';
            } else {
                sensorNames.push({ rom, name, offset });
            }
            closeSensorForm();
            renderTables();
            updateExamplePayload();
            silentSave();
            showNotification('Имя датчика ' + action);
        }

        function removeSensorName(i) {
            const rom = sensorNames[i].rom;
            sensorNames.splice(i, 1);
            const form = document.getElementById('sensorForm');
            if (form && form.style.display === 'block' && document.getElementById('newSensorRom').value === rom) {
                closeSensorForm();
            } else {
                populateSensorRomDropdown();
            }
            renderTables();
            updateExamplePayload();
            silentSave();
            showNotification('Имя датчика удалено');
        }

        async function loadConfig() {
            const res = await fetch('/api/config');
            const data = await res.json();
            channels = data.channels || [];
            rules = data.rules || [];
            sensorNames = data.sensorNames || [];
            if (data.deviceName) { document.getElementById('deviceName').value = data.deviceName; document.getElementById('deviceNameDisplay').textContent = '— ' + data.deviceName; }
            if (data.serverUrl) document.getElementById('serverUrl').value = data.serverUrl;
            if (data.period !== undefined) document.getElementById('periodSelect').value = data.period;
            if (data.ssid) { wifiSsid = data.ssid; document.getElementById('wifiSsid').value = data.ssid; }
            if (data.pass) { wifiPass = data.pass; document.getElementById('wifiPass').value = data.pass; }
            
            // --- MQTT ---
            if (data.mqttEnabled !== undefined) document.getElementById('mqttEnabled').checked = data.mqttEnabled;
            if (data.mqttServer) document.getElementById('mqttServer').value = data.mqttServer;
            if (data.mqttPort) document.getElementById('mqttPort').value = data.mqttPort;
            if (data.mqttUser) document.getElementById('mqttUser').value = data.mqttUser;
            if (data.mqttPass) document.getElementById('mqttPass').value = data.mqttPass;
            if (data.mqttTempPeriod !== undefined) document.getElementById('mqttTempPeriod').value = data.mqttTempPeriod;

            renderTables();
            populatePinDropdown();
            updateExamplePayload();
        }

        async function saveMqttSettings() {
            const config = getFullConfig();
            try {
                const res = await fetch('/api/config', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify(config)
                });
                if (res.ok) showNotification('Настройки MQTT сохранены. Перезагрузка...', true);
                else alert('Ошибка: ' + await res.text());
            } catch (e) { console.error(e); }
        }

        function updateExamplePayload() {
            const sensorList = [];
            channels.filter(c => c.type !== 'sensor').forEach(c => {
                const id = pinNames[c.pin] || 'D' + c.pin;
                sensorList.push({ id, value: 0 });
            });
            availableSensors.forEach(s => {
                const sn = sensorNames.find(n => n.rom === s.rom);
                sensorList.push({ id: sn ? sn.rom : s.rom, value: (parseFloat(s.t) || 0).toFixed(2) });
            });
            const payload = {
                sensors: sensorList,
                rules: rules.map(r => ({
                    id: r.id,
                    enabled: r.enabled ? 1 : 0,
                    triggered: (r.active || false) ? 1 : 0
                }))
            };
            document.getElementById('examplePayload').textContent = JSON.stringify(payload, null, 2);
        }

        async function testTelemetry() {
            const log = document.getElementById('telemetryLog');
            try {
                const res = await fetch('/api/telemetry/send', { method: 'POST' });
                const data = await res.json();
                const time = new Date().toLocaleTimeString();
                const respText = data.response || '';
                const short = respText.length <= 140;
                const escaped = respText.replace(/</g,'&lt;').replace(/>/g,'&gt;');
                const respHtml = short
                    ? '<span style="font-size:11px;color:#666;display:block;">' + escaped + '</span>'
                    : '<details style="margin-top:3px;"><summary style="cursor:pointer;font-size:11px;">Подробнее</summary><pre style="background:#e9ecef;padding:6px;border-radius:4px;font-size:11px;margin:4px 0 0 0;white-space:pre-wrap;word-break:break-all;">' + escaped + '</pre></details>';
                if (data.status === 'ok') {
                    log.innerHTML = '<div style="color:#28a745;margin-bottom:6px;">[' + time + '] HTTP ' + data.httpCode + ' — OK' + respHtml + '</div>' + log.innerHTML;
                    showNotification('Телеметрия отправлена успешно');
                } else {
                    const errMsg = data.error || 'HTTP ' + (data.httpCode || '') + (data.response ? ': ' + data.response : '');
                    log.innerHTML = '<div style="color:#dc3545;margin-bottom:6px;">[' + time + '] HTTP ' + (data.httpCode || '—') + ' — ' + errMsg + respHtml + '</div>' + log.innerHTML;
                    showNotification('Ошибка: ' + errMsg);
                }
            } catch(e) {
                const time = new Date().toLocaleTimeString();
                log.innerHTML = '<div style="color:#dc3545;">[' + time + '] Ошибка соединения: ' + e.message + '</div>' + log.innerHTML;
                showNotification('Ошибка соединения: ' + e.message);
            }
        }

        // Типы датчиков приходят из реестра адаптеров прошивки (/api/sensor-types)
        async function loadSensorTypes() {
            try {
                const res = await fetch('/api/sensor-types');
                sensorTypes = await res.json();
            } catch (e) {
                console.error(e);
                sensorTypes = [];
            }
            const sel = document.getElementById('newType');
            if (!sel) return;
            const current = sel.value;
            sel.innerHTML = '<option value="relay">Реле</option><option value="button">Кнопка</option>';
            sensorTypes.forEach(t => {
                sel.innerHTML += `<option value="sensor-${t.type}">Датчик (${t.label})</option>`;
            });
            if (current) sel.value = current;
        }

        async function loadSensors() {
            const res = await fetch('/api/sensors');
            availableSensors = await res.json();
            populateSensorRomDropdown();
        }

        // Кнопка «Найти» в блоке «Датчики»: принудительный рескан 1-Wire без перезагрузки
        async function rescanSensors() {
            const btn = document.getElementById('sensorRescanBtn');
            if (btn) { btn.disabled = true; btn.textContent = '⏳...'; }
            try {
                const res = await fetch('/api/sensors/rescan', { method: 'POST' });
                availableSensors = await res.json();
                populateSensorRomDropdown();
                updateStatus();
                showNotification(availableSensors.length
                    ? ('Найдено датчиков: ' + availableSensors.length)
                    : 'Датчики не найдены');
            } catch (e) {
                console.error(e);
                showNotification('Ошибка рескана: ' + e.message);
            } finally {
                if (btn) { btn.disabled = false; btn.textContent = '🔄 Найти'; }
            }
        }

        function renderTables() {
            renderSensorNames();
            channels.sort((a, b) => {
                const an = (a.name || '').toLowerCase();
                const bn = (b.name || '').toLowerCase();
                if (!an && !bn) return 0;
                if (!an) return 1;
                if (!bn) return -1;
                return an.localeCompare(bn, 'ru');
            });
            const chBody = document.querySelector('#channelsTable tbody');
            chBody.innerHTML = '';
            channels.forEach((ch, i) => {
                const typeLabel = ch.type === 'sensor'
                    ? sensorLabel(ch.sensorType)
                    : ({relay:'Реле', button:'Кнопка'}[ch.type] || ch.type);
                chBody.innerHTML += `<tr>
                    <td>
                        <div class="ch-name-line">${ch.name || '—'}</div>
                        <div class="ch-type-line">${typeLabel} &middot; ${pinNames[ch.pin] || ch.pin}</div>
                    </td>
                    <td><button class="toggle" onclick="editChannel(${i})">Изменить</button> <button class="del" onclick="removeChannel(${i})">Удалить</button></td>
                </tr>`;
            });

            const rBody = document.querySelector('#rulesTable tbody');
            rBody.innerHTML = '';
            rules.forEach((r, i) => {
                let condStr = '';
                if (r.condType === 'sensor') {
                    const combineLabel = r.combine === 'or' ? ' ИЛИ ' : '; ';
                    condStr = (r.sensors || []).map((s, idx) => {
                        const sname = getSensorName(s.rom);
                        const modeOp = s.mode ? '≤' : '≥';
                        const unit = sensorUnit(s.rom) || unitByKind(s.type || 'temp');
                        return `${sname || s.rom} ${modeOp}${Number(s.target).toFixed(1)}${unit} (h:${Number(s.hysteresis).toFixed(1)})`;
                    }).join(combineLabel);
                } else {
                    const typeLabel = r.condType === 'relay' ? 'Реле' : 'Кнопка';
                    const combineLabel = r.combine === 'or' ? ' ИЛИ ' : '; ';
                    condStr = (r.sourcePins || []).map((p, idx) => {
                        return `${typeLabel}${idx+1}: ${pinNames[p] || p}`;
                    }).join(combineLabel);
                }
                const acts = r.actuators.map(p => pinNames[p] || p).join(', ');
                const isActive = r.active || false;
                
                rBody.innerHTML += `<tr>
                    <td style="text-align:center"><div class="active-dot ${isActive ? 'on' : ''}"></div></td>
                    <td class="rule-cond-cell">
                        <div class="rname">${r.name || '—'}</div>
                        <div class="rcond">${condStr}</div>
                        <div class="r-togglers"><div class="rule-toggle ${r.enabled ? 'on' : ''}" onclick="toggleRule(${i})"></div> <span style="font-size:12px;color:#888;vertical-align:middle;">Работает</span> &middot; → ${acts}</div>
                    </td>
                    <td><button class="toggle" onclick="editRule(${i})">Изменить</button> <button class="del" onclick="removeRule(${i})">Удалить</button></td>
                </tr>`;
            });

            updateRuleSource();
            populatePinDropdown();
        }

        function updateRuleSource() {
            renderSourceRows();
            const actsDiv = document.getElementById('actuatorsList');
            actsDiv.innerHTML = '';
            channels.filter(c => c.type === 'relay').forEach(c => {
                actsDiv.innerHTML += `<label style="display:block;padding:4px 0;white-space:nowrap;"><input type="checkbox" value="${c.pin}" style="width:auto;margin:0;vertical-align:middle;"> <span style="vertical-align:middle;">${pinNames[c.pin] || c.pin}${c.name ? ` (${c.name})` : ''}</span></label>`;
            });
        }

        let currentSourceCount = 1;

        function renderSourceRows(savedValues) {
            const type = document.getElementById('ruleCondType').value;
            const container = document.getElementById('sourceRows');
            const saved = savedValues || collectSourceRowValues();
            const isSensor = type === 'sensor';
            const addLabel = isSensor ? 'датчик' : (type === 'button' ? 'кнопку' : 'реле');

            let html = '';
            for (let i = 0; i < saved.length; i++) {
                const srcVal = saved[i] ? saved[i].source : '';
                const srcKind = (saved[i] && saved[i].type) ? saved[i].type : 'temp';
                const unit = isSensor ? (sensorUnit(srcVal) || unitByKind(srcKind)) : '';
                const targetLabel = 'Цель ' + unit;
                const hystLabel = 'Гистерезис ' + unit;
                html += `<div class="row source-row" data-idx="${i}">
                    <div class="col"><select id="srcSel${i}" class="src-sel" onchange="updateSensorLabels(${i})"></select></div>
                    ${isSensor ? `
                    <div class="col" style="flex:0.5;"><input type="number" id="srcTarget${i}" class="src-target" placeholder="${targetLabel}" step="0.1"></div>
                    <div class="col" style="flex:0.5;"><input type="number" id="srcHyst${i}" class="src-hyst" placeholder="${hystLabel}" step="0.1" value="0.5"></div>
                    <div class="col" style="flex:0.3;"><select id="srcMode${i}" class="src-mode">
                        <option value="true">≤</option>
                        <option value="false">≥</option>
                    </select></div>` : ''}
                    <div class="col" style="flex:0.15;">
                        ${i > 0 ? `<button class="del" style="width:auto;padding:4px 8px;margin:0;font-size:12px;" onclick="removeSourceRow(${i})">✕</button>` : ''}
                    </div>
                </div>`;
            }
            if (saved.length < 3) {
                html += `<div style="text-align:right;margin-top:4px;"><button onclick="addSourceRow()" style="background:#17a2b8;font-size:13px;width:auto;padding:5px 12px;">+ Добавить ${addLabel}</button></div>`;
            }
            container.innerHTML = html;

            for (let i = 0; i < saved.length; i++) {
                const s = saved[i] || { source: '', target: '', hyst: '0.5', mode: 'true' };
                const sel = document.getElementById(`srcSel${i}`);
                sel.innerHTML = `<option value="">— выберите ${addLabel} —</option>`;
                if (isSensor) {
                    availableSensors.forEach(sn => {
                        const sname = getSensorName(sn.rom) || sn.rom;
                        sel.innerHTML += `<option value="${sn.rom}">${sname} (${sn.t}${sn.unit || ''})</option>`;
                    });
                } else {
                    channels.filter(c => c.type === type).forEach(c => {
                        const label = pinNames[c.pin] || c.pin;
                        sel.innerHTML += `<option value="${c.pin}">${label}${c.name ? ` (${c.name})` : ''}</option>`;
                    });
                }
                if (s.source !== undefined && s.source !== '') {
                    for (let opt of sel.options) {
                        if (opt.value === String(s.source)) { opt.selected = true; break; }
                    }
                }
                if (isSensor) {
                    const tInp = document.getElementById(`srcTarget${i}`);
                    const hInp = document.getElementById(`srcHyst${i}`);
                    const mSel = document.getElementById(`srcMode${i}`);
                    if (tInp) tInp.value = s.target;
                    if (hInp) hInp.value = s.hyst;
                    if (mSel) mSel.value = s.mode;
                }
            }
        }

        function updateSensorLabels(idx) {
            const sel = document.getElementById(`srcSel${idx}`);
            if (!sel) return;
            const unit = sensorUnit(sel.value) || '°C';
            const tInp = document.getElementById(`srcTarget${idx}`);
            const hInp = document.getElementById(`srcHyst${idx}`);
            if (tInp) tInp.placeholder = 'Цель ' + unit;
            if (hInp) hInp.placeholder = 'Гистерезис ' + unit;
        }

        function getSensorTypeByRom(rom) {
            return sensorKind(rom, 'temp');
        }

        function collectSourceRowValues() {
            const type = document.getElementById('ruleCondType').value;
            const isSensor = type === 'sensor';
            const saved = [];
            for (let i = 0; i < currentSourceCount; i++) {
                const sel = document.getElementById(`srcSel${i}`);
                if (isSensor) {
                    const tEl = document.getElementById(`srcTarget${i}`);
                    const hEl = document.getElementById(`srcHyst${i}`);
                    const mEl = document.getElementById(`srcMode${i}`);
                    const rom = sel ? sel.value : '';
                    saved.push({
                        source: rom,
                        target: tEl ? tEl.value : '',
                        hyst: hEl ? hEl.value : '0.5',
                        mode: mEl ? mEl.value : 'true',
                        type: getSensorTypeByRom(rom)
                    });
                } else {
                    saved.push({ source: sel ? sel.value : '' });
                }
            }
            return saved;
        }

        function addSourceRow() {
            if (currentSourceCount < 3) {
                const saved = collectSourceRowValues();
                const obj = document.getElementById('ruleCondType').value === 'sensor'
                    ? { source: '', target: '', hyst: '0.5', mode: 'true', type: 'temp' }
                    : { source: '' };
                saved.push(obj);
                currentSourceCount = saved.length;
                renderSourceRows(saved);
            }
        }

        function removeSourceRow(idx) {
            if (currentSourceCount > 1) {
                const saved = collectSourceRowValues();
                saved.splice(idx, 1);
                currentSourceCount = saved.length;
                renderSourceRows(saved);
            }
        }

        function editChannel(i) {
            editChannelIndex = i;
            const ch = channels[i];
            // Формируем правильный value для select: "sensor-dht11" / "sensor-ds18b20" / "relay" / "button"
            const typeVal = ch.type === 'sensor' ? (ch.type + '-' + (ch.sensorType || 'ds18b20')) : ch.type;
            document.getElementById('newType').value = typeVal;
            document.getElementById('newPin').value = ch.pin;
            document.getElementById('newName').value = ch.name || '';
            document.getElementById('addChannelBtn').textContent = 'Обновить';
            populatePinDropdown();
        }

        function addChannel() {
            const rawType = document.getElementById('newType').value;
            const pin = parseInt(document.getElementById('newPin').value);
            const name = document.getElementById('newName').value.trim();
            
            // Парсим type: "sensor-dht11" → { type: "sensor", sensorType: "dht11" }
            let type = rawType;
            let sensorType = 'ds18b20';
            if (rawType.startsWith('sensor-')) {
                type = 'sensor';
                sensorType = rawType.substring(7); // "dht11" или "dht22" или "ds18b20"
            }
            
            if (editChannelIndex >= 0) {
                channels[editChannelIndex].type = type;
                channels[editChannelIndex].pin = pin;
                channels[editChannelIndex].name = name;
                channels[editChannelIndex].sensorType = sensorType;
                editChannelIndex = -1;
                document.getElementById('addChannelBtn').textContent = 'Добавить';
                renderTables();
                silentSave();
                showNotification('Канал обновлён. Для применения изменений нужна перезагрузка.', true);
                return;
            }
            
            if (channels.some(c => c.pin === pin)) { alert('Пин занят!'); return; }
            channels.push({ type, pin, name, sensorType });
            renderTables();
            silentSave();
            showNotification('Канал «' + name + '» добавлен. Для инициализации пина нужна перезагрузка.', true);
        }

        function removeChannel(i) { if (confirm('Удалить канал?')) { channels.splice(i, 1); renderTables(); silentSave(); showNotification('Канал удалён. Для применения нужна перезагрузка.', true); } }
        
        function toggleRule(i) {
            rules[i].enabled = !rules[i].enabled;
            renderTables();
            silentSave();
        }
        
        function removeRule(i) { if (confirm('Удалить правило?')) { rules.splice(i, 1); renderTables(); silentSave(); showNotification('Правило удалено'); } }

        function openRuleForm() {
            const form = document.getElementById('ruleForm');
            if (form) form.style.display = 'block';
            const addBtn = document.getElementById('rulesAddBtn');
            if (addBtn) addBtn.style.display = 'none';
            document.getElementById('ruleFormTitle').textContent = 'Добавить правило';
            document.getElementById('addRuleBtn').textContent = 'Добавить правило';
        }

        function closeRuleForm() {
            editRuleIndex = -1;
            resetRuleForm();
        }

        function editRule(i) {
            document.getElementById('ruleForm').style.display = 'block';
            document.getElementById('rulesAddBtn').style.display = 'none';
            document.getElementById('ruleFormTitle').textContent = 'Изменение правила';
            editRuleIndex = i;
            const r = rules[i];
            document.getElementById('ruleName').value = r.name || '';
            document.getElementById('ruleCondType').value = r.condType || 'sensor';
            document.getElementById('ruleCombine').value = r.combine || 'and';
            document.getElementById('ruleEnabled').checked = r.enabled;

            if ((r.condType || 'sensor') === 'sensor') {
                const sensors = r.sensors || [];
                currentSourceCount = Math.min(Math.max(sensors.length, 1), 3);
                // Формируем saved с type для правильного рендеринга
                const saved = sensors.map(sc => ({
                    source: sc.rom,
                    target: sc.target,
                    hyst: sc.hysteresis,
                    mode: sc.mode ? 'true' : 'false',
                    type: sc.type || 'temp'
                }));
                updateRuleSource(saved);
            } else {
                const pins = r.sourcePins || [];
                currentSourceCount = Math.min(Math.max(pins.length, 1), 3);
                updateRuleSource();
            }

            setTimeout(() => {
                const type = r.condType || 'sensor';
                const isSensor = type === 'sensor';
                for (let i = 0; i < currentSourceCount; i++) {
                    const sel = document.getElementById(`srcSel${i}`);
                    const sourceVal = isSensor ? (r.sensors || [])[i]?.rom : (r.sourcePins || [])[i];
                    if (sel && sourceVal !== undefined) {
                        for (let opt of sel.options) {
                            if (opt.value === String(sourceVal)) { opt.selected = true; break; }
                        }
                    }
                    if (isSensor) {
                        const sc = (r.sensors || [])[i];
                        if (!sc) continue;
                        const tInp = document.getElementById(`srcTarget${i}`);
                        const hInp = document.getElementById(`srcHyst${i}`);
                        const mSel = document.getElementById(`srcMode${i}`);
                        if (tInp) tInp.value = sc.target;
                        if (hInp) hInp.value = sc.hysteresis || 0.5;
                        if (mSel) mSel.value = sc.mode ? 'true' : 'false';
                    }
                }
                document.querySelectorAll('#actuatorsList input').forEach(cb => {
                    cb.checked = r.actuators.includes(parseInt(cb.value));
                });
            }, 0);

            document.getElementById('addRuleBtn').textContent = 'Обновить правило';
        }

        function addRule() {
            const name = document.getElementById('ruleName').value.trim();
            const type = document.getElementById('ruleCondType').value;
            const acts = [];
            document.querySelectorAll('#actuatorsList input:checked').forEach(cb => {
                acts.push(parseInt(cb.value));
            });
            
            if (acts.length === 0) { alert("Выберите хотя бы одно реле!"); return; }
            
            const enabled = document.getElementById('ruleEnabled').checked;
            const combine = document.getElementById('ruleCombine').value;
            const rows = collectSourceRowValues();
            
            if (type === 'sensor') {
                const sensors = [];
                for (let i = 0; i < rows.length; i++) {
                    const row = rows[i];
                    if (!row.source) { alert(`Выберите датчик в строке ${i+1}!`); return; }
                    sensors.push({
                        rom: row.source,
                        target: parseFloat(row.target) || 0,
                        hysteresis: parseFloat(row.hyst) || 0.5,
                        mode: row.mode === 'true',
                        type: row.type || 'temp'
                    });
                }
                if (sensors.length === 0) { alert("Добавьте хотя бы один датчик!"); return; }

                if (editRuleIndex >= 0) {
                    rules[editRuleIndex].name = name;
                    rules[editRuleIndex].condType = type;
                    rules[editRuleIndex].combine = combine;
                    rules[editRuleIndex].sensors = sensors;
                    rules[editRuleIndex].sourcePins = [];
                    rules[editRuleIndex].actuators = acts;
                    rules[editRuleIndex].enabled = enabled;
                    editRuleIndex = -1;
                    document.getElementById('addRuleBtn').textContent = 'Добавить правило';
                    renderTables(); silentSave(); resetRuleForm();
                    showNotification('Правило обновлено');
                    return;
                }
                
                const id = Math.random().toString(16).substr(2, 8);
                rules.push({ id, name, enabled, condType: type, combine, sensors, sourcePins: [], actuators: acts });
            } else {
                const sourcePins = [];
                for (let i = 0; i < rows.length; i++) {
                    const row = rows[i];
                    if (!row.source) { alert(`Выберите ${type === 'button' ? 'кнопку' : 'реле'} в строке ${i+1}!`); return; }
                    sourcePins.push(parseInt(row.source));
                }
                if (sourcePins.length === 0) { alert("Добавьте хотя бы один источник!"); return; }

                if (editRuleIndex >= 0) {
                    rules[editRuleIndex].name = name;
                    rules[editRuleIndex].condType = type;
                    rules[editRuleIndex].combine = combine;
                    rules[editRuleIndex].sourcePins = sourcePins;
                    rules[editRuleIndex].sensors = [];
                    rules[editRuleIndex].actuators = acts;
                    rules[editRuleIndex].enabled = enabled;
                    editRuleIndex = -1;
                    document.getElementById('addRuleBtn').textContent = 'Добавить правило';
                    renderTables(); silentSave(); resetRuleForm();
                    showNotification('Правило обновлено');
                    return;
                }
                
                const id = Math.random().toString(16).substr(2, 8);
                rules.push({ id, name, enabled, condType: type, combine, sensors: [], sourcePins, actuators: acts });
            }
            
            renderTables();
            silentSave();
            resetRuleForm();
            showNotification('Правило «' + name + '» сохранено');
        }

        function resetRuleForm() {
            document.getElementById('ruleName').value = '';
            document.getElementById('ruleEnabled').checked = true;
            document.getElementById('ruleCombine').value = 'and';
            document.querySelectorAll('#actuatorsList input').forEach(cb => cb.checked = false);
            currentSourceCount = 1;
            document.getElementById('ruleCondType').value = 'sensor';
            updateRuleSource();
            scrollToRules();
            const form = document.getElementById('ruleForm');
            if (form) form.style.display = 'none';
            const addBtn = document.getElementById('rulesAddBtn');
            if (addBtn) addBtn.style.display = 'block';
        }

        function scrollToRules() {
            const rulesTable = document.getElementById('rulesTable');
            if (rulesTable) rulesTable.scrollIntoView({ behavior: 'smooth', block: 'start' });
        }

        async function silentSave() {
            const config = getFullConfig();
            try {
                const res = await fetch('/api/config', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify(config)
                });
                if (!res.ok) console.warn('silentSave error:', await res.text());
            } catch (e) { console.error(e); }
        }

        async function saveWifiSettings() {
            if (!confirm('Сохранение настроек сети вызовет перезагрузку устройства. Продолжить?')) return;
            const config = getFullConfig();
            
            // Если меняем Wi-Fi — отправляем через форму (браузер сам отобразит HTML-редирект)
            const currentSsid = document.getElementById('wifiSsid').getAttribute('data-original') || wifiSsid;
            if (config.ssid && config.ssid !== currentSsid) {
                const form = document.createElement('form');
                form.method = 'POST';
                form.action = '/api/config';
                form.style.display = 'none';
                const input = document.createElement('input');
                input.type = 'hidden';
                input.name = 'plain';
                input.value = JSON.stringify(config);
                form.appendChild(input);
                document.body.appendChild(form);
                form.submit();
                // После submit браузер заменит страницу на ответ сервера
                return;
            }
            
            // Если Wi-Fi не меняли — обычный fetch
            try {
                const res = await fetch('/api/config', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify(config)
                });
                const contentType = res.headers.get('content-type') || '';
                if (contentType.includes('text/html')) {
                    const html = await res.text();
                    document.open();
                    document.write(html);
                    document.close();
                } else if (res.ok) {
                    const data = await res.json();
                    if (data.status === 'wifi_error') {
                        showNotification('❌ Не удалось подключиться к сети. Проверьте настройки.', false);
                    } else {
                        showNotification('Настройки сохранены.', false);
                    }
                } else {
                    alert('Ошибка: ' + await res.text());
                }
            } catch (e) { console.error(e); }
        }

        async function saveTelemetrySettings() {
            const config = getFullConfig();
            try {
                const res = await fetch('/api/config', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify(config)
                });
                if (res.ok) showNotification('Настройки телеметрии сохранены');
                else alert('Ошибка: ' + await res.text());
            } catch (e) { console.error(e); }
        }

        function showRebootCountdown(msg) {
            const container = document.getElementById('toastContainer');
            container.innerHTML = '';
            const toast = document.createElement('div');
            toast.className = 'toast warning';
            toast.innerHTML = '<span class="toast-msg">' + msg + ' <b id="rebootCountdown">15</b> сек</span>';
            container.appendChild(toast);
            let countdown = 15;
            const interval = setInterval(() => {
                countdown--;
                const el = document.getElementById('rebootCountdown');
                if (el) el.textContent = countdown;
                if (countdown <= 0) {
                    clearInterval(interval);
                    location.reload();
                }
            }, 1000);
        }

        async function rebootDevice() {
            try {
                await fetch('/api/restart', { method: 'POST' });
            } catch (e) { /* Игнорируем — сервер уже перезагружается */ }
            showRebootCountdown('⏳ Перезагрузка...');
        }

        async function uploadFirmware() {
            const input = document.getElementById('firmwareFileInput');
            const file = input.files && input.files[0];
            if (!file) { alert('Выберите файл прошивки (.bin)!'); return; }

            const sizeMB = (file.size / 1048576).toFixed(2);
            if (!confirm('Обновить прошивку файлом «' + file.name + '» (' + sizeMB + ' МБ)?\nУстройство будет перезагружено. Продолжить?')) return;

            const btn = document.getElementById('fwUploadBtn');
            const status = document.getElementById('fwStatus');
            btn.disabled = true;
            status.className = 'fw-status uploading';
            status.textContent = '⏳ Загрузка... не закрывайте страницу и не отключайте питание';

            const fd = new FormData();
            fd.append('firmware', file, file.name);

            try {
                const res = await fetch('/update', { method: 'POST', body: fd });
                const bodyText = await res.text();

                if (bodyText.toLowerCase().indexOf('error') !== -1) {
                    status.className = 'fw-status error';
                    status.textContent = '❌ Ошибка обновления: ' + bodyText;
                    btn.disabled = false;
                    return;
                }

                status.className = 'fw-status ok';
                status.textContent = '✅ Прошивка установлена!';
                showRebootCountdown('✅ Прошивка установлена! Перезагрузка...');
            } catch (e) {
                if (e instanceof TypeError) {
                    status.className = 'fw-status ok';
                    status.textContent = '✅ Прошивка загружена, устройство перезагружается...';
                    showRebootCountdown('✅ Прошивка загружена! Перезагрузка...');
                } else {
                    status.className = 'fw-status error';
                    status.textContent = '❌ Ошибка сети: ' + e.message;
                    btn.disabled = false;
                }
            }
        }

        // Безопасное имя файла: убираем запрещённые символы и пробелы
        function sanitizeFileName(s) {
            return String(s || '').trim()
                .replace(/[\\/:*?"<>|\s]+/g, '_')
                .replace(/_+/g, '_')
                .replace(/^_+|_+$/g, '');
        }

        async function downloadConfig() {
            const res = await fetch('/api/config');
            const data = await res.json();

            // Версия прошивки (с датой сборки) и MAC — из /api/status
            let fw = '';
            let mac = '';
            try {
                const st = await (await fetch('/api/status')).json();
                fw = st.fw ? (st.fw + (st.fwBuild ? '-' + st.fwBuild : '')) : '';
                mac = String(st.mac || '').replace(/:/g, '').toLowerCase();
            } catch (e) { console.error(e); }

            // Имя устройства; если не задано — MAC
            const dev = sanitizeFileName(data.deviceName) || (mac || 'esp8266');

            const blob = new Blob([JSON.stringify(data, null, 2)], { type: 'application/json' });
            const url = URL.createObjectURL(blob);
            const a = document.createElement('a');
            a.href = url;
            a.download = 'esp_config_' + dev + (fw ? '_' + fw : '') + '.json';
            a.click();
            URL.revokeObjectURL(url);
        }

        async function uploadConfig() {
            const fileInput = document.getElementById('configFileInput');
            if (!fileInput.files.length) { alert("Выберите файл конфигурации!"); return; }
            const file = fileInput.files[0];
            const text = await file.text();
            try {
                const config = JSON.parse(text);
                
                // Жёстко требуем все поля. Если нет — ошибка валидации.
                const res = await fetch('/api/config', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify({
                        channels: config.channels,
                        rules: config.rules,
                        sensorNames: config.sensorNames,
                        deviceName: config.deviceName,
                        serverUrl: config.serverUrl,
                        period: config.period,
                        ssid: config.ssid,
                        pass: config.pass,
                        mqttEnabled: config.mqttEnabled,
                        mqttServer: config.mqttServer,
                        mqttPort: config.mqttPort,
                        mqttUser: config.mqttUser,
                        mqttPass: config.mqttPass,
                        mqttTempPeriod: config.mqttTempPeriod
                    })
                });
                if (res.ok) alert("Конфиг загружен! Перезагрузка...");
                else alert("Ошибка: " + await res.text());
            } catch (e) {
                alert("Ошибка парсинга JSON: " + e.message);
            }
        }

        let statusInFlight = false;

        async function updateStatus() {
            if (statusInFlight) return; // предыдущий запрос ещё выполняется — не копим очередь
            statusInFlight = true;
            const ctrl = new AbortController();
            const abortTimer = setTimeout(() => ctrl.abort(), 3500);
            try {
                const res = await fetch('/api/status', { signal: ctrl.signal });
                const data = await res.json();

                if (data.fw) document.getElementById('fwVersion').value = data.fwFull || (data.fw + (data.fwBuild ? ' (' + data.fwBuild + ')' : ''));

                if (data.rules) {
                    data.rules.forEach((r, i) => {
                        if (rules[i]) rules[i].active = r.active;
                    });
                    document.querySelectorAll('.active-dot').forEach((dot, i) => {
                        dot.className = 'active-dot ' + (rules[i]?.active ? 'on' : '');
                    });
                }

                let html = '';
                data.relays.forEach(r => {
                    const label = pinNames[r.pin] || r.pin;
                    const dotClass = r.state ? 'status-dot on' : 'status-dot off';
                    html += `<div class="status-item">
                        <span><span class="${dotClass}"></span>${label}${r.name ? ` (${r.name})` : ''}</span>
                        <button class="toggle" onclick="toggleRelay(${r.pin}, ${!r.state})">Перекл</button>
                    </div>`;
                });
                document.getElementById('relayStatus').innerHTML = html || '<i>Нет реле</i>';

                html = '';
                data.buttons.forEach(b => {
                    const label = pinNames[b.pin] || b.pin;
                    const dotClass = b.pressed ? 'status-dot on' : 'status-dot off';
                    html += `<div class="status-item"><span><span class="${dotClass}"></span>${label}${b.name ? ` (${b.name})` : ''}</span></div>`;
                });
                document.getElementById('buttonStatus').innerHTML = html || '<i>Нет кнопок</i>';

                html = '';
                data.sensors.sort((a, b) => (a.name || a.id).localeCompare(b.name || b.id, 'ru'));
                data.sensors.forEach(s => {
                    const sname = s.name || '';
                    const unit = s.unit || '°C';
                    const val = s.t;
                    if (sname) {
                        html += `<div class="status-item"><span><b>${sname}</b><br><span style="font-size:11px;color:#999;font-family:monospace;">${s.id}</span>: ${val}${unit}</span></div>`;
                    } else {
                        html += `<div class="status-item"><span><b>${s.id}</b>: ${val}${unit}</span></div>`;
                    }
                });
                document.getElementById('sensorStatus').innerHTML = html || '<i>Нет датчиков</i>';

                // Обновление блока Wi-Fi информации
                const wifiContent = document.getElementById('wifiInfoContent');
                const forgetBtn = document.getElementById('forgetWifiBtn');
                if (wifiContent) {
                    if (data.mode === 'STA') {
                        const rssi = data.rssi || -100;
                        const quality = Math.min(100, Math.max(0, 2 * (rssi + 100)));
                        const bars = rssi > -50 ? '🟢' : (rssi > -70 ? '🟡' : '🔴');
                        wifiContent.innerHTML = `<table style="width:100%;border-collapse:collapse;font-size:13px;">
                            <tr><td style="padding:4px 8px;color:#555;">Состояние</td><td style="padding:4px 8px;"><span style="color:#28a745;">✓ Подключено</span></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">Сеть (SSID)</td><td style="padding:4px 8px;"><b>${data.ssid || '—'}</b></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">IP адрес</td><td style="padding:4px 8px;"><code>${data.ip || '—'}</code></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">MAC адрес</td><td style="padding:4px 8px;"><code>${data.mac || '—'}</code></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">Шлюз</td><td style="padding:4px 8px;"><code>${data.gateway || '—'}</code></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">Маска подсети</td><td style="padding:4px 8px;"><code>${data.subnet || '—'}</code></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">Канал</td><td style="padding:4px 8px;">${data.channel || '—'}</td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">BSSID точки</td><td style="padding:4px 8px;"><code>${data.bssid || '—'}</code></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">Сигнал (RSSI)</td><td style="padding:4px 8px;">${bars} ${rssi} dBm <span style="color:#888;font-size:11px;">(${quality}%)</span></td></tr>
                        </table>`;
                        if (forgetBtn) forgetBtn.style.display = '';
                    } else if (data.mode === 'AP') {
                        wifiContent.innerHTML = `<table style="width:100%;border-collapse:collapse;font-size:13px;">
                            <tr><td style="padding:4px 8px;color:#555;">Состояние</td><td style="padding:4px 8px;"><span style="color:#ffc107;">⚠ Режим точки доступа</span></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">Имя сети (AP)</td><td style="padding:4px 8px;"><b>${data.ssid || '—'}</b></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">IP адрес</td><td style="padding:4px 8px;"><code>${data.ip || '—'}</code></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">MAC адрес</td><td style="padding:4px 8px;"><code>${data.mac || '—'}</code></td></tr>
                            <tr><td style="padding:4px 8px;color:#555;">Подключения</td><td style="padding:4px 8px;">${data.stations || 0} клиентов</td></tr>
                        </table>`;
                        if (forgetBtn) forgetBtn.style.display = 'none';
                    } else {
                        wifiContent.innerHTML = `<p style="color:#dc3545;margin:10px 0;">✗ Не подключено к Wi-Fi</p>`;
                        if (forgetBtn) forgetBtn.style.display = 'none';
                    }
                }

            } catch (e) {
                if (e.name !== 'AbortError') console.error(e);
            } finally {
                clearTimeout(abortTimer);
                statusInFlight = false;
            }
        }

        async function toggleRelay(pin, state) {
            await fetch('/api/relay', {
                method: 'POST',
                headers: { 'Content-Type': 'application/json' },
                body: JSON.stringify({ pin, state })
            });
            updateStatus();
        }

        // --- Wi-Fi сканирование (из бывшего портала) ---
        async function scanWiFiNetworks() {
            const btn = document.getElementById('wifiScanBtn');
            const result = document.getElementById('wifiScanResult');
            btn.disabled = true;
            btn.textContent = '⏳ Сканирование...';
            result.innerHTML = '<p style="color:#888;">Поиск сетей...</p>';
            try {
                const res = await fetch('/api/scan');
                const list = await res.json();
                if (!list || list.length === 0) {
                    result.innerHTML = '<p style="color:#888;">Сетей не найдено</p>';
                } else {
                    result.innerHTML = list.map(function(n, idx) {
                        var icon = n.rssi > -60 ? '📶' : (n.rssi > -75 ? '📡' : '📡');
                        var lock = n.open ? '' : '🔒';
                        var safeSsid = n.ssid.replace(/"/g, '&quot;').replace(/'/g, '&#39;');
                        return '<div class="net-item" data-ssid="' + safeSsid + '" onclick="selectWifiNetwork(this)">'
                            + icon + ' ' + lock + ' <b>' + n.ssid + '</b> <span style="color:#888;font-size:12px;">(' + n.rssi + ' dBm)</span>'
                            + '</div>';
                    }).join('');
                }
            } catch(e) {
                result.innerHTML = '<p style="color:#dc3545;">Ошибка сканирования: ' + e.message + '</p>';
            }
            btn.disabled = false;
            btn.textContent = '📡 Сканировать сети';
        }

        function selectWifiNetwork(el) {
            document.getElementById('wifiSsid').value = el.dataset.ssid;
            document.getElementById('wifiPass').focus();
            document.getElementById('wifiScanResult').innerHTML = '';
        }

        async function forgetWifi() {
            if (!confirm('🗑 Забыть сохранённую сеть Wi-Fi?\n\nУстройство перезагрузится и перейдёт в режим точки доступа. После перезагрузки подключитесь к AP и настройте новую сеть.')) return;
            try {
                const res = await fetch('/api/forget-wifi', { method: 'POST' });
                // Сервер ответит JSON и перезагрузится
                showNotification('🗑 Сеть забыта. Перезагрузка...', false);
                setTimeout(() => { location.reload(); }, 2000);
            } catch (e) { console.error(e); }
        }

        window.onload = async () => {
            await loadSensorTypes();
            await loadSensors();
            await loadConfig();
            setInterval(updateStatus, 4000);
        };
)rawliteral";