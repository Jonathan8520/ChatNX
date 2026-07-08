#pragma once
#include <string>
#include <vector>
#include "types.h"

// Copies the most recent screenshot from the Nintendo album into the config
// folder and returns its path (empty if none was found).
std::string findLatestAlbumImage();

std::vector<AppScreenshot> getAlbumImagesList();
std::string loadAlbumImage(const AppScreenshot& entry);
