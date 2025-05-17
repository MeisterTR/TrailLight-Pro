// script.js
document.addEventListener('DOMContentLoaded', function() {
  // Initialisierung und Event-Listener
  initMaterialInputs();
  setupRippleEffects();
  setupModalCloseHandlers();
  
  // Initiale Statusabfragen
  updateStatus();
  loadStatus();
  
  // Regelmäßige Aktualisierungen
  setInterval(updateStatus, 30000);
});

function initMaterialInputs() {
  const inputs = document.querySelectorAll('.mdc-text-field__input');
  inputs.forEach(input => {
    input.addEventListener('focus', function() {
      this.parentNode.querySelector('.mdc-text-field__label').style.color = '#3700B3';
      this.parentNode.querySelector('.mdc-text-field__input').style.borderBottomColor = '#3700B3';
    });

    input.addEventListener('blur', function() {
      this.parentNode.querySelector('.mdc-text-field__label').style.color = '#6200EE';
      this.parentNode.querySelector('.mdc-text-field__input').style.borderBottomColor = '#6200EE';
    });
  });
}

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
        if (data.state == 1) {
          btn.classList.remove('off');
        } else {
          btn.classList.add('off');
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
        const btn = document.getElementById("btn" + i);
        if (states[i] == 1) {
          btn.classList.remove('off');
        } else {
          btn.classList.add('off');
        }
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
  
  let bgColor, iconColor, icon;
  if (voltage < 1.5) {
    bgColor = "#FFEBEE";
    iconColor = "#F44336";
    icon = "battery_alert";
  } else if (voltage < 1.8) {
    bgColor = "#FFF3E0";
    iconColor = "#FB8C00";
    icon = "battery_std";
  } else {
    bgColor = "#E8F5E9";
    iconColor = "#4CAF50";
    icon = "battery_full";
  }
  
  batteryChip.style.backgroundColor = bgColor;
  batteryChip.querySelector(".mdc-chip__icon").style.color = iconColor;
  batteryChip.querySelector(".mdc-chip__icon i").textContent = icon;
  batteryChip.querySelector(".mdc-chip__text").textContent = `${(voltage * 6).toFixed(2)}V`;
}

function openSettings() {
  vibrate(30);
  document.getElementById("settingsModal").style.display = "block";
}

function closeModal() {
  document.getElementById("settingsModal").style.display = "none";
}

function saveAllSettings() {
  vibrate(30);
  const duration = document.getElementById("testDuration").value;
  const ssid = document.getElementById("wifiSsid").value;
  const password = document.getElementById("wifiPassword").value;
  
  fetch("/saveall", {
    method: "POST",
    headers: {
      "Content-Type": "application/x-www-form-urlencoded",
    },
    body: "duration=" + duration + "&ssid=" + encodeURIComponent(ssid) + 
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

function startTestMode() {
  vibrate(50);
  const btn = document.getElementById("testAllBtn");
  btn.disabled = true;
  const progressContainer = document.getElementById("progressContainer");
  const progressBar = document.getElementById("progressBar");
  progressContainer.style.display = "block";
  progressBar.style.width = "100%";
  
  const duration = parseInt(document.getElementById("testDuration").value);
  const totalTestTime = duration * 7; // anzahl Pins
  let remainingTime = totalTestTime;
  let currentIndex = 0;
  let currentTestPin = null;

  document.querySelectorAll('.button.active').forEach(btn => {
    btn.classList.remove('active');
  });

  const updateProgress = () => {
    const progress = (remainingTime / totalTestTime) * 100;
    progressBar.style.width = progress + "%";
    
    if(progress < 20) {
      progressBar.style.background = "linear-gradient(to right, #FF5722, #FF9800)";
    }
  };

  const activateNextLight = () => {
    if (currentTestPin !== null) {
      fetch("/toggle?pin=" + currentTestPin + "&state=0");
      document.getElementById("btn"+currentTestPin).classList.remove('active');
    }

    if (currentIndex >= 7) { //azahl Outputs
      clearInterval(testInterval);
      btn.disabled = false;
      progressContainer.style.display = "none";
      return;
    }

    currentTestPin = currentIndex;
    fetch("/toggle?pin=" + currentTestPin + "&state=1")
      .then(() => {
        vibrate(50);
        document.getElementById("btn"+currentTestPin).classList.add('active');
      });
    
    currentIndex++;
  };

  activateNextLight();

  const testInterval = setInterval(() => {
    remainingTime--;
    updateProgress();
    
    if (remainingTime % duration === 0) {
      activateNextLight();
    }

    if (remainingTime <= 0) {
      clearInterval(testInterval);
    }
  }, 1000);
}

function scanWifiNetworks() {
  fetch('/scanwifi')
    .then(response => response.json())
    .then(networks => {
      const wifiList = document.getElementById('wifiList');
      wifiList.innerHTML = '';
      
      networks.forEach(network => {
        const item = document.createElement('div');
        item.style.padding = '10px';
        item.style.borderBottom = '1px solid #eee';
        item.style.display = 'flex';
        item.style.justifyContent = 'space-between';
        item.style.alignItems = 'center';
        
        const ssid = document.createElement('span');
        ssid.textContent = network.ssid;
        
        const strength = document.createElement('span');
        strength.style.color = network.rssi > -70 ? '#4CAF50' : network.rssi > -85 ? '#FFC107' : '#F44336';
        strength.textContent = '📶 ' + Math.min(100, 2 * (network.rssi + 100)) + '%';
        
        const lock = document.createElement('span');
        lock.textContent = network.encrypted ? '🔒' : '🔓';
        
        const selectBtn = document.createElement('button');
        selectBtn.textContent = 'Auswählen';
        selectBtn.style.padding = '5px 10px';
        selectBtn.style.borderRadius = '4px';
        selectBtn.style.border = 'none';
        selectBtn.style.backgroundColor = '#6200EE';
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
      
      document.getElementById('wifiModal').style.display = 'block';
    });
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