// Prueft tlp_remote.h gegen die gemessene Tastentabelle aus dem Sniffer-README.
#include "tlp_remote.h"
#include <stdio.h>

static int failures = 0;

// Spielt einen kompletten Tastendruck-Block ab, wie ihn die Remote sendet:
// Vorspann auf ID5, Taste-1-an auf ID4, 3x Bewegung auf ID5, Taste-1-aus.
static TlpButton press(TlpRemote& r, const uint8_t pre[3], const uint8_t mv[3])
{
    TlpButton out = TLP_NONE, b;
    const uint8_t idle[3] = {0x01, 0xF8, 0x7F};
    const uint8_t down[3] = {0x01, 0x00, 0x00};
    const uint8_t up[3]   = {0x00, 0x00, 0x00};

    r.feed(5, idle, 3);
    r.feed(5, pre, 3);
    r.feed(4, down, 3);
    if (mv) for (int i = 0; i < 3; i++) {
        b = r.feed(5, mv, 3);
        if (b != TLP_NONE) out = b;
    }
    b = r.feed(4, up, 3);
    if (b != TLP_NONE) out = b;
    return out;
}

static void check(const char* what, TlpButton got, TlpButton want)
{
    bool ok = (got == want);
    if (!ok) failures++;
    printf("%-24s -> %-22s %s\n", what, tlpButtonName(got),
           ok ? "ok" : "FEHLER, erwartet war anderes");
}

int main()
{
    TlpRemote r;
    r.reset();

    const uint8_t hoch[3]   = {0x00, 0x00, 0x05};
    const uint8_t unten[3]  = {0x00, 0xE0, 0xFC};
    const uint8_t links[3]  = {0x96, 0x00, 0x00};
    const uint8_t rechts[3] = {0x6A, 0x0F, 0x00};
    const uint8_t preHoch[3]   = {0x3C, 0x80, 0x0C};
    const uint8_t preMitte[3]  = {0xA0, 0x30, 0xE8};
    const uint8_t preUntenL[3] = {0xAA, 0x70, 0xF8};

    check("hoch",               press(r, preHoch,   hoch),   TLP_HOCH);
    check("unten",              press(r, preHoch,   unten),  TLP_UNTEN);
    check("links",              press(r, preHoch,   links),  TLP_LINKS);
    check("rechts",             press(r, preHoch,   rechts), TLP_RECHTS);
    check("Mitte",              press(r, preMitte,  nullptr), TLP_MITTE);
    check("untere Taste links", press(r, preUntenL, nullptr), TLP_UNTEN_LINKS);

    // ID 3, Bit 0 = Lautstaerke + = untere Taste rechts. Erst die Flanke zaehlt.
    const uint8_t volDown[2] = {0x01, 0x00};
    const uint8_t volUp[2]   = {0x00, 0x00};
    check("untere Taste rechts", r.feed(3, volDown, 2), TLP_UNTEN_RECHTS);
    check("  (Release, kein 2.)", r.feed(3, volUp, 2),  TLP_NONE);
    check("  (erneut gedrueckt)", r.feed(3, volDown, 2), TLP_UNTEN_RECHTS);

    // Leerlauf: ID 5 feuert im 35-ms-Takt und darf nie eine Taste liefern.
    const uint8_t idleA[3] = {0x01, 0xF8, 0x7F};
    const uint8_t idleB[3] = {0x01, 0x18, 0x80};
    TlpButton noise = TLP_NONE;
    for (int i = 0; i < 200; i++) {
        TlpButton b = r.feed(5, (i & 1) ? idleA : idleB, 3);
        if (b != TLP_NONE) noise = b;
    }
    check("200x Leerlauf ID5", noise, TLP_NONE);

    printf("\n%s\n", failures ? "FEHLGESCHLAGEN" : "alle Faelle bestanden");
    return failures ? 1 : 0;
}
