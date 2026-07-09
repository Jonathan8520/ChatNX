#pragma once
#include "types.h"
#include <string>

// ============================================================================
//  PUTER CLIENT — AI requests and quota lookup, on detached threads.
// ============================================================================

// Starts a chat request in the background. Non-empty imagePath => vision.
void startRequest(AppState& state, const std::string& imagePath = {});

// Fetches the monthly Puter quota in the background.
void startQuotaFetch(AppState& state);

// Télécharge l'image du QR Code d'appairage local depuis l'API publique
bool downloadQRCode(const std::string& ip, std::vector<unsigned char>& outBytes);
