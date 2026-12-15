#include "../testing.h"
#include "exe.h"
#include "exe_builder.h"

TEST(parses_header_fields) {
    ExeSpec s;
    s.pc0 = 0x80010008;
    s.gp0 = 0x80020000;
    s.b_addr = 0x80030000;
    s.b_size = 0x100;
    s.words = {0x11111111, 0x22222222, 0x33333333};
    PsxExe exe;
    std::string err;
    CHECK(parse_psx_exe(build_exe(s), exe, err));
    CHECK_EQ(exe.pc0, 0x80010008u);
    CHECK_EQ(exe.gp0, 0x80020000u);
    CHECK_EQ(exe.t_addr, 0x80010000u);
    CHECK_EQ(exe.t_size, 0x800u);
    CHECK_EQ(exe.b_addr, 0x80030000u);
    CHECK_EQ(exe.b_size, 0x100u);
    CHECK_EQ(exe.s_addr, 0x801FFF00u);
    CHECK_EQ(exe.text.size(), size_t(0x800));
    CHECK_EQ(exe.word_at(0x80010004), 0x22222222u);
    CHECK(exe.contains(0x80010000));
    CHECK(exe.contains(0x800107FC));
    CHECK(!exe.contains(0x80010800));
    CHECK(!exe.contains(0x8000FFFC));
}

TEST(rejects_bad_magic) {
    ExeSpec s;
    s.words = {0};
    auto f = build_exe(s);
    f[0] = 'X';
    PsxExe exe;
    std::string err;
    CHECK(!parse_psx_exe(f, exe, err));
    CHECK(!err.empty());
}

TEST(rejects_truncated_text) {
    ExeSpec s;
    s.words = {0, 0, 0, 0};
    auto f = build_exe(s);
    f.resize(0x800 + 8);
    PsxExe exe;
    std::string err;
    CHECK(!parse_psx_exe(f, exe, err));
}

TEST(rejects_short_file) {
    PsxExe exe;
    std::string err;
    CHECK(!parse_psx_exe(std::vector<uint8_t>(100, 0), exe, err));
}

TEST(code_patches_replace_instruction_words) {
    ExeSpec s;
    s.words = {0x11111111, 0x22222222, 0x33333333};
    PsxExe exe;
    std::string err;
    CHECK(parse_psx_exe(build_exe(s), exe, err));
    CHECK(apply_code_patches(exe, {0x80010004, 0x24030000, 0x80010008, 0xAAAAAAAA}, err));
    CHECK_EQ(exe.word_at(0x80010000), 0x11111111u);
    CHECK_EQ(exe.word_at(0x80010004), 0x24030000u);
    CHECK_EQ(exe.word_at(0x80010008), 0xAAAAAAAAu);
}

TEST(code_patches_reject_bad_addresses) {
    ExeSpec s;
    s.words = {0x11111111};
    PsxExe exe;
    std::string err;
    CHECK(parse_psx_exe(build_exe(s), exe, err));
    CHECK(!apply_code_patches(exe, {0x80010004}, err));             // address without a word
    CHECK(!apply_code_patches(exe, {0x80010002, 0}, err));          // not word-aligned
    CHECK(err.find("80010002") != std::string::npos);
    CHECK(!apply_code_patches(exe, {0x80020000, 0}, err));          // outside the executable
    CHECK(err.find("80020000") != std::string::npos);
    CHECK_EQ(exe.word_at(0x80010000), 0x11111111u);
}

int main() { return run_all_tests(); }
