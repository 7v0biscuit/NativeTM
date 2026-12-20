#include "unlocks.h"

int unlock_level(UnlockKind kind, int id) {
    if (id < 0 || id >= kUnlocksPerKind) return -1;
    if (id == 0) return 1;
    return 1 + 3 * (id - 1) + 1 + int(kind);  // icon 1 at level 2, colour 1 at 3, title 1 at 4, ...
}

const char* unlock_name(UnlockKind kind, int id) {
    static const char* const colours[kUnlocksPerKind] = {
        "White", "Red", "Orange", "Yellow", "Lime", "Green", "Teal", "Cyan", "Sky", "Blue",
        "Indigo", "Violet", "Purple", "Magenta", "Pink", "Rose", "Crimson", "Amber", "Gold", "Bronze",
        "Silver", "Steel", "Slate", "Charcoal", "Ivory", "Mint", "Ocean", "Midnight", "Ember", "Neon"};
    static const char* const titles[kUnlocksPerKind] = {
        "Rookie", "Driver", "Brawler", "Wrecker", "Gunner", "Ace", "Hotshot", "Road Rager", "Demolisher",
        "Veteran", "Hunter", "Enforcer", "Juggernaut", "Marauder", "Warlord", "Destroyer", "Menace",
        "Vanguard", "Titan", "Overlord", "Legend", "Myth", "Phantom", "Inferno", "Tempest", "Colossus",
        "Immortal", "Apex", "Paragon", "Grand Champion"};
    if (id < 0 || id >= kUnlocksPerKind) return "";
    if (kind == UnlockKind::Colour) return colours[id];
    if (kind == UnlockKind::Title) return titles[id];
    static const char* const icons[kUnlocksPerKind] = {
        "Wheel", "Flame", "Skull", "Bolt", "Star", "Shield", "Missile", "Crown", "Gear", "Spike",
        "Fang", "Wing", "Comet", "Anvil", "Hammer", "Target", "Eagle", "Wolf", "Cobra", "Scorpion",
        "Dragon", "Phoenix", "Kraken", "Meteor", "Vortex", "Blade", "Rocket", "Nova", "Eclipse", "Diamond"};
    return icons[id];
}
