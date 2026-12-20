// Trading a Discord or GitHub sign-in code for the user's id, with curl.
#pragma once

#include <string>

#include "config.h"

struct AuthResult {
    bool ok = false;
    std::string user;   // the provider's user id
    std::string error;  // why not
};

// Where the player's browser goes to sign in ("" if that provider isn't set up).
std::string authorize_url(const Config& c, const std::string& provider);
AuthResult exchange_code(const Config& c, const std::string& provider, const std::string& code,
                         const std::string& redirect_uri);
