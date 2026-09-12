// script.js
document.addEventListener('DOMContentLoaded', function() {
  // Initialisierung und Event-Listener
  initMaterialInputs();
  setupRippleEffects();
  setupModalCloseHandlers();
  initFullscreen();
  
  // Initiale Statusabfragen
  updateStatus();
  loadStatus();
  
  // Regelmäßige Aktualisierungen
  setInterval(updateStatus, 30000);
  // Die Fernbedienung schaltet am Webinterface vorbei — Zustand nachziehen.
  setInterval(() => { if (!document.hidden) loadStatus(); }, 3000);
});

// Den Fokus faerbt jetzt das Stylesheet (.mdc-text-field__input:focus).
// Die frueheren Inline-Styles ueberschrieben das nur und liessen sich
// danach nicht mehr sauber zuruecknehmen.
function initMaterialInputs() {}

function setupRippleEffects() {
  document.querySelectorAll('.mdc-button').forEach(button => {
    button.addEventListener('click', function(e) {
      const ripple = document.createElement('span');
      ripple.classList.add('ripple');
      this.appendChild(ripple);
      
      const x = e.clientX - e.target.getBoundingClientRect().left;
      const y = e.clientY - e.target.getBoundingClientRect().top;
      
      ripple.style.left = `${x}px`;
      ripple.style.top = `${y}px`;
      
      setTimeout(() => ripple.remove(), 500);
    });
  });
}

function setupModalCloseHandlers() {
  window.onclick = function(event) {
    const modal = document.getElementById("settingsModal");
    if (event.target == modal) {
      closeModal();
    }
  }
}

function showPowerWarning(currentPower) {
  document.getElementById("powerValue").textContent = currentPower;
  document.getElementById("warningModal").style.display = "block";
}

function closeWarningModal() {
  document.getElementById("warningModal").style.display = "none";
}

// Ein Zustand, eine Schreibweise -- Handschaltung und Testlauf sehen gleich
// aus. Der Ruhezustand ist "aus", deshalb .on statt des frueheren .off:
// so kommen die Leuchten dunkel vom Server und blitzen beim Laden nicht auf.
function setLampState(btn, on) {
  if (!btn) return;
  btn.classList.toggle('on', !!on);
  btn.setAttribute('aria-pressed', on ? 'true' : 'false');
}

function togglePin(id) {
  vibrate(30);

  fetch("/toggle?pin=" + id)
    .then(response => response.json())
    .then(data => {
      if(data.status === "error") {
        vibrate(200);
        showPowerWarning(data.currentPower);
      } else {
        const btn = document.getElementById("btn" + id);
        setLampState(btn, data.state == 1);
        // Bei Lastabwurf ist noch eine zweite Lampe ausgegangen.
        if (data.shed) {
          vibrate(120);
          showConfirmationNotice(data.shed + " abgeschaltet (Leistungsgrenze)");
          loadStatus();
        }
      }
    });
}

function openWiFiSettings() {
  document.getElementById("wifiModal").style.display = "block";
}

function saveWiFiSettings() {
  const ssid = document.getElementById("wifiSsid").value;
  const password = document.getElementById("wifiPassword").value;
  
  fetch("/savewifi", {
    method: "POST",
    headers: {
      "Content-Type": "application/x-www-form-urlencoded",
    },
    body: "ssid=" + encodeURIComponent(ssid) + "&password=" + encodeURIComponent(password)
  })
  .then(response => {
    if (response.ok) {
      alert("WiFi-Daten gespeichert. Gerät startet neu...");
    } else {
      alert("Fehler beim Speichern!");
    }
  });
}

function loadStatus() {
  fetch("/status")
    .then(response => response.json())
    .then(states => {
      for (let i = 0; i < states.length; i++) {
        setLampState(document.getElementById("btn" + i), states[i] == 1);
      }
    });
}

function updateStatus() {
  fetch("/battery")
    .then(response => response.json())
    .then(data => {
      const percent = data.percent;
      const voltage = data.voltage;
      
      const batteryContainer = document.getElementById("batteryContainer");
      const batteryLevel = document.getElementById("batteryLevel");
      const batteryPercent = document.getElementById("batteryPercent");
      
      batteryLevel.style.width = `${percent}%`;
      batteryPercent.textContent = `${Math.round(percent)}%`;
      
      if (percent < 20) {
        batteryContainer.classList.add('battery-low');
      } else {
        batteryContainer.classList.remove('battery-low');
      }
      
      updateBatteryChip(percent, voltage);
    });
}

function updateBatteryChip(percent, voltage) {
  const batteryChip = document.querySelector(".mdc-chip.battery-chip");
  if (!batteryChip) return;
  
  // Das Sprite hat ein Batteriesymbol; den Ladezustand traegt die Farbe.
  // (Frueher wurde hier der Name einer Icon-Ligatur gesetzt — das <i> gibt
  // es nicht mehr, der Zugriff waere ins Leere gelaufen.)
  let bgColor, iconColor;
  if (voltage < 1.5) {
    bgColor = "var(--danger-bg)"; iconColor = "var(--danger)";
  } else if (voltage < 1.8) {
    bgColor = "var(--warn-bg)";   iconColor = "var(--warn)";
  } else {
    bgColor = "var(--ok-bg)";     iconColor = "var(--ok)";
  }

  batteryChip.style.backgroundColor = bgColor;
  batteryChip.querySelector(".mdc-chip__icon").style.color = iconColor;
  batteryChip.querySelector(".mdc-chip__text").textContent = `${(voltage * 6).toFixed(2)}V`;
}

function openSettings() {
  vibrate(30);
  document.getElementById("settingsModal").style.display = "block";
  loadRemoteConfig();
  startRemotePolling();
}

function closeModal() {
  document.getElementById("settingsModal").style.display = "none";
  stopRemotePolling();
}

function saveAllSettings() {
  vibrate(30);
  const duration = document.getElementById("testDuration").value;
  const shutoff = document.getElementById("shutoffMinutes").value;
  const ssid = document.getElementById("wifiSsid").value;
  const password = document.getElementById("wifiPassword").value;

  fetch("/saveall", {
    method: "POST",
    headers: {
      "Content-Type": "application/x-www-form-urlencoded",
    },
    body: "duration=" + duration + "&shutoff=" + encodeURIComponent(shutoff) +
          "&ssid=" + encodeURIComponent(ssid) +
          "&password=" + encodeURIComponent(password)
  })
  .then(response => response.json())
  .then(data => {
    if (data.status === "success") {
      if (data.restart) {
        showRestartNotice(data.message);
      } else {
        showConfirmationNotice(data.message);
      }
      closeModal();
    } else {
      alert("Fehler beim Speichern: " + (data.message || "Unbekannter Fehler"));
    }
  })
  .catch(error => {
    alert("Fehler beim Speichern: " + error);
  });
}

function showRestartNotice(message) {
  const restartNotice = document.createElement('div');
  restartNotice.style.position = 'fixed';
  restartNotice.style.bottom = '20px';
  restartNotice.style.left = '50%';
  restartNotice.style.transform = 'translateX(-50%)';
  restartNotice.style.backgroundColor = '#FF9800';
  restartNotice.style.color = 'black';
  restartNotice.style.padding = '15px 25px';
  restartNotice.style.borderRadius = '8px';
  restartNotice.style.boxShadow = '0 4px 12px rgba(0,0,0,0.3)';
  restartNotice.style.zIndex = '1000';
  restartNotice.style.fontWeight = 'bold';
  restartNotice.style.textAlign = 'center';
  restartNotice.style.width = '80%';
  restartNotice.style.maxWidth = '400px';
  restartNotice.innerHTML = `
    <div style="font-size: 18px; margin-bottom: 5px;">${message}</div>
    <div style="font-size: 14px;">Das System startet jetzt neu...</div>
  `;
  
  document.body.appendChild(restartNotice);
  setTimeout(() => {
    restartNotice.style.opacity = '0';
    setTimeout(() => restartNotice.remove(), 500);
  }, 3000);
}

function showConfirmationNotice(message) {
  const confirmation = document.createElement('div');
  confirmation.style.position = 'fixed';
  confirmation.style.bottom = '20px';
  confirmation.style.left = '50%';
  confirmation.style.transform = 'translateX(-50%)';
  confirmation.style.backgroundColor = '#4CAF50';
  confirmation.style.color = 'white';
  confirmation.style.padding = '10px 20px';
  confirmation.style.borderRadius = '4px';
  confirmation.style.boxShadow = '0 2px 10px rgba(0,0,0,0.2)';
  confirmation.style.zIndex = '1000';
  confirmation.textContent = message;
  
  document.body.appendChild(confirmation);
  setTimeout(() => {
    confirmation.style.opacity = '0';
    setTimeout(() => confirmation.remove(), 500);
  }, 3000);
}

// Testlauf: schaltet der Reihe nach jede Leuchte fuer `testDuration`
// Sekunden ein. Waehrend des Laufs wird der Knopf zum Stopp-Knopf.
let testTimer = null;
let testPin   = null;

function testButton() {
  return document.getElementById("testAllBtn");
}

// Fortschritt steckt als --p im Knopf selbst; 0% heisst unsichtbar.
function setTestProgress(percent) {
  const p = Math.max(0, Math.min(100, percent));
  testButton().style.setProperty('--p', p + '%');
}

// Nur das span beschriften -- textContent auf dem Knopf wuerde die
// Fuellung mit wegwerfen.
function setTestLabel(text) {
  const el = document.getElementById("testLabel");
  if (el) el.textContent = text;
}

function startTestMode() {
  if (testTimer) { stopTestMode(); return; }   // laeuft schon -> abbrechen
  vibrate(50);

  const btn   = testButton();
  const lamps = document.querySelectorAll('.container .button').length;
  const duration = Math.max(1, parseInt(document.getElementById("testDuration").value) || 3);

  btn.classList.add("running");
  setTestLabel("Stoppen");
  setTestProgress(100);

  // Alles aus, damit der Lauf von einem definierten Zustand startet.
  for (let i = 0; i < lamps; i++) {
    fetch("/toggle?pin=" + i + "&state=0");
    setLampState(document.getElementById("btn" + i), false);
  }

  const total = duration * lamps;
  let remaining = total;
  let index = 0;
  testPin = null;

  const activateNext = () => {
    if (testPin !== null) {
      fetch("/toggle?pin=" + testPin + "&state=0");
      setLampState(document.getElementById("btn" + testPin), false);
      testPin = null;
    }
    if (index >= lamps) { stopTestMode(); return; }

    testPin = index++;
    const pin = testPin;
    fetch("/toggle?pin=" + pin + "&state=1").then(() => {
      vibrate(50);
      setLampState(document.getElementById("btn" + pin), true);
    });
  };

  activateNext();

  testTimer = setInterval(() => {
    remaining--;
    setTestProgress((remaining / total) * 100);
    if (remaining <= 0) { stopTestMode(); return; }
    if (remaining % duration === 0) activateNext();
  }, 1000);
}

function stopTestMode() {
  if (testTimer) { clearInterval(testTimer); testTimer = null; }

  if (testPin !== null) {
    fetch("/toggle?pin=" + testPin + "&state=0");
    setLampState(document.getElementById("btn" + testPin), false);
    testPin = null;
  }

  const btn = testButton();
  btn.classList.remove("running");
  setTestLabel("Testlauf starten");
  setTestProgress(0);          // Fuellung verschwindet, kein Rest bleibt stehen
  loadStatus();
}

function scanWifiNetworks() {
  document.getElementById('wifiModal').style.display = 'block';
  document.getElementById('wifiList').innerHTML =
    '<p style="text-align:center;color:var(--muted);">Suche läuft …</p>';
  if (wifiScanTimer) clearInterval(wifiScanTimer);
  pollWifiScan();
  wifiScanTimer = setInterval(pollWifiScan, 1000);
}

function pollWifiScan() {
  fetch('/scanwifi')
    .then(response => response.json())
    .then(data => {
      if (data.scanning) return;
      clearInterval(wifiScanTimer);
      wifiScanTimer = null;
      renderWifiList(data.networks);
    })
    .catch(() => {
      clearInterval(wifiScanTimer);
      wifiScanTimer = null;
      document.getElementById('wifiList').innerHTML =
        '<p style="text-align:center;color:var(--danger);">Scan fehlgeschlagen.</p>';
    });
}

function renderWifiList(networks) {
      const wifiList = document.getElementById('wifiList');
      wifiList.innerHTML = '';

      if (!networks.length) {
        wifiList.innerHTML =
          '<p style="text-align:center;color:var(--muted);">Kein Netz gefunden.</p>';
        return;
      }
      networks.sort((a, b) => b.rssi - a.rssi);
      
      networks.forEach(network => {
        const item = document.createElement('div');
        item.style.padding = '10px';
        item.style.borderBottom = '1px solid var(--line)';
        item.style.display = 'flex';
        item.style.justifyContent = 'space-between';
        item.style.alignItems = 'center';
        
        const ssid = document.createElement('span');
        ssid.textContent = network.ssid;
        
        const strength = document.createElement('span');
        strength.style.color = network.rssi > -70 ? 'var(--ok)' : network.rssi > -85 ? 'var(--warn)' : 'var(--danger)';
        strength.textContent = '📶 ' + Math.min(100, 2 * (network.rssi + 100)) + '%';
        
        const lock = document.createElement('span');
        lock.textContent = network.encrypted ? '🔒' : '🔓';
        
        const selectBtn = document.createElement('button');
        selectBtn.textContent = 'Auswählen';
        selectBtn.style.padding = '5px 10px';
        selectBtn.style.borderRadius = '4px';
        selectBtn.style.border = 'none';
        selectBtn.style.backgroundColor = 'var(--accent)';
        selectBtn.style.color = 'white';
        selectBtn.onclick = () => {
          document.getElementById('wifiSsid').value = network.ssid;
          if (!network.encrypted) {
            document.getElementById('wifiPassword').value = '';
          }
          document.getElementById('wifiModal').style.display = 'none';
        };
        
        item.appendChild(ssid);
        item.appendChild(lock);
        item.appendChild(strength);
        item.appendChild(selectBtn);
        
        wifiList.appendChild(item);
      });
}

// ======================= Fernbedienung =======================
// Die Belegung wird komplett aus /remote/config aufgebaut — Tasten und
// Aktionen kommen vom ESP32, damit hier nichts doppelt gepflegt wird.

let remoteCfg = null;
let remotePollTimer = null;
let bleScanTimer = null;

function startRemotePolling() {
  stopRemotePolling();
  remotePollTimer = setInterval(updateRemoteStatus, 3000);
}

function stopRemotePolling() {
  if (remotePollTimer) clearInterval(remotePollTimer);
  remotePollTimer = null;
}

function loadRemoteConfig() {
  fetch('/remote/config')
    .then(r => r.json())
    .then(cfg => { remoteCfg = cfg; renderRemoteSection(cfg); })
    .catch(() => {
      document.getElementById('remoteSection').innerHTML =
        '<p style="color:var(--danger);text-align:center;">Fernbedienung nicht erreichbar</p>';
    });
}

// Nur die Statuszeile nachziehen, damit offene Auswahlfelder nicht wegspringen.
function updateRemoteStatus() {
  fetch('/remote/config')
    .then(r => r.json())
    .then(cfg => {
      remoteCfg = cfg;
      const chip = document.getElementById('remoteStatusChip');
      if (chip) applyRemoteStatusChip(chip, cfg);

      const last = document.getElementById('remoteLastButton');
      if (last) {
        last.textContent = cfg.lastButton
          ? 'zuletzt: ' + cfg.lastButton + ' (vor ' + cfg.lastAge + ' s)'
          : 'noch kein Tastendruck';
      }
      // Abgelehnte Aktion (Leistungsgrenze) sichtbar machen.
      const err = document.getElementById('remoteLastError');
      if (err) {
        err.textContent = cfg.lastError || '';
        err.style.display = cfg.lastError ? 'block' : 'none';
      }
      // Lastabwurf ist ein Hinweis, kein Fehler.
      const note = document.getElementById('remoteLastNote');
      if (note) {
        note.textContent = cfg.lastNote || '';
        note.style.display = cfg.lastNote ? 'block' : 'none';
      }
    })
    .catch(() => {});
}

// Emoji statt material-icons: die Icon-Schrift ist nirgends eingebunden und
// im AP-Modus waere Google Fonts ohnehin nicht erreichbar.
function applyRemoteStatusChip(chip, cfg) {
  let bg = 'var(--surface-2)', fg = 'var(--muted)', icon = '⚪';
  if (cfg.connected) {
    bg = 'var(--ok-bg)'; fg = 'var(--ok)'; icon = '🔗';
  } else if (cfg.scanning || cfg.status === 'verbindet') {
    bg = 'var(--warn-bg)'; fg = 'var(--warn)'; icon = '🔍';
  } else if (cfg.enabled) {
    bg = 'var(--danger-bg)'; fg = 'var(--danger)'; icon = '⛔';
  }
  chip.style.backgroundColor = bg;
  const iconEl = chip.querySelector('.mdc-chip__icon');
  iconEl.style.color = fg;
  iconEl.textContent = icon;
  chip.querySelector('.mdc-chip__text').textContent = cfg.status;
}

function renderRemoteSection(cfg) {
  const section = document.getElementById('remoteSection');
  if (!section) return;

  const options = id => cfg.actions.map(a =>
    '<option value="' + a.id + '"' + (a.id === id ? ' selected' : '') + '>' +
    a.label + '</option>').join('');

  const rows = cfg.buttons.map((b, i) =>
    '<div style="display:flex;align-items:center;gap:10px;margin-bottom:10px;' +
      'width:100%;box-sizing:border-box;">' +
      '<span style="flex:1 1 40%;min-width:0;font-size:14px;">' + b.name + '</span>' +
      '<select id="remoteMap' + i + '" style="flex:1 1 55%;">' +
        options(b.action) +
      '</select>' +
    '</div>').join('');

  section.innerHTML =
    '<h3 style="color:var(--accent);text-align:center;margin-bottom:12px;">Fernbedienung</h3>' +
    '<div style="display:flex;justify-content:center;margin-bottom:12px;">' +
      '<div class="mdc-chip" id="remoteStatusChip">' +
        '<div class="mdc-chip__icon mdc-chip__icon--leading"></div>' +
        '<div class="mdc-chip__text"></div>' +
      '</div>' +
    '</div>' +
    '<p id="remoteLastButton" style="text-align:center;font-size:13px;color:var(--muted);margin:0 0 4px;"></p>' +
    '<p id="remoteLastError" style="text-align:center;font-size:13px;color:var(--danger);margin:0 0 4px;display:none;"></p>' +
    '<p id="remoteLastNote" style="text-align:center;font-size:13px;color:var(--warn);margin:0 0 14px;display:none;"></p>' +
    '<label style="display:flex;align-items:center;gap:10px;justify-content:center;margin-bottom:14px;font-size:15px;">' +
      '<input type="checkbox" id="remoteEnabled"' + (cfg.enabled ? ' checked' : '') +
      ' style="width:20px;height:20px;">Fernbedienung aktiv</label>' +
    '<div style="text-align:center;font-size:14px;margin-bottom:12px;">' +
      'Gerät: <b id="remoteDeviceLabel">' + remoteDeviceLabel(cfg) + '</b>' +
    '</div>' +
    '<input type="hidden" id="remoteMac" value="' + (cfg.mac || '') + '">' +
    '<input type="hidden" id="remoteType" value="' + cfg.type + '">' +
    '<input type="hidden" id="remoteName" value="' + (cfg.name || '') + '">' +
    '<div style="display:flex;flex-wrap:wrap;gap:8px;justify-content:center;margin-bottom:18px;">' +
      '<button class="mdc-button" style="flex:1 1 45%;" onclick="openBleScan()">' +
        '<span class="mdc-button__label">Suchen</span></button>' +
      '<button class="mdc-button" style="flex:1 1 45%;" onclick="remoteAction(\'connect\')">' +
        '<span class="mdc-button__label">Verbinden</span></button>' +
      '<button class="mdc-button" style="flex:1 1 45%;" onclick="remoteAction(\'disconnect\')">' +
        '<span class="mdc-button__label">Trennen</span></button>' +
      '<button class="mdc-button danger" style="flex:1 1 45%;" onclick="remoteAction(\'forget\')">' +
        '<span class="mdc-button__label">Kopplung löschen</span></button>' +
    '</div>' +
    '<div style="font-size:14px;font-weight:bold;margin-bottom:10px;">Tastenbelegung</div>' +
    rows +
    '<button class="mdc-button primary" onclick="saveRemoteSettings()">' +
      '<span class="mdc-button__label">Fernbedienung speichern</span></button>';

  applyRemoteStatusChip(document.getElementById('remoteStatusChip'), cfg);
  updateRemoteStatus();
  setupRippleEffects();
}

function remoteDeviceLabel(cfg) {
  if (!cfg.mac) return 'nicht gekoppelt';
  return (cfg.name ? cfg.name + ' — ' : '') + cfg.mac;
}

function remoteAction(what) {
  vibrate(30);
  fetch('/remote/action', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: 'do=' + what
  })
  .then(r => r.json())
  .then(() => setTimeout(updateRemoteStatus, 1200));
}

function saveRemoteSettings() {
  vibrate(30);
  if (!remoteCfg) return;

  const map = remoteCfg.buttons
    .map((b, i) => document.getElementById('remoteMap' + i).value)
    .join(',');

  const body = 'enabled=' + (document.getElementById('remoteEnabled').checked ? '1' : '0') +
               '&mac=' + encodeURIComponent(document.getElementById('remoteMac').value) +
               '&type=' + encodeURIComponent(document.getElementById('remoteType').value) +
               '&name=' + encodeURIComponent(document.getElementById('remoteName').value) +
               '&map=' + encodeURIComponent(map);

  fetch('/remote/save', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: body
  })
  .then(r => r.json())
  .then(data => {
    if (data.status === 'success') showConfirmationNotice(data.message);
    else alert('Fehler beim Speichern: ' + (data.message || 'Unbekannter Fehler'));
    setTimeout(updateRemoteStatus, 1000);
  })
  .catch(err => alert('Fehler beim Speichern: ' + err));
}

function openBleScan() {
  document.getElementById('bleModal').style.display = 'block';
  document.getElementById('bleList').innerHTML =
    '<p style="text-align:center;color:var(--muted);">Noch nicht gesucht.</p>';
}

function scanBleDevices() {
  const list = document.getElementById('bleList');
  list.innerHTML = '<p style="text-align:center;color:var(--muted);">Suche läuft …</p>';

  fetch('/remote/scan', { method: 'POST' })
    .then(() => {
      if (bleScanTimer) clearInterval(bleScanTimer);
      bleScanTimer = setInterval(pollBleScan, 1000);
    })
    .catch(() => { list.innerHTML = '<p style="color:#F44336;">Scan konnte nicht starten.</p>'; });
}

function pollBleScan() {
  fetch('/remote/scan')
    .then(r => r.json())
    .then(data => {
      if (!data.scanning) {
        clearInterval(bleScanTimer);
        bleScanTimer = null;
        renderBleList(data.devices);
      }
    })
    .catch(() => { clearInterval(bleScanTimer); bleScanTimer = null; });
}

function renderBleList(devices) {
  const list = document.getElementById('bleList');
  list.innerHTML = '';

  if (!devices.length) {
    list.innerHTML = '<p style="text-align:center;color:var(--muted);">Nichts gefunden. ' +
                     'Remote in den Pairing-Modus bringen und erneut suchen.</p>';
    return;
  }

  // HID-Geräte zuerst, dann nach Feldstärke.
  devices.sort((a, b) => (b.hid - a.hid) || (b.rssi - a.rssi));

  devices.forEach(dev => {
    const item = document.createElement('div');
    item.style.cssText = 'padding:10px;border-bottom:1px solid var(--line);display:flex;' +
                         'justify-content:space-between;align-items:center;gap:8px;';

    const label = document.createElement('div');
    label.style.cssText = 'flex:1;min-width:0;';
    label.innerHTML = '<div style="font-size:14px;">' + (dev.hid ? '🎮 ' : '') +
                      (dev.name || '(ohne Namen)') + '</div>' +
                      '<div style="font-size:11px;color:var(--muted);">' + dev.mac + '</div>';

    const strength = document.createElement('span');
    strength.style.color = dev.rssi > -70 ? 'var(--ok)' : dev.rssi > -85 ? 'var(--warn)' : 'var(--danger)';
    strength.style.fontSize = '12px';
    strength.textContent = '📶 ' + dev.rssi;

    const selectBtn = document.createElement('button');
    selectBtn.textContent = 'Auswählen';
    selectBtn.style.cssText = 'padding:5px 10px;border-radius:4px;border:none;' +
                              'background-color:var(--accent);color:white;';
    selectBtn.onclick = () => {
      document.getElementById('remoteMac').value = dev.mac;
      document.getElementById('remoteType').value = dev.type;
      document.getElementById('remoteName').value = dev.name || '';
      document.getElementById('remoteEnabled').checked = true;
      document.getElementById('remoteDeviceLabel').textContent =
        remoteDeviceLabel({ mac: dev.mac, name: dev.name });
      document.getElementById('bleModal').style.display = 'none';
      showConfirmationNotice('Gerät gewählt — noch speichern nicht vergessen');
    };

    item.appendChild(label);
    item.appendChild(strength);
    item.appendChild(selectBtn);
    list.appendChild(item);
  });
}

// ======================= Vollbild =======================
// Blendet die Adresszeile aus. Ohne HTTPS ist das der einzige Weg: die
// PWA-Installation (display:standalone) verlangt einen sicheren Kontext,
// den http://traillightpro.local nicht erfuellt.
//
// Der Browser erlaubt Vollbild nur aus einer Nutzergeste heraus, also nie
// automatisch beim Laden. Wer es einmal eingeschaltet hat, bekommt es
// deshalb beim naechsten Start mit dem ersten Tipp irgendwo zurueck.

const FS_PREF = 'tlp_fullscreen';

function fullscreenSupported() {
  return !!document.documentElement.requestFullscreen;
}

function isFullscreen() {
  return !!document.fullscreenElement;
}

function prefWanted() {
  try { return localStorage.getItem(FS_PREF) === '1'; } catch (e) { return false; }
}

function setPref(on) {
  try { localStorage.setItem(FS_PREF, on ? '1' : '0'); } catch (e) { /* Privatmodus */ }
}

function toggleFullscreen() {
  vibrate(30);
  if (isFullscreen()) {
    setPref(false);
    if (document.exitFullscreen) document.exitFullscreen();
  } else {
    setPref(true);
    const p = document.documentElement.requestFullscreen();
    // Manche Browser lehnen ab (Berechtigung, iOS) - dann Wunsch zuruecknehmen.
    if (p && p.catch) p.catch(() => setPref(false));
  }
}

function updateFullscreenButton() {
  const btn = document.getElementById('fsBtn');
  if (!btn) return;
  btn.hidden = !fullscreenSupported();
  const icon = document.getElementById('fsIcon');
  if (icon) icon.setAttribute('href', isFullscreen() ? '#i-exit' : '#i-full');
  btn.setAttribute('aria-label', isFullscreen() ? 'Vollbild beenden' : 'Vollbild');
}

function initFullscreen() {
  if (!fullscreenSupported()) return;      // Knopf bleibt versteckt
  updateFullscreenButton();
  document.addEventListener('fullscreenchange', updateFullscreenButton);

  // Einmal gewuenscht: beim naechsten Start mit der ersten Geste wiederholen.
  if (!prefWanted()) return;
  const resume = () => {
    document.removeEventListener('pointerdown', resume);
    if (!isFullscreen()) {
      const p = document.documentElement.requestFullscreen();
      if (p && p.catch) p.catch(() => {});
    }
  };
  document.addEventListener('pointerdown', resume, { once: true });
}

function vibrate(ms = 50) {
  if ("vibrate" in navigator) {
    navigator.vibrate(ms);
  }
}

// Service Worker Registrierung
if('serviceWorker' in navigator) {
  window.addEventListener('load', () => {
    navigator.serviceWorker.register('/sw.js')
      .then(reg => console.log('Service Worker registriert:', reg))
      .catch(err => console.log('Service Worker Registrierung fehlgeschlagen:', err));
  });
}