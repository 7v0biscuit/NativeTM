// The server's key file, and finding the folder of an earlier NativeTM server.
#pragma once

#include <cstdint>
#include <string>

constexpr const char* kKeyFile = "nativetm-server.key";

std::string to_hex(const uint8_t* p, size_t n);

// Reads a key file. False if it isn't there or doesn't hold a key.
bool read_key(const std::string& path, uint8_t secret[32]);

// What players' copies know the server by, in hex.
std::string public_key(const uint8_t secret[32]);

// The folder near `from` (beside it, or beside the folders it is in, or on the
// Desktop or in Downloads or Documents there) whose key
// has this public key; the one used last if there are several, "" if none.
std::string find_server_folder(const std::string& from, const std::string& key_hex);
