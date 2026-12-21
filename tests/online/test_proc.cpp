// How the ranked client names the program it starts for each match.
#include <cstdlib>
#include <cstring>
#include <string>

#include "../testing.h"
#include "proc.h"

static void set_plugin(const char* value) {
#ifdef _WIN32
    _putenv_s("NATIVETM_PLAY_PLUGIN", value ? value : "");
#else
    if (value) setenv("NATIVETM_PLAY_PLUGIN", value, 1);
    else unsetenv("NATIVETM_PLAY_PLUGIN");
#endif
}

TEST(a_copy_is_this_program_alone) {
    set_plugin(nullptr);
    char self[1200];
    char* args[3] = {};
    CHECK_EQ(on_self_args("prog", args, self, sizeof self), 1);
    CHECK(args[0] == self);
    CHECK(std::strlen(self) > 0);
}

TEST(a_copy_started_from_the_player_keeps_the_game) {
    set_plugin("/data/NativeTM/games/tm1/game.so");
    char self[1200];
    char* args[3] = {};
    CHECK_EQ(on_self_args("prog", args, self, sizeof self), 3);
    CHECK(args[0] == self);
    CHECK(std::string(args[1]) == "--play-plugin");
    CHECK(std::string(args[2]) == "/data/NativeTM/games/tm1/game.so");
    set_plugin("");
    CHECK_EQ(on_self_args("prog", args, self, sizeof self), 1);
    set_plugin(nullptr);
}

int main() { return run_all_tests(); }
