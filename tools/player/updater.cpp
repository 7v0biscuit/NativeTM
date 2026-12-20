#include "updater.h"

#include <SDL3/SDL.h>

#include <chrono>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

#ifndef NATIVETM_VERSION
#define NATIVETM_VERSION "dev"
#endif
#ifndef NATIVETM_PLATFORM
#define NATIVETM_PLATFORM "unknown"
#endif

namespace fs = std::filesystem;
namespace up = nativetm::launcher::update;

namespace nativetm::player {

namespace {

const char* kMarker = ".nativetm-updated";  // left by an update until the next start tidies up

const char* kReleases = "https://api.github.com/repos/7v0biscuit/NativeTM/releases?per_page=10";

#ifdef _WIN32
const char* kCurl = "curl.exe";
const char* kExe = "NativeTM.exe";
#else
const char* kCurl = "curl";
const char* kExe = "NativeTM";
#endif

std::vector<std::string> curl_args(const std::string& url) {
    // A generic name: GitHub wants one, and nothing about the player is sent.
    return {kCurl, "--silent", "--show-error", "--fail", "--location", "--retry", "2", "--user-agent",
            "NativeTM-updater", url};
}

SDL_Process* start(const std::vector<std::string>& args, bool capture) {
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    return SDL_CreateProcess(argv.data(), capture);
}

}  // namespace

const char* build_version() { return NATIVETM_VERSION; }
const char* build_platform() { return NATIVETM_PLATFORM; }

bool check_for_update(up::Release& found, std::string& err) {
    std::vector<int> parts;
    if (!up::parse_version(build_version(), parts)) return false;  // built from source
    std::vector<std::string> args = curl_args(kReleases);
    args.insert(args.begin() + 1, {"--max-time", "20", "--header", "Accept: application/vnd.github+json"});
    SDL_Process* p = start(args, true);
    if (!p) {
        err = "curl, which NativeTM uses to check for updates, could not start";
        return false;
    }
    size_t size = 0;
    int code = -1;
    void* data = SDL_ReadProcess(p, &size, &code);
    std::string text = data ? std::string(static_cast<const char*>(data), size) : std::string();
    SDL_free(data);
    SDL_DestroyProcess(p);
    if (code != 0) {
        err = "Could not reach GitHub to check for updates";
        return false;
    }
    return up::find_update(text, build_version(), build_platform(), found, err);
}

bool can_update_in_place(const fs::path& install_dir) {
    std::error_code ec;
    return fs::is_regular_file(install_dir / kExe, ec) && fs::is_directory(install_dir / "compiler", ec) &&
           fs::is_directory(install_dir / "games", ec);
}

bool install_update(const up::Release& release, const fs::path& work_dir, const fs::path& install_dir,
                    const std::function<void(const std::string&)>& status, std::string& err) {
    if (!can_update_in_place(install_dir)) {
        err = "This copy of NativeTM was built from source, so it can't update itself";
        return false;
    }
    std::error_code ec;
    fs::remove_all(work_dir, ec);
    fs::create_directories(work_dir, ec);
    const fs::path zip_path = work_dir / release.asset_name;

    // Download, reporting progress from the file's size as it grows.
    std::vector<std::string> args = curl_args(release.asset_url);
    args.insert(args.begin() + 1, {"--output", zip_path.string()});
    SDL_Process* p = start(args, false);
    if (!p) {
        err = "curl, which NativeTM uses to download updates, could not start";
        return false;
    }
    const long long total_mb = (release.size + (1 << 19)) >> 20;
    int code = -1;
    while (!SDL_WaitProcess(p, false, &code)) {
        const long long have = fs::exists(zip_path, ec) ? (long long)fs::file_size(zip_path, ec) : 0;
        if (total_mb > 0)
            status("Downloading NativeTM " + release.tag + " (" + std::to_string(have >> 20) + " of " +
                   std::to_string(total_mb) + " MB)");
        else
            status("Downloading NativeTM " + release.tag);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    SDL_DestroyProcess(p);
    if (code != 0) {
        err = "The download of " + release.tag + " did not finish";
        return false;
    }

    status("Checking the download");
    std::vector<uint8_t> zip;
    {
        std::ifstream f(zip_path, std::ios::binary);
        zip.assign(std::istreambuf_iterator<char>(f), {});
    }
    if (release.size > 0 && (long long)zip.size() != release.size) {
        err = "The download of " + release.tag + " came out the wrong size";
        return false;
    }
    if (!release.sha256.empty() && up::sha256_hex(zip.data(), zip.size()) != release.sha256) {
        err = "The download of " + release.tag + " doesn't match GitHub's checksum";
        return false;
    }

    status("Unpacking NativeTM " + release.tag);
    const fs::path unpacked = work_dir / "unpacked";
    if (!up::unzip(zip, unpacked, err)) return false;
    zip.clear();
    zip.shrink_to_fit();
    fs::path root;
    if (!up::package_root(unpacked, root) || !fs::is_regular_file(root / kExe, ec)) {
        err = "The download of " + release.tag + " isn't a NativeTM package";
        return false;
    }

    status("Installing NativeTM " + release.tag);
    std::ofstream(install_dir / kMarker) << release.tag << "\n";
    if (!up::install_files(root, install_dir, err)) return false;
    fs::remove_all(work_dir, ec);
    return true;
}

bool start_new_copy(const fs::path& install_dir, std::string& err) {
    SDL_Process* p = start({(install_dir / kExe).string()}, false);
    if (!p) {
        err = std::string("Could not start the new NativeTM: ") + SDL_GetError();
        return false;
    }
    SDL_DestroyProcess(p);  // leaves it running
    return true;
}

void tidy_after_update(const fs::path& install_dir, const fs::path& work_dir) {
    std::error_code ec;
    if (fs::exists(install_dir / kMarker, ec)) {
        // Kept until every replaced file is gone, so a file still in use is
        // tried again next time.
        if (up::remove_leftovers(install_dir)) fs::remove(install_dir / kMarker, ec);
    }
    fs::remove_all(work_dir, ec);
}

}  // namespace nativetm::player
