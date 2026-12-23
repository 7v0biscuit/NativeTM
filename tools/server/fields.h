// Reading a message's fields.
#pragma once
#include <string>

extern "C" {
#include "protocol.h"
#include "wire.h"
}

inline std::string field_str(const OnMsg& m, uint8_t tag) {
    char buf[ON_MSG_MAX];
    return on_get_str(&m, tag, buf, sizeof buf) ? std::string(buf) : std::string();
}

// A menu left open pings every few seconds; silent this long, it is closed.
constexpr unsigned long long kWatchQuietMs = 12000;
