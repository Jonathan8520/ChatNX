#include "keyboard.h"
#include "i18n.h"

#include <switch.h>

#include <vector>

bool openKeyboard(const Config& cfg, std::string& output) {
    SwkbdConfig keyboard;
    Result rc = swkbdCreate(&keyboard, 0);
    if (R_FAILED(rc)) return false;
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, uiTextKbd(cfg, "kbd_msg_header"));
    swkbdConfigSetGuideText(&keyboard, uiTextKbd(cfg, "kbd_msg_guide"));
    swkbdConfigSetOkButtonText(&keyboard, uiTextKbd(cfg, "kbd_msg_ok"));
    swkbdConfigSetStringLenMax(&keyboard, 1800);
    std::vector<char> buffer(2048, 0);
    rc = swkbdShow(&keyboard, buffer.data(), buffer.size());
    swkbdClose(&keyboard);
    if (R_FAILED(rc) || buffer[0] == '\0') return false;
    output.assign(buffer.data());
    return true;
}

bool openTokenKeyboard(const Config& cfg, std::string& output) {
    SwkbdConfig keyboard;
    Result rc = swkbdCreate(&keyboard, 0);
    if (R_FAILED(rc)) return false;
    swkbdConfigMakePresetPassword(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, uiTextKbd(cfg, "kbd_token_header"));
    swkbdConfigSetGuideText(&keyboard, uiTextKbd(cfg, "kbd_token_guide"));
    swkbdConfigSetOkButtonText(&keyboard, uiTextKbd(cfg, "kbd_token_ok"));
    swkbdConfigSetStringLenMax(&keyboard, 1024);
    std::vector<char> buffer(1100, 0);
    rc = swkbdShow(&keyboard, buffer.data(), buffer.size());
    swkbdClose(&keyboard);
    if (R_FAILED(rc) || buffer[0] == '\0') return false;
    output.assign(buffer.data());
    return true;
}

bool openTitleKeyboard(const Config& cfg, const std::string& initial, std::string& output) {
    SwkbdConfig keyboard;
    Result rc = swkbdCreate(&keyboard, 0);
    if (R_FAILED(rc)) return false;
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, uiTextKbd(cfg, "kbd_title_header"));
    swkbdConfigSetGuideText(&keyboard, uiTextKbd(cfg, "kbd_title_guide"));
    swkbdConfigSetOkButtonText(&keyboard, uiTextKbd(cfg, "kbd_title_ok"));
    swkbdConfigSetStringLenMax(&keyboard, 80);
    swkbdConfigSetInitialText(&keyboard, initial.c_str());
    std::vector<char> buffer(128, 0);
    rc = swkbdShow(&keyboard, buffer.data(), buffer.size());
    swkbdClose(&keyboard);
    if (R_FAILED(rc) || buffer[0] == '\0') return false;
    output.assign(buffer.data());
    return true;
}

// Free-form model ID entry for the "custom model" row on the Models screen.
// Reuses the localized "choose_model" header so no new i18n keys are needed;
// `initial` prefills the field with the current model so it can be edited.
bool openModelKeyboard(const Config& cfg, const std::string& initial, std::string& output) {
    SwkbdConfig keyboard;
    Result rc = swkbdCreate(&keyboard, 0);
    if (R_FAILED(rc)) return false;
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, uiTextKbd(cfg, "choose_model"));
    swkbdConfigSetOkButtonText(&keyboard, uiTextKbd(cfg, "kbd_title_ok"));
    swkbdConfigSetStringLenMax(&keyboard, 80);
    swkbdConfigSetInitialText(&keyboard, initial.c_str());
    std::vector<char> buffer(128, 0);
    rc = swkbdShow(&keyboard, buffer.data(), buffer.size());
    swkbdClose(&keyboard);
    if (R_FAILED(rc) || buffer[0] == '\0') return false;
    output.assign(buffer.data());
    return true;
}

// Free-form image-driver ID entry for the "custom driver" row on the Image Engine
// screen. Same as openModelKeyboard but with the image-model header.
bool openDriverKeyboard(const Config& cfg, const std::string& initial, std::string& output) {
    SwkbdConfig keyboard;
    Result rc = swkbdCreate(&keyboard, 0);
    if (R_FAILED(rc)) return false;
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, uiTextKbd(cfg, "model_image"));
    swkbdConfigSetOkButtonText(&keyboard, uiTextKbd(cfg, "kbd_title_ok"));
    swkbdConfigSetStringLenMax(&keyboard, 80);
    swkbdConfigSetInitialText(&keyboard, initial.c_str());
    std::vector<char> buffer(128, 0);
    rc = swkbdShow(&keyboard, buffer.data(), buffer.size());
    swkbdClose(&keyboard);
    if (R_FAILED(rc) || buffer[0] == '\0') return false;
    output.assign(buffer.data());
    return true;
}
