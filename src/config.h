#pragma once

// NVS namespace e chaves
#define NVS_NS          "m5claude"
#define NVS_PROVISIONED "prov"
#define NVS_SSID        "ssid"
#define NVS_PASS        "pass"
#define NVS_BLOB        "blob"
#define NVS_INTERVAL    "interval"

// Setup AP
#define AP_PASS         "setup1234"

// Criptografia
#define KDF_ROUNDS      10000
#define PIN_LEN         4

// Comportamento
#define DEFAULT_INTERVAL  30    // segundos entre polls
#define LOCKOUT_BASE_MS   0     // sem lockout
#define MAX_PIN_ATTEMPTS  10    // apos isso: wipe total
