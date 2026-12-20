// What each level unlocks: one cosmetic per level, in turn an icon, a colour
// and a title. Id 0 of each is everyone's from the start.
#pragma once

enum class UnlockKind { Icon = 0, Colour = 1, Title = 2 };

constexpr int kUnlocksPerKind = 30;  // ids 0..29

// The level that unlocks it, or -1 if there's no such id.
int unlock_level(UnlockKind kind, int id);
const char* unlock_name(UnlockKind kind, int id);
