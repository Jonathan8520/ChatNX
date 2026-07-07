#pragma once
#include "types.h"
#include <vector>

// ============================================================================
//  PERSISTENCE — conversations (.cnx) and configuration (config.json) on SD.
// ============================================================================

bool saveConversations(const std::vector<Conversation>& conversations);
std::vector<Conversation> loadConversations();

Config loadConfig(bool& created);
bool   saveConfig(const Config& cfg);

// Conversation-state helpers (persistence-adjacent).
void updateSelectionToCurrent(AppState& state);
void storeCurrentConversation(AppState& state);
void beginConversation(AppState& state);
void loadConversation(AppState& state, int index);
