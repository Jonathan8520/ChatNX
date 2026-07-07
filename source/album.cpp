#include "album.h"
#include "constants.h"
#include "util.h"

#include <switch.h>

#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <vector>

static unsigned long long albumDateKey(const CapsAlbumFileDateTime& d) {
    return (((((((unsigned long long)d.year * 13 + d.month) * 32 + d.day) * 24 + d.hour)
        * 60 + d.minute) * 60 + d.second) * 256 + d.id);
}

static void findLatestImageRec(const std::string& directory, int depth,
                               std::string& bestPath, time_t& bestTime) {
    if (depth > 6) return;
    DIR* dir = opendir(directory.c_str());
    if (!dir) return;
    dirent* entry;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        std::string path = directory + "/" + entry->d_name;
        struct stat st{};
        if (stat(path.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) findLatestImageRec(path, depth + 1, bestPath, bestTime);
        else if (imageExtension(path) && st.st_mtime >= bestTime) { bestTime = st.st_mtime; bestPath = path; }
    }
    closedir(dir);
}

static std::string loadLatestImageFromAlbumService() {
    Result rc = capsaInitialize();
    if (R_FAILED(rc)) { printf("[ALBUM] capsaInitialize: 0x%08x\n", rc); return {}; }
    CapsAlbumEntry best{};
    bool found = false;
    unsigned long long bestKey = 0;
    for (CapsAlbumStorage storage : {CapsAlbumStorage_Sd, CapsAlbumStorage_Nand}) {
        u64 count = 0;
        rc = capsaGetAlbumFileCount(storage, &count);
        if (R_FAILED(rc) || count == 0 || count > 20000) continue;
        std::vector<CapsAlbumEntry> entries((size_t)count);
        u64 written = 0;
        rc = capsaGetAlbumFileList(storage, &written, entries.data(), count);
        if (R_FAILED(rc)) continue;
        for (u64 i = 0; i < written; ++i) {
            u8 type = entries[i].file_id.content;
            if (type != CapsAlbumFileContents_ScreenShot && type != CapsAlbumFileContents_ExtraScreenShot) continue;
            unsigned long long key = albumDateKey(entries[i].file_id.datetime);
            if (!found || key > bestKey) { best = entries[i]; bestKey = key; found = true; }
        }
    }
    std::string result;
    if (found && best.size > 0 && best.size <= 16 * 1024 * 1024) {
        std::vector<unsigned char> bytes((size_t)best.size);
        u64 actual = 0;
        rc = capsaLoadAlbumFile(&best.file_id, &actual, bytes.data(), bytes.size());
        if (R_SUCCEEDED(rc) && actual > 0) {
            result = std::string(CONFIG_DIR) + "/latest_capture.jpg";
            FILE* f = fopen(result.c_str(), "wb");
            if (!f || fwrite(bytes.data(), 1, (size_t)actual, f) != actual) result.clear();
            if (f) fclose(f);
        }
    }
    capsaExit();
    return result;
}

std::string findLatestAlbumImage() {
    std::string serviceImage = loadLatestImageFromAlbumService();
    if (!serviceImage.empty()) return serviceImage;
    std::string path;
    time_t latest = 0;
    findLatestImageRec("sdmc:/Nintendo/Album", 0, path, latest);
    return path;
}
