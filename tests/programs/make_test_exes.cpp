// Writes one synthetic test program as a PS-X EXE: make_test_exes <name> <out.exe>
#include <cstdio>
#include <fstream>

#include "programs.h"

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: make_test_exes <program> <out.exe>\n");
        return 2;
    }
    ExeSpec spec;
    if (!build_program(argv[1], spec)) {
        std::fprintf(stderr, "unknown program %s\n", argv[1]);
        return 1;
    }
    auto bytes = build_exe(spec);
    std::ofstream f(argv[2], std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return f ? 0 : 1;
}
