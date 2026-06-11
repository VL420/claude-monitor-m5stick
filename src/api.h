#pragma once
#include <stdint.h>
#include <stddef.h>

struct UsageData {
    float    h5;             // utilizacao 5h (0.0-1.0)
    float    d7;             // utilizacao 7d (0.0-1.0)
    uint32_t h5ResetIn;      // segundos ate reset 5h
    uint32_t d7ResetIn;      // segundos ate reset 7d
    bool     ok;
    char     error[64];
};

bool fetchUsage(const char* token, UsageData& out);

// Renova o access token usando o refresh token.
// Preenche newAccess e newRefresh (buffers de pelo menos 512 bytes).
bool refreshOAuthToken(const char* refreshToken, char* newAccess, char* newRefresh, size_t bufLen);
