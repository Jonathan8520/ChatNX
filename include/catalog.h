#pragma once
#include "types.h"
#include <string>
#include <vector>

// ============================================================================
//  MODEL CATALOG — the free models Kilo Gateway offers right now.
//
//  Pure logic, safe on any thread: no curl, no files, no uiText(). net.cpp
//  downloads GET /models on a worker thread and parses it here; the main
//  thread keeps the result in AppState and writes the cache file.
//
//  Free models come and go (and "stealth/..." ones are temporary by name), so
//  nothing below assumes a given ID exists: the catalog decides, and the
//  constants in constants.h are only used while it is unknown.
// ============================================================================

// Parses a /models document ({"data":[...]}) and keeps the entries whose
// isFree is true (not the ":free" suffix: several free IDs have none).
// Returns false if the document is not a catalog at all; true with an empty
// list is possible (the gateway offering no free model is a real answer).
bool parseModelCatalog(const std::string& json, ModelCatalog& out);

// The cache file: a minimal document in the same /models shape, so the one
// parser above reads both the network answer and the SD copy.
std::string catalogCacheJson(const ModelCatalog& catalog);

// IDs of every free model, for resetUnknownModel().
std::vector<std::string> catalogFreeIds(const ModelCatalog& catalog);

// The model a turn that carries an image goes to (kilo-auto/free rejects
// images): the user's own pick if it takes images, else the first free model
// that does, preferring nvidia/nemotron-3.5-super-vl:free, then anything but
// the openrouter/free router, then openrouter/free. VISION_MODEL_FALLBACK when
// the catalog is unknown or has no vision model.
std::string visionModelFor(const ModelCatalog& catalog, const Config& cfg);

// Every free model that reads images, best first (the order above, without
// the user's pick); {VISION_MODEL_FALLBACK} when none is known. Minus the
// model that failed, it is also the retry list of an image turn.
std::vector<std::string> visionCandidates(const ModelCatalog& catalog);

// The vision model to try when an image turn was refused (a model stopped
// being free, or is gone): the best candidate not in `avoid` (the models that
// already had the turn), "" if there is none.
std::string nextVisionModel(const ModelCatalog& catalog, const std::vector<std::string>& avoid);

// Whether `id` accepts the tools parameter. Unknown IDs (catalog not loaded,
// or the model is not in it) count as yes: every free model advertised it on
// 2026-12-06, and a rejection only costs the turn its tool.
bool modelSupportsTools(const ModelCatalog& catalog, const std::string& id);

// Free text models for the one retry after an empty answer: what
// kilo-auto/free routes to, else TEXT_RETRY_FALLBACK.
std::vector<std::string> retryCandidates(const ModelCatalog& catalog);
