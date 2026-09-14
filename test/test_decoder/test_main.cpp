// Prueft tlp_remote.h gegen die gemessene Tastentabelle aus dem Sniffer-README
// und gegen die Befunde 1 und 2 aus dem Code-Review vom 13.09.2026.
#include "tlp_remote.h"
#include <stdio.h>

static int failures = 0;

// Simulierte Uhr. Die Remote sendet ID 5 im 35-ms-Takt, also ruecken wir mit
// jedem Report um 35 ms vor. So laesst sich der Block-Timeout gezielt
// ausloesen, ohne echte Zeit zu verbrauchen.
static uint32_t g_now = 1000;

static TlpButton tick(TlpRemote& r, uint8_t id, const uint8_t* d, size_t len)
{
    g_now += 35;
    return r.feed(id, d, len, g_now);
}

static const uint8_t IDLE_A[3] = {0x01, 0xF8, 0x7F};
static const uint8_t IDLE_B[3] = {0x01, 0x18, 0x80};
static const uint8_t DOWN[3]   = {0x01, 0x00, 0x00};
static const uint8_t UP[3]     = {0x00, 0x00, 0x00};

// Spielt einen kompletten Tastendruck-Block ab, wie ihn die Remote sendet:
// Vorspann auf ID5, Taste-1-an auf ID4, 3x Bewegung auf ID5, Taste-1-aus.
static TlpButton press(TlpRemote& r, const uint8_t pre[3], const uint8_t mv[3])
{
    TlpButton out = TLP_NONE, b;

    tick(r, 5, IDLE_A, 3);
    tick(r, 5, pre, 3);
    tick(r, 4, DOWN, 3);
    if (mv) for (int i = 0; i < 3; i++) {
        b = tick(r, 5, mv, 3);
        if (b != TLP_NONE) out = b;
    }
    b = tick(r, 4, UP, 3);
    if (b != TLP_NONE) out = b;
    return out;
}

static void check(const char* what, TlpButton got, TlpButton want)
{
    bool ok = (got == want);
    if (!ok) failures++;
    printf("%-34s -> %-20s %s\n", what, tlpButtonName(got),
           ok ? "ok" : "FEHLER");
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

    printf("-- gemessene Tastentabelle --------------------------------\n");
    check("hoch",               press(r, preHoch,   hoch),    TLP_HOCH);
    check("unten",              press(r, preHoch,   unten),   TLP_UNTEN);
    check("links",              press(r, preHoch,   links),   TLP_LINKS);
    check("rechts",             press(r, preHoch,   rechts),  TLP_RECHTS);
    check("Mitte",              press(r, preMitte,  nullptr), TLP_MITTE);
    check("untere Taste links", press(r, preUntenL, nullptr), TLP_UNTEN_LINKS);

    // ID 3, Bit 0 = Lautstaerke + = untere Taste rechts. Erst die Flanke zaehlt.
    const uint8_t volDown[2] = {0x01, 0x00};
    const uint8_t volUp[2]   = {0x00, 0x00};
    check("untere Taste rechts",   tick(r, 3, volDown, 2), TLP_UNTEN_RECHTS);
    check("  Release, kein zweiter", tick(r, 3, volUp, 2),   TLP_NONE);
    check("  erneut gedrueckt",      tick(r, 3, volDown, 2), TLP_UNTEN_RECHTS);

    printf("\n-- Leerlauf ------------------------------------------------\n");

    // Ausserhalb eines Blocks darf Rauschen nie eine Taste liefern.
    TlpButton noise = TLP_NONE;
    for (int i = 0; i < 200; i++) {
        TlpButton b = tick(r, 5, (i & 1) ? IDLE_A : IDLE_B, 3);
        if (b != TLP_NONE) noise = b;
    }
    check("200x Leerlauf ausserhalb Block", noise, TLP_NONE);

    // Befund 28: dasselbe INNERHALB eines offenen Blocks. Genau dieser Pfad
    // — die Auswertung im ID-4-Release — blieb vorher ungetestet.
    // Befund 1: ohne erkannte Bewegung und mit unbekanntem Vorspann darf
    // nichts geschaltet werden. Frueher fiel das auf TLP_MITTE durch, ein
    // Richtungsdruck haette also das Bremslicht geschaltet.
    r.reset();
    g_now += 100;
    tick(r, 5, preHoch, 3);            // Vorspann: gehoert zu "hoch"
    tick(r, 4, DOWN, 3);               // Block auf
    for (int i = 0; i < 20; i++) {     // 700 ms, bleibt unter dem Timeout
        tick(r, 5, (i & 1) ? IDLE_A : IDLE_B, 3);
    }
    check("Block nur mit Rauschen", tick(r, 4, UP, 3), TLP_NONE);

    printf("\n-- Befund 2: verlorener Release ----------------------------\n");

    // Block oeffnen, Bewegung "hoch" einspeisen, Release faellt aus.
    r.reset();
    tick(r, 5, preHoch, 3);
    tick(r, 4, DOWN, 3);
    for (int i = 0; i < 3; i++) tick(r, 5, hoch, 3);
    // ... kein ID-4-Release. Ohne Timeout bliebe der Block fuer immer offen.

    // Genug Zeit verstreichen lassen, damit der Block verfaellt.
    g_now += TLP_BLOCK_TIMEOUT_MS + 100;

    // Der naechste Druck muss wieder korrekt erkannt werden. Ohne den Fix
    // waere haveMove_/pressMove_ noch auf "hoch" und jeder folgende Druck
    // um einen versetzt.
    check("Druck nach verlorenem Release", press(r, preHoch, links), TLP_LINKS);

    // Und der Vorspann darf dabei nicht eingefroren sein: "Mitte" braucht
    // einen frischen lastPointer_.
    check("  danach Mitte",  press(r, preMitte, nullptr), TLP_MITTE);

    printf("\n-- Befund 13: kein Phantom nach reset() --------------------\n");

    // Die Remote haelt eine Consumer-Taste, waehrend die Verbindung neu
    // aufgebaut wird. reset() setzt consumer_ auf 0 -- der erste Report
    // danach sah frueher wie eine frische Flanke aus und loeste einen
    // Tastendruck aus, den nie jemand gemacht hat.
    r.reset();
    check("gehaltene Taste nach reset", tick(r, 3, volDown, 2), TLP_NONE);
    check("  weiter gehalten",          tick(r, 3, volDown, 2), TLP_NONE);
    check("  losgelassen",              tick(r, 3, volUp, 2),   TLP_NONE);
    check("  jetzt echt gedrueckt",     tick(r, 3, volDown, 2), TLP_UNTEN_RECHTS);

    printf("\n%s\n", failures ? "FEHLGESCHLAGEN" : "alle Faelle bestanden");
    return failures ? 1 : 0;
}
