// playit.gg, the program that carries players' connections to this machine:
// finding it here and starting it, so that starting the server is enough.
#pragma once

#include <string>
#include <vector>

enum class Tunnel {
    running,  // it was already
    started,  // by us, just now
    missing,  // not found on this machine
    left,     // no one is signed in here to see its window
};

// Starts playit.gg unless it is running. Looks in `beside`, on PATH and where
// its installer puts it.
Tunnel start_tunnel(const std::vector<std::string>& beside);
