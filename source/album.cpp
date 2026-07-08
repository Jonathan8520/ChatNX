#include "album.h"
#include "constants.h"
#include "util.h"

#include <switch.h>
#include <SDL2/SDL.h>

#include <algorithm>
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

struct FallbackImg {
    std::string path;
    time_t mtime;
};

static void getFallbackImagesRec(const std::string& directory, int depth,
                                 std::vector<FallbackImg>& list) {
    if (depth > 6 || list.size() > 500) return;
    DIR* dir = opendir(directory.c_str());
    if (!dir) return;
    dirent* entry;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        std::string path = directory + "/" + entry->d_name;
        struct stat st{};
        if (stat(path.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            getFallbackImagesRec(path, depth + 1, list);
        } else if (imageExtension(path)) {
            list.push_back({path, st.st_mtime});
        }
    }
    closedir(dir);
}

std::vector<AppScreenshot> getAlbumImagesList() {
    std::vector<AppScreenshot> out;
    Result rc = capsaInitialize();
    if (R_SUCCEEDED(rc)) {
        std::vector<CapsAlbumEntry> allEntries;
        for (CapsAlbumStorage storage : {CapsAlbumStorage_Sd, CapsAlbumStorage_Nand}) {
            u64 count = 0;
            rc = capsaGetAlbumFileCount(storage, &count);
            if (R_FAILED(rc) || count == 0 || count > 20000) continue;
            std::vector<CapsAlbumEntry> entries((size_t)count);
            u64 written = 0;
            rc = capsaGetAlbumFileList(storage, &written, entries.data(), count);
            if (R_SUCCEEDED(rc)) {
                for (u64 i = 0; i < written; ++i) {
                    u8 type = entries[i].file_id.content;
                    if (type != CapsAlbumFileContents_ScreenShot && type != CapsAlbumFileContents_ExtraScreenShot) continue;
                    allEntries.push_back(entries[i]);
                }
            }
        }
        std::sort(allEntries.begin(), allEntries.end(), [](const CapsAlbumEntry& a, const CapsAlbumEntry& b) {
            return albumDateKey(a.file_id.datetime) > albumDateKey(b.file_id.datetime);
        });
        size_t limit = std::min((size_t)50, allEntries.size());
        for (size_t i = 0; i < limit; ++i) {
            const auto& e = allEntries[i];
            char label[64];
            snprintf(label, sizeof(label), "%04d-%02d-%02d %02d:%02d:%02d",
                     e.file_id.datetime.year, e.file_id.datetime.month, e.file_id.datetime.day,
                     e.file_id.datetime.hour, e.file_id.datetime.minute, e.file_id.datetime.second);
            out.push_back({"", label, true, e});
        }
        capsaExit();
    }
    if (out.empty()) {
        std::vector<FallbackImg> fallbackList;
        getFallbackImagesRec("sdmc:/Nintendo/Album", 0, fallbackList);
        std::sort(fallbackList.begin(), fallbackList.end(), [](const FallbackImg& a, const FallbackImg& b) {
            return a.mtime > b.mtime;
        });
        size_t limit = std::min((size_t)50, fallbackList.size());
        for (size_t i = 0; i < limit; ++i) {
            const auto& f = fallbackList[i];
            struct tm tm{};
            localtime_r(&f.mtime, &tm);
            char label[64];
            strftime(label, sizeof(label), "%Y-%m-%d %H:%M:%S", &tm);
            out.push_back({f.path, label, false, {}});
        }
    }
    return out;
}

std::string loadAlbumImage(const AppScreenshot& entry) {
    std::string uniqueName = std::string(CONFIG_DIR) + "/images/img_" + std::to_string(time(nullptr)) + "_" + std::to_string(SDL_GetTicks()) + ".jpg";
    
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    mkdir((std::string(CONFIG_DIR) + "/images").c_str(), 0777);
    
    if (entry.isService) {
        Result rc = capsaInitialize();
        if (R_FAILED(rc)) return {};
        std::string result;
        if (entry.serviceEntry.size > 0 && entry.serviceEntry.size <= 16 * 1024 * 1024) {
            std::vector<unsigned char> bytes((size_t)entry.serviceEntry.size);
            u64 actual = 0;
            rc = capsaLoadAlbumFile(&entry.serviceEntry.file_id, &actual, bytes.data(), bytes.size());
            if (R_SUCCEEDED(rc) && actual > 0) {
                FILE* f = fopen(uniqueName.c_str(), "wb");
                if (f) {
                    if (fwrite(bytes.data(), 1, (size_t)actual, f) == actual) {
                        result = uniqueName;
                    }
                    fclose(f);
                }
            }
        }
        capsaExit();
        return result;
    } else {
        if (copyFile(entry.path, uniqueName)) {
            return uniqueName;
        }
    }
    return {};
}
