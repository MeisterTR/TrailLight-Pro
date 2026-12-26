# Änderungen

Alle nennenswerten Änderungen an TrailLight Pro. Fertige Dateien gibt es unter [Releases](../../releases) und auf [tlp.i-rensen.de](https://tlp.i-rensen.de/).

## 2026.09.0340 (19.09.2026)

### Neu
- Zweite Fernbedienung: Neben der `BLE-M3` läuft jetzt auch die `Beauty-R1`. Das Gerät erkennt beim Verbinden selbst, welche es ist, und zeigt die passenden Tastennamen.

## 2026.09.0330 (16.09.2026)

### Neu
- Die Installer-Seite bietet die Firmware auch als Datei an, für das Update mit dem Handy.

Die Firmware selbst ist gegenüber 0320 unverändert.

## 2026.09.0320 (16.09.2026)

> Diese Version braucht **einmal das Kabel**, weil sich die Speicheraufteilung geändert hat. Danach gehen Updates über WLAN. Einstellungen und Kopplung bleiben erhalten.

### Neu
- Firmware-Update über die Weboberfläche.
- Einstellungen in vier Reitern: Gerät, Verbindung, Fernbedienung, Update.
- Releases entstehen automatisch aus der Versionsnummer.

### Geändert
- CSS und JavaScript stecken in der Firmware. Ein Update braucht nur noch eine Datei.
- Unbekannte Adressen beantwortet das Gerät mit 404 statt mit 500.

## 2026.09.0300 (14.09.2026)

Große Durchsicht des gesamten Codes, 41 von 44 gefundenen Punkten sind behoben.

### Behoben
- **Fernbedienung schaltete die falsche Leuchte:** Aus einem Druck auf das Steuerkreuz konnte das Bremslicht werden. Nach einem verlorenen Signal war jeder weitere Tastendruck um einen versetzt.
- **Relais beim Einschalten:** Die Ausgänge waren in den ersten Sekunden nicht eindeutig ausgeschaltet.
- **WLAN-Suche** lieferte nie ein Ergebnis.
- **WLAN-Ausfall im Betrieb:** Das Gerät blieb unerreichbar. Jetzt macht es nach 30 Sekunden sein eigenes Netz auf.
- **WLAN-Daten speichern** meldete einen Fehler, obwohl alles gespeichert war. Umlaute im Passwort gingen verloren.
- **Kopplung löschen** vergisst die Fernbedienung jetzt wirklich, vorher verband sie sich gleich wieder.
- **Testdauer** wird auf 1 bis 10 Sekunden begrenzt. Ein ungültiger Wert konnte eine Leuchte dauerhaft anlassen.
- Fehlt das Dateisystem, zeigt das die Status-LED, statt dass es still neu angelegt wird.

### Neu
- Jeder Push wird automatisch gebaut und getestet.
- Die Installer-Seite hat eine eigene Adresse: [tlp.i-rensen.de](https://tlp.i-rensen.de/).

## 2026.09.0215 (13.09.2026)

### Neu
- Flashen direkt im Browser, ohne Programmierumgebung.

## 2026.09.0212 (12.09.2026)

### Neu
- Neue Weboberfläche: Jede Leuchte leuchtet in ihrer echten Farbe.
- Bluetooth-Fernbedienung `BLE-M3` mit frei belegbaren Tasten.
- Ruheabschaltung zum Schutz des Akkus.

## Davor (Mai bis Oktober 2025)

Erste Fassung mit Weboberfläche, Testlauf, WLAN-Einrichtung, Akkuanzeige und Status-LED.
