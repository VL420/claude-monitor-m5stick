#include "crypto.h"
#include "config.h"
#include <string.h>
#include <esp_system.h>
#include <mbedtls/sha256.h>
#include <mbedtls/gcm.h>

// Deriva chave AES-256 a partir do PIN + salt (MAC do dispositivo).
// Usa KDF_ROUNDS iteracoes de SHA-256 para dificultar brute-force.
void deriveKey(const char* pin, const uint8_t salt[6], uint8_t key[32]) {
    uint8_t buf[32 + 6 + 16] = {};
    size_t  pinLen = strlen(pin);

    // seed inicial: salt || pin
    memcpy(buf, salt, 6);
    memcpy(buf + 6, pin, pinLen < 16 ? pinLen : 16);

    for (int i = 0; i < KDF_ROUNDS; i++) {
        mbedtls_sha256(buf, 6 + 16, key, 0);
        memcpy(buf, key, 32);
    }
}

bool encryptToken(const char* token, const char* pin, EncryptedBlob& out) {
    size_t tokenLen = strlen(token);
    if (tokenLen == 0 || tokenLen >= sizeof(out.ciphertext)) return false;

    // Salt = MAC do dispositivo
    esp_efuse_mac_get_default(out.salt);

    // IV aleatorio
    esp_fill_random(out.iv, sizeof(out.iv));

    uint8_t key[32];
    deriveKey(pin, out.salt, key);

    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    int r = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256);
    if (r != 0) { mbedtls_gcm_free(&ctx); return false; }

    r = mbedtls_gcm_crypt_and_tag(
        &ctx, MBEDTLS_GCM_ENCRYPT,
        tokenLen,
        out.iv, sizeof(out.iv),
        nullptr, 0,
        (const uint8_t*)token, out.ciphertext,
        sizeof(out.tag), out.tag
    );
    mbedtls_gcm_free(&ctx);
    memset(key, 0, sizeof(key));

    if (r != 0) return false;
    out.len = tokenLen;
    return true;
}

bool decryptToken(const EncryptedBlob& blob, const char* pin, char* out, size_t outLen) {
    if (blob.len == 0 || blob.len >= outLen) return false;

    uint8_t key[32];
    deriveKey(pin, blob.salt, key);

    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    int r = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 256);
    if (r != 0) { mbedtls_gcm_free(&ctx); return false; }

    uint8_t plain[512];
    r = mbedtls_gcm_auth_decrypt(
        &ctx, blob.len,
        blob.iv, sizeof(blob.iv),
        nullptr, 0,
        blob.tag, sizeof(blob.tag),
        blob.ciphertext, plain
    );
    mbedtls_gcm_free(&ctx);
    memset(key, 0, sizeof(key));

    if (r != 0) return false;   // tag invalida = PIN errado

    memcpy(out, plain, blob.len);
    out[blob.len] = '\0';
    return true;
}
