// The auto updater's network and file work: asks GitHub for the newest
// release, downloads it with curl (built into Windows 10 and later, macOS and
// most Linux systems), checks it, unpacks it over this copy of NativeTM and
// starts the new one. The parts that need no network are in
// src/launcher/update.h.
#pragma once
#include <filesystem>
#include <functional>
#include <string>

#include "update.h"

namespace nativetm::player {

// This build's version ("v0.2", or "dev" when built from source) and the
// name of its download ("windows-x64", "linux-x64", "macos-arm64").
const char* build_version();
const char* build_platform();

// Asks GitHub whether a newer release is out. True with `found` set when
// there is one; false with err empty when this copy is up to date.
bool check_for_update(launcher::update::Release& found, std::string& err);

// Downloads, checks and unpacks `release` in work_dir, then swaps its files
// into install_dir. status gets lines such as "Downloading (12 of 84 MB)".
bool install_update(const launcher::update::Release& release, const std::filesystem::path& work_dir,
                    const std::filesystem::path& install_dir,
                    const std::function<void(const std::string&)>& status, std::string& err);

// Whether install_dir is an unpacked release that can update itself (not a
// build from source).
bool can_update_in_place(const std::filesystem::path& install_dir);

// Starts the copy of NativeTM in install_dir, without waiting for it.
bool start_new_copy(const std::filesystem::path& install_dir, std::string& err);

// Tidies up after an update: the replaced files and the download.
void tidy_after_update(const std::filesystem::path& install_dir, const std::filesystem::path& work_dir);

}  // namespace nativetm::player
