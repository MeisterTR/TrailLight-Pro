// Prueft beauty_remote.h gegen die gemessene Tastentabelle der Beauty-R1
// aus dem Sniffer-README (Messung vom 19.09.2026).
//
// Laeuft ohne Hardware:  pio test -e native
#include <unity.h>
#include <stdio.h>          // snprintf fuer die Fehlermeldungen
#include "beauty_remote.h"

// --- Simulierte Uhr ------------------------------------------------------
// Die Geste laeuft im 12-ms-Takt. Die Uhr wird von Hand gestellt, damit sich
// das Hover-Fenster und der Block-Timeout gezielt ausloesen lassen.
static BeautyRemote r;
static uint32_t     g_now;

static BeautyButton f6(uint8_t flags, uint16_t x, uint16_t y, uint32_t vor = 12)
{
    g_now += vor;
    uint8_t d[5] = { flags,
                     (uint8_t)(x & 0xFF), (uint8_t)(x >> 8),
                     (uint8_t)(y & 0xFF), (uint8_t)(y >> 8) };
    return r.feed(6, d, 5, g_now);
}

static BeautyButton f3(uint8_t bits, uint32_t vor = 12)
{
    g_now += vor;
    uint8_t d[2] = { bits, 0x00 };
    return r.feed(3, d, 2, g_now);
}

static BeautyButton warte(uint32_t vor)
{
    g_now += vor;
    return r.tick(g_now);
}

// Die gemessenen Endpunkte der vier Wischgesten.
#define SENKRECHT_X  1264
#define WAAGRECHT_Y  1616
#define OBEN_Y        752
#define UNTEN_Y      2852
#define LINKS_X       320
#define RECHTS_X     1360

// Eine Wischgeste, wie die Remote sie fest einprogrammiert sendet: acht
// Kontaktframes, dann der Endpunkt ohne Tip Switch aber noch "in range",
// zum Schluss ein loses Release-Frame mit veralteten Koordinaten.
static BeautyButton geste(uint16_t xa, uint16_t ya, uint16_t xe, uint16_t ye)
{
    BeautyButton out = BR1_NONE, b;

    for (int i = 0; i < 8; i++) {
        uint16_t x = (uint16_t)((int)xa + ((int)xe - (int)xa) * i / 7);
        uint16_t y = (uint16_t)((int)ya + ((int)ye - (int)ya) * i / 7);
        b = f6(0x07, x, y);
        if (b != BR1_NONE) out = b;
    }
    b = f6(0x62, xe, ye);               // Endpunkt, Tip schon aus
    if (b != BR1_NONE) out = b;
    b = f6(0x00, LINKS_X, WAAGRECHT_Y); // Release, Koordinaten veraltet
    if (b != BR1_NONE) out = b;
    return out;
}

// Ein Tipp: genau ein Kontaktframe, danach das Release.
static BeautyButton tipp(uint16_t x, uint16_t y)
{
    BeautyButton out = BR1_NONE, b;
    b = f6(0x07, x, y);
    if (b != BR1_NONE) out = b;
    b = f6(0x00, x, y);
    if (b != BR1_NONE) out = b;
    return out;
}

void setUp(void)
{
    r.reset();
    g_now = 10000;
}

void tearDown(void) {}

static void erwarte(BeautyButton got, BeautyButton want, const char* was)
{
    char msg[96];
    snprintf(msg, sizeof(msg), "%s: erkannt als '%s', erwartet '%s'",
             was, beautyButtonName(got), beautyButtonName(want));
    TEST_ASSERT_EQUAL_INT_MESSAGE((int)want, (int)got, msg);
}

// --- Die gemessene Tastentabelle ----------------------------------------
// Achtung: das Steuerkreuz ist gespiegelt. "hoch" laesst Y wachsen.
void test_richtungstasten(void)
{
    erwarte(geste(SENKRECHT_X, OBEN_Y,  SENKRECHT_X, UNTEN_Y), BR1_HOCH,   "hoch");
    erwarte(geste(SENKRECHT_X, UNTEN_Y, SENKRECHT_X, OBEN_Y),  BR1_UNTEN,  "unten");
    erwarte(geste(LINKS_X,  WAAGRECHT_Y, RECHTS_X, WAAGRECHT_Y), BR1_LINKS,  "links");
    erwarte(geste(RECHTS_X, WAAGRECHT_Y, LINKS_X,  WAAGRECHT_Y), BR1_RECHTS, "rechts");
}

void test_mitte_ist_ein_tipp(void)
{
    erwarte(tipp(BR1_MITTE_X, BR1_MITTE_Y), BR1_MITTE, "Mitte");
}

// Der Tipp der unteren Taste liegt woanders und gehoert nicht der Mitte.
// Gemeldet wird diese Taste ueber ID 3, hier darf nichts herausfallen.
void test_tipp_der_unteren_taste_ist_nicht_die_mitte(void)
{
    erwarte(tipp(BR1_UNTEN_X, BR1_UNTEN_Y), BR1_NONE, "Tipp unten links");
}

// --- Die untere Taste: eine Taste, zwei Codes ---------------------------
void test_untere_taste_kippt_zwischen_vol_plus_und_minus(void)
{
    // Wie bei der TrailLightPro liest der erste Report nach reset() nur den
    // Ausgangszustand ein -- sonst waere eine beim Verbindungsaufbau
    // gehaltene Taste ein Phantom-Druck.
    erwarte(f3(0x02), BR1_NONE, "erster Report nach reset");

    erwarte(f3(0x01, 1800), BR1_UNTEN_UNTEN, "Wechsel auf Vol+");
    erwarte(f3(0x02, 1800), BR1_UNTEN_UNTEN, "Wechsel zurueck auf Vol-");
    erwarte(f3(0x00, 40),   BR1_NONE,        "losgelassen");
    erwarte(f3(0x01, 1800), BR1_UNTEN_UNTEN, "erneut gedrueckt");
    erwarte(f3(0x01, 40),   BR1_NONE,        "weiter gehalten");
}

// --- Die Taste ohne eigenen Code ----------------------------------------
// "untere Taste oben" sendet nur einen Hover-Frame. Erkannt wird sie erst,
// wenn danach im Fenster nichts mehr kommt.
void test_untere_taste_oben(void)
{
    erwarte(f6(0x06, BR1_UNTEN_X, BR1_UNTEN_Y, 1000), BR1_NONE, "Hover allein");
    erwarte(warte(BR1_HOVER_WINDOW_MS - 50), BR1_NONE, "Fenster laeuft noch");
    erwarte(warte(100), BR1_UNTEN_OBEN, "Fenster abgelaufen");
    erwarte(warte(1000), BR1_NONE, "kein zweites Mal");
}

// Derselbe Hover-Frame kommt auch vor jedem Druck der unteren Taste --
// gemessen bis zu 190 ms davor. Dann darf er NICHT als eigene Taste gelten.
void test_hover_vor_der_unteren_taste_zaehlt_nicht(void)
{
    f3(0x02, 1000);                       // Ausgangszustand einlesen
    g_now += 1000;

    erwarte(f6(0x06, BR1_UNTEN_X, BR1_UNTEN_Y, 1000), BR1_NONE, "Hover");
    erwarte(f3(0x01, 190), BR1_UNTEN_UNTEN, "Druck 190 ms nach dem Hover");
    erwarte(warte(BR1_HOVER_WINDOW_MS + 100), BR1_NONE, "kein Phantom danach");
}

// Und andersherum: der Hover als Nachlaeufer, rund 40 ms NACH dem Druck.
void test_hover_nach_der_unteren_taste_zaehlt_nicht(void)
{
    f3(0x02, 1000);                       // Ausgangszustand einlesen
    erwarte(f3(0x01, 1800), BR1_UNTEN_UNTEN, "Druck");
    erwarte(f6(0x06, BR1_UNTEN_X, BR1_UNTEN_Y, 40), BR1_NONE, "Nachlaeufer");
    erwarte(warte(BR1_HOVER_WINDOW_MS + 100), BR1_NONE, "kein Phantom danach");
}

// Auch nach einer Wischgeste kommt der Hover als Nachlaeufer.
void test_hover_nach_einer_geste_zaehlt_nicht(void)
{
    erwarte(geste(SENKRECHT_X, OBEN_Y, SENKRECHT_X, UNTEN_Y), BR1_HOCH, "hoch");
    erwarte(f6(0x06, BR1_UNTEN_X, BR1_UNTEN_Y, 40), BR1_NONE, "Nachlaeufer");
    erwarte(warte(BR1_HOVER_WINDOW_MS + 100), BR1_NONE, "kein Phantom danach");
}

// --- Der Endpunkt steckt im letzten Frame ohne Tip Switch ---------------
// Gemessen traegt der letzte Frame einer Geste den Endpunkt, hat den Tip
// Switch aber schon losgelassen (0x62). Wird er verworfen, bleibt von der
// Geste keine Strecke uebrig.
void test_endpunkt_ohne_tip_switch(void)
{
    f6(0x07, SENKRECHT_X, OBEN_Y);
    f6(0x07, SENKRECHT_X, OBEN_Y);
    erwarte(f6(0x62, SENKRECHT_X, UNTEN_Y), BR1_HOCH, "Endpunkt im Abschlussframe");
}

// Das lose Release-Frame danach traegt dagegen veraltete Koordinaten und
// darf die Richtung nicht bestimmen.
void test_veraltetes_release_frame_zaehlt_nicht(void)
{
    f6(0x07, BR1_MITTE_X, BR1_MITTE_Y);
    erwarte(f6(0x00, LINKS_X, WAAGRECHT_Y), BR1_MITTE, "Tipp trotz Release-Koordinaten");
}

// --- Verwaiste Geste -----------------------------------------------------
// Bleibt der Abschluss aus, darf der Block nicht fuer immer offen bleiben:
// sonst waere jeder weitere Druck um einen versetzt.
void test_verlorener_abschluss(void)
{
    for (int i = 0; i < 8; i++) f6(0x07, SENKRECHT_X, (uint16_t)(OBEN_Y + i * 300));
    // ... kein Abschlussframe.

    g_now += BR1_BLOCK_TIMEOUT_MS + 100;
    erwarte(r.tick(g_now), BR1_NONE, "Timeout loest nichts aus");

    erwarte(geste(LINKS_X, WAAGRECHT_Y, RECHTS_X, WAAGRECHT_Y), BR1_LINKS,
            "naechste Geste nach verlorenem Abschluss");
}

// --- Fremde Kanaele ------------------------------------------------------
// Die IDs 1, 4 und 5 stehen in keiner Report Map der Beauty-R1. Sollte dort
// doch etwas kommen, darf es keine Taste ausloesen.
void test_fremde_kanaele_schalten_nichts(void)
{
    uint8_t d[5] = { 0x01, 0x00, 0x00, 0x00, 0x00 };
    for (uint8_t id = 1; id <= 5; id++) {
        if (id == 3) continue;
        g_now += 12;
        erwarte(r.feed(id, d, 5, g_now), BR1_NONE, "fremder Kanal");
    }
}

int main(int, char**)
{
    UNITY_BEGIN();
    RUN_TEST(test_richtungstasten);
    RUN_TEST(test_mitte_ist_ein_tipp);
    RUN_TEST(test_tipp_der_unteren_taste_ist_nicht_die_mitte);
    RUN_TEST(test_untere_taste_kippt_zwischen_vol_plus_und_minus);
    RUN_TEST(test_untere_taste_oben);
    RUN_TEST(test_hover_vor_der_unteren_taste_zaehlt_nicht);
    RUN_TEST(test_hover_nach_der_unteren_taste_zaehlt_nicht);
    RUN_TEST(test_hover_nach_einer_geste_zaehlt_nicht);
    RUN_TEST(test_endpunkt_ohne_tip_switch);
    RUN_TEST(test_veraltetes_release_frame_zaehlt_nicht);
    RUN_TEST(test_verlorener_abschluss);
    RUN_TEST(test_fremde_kanaele_schalten_nichts);
    return UNITY_END();
}
