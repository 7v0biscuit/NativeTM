#include "auth.h"

#include <cstdio>
#include <fstream>

#ifdef _WIN32
#define popen _popen
#define pclose _pclose
static const char* kCurl = "curl.exe";
#else
static const char* kCurl = "curl";
#endif

static std::string base(const Config& c, const std::string& provider, const std::string& what) {
    if (!c.auth_url_base.empty()) return c.auth_url_base + "/" + provider + "/" + what;
    if (provider == "discord") {
        if (what == "authorize") return "https://discord.com/oauth2/authorize";
        if (what == "token") return "https://discord.com/api/oauth2/token";
        return "https://discord.com/api/users/@me";
    }
    if (what == "authorize") return "https://github.com/login/oauth/authorize";
    if (what == "token") return "https://github.com/login/oauth/access_token";
    return "https://api.github.com/user";
}

std::string authorize_url(const Config& c, const std::string& provider) {
    if (provider == "discord" && c.discord_client_id.empty()) return "";
    if (provider == "github" && c.github_client_id.empty()) return "";
    if (provider != "discord" && provider != "github") return "";
    return base(c, provider, "authorize");
}

static std::string form_escape(const std::string& s) {
    std::string out;
    char buf[4];
    for (unsigned char ch : s) {
        if (isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            out += char(ch);
        } else {
            std::snprintf(buf, sizeof buf, "%%%02X", ch);
            out += buf;
        }
    }
    return out;
}

static std::string config_quote(const std::string& s) {
    std::string out = "\"";
    for (char ch : s) {
        if (ch == '"' || ch == '\\') out += '\\';
        out += ch;
    }
    return out + "\"";
}

// Runs curl with its settings in a file (so secrets stay off the command line).
static bool curl(const Config& c, const std::string& settings, std::string& out) {
    const std::string path = c.data + ".curl";
    {
        std::ofstream f(path, std::ios::trunc);
        f << "silent\nshow-error\nmax-time = 15\n" << settings;
    }
    const std::string cmd = std::string(kCurl) + " -K \"" + path + "\"";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) {
        std::remove(path.c_str());
        return false;
    }
    char buf[4096];
    size_t n;
    out.clear();
    while ((n = fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
    const int rc = pclose(p);
    std::remove(path.c_str());
    return rc == 0;
}

// The value of "key" in a JSON object: a string, or a number as text.
static std::string json_value(const std::string& json, const std::string& key) {
    const std::string k = "\"" + key + "\"";
    size_t i = json.find(k);
    if (i == std::string::npos) return "";
    i = json.find(':', i + k.size());
    if (i == std::string::npos) return "";
    ++i;
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == '\n')) ++i;
    if (i < json.size() && json[i] == '"') {
        const size_t e = json.find('"', i + 1);
        return e == std::string::npos ? "" : json.substr(i + 1, e - i - 1);
    }
    size_t e = i;
    while (e < json.size() && (isdigit((unsigned char)json[e]) || json[e] == '-')) ++e;
    return json.substr(i, e - i);
}

AuthResult exchange_code(const Config& c, const std::string& provider, const std::string& code,
                         const std::string& redirect_uri) {
    AuthResult r;
    const bool discord = provider == "discord";
    const std::string& id = discord ? c.discord_client_id : c.github_client_id;
    const std::string& secret = discord ? c.discord_client_secret : c.github_client_secret;
    if (authorize_url(c, provider).empty()) {
        r.error = "this server can't sign in with " + provider;
        return r;
    }
    std::string form = "client_id=" + form_escape(id) + "&client_secret=" + form_escape(secret) +
                       "&code=" + form_escape(code) + "&redirect_uri=" + form_escape(redirect_uri);
    if (discord) form += "&grant_type=authorization_code";
    std::string out;
    if (!curl(c,
              "url = " + config_quote(base(c, provider, "token")) + "\ndata = " + config_quote(form) +
                  "\nheader = \"Accept: application/json\"\nuser-agent = \"NativeTM-server\"\n",
              out)) {
        r.error = "couldn't reach " + provider;
        return r;
    }
    const std::string token = json_value(out, "access_token");
    if (token.empty()) {
        r.error = provider + " didn't accept the sign-in";
        return r;
    }
    if (!curl(c,
              "url = " + config_quote(base(c, provider, "user")) + "\nheader = " +
                  config_quote("Authorization: Bearer " + token) +
                  "\nheader = \"Accept: application/json\"\nuser-agent = \"NativeTM-server\"\n",
              out)) {
        r.error = "couldn't reach " + provider;
        return r;
    }
    r.user = json_value(out, "id");
    if (r.user.empty()) {
        r.error = provider + " didn't say who signed in";
        return r;
    }
    r.ok = true;
    return r;
}
