// The free-model catalog: parsing Kilo's real /models answer, the SD cache,
// and the choices made from it (vision model, retry list, tools).
#include "check.h"
#include "suites.h"
#include "catalog.h"
#include "constants.h"
#include "store.h"
#include <algorithm>

using check::is;

// The real GET /models answer of 2026-12-06, cut down to eight entries
// (descriptions shortened, the "opencode" block dropped): six free ones,
// among them both routers and three that read images, and two paid ones that
// must be ignored even though they take images.
static const char* MODELS_FIXTURE = R"JSON({"data":[{"id":"kilo-auto/free","name":"Auto Free","created":0,"description":"Rotates through available free models. Limited capability an","architecture":{"input_modalities":["text"],"output_modalities":["text"],"tokenizer":"Other"},"top_provider":{"is_moderated":false,"context_length":256000,"max_completion_tokens":32768},"pricing":{"prompt":"0","completion":"0","input_cache_read":"0","input_cache_write":"0","request":"0","image":"0","web_search":"0","internal_reasoning":"0"},"context_length":256000,"supported_parameters":["max_tokens","temperature","tools","reasoning","include_reasoning"],"inference_provider_ids":[],"preferredIndex":1,"isFree":true,"mayTrainOnYourPrompts":true,"autoRouting":{"models":["baidu/ernie-5.5-flash-preview:free","nvidia/nemotron-3-ultra-550b-a55b:free","nvidia/nemotron-3.5-super-vl:free","reflection/beam-contributor"]}},{"id":"stealth/tinsel-alpha","name":"Tinsel Alpha","created":1796352012,"description":"Tinsel Alpha is a small model for high-volume coding and too","architecture":{"modality":"text+image+file+audio+video->text","input_modalities":["text","image","video","file","audio"],"output_modalities":["text"],"tokenizer":"Other"},"top_provider":{"is_moderated":false,"context_length":1048576,"max_completion_tokens":943718},"pricing":{"prompt":"0","completion":"0","discount":0},"context_length":1048576,"per_request_limits":null,"supported_parameters":["include_reasoning","max_tokens","reasoning","reasoning_effort","response_format","structured_outputs","temperature","tool_choice","tools","top_p"],"expiration_date":null,"inference_provider_ids":["stealth"],"isFree":true,"mayTrainOnYourPrompts":true},{"id":"openrouter/free","name":"OpenRouter Free Models Router","created":1769917427,"description":"The simplest way to get free inference. openrouter/free is a","architecture":{"modality":"text+image->text","input_modalities":["text","image"],"output_modalities":["text"],"tokenizer":"Router"},"top_provider":{"is_moderated":false,"context_length":null,"max_completion_tokens":null},"pricing":{"prompt":"0","completion":"0"},"context_length":200000,"per_request_limits":null,"supported_parameters":["frequency_penalty","include_reasoning","logprobs","max_completion_tokens","max_tokens","min_p","presence_penalty","reasoning","reasoning_effort","repetition_penalty","response_format","seed","stop","structured_outputs","temperature","tool_choice","tools","top_k","top_logprobs","top_p"],"expiration_date":null,"inference_provider_ids":["virtual"],"isFree":true,"mayTrainOnYourPrompts":true},{"id":"nvidia/nemotron-3.5-super-vl:free","name":"NVIDIA: Nemotron 3.5 Super VL (free)","created":1792076662,"description":"NVIDIA Nemotron 3.5 Super VL is an open multimodal mixture-o","architecture":{"modality":"text+image+video->text","input_modalities":["text","image","video"],"output_modalities":["text"],"tokenizer":"Other"},"top_provider":{"is_moderated":false,"context_length":1000000,"max_completion_tokens":131072},"pricing":{"prompt":"0","completion":"0","discount":0},"context_length":1000000,"per_request_limits":null,"supported_parameters":["include_reasoning","max_tokens","reasoning","response_format","seed","structured_outputs","temperature","tool_choice","tools","top_p"],"expiration_date":null,"inference_provider_ids":["nvidia"],"isFree":true,"mayTrainOnYourPrompts":true},{"id":"reflection/beam-contributor","name":"Reflection: Beam 1.0 Contributor","created":1796083200,"description":"Beam 1.0 Contributor is Reflection's Beam reasoning model fo","architecture":{"input_modalities":["text"],"output_modalities":["text"],"tokenizer":"Other"},"top_provider":{"is_moderated":false,"context_length":1048576,"max_completion_tokens":131072},"pricing":{"prompt":"0","completion":"0"},"context_length":1048576,"supported_parameters":["max_tokens","temperature","stop","tools","tool_choice","reasoning","include_reasoning","response_format","structured_outputs"],"inference_provider_ids":["reflection"],"isFree":true,"mayTrainOnYourPrompts":true},{"id":"liquid/lfm-3-1.7b:free","name":"LiquidAI: LFM3-1.7B (free)","created":1794009477,"description":"A compact 1.7B-parameter text model with a 256K-token contex","architecture":{"modality":"text->text","input_modalities":["text"],"output_modalities":["text"],"tokenizer":"Other"},"top_provider":{"is_moderated":false,"context_length":262144,"max_completion_tokens":8192},"pricing":{"prompt":"0","completion":"0","discount":0},"context_length":262144,"per_request_limits":null,"supported_parameters":["frequency_penalty","include_reasoning","logprobs","max_completion_tokens","max_tokens","min_p","presence_penalty","reasoning","repetition_penalty","response_format","seed","stop","structured_outputs","temperature","tool_choice","tools","top_k","top_logprobs","top_p"],"expiration_date":null,"inference_provider_ids":["liquid"],"isFree":true,"mayTrainOnYourPrompts":true},{"id":"kilo-auto/balanced","name":"Auto Balanced","created":0,"description":"Great balance of price and capability.","architecture":{"input_modalities":["text","image"],"output_modalities":["text"],"tokenizer":"Other"},"top_provider":{"is_moderated":false,"context_length":1000000,"max_completion_tokens":65536},"pricing":{"prompt":"-1","completion":"-1","request":"0","image":"0","web_search":"0","internal_reasoning":"0"},"context_length":1000000,"supported_parameters":["max_tokens","temperature","tools","reasoning","include_reasoning"],"inference_provider_ids":[],"isFree":false,"mayTrainOnYourPrompts":false,"autoRouting":{"models":["anthropic/claude-haiku-5.5","deepseek/deepseek-v4.1-flash-1017","inclusionai/ling-3.1-flash","mistralai/mistral-large-4-0","moonshotai/kimi-k3","openai/gpt-6-luna","qwen/qwen3.8-flash","qwen/qwen3.8-max-0902","stepfun/step-5-preview","thinkingmachines/inkling-2-small","x-ai/grok-4.7","xiaomi/mimo-v2.6-pro","z-ai/glm-5.3","z-ai/glm-5.3-flash"]}},{"id":"openai/gpt-6-luna","name":"OpenAI: GPT-6 Luna","created":1790100786,"description":"GPT-6 Luna is the fast, cost-efficient model in OpenAI's GPT","architecture":{"modality":"text+image+file->text","input_modalities":["file","image","text","pdf"],"output_modalities":["text"],"tokenizer":"GPT"},"top_provider":{"is_moderated":true,"context_length":1050000,"max_completion_tokens":128000},"pricing":{"prompt":"0.0000001","completion":"0.0000005","input_cache_read":"0.00000001","input_cache_write":"0.000000125","web_search":"0.01","discount":0},"context_length":1050000,"per_request_limits":null,"supported_parameters":["include_reasoning","max_completion_tokens","max_tokens","reasoning","reasoning_effort","response_format","seed","structured_outputs","tool_choice","tools","verbosity"],"expiration_date":null,"inference_provider_ids":["amazon-bedrock","azure","google-vertex","openai"],"isFree":false,"mayTrainOnYourPrompts":false}]})JSON";

static const ModelInfo* find(const ModelCatalog& c, const std::string& id) {
    for (const ModelInfo& m : c.models) if (m.id == id) return &m;
    return nullptr;
}

int run_catalog() {
    check::reset();
    ModelCatalog cat;

    check::section("parseModelCatalog - real /models answer");
    is("parses", parseModelCatalog(MODELS_FIXTURE, cat));
    is("keeps the 6 free entries only", cat.models.size() == 6, std::to_string(cat.models.size()));
    is("paid entries dropped", !find(cat, "openai/gpt-6-luna") && !find(cat, "kilo-auto/balanced"));
    is("free id without :free suffix kept", find(cat, "reflection/beam-contributor") != nullptr);
    {
        const ModelInfo* vl = find(cat, "nvidia/nemotron-3.5-super-vl:free");
        is("vision model: name, \" (free)\" dropped", vl && vl->name == "NVIDIA: Nemotron 3.5 Super VL");
        is("vision model: image input", vl && vl->imageInput);
        is("vision model: tools", vl && vl->tools);
        const ModelInfo* router = find(cat, "kilo-auto/free");
        is("kilo-auto/free: text only", router && !router->imageInput);
    }
    is("autoRouting models read",
       cat.autoModels.size() == 4 && cat.autoModels[0] == "baidu/ernie-5.5-flash-preview:free"
       && cat.autoModels[3] == "reflection/beam-contributor");

    check::section("parseModelCatalog - damaged input");
    {
        ModelCatalog c;
        is("not JSON", !parseModelCatalog("<html>504</html>", c) && c.models.empty());
        is("empty string", !parseModelCatalog("", c));
        is("no data array", !parseModelCatalog(R"({"error":"x"})", c));
        is("truncated download", !parseModelCatalog(std::string(MODELS_FIXTURE).substr(0, 3000), c));
        is("no free model is a valid answer",
           parseModelCatalog(R"({"data":[{"id":"a/b","isFree":false}]})", c) && c.models.empty());
        is("isFree must be a real true",
           parseModelCatalog(R"({"data":[{"id":"a/b","isFree":"true"},{"id":"c/d","isFree":1}]})", c)
           && c.models.empty());
        parseModelCatalog(R"({"data":[{"id":"noslash","isFree":true},{"isFree":true},{"id":7,"isFree":true},{"id":"x/y","isFree":true}]})", c);
        is("malformed ids skipped", c.models.size() == 1 && c.models[0].id == "x/y");
        is("missing name -> id", c.models.size() == 1 && c.models[0].name == "x/y");
        is("missing fields -> no image, no tools", c.models.size() == 1 && !c.models[0].imageInput && !c.models[0].tools);
        std::string many = R"({"data":[)";
        for (int i = 0; i < 300; ++i) many += (i ? "," : "") + std::string(R"({"id":"v/m)") + std::to_string(i) + R"(","isFree":true})";
        many += "]}";
        is("bounded number of models", parseModelCatalog(many, c) && c.models.size() == 64);
    }

    check::section("cache round-trip");
    {
        ModelCatalog back;
        is("cache document parses back", parseModelCatalog(catalogCacheJson(cat), back));
        bool same = back.models.size() == cat.models.size() && back.autoModels == cat.autoModels;
        for (size_t i = 0; same && i < cat.models.size(); ++i)
            same = back.models[i].id == cat.models[i].id && back.models[i].name == cat.models[i].name
                && back.models[i].imageInput == cat.models[i].imageInput && back.models[i].tools == cat.models[i].tools;
        is("same models, same order, same flags", same);
        is("cache is small", catalogCacheJson(cat).size() < 2000, std::to_string(catalogCacheJson(cat).size()));
        is("saved to the SD card", saveModelCache(cat));
        ModelCatalog loaded = loadModelCache();
        is("loaded from the SD card", loaded.models.size() == cat.models.size() && loaded.autoModels == cat.autoModels);
        ModelCatalog empty;
        is("empty catalog round-trips", parseModelCatalog(catalogCacheJson(empty), back) && back.models.empty());
    }

    check::section("visionModelFor");
    {
        Config cfg;
        is("auto -> prefers nemotron VL", visionModelFor(cat, cfg) == "nvidia/nemotron-3.5-super-vl:free",
           visionModelFor(cat, cfg));
        cfg.model = "stealth/tinsel-alpha";
        is("user's pick reads images -> kept", visionModelFor(cat, cfg) == "stealth/tinsel-alpha");
        cfg.model = "reflection/beam-contributor";
        is("user's pick is text-only -> a vision model", visionModelFor(cat, cfg) == "nvidia/nemotron-3.5-super-vl:free");

        ModelCatalog noVl = cat;
        noVl.models.erase(std::remove_if(noVl.models.begin(), noVl.models.end(),
            [](const ModelInfo& m) { return m.id == "nvidia/nemotron-3.5-super-vl:free"; }), noVl.models.end());
        Config autoCfg;
        is("without it -> another, not the router", visionModelFor(noVl, autoCfg) == "stealth/tinsel-alpha");
        ModelCatalog onlyRouter;
        onlyRouter.models.push_back({"openrouter/free", "OpenRouter Free", true, true});
        onlyRouter.models.push_back({"a/text", "Text", false, true});
        is("only the router reads images -> router", visionModelFor(onlyRouter, autoCfg) == "openrouter/free");
        ModelCatalog none;
        is("unknown catalog -> last-resort default", visionModelFor(none, autoCfg) == VISION_MODEL_FALLBACK);
        ModelCatalog textOnly;
        textOnly.models.push_back({"a/text", "Text", false, true});
        is("no vision model at all -> last-resort default", visionModelFor(textOnly, autoCfg) == VISION_MODEL_FALLBACK);
    }

    check::section("visionCandidates");
    {
        std::vector<std::string> v = visionCandidates(cat);
        is("all free vision models, preferred first, router last",
           v.size() == 3 && v[0] == "nvidia/nemotron-3.5-super-vl:free" && v[1] == "stealth/tinsel-alpha"
           && v[2] == "openrouter/free");
        ModelCatalog none;
        is("unknown catalog -> the fallback alone",
           visionCandidates(none).size() == 1 && visionCandidates(none)[0] == VISION_MODEL_FALLBACK);
    }

    check::section("nextVisionModel");
    {
        is("the preferred one failed -> the next one",
           nextVisionModel(cat, {"nvidia/nemotron-3.5-super-vl:free"}) == "stealth/tinsel-alpha");
        is("another one failed -> the preferred one",
           nextVisionModel(cat, {"stealth/tinsel-alpha"}) == "nvidia/nemotron-3.5-super-vl:free");
        is("first one empty, its retry refused -> neither of them",
           nextVisionModel(cat, {"nvidia/nemotron-3.5-super-vl:free", "stealth/tinsel-alpha"}) == "openrouter/free");
        is("an empty entry (no refusal recorded) is ignored",
           nextVisionModel(cat, {"nvidia/nemotron-3.5-super-vl:free", ""}) == "stealth/tinsel-alpha");
        is("all of them had the turn -> none",
           nextVisionModel(cat, {"nvidia/nemotron-3.5-super-vl:free", "stealth/tinsel-alpha", "openrouter/free"}).empty());
        ModelCatalog none;
        is("the fallback itself failed and nothing else is known -> none",
           nextVisionModel(none, {VISION_MODEL_FALLBACK}).empty());
    }

    check::section("tools, retry list, free ids");
    {
        ModelCatalog c;
        c.models.push_back({"a/notools", "No tools", true, false});
        is("model without tools", !modelSupportsTools(c, "a/notools"));
        is("unknown model -> assume tools", modelSupportsTools(c, "z/unknown"));
        is("retry list = what the router uses", retryCandidates(cat) == cat.autoModels);
        ModelCatalog none;
        is("retry list without a catalog -> fallback",
           retryCandidates(none).size() == sizeof(TEXT_RETRY_FALLBACK) / sizeof(TEXT_RETRY_FALLBACK[0]));
        std::vector<std::string> ids = catalogFreeIds(cat);
        is("free ids", ids.size() == 6 && ids[0] == "kilo-auto/free");
        Config picked;
        picked.model = "liquid/lfm-3-1.7b:free";
        is("a still-free pick survives", !resetUnknownModel(picked, ids) && picked.model == "liquid/lfm-3-1.7b:free");
        picked.model = "openai/gpt-6-luna";
        is("a pick that is not free -> auto", resetUnknownModel(picked, ids) && picked.model == MODEL_AUTO);
    }

    return check::report("catalog");
}
