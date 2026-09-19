// script.js
document.addEventListener('DOMContentLoaded', function() {
  // Initialisierung und Event-Listener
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

// setupRippleEffects() ist ersatzlos entfallen: die Klasse `ripple` kommt in
// keinem der Stylesheets vor, es war also nie etwas zu sehen. Zugleich hing
// die Funktion bei jedem Oeffnen der Einstellungen neue Listener an dieselben
// Knoepfe -- nach zehnmaligem Oeffnen erzeugte ein Klick zehn Spans.

// Dialoge ein- und ausblenden, immer ueber diese beiden Funktionen.
// Das Backdrop liegt darunter und faengt Klicks ab -- ohne es ging ein Tipp
// neben den Dialog durch und konnte bei gescrollter Seite einen
// Leuchten-Knopf treffen. Der fruehere Vergleich `event.target == modal`
// traf praktisch nie zu, weil .modal der zentrierte Kasten ist und kein
// bildschirmfuellendes Overlay.
function showModal(id) {
  const m = document.getElementById(id);
  if (m) m.style.display = 'block';
  updateBackdrop();
}

function hideModal(id) {
  const m = document.getElementById(id);
  if (m) m.style.display = 'none';
  updateBackdrop();
}

function updateBackdrop() {
  const bd = document.getElementById('modalBackdrop');
  if (!bd) return;
  const offen = Array.prototype.some.call(
    document.querySelectorAll('.modal'), m => m.style.display === 'block');
  bd.style.display = offen ? 'block' : 'none';
}

function setupModalCloseHandlers() {
  const bd = document.getElementById('modalBackdrop');
  if (!bd) return;
  bd.addEventListener('click', function () {
    // Von oben nach unten: Geraetesuche und WLAN-Liste liegen ueber den
    // Einstellungen, die muessen zuerst weichen.
    for (const id of ['bleModal', 'wifiModal', 'warningModal', 'settingsModal']) {
      const m = document.getElementById(id);
      if (m && m.style.display === 'block') {
        if (id === 'settingsModal') closeModal(); else hideModal(id);
        return;
      }
    }
  });
}

function showPowerWarning(currentPower) {
  document.getElementById("powerValue").textContent = currentPower;
  showModal('warningModal');
}

function closeWarningModal() {
  hideModal('warningModal');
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

      const batteryContainer = document.getElementById("batteryContainer");
      const batteryLevel = document.getElementById("batteryLevel");
      const batteryPercent = document.getElementById("batteryPercent");

      batteryLevel.style.width = `${percent}%`;
      batteryPercent.textContent = `${Math.round(percent)}%`;

      // Der Zustand kommt fertig vom Geraet. Frueher entschied hier eine
      // Prozentschwelle, im Chip darunter eine Rohspannungsschwelle und in
      // der LED eine dritte — das Geraet konnte gleichzeitig "Warnung" und
      // "alles gut" melden.
      batteryContainer.classList.toggle('battery-low', data.state !== 'ok');

      updateBatteryChip(data.state, data.volts);
    });
}

// state: 'ok' | 'low' | 'critical' -- kommt vom Geraet, wird hier nur noch
// in Farben uebersetzt. volts ist die fertige Akkuspannung; der Teilerfaktor
// steht ausschliesslich in der Firmware (BATTERY_DIVIDER).
function updateBatteryChip(state, volts) {
  const batteryChip = document.querySelector(".mdc-chip.battery-chip");
  if (!batteryChip) return;

  let bgColor, iconColor;
  if (state === 'critical') {
    bgColor = "var(--danger-bg)"; iconColor = "var(--danger)";
  } else if (state === 'low') {
    bgColor = "var(--warn-bg)";   iconColor = "var(--warn)";
  } else {
    bgColor = "var(--ok-bg)";     iconColor = "var(--ok)";
  }

  batteryChip.style.backgroundColor = bgColor;
  batteryChip.querySelector(".mdc-chip__icon").style.color = iconColor;
  batteryChip.querySelector(".mdc-chip__text").textContent =
    (typeof volts === 'number' ? volts.toFixed(2) : '--') + 'V';
}

// Reiter im Einstellungsdialog. Die Inhalte bleiben im DOM, nur die
// Sichtbarkeit wechselt -- saveAllSettings() liest die Felder aller
// Bereiche auf einmal, auch die gerade nicht sichtbaren.
const TABS = ['geraet', 'netz', 'fb', 'fw'];

// Was der Knopf in der Fusszeile je Reiter tut. Er steht immer an
// derselben Stelle -- nur Beschriftung und Wirkung wechseln.
const TAB_AKTION = {
  geraet: { label: 'Einstellungen speichern', fn: saveAllSettings },
  netz:   { label: 'Einstellungen speichern', fn: saveAllSettings },
  fb:     { label: 'Fernbedienung speichern', fn: saveRemoteSettings },
  fw:     { label: 'Aktualisierung starten',  fn: startFirmwareUpload }
};
let aktuellerTab = 'geraet';

function tabAction() {
  const a = TAB_AKTION[aktuellerTab];
  if (a) a.fn();
}

// Der Update-Reiter ist der einzige, dessen Knopf nicht immer darf: ohne
// gewaehlte Datei gibt es nichts zu schreiben.
function updateFooterButton() {
  const btn   = document.getElementById('tabAction');
  const label = document.getElementById('tabActionLabel');
  const a = TAB_AKTION[aktuellerTab];
  if (!btn || !label || !a) return;
  label.textContent = a.label;
  if (aktuellerTab === 'fw') {
    const datei = document.getElementById('updateFile');
    btn.disabled = !(datei && datei.files.length &&
                     updateInfo && updateInfo.possible);
  } else {
    btn.disabled = false;
  }
}

function showTab(name) {
  aktuellerTab = name;
  TABS.forEach(t => {
    const panel = document.getElementById('tab-' + t);
    const btn   = document.getElementById('tabbtn-' + t);
    if (panel) panel.hidden = (t !== name);
    if (btn) btn.setAttribute('aria-selected', t === name ? 'true' : 'false');
  });
  updateFooterButton();
  // Nach dem Wechsel nach oben: sonst steht man mitten im neuen Bereich,
  // wenn der vorherige laenger war.
  const inhalt = document.getElementById('settingsScroll');
  if (inhalt) inhalt.scrollTop = 0;
}

function openSettings() {
  vibrate(30);
  showModal('settingsModal');
  showTab('geraet');
  loadRemoteConfig();
  startRemotePolling();
  loadUpdateSection();
}

function closeModal() {
  hideModal('settingsModal');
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

// Schaltet einen Ausgang und wertet die Antwort aus. Die vier Stellen im
// Testlauf warfen sie frueher weg -- lehnte der ESP wegen der
// Leistungsgrenze ab, malte der Testlauf die Lampe trotzdem als an und
// verschluckte die Warnung, die beim Handschalten erscheint.
// Liefert ein Promise, damit der Start auf das Abschalten warten kann.
function setPin(i, on) {
  return fetch("/toggle?pin=" + i + "&state=" + (on ? 1 : 0))
    .then(r => r.json())
    .then(data => {
      const btn = document.getElementById("btn" + i);
      if (data.status === "error") {
        setLampState(btn, false);
        showPowerWarning(data.currentPower);
        return false;
      }
      setLampState(btn, data.state == 1);
      if (data.shed) showConfirmationNotice(data.shed + " abgeschaltet (Leistungsgrenze)");
      return data.state == 1;
    })
    .catch(() => false);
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

  // Erst alles aus -- und darauf WARTEN. Ohne das konnte das state=0 fuer
  // Pin 0 nach dessen state=1 eintreffen: die erste Leuchte blieb drei
  // Sekunden dunkel, waehrend der Knopf sie als an anzeigte.
  const alleAus = [];
  for (let i = 0; i < lamps; i++) alleAus.push(setPin(i, false));

  Promise.all(alleAus).then(() => {
    if (!btn.classList.contains("running")) return;   // zwischendurch gestoppt

    const total = duration * lamps;
    let remaining = total;
    let index = 0;
    testPin = null;

    const activateNext = () => {
      if (testPin !== null) {
        setPin(testPin, false);
        testPin = null;
      }
      if (index >= lamps) { stopTestMode(); return; }

      testPin = index++;
      setPin(testPin, true).then(() => vibrate(50));
    };

    activateNext();

    testTimer = setInterval(() => {
      remaining--;
      setTestProgress((remaining / total) * 100);
      if (remaining <= 0) { stopTestMode(); return; }
      if (remaining % duration === 0) activateNext();
    }, 1000);
  });
}

function stopTestMode() {
  if (testTimer) { clearInterval(testTimer); testTimer = null; }

  if (testPin !== null) {
    setPin(testPin, false);
    testPin = null;
  }

  const btn = testButton();
  btn.classList.remove("running");
  setTestLabel("Testlauf starten");
  setTestProgress(0);          // Fuellung verschwindet, kein Rest bleibt stehen
  loadStatus();
}

function scanWifiNetworks() {
  showModal('wifiModal');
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
          hideModal('wifiModal');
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
// Bauart, mit der der Block zuletzt aufgebaut wurde. Wechselt sie, muessen
// die Tastennamen neu geholt werden.
let remoteRenderedKind = null;
let bleScanTimer = null;
// Gehoert zum WLAN-Scan weiter oben. Fehlte diese Zeile, warf schon der
// Lesezugriff in scanWifiNetworks() einen ReferenceError -- der Scan war
// wortlos tot, der Dialog blieb auf "Suche laeuft ..." stehen.
let wifiScanTimer = null;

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

      // Die Bauart steht erst nach der ersten Verbindung fest, und mit ihr
      // die Tastennamen. Aendert sie sich, muss der Block neu aufgebaut
      // werden -- sonst stehen an den Auswahlfeldern die Namen der anderen
      // Fernbedienung. Sonst wird bewusst NICHT neu gebaut, damit offene
      // Auswahlfelder nicht wegspringen.
      if (cfg.kind !== remoteRenderedKind) {
        renderRemoteSection(cfg);
        return;
      }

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
  remoteRenderedKind = cfg.kind;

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
      'Gerät: <b id="remoteDeviceLabel"></b>' +
    '</div>' +
    '<input type="hidden" id="remoteMac">' +
    '<input type="hidden" id="remoteType">' +
    '<input type="hidden" id="remoteName">' +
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
    '<h4>Tastenbelegung</h4>' +
    rows;

  // Alles, was vom gekoppelten Geraet stammt, erst nach dem Aufbau setzen --
  // ueber textContent bzw. .value, nie als Teil der innerHTML-Vorlage.
  document.getElementById('remoteDeviceLabel').textContent = remoteDeviceLabel(cfg);
  document.getElementById('remoteMac').value  = cfg.mac || '';
  document.getElementById('remoteType').value = cfg.type;
  document.getElementById('remoteName').value = cfg.name || '';

  applyRemoteStatusChip(document.getElementById('remoteStatusChip'), cfg);
  updateRemoteStatus();
}

function remoteDeviceLabel(cfg) {
  if (!cfg.mac) return 'nicht gekoppelt';
  // Die Bauart erkennt das Geraet beim Verbinden an der Report Map. Sie
  // steht hier, weil sie die Tastennamen darunter bestimmt: bei der
  // Beauty-R1 sitzen die beiden unteren Tasten uebereinander.
  const art = (cfg.kind && cfg.kind !== 'unbekannt') ? ' (' + cfg.kind + ')' : '';
  return (cfg.name ? cfg.name + ' — ' : '') + cfg.mac + art;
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
  showModal('bleModal');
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

    // Name und MAC kommen von einem fremden Geraet in Funkreichweite und
    // gehen deshalb ueber textContent ins DOM, nie ueber innerHTML: ein
    // Geraetename wie <svg onload=...> wuerde sonst hier ausgefuehrt --
    // im selben Dokument, in dem das WLAN-Passwort im value-Attribut steht.
    const label = document.createElement('div');
    label.style.cssText = 'flex:1;min-width:0;';

    const nameRow = document.createElement('div');
    nameRow.style.fontSize = '14px';
    nameRow.textContent = (dev.hid ? '🎮 ' : '') + (dev.name || '(ohne Namen)');

    const macRow = document.createElement('div');
    macRow.style.cssText = 'font-size:11px;color:var(--muted);';
    macRow.textContent = dev.mac;

    label.appendChild(nameRow);
    label.appendChild(macRow);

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
      hideModal('bleModal');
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

// ===================== Firmware-Aktualisierung =========================
// Derselbe Weg wie bei der CCU3: die fertige firmware.bin wird von Hand
// geholt und hier hochgeladen. Das Gerät lädt nichts selbst — dafür
// bräuchte es TLS-Wurzelzertifikate im Flash, die irgendwann ablaufen.
const UPDATE_BASIS = 'https://tlp.i-rensen.de/';
const UPDATE_INDEX = UPDATE_BASIS + 'versions.json';

let updateInfo = null;

function loadUpdateSection() {
  fetch('/update/info')
    .then(r => r.json())
    .then(info => {
      updateInfo = info;
      renderUpdateSection(info);
      checkLatestVersion(info);
    })
    .catch(() => {
      const s = document.getElementById('updateSection');
      if (s) s.innerHTML =
        '<p style="text-align:center;color:var(--danger);font-size:13px;">' +
        'Firmware-Angaben nicht lesbar</p>';
    });
}

function renderUpdateSection(info) {
  const section = document.getElementById('updateSection');
  if (!section) return;

  // Ohne zweiten App-Slot kann das Gerät gar nicht aktualisiert werden.
  // Das gehört an den Anfang, nicht hinter einen fehlgeschlagenen Upload.
  const warnung = info.possible ? '' :
    '<p style="text-align:center;color:var(--danger);font-size:13px;margin:0 0 12px;">' +
    'Diese Firmware liegt auf einer Partitionstabelle ohne zweiten App-Slot. ' +
    'Aktualisieren geht nur über Kabel.</p>';

  section.innerHTML =
    warnung +
    '<table style="width:100%;font-size:13px;border-collapse:collapse;margin-bottom:14px;">' +
      zeile('Installiert', '<b>' + info.version + '</b>') +
      zeile('Erstellt', info.build) +
      zeile('Größe', (info.sketch / 1024).toFixed(0) + ' KB von ' +
                     (info.slot / 1024).toFixed(0) + ' KB') +
      '<tr><td colspan="2" id="updateLatest" ' +
        'style="padding:8px 0 0;text-align:center;color:var(--muted);"></td></tr>' +
    '</table>' +
    '<input type="file" id="updateFile" accept=".bin,application/octet-stream" ' +
      'style="display:none;" onchange="updateFilePicked()">' +
    '<button class="mdc-button" onclick="document.getElementById(\'updateFile\').click()" ' +
      (info.possible ? '' : 'disabled ') + '>' +
      '<span class="mdc-button__label">Firmware-Datei wählen</span></button>' +
    '<p id="updateChosen" style="text-align:center;font-size:13px;color:var(--muted);margin:0 0 10px;"></p>' +
    '<div id="updateBar" style="display:none;height:8px;border-radius:4px;' +
      'background:var(--surface-2);overflow:hidden;margin-bottom:10px;width:100%;">' +
      '<div id="updateBarFill" style="height:100%;width:0%;background:var(--accent);' +
      'transition:width .2s;"></div></div>' +
    '<p id="updateMsg" style="text-align:center;font-size:13px;margin:6px 0 0;"></p>';

  updateFooterButton();
}

function zeile(name, wert) {
  return '<tr><td style="padding:3px 0;color:var(--muted);">' + name + '</td>' +
         '<td style="padding:3px 0;text-align:right;">' + wert + '</td></tr>';
}

// versions.json liegt auf GitHub Pages und schickt
// Access-Control-Allow-Origin: *, lässt sich also direkt lesen. Gelesen
// wird im Browser des Benutzers, nicht auf dem Gerät.
//
// Im AP-Modus spannt das Gerät selbst das Netz auf — dann gibt es keinen
// Weg ins Internet, und der Abruf liefe nur in einen Timeout. Deshalb
// fragt die Firmware in /update/info mit, in welchem Modus sie läuft.
function checkLatestVersion(info) {
  const e = document.getElementById('updateLatest');
  if (!e) return;

  const downloadLink = (v, text) =>
    '<a href="' + UPDATE_BASIS + v + '/firmware.bin" ' +
    'style="color:var(--accent);" rel="noopener">' + text + '</a>';

  if (info.apMode) {
    e.innerHTML = 'Im AP-Modus kein Abgleich möglich — ' +
      '<a href="' + UPDATE_BASIS + '" style="color:var(--accent);" ' +
      'target="_blank" rel="noopener">tlp.i-rensen.de</a>';
    return;
  }

  e.textContent = 'prüfe auf neue Version …';
  fetch(UPDATE_INDEX, { cache: 'no-store' })
    .then(r => r.json())
    .then(idx => {
      const latest = idx.latest || '';
      if (!latest) { e.textContent = 'keine Versionsliste gefunden'; return; }
      // Das Schema 2026.09.0300 ist lexikografisch zugleich chronologisch.
      if (latest > info.version) {
        e.innerHTML = 'Neuer verfügbar: <b>' + latest + '</b> — ' +
          downloadLink(latest, 'firmware.bin laden');
        e.style.color = 'var(--warn)';
      } else {
        e.innerHTML = 'aktuell — neueste veröffentlichte: ' + latest + ', ' +
          downloadLink(latest, 'erneut laden');
        e.style.color = 'var(--muted)';
      }
    })
    .catch(() => {
      e.innerHTML = 'Abgleich nicht möglich — ' +
        '<a href="' + UPDATE_BASIS + '" style="color:var(--accent);" ' +
        'target="_blank" rel="noopener">tlp.i-rensen.de</a>';
    });
}

function updateFilePicked() {
  const f = document.getElementById('updateFile').files[0];
  const chosen = document.getElementById('updateChosen');
  chosen.textContent = f ? f.name + ' (' + (f.size / 1024).toFixed(0) + ' KB)' : '';
  updateFooterButton();
}

function startFirmwareUpload() {
  const f = document.getElementById('updateFile').files[0];
  if (!f) return;
  vibrate(30);

  const bar = document.getElementById('updateBar');
  const fill = document.getElementById('updateBarFill');
  const msg = document.getElementById('updateMsg');
  const start = document.getElementById('tabAction');

  bar.style.display = 'block';
  start.disabled = true;
  msg.style.color = 'var(--muted)';
  msg.textContent = 'übertrage … Gerät jetzt nicht ausschalten';

  // fetch() kennt keinen Upload-Fortschritt, XHR schon — und bei 1,2 MB
  // über WLAN will man sehen, dass etwas passiert.
  const form = new FormData();
  form.append('firmware', f, f.name);

  const xhr = new XMLHttpRequest();
  xhr.upload.onprogress = e => {
    if (e.lengthComputable) fill.style.width = (e.loaded / e.total * 100) + '%';
  };
  xhr.onload = () => {
    let antwort = {};
    try { antwort = JSON.parse(xhr.responseText); } catch (e) { /* leer */ }
    if (xhr.status === 200 && antwort.ok) {
      fill.style.width = '100%';
      msg.style.color = 'var(--ok)';
      msg.textContent = 'geschrieben — das Gerät startet neu';
      showRestartNotice('Firmware aktualisiert');
      setTimeout(() => location.reload(), 15000);
    } else {
      msg.style.color = 'var(--danger)';
      msg.textContent = antwort.error || ('fehlgeschlagen (HTTP ' + xhr.status + ')');
      start.disabled = false;
    }
  };
  xhr.onerror = () => {
    msg.style.color = 'var(--danger)';
    msg.textContent = 'Verbindung abgebrochen';
    start.disabled = false;
  };
  xhr.open('POST', '/update');
  xhr.send(form);
}
