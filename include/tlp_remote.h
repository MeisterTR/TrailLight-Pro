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
     * Druck vollstaendig erkannt ist — sonst TLP_NONE.                     */
    TlpButton feed(uint8_t reportId, const uint8_t* d, size_t len);

    /* Bei jedem Verbindungsaufbau aufrufen. */
    void reset()
    {
        pressOpen_ = false;
        haveMove_  = false;
        consumer_  = 0;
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

    uint8_t lastPointer_[3] = { 0, 0, 0 };
    uint8_t pressMove_[3]   = { 0, 0, 0 };
    bool    pressOpen_      = false;
    bool    haveMove_       = false;
    uint8_t consumer_       = 0;
};

inline TlpButton TlpRemote::feed(uint8_t reportId, const uint8_t* d, size_t len)
{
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
            if (!pressOpen_) { pressOpen_ = true; haveMove_ = false; }
            return TLP_NONE;
        }
        if (!pressOpen_) return TLP_NONE;        /* Release ohne Druck */
        pressOpen_ = false;

        if (haveMove_) return direction(pressMove_);

        /* Ohne Bewegung entscheidet der Vorspann-Frame. */
        bool untenLinks = lastPointer_[0] == 0xAA
                       && lastPointer_[1] == 0x70
                       && lastPointer_[2] == 0xF8;
        return untenLinks ? TLP_UNTEN_LINKS : TLP_MITTE;
    }

    if (reportId == 3 && len >= 1) {
        uint8_t bits  = (uint8_t)(d[0] & 0x1F);
        uint8_t fresh = (uint8_t)(bits & ~consumer_);
        consumer_     = bits;
        if (fresh & 0x01) return TLP_UNTEN_RECHTS;
        return TLP_NONE;
    }

    return TLP_NONE;
}
