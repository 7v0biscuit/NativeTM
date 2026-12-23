// Profile pictures. The file a player chose is kept as it is, byte for byte;
// this only checks it and turns it into frames to draw.
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace nativetm {

// The most pixels a picture's file may have (a 50-megapixel photo).
constexpr long long kPictureMostPixels = 50LL * 1000 * 1000;
constexpr int kPictureMostSide = 12000;

struct PictureInfo {
    std::string kind;  // png, jpg or gif
    int w = 0, h = 0;
};
// Reads what kind of picture this is and its size from its first bytes,
// without decoding it. False, saying why, for anything else.
bool picture_info(const uint8_t* data, size_t size, PictureInfo& out, std::string& err);

struct Picture {
    int side = 0;  // frames are square: the middle of the picture
    struct Frame {
        int ms = 0;  // how long it shows
        std::vector<uint8_t> rgba;
    };
    std::vector<Frame> frames;  // one for a still picture
    int total_ms() const;
    // The frame to draw this many milliseconds in, going round.
    const Frame& at(long long ms) const;
};
// Decodes a picture for drawing up to `largest` pixels a side. Long animations
// get smaller frames, so together they never take more than `most_bytes`.
bool decode_picture(const uint8_t* data, size_t size, int largest, size_t most_bytes, Picture& out, std::string& err);

// The decoded frames, kept in a file so each picture is decoded once, in a
// process of its own.
bool save_frames(const std::filesystem::path& path, const Picture& p);
bool load_frames(const std::filesystem::path& path, Picture& p);

}  // namespace nativetm
