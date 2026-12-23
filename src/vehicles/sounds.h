// The sounds a vehicle keeps for itself: its engine, its special, its driver.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace nativetm::vehicles {

struct Sound {
    int rate = 22050;
    bool loops = false;  // an engine or another sound held while something lasts
    std::vector<int16_t> samples;
    double seconds() const { return rate > 0 ? double(samples.size()) / rate : 0; }
};

// The console's sample blocks, from `at` until one says it is the last.
Sound read_samples(const std::vector<uint8_t>& data, size_t at, size_t end);
// A VAB bank starting at `at`: Twisted Metal III's and 4's.
bool read_vab(const std::vector<uint8_t>& file, size_t at, std::vector<Sound>& out);
// Small Brawl's bank: SNDVH/*.VH describes the sounds in SNDVB/*.VB.
bool read_vh(const std::vector<uint8_t>& head, const std::vector<uint8_t>& body, std::vector<Sound>& out);
// A plain WAV file.
std::vector<uint8_t> wav_file(const Sound& s);

}  // namespace nativetm::vehicles
