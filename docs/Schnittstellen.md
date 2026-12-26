# Schnittstellen

[← zurück zur Startseite](../README.md)

Alles, was die Weboberfläche kann, geht auch per HTTP, zum Beispiel aus einem eigenen Skript. MQTT oder eine fertige Anbindung an Home Assistant gibt es nicht.

> [!WARNING]
> Die Schnittstelle hat **keinen Passwortschutz**. Nutze sie nur im eigenen Netz.

Die Adresse ist `http://traillightpro.local`, im eigenen WLAN des Geräts `http://192.168.4.1`. Antworten kommen als JSON.

- [Schalten und Zustand](#schalten-und-zustand)
- [Einstellungen](#einstellungen)
- [Fernbedienung](#fernbedienung)
- [Firmware](#firmware)

## Schalten und Zustand

| Aufruf | Wirkung |
|---|---|
| `GET /toggle?pin=N` | Leuchte umschalten |
| `GET /toggle?pin=N&state=1` | Leuchte einschalten, mit `state=0` ausschalten |
| `GET /status` | Zustand aller Leuchten |
| `GET /battery` | Akku und Betriebsart |

Die Leuchten zählen ab 0:

| `pin` | Leuchte |
|---|---|
| 0 | Schlusslicht links |
| 1 | Schlusslicht rechts |
| 2 | Blinker links |
| 3 | Blinker rechts |
| 4 | Bremslicht |
| 5 | Nebelschlussleuchte |
| 6 | Rückfahrscheinwerfer |

**Beispiel:** Blinker links einschalten.

```powershell
curl.exe "http://traillightpro.local/toggle?pin=2&state=1"
```

```json
{"status":"success","state":1,"power":41,"shed":""}
```

- `power` ist die Summe aller eingeschalteten Leuchten in Watt, gerechnet, nicht gemessen.
- `shed` nennt Leuchten, die wegen der [Leistungsgrenze](Funktionen.md#leistungsgrenze) ausgegangen sind.
- Passt es trotzdem nicht, kommt `{"status":"error","message":"Leistungsgrenze überschritten","currentPower":…}`.
- Fehlt `pin` oder gibt es die Nummer nicht, antwortet das Gerät mit Status 400.

`/status` liefert die sieben Leuchten in derselben Reihenfolge, 1 heißt an:

```json
[1,1,1,0,0,0,0]
```

`/battery`:

```json
{"percent":78,"voltage":1.89,"volts":11.35,"state":"ok","mode":"wifi"}
```

| Feld | Bedeutung |
|---|---|
| `percent` | Ladestand in Prozent, [mit Vorsicht zu lesen](Einbau.md#akkuanzeige) |
| `voltage` | gemessene Spannung am Eingang des ESP32 |
| `volts` | daraus berechnete Akkuspannung |
| `state` | `ok`, `low` (unter 20 %) oder `critical` (unter 10 %) |
| `mode` | `wifi` im eigenen WLAN, `ap` im Netz des Geräts |

## Einstellungen

| Aufruf | Wirkung |
|---|---|
| `POST /saveall` | Einstellungen speichern |
| `GET /scanwifi` | WLANs suchen |

`/saveall` erwartet Formularfelder:

| Feld | Pflicht | Bedeutung |
|---|---|---|
| `duration` | ja | Sekunden je Leuchte im Testlauf, 1 bis 10 |
| `ssid` | ja | Name des WLANs |
| `password` | ja | Passwort des WLANs |
| `shutoff` | nein | Ruheabschaltung in Minuten, 0 bis 120, 0 heißt nie |

`ssid` und `password` werden immer übernommen, auch wenn sie leer sind. Ändern sie sich, meldet die Antwort `"restart":true`, und das Gerät startet neu.

`/scanwifi` startet die Suche und antwortet mit `{"scanning":true,"networks":[]}`. Frag weiter ab, bis die Liste kommt. Jeder Eintrag enthält `ssid`, `rssi` und `encrypted`.

## Fernbedienung

| Aufruf | Wirkung |
|---|---|
| `GET /remote/config` | Zustand, gekoppeltes Gerät, Tasten und mögliche Aktionen |
| `POST /remote/save` | Belegung und Gerät speichern |
| `POST /remote/scan` | 6 Sekunden nach Fernbedienungen suchen |
| `GET /remote/scan` | Ergebnis der Suche |
| `POST /remote/action` | `do=connect`, `do=disconnect` oder `do=forget` |

Felder von `/remote/save`:

| Feld | Bedeutung |
|---|---|
| `enabled` | `1` schaltet die Fernbedienung ein. Fehlt das Feld, wird sie ausgeschaltet |
| `mac`, `type`, `name` | Gerät aus der Suche. Ohne Angabe bleibt das gekoppelte |
| `map` | sieben Nummern mit Komma, eine Aktion je Taste. Die Reihenfolge steht in `buttons`, die Nummern in `actions` von `/remote/config` |

## Firmware

| Aufruf | Wirkung |
|---|---|
| `GET /update/info` | Version, Erstellungsdatum, Größe, letzter Fehler |
| `POST /update` | neue Firmware hochladen, danach startet das Gerät neu |

```powershell
curl.exe -F "firmware=@firmware.bin" http://traillightpro.local/update
```

Hat es geklappt, kommt `{"ok":true}`, sonst Status 400 mit dem Grund:

```json
{"ok":false,"error":"Das ist kein ESP32-Image (Kennbyte 0xE9 fehlt)"}
```

Kommt 30 Sekunden lang nichts mehr an, bricht das Gerät ab. Die alte Firmware läuft weiter.
