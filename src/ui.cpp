#include "ui.h"
#include <M5StickCPlus.h>
#include <WiFi.h>

#define C_BG    TFT_BLACK
#define C_ORG   0xFD20
#define C_DIM   0x4208
#define C_GREY  TFT_DARKGREY
#define C_WHITE TFT_WHITE
#define C_GREEN 0x07E0
#define C_YEL   TFT_YELLOW
#define C_RED   TFT_RED

// --------------------------------------------------------------------------
static String fmtTime(uint32_t s) {
    if (s == 0) return "agora";
    char b[20];
    if (s >= 86400) snprintf(b, sizeof(b), "%ud %02uh", s/86400, (s%86400)/3600);
    else            snprintf(b, sizeof(b), "%uh %02um",  s/3600,  (s%3600)/60);
    return String(b);
}

static uint16_t barColor(float u) {
    if (u >= 0.90f) return C_RED;
    if (u >= 0.70f) return C_YEL;
    return C_GREEN;
}

static void drawBar(int x, int y, int w, int h, float fill, uint16_t col) {
    M5.Lcd.fillRect(x, y, w, h, C_DIM);
    int f = (int)(fill * (w - 2));
    if (f > 0) M5.Lcd.fillRect(x+1, y+1, f, h-2, col);
    M5.Lcd.drawRect(x, y, w, h, C_GREY);
}

// Icone de sinal WiFi (canto superior direito)
static void drawWifi(int x, int y) {
    int rssi = WiFi.RSSI();
    int bars = (rssi >= -55) ? 4 : (rssi >= -67) ? 3 : (rssi >= -78) ? 2 : 1;
    for (int i = 0; i < 4; i++) {
        uint16_t c = (i < bars) ? C_GREEN : C_DIM;
        M5.Lcd.fillRect(x + i*5, y + (3-i)*3, 3, (i+1)*3, c);
    }
}

// Icone de bateria (canto superior direito, ao lado do WiFi)
static void drawBattery(int x, int y) {
    float v   = M5.Axp.GetBatVoltage();
    int   pct = constrain((int)((v - 3.3f) / (4.2f - 3.3f) * 100), 0, 100);
    uint16_t col = (pct > 30) ? C_GREEN : C_RED;
    M5.Lcd.drawRect(x, y, 18, 9, C_GREY);
    M5.Lcd.fillRect(x+18, y+3, 2, 3, C_GREY);  // terminais
    M5.Lcd.fillRect(x+1, y+1, (int)(16 * pct / 100.0f), 7, col);
}

// --------------------------------------------------------------------------
void uiInit() {
    M5.Lcd.setRotation(3);
    M5.Lcd.fillScreen(C_BG);
}

void uiProvision(const char* apName, const char* apPass) {
    M5.Lcd.fillScreen(C_BG);
    M5.Lcd.setTextColor(C_ORG);
    M5.Lcd.setTextSize(2);
    M5.Lcd.setCursor(8, 8);
    M5.Lcd.print("Setup");

    M5.Lcd.setTextSize(1);
    M5.Lcd.setTextColor(C_WHITE);
    M5.Lcd.setCursor(8, 34);
    M5.Lcd.print("WiFi: ");
    M5.Lcd.setTextColor(C_GREEN);
    M5.Lcd.print(apName);

    M5.Lcd.setTextColor(C_GREY);
    M5.Lcd.setCursor(8, 48);
    M5.Lcd.print("Senha: ");
    M5.Lcd.setTextColor(C_WHITE);
    M5.Lcd.print(apPass);

    M5.Lcd.setTextColor(C_GREY);
    M5.Lcd.setCursor(8, 68);
    M5.Lcd.print("Abra 192.168.4.1");
    M5.Lcd.setCursor(8, 82);
    M5.Lcd.print("no celular");
}

void uiPinEntry(int digits[4], int pos) {
    M5.Lcd.fillScreen(C_BG);

    M5.Lcd.setTextColor(C_ORG);
    M5.Lcd.setTextSize(2);
    M5.Lcd.setCursor(8, 10);
    M5.Lcd.print("PIN");

    // 4 blocos de digito
    for (int i = 0; i < 4; i++) {
        int bx = 20 + i * 52;
        uint16_t border = (i == pos) ? C_ORG : C_GREY;
        M5.Lcd.drawRect(bx, 38, 40, 44, border);
        if (i == pos) M5.Lcd.drawRect(bx+1, 39, 38, 42, border);

        M5.Lcd.setTextSize(3);
        if (i < pos) {
            // ja confirmado: mostra *
            M5.Lcd.setTextColor(C_WHITE);
            M5.Lcd.setCursor(bx + 11, 46);
            M5.Lcd.print("*");
        } else if (i == pos) {
            // atual: mostra o digito
            M5.Lcd.setTextColor(C_ORG);
            M5.Lcd.setCursor(bx + 11, 46);
            M5.Lcd.print(digits[i]);
        }
    }

    M5.Lcd.setTextSize(1);
    M5.Lcd.setTextColor(C_GREY);
    M5.Lcd.setCursor(8, 100);
    M5.Lcd.print("A: mudar  B: confirmar");
}

void uiPinError(int attemptsLeft, uint32_t lockoutMs) {
    M5.Lcd.fillScreen(C_BG);
    M5.Lcd.setTextColor(C_RED);
    M5.Lcd.setTextSize(2);
    M5.Lcd.setCursor(8, 20);
    M5.Lcd.print("PIN errado");

    M5.Lcd.setTextSize(1);
    M5.Lcd.setTextColor(C_WHITE);
    M5.Lcd.setCursor(8, 50);
    if (attemptsLeft > 0) {
        char buf[48];
        snprintf(buf, sizeof(buf), "Tentativas restantes: %d", attemptsLeft);
        M5.Lcd.print(buf);
        M5.Lcd.setCursor(8, 66);
        M5.Lcd.setTextColor(C_GREY);
        char buf2[48];
        snprintf(buf2, sizeof(buf2), "Aguarde %lus", (unsigned long)lockoutMs/1000);
        M5.Lcd.print(buf2);
    } else {
        M5.Lcd.setTextColor(C_RED);
        M5.Lcd.print("WIPE! Reiniciando...");
    }
}

void uiConnecting(const char* ssid) {
    M5.Lcd.fillScreen(C_BG);
    M5.Lcd.setTextColor(C_YEL);
    M5.Lcd.setTextSize(2);
    M5.Lcd.setCursor(8, 20);
    M5.Lcd.print("Conectando");

    M5.Lcd.setTextSize(1);
    M5.Lcd.setTextColor(C_GREY);
    M5.Lcd.setCursor(8, 50);
    M5.Lcd.print(ssid);
}

void uiStatus(const char* msg, uint16_t color) {
    M5.Lcd.fillScreen(C_BG);
    M5.Lcd.setTextColor(color);
    M5.Lcd.setTextSize(2);
    M5.Lcd.setCursor(8, 46);
    M5.Lcd.print(msg);
}

// --------------------------------------------------------------------------
// Dashboard principal
//
//  y=  0  [wifi icon] [bat icon]          (icones canto dir)
//  y=  4  "5H"    "XX%"                   (label + pct grande)
//  y= 34  barra 5h (16px)
//  y= 54  "reset em Xh Xm"
//  y= 68  separador
//  y= 74  "7D"    "XX%"
//  y=104  barra 7d
//  y=120  "reset em Xd Xh"

void uiDashboard(const UsageData& d, uint32_t lastSyncMs) {
    M5.Lcd.fillScreen(C_BG);

    // Icones no canto direito — abaixo das barras de %
    drawWifi(170, 56);
    drawBattery(196, 56);

    if (!d.ok) {
        M5.Lcd.setTextSize(1);
        M5.Lcd.setTextColor(C_RED);
        M5.Lcd.setCursor(8, 46);
        M5.Lcd.print(d.error[0] ? d.error : "erro");
        return;
    }

    char buf[24];
    uint16_t c5 = barColor(d.h5);
    uint16_t c7 = barColor(d.d7);

    // --- 5H ---
    M5.Lcd.setTextSize(2);
    M5.Lcd.setTextColor(C_GREY);
    M5.Lcd.setCursor(8, 6);
    M5.Lcd.print("5H");

    snprintf(buf, sizeof(buf), "%d%%", (int)(d.h5 * 100 + 0.5f));
    M5.Lcd.setTextColor(c5);
    M5.Lcd.setTextSize(3);
    M5.Lcd.setCursor(240 - 8 - strlen(buf)*18, 4);
    M5.Lcd.print(buf);

    drawBar(8, 34, 224, 16, d.h5, c5);

    M5.Lcd.setTextSize(1);
    M5.Lcd.setTextColor(C_GREY);
    M5.Lcd.setCursor(8, 54);
    M5.Lcd.print("reset em ");
    M5.Lcd.setTextColor(C_WHITE);
    M5.Lcd.print(fmtTime(d.h5ResetIn));

    // Sync indicator (canto direito)
    uint32_t ago = (millis() - lastSyncMs) / 1000;
    char since[12];
    if (ago < 60)        snprintf(since, sizeof(since), "%us", (unsigned)ago);
    else if (ago < 3600) snprintf(since, sizeof(since), "%um", (unsigned)(ago/60));
    else                 snprintf(since, sizeof(since), "%uh", (unsigned)(ago/3600));
    M5.Lcd.setTextColor(C_DIM);
    M5.Lcd.setCursor(240 - 8 - strlen(since)*6, 54);
    M5.Lcd.print(since);

    // Separador
    M5.Lcd.drawFastHLine(8, 68, 224, C_DIM);

    // --- 7D ---
    M5.Lcd.setTextSize(2);
    M5.Lcd.setTextColor(C_GREY);
    M5.Lcd.setCursor(8, 74);
    M5.Lcd.print("7D");

    snprintf(buf, sizeof(buf), "%d%%", (int)(d.d7 * 100 + 0.5f));
    M5.Lcd.setTextColor(c7);
    M5.Lcd.setTextSize(3);
    M5.Lcd.setCursor(240 - 8 - strlen(buf)*18, 72);
    M5.Lcd.print(buf);

    drawBar(8, 104, 224, 16, d.d7, c7);

    M5.Lcd.setTextSize(1);
    M5.Lcd.setTextColor(C_GREY);
    M5.Lcd.setCursor(8, 122);
    M5.Lcd.print("reset em ");
    M5.Lcd.setTextColor(C_WHITE);
    M5.Lcd.print(fmtTime(d.d7ResetIn));
}
