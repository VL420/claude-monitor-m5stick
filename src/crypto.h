#pragma once
#include <stdint.h>
#include <stddef.h>

struct EncryptedBlob {
    uint8_t iv[12];
    uint8_t tag[16];
    uint8_t salt[6];
    size_t  len;
    uint8_t ciphertext[512];
};

void deriveKey(const char* pin, const uint8_t salt[6], uint8_t key[32]);
bool encryptToken(const char* token, const char* pin, EncryptedBlob& out);
bool decryptToken(const EncryptedBlob& blob, const char* pin, char* out, size_t outLen);
