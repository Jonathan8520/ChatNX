#pragma once
#include <cstdio>
#include <string>
#include <vector>

// ============================================================================
//  LOW-LEVEL UTILITIES — time, ids, escaping, base64, file I/O.
// ============================================================================

std::string nowText();                                  // "YYYY-MM-DD HH:MM"
std::string newId();                                    // unique increasing id

std::string storageEscape(const std::string& value);   // .cnx format (tab-separated)
std::string storageUnescape(const std::string& value);
std::vector<std::string> splitTabs(const std::string& line);

std::string jsonEscape(const std::string& value);
std::string base64Encode(const std::string& data);
std::string base64Decode(const std::string& b64);   // ignores whitespace, stops at '='
std::string utf8Truncate(const std::string& s, size_t maxBytes);  // never splits a UTF-8 char
bool imageExtension(const std::string& path);

std::string readFile(const char* path);
std::string readLineFromFile(FILE* f);
bool copyFile(const std::string& src, const std::string& dst);

// True if `token` looks like a Puter auth token: a JWT starting with "eyJ" and
// long enough to be real. Single source of truth for the config/pairing checks.
bool isValidPuterToken(const std::string& token);

// The console's system language, as one of the app's language codes, for the
// first-launch default. The Switch exposes 18 system languages while the app
// ships 28, so anything unmapped -- and any failure -- returns "en".
std::string detectSystemLanguage();
