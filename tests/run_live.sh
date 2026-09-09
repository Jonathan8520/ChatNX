#!/bin/sh
# ============================================================================
#  Live Puter checks — the ones run.sh cannot make.
#
#  These hit the real API to catch DRIFT: an endpoint going subscription-only, a
#  model rejecting a parameter it used to accept, an image driver breaking
#  server-side. That class of breakage is invisible to offline tests and to the
#  compiler, and it is what actually took chat down in Sept 2026.
#
#  Usage:  PUTER_TOKEN=eyJ... sh tests/run_live.sh
#          PUTER_TOKEN=eyJ... sh tests/run_live.sh --images   (also generates
#              one image per engine; costs credits, several seconds each)
#
#  The token is read from the environment only — never from a file in the repo,
#  never passed on a command line where it would land in shell history.
# ============================================================================
set -u

if [ -z "${PUTER_TOKEN:-}" ]; then
    echo "error: set PUTER_TOKEN first, e.g.  PUTER_TOKEN=eyJ... sh tests/run_live.sh" >&2
    exit 2
fi

API="https://api.puter.com/drivers/call"
USAGE="https://api.puter.com/metering/usage"
AUTH="Authorization: Bearer $PUTER_TOKEN"
JSON="Content-Type: application/json"
TMP=${TMPDIR:-/tmp}/chatnx_live.$$
trap 'rm -f "$TMP".*' EXIT

pass=0
fail=0
ok()   { pass=$((pass + 1)); printf '    %-46s ok    %s\n' "$1" "${2:-}"; }
bad()  { fail=$((fail + 1)); printf '    %-46s FAIL  %s\n' "$1" "${2:-}"; }

# The curated chat models, kept in step with MODELS[] in include/constants.h.
MODELS="gpt-5.4-nano gpt-5.5 claude-haiku-4-5 claude-sonnet-5 claude-fable-5 gemini-3.5-flash deepseek-v4-flash"
# Image engines, kept in step with IMAGE_ENGINES[]: "driver|model" (empty model
# means the driver picks its own default).
ENGINES="openai-image-generation| openai-image-generation|gpt-image-1 xai-image-generation| gemini-image-generation|"

printf '\n  chat: every model in MODELS[] answers\n'
for m in $MODELS; do
    # temperature 0.4 is what buildRequest sends; net.cpp replays without it when
    # the model refuses, so a refusal here is expected, not a failure.
    printf '{"interface":"puter-chat-completion","driver":"ai-chat","method":"complete","args":{"model":"%s","temperature":0.4,"max_tokens":700,"messages":[{"role":"system","content":"You are ChatNX."},{"role":"user","content":"Reply with exactly: PONG"}]}}' "$m" > "$TMP.body"
    curl -s -m 90 -H "$AUTH" -H "$JSON" --data-binary @"$TMP.body" "$API" > "$TMP.out"
    note=""
    if ! grep -q '"success":true' "$TMP.out" && grep -q 'temperature' "$TMP.out"; then
        note="(needed the no-temperature replay)"
        printf '{"interface":"puter-chat-completion","driver":"ai-chat","method":"complete","args":{"model":"%s","max_tokens":700,"messages":[{"role":"system","content":"You are ChatNX."},{"role":"user","content":"Reply with exactly: PONG"}]}}' "$m" > "$TMP.body"
        curl -s -m 90 -H "$AUTH" -H "$JSON" --data-binary @"$TMP.body" "$API" > "$TMP.out"
    fi
    if grep -q '"success":true' "$TMP.out"; then
        ok "$m" "$note"
    else
        bad "$m" "$(sed -n 's/.*"error":"\([^"]\{0,70\}\).*/\1/p' "$TMP.out" | head -1)"
    fi
done

printf '\n  chat: the guards buildRequest relies on\n'
guard() {   # guard <label> <messages json> <expect: accept|reject>
    printf '{"interface":"puter-chat-completion","driver":"ai-chat","method":"complete","args":{"model":"gpt-5.4-nano","max_tokens":50,"messages":[%s]}}' "$2" > "$TMP.body"
    curl -s -m 60 -H "$AUTH" -H "$JSON" --data-binary @"$TMP.body" "$API" > "$TMP.out"
    if grep -q '"success":true' "$TMP.out"; then got=accept; else got=reject; fi
    if [ "$got" = "$3" ]; then ok "$1" "($got)"; else bad "$1" "expected $3, got $got"; fi
}
# If these ever start being accepted, the filtering in buildRequest is dead
# weight; if the workarounds start being rejected, chat breaks.
guard "role \"error\" is still rejected" '{"role":"error","content":"boom"},{"role":"user","content":"hi"}' reject
guard "empty content is still rejected"  '{"role":"user","content":""}' reject
guard "the single-space stand-in works"  '{"role":"user","content":" "}' accept
guard "the generated-image placeholder works" '{"role":"assistant","content":"[generated an image]"},{"role":"user","content":"and then?"}' accept

printf '\n  image: engines in IMAGE_ENGINES[] still exist\n'
for spec in $ENGINES; do
    driver=$(printf '%s' "$spec" | cut -d'|' -f1)
    model=$(printf '%s' "$spec" | cut -d'|' -f2)
    label="$driver${model:+ + $model}"
    if [ "${1:-}" = "--images" ]; then
        if [ -n "$model" ]; then args="{\"prompt\":\"a red apple\",\"model\":\"$model\"}"; else args='{"prompt":"a red apple"}'; fi
        curl -s -m 180 -H "$AUTH" -H "$JSON" \
             -d "{\"interface\":\"puter-image-generation\",\"driver\":\"$driver\",\"method\":\"generate\",\"args\":$args}" "$API" > "$TMP.out"
        if grep -q '"success":true' "$TMP.out"; then ok "$label" "generated"
        else bad "$label" "$(sed -n 's/.*"error":"\([^"]\{0,70\}\).*/\1/p' "$TMP.out" | head -1)"; fi
    else
        # Free probe: an unknown METHOD on a real driver reports the method as
        # missing, while an unknown DRIVER reports the driver as missing. Neither
        # generates an image, so neither costs credits.
        curl -s -m 40 -H "$AUTH" -H "$JSON" \
             -d "{\"interface\":\"puter-image-generation\",\"driver\":\"$driver\",\"method\":\"__probe__\",\"args\":{}}" "$API" > "$TMP.out"
        if grep -q "Driver not found" "$TMP.out"; then bad "$label" "driver gone"
        else ok "$label" "driver present (probe only; --images to generate)"; fi
    fi
done

printf '\n  speech-to-text: the driver still accepts our WAV shape\n'
# 0.5 s of 16 kHz mono 16-bit silence, built inline so no audio fixture has to
# live in the repo. Same shape audio.cpp produces, and the sizes must be exact
# or the model rejects the file outright. All little-endian, in octal:
#   RIFF size  = 36 + 16000 = 16036 = 0x3EA4 -> \244\076\000\000
#   sampleRate = 16000              = 0x3E80 -> \200\076\000\000
#   byteRate   = 16000 * 1 * 2      = 0x7D00 -> \000\175\000\000
#   data size  = 8000 samples * 2   = 16000  -> \200\076\000\000
printf 'RIFF' > "$TMP.wav"
printf '\244\076\000\000WAVEfmt \020\000\000\000\001\000\001\000\200\076\000\000\000\175\000\000\002\000\020\000data\200\076\000\000' >> "$TMP.wav"
dd if=/dev/zero bs=16000 count=1 >> "$TMP.wav" 2>/dev/null
b64=$(base64 -w0 < "$TMP.wav" 2>/dev/null || base64 < "$TMP.wav" | tr -d '\n')
printf '{"interface":"puter-speech2txt","service":"openai-speech2txt","method":"transcribe","args":{"file":"data:audio/wav;base64,%s"}}' "$b64" > "$TMP.body"
curl -s -m 120 -H "$AUTH" -H "$JSON" --data-binary @"$TMP.body" "$API" > "$TMP.out"
if grep -q '"success":true' "$TMP.out"; then ok "16 kHz mono WAV accepted" "(silence -> empty text)"
else bad "16 kHz mono WAV accepted" "$(sed -n 's/.*"error":"\([^"]\{0,70\}\).*/\1/p' "$TMP.out" | head -1)"; fi

printf '\n  image-intent router: fires on requests, stays quiet otherwise\n'
# The system prompt is copied from classifyImageIntent in source/net.cpp and must
# be kept in step with it -- this section checks the behaviour of the wording the
# app actually ships. The confirmation clause is the delicate part: worded loosely
# the router fired on a bare "oui" with nothing proposed and drew a picture of the
# user's own words instead of answering them.
ROUTER_SYS="You are the image-intent router for a chat app. Read the whole conversation. If the user's LATEST message asks to create, generate, draw, make or render an image, picture, photo, logo, illustration or drawing, you MUST call generate_image with a vivid, self-contained English prompt describing exactly what to draw, resolving any references using the conversation. A bare confirmation such as 'yes', 'ok' or 'go ahead' counts as such a request ONLY when an assistant message visible in this conversation actually offered to create an image; if no such offer is visible, it is not a request. For ANY other message, do NOT call the tool; just reply with the single word CHAT."
ROUTER_TOOLS='[{"type":"function","function":{"name":"generate_image","description":"Generate an image from a text prompt.","parameters":{"type":"object","properties":{"prompt":{"type":"string","description":"A vivid, self-contained English description of the image to draw"}},"required":["prompt"]}}}]'
route() {   # route <label> <expect: IMAGE|CHAT> <messages json, leading comma>
    printf '{"interface":"puter-chat-completion","driver":"ai-chat","method":"complete","args":{"model":"gpt-5.4-nano","messages":[{"role":"system","content":"%s"}%s],"tools":%s,"tool_choice":"auto","max_tokens":320}}' \
        "$ROUTER_SYS" "$3" "$ROUTER_TOOLS" > "$TMP.body"
    curl -s -m 60 -H "$AUTH" -H "$JSON" --data-binary @"$TMP.body" "$API" > "$TMP.out"
    if grep -q '"tool_calls"' "$TMP.out"; then got=IMAGE; else got=CHAT; fi
    if [ "$got" = "$2" ]; then ok "$1" "($got)"; else bad "$1" "expected $2, got $got"; fi
}
route "explicit request, French"        IMAGE ',{"role":"user","content":"dessine-moi un dragon rouge"}'
route "explicit request, Spanish"       IMAGE ',{"role":"user","content":"dibuja un gato negro"}'
route "explicit request, Japanese"      IMAGE ',{"role":"user","content":"赤いドラゴンの絵を描いて"}'
route "confirmation after a real offer" IMAGE ',{"role":"user","content":"je voudrais un logo"},{"role":"assistant","content":"Je peux generer un logo : une manette bleue sur fond sombre. Je le cree ?"},{"role":"user","content":"oui"}'
route "bare oui, nothing offered"       CHAT  ',{"role":"user","content":"oui"}'
route "merged retries after failures"   CHAT  ',{"role":"user","content":"oui\nok\njavais dit quoi"}'
route "talking about images, not asking" CHAT ',{"role":"user","content":"explique-moi comment fonctionne la generation d images"}'

printf '\n  metering: the shape the Usage screen parses\n'
curl -s -m 40 -H "$AUTH" "$USAGE" > "$TMP.out"
grep -q '"monthUsageAllowance"' "$TMP.out" && ok "allowanceInfo.monthUsageAllowance present" \
    || bad "allowanceInfo.monthUsageAllowance present"
grep -q '"remaining"' "$TMP.out" && ok "allowanceInfo.remaining present" || bad "allowanceInfo.remaining present"
# ui.cpp prints these numbers as credits. If Puter ever changes the unit again,
# the screen silently lies -- so assert the unit itself.
if grep -q '"unit":"credits"' "$TMP.out"; then
    ok "unit is still \"credits\"" "$(sed -n 's/.*"remaining":\([0-9.]*\).*/remaining \1/p' "$TMP.out" | head -1)"
else
    bad "unit is still \"credits\"" "$(sed -n 's/.*"unit":"\([^"]*\)".*/got \1/p' "$TMP.out" | head -1)"
fi

printf '\n============================================================\n'
printf '  live: %d passed, %d failed\n' "$pass" "$fail"
printf '============================================================\n'
[ "$fail" -eq 0 ] || exit 1
