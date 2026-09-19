/* beauty_remote.h — Tastenerkennung der Fernbedienung "Beauty-R1".
 *
 * Die zweite Remote sieht aus wie die TrailLightPro, ist innen aber ein
 * voellig anderes Geraet: ein HID-Digitizer (Touchpad) mit ABSOLUTEN
 * Koordinaten. Jeder Tastendruck loest eine fest einprogrammierte
 * Wischgeste aus — acht Schritte a 300 Einheiten im 12-ms-Takt, eine Achse
 * konstant. Nichts davon ist gemessene Fingerbewegung.
 *
 * Kanaele (die ganze Report Map steht im Sniffer-README):
 *   ID 6  Digitizer, 5 Byte:  Byte0 Bit0 = Tip Switch, Bit1 = In Range,
 *                             Byte1..2 X (LE, 0..4095), Byte3..4 Y (LE).
 *                             Bit 2..7 von Byte 0 sind Padding = Muell.
 *   ID 3  Consumer-Bitmap, Bit0 = Vol+, Bit1 = Vol-.
 *
 * Zwei Eigenheiten, die beim Lesen sonst ueberraschen:
 *   - Das Steuerkreuz ist gespiegelt: "hoch" laesst Y WACHSEN, "links"
 *     laesst X wachsen. Genau wie bei der TrailLightPro.
 *   - Die untere der beiden unteren Tasten sendet abwechselnd Vol- und
 *     Vol+. Das ist EINE Taste mit ZWEI Codes, kein Tippfehler; beide Bits
 *     zeigen deshalb auf dieselbe Taste.
 *
 * Die obere der beiden unteren Tasten sendet ueberhaupt keinen Kontakt,
 * nur einen Hover-Frame an einer festen Stelle. Der kommt aber auch bei
 * jedem Druck der unteren Taste vor. Sie laesst sich deshalb nur negativ
 * erkennen: Hover, und danach passiert im Fenster nichts mehr. Dafuer gibt
 * es tick(), das regelmaessig laufen muss.
 *
 * Bewusst frei von BLE und Hardware — so ohne Remote testbar.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>

/* Reihenfolge absichtlich gleich wie bei TlpButton in tlp_remote.h: die
 * BLE-Schicht und das EEPROM fuehren nur EINE Tastenbelegung fuer beide
 * Fernbedienungen. tlp_ble.cpp sichert das mit static_assert ab.          */
enum BeautyButton : uint8_t {
    BR1_NONE = 0,
    BR1_HOCH, BR1_UNTEN, BR1_LINKS, BR1_RECHTS,
    BR1_MITTE, BR1_UNTEN_OBEN, BR1_UNTEN_UNTEN
};

#define BR1_BUTTON_COUNT 7

/* So lange wird nach einem Hover-Frame gewartet, bevor er als "untere
 * Taste oben" gilt. Gemessen lief der Hover dem ID-3-Report der ANDEREN
 * Taste bis zu 190 ms voraus — kuerzer darf das Fenster nicht sein.       */
#define BR1_HOVER_WINDOW_MS   300u

/* Nach einem Kontakt oder einem Consumer-Report kommt ein Hover-Frame als
 * Nachlaeufer (~40 ms). Der darf keinen Tastendruck ausloesen.            */
#define BR1_QUIET_MS          400u

/* Laenger darf eine Geste nicht offen stehen. Echt dauert sie rund 100 ms
 * (8 Frames im 12-ms-Takt). Geht der abschliessende Frame verloren, bliebe
 * der Block sonst fuer immer offen.                                       */
#define BR1_BLOCK_TIMEOUT_MS  2000u

/* Ab dieser Strecke ist es eine Wischgeste und kein Tippen. Eine echte
 * Geste laeuft ueber rund 2100 Einheiten, ein Schritt sind 300.           */
#define BR1_SWIPE_MIN         300

/* Toleranz um die beiden gemessenen Tipp-Punkte. Sie liegen 250 Einheiten
 * auseinander, 64 trennt sie sicher.                                      */
#define BR1_TAP_TOLERANZ      64

/* Die beiden gemessenen Tipp-Punkte. */
#define BR1_MITTE_X   1264
#define BR1_MITTE_Y   1652
#define BR1_UNTEN_X   1007
#define BR1_UNTEN_Y   1696

inline const char* beautyButtonName(BeautyButton b)
{
    switch (b) {
        case BR1_HOCH:        return "hoch";
        case BR1_UNTEN:       return "unten";
        case BR1_LINKS:       return "links";
        case BR1_RECHTS:      return "rechts";
        case BR1_MITTE:       return "Mitte";
        case BR1_UNTEN_OBEN:  return "untere Taste oben";
        case BR1_UNTEN_UNTEN: return "untere Taste unten";
        default:              return "-";
    }
}

class BeautyRemote {
public:
    /* Jeden Input-Report hier hineingeben. `nowMs` ist die aktuelle Zeit in
     * Millisekunden (auf dem Geraet millis()) — sie wird hereingereicht
     * statt hier geholt, damit die Datei frei von Hardware bleibt und der
     * Test die Uhr stellen kann.                                          */
    BeautyButton feed(uint8_t reportId, const uint8_t* d, size_t len,
                      uint32_t nowMs);

    /* Muss regelmaessig laufen, sonst faellt "untere Taste oben" komplett
     * aus: sie hat keinen eigenen Code und wird erst erkannt, wenn nach dem
     * Hover-Frame das Fenster verstreicht, ohne dass etwas nachkommt.     */
    BeautyButton tick(uint32_t nowMs);

    /* Bei jedem Verbindungsaufbau aufrufen. */
    void reset()
    {
        contact_        = false;
        hoverArmed_     = false;
        consumer_       = 0;
        consumerPrimed_ = false;
        contactAt_      = 0;
        hoverAt_        = 0;
        lastActivity_   = 0;
        x0_ = y0_ = x1_ = y1_ = 0;
    }

private:
    static bool nearVal(uint16_t v, int ref)
    {
        return abs((int)v - ref) <= BR1_TAP_TOLERANZ;
    }

    bool     contact_        = false;  /* Geste laeuft (Tip Switch lag an) */
    uint32_t contactAt_      = 0;      /* Beginn der Geste                 */
    uint16_t x0_ = 0, y0_    = 0;      /* erster Frame der Geste           */
    uint16_t x1_ = 0, y1_    = 0;      /* letzter brauchbarer Frame        */
    bool     hoverArmed_     = false;
    uint32_t hoverAt_        = 0;
    uint32_t lastActivity_   = 0;      /* letzter Kontakt / Consumer       */
    uint8_t  consumer_       = 0;      /* Bits von ID 3, fuer die Flanke   */
    bool     consumerPrimed_ = false;  /* erster ID-3-Report nach reset()  */
};

inline BeautyButton BeautyRemote::tick(uint32_t nowMs)
{
    /* Verwaiste Geste verwerfen. Vorzeichenlose Differenz, damit der
     * Ueberlauf von millis() nichts kaputt macht.                         */
    if (contact_ && (uint32_t)(nowMs - contactAt_) > BR1_BLOCK_TIMEOUT_MS) {
        contact_ = false;
    }

    if (hoverArmed_ && (uint32_t)(nowMs - hoverAt_) > BR1_HOVER_WINDOW_MS) {
        hoverArmed_ = false;
        return BR1_UNTEN_OBEN;
    }
    return BR1_NONE;
}

inline BeautyButton BeautyRemote::feed(uint8_t reportId, const uint8_t* d,
                                       size_t len, uint32_t nowMs)
{
    if (contact_ && (uint32_t)(nowMs - contactAt_) > BR1_BLOCK_TIMEOUT_MS) {
        contact_ = false;
    }

    if (reportId == 3 && len >= 1) {
        uint8_t bits = (uint8_t)(d[0] & 0x1F);

        /* Ein Hover-Frame davor gehoerte zu genau diesem Druck. */
        hoverArmed_   = false;
        lastActivity_ = nowMs;

        /* Wie bei der TrailLightPro: haelt die Remote beim Verbindungsaufbau
         * gerade eine Taste, saehe der erste Report danach wie eine frische
         * Flanke aus. Der erste Report liest deshalb nur den Ausgangszustand
         * ein.                                                             */
        if (!consumerPrimed_) {
            consumerPrimed_ = true;
            consumer_       = bits;
            return BR1_NONE;
        }

        uint8_t fresh = (uint8_t)(bits & ~consumer_);
        consumer_     = bits;

        /* Bit 0 (Vol+) und Bit 1 (Vol-) sind dieselbe Taste — sie kippt bei
         * jedem Druck. Genau deshalb traegt die Flankenauswertung hier auch
         * dann, wenn zwischen zwei Druecken kein Nullreport kommt.         */
        if (fresh & 0x03) return BR1_UNTEN_UNTEN;
        return BR1_NONE;
    }

    if (reportId != 6 || len < 5) return BR1_NONE;

    const bool     tip = (d[0] & 0x01) != 0;
    const bool     rng = (d[0] & 0x02) != 0;
    const uint16_t x   = (uint16_t)(d[1] | (d[2] << 8));
    const uint16_t y   = (uint16_t)(d[3] | (d[4] << 8));

    if (tip) {
        hoverArmed_   = false;
        lastActivity_ = nowMs;
        if (!contact_) {
            contact_   = true;
            contactAt_ = nowMs;
            x0_ = x; y0_ = y;
        }
        x1_ = x; y1_ = y;
        return BR1_NONE;
    }

    if (contact_) {                     /* Geste zu Ende, jetzt entscheiden */
        contact_      = false;
        lastActivity_ = nowMs;

        /* Der letzte Frame einer Wischgeste traegt den Endpunkt oft schon
         * ohne Tip Switch, aber noch "in range" — der zaehlt mit. Das lose
         * Release-Frame danach (auch In Range aus) traegt dagegen veraltete
         * Koordinaten und wird verworfen.                                  */
        if (rng) { x1_ = x; y1_ = y; }

        const int dx = (int)x1_ - (int)x0_;
        const int dy = (int)y1_ - (int)y0_;

        if (abs(dx) >= BR1_SWIPE_MIN || abs(dy) >= BR1_SWIPE_MIN) {
            /* Achtung: das Steuerkreuz ist gespiegelt. */
            if (abs(dx) > abs(dy)) return (dx > 0) ? BR1_LINKS : BR1_RECHTS;
            if (abs(dy) > abs(dx)) return (dy > 0) ? BR1_HOCH  : BR1_UNTEN;
            return BR1_NONE;            /* beide Achsen gleich = kein Muster */
        }

        /* Kaum Strecke: ein Tipp. Der bei (1007, 1696) gehoert zur unteren
         * Taste — die hat ID 3 schon gemeldet, hier faellt er durch.       */
        if (nearVal(x0_, BR1_MITTE_X) && nearVal(y0_, BR1_MITTE_Y)) {
            return BR1_MITTE;
        }
        return BR1_NONE;
    }

    /* Kein Kontakt: Hover-Frame. Nur scharf machen, wenn vorher Ruhe war —
     * sonst faengt der Nachlaeufer eines anderen Drucks die Taste ab.      */
    if (rng && nearVal(x, BR1_UNTEN_X) && nearVal(y, BR1_UNTEN_Y)
            && (uint32_t)(nowMs - lastActivity_) > BR1_QUIET_MS) {
        hoverArmed_ = true;
        hoverAt_    = nowMs;
    }
    return BR1_NONE;
}
