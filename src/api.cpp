#include "api.h"
#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>

// GlobalSign Root CA — ancora de confianca para api.anthropic.com
static const char ROOT_CA[] PROGMEM = R"EOF(
-----BEGIN CERTIFICATE-----
MIIDdTCCAl2gAwIBAgILBAAAAAABFUtaw5QwDQYJKoZIhvcNAQEFBQAwVzELMAkG
A1UEBhMCQkUxGTAXBgNVBAoTEEdsb2JhbFNpZ24gbnYtc2ExEDAOBgNVBAsTB1Jv
b3QgQ0ExGzAZBgNVBAMTEkdsb2JhbFNpZ24gUm9vdCBDQTAeFw05ODA5MDExMjAw
MDBaFw0yODAxMjgxMjAwMDBaMFcxCzAJBgNVBAYTAkJFMRkwFwYDVQQKExBHbG9i
YWxTaWduIG52LXNhMRAwDgYDVQQLEwdSb290IENBMRswGQYDVQQDExJHbG9iYWxT
aWduIFJvb3QgQ0EwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDaDuaZ
jc6j40+Kfvvxi4Mla+pIH/EqsLmVEQS98GPR4mdmzxzdzxtIK+6NiY6arymAZavp
xy0Sy6scTHAHoT0KMM0VjU/43dSMUBUc71DuxC73/OlS8pF94G3VNTCOXkNz8kHp
1Wrjsok6Vjk4bwY8iGlbKk3Fp1S4bInMm/k8yuX9ifUSPJJ4ltbcdG6TRGHRjcdG
snUOhugZitVtbNV4FpWi6cgKOOvyJBNPc1STE4U6G7weNLWLBYy5d4ux2x8gkasJ
U26Qzns3dLlwR5EiUWMWea6xrkEmCMgZK9FGqkjWZCrXgzT/LCrBbBlDSgeF59N8
9iFo7+ryUp9/k5DPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNVHRMBAf8E
BTADAQH/MB0GA1UdDgQWBBRge2YaRQ2XyolQL30EzTSo//z9SzANBgkqhkiG9w0B
AQUFAAOCAQEA1nPnfE920I2/7LqivjTFKDK1fPxsnCwrvQmeU79rXqoRSLblCKOz
yj1hTdNGCbM+w6DjY1Ub8rrvrTnhQ7k4o+YviiY776BQVvnGCv04zcQLcFGUl5gE
38NflNUVyRRBnMRddWQVDf9VMOyGj/8N7yy5Y0b2qvzfvGn9LhJIZJrglfCm7ymP
AbEVtQwdpf5pLGkkeB6zpxxxYu7KyJesF12KwvhHhm4qxFYxldBniYUr+WymXUad
DKqC5JlR3XC321Y9YeRq4VzW9v493kHMB65jUr9TU/Qr6cf9tveCX4XSQRjbgbME
HMUfpIBvFSDJ3gyICh3WZlXi/EjJKSZp4A==
-----END CERTIFICATE-----
)EOF";

static const char* RL_HEADERS[] = {
    "anthropic-ratelimit-unified-5h-utilization",
    "anthropic-ratelimit-unified-5h-reset",
    "anthropic-ratelimit-unified-7d-utilization",
    "anthropic-ratelimit-unified-7d-reset",
};
static const int RL_HEADER_COUNT = 4;

bool fetchUsage(const char* token, UsageData& out) {
    out.ok = false;

    WiFiClientSecure client;
    client.setCACert(ROOT_CA);

    HTTPClient https;
    https.collectHeaders(RL_HEADERS, RL_HEADER_COUNT);

    if (!https.begin(client, "https://api.anthropic.com/v1/messages")) {
        snprintf(out.error, sizeof(out.error), "begin falhou");
        return false;
    }

    char auth[280];
    snprintf(auth, sizeof(auth), "Bearer %s", token);
    https.addHeader("Authorization",    auth);
    https.addHeader("anthropic-version","2023-06-01");
    https.addHeader("anthropic-beta",   "oauth-2025-04-20");
    https.addHeader("Content-Type",     "application/json");
    https.addHeader("User-Agent",       "claude-code/2.1.5");

    const char* body =
        "{\"model\":\"claude-haiku-4-5-20251001\","
        "\"max_tokens\":1,"
        "\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}]}";

    int code = https.POST((uint8_t*)body, strlen(body));

    if (code == 401) {
        snprintf(out.error, sizeof(out.error), "token invalido (401)");
        https.end();
        return false;
    }
    if (code != 200) {
        snprintf(out.error, sizeof(out.error), "HTTP %d", code);
        https.end();
        return false;
    }

    String u5s = https.header("anthropic-ratelimit-unified-5h-utilization");
    String r5s = https.header("anthropic-ratelimit-unified-5h-reset");
    String u7s = https.header("anthropic-ratelimit-unified-7d-utilization");
    String r7s = https.header("anthropic-ratelimit-unified-7d-reset");
    https.end();

    if (u5s.length() == 0) {
        snprintf(out.error, sizeof(out.error), "headers ausentes");
        return false;
    }

    out.h5 = u5s.toFloat();
    out.d7 = u7s.toFloat();

    time_t   now = time(nullptr);
    uint32_t r5  = (uint32_t)r5s.toInt();
    uint32_t r7  = (uint32_t)r7s.toInt();
    out.h5ResetIn = ((time_t)r5 > now) ? (uint32_t)((time_t)r5 - now) : 0;
    out.d7ResetIn = ((time_t)r7 > now) ? (uint32_t)((time_t)r7 - now) : 0;

    out.ok = true;
    return true;
}

bool refreshOAuthToken(const char* refreshToken, char* newAccess, char* newRefresh, size_t bufLen) {
    WiFiClientSecure client;
    client.setCACert(ROOT_CA);

    HTTPClient https;
    if (!https.begin(client, "https://api.anthropic.com/v1/oauth/token")) return false;

    https.addHeader("Content-Type", "application/x-www-form-urlencoded");

    char body[512];
    snprintf(body, sizeof(body),
        "grant_type=refresh_token&refresh_token=%s&client_id=9d1c250a-e61b-44d9-88ed-5944d1962f5e",
        refreshToken);

    int code = https.POST((uint8_t*)body, strlen(body));
    if (code != 200) { https.end(); return false; }

    String resp = https.getString();
    https.end();

    // Parse JSON manualmente para evitar heap extra (tokens sao grandes)
    // Procura "access_token":"..." e "refresh_token":"..."
    auto extractField = [&](const char* key, char* out, size_t outLen) -> bool {
        String needle = String("\"") + key + "\":\"";
        int start = resp.indexOf(needle);
        if (start < 0) return false;
        start += needle.length();
        int end = resp.indexOf("\"", start);
        if (end < 0 || (size_t)(end - start) >= outLen) return false;
        resp.substring(start, end).toCharArray(out, outLen);
        return true;
    };

    return extractField("access_token",  newAccess,  bufLen)
        && extractField("refresh_token", newRefresh, bufLen);
}
