#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Fast {

// Redrawn versions of the game's pictures, made on the player's own computer from their own copy of the game
// (scripts/hd in the project) and kept in one local file. A picture is recognised by its content once decoded to RGBA,
// so palettes, menus and pictures changed by the game all work; without the file the original pictures are used.
//
// File, little endian: "OMHD0001", u32 count, u32 reserved, count entries sorted by hash
// { u64 hash; u16 srcW, srcH, w, h; u64 offset; u32 bytes; u32 channels }, then one zlib stream per picture
// (channels: low byte 3 for RGB, opaque, or 4 for RGBA; second byte what a character's picture is made of, third byte
// the way its strands run: scripts/hd/hd_materials.py).
struct HdPicture {
    uint32_t width = 0;
    uint32_t height = 0;
    uint16_t material = 0; // low byte: skin, cloth, hair...; high byte: direction of the strands
    std::vector<uint8_t> rgba;
};

uint64_t HdHash(const uint8_t* rgba, uint32_t width, uint32_t height);

// Opens the file (nullptr or a missing file: none). Returns the number of pictures in it.
size_t HdOpen(const char* path);
bool HdReady();
bool HdContains(uint64_t hash);
bool HdLoad(uint64_t hash, HdPicture& out);

// Development aid: pictures the game shows that are not in the file are added to this one, for the next run of the
// generator (nullptr: off). Records: u32 width, u32 height, u32 wrap, u32 nameLength, name, RGBA.
void HdCollect(const char* path);
bool HdCollecting();
void HdMissing(uint64_t hash, const uint8_t* rgba, uint32_t width, uint32_t height, uint32_t wrap,
               const std::string& name);

} // namespace Fast
