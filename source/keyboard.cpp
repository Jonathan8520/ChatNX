#include "keyboard.h"
#include "i18n.h"

#include <switch.h>

#include <vector>

// ============================================================================
//  SYSTEM KEYBOARDS (swkbd)
//
//  Two things here are easy to get wrong, and both were:
//
//  1. Layout. swkbdConfigMakePresetDefault() and ...Password() both call
//     swkbdConfigSetType() with SwkbdType_QWERTY, documented as "QWERTY (and
//     variants) keyboard only" -- so the presets LOCK input to Latin layouts.
//     The app ships 28 languages, and a user set to Japanese or Russian was
//     offered nothing but AZERTY/QWERTY. Free-text fields therefore ask for
//     SwkbdType_All ("All language keyboards") after applying the preset, since
//     the preset would otherwise overwrite it. swkbd has no API to preselect a
//     layout from cfg.language -- SwkbdType is the only lever -- so the user
//     picks from the keyboard's own language switcher.
//
//  2. Buffer size. stringLenMax counts characters; the buffer holds UTF-8. One
//     Latin character is one byte, but a CJK one is three and an emoji four, so
//     a buffer sized for Latin silently truncates anything else. Buffers are
//     sized at 4 bytes per character plus the terminator.
//
//  Fields whose value is ASCII by construction -- the Puter token, a model ID, a
//  driver ID -- deliberately keep the QWERTY-only preset: offering a CJK
//  keyboard to type "claude-sonnet-5" would help nobody.
// ============================================================================

namespace {

enum class Preset { Text, Password };

// One place where a keyboard is configured and shown, so a new caller cannot
// quietly reintroduce either problem above.
bool runKeyboard(Preset preset, SwkbdType type, const char* header, const char* guide,
                 const char* okText, size_t maxChars, const char* initial,
                 std::string& output) {
    SwkbdConfig keyboard;
    if (R_FAILED(swkbdCreate(&keyboard, 0))) return false;

    if (preset == Preset::Password) swkbdConfigMakePresetPassword(&keyboard);
    else                            swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetType(&keyboard, type);   // after the preset: it sets the type too

    swkbdConfigSetHeaderText(&keyboard, header);
    if (guide) swkbdConfigSetGuideText(&keyboard, guide);
    swkbdConfigSetOkButtonText(&keyboard, okText);
    swkbdConfigSetStringLenMax(&keyboard, (u32)maxChars);
    if (initial) swkbdConfigSetInitialText(&keyboard, initial);

    std::vector<char> buffer(maxChars * 4 + 1, 0);   // 4 bytes per character, worst case
    Result rc = swkbdShow(&keyboard, buffer.data(), buffer.size());
    swkbdClose(&keyboard);
    if (R_FAILED(rc) || buffer[0] == '\0') return false;
    output.assign(buffer.data());
    return true;
}

}  // namespace

bool openKeyboard(const Config& cfg, std::string& output) {
    return runKeyboard(Preset::Text, SwkbdType_All,
                       uiTextKbd(cfg, "kbd_msg_header"), uiTextKbd(cfg, "kbd_msg_guide"),
                       uiTextKbd(cfg, "kbd_msg_ok"), 1800, nullptr, output);
}

bool openTokenKeyboard(const Config& cfg, std::string& output) {
    // A Puter token is a base64url JWT: ASCII only, so QWERTY is the right board.
    return runKeyboard(Preset::Password, SwkbdType_QWERTY,
                       uiTextKbd(cfg, "kbd_token_header"), uiTextKbd(cfg, "kbd_token_guide"),
                       uiTextKbd(cfg, "kbd_token_ok"), 1024, nullptr, output);
}

bool openTitleKeyboard(const Config& cfg, const std::string& initial, std::string& output) {
    // A conversation title is the user's own words: any script must be typeable.
    return runKeyboard(Preset::Text, SwkbdType_All,
                       uiTextKbd(cfg, "kbd_title_header"), uiTextKbd(cfg, "kbd_title_guide"),
                       uiTextKbd(cfg, "kbd_title_ok"), 80, initial.c_str(), output);
}

// Free-form model ID entry for the "custom model" row on the Models screen.
// Reuses the localized "choose_model" header so no new i18n keys are needed;
// `initial` prefills the field with the current model so it can be edited.
bool openModelKeyboard(const Config& cfg, const std::string& initial, std::string& output) {
    return runKeyboard(Preset::Text, SwkbdType_QWERTY,
                       uiTextKbd(cfg, "choose_model"), nullptr,
                       uiTextKbd(cfg, "kbd_title_ok"), 80, initial.c_str(), output);
}

// Free-form image-driver ID entry for the "custom driver" row on the Image Engine
// screen. Same as openModelKeyboard but with the image-model header.
bool openDriverKeyboard(const Config& cfg, const std::string& initial, std::string& output) {
    return runKeyboard(Preset::Text, SwkbdType_QWERTY,
                       uiTextKbd(cfg, "model_image"), nullptr,
                       uiTextKbd(cfg, "kbd_title_ok"), 80, initial.c_str(), output);
}
