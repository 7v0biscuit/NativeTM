// What each level unlocks: profile icons, colours and titles, from the list
// in unlocks.txt (built in; a server can load an edited copy). Id 0 of each
// kind is everyone's from the start.
#pragma once

#include <string>

enum class UnlockKind { Icon = 0, Colour = 1, Title = 2 };

// The level that unlocks it, or -1 if there's no such id.
int unlock_level(UnlockKind kind, int id);
// The rank that unlocks it (a Tier, 1 Bronze to 6 Champion, reached in any
// season), or 0 when a level does.
int unlock_tier(UnlockKind kind, int id);
const char* unlock_name(UnlockKind kind, int id);  // "" if there's no such id

// Replaces the built-in list with the one in `path` (the unlocks.txt format).
bool load_unlocks(const std::string& path, std::string& err);
// Reads a list in the unlocks.txt format; false with the reason on a bad line.
bool parse_unlocks(const std::string& text, std::string& err);
