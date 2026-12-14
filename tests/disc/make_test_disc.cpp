// Builds a small disc image (raw Mode 2 .bin plus .cue) whose SYSTEM.CNF boots
// the given executable: make_test_disc <out-dir> <exe>. For launcher tests.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "../recomp/iso_builder.h"

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: make_test_disc <out-dir> <exe>\n");
        return 2;
    }
    std::ifstream in(argv[2], std::ios::binary);
    std::vector<uint8_t> exe{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (exe.empty()) {
        std::fprintf(stderr, "cannot read %s\n", argv[2]);
        return 1;
    }
    const char cnf[] = "BOOT = cdrom:\\BIN\\TEST.EXE;1\r\nTCB = 4\r\n";
    IsoBuilder b;
    b.add("SYSTEM.CNF", std::vector<uint8_t>(cnf, cnf + sizeof(cnf) - 1));
    b.add("BIN/TEST.EXE", exe);
    auto raw = b.build_raw_mode2();
    std::filesystem::path out(argv[1]);
    std::filesystem::create_directories(out);
    std::ofstream(out / "test.bin", std::ios::binary)
        .write(reinterpret_cast<const char*>(raw.data()), std::streamsize(raw.size()));
    std::ofstream(out / "test.cue") << "FILE \"test.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n";
    return 0;
}
