#pragma once
#include "types.h"
#include <string>
#include <vector>

// ============================================================================
//  PERSISTENCE — conversations (.cnx) and configuration (config.json) on SD.
// ============================================================================

// One-time migration of the pre-rename config directory (chatbotNX -> ChatNX).
void migrateLegacyConfig();

bool saveConversations(const std::vector<Conversation>& conversations);
std::vector<Conversation> loadConversations();

// Reads config.json, or writes the first-launch one (created = true). Values
// that 1.x left behind are dropped and Config::dirty is set so the caller saves.
Config loadConfig(bool& created);
bool   saveConfig(const Config& cfg);

// True for "auto" and for IDs shaped like a Kilo model ("provider/name").
bool isPlausibleModelId(const std::string& model);

// Once the free-model catalog is known: a picked model that is no longer in it
// goes back to "auto". Returns true if cfg changed (the caller saves). An empty
// list means "catalog unknown" and changes nothing.
bool resetUnknownModel(Config& cfg, const std::vector<std::string>& freeIds);

// The free-model catalog cached on the SD card (MODELS_CACHE_PATH). Load
// returns an empty catalog when there is no usable cache. MAIN THREAD ONLY,
// like every other file access.
ModelCatalog loadModelCache();
bool         saveModelCache(const ModelCatalog& catalog);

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
