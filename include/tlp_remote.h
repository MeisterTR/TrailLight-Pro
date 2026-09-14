/* tlp_remote.h — Tastenerkennung der TrailLightPro-Fernbedienung.
 *
 * Die Remote meldet sich als Maus an. Ein Tastendruck ist kein einzelner
 * Report, sondern ein Block: ID 4 zieht Maustaste 1 an, ID 5 liefert dreimal
 * die Bewegung, ID 4 laesst wieder los. feed() sammelt den Block und liefert
 * die Taste, sobald er vollstaendig ist.
 *
 * Bewusst frei von BLE und Hardware — so ohne Remote testbar.
 */
#pragma once
#include <stdint.h>
#include <string.h>

enum TlpButton : uint8_t {
    TLP_NONE = 0,
    TLP_HOCH, TLP_UNTEN, TLP_LINKS, TLP_RECHTS,
    TLP_MITTE, TLP_UNTEN_LINKS, TLP_UNTEN_RECHTS
};

/* Anzahl belegbarer Tasten (TLP_NONE zaehlt nicht mit). */
#define TLP_BUTTON_COUNT 7

/* Laenger darf ein Tastendruck-Block nicht offen stehen. Ein echter Block
 * dauert rund 150 ms (ID 5 feuert im 35-ms-Takt); geht der abschliessende
 * ID-4-Release verloren, bliebe er sonst fuer immer offen und jeder weitere
 * Druck waere um einen versetzt. */
#define TLP_BLOCK_TIMEOUT_MS 2000u

inline const char* tlpButtonName(TlpButton b)
{
    switch (b) {
        case TLP_HOCH:         return "hoch";
        case TLP_UNTEN:        return "unten";
        case TLP_LINKS:        return "links";
        case TLP_RECHTS:       return "rechts";
        case TLP_MITTE:        return "Mitte";
        case TLP_UNTEN_LINKS:  return "untere Taste links";
        case TLP_UNTEN_RECHTS: return "untere Taste rechts";
        default:               return "-";
    }
}

class TlpRemote {
public:
    /* Jeden Input-Report hier hineingeben. Liefert die Taste, sobald ein
     * Druck vollstaendig erkannt ist — sonst TLP_NONE.
     *
     * `nowMs` ist die aktuelle Zeit in Millisekunden (auf dem Geraet
     * millis()). Sie wird hereingereicht statt hier geholt, damit die Datei
     * frei von Hardware bleibt und der Test die Uhr stellen kann.          */
    TlpButton feed(uint8_t reportId, const uint8_t* d, size_t len, uint32_t nowMs);

    /* Bei jedem Verbindungsaufbau aufrufen. */
    void reset()
    {
        pressOpen_      = false;
        haveMove_       = false;
        consumer_       = 0;
        consumerPrimed_ = false;
        pressStart_     = 0;
        memset(lastPointer_, 0, sizeof(lastPointer_));
    }

private:
    static int16_t sign12(uint16_t raw)
    {
        return (raw & 0x0800) ? (int16_t)(raw | 0xF000) : (int16_t)raw;
    }

    /* Richtung aus einem ID-5-Frame. Achtung, das Steuerkreuz ist
     * gespiegelt: die Taste "hoch" sendet Y=+80.                           */
    static TlpButton direction(const uint8_t* d)
    {
        int16_t x = sign12((uint16_t)( d[0]       | ((d[1] & 0x0F) << 8)));
        int16_t y = sign12((uint16_t)((d[1] >> 4) |  (d[2]         << 4)));

        if (x == 0 && y == 0) return TLP_NONE;
        if (y == 0)           return (x > 0) ? TLP_LINKS : TLP_RECHTS;
        if (x == 0)           return (y > 0) ? TLP_HOCH  : TLP_UNTEN;
        return TLP_NONE;    /* beide Achsen belegt = Leerlauf-Rauschen */
    }

    static bool isFrame(const uint8_t* d, uint8_t a, uint8_t b, uint8_t c)
    {
        return d[0] == a && d[1] == b && d[2] == c;
    }

    uint8_t  lastPointer_[3] = { 0, 0, 0 };
    uint32_t pressStart_     = 0;
    uint8_t pressMove_[3]   = { 0, 0, 0 };
    bool    pressOpen_      = false;
    bool    haveMove_       = false;
    uint8_t consumer_       = 0;
    bool    consumerPrimed_ = false;   /* erster ID-3-Report nach reset() */
};

inline TlpButton TlpRemote::feed(uint8_t reportId, const uint8_t* d,
                                 size_t len, uint32_t nowMs)
{
    /* Verwaisten Block verwerfen: der Release ist ausgeblieben. Vorzeichenlose
     * Differenz, damit der Ueberlauf von millis() nichts kaputt macht. */
    if (pressOpen_ && (uint32_t)(nowMs - pressStart_) > TLP_BLOCK_TIMEOUT_MS) {
        pressOpen_ = false;
        haveMove_  = false;
    }

    if (reportId == 5 && len >= 3) {
        if (pressOpen_) {
            /* Erste saubere Einzelachse im Block ist die Richtung. */
            if (!haveMove_ && direction(d) != TLP_NONE) {
                memcpy(pressMove_, d, 3);
                haveMove_ = true;
            }
        } else {
            /* Ausserhalb eines Blocks: Vorspann fuer den naechsten Druck. */
            memcpy(lastPointer_, d, 3);
        }
        return TLP_NONE;
    }

    if (reportId == 4 && len >= 1) {
        if (d[0] & 0x01) {                       /* Maustaste 1 unten */
            if (!pressOpen_) {
                pressOpen_  = true;
                haveMove_   = false;
                pressStart_ = nowMs;
            }
            return TLP_NONE;
        }
        if (!pressOpen_) return TLP_NONE;        /* Release ohne Druck */
        pressOpen_ = false;

        if (haveMove_) return direction(pressMove_);

        /* Ohne Bewegung entscheidet der Vorspann-Frame. Beide Signaturen
         * werden ausdruecklich geprueft: frueher fiel alles Unbekannte auf
         * TLP_MITTE durch, sodass ein Richtungsdruck mit verlorenen
         * Bewegungsframes das Bremslicht schaltete statt der Schlusslichter. */
        if (isFrame(lastPointer_, 0xAA, 0x70, 0xF8)) return TLP_UNTEN_LINKS;
        if (isFrame(lastPointer_, 0xA0, 0x30, 0xE8)) return TLP_MITTE;
        return TLP_NONE;   /* Block unvollstaendig -- lieber nichts schalten */
    }

    if (reportId == 3 && len >= 1) {
        uint8_t bits = (uint8_t)(d[0] & 0x1F);

        /* Nach reset() steht consumer_ auf 0, also "nichts gedrueckt". Haelt
         * die Remote in dem Moment eine Consumer-Taste, sieht der erste
         * Report danach wie eine frische Flanke aus und loeste einen
         * Phantom-Druck aus. Der erste Report nach dem Zuruecksetzen wird
         * deshalb nur zum Einlesen des Ausgangszustands benutzt.          */
        if (!consumerPrimed_) {
            consumerPrimed_ = true;
            consumer_       = bits;
            return TLP_NONE;
        }

        uint8_t fresh = (uint8_t)(bits & ~consumer_);
        consumer_     = bits;
        if (fresh & 0x01) return TLP_UNTEN_RECHTS;
        return TLP_NONE;
    }

    return TLP_NONE;
}
