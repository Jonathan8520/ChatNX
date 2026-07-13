#pragma once
#include "types.h"
#include <string>

// System keyboards (swkbd), with labels localized from cfg.
bool openKeyboard(const Config& cfg, std::string& output);       // message input
bool openTokenKeyboard(const Config& cfg, std::string& output);  // token input (masked)
bool openTitleKeyboard(const Config& cfg, const std::string& initial, std::string& output);
bool openModelKeyboard(const Config& cfg, const std::string& initial, std::string& output);  // model ID input
bool openDriverKeyboard(const Config& cfg, const std::string& initial, std::string& output); // image driver ID input
