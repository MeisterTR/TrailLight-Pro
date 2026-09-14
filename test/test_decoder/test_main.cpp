// Prueft tlp_remote.h gegen die gemessene Tastentabelle aus dem Sniffer-README
// und gegen die Befunde 1, 2 und 13 aus dem Code-Review vom 13.09.2026.
//
// Laeuft ohne Hardware:  pio test -e native
#include <unity.h>
#include <stdio.h>          // snprintf fuer die Fehlermeldungen
#include "tlp_remote.h"

// --- Simulierte Uhr ------------------------------------------------------
// Die Remote sendet ID 5 im 35-ms-Takt, also ruecken wir mit jedem Report um
// 35 ms vor. So laesst sich der Block-Timeout gezielt ausloesen, ohne echte
// Zeit zu verbrauchen.
static TlpRemote r;
static uint32_t  g_now;

static TlpButton tick(uint8_t id, const uint8_t* d, size_t len)
{
    g_now += 35;
    return r.feed(id, d, len, g_now);
}

static const uint8_t IDLE_A[3] = {0x01, 0xF8, 0x7F};
static const uint8_t IDLE_B[3] = {0x01, 0x18, 0x80};
static const uint8_t DOWN[3]   = {0x01, 0x00, 0x00};
static const uint8_t UP[3]     = {0x00, 0x00, 0x00};

static const uint8_t HOCH[3]   = {0x00, 0x00, 0x05};
static const uint8_t UNTEN[3]  = {0x00, 0xE0, 0xFC};
static const uint8_t LINKS[3]  = {0x96, 0x00, 0x00};
static const uint8_t RECHTS[3] = {0x6A, 0x0F, 0x00};

static const uint8_t PRE_HOCH[3]  = {0x3C, 0x80, 0x0C};
static const uint8_t PRE_MITTE[3] = {0xA0, 0x30, 0xE8};
static const uint8_t PRE_UL[3]    = {0xAA, 0x70, 0xF8};

static const uint8_t VOL_DOWN[2] = {0x01, 0x00};
static const uint8_t VOL_UP[2]   = {0x00, 0x00};

// Spielt einen kompletten Tastendruck-Block ab, wie ihn die Remote sendet:
// Vorspann auf ID5, Taste-1-an auf ID4, 3x Bewegung auf ID5, Taste-1-aus.
static TlpButton press(const uint8_t pre[3], const uint8_t mv[3])
{
    TlpButton out = TLP_NONE, b;

    tick(5, IDLE_A, 3);
    tick(5, pre, 3);
    tick(4, DOWN, 3);
    if (mv) for (int i = 0; i < 3; i++) {
        b = tick(5, mv, 3);
        if (b != TLP_NONE) out = b;
    }
    b = tick(4, UP, 3);
    if (b != TLP_NONE) out = b;
    return out;
}

void setUp(void)
{
    r.reset();
    g_now = 1000;
}

void tearDown(void) {}

// --- Die gemessene Tastentabelle ----------------------------------------
static void erwarte(TlpButton got, TlpButton want, const char* was)
{
    char msg[96];
    snprintf(msg, sizeof(msg), "%s: erkannt als '%s', erwartet '%s'",
             was, tlpButtonName(got), tlpButtonName(want));
    TEST_ASSERT_EQUAL_INT_MESSAGE((int)want, (int)got, msg);
}

void test_richtungstasten(void)
{
    erwarte(press(PRE_HOCH, HOCH),   TLP_HOCH,   "hoch");
    erwarte(press(PRE_HOCH, UNTEN),  TLP_UNTEN,  "unten");
    erwarte(press(PRE_HOCH, LINKS),  TLP_LINKS,  "links");
    erwarte(press(PRE_HOCH, RECHTS), TLP_RECHTS, "rechts");
}

void test_tasten_ohne_bewegung(void)
{
    // Mitte und untere linke Taste senden keine Bewegung -- sie werden am
    // Vorspann-Frame auseinandergehalten.
    erwarte(press(PRE_MITTE, nullptr), TLP_MITTE,       "Mitte");
    erwarte(press(PRE_UL,    nullptr), TLP_UNTEN_LINKS, "untere Taste links");
}

void test_consumer_taste(void)
{
    // ID 3, Bit 0 = Lautstaerke + = untere Taste rechts. Erst die Flanke
    // zaehlt, ein gehaltener Zustand darf nicht nachfeuern.
    tick(3, VOL_UP, 2);                 // Ausgangszustand einlesen
    erwarte(tick(3, VOL_DOWN, 2), TLP_UNTEN_RECHTS, "erster Druck");
    erwarte(tick(3, VOL_DOWN, 2), TLP_NONE,         "weiter gehalten");
    erwarte(tick(3, VOL_UP,   2), TLP_NONE,         "losgelassen");
    erwarte(tick(3, VOL_DOWN, 2), TLP_UNTEN_RECHTS, "erneut gedrueckt");
}

void test_leerlauf_ausserhalb_block(void)
{
    // ID 5 feuert im 35-ms-Takt durch und darf nie eine Taste liefern.
    for (int i = 0; i < 200; i++) {
        TlpButton b = tick(5, (i & 1) ? IDLE_A : IDLE_B, 3);
        erwarte(b, TLP_NONE, "Leerlauf ausserhalb eines Blocks");
    }
}

// --- Befund 1 und 28 -----------------------------------------------------
// Rauschen INNERHALB eines offenen Blocks. Genau dieser Pfad -- die
// Auswertung im ID-4-Release -- blieb frueher ungetestet. Ohne erkannte
// Bewegung und mit unbekanntem Vorspann fiel die Erkennung auf TLP_MITTE
// durch: aus einem Richtungsdruck wurde das Bremslicht.
void test_block_nur_mit_rauschen(void)
{
    tick(5, PRE_HOCH, 3);               // Vorspann gehoert zu "hoch"
    tick(4, DOWN, 3);                   // Block auf
    for (int i = 0; i < 20; i++) {      // 700 ms, bleibt unter dem Timeout
        tick(5, (i & 1) ? IDLE_A : IDLE_B, 3);
    }
    erwarte(tick(4, UP, 3), TLP_NONE, "Block ohne erkannte Bewegung");
}

// --- Befund 2 ------------------------------------------------------------
// Bleibt der abschliessende ID-4-Release aus, blieb der Block frueher fuer
// immer offen und jeder folgende Druck war um einen versetzt.
void test_verlorener_release(void)
{
    tick(5, PRE_HOCH, 3);
    tick(4, DOWN, 3);
    for (int i = 0; i < 3; i++) tick(5, HOCH, 3);
    // ... kein Release.

    g_now += TLP_BLOCK_TIMEOUT_MS + 100;

    erwarte(press(PRE_HOCH, LINKS),    TLP_LINKS, "Druck nach verlorenem Release");
    erwarte(press(PRE_MITTE, nullptr), TLP_MITTE, "danach Mitte");
}

// --- Befund 13 -----------------------------------------------------------
// Die Remote haelt eine Consumer-Taste, waehrend die Verbindung neu
// aufgebaut wird. reset() setzt consumer_ auf 0 -- der erste Report danach
// sah frueher wie eine frische Flanke aus und loeste einen Tastendruck aus,
// den nie jemand gemacht hat.
void test_kein_phantom_nach_reset(void)
{
    erwarte(tick(3, VOL_DOWN, 2), TLP_NONE, "gehaltene Taste nach reset");
    erwarte(tick(3, VOL_DOWN, 2), TLP_NONE, "weiter gehalten");
    erwarte(tick(3, VOL_UP,   2), TLP_NONE, "losgelassen");
    erwarte(tick(3, VOL_DOWN, 2), TLP_UNTEN_RECHTS, "jetzt echt gedrueckt");
}

int main(int, char**)
{
    UNITY_BEGIN();
    RUN_TEST(test_richtungstasten);
    RUN_TEST(test_tasten_ohne_bewegung);
    RUN_TEST(test_consumer_taste);
    RUN_TEST(test_leerlauf_ausserhalb_block);
    RUN_TEST(test_block_nur_mit_rauschen);
    RUN_TEST(test_verlorener_release);
    RUN_TEST(test_kein_phantom_nach_reset);
    return UNITY_END();
}
