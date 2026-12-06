# ChatNX 2.0.0: drop Puter, go account-free

Implementation brief for Claude Code. Read it fully before touching anything.

## Goal

ChatNX 1.x needs a Puter account and a pasted token (QR pairing, quota screen,
1000 free credits a month). 2.0.0 removes Puter **entirely** and runs on services
that need **no account, no key and no token**:

| Feature | Service | Anonymous limit (per IP) |
|---|---|---|
| Text chat | Kilo Gateway, `kilo-auto/free` | 200 requests / hour |
| Screenshot questions (vision) | Kilo Gateway, a free model with image input | same budget |
| Image generation | Pollinations Classic API | 1 image / 45 s |
| Voice dictation | OVHcloud AI Endpoints, Whisper | 2 requests / minute |

The user installs the .nro and chats immediately. No setup step of any kind.
There is **no fallback provider** and no "account mode": that is a deliberate
decision. Outages are caught by the monitoring workflow (work item 11).

## Ground rules

- **Git:** work on a branch `v2.0.0`, one commit per work item (or smaller).
  Author every commit as `Jonathan Levy <jonathan.levy2@etu.univ-paris1.fr>`
  (the identity already used in this repo). **Never** add `Co-Authored-By`,
  `Claude-Session` or any other AI attribution trailer to commit messages, and
  no "Generated with Claude Code" line in PR descriptions. Commit messages in
  English, imperative, explaining *why*, like the existing history.
- Do not tag `v2.0.0` or publish a release: Jonathan does that after testing
  on console.
- Keep the existing conventions, they exist for crash reasons:
  - worker threads never call `uiText()` (they return a `NetError` code; the
    main thread localizes it);
  - worker threads never touch the filesystem (Horizon fsdev is not
    thread-safe); file reads/writes happen on the main thread;
  - network threads use `SDL_CreateThreadWithStackSize(..., 2 * 1024 * 1024, ...)`
    (curl + mbedTLS overflow the default stack);
  - keep `MAX_RESPONSE_BYTES` bounding on every buffered response.
- Code comments and repo docs stay in English.
- Before each commit: `sh tests/run.sh` and `./scripts/check-lang.sh` pass,
  and the Switch build compiles (`make`).

## Verified facts (tested live on 2026-12-06)

Everything below was measured with real requests. Do not "fix" these numbers
from memory; if something disagrees, re-test and say so.

### Kilo Gateway (chat + vision)

- Base URL `https://api.kilo.ai/api/gateway`, OpenAI-compatible
  (`POST /chat/completions`, `GET /models`). Docs:
  https://kilo.ai/docs/gateway/authentication and
  https://kilo.ai/docs/gateway/models-and-providers
- **No `Authorization` header at all.** Anonymous access is allowed for free
  models only, identified by IP, 200 requests/hour/IP.
- A non-free model without key returns HTTP 401
  `{"error":{"code":"PAID_MODEL_AUTH_REQUIRED",...}}`.
- No rate-limit headers in responses (`x-ratelimit-*` absent). The response
  carries `x-kilo-resolved-model` and the JSON `model` field = the model that
  actually answered.
- Terms (https://kilo.ai/terms) §5(C)(i) explicitly allow using the API to make
  the service available to your own end users; §11(D) lets Kilo change or stop
  the service at any time.
- `GET /models` is ~625 KB, ~460 entries. Useful fields per entry: `id`,
  `name`, `isFree` (bool), `mayTrainOnYourPrompts` (bool),
  `architecture.input_modalities` (array), `supported_parameters` (array),
  `autoRouting` (object with `models` array, only on router entries).
  **Filter on `isFree == true`, not on a `:free` suffix**: some free models
  (`reflection/beam-contributor`, `stealth/...`) have no suffix. On test day
  14 models were free and **all 14 had `mayTrainOnYourPrompts: true`**.
- `kilo-auto/free` input modalities = **text only**. Any request whose
  messages contain an image returns HTTP 400 "This model supports text input
  only. This conversation contains an image...". Vision-capable free models on
  test day: `nvidia/nemotron-3.5-super-vl:free`, `particle-ai/particle-1:free`,
  `nvidia/nemotron-3-nano-omni-30b-a3b-reasoning:free`, `openrouter/free`.
  `nemotron-3.5-super-vl` correctly read and translated a Japanese dialogue box
  on a 1280x720 JPEG screenshot (~3 s).
- **Every free model is a reasoning model.** With `max_tokens: 300` some
  returned empty `content` (all tokens spent reasoning) or a sentence cut in
  half. `reasoning: {"enabled": false}` is **ignored**. What works:
  `max_tokens: 2000`, `reasoning: {"effort": "low"}`, `include_reasoning: false`
  (the reasoning text is then not sent back, smaller responses).
  With these settings `kilo-auto/free` answered 8/8 French prompts, mostly in
  1 to 7 s, worst case 19.5 s. `openrouter/free` was worse (routes to 1.7B
  models, one empty answer after 52 s): do not use it as the text default.
- `kilo-auto/free` routes per request among a curated set (on test day:
  ernie-5.5-flash, nemotron-3-ultra, nemotron-3.5-super-vl, beam-contributor),
  so tone can vary between messages. That is acceptable.
- **Tool calling works.** With ChatNX's current image-intent router prompt and
  `generate_image` tool: `kilo-auto/free` 4/4, `nemotron-3-ultra` 4/4,
  `ernie-5.5-flash` 3/4. Cases: explicit French drawing request -> tool call;
  normal question -> no tool; bare "oui" with no offer -> no tool; "oui vas-y"
  after the assistant offered a logo -> tool call.
- Streaming (SSE) works but is **not** needed for 2.0.0: keep non-streaming.
- Audio input (`input_audio`) on `nemotron-3-nano-omni` was tried for
  dictation: 1 good, 1 garbled, 1 empty out of 3. **Rejected**, use Whisper.

### Pollinations Classic API (images)

- Docs: https://github.com/pollinations/pollinations/blob/master/APIDOCS.md
- `GET https://image.pollinations.ai/prompt/{URL-encoded prompt}?width=768&height=768&seed={n}`
  returns `image/jpeg` directly (~80 KB, ~5 s). No key, no account.
- Max 768x768 area, one model, **small "pollinations.ai" logo bottom-right**.
- Limit: one image at a time, at least 45 s apart, per IP. Beyond that:
  **HTTP 402** with a `Retry-After` header (a `HEAD` gets 429).
- Quality is clearly below Puter's gpt-image (a "duck knight riding a dragon"
  came out as a knight on a winged horse). Accepted trade-off.

### OVHcloud AI Endpoints (dictation)

- `POST https://oai.endpoints.kepler.ai.cloud.ovh.net/v1/audio/transcriptions`,
  multipart form, OpenAI-compatible: `file`, `model=whisper-large-v3-turbo`,
  `language`, `response_format=json` -> `{"text": "..."}`.
- Anonymous limit 2 requests/minute/IP/model, confirmed by the public catalog
  `https://catalog.endpoints.ai.ovh.net/rest/v1/models_v2`
  (`rate_limit_api_anonymous`) and
  https://docs.ovhcloud.com/en/guides/public-cloud/ai-machine-learning/ai-endpoints-capabilities
- **Not verified end-to-end**: from the test machine (shared cloud IP) every
  call got 429. First thing to check on console from a home connection.

## Delete

- `source/pairing_server.cpp`, `include/pairing_server.h`
- `source/usage.cpp`, `include/usage.h`, `tests/test_usage.cpp` (and its entry
  in `tests/suites.h` / `tests/run.sh`)
- `romfs/puter_dashboard_qr.bmp`
- `downloadQRCode()` and the quota code in `net.cpp`
  (`fetchPuterUsageImpl`, `quotaThread`, `startQuotaFetch`, `USAGE_URL`)
- Screens `Screen::Usage`, `Screen::Pairing`, `Screen::ImageEngine` and every
  branch handling them in `main.cpp` / `ui.cpp`
- Token entry (keyboard token flow, `eyJ` format check), `Config::token`,
  `Config::imageDriver`, `Config::imageModel`
- In `constants.h`: `API_URL`, `USAGE_URL`, `IMAGE_URL`, `CHAT_INTERFACE`,
  `CHAT_DRIVER`, `MODELS[]`, `MODEL_TIER[]`, `IMAGE_ENGINES[]`, `IMAGE_TIER[]`
- `assets/screenshots/usage.png` and its README reference

`keyboard.cpp` stays (chat input uses it), only its token usage goes.

## Work items

Do them in this order. Each one should leave the project compiling.

### 1. Config and store (`types.h`, `store.cpp`, `config.example.json`)

- `Config` keeps `model` and `language`; add `bool noticeAccepted = false`.
- `model` default: `"auto"`, meaning `kilo-auto/free` for text turns and an
  automatically chosen vision model for image turns (see item 3).
- `loadConfig`: silently ignore `puter_token`, `image_driver`, `image_model`
  from 1.x configs. If `model` is a 1.x Puter ID (anything that is not `"auto"`
  and not a free id once the catalog is known), reset it to `"auto"`.
- `saveConfig`: write only `model`, `language`, `notice_accepted`. The old token
  disappears from the SD card on first save (good for privacy).
- Update the first-launch template and `config.example.json`.
- Keep the `chatbotNX` legacy directory migration.

### 2. Network client (`net.cpp`, `constants.h`, `json.cpp`)

- Constants: `KILO_BASE`, `KILO_CHAT_URL`, `KILO_MODELS_URL`,
  `POLLINATIONS_IMAGE_URL`, `OVH_STT_URL`, `OVH_STT_MODEL`,
  `TEXT_MODEL_AUTO = "kilo-auto/free"`. Hard-coded model IDs only as last-resort
  defaults when the catalog is unavailable (they rot, comment that).
- One `postJson(url, body, response, status, cc)` helper, **no Authorization
  header**, `Content-Type: application/json; charset=utf-8`,
  `User-Agent: ChatNX/<APP_VERSION_STR>`, connect timeout 15 s, total 90 s.
- Chat body (OpenAI shape): `model`, `messages` (system + `apiHistory(history, 16)`),
  `max_tokens: 2000`, `reasoning: {"effort":"low"}`, `include_reasoning: false`,
  `temperature: 0.4`. Keep the existing "400 mentions temperature -> replay
  without it" fallback.
- Images in messages: always the OpenAI `image_url` data-URL form. Remove the
  Claude-specific `source/base64` branch.
- Parsing: add `extractChatContent()` and `extractToolCall()` to `json.cpp`
  (`choices[0].message.content`, `choices[0].message.tool_calls[0].function`).
  `content` can be `null` or `""`. The current `extractAssistantText()` looks
  for Puter's `result` envelope and must not be reused.
- Empty content (no tool call): retry **once** with another free text model
  from the catalog (one from `kilo-auto/free`'s `autoRouting.models` that is not
  the `model` that just answered). Still empty -> `NetError::BadResponse`.
- Error mapping (`classifyError` / `netErrorText`):
  - 401/403, or `PAID_MODEL_AUTH_REQUIRED` on the `auto` model: new code
    `NetError::ServiceRefused` -> text "The free AI service refused the request.
    Check for a ChatNX update." (this is the message users see if Kilo ever
    closes anonymous access);
  - `PAID_MODEL_AUTH_REQUIRED` on a user-picked model: reset `model` to `auto`
    and tell the user that model is no longer free;
  - 429 -> `RateLimited` ("Limit reached: 200 messages per hour per connection.");
  - 5xx -> `ServerDown`; transport errors unchanged.
- System prompt: replace "talking to the Puter AI gateway" by "using free AI
  models through Kilo Gateway"; keep the rest (plain text, no Markdown,
  language name + ISO code, image generation available).

### 3. Model catalog (`net.cpp`, new small module if cleaner)

- At startup, background thread: `GET /models`. Keep entries with
  `isFree == true`: `id`, `name`, `hasImageInput`
  (`input_modalities` contains `"image"`), `autoRouting.models` if present.
- The payload is ~625 KB with ~460 nested objects: the `find()`-based helpers in
  `json.cpp` are too fragile for it. Vendor a small MIT JSON parser (cJSON is
  fine, two files) and use it **only** here and in the new response parsers.
- Hand the parsed list to the main thread; the main thread writes a cache file
  `sdmc:/config/ChatNX/models_cache.json` so the next launch has a list even
  offline. Never write it from the worker.
- Vision model choice for an image turn: the user's model if it has image
  input, else the first free model with image input, preferring
  `nvidia/nemotron-3.5-super-vl:free` when present, then anything except
  `openrouter/free`, then `openrouter/free`.

### 4. Images in history (`history.cpp`, `net.cpp`)

- `kilo-auto/free` rejects the whole request if **any** message has an image,
  and `apiHistory` re-sends up to 16 turns. So: embed image bytes only for the
  **latest** user message that has one; every older user image becomes the text
  `[screenshot sent earlier]` appended to that message.
- Route the request: embedded image present -> vision model (item 3), else the
  text model (`kilo-auto/free` or the user's pick).
- `preloadRequestImages` only needs to read that one latest image now.
- Add offline tests for this in `tests/test_history.cpp`.

### 5. One request instead of two (`smartThread`)

- Today a turn costs two requests: `classifyImageIntent` (router on
  gpt-5.4-nano) then `callPuter`. Merge them: send the chat request **with**
  the `generate_image` tool (`tool_choice: "auto"`) and append the router rules
  to the system prompt (keep the conditional confirmation clause word for word,
  it is what stops a bare "oui" from triggering a drawing).
- Response has a `generate_image` tool call -> image generation (item 6) with
  its `prompt`. Otherwise `content` is the answer. If both are present, the tool
  call wins.
- Keep `lastUserImageHeuristic`: use it only when the chat request fails at the
  transport/5xx level, to still attempt an image when the user clearly asked
  for one.
- Vision models listed in item 3 all advertise `tools` in
  `supported_parameters`; still, if an image turn's vision model lacks `tools`,
  send that request without tools.

### 6. Image generation (`net.cpp`, `store.cpp`)

- `GET POLLINATIONS_IMAGE_URL + curl_easy_escape(prompt) + "?width=768&height=768&seed=" + random`.
  Cap the prompt at 500 characters before escaping. No auth header.
- Extend `httpGetBinary` (or add a variant) so the caller gets the HTTP status
  and the `Retry-After` header.
- 402 -> `NetError::RateLimited` plus the seconds from `Retry-After`; the main
  thread shows "Next free image in N s".
- Also keep a client-side cooldown: if the last image was less than 45 s ago,
  show the countdown without calling the API.
- The result is JPEG. `saveGeneratedImage` always writes `.png` today: pick the
  extension from the magic bytes (`FF D8 FF` -> `.jpg`, `89 50 4E 47` -> `.png`).
  Test in `tests/test_image.cpp`.

### 7. Dictation (`stt.cpp`, `audio.cpp`)

- Replace the Puter `drivers/call` request with a multipart POST (`curl_mime`)
  to `OVH_STT_URL`: part `file` (filename `speech.wav`, type `audio/wav`),
  `model`, `language` (2-letter code, `zh-CN`/`zh-TW` -> `zh` as today),
  `response_format=json`. Parse `"text"`.
- Capture is 48 kHz **stereo** 16-bit (hardware-fixed). Before sending, downmix
  to mono and resample to 16 kHz (average L/R, then a simple low-pass +
  decimate by 3). A 15 s clip goes from ~2.9 MB to ~480 KB.
- 429 -> localized "Dictation is limited to 2 per minute. Try again shortly."
- Update the `MIC_MAX_SECONDS` comment (it talks about Puter STT quota); keep 15 s.

### 8. UI (`ui.cpp`, `main.cpp`, `types.h`)

- Remove the Usage, Pairing and ImageEngine screens. First launch opens the
  privacy notice (below), then Chat; never a token screen.
- Options rows become: Text AI model, AI & interface language,
  About & privacy (action, re-shows the notice), Gallery, Quit. Update
  `Layout::optCount` **and** every index-based handler in `main.cpp`.
- Models screen: built from the catalog. First row "Auto (recommended)"
  (= `auto`), then free models by `name`, with a "vision" badge when they take
  images. Remove the $/$$/$$$ badges, the "Custom model..." and
  "Custom engine..." rows. Empty catalog (offline, no cache): show only Auto.
  Replace `model_note` with: "Free models change over time. Auto picks one for you."
- Privacy notice (first launch, A to continue, sets `noticeAccepted`):
  "ChatNX uses free AI models through Kilo Gateway, Pollinations and OVHcloud.
  No account is needed. These free models may store your messages and
  screenshots and use them to improve their services: don't send personal or
  confidential information. Limits per connection: 200 messages per hour,
  one image every 45 seconds, 2 dictations per minute."

### 9. Translations (`romfs/lang/*.lang`, 28 files)

- Delete obsolete keys everywhere, at least: `usage`, `token`, `usage_title`,
  `usage_quota`, `credits`, `usage_info`, `quota_monthly`, `usage_details`,
  `sort_cost`, `loading_quota`, `enter_token`, `token_missing`, `token_saved`,
  `kbd_token_header`, `kbd_token_guide`, `kbd_token_ok`, `token_invalid_format`,
  all `pair_*`, `engine_selected`, `custom_model`, `custom_driver`,
  `model_image`. Grep each key before deleting to be sure nothing still uses it.
- Add the new keys (notice, about row, auto model, vision badge, model no
  longer free, service refused, image cooldown, dictation limit) and
  **translate them properly in all 28 languages**, RTL ones included.
- `./scripts/check-lang.sh` must pass.

### 10. Tests

- `tests/run.sh` (offline): drop the usage suite; update `test_store`
  (1.x config with `puter_token` loads and is rewritten without it; unknown
  model resets to `auto`), `test_json` (content, null content, tool call,
  catalog parsing on a trimmed real `/models` fixture), `test_history`
  (image collapsing), `test_image` (extension from magic bytes).
- Rewrite `tests/run_live.sh` without `PUTER_TOKEN`: the same checks as the
  monitor (item 11), runnable by hand.

### 11. Service monitor: GitHub issue on breakage

Add `.github/workflows/service-monitor.yml` plus a script it runs (for example
`scripts/service-check.sh`, shared with `tests/run_live.sh` if convenient).

- Triggers: `schedule` every 6 hours (`17 */6 * * *`) and `workflow_dispatch`.
- `permissions: issues: write, contents: read`. No secrets needed.
- Checks, all anonymous:
  1. Kilo chat: `kilo-auto/free`, "Reply with the single word OK", body as in
     item 2 -> 200 and non-empty content (one retry if empty).
  2. Kilo catalog: `GET /models` -> at least one `isFree`, at least one free
     model with image input, `kilo-auto/free` present.
  3. Kilo vision: a small generated PNG with text to the vision model chosen
     as in item 3 -> 200 and non-empty content.
  4. Pollinations: `GET` a 256x256 image -> 200 `image/jpeg`.
  5. OVH Whisper: 1 s of generated silence as WAV -> 200 with a `text` key.
- Classification. Runner IPs are shared, so limits are not outages:
  - **FAIL**: 401/403, `PAID_MODEL_AUTH_REQUIRED` on a free model, no free
    models / no free vision model, 404 on an endpoint, wrong content type,
    DNS/TLS failure, or 5xx still present after one retry 60 s later.
  - **OK (limited)**: 429, Pollinations 402.
- Issue handling with `gh` (preinstalled on runners, `GH_TOKEN: ${{ github.token }}`):
  - label `service-down` (create it if missing);
  - FAIL and no open issue with that label -> open one, title
    "Service check failed: <services>", body with each failing check, HTTP
    status, first 300 chars of the response and the UTC time;
  - FAIL and an open issue exists -> comment only if the set of failing checks
    changed (no spam every 6 hours);
  - all OK and an open issue exists -> comment "All checks pass again" and close it.

### 12. Docs and version

- `Makefile`: `APP_VERSION := 2.0.0`.
- `README.md`:
  - Features: free models, no account; screenshot questions; image generation
    (Pollinations, with its logo); dictation (OVHcloud Whisper).
  - Requirements: Atmosphere CFW + Wi-Fi. No account, no token.
  - Installation: drop every token / pairing / config step.
  - A "Privacy and limits" note with the notice text and the three limits.
  - Acknowledgements: Kilo Gateway, Pollinations, OVHcloud AI Endpoints.
  - Code layout: remove `pairing_server` and `usage`.
  - Remove `usage.png` from the screenshot table. Leave a TODO comment that
    `options.png` and `chat.png` must be retaken on console.
- Do not edit the Homebrew App Store listing (Jonathan does it by hand), but
  list in the final summary what its description must now say.

## Acceptance (Jonathan, on a real Switch)

- Fresh SD card (no `config/ChatNX`): notice, then chat works with no token.
- Upgrade over a 1.0.1 config with a token: loads, token gone from
  `config.json` after the first save, model reset to Auto, history intact.
- TLS works from the console to `api.kilo.ai`, `image.pollinations.ai` and
  `oai.endpoints.kepler.ai.cloud.ovh.net` (mbedTLS).
- Text chat in French, Japanese and Arabic (RTL).
- Screenshot of a Japanese game dialogue -> translated.
- Earlier screenshot in the conversation, then a text-only question -> still
  answered (no 400 "text input only").
- "Dessine-moi un canard en armure" -> image saved as `.jpg`, shown in chat and
  gallery. A second image within 45 s -> countdown, no request sent.
- A bare "oui" with no offer -> normal answer, no image.
- 15 s dictation -> transcription (**first real test of OVH from a home IP**).
- Airplane mode -> network error message, no crash.

## Out of scope for 2.0.0

- Streaming responses.
- Any paid model, API key field, or second provider.
- Local inference.
