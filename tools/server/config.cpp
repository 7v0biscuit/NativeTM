#include "config.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>

const char* default_config_text() {
    return "# NativeTM server settings. Restart the server after changing them.\n"
           "# docs/online-server.md (online-server.md in the download) explains each.\n"
           "port = 47631\n"
           "data = nativetm-server.dat\n"
           "key = nativetm-server.key\n"
           "ranked_games = tm1, tm2, tm3, tm4, smallbrawl\n"
           "queue_wait = 60\n"
           "picture_limit_mb = 16\n"
           "\n"
           "# Players who can't go online any more, by name: banned = Name One, Name Two\n"
           "banned =\n"
           "\n"
           "# Players can make an account with a name and a password. To also offer\n"
           "# Discord or GitHub, fill in the app you made there.\n"
           "sign_up = yes\n"
           "discord_client_id =\n"
           "discord_client_secret =\n"
           "github_client_id =\n"
           "github_client_secret =\n";
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

bool load_config(const std::string& path, Config& c, std::string& err) {
    std::ifstream f(path);
    if (!f) {
        err = "cannot read " + path;
        return false;
    }
    std::string line;
    int n = 0;
    while (std::getline(f, line)) {
        ++n;
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        line = trim(line);
        if (line.empty()) continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            err = path + " line " + std::to_string(n) + ": expected key = value";
            return false;
        }
        const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        try {
            if (k == "port") c.port = std::stoi(v);
            else if (k == "data") c.data = v;
            else if (k == "key") c.key = v;
            else if (k == "sign_up") {
                if (v != "yes" && v != "no") throw std::runtime_error("yes or no");
                c.sign_up = v == "yes";
            }
            else if (k == "discord_client_id") c.discord_client_id = v;
            else if (k == "discord_client_secret") c.discord_client_secret = v;
            else if (k == "github_client_id") c.github_client_id = v;
            else if (k == "github_client_secret") c.github_client_secret = v;
            else if (k == "auth_url_base") c.auth_url_base = v;
            else if (k == "queue_wait") c.queue_wait_s = std::stoi(v);
            else if (k == "unlocks") c.unlocks = v;
            else if (k == "picture_limit_mb") c.picture_limit_mb = std::min(60, std::max(0, std::stoi(v)));
            else if (k == "ranked_games" || k == "banned") {
                std::vector<std::string>& list = k == "banned" ? c.banned : c.ranked_games;
                list.clear();
                size_t i = 0;
                while (i <= v.size()) {
                    size_t j = v.find(',', i);
                    if (j == std::string::npos) j = v.size();
                    std::string g = trim(v.substr(i, j - i));
                    if (!g.empty()) list.push_back(g);
                    i = j + 1;
                }
            } else {
                err = path + " line " + std::to_string(n) + ": unknown setting " + k;
                return false;
            }
        } catch (...) {
            err = path + " line " + std::to_string(n) + ": bad value for " + k;
            return false;
        }
    }
    if (c.port < 1 || c.port > 65535) {
        err = path + ": port must be 1 to 65535";
        return false;
    }
    return true;
}
