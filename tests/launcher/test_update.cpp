// The auto updater's pieces that need no network: versions, GitHub's release
// list, SHA-256, unpacking a release zip and swapping in the new files.
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../testing.h"
#include "update.h"

namespace fs = std::filesystem;
using namespace nativetm::launcher::update;

#include "update_fixture.inc"

namespace {

std::vector<uint8_t> fixture() { return std::vector<uint8_t>(kFixtureZip, kFixtureZip + sizeof kFixtureZip); }

std::string read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

void write_file(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

fs::path fresh_dir(const char* name) {
    fs::path d = fs::temp_directory_path() / "nativetm_update_test" / name;
    fs::remove_all(d);
    fs::create_directories(d);
    return d;
}

const char* kReleases = R"([
  {"tag_name": "v0.3", "name": "Pre-release v0.3", "draft": true, "prerelease": true,
   "assets": [{"name": "NativeTM-v0.3-linux-x64.zip", "size": 1,
               "browser_download_url": "https://example.invalid/draft.zip"}]},
  {"tag_name": "v0.2", "name": "Pre-release v0.2", "draft": false, "prerelease": true,
   "body": "Notes with \"quotes\", a \\ backslash and \u00e9.",
   "assets": [
     {"name": "NativeTM-v0.2-windows-x64.zip", "size": 87000000,
      "digest": "sha256:aaaa", "browser_download_url": "https://example.invalid/win.zip"},
     {"name": "NativeTM-v0.2-linux-x64.zip", "size": 88000000,
      "digest": "sha256:97e2a5b8e4b42aa2269f807385cc280302c97c43c9694e358f0b40bb076e995d",
      "browser_download_url": "https://example.invalid/linux.zip"}]},
  {"tag_name": "v0.1.5", "name": "Pre-release v0.1.5", "draft": false, "prerelease": true, "assets": []}
])";

}  // namespace

TEST(versions_compare_part_by_part) {
    CHECK_EQ(compare_versions("v0.2", "v0.1.5"), 1);
    CHECK_EQ(compare_versions("v0.1.5", "v0.2"), -1);
    CHECK_EQ(compare_versions("v0.2", "v0.2.0"), 0);
    CHECK_EQ(compare_versions("v0.10", "v0.9"), 1);
    CHECK_EQ(compare_versions("0.2", "v0.2"), 0);
}

TEST(only_release_versions_parse) {
    std::vector<int> parts;
    CHECK(parse_version("v1.2.3", parts));
    CHECK_EQ(parts.size(), size_t(3));
    CHECK(!parse_version("dev", parts));
    CHECK(!parse_version("v", parts));
    CHECK(!parse_version("v0..2", parts));
    CHECK(!parse_version("v0.2-beta", parts));
}

TEST(finds_the_newest_published_release_for_this_system) {
    Release r;
    std::string err;
    CHECK(find_update(kReleases, "v0.1.5", "linux-x64", r, err));
    CHECK_EQ(r.tag, std::string("v0.2"));
    CHECK_EQ(r.name, std::string("Pre-release v0.2"));
    CHECK_EQ(r.asset_url, std::string("https://example.invalid/linux.zip"));
    CHECK_EQ(r.size, 88000000LL);
    CHECK_EQ(r.sha256, std::string("97e2a5b8e4b42aa2269f807385cc280302c97c43c9694e358f0b40bb076e995d"));
}

TEST(no_update_when_current_or_newer) {
    Release r;
    std::string err;
    CHECK(!find_update(kReleases, "v0.2", "linux-x64", r, err));
    CHECK(err.empty());
    CHECK(!find_update(kReleases, "v0.4", "linux-x64", r, err));
    CHECK(err.empty());
}

TEST(no_update_without_a_download_for_this_system) {
    Release r;
    std::string err;
    CHECK(!find_update(kReleases, "v0.1.5", "macos-arm64", r, err));
}

TEST(development_builds_never_update) {
    Release r;
    std::string err;
    CHECK(!find_update(kReleases, "dev", "linux-x64", r, err));
}

TEST(broken_release_lists_are_reported) {
    Release r;
    std::string err;
    CHECK(!find_update("{\"message\": \"API rate limit exceeded\"}", "v0.1", "linux-x64", r, err));
    CHECK(!err.empty());
    err.clear();
    CHECK(!find_update("[{\"tag_name\": \"v0.2\"", "v0.1", "linux-x64", r, err));
    CHECK(!err.empty());
}

TEST(sha256_matches_known_values) {
    CHECK_EQ(sha256_hex(nullptr, 0), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    const std::string abc = "abc";
    CHECK_EQ(sha256_hex(reinterpret_cast<const uint8_t*>(abc.data()), abc.size()),
             std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
}

TEST(unzips_stored_and_compressed_files) {
    const fs::path dir = fresh_dir("unzip");
    std::string err;
    CHECK(unzip(fixture(), dir, err));
    CHECK_EQ(err, std::string());
    CHECK_EQ(read_file(dir / "pkg/readme.txt"), std::string("stored file\n"));
    CHECK_EQ(read_file(dir / "pkg/short.txt"), std::string("hello hello hello hello\n"));
    const std::string big = read_file(dir / "pkg/sub/big.txt");
    CHECK_EQ(big.size(), size_t(20204));
    CHECK_EQ(sha256_hex(reinterpret_cast<const uint8_t*>(big.data()), big.size()),
             std::string("97e2a5b8e4b42aa2269f807385cc280302c97c43c9694e358f0b40bb076e995d"));
#ifndef _WIN32
    CHECK((fs::status(dir / "pkg/run").permissions() & fs::perms::owner_exec) != fs::perms::none);
    CHECK((fs::status(dir / "pkg/readme.txt").permissions() & fs::perms::owner_exec) == fs::perms::none);
#endif
}

TEST(damaged_zips_are_refused) {
    std::vector<uint8_t> zip = fixture();
    // Flip a byte inside the long file's compressed data: its checksum fails.
    zip[zip.size() / 2] ^= 0x55;
    std::string err;
    CHECK(!unzip(zip, fresh_dir("damaged"), err));
    CHECK(!err.empty());
    err.clear();
    CHECK(!unzip(std::vector<uint8_t>(zip.begin(), zip.begin() + 100), fresh_dir("cut"), err));
    CHECK(!err.empty());
}

TEST(zip_entries_cannot_leave_the_folder) {
    std::vector<uint8_t> zip = fixture();
    // Rename "pkg/readme.txt" to "../readme.txt" in both its headers.
    const std::string from = "pkg/readme.txt", to = "..//readme.txt";
    for (size_t i = 0; i + from.size() <= zip.size(); ++i)
        if (std::equal(from.begin(), from.end(), zip.begin() + long(i))) std::copy(to.begin(), to.end(), zip.begin() + long(i));
    std::string err;
    const fs::path dir = fresh_dir("escape") / "inside";
    CHECK(!unzip(zip, dir, err));
    CHECK(!err.empty());
    CHECK(!fs::exists(dir.parent_path() / "readme.txt"));
}

TEST(installing_swaps_files_and_keeps_the_rest) {
    const fs::path root = fresh_dir("install");
    const fs::path app = root / "app", next = root / "next";
    write_file(app / "NativeTM", "old player");
    write_file(app / "games/tm1/config.toml", "old config");
    write_file(app / "user-note.txt", "mine");
    write_file(next / "NativeTM", "new player");
    write_file(next / "games/tm1/config.toml", "new config");
    write_file(next / "compiler/zig", "new compiler");
    std::string err;
    CHECK(install_files(next, app, err));
    CHECK_EQ(err, std::string());
    CHECK_EQ(read_file(app / "NativeTM"), std::string("new player"));
    CHECK_EQ(read_file(app / "games/tm1/config.toml"), std::string("new config"));
    CHECK_EQ(read_file(app / "compiler/zig"), std::string("new compiler"));
    CHECK_EQ(read_file(app / "user-note.txt"), std::string("mine"));
    // The replaced files wait to be removed on the next start (a running
    // program on Windows can be renamed but not deleted).
    CHECK(fs::exists(app / "NativeTM.old"));
    CHECK(remove_leftovers(app));
    CHECK(!fs::exists(app / "NativeTM.old"));
    CHECK(!fs::exists(app / "games/tm1/config.toml.old"));
    CHECK(fs::exists(app / "NativeTM"));
}

TEST(the_package_folder_is_found_inside_the_unzipped_release) {
    const fs::path root = fresh_dir("find");
    write_file(root / "NativeTM-v0.2-linux-x64/NativeTM", "x");
    fs::path found;
    CHECK(package_root(root, found));
    CHECK_EQ(found.filename().string(), std::string("NativeTM-v0.2-linux-x64"));
    CHECK(!package_root(fresh_dir("empty"), found));
}

int main() { return run_all_tests(); }
