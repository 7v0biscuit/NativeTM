// The auto updater's pieces that need no network or window: comparing
// versions, picking the newest release from GitHub's release list, checking a
// download's SHA-256, unpacking the release zip and swapping in its files.
// The launcher app does the downloading and restarting.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace nativetm::launcher::update {

// "v0.2" or "0.1.5" -> {0, 2} or {0, 1, 5}. False for anything else ("dev").
bool parse_version(const std::string& tag, std::vector<int>& parts);
// -1, 0 or 1. Missing parts count as 0, so v0.2 == v0.2.0.
int compare_versions(const std::string& a, const std::string& b);

struct Release {
    std::string tag, name;
    std::string asset_name, asset_url;
    long long size = 0;
    std::string sha256;  // lowercase hex, empty when GitHub gave none
};

// Reads GitHub's release list (newest first) and finds the newest published
// release that is newer than `current` and has a download for `platform`
// ("windows-x64", "linux-x64", "macos-arm64"). False when there is none; err
// is set only when the list itself could not be read.
bool find_update(const std::string& releases_json, const std::string& current, const std::string& platform,
                 Release& out, std::string& err);

std::string sha256_hex(const uint8_t* data, size_t size);

// Unpacks a zip into dir, checking each file's CRC. Refuses entries that
// would land outside dir.
bool unzip(const std::vector<uint8_t>& zip, const std::filesystem::path& dir, std::string& err);

// The single folder a release zip unpacks to (NativeTM-<version>-<system>).
bool package_root(const std::filesystem::path& unzipped, std::filesystem::path& root);

// Copies every file under from into to. A file being replaced is first
// renamed to <name>.old, which works even for the running program on
// Windows; remove_leftovers deletes those on the next start, and says
// whether it got them all (the old program may still be closing).
bool install_files(const std::filesystem::path& from, const std::filesystem::path& to, std::string& err);
bool remove_leftovers(const std::filesystem::path& dir);

}  // namespace nativetm::launcher::update
