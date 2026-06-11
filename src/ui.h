#pragma once
#include <stdint.h>
#include "api.h"

void uiInit();
void uiProvision(const char* apName, const char* apPass);
void uiPinEntry(int digits[4], int pos);   // pos = quantos ja confirmados
void uiPinError(int attemptsLeft, uint32_t lockoutMs);
void uiConnecting(const char* ssid);
void uiStatus(const char* msg, uint16_t color);
void uiDashboard(const UsageData& d, uint32_t lastSyncMs);
