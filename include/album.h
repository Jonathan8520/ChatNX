#pragma once
#include <string>

// Copies the most recent screenshot from the Nintendo album into the config
// folder and returns its path (empty if none was found).
std::string findLatestAlbumImage();
