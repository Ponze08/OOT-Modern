#include "fast/hd_textures.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_set>

#include <spdlog/spdlog.h>
#include <stb_image.h>

namespace Fast {

namespace {

constexpr char kMagic[8] = { 'O', 'M', 'H', 'D', '0', '0', '0', '1' };
constexpr uint64_t kPrime = 0x9E3779B97F4A7C15ull;
constexpr uint32_t kMaxSide = 4096;
constexpr uintmax_t kCollectLimit = 256ull * 1024 * 1024;

#pragma pack(push, 1)
struct Entry {
    uint64_t hash;
    uint16_t srcWidth, srcHeight, width, height;
    uint64_t offset;
    uint32_t bytes;
    uint32_t channels;
};
#pragma pack(pop)
static_assert(sizeof(Entry) == 32);

std::mutex sMutex;
std::ifstream sFile;
std::vector<Entry> sEntries;
std::string sCollectPath;
std::unordered_set<uint64_t> sCollected;

std::filesystem::path Utf8Path(const std::string& path) {
    return std::filesystem::path(std::u8string(path.begin(), path.end()));
}

const Entry* Find(uint64_t hash) {
    auto it = std::lower_bound(sEntries.begin(), sEntries.end(), hash,
                               [](const Entry& e, uint64_t h) { return e.hash < h; });
    return it != sEntries.end() && it->hash == hash ? &*it : nullptr;
}

} // namespace

uint64_t HdHash(const uint8_t* rgba, uint32_t width, uint32_t height) {
    uint64_t h = ((uint64_t)width << 32) | height;
    const size_t count = (size_t)width * height;
    for (size_t i = 0; i < count; i++) {
        uint32_t px;
        memcpy(&px, rgba + i * 4, 4);
        h = h * kPrime + px;
    }
    h ^= h >> 32;
    h *= kPrime;
    h ^= h >> 29;
    return h;
}

size_t HdOpen(const char* path) {
    std::lock_guard lock(sMutex);
    sFile.close();
    sFile.clear();
    sEntries.clear();
    if (path == nullptr || path[0] == '\0') {
        return 0;
    }
    sFile.open(Utf8Path(path), std::ios::binary);
    if (!sFile) {
        return 0;
    }
    char magic[8] = {};
    uint32_t head[2] = {};
    sFile.read(magic, sizeof(magic));
    sFile.read(reinterpret_cast<char*>(head), sizeof(head));
    if (!sFile || memcmp(magic, kMagic, sizeof(kMagic)) != 0 || head[0] > 1000000) {
        SPDLOG_ERROR("HD pictures: {} is not a valid file", path);
        sFile.close();
        return 0;
    }
    sEntries.resize(head[0]);
    sFile.read(reinterpret_cast<char*>(sEntries.data()), (std::streamsize)(sEntries.size() * sizeof(Entry)));
    if (!sFile || !std::is_sorted(sEntries.begin(), sEntries.end(),
                                  [](const Entry& a, const Entry& b) { return a.hash < b.hash; })) {
        SPDLOG_ERROR("HD pictures: {} is damaged", path);
        sEntries.clear();
        sFile.close();
        return 0;
    }
    SPDLOG_INFO("HD pictures: {} in {}", sEntries.size(), path);
    return sEntries.size();
}

bool HdReady() {
    return !sEntries.empty();
}

bool HdContains(uint64_t hash) {
    std::lock_guard lock(sMutex);
    return Find(hash) != nullptr;
}

bool HdLoad(uint64_t hash, HdPicture& out) {
    std::lock_guard lock(sMutex);
    const Entry* e = Find(hash);
    const uint32_t channels = e != nullptr ? e->channels & 0xFF : 0;
    if (e == nullptr || e->width == 0 || e->height == 0 || e->width > kMaxSide || e->height > kMaxSide ||
        (channels != 3 && channels != 4) || e->bytes > (uint32_t)INT32_MAX) {
        return false;
    }
    std::vector<char> packed(e->bytes);
    sFile.clear();
    sFile.seekg((std::streamoff)e->offset);
    sFile.read(packed.data(), (std::streamsize)packed.size());
    if (!sFile) {
        SPDLOG_ERROR("HD pictures: read error");
        return false;
    }
    const size_t pixels = (size_t)e->width * e->height;
    out.width = e->width;
    out.height = e->height;
    out.material = (uint16_t)(e->channels >> 8);
    out.rgba.resize(pixels * 4);
    if (channels == 4) {
        const int size = stbi_zlib_decode_buffer(reinterpret_cast<char*>(out.rgba.data()), (int)out.rgba.size(),
                                                 packed.data(), (int)packed.size());
        return size == (int)out.rgba.size();
    }
    std::vector<uint8_t> rgb(pixels * 3);
    if (stbi_zlib_decode_buffer(reinterpret_cast<char*>(rgb.data()), (int)rgb.size(), packed.data(),
                                (int)packed.size()) != (int)rgb.size()) {
        return false;
    }
    for (size_t i = 0; i < pixels; i++) {
        out.rgba[i * 4 + 0] = rgb[i * 3 + 0];
        out.rgba[i * 4 + 1] = rgb[i * 3 + 1];
        out.rgba[i * 4 + 2] = rgb[i * 3 + 2];
        out.rgba[i * 4 + 3] = 255;
    }
    return true;
}

void HdCollect(const char* path) {
    std::lock_guard lock(sMutex);
    sCollectPath = path != nullptr ? path : "";
    sCollected.clear();
}

bool HdCollecting() {
    return !sCollectPath.empty();
}

void HdMissing(uint64_t hash, const uint8_t* rgba, uint32_t width, uint32_t height, uint32_t wrap,
               const std::string& name) {
    std::lock_guard lock(sMutex);
    if (sCollectPath.empty() || !sCollected.insert(hash).second) {
        return;
    }
    const auto path = Utf8Path(sCollectPath);
    std::error_code error;
    const uintmax_t size = std::filesystem::file_size(path, error);
    if (!error && size > kCollectLimit) {
        return;
    }
    std::ofstream file(path, std::ios::binary | std::ios::app);
    const uint32_t head[4] = { width, height, wrap, (uint32_t)name.size() };
    file.write(reinterpret_cast<const char*>(head), sizeof(head));
    file.write(name.data(), (std::streamsize)name.size());
    file.write(reinterpret_cast<const char*>(rgba), (std::streamsize)width * height * 4);
}

} // namespace Fast
