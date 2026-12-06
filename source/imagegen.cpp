#include "imagegen.h"
#include "constants.h"
#include "util.h"
#include <cstdint>

std::string pollinationsUrl(const std::string& prompt, unsigned seed) {
    return std::string(POLLINATIONS_IMAGE_URL) + percentEncode(utf8Truncate(prompt, 500))
         + "?width=768&height=768&seed=" + std::to_string(seed);
}

std::string extensionForImageBytes(const std::string& bytes) {
    if (bytes.size() >= 3 && (unsigned char)bytes[0] == 0xFF && (unsigned char)bytes[1] == 0xD8
            && (unsigned char)bytes[2] == 0xFF)
        return ".jpg";
    if (bytes.size() >= 4 && (unsigned char)bytes[0] == 0x89 && bytes[1] == 'P' && bytes[2] == 'N'
            && bytes[3] == 'G')
        return ".png";
    return {};
}

int secondsUntil(Uint32 now, Uint32 readyAt) {
    int32_t left = (int32_t)(readyAt - now);
    if (left <= 0) return 0;
    return (int)((left + 999) / 1000);
}
