// Claude Monitor — versao independente.
//
// Boot: reset factory? → provisionado? → PIN → WiFi → NTP → poll API
// Botao A: atualiza agora
// Botao B: liga/desliga tela
// Factory reset: segure A+B por 3s ao ligar

#include <M5StickCPlus.h>
#include <WiFi.h>
#include <Preferences.h>
#include <time.h>
#include <esp_efuse.h>
#include <esp_system.h>

#include "config.h"
#include "crypto.h"
#include "provision.h"
#include "api.h"
#include "ui.h"

// Tokens em RAM durante a sessao. Nao persistem no flash.
static char s_token[512]         = {};
static char s_refresh_token[512] = {};
static char s_pin[5]             = {};
static UsageData s_usage  = {};
static uint32_t  lastSync = 0;
static uint32_t  lastPoll = 0;
static bool      screenOn = true;
static bool      needRedraw = true;
static int       pollInterval = DEFAULT_INTERVAL;

// Decrementa os contadores de reset localmente a cada segundo
static uint32_t lastTick = 0;
static void tickCountdown() {
    uint32_t now = millis();
    if (now - lastTick < 1000) return;
    uint32_t s = (now - lastTick) / 1000;
    lastTick = now;
    if (s_usage.h5ResetIn >= s) s_usage.h5ResetIn -= s; else s_usage.h5ResetIn = 0;
    if (s_usage.d7ResetIn >= s) s_usage.d7ResetIn -= s; else s_usage.d7ResetIn = 0;
    needRedraw = true;
}

// --------------------------------------------------------------------------
// Entrada de PIN — bloqueia ate acerto ou wipe por excesso de tentativas
// --------------------------------------------------------------------------
static void enterPin(const EncryptedBlob& blob, char pinOut[5]) {
    int digits[4] = {0, 0, 0, 0};
    int pos        = 0;
    int attempts   = 0;

    while (true) {
        uiPinEntry(digits, pos);

        // Espera botao
        while (true) {
            M5.update();
            if (M5.BtnA.wasPressed()) {
                digits[pos] = (digits[pos] + 1) % 10;
                uiPinEntry(digits, pos);
            }
            if (M5.BtnB.wasPressed()) break;
            delay(20);
        }

        pos++;
        if (pos < 4) continue;

        // Tenta descriptografar
        char pin[5];
        snprintf(pin, sizeof(pin), "%d%d%d%d",
                 digits[0], digits[1], digits[2], digits[3]);

        char combined[1024];
        if (decryptToken(blob, pin, combined, sizeof(combined))) {
            // Separa "access\nrefresh"
            char* nl = strchr(combined, '\n');
            if (nl) {
                *nl = '\0';
                strncpy(s_token,         combined, sizeof(s_token) - 1);
                strncpy(s_refresh_token, nl + 1,   sizeof(s_refresh_token) - 1);
            } else {
                strncpy(s_token, combined, sizeof(s_token) - 1);
            }
            memcpy(pinOut, pin, 5);
            memset(combined, 0, sizeof(combined));
            return;
        }

        // Errado
        attempts++;
        int left = MAX_PIN_ATTEMPTS - attempts;

        if (left <= 0) {
            uiPinError(0, 0);
            Preferences wipe;
            wipe.begin(NVS_NS, false);
            wipe.clear();
            wipe.end();
            delay(2000);
            ESP.restart();
        }

        uint32_t lockMs = LOCKOUT_BASE_MS * (1u << min(attempts - 1, 5));
        uiPinError(left, lockMs);
        delay(lockMs);

        pos = 0;
        digits[0] = digits[1] = digits[2] = digits[3] = 0;
    }
}

// --------------------------------------------------------------------------
void setup() {
    M5.begin();
    uiInit();

    // Factory reset: segurar A+B por 3s
    {
        uint32_t t0  = millis();
        int      held = 0;
        while (millis() - t0 < 3000) {
            M5.update();
            if (M5.BtnA.isPressed() && M5.BtnB.isPressed()) held++;
            else held = 0;
            delay(50);
        }
        if (held >= 30) {
            uiStatus("Resetando...", TFT_RED);
            Preferences wipe;
            wipe.begin(NVS_NS, false);
            wipe.clear();
            wipe.end();
            delay(1500);
            ESP.restart();
        }
    }

    // Verifica provisionamento
    Preferences prefs;
    prefs.begin(NVS_NS, true);
    bool provisioned = prefs.getBool(NVS_PROVISIONED, false);
    pollInterval     = prefs.getInt(NVS_INTERVAL, DEFAULT_INTERVAL);
    prefs.end();

    if (!provisioned) {
        uint8_t mac[6];
        esp_efuse_mac_get_default(mac);
        char apName[20];
        snprintf(apName, sizeof(apName), "Claude-%02X%02X", mac[4], mac[5]);
        uiProvision(apName, AP_PASS);
        runProvision();  // nao retorna
    }

    // Carrega blob do NVS
    EncryptedBlob blob;
    char ssid[64] = {}, wpass[64] = {};
    {
        Preferences p;
        p.begin(NVS_NS, true);
        p.getBytes(NVS_BLOB, &blob, sizeof(blob));
        p.getString(NVS_SSID, ssid,  sizeof(ssid));
        p.getString(NVS_PASS, wpass, sizeof(wpass));
        p.end();
    }

    // PIN entry — descriptografa s_token e s_refresh_token internamente
    enterPin(blob, s_pin);             // s_pin fica em RAM para re-criptografar apos refresh
    memset(&blob, 0, sizeof(blob));    // blob nao precisa mais

    // Conecta WiFi
    uiConnecting(ssid);
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, wpass);
    {
        uint32_t wt = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - wt < 20000)
            delay(300);
    }
    memset(wpass, 0, sizeof(wpass));   // senha nao precisa mais

    if (WiFi.status() != WL_CONNECTED) {
        uiStatus("Sem WiFi", TFT_RED);
        delay(3000);
        ESP.restart();
    }

    // NTP
    configTime(0, 0, "pool.ntp.org", "time.nist.gov");
    uiStatus("Sincronizando...", TFT_YELLOW);
    {
        time_t now = 0;
        int tries  = 0;
        while (now < 1000000000UL && tries++ < 20) { delay(500); time(&now); }
    }

    // Primeiro fetch
    uiStatus("Buscando...", TFT_GREEN);
    fetchUsage(s_token, s_usage);

    lastSync   = millis();
    lastPoll   = millis();
    lastTick   = millis();
    needRedraw = true;
}

// Renova tokens e salva blob re-criptografado no NVS
static void doRefresh() {
    char newAccess[512]  = {};
    char newRefresh[512] = {};
    if (!refreshOAuthToken(s_refresh_token, newAccess, newRefresh, sizeof(newAccess))) return;

    strncpy(s_token,         newAccess,  sizeof(s_token) - 1);
    strncpy(s_refresh_token, newRefresh, sizeof(s_refresh_token) - 1);

    // Re-criptografa e salva no NVS
    char combined[1024];
    snprintf(combined, sizeof(combined), "%s\n%s", newAccess, newRefresh);
    EncryptedBlob blob;
    if (encryptToken(combined, s_pin, blob)) {
        Preferences p;
        p.begin(NVS_NS, false);
        p.putBytes(NVS_BLOB, &blob, sizeof(blob));
        p.end();
    }
    memset(combined, 0, sizeof(combined));
}

// --------------------------------------------------------------------------
void loop() {
    M5.update();

    if (M5.BtnA.wasPressed()) {
        uiStatus("Atualizando...", TFT_YELLOW);
        fetchUsage(s_token, s_usage);
        if (!s_usage.ok && strstr(s_usage.error, "401")) {
            uiStatus("Renovando token...", TFT_YELLOW);
            doRefresh();
            fetchUsage(s_token, s_usage);
        }
        lastSync   = millis();
        lastPoll   = millis();
        needRedraw = true;
    }

    if (M5.BtnB.wasPressed()) {
        screenOn = !screenOn;
        M5.Axp.SetLDO2(screenOn);
    }

    if ((uint32_t)(millis() - lastPoll) >= (uint32_t)(pollInterval * 1000)) {
        fetchUsage(s_token, s_usage);
        if (!s_usage.ok && strstr(s_usage.error, "401")) {
            uiStatus("Renovando token...", TFT_YELLOW);
            doRefresh();
            fetchUsage(s_token, s_usage);
        }
        lastSync   = millis();
        lastPoll   = millis();
        needRedraw = true;
    }

    tickCountdown();

    if (needRedraw && screenOn) {
        uiDashboard(s_usage, lastSync);
        needRedraw = false;
    }

    delay(20);
}
