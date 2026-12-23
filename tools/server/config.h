// nativetm-server's settings file: "key = value" lines, '#' starts a comment.
#pragma once

#include <string>
#include <vector>

struct Config {
    int port = 47631;
    std::string data = "nativetm-server.dat";
    std::string key = "nativetm-server.key";
    std::vector<std::string> ranked_games;  // games whose ranked queue is open
    bool sign_up = true;  // players can make an account with a name and a password
    std::string discord_client_id, discord_client_secret;
    std::string github_client_id, github_client_secret;
    std::string auth_url_base;  // empty: the real Discord and GitHub; tests point it at a fake
    int queue_wait_s = 60;      // start a lobby of 4+ after this long
    int picture_limit_mb = 16;  // the largest profile picture; 0: none are taken
    std::vector<std::string> banned;  // names that can't go online
    std::string unlocks;        // an edited unlocks.txt to use instead of the built-in list
};

// server.conf for a server that has none yet: every setting, ready to fill in.
const char* default_config_text();

bool load_config(const std::string& path, Config& c, std::string& err);
