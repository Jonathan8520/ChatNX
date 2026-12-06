#include "catalog.h"
#include "constants.h"
#include "cJSON.h"

#include <algorithm>
#include <cstring>

// The picker is a list on a 720p screen: a catalog with hundreds of free
// models would be a bug or an attack, not something to draw.
static constexpr size_t MAX_FREE_MODELS = 64;

static bool arrayHasString(const cJSON* array, const char* value) {
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, array)
        if (cJSON_IsString(item) && std::strcmp(item->valuestring, value) == 0) return true;
    return false;
}

static std::string stringField(const cJSON* obj, const char* key) {
    const cJSON* v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : std::string();
}

bool parseModelCatalog(const std::string& json, ModelCatalog& out) {
    out = ModelCatalog{};
    cJSON* root = cJSON_ParseWithLength(json.data(), json.size());
    if (!root) return false;
    const cJSON* data = cJSON_GetObjectItemCaseSensitive(root, "data");
    if (!cJSON_IsArray(data)) { cJSON_Delete(root); return false; }

    const cJSON* entry = nullptr;
    cJSON_ArrayForEach(entry, data) {
        if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(entry, "isFree"))) continue;
        ModelInfo m;
        m.id = stringField(entry, "id");
        // Every real ID is "vendor/model"; anything else would be refused by
        // the config loader anyway (isPlausibleModelId).
        if (m.id.empty() || m.id.find('/') == std::string::npos || m.id.size() > 128) continue;
        m.name = stringField(entry, "name");
        // Every model listed is free: the suffix only adds noise to the list.
        const std::string freeSuffix = " (free)";
        if (m.name.size() > freeSuffix.size() &&
            m.name.compare(m.name.size() - freeSuffix.size(), freeSuffix.size(), freeSuffix) == 0)
            m.name.resize(m.name.size() - freeSuffix.size());
        if (m.name.empty() || m.name.size() > 128) m.name = m.id;
        const cJSON* arch = cJSON_GetObjectItemCaseSensitive(entry, "architecture");
        m.imageInput = arrayHasString(cJSON_GetObjectItemCaseSensitive(arch, "input_modalities"), "image");
        m.tools = arrayHasString(cJSON_GetObjectItemCaseSensitive(entry, "supported_parameters"), "tools");

        if (m.id == TEXT_MODEL_AUTO) {
            const cJSON* routed = cJSON_GetObjectItemCaseSensitive(
                cJSON_GetObjectItemCaseSensitive(entry, "autoRouting"), "models");
            const cJSON* r = nullptr;
            cJSON_ArrayForEach(r, routed)
                if (cJSON_IsString(r) && std::strchr(r->valuestring, '/'))
                    out.autoModels.push_back(r->valuestring);
        }
        if (out.models.size() < MAX_FREE_MODELS) out.models.push_back(m);
    }
    cJSON_Delete(root);
    return true;
}

std::string catalogCacheJson(const ModelCatalog& catalog) {
    cJSON* root = cJSON_CreateObject();
    cJSON* data = cJSON_AddArrayToObject(root, "data");
    for (const ModelInfo& m : catalog.models) {
        cJSON* e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "id", m.id.c_str());
        cJSON_AddStringToObject(e, "name", m.name.c_str());
        cJSON_AddBoolToObject(e, "isFree", true);
        cJSON* arch = cJSON_AddObjectToObject(e, "architecture");
        cJSON* inputs = cJSON_AddArrayToObject(arch, "input_modalities");
        cJSON_AddItemToArray(inputs, cJSON_CreateString("text"));
        if (m.imageInput) cJSON_AddItemToArray(inputs, cJSON_CreateString("image"));
        cJSON* params = cJSON_AddArrayToObject(e, "supported_parameters");
        if (m.tools) cJSON_AddItemToArray(params, cJSON_CreateString("tools"));
        if (m.id == TEXT_MODEL_AUTO && !catalog.autoModels.empty()) {
            cJSON* routing = cJSON_AddObjectToObject(e, "autoRouting");
            cJSON* models = cJSON_AddArrayToObject(routing, "models");
            for (const std::string& id : catalog.autoModels)
                cJSON_AddItemToArray(models, cJSON_CreateString(id.c_str()));
        }
        cJSON_AddItemToArray(data, e);
    }
    char* text = cJSON_PrintUnformatted(root);
    std::string out = text ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

std::vector<std::string> catalogFreeIds(const ModelCatalog& catalog) {
    std::vector<std::string> ids;
    for (const ModelInfo& m : catalog.models) ids.push_back(m.id);
    return ids;
}

std::vector<std::string> visionCandidates(const ModelCatalog& catalog) {
    std::vector<std::string> preferred, others, routers;
    for (const ModelInfo& m : catalog.models) {
        if (!m.imageInput) continue;
        // nemotron-3.5-super-vl read a Japanese dialogue box best; the
        // openrouter/free router is the least predictable, so it comes last.
        if (m.id == VISION_MODEL_FALLBACK)  preferred.push_back(m.id);
        else if (m.id == "openrouter/free") routers.push_back(m.id);
        else                                others.push_back(m.id);
    }
    preferred.insert(preferred.end(), others.begin(), others.end());
    preferred.insert(preferred.end(), routers.begin(), routers.end());
    if (preferred.empty()) preferred.push_back(VISION_MODEL_FALLBACK);
    return preferred;
}

std::string visionModelFor(const ModelCatalog& catalog, const Config& cfg) {
    for (const ModelInfo& m : catalog.models)
        if (m.imageInput && m.id == cfg.model) return m.id;   // the user's own pick reads images
    return visionCandidates(catalog).front();
}

std::string nextVisionModel(const ModelCatalog& catalog, const std::vector<std::string>& avoid) {
    for (const std::string& id : visionCandidates(catalog))
        if (std::find(avoid.begin(), avoid.end(), id) == avoid.end()) return id;
    return {};
}

bool modelSupportsTools(const ModelCatalog& catalog, const std::string& id) {
    for (const ModelInfo& m : catalog.models)
        if (m.id == id) return m.tools;
    return true;
}

std::vector<std::string> retryCandidates(const ModelCatalog& catalog) {
    if (!catalog.autoModels.empty()) return catalog.autoModels;
    return std::vector<std::string>(std::begin(TEXT_RETRY_FALLBACK), std::end(TEXT_RETRY_FALLBACK));
}
