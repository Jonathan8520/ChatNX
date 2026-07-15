#pragma once
#include "types.h"
#include <vector>

// ============================================================================
//  PERSISTENCE — conversations (.cnx) and configuration (config.json) on SD.
// ============================================================================

// One-time migration of the pre-rename config directory (chatbotNX -> ChatNX).
void migrateLegacyConfig();

bool saveConversations(const std::vector<Conversation>& conversations);
std::vector<Conversation> loadConversations();

Config loadConfig(bool& created);
bool   saveConfig(const Config& cfg);

// Writes generated-image bytes under CONFIG_DIR/images, returning the new file
// path (empty on failure). MUST be called on the main thread — Horizon's fsdev is
// not thread-safe, so the network worker returns the bytes and this does the write.
std::string saveGeneratedImage(const std::vector<unsigned char>& bytes);

// Conversation-state helpers (persistence-adjacent).
void updateSelectionToCurrent(AppState& state);
void storeCurrentConversation(AppState& state);
// Appends a reply to a specific conversation by id (async answer that arrives
// after the user switched away). No-op if that conversation was deleted.
void deliverToConversation(AppState& state, const std::string& convId, const Message& reply);
void beginConversation(AppState& state);
void loadConversation(AppState& state, int index);
