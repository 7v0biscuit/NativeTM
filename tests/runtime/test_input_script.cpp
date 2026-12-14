// Scripted controller input for headless runs.
#include <cstdio>
#include <filesystem>
#include <string>

#include "../testing.h"
extern "C" {
#include "input_script.h"
#include "psx_runtime.h"
}

namespace {
std::string write_script(const char* name, const char* text) {
    std::string p = (std::filesystem::temp_directory_path() / (std::string("nativetm_input_") + name)).string();
    FILE* f = std::fopen(p.c_str(), "w");
    std::fputs(text, f);
    std::fclose(f);
    return p;
}
}  // namespace

TEST(buttons_hold_until_the_next_line) {
    auto p = write_script("hold.txt",
                          "# menu\n"
                          "100 start\n"
                          "110 none\n"
                          "200 cross up\n"
                          "\n"
                          "260 p2 circle\n");
    InputScript s;
    char err[256];
    CHECK(input_script_load(p.c_str(), &s, err, sizeof err));
    CHECK_EQ(input_script_buttons(&s, 0, 99), 0u);
    CHECK_EQ(input_script_buttons(&s, 0, 100), RT_PAD_START);
    CHECK_EQ(input_script_buttons(&s, 0, 109), RT_PAD_START);
    CHECK_EQ(input_script_buttons(&s, 0, 110), 0u);
    CHECK_EQ(input_script_buttons(&s, 0, 250), RT_PAD_CROSS | RT_PAD_UP);
    CHECK_EQ(input_script_buttons(&s, 0, 9999), RT_PAD_CROSS | RT_PAD_UP);  // a p2 line leaves port 1 alone
    CHECK_EQ(input_script_buttons(&s, 1, 259), 0u);
    CHECK_EQ(input_script_buttons(&s, 1, 260), RT_PAD_CIRCLE);
    input_script_free(&s);
}

TEST(rejects_unknown_buttons_with_the_line_number) {
    auto p = write_script("bad.txt", "10 start\n20 jump\n");
    InputScript s;
    char err[256];
    CHECK(!input_script_load(p.c_str(), &s, err, sizeof err));
    CHECK(std::string(err).find("line 2") != std::string::npos);
    CHECK(std::string(err).find("jump") != std::string::npos);
}

TEST(rejects_frames_out_of_order) {
    auto p = write_script("order.txt", "20 start\n10 none\n");
    InputScript s;
    char err[256];
    CHECK(!input_script_load(p.c_str(), &s, err, sizeof err));
    CHECK(std::string(err).find("line 2") != std::string::npos);
}

TEST(missing_file_is_an_error) {
    InputScript s;
    char err[256];
    CHECK(!input_script_load("/nonexistent/input.txt", &s, err, sizeof err));
}

int main() { return run_all_tests(); }
