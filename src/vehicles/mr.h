// Twisted Metal 4's .MR files: named values in a tree, some of them packed.
#pragma once
#include <map>

#include "vehicle.h"

namespace nativetm::vehicles {

struct MrNode {
    std::map<std::string, std::vector<uint8_t>> values;
    std::map<std::string, MrNode> children;
    const std::vector<uint8_t>* value(const std::string& name) const;
    const MrNode* child(const std::string& name) const;
};
bool read_mr(const std::vector<uint8_t>& file, MrNode& out);

// The same tree with everything the file says about each value, in its order,
// so that it can be changed and written again.
struct MrValue {
    std::string name;  // as stored, padding included
    uint8_t type = 3;
    uint16_t count = 0xFFFF;
    uint32_t unpacked = 0;  // 0: `data` isn't packed
    std::vector<uint8_t> data;
};
struct MrTree {
    std::string name;
    std::vector<MrValue> values;
    std::vector<MrTree> children;

    MrTree* child(const std::string& name);
    MrValue* value(const std::string& name);
    // Gives a value new contents, or adds it.
    void set(const std::string& name, uint8_t type, std::vector<uint8_t> data);
    void set_number(const std::string& name, long long value);
    std::vector<uint8_t> contents(const std::string& name);  // unpacked; empty if there is none
    MrTree& add(const std::string& name);
};
bool read_mr_tree(const std::vector<uint8_t>& file, MrTree& out);
std::vector<uint8_t> write_mr_tree(const MrTree& tree);

// A car such as DATA/AXEL.MR.
bool read_mr_car(const std::vector<uint8_t>& file, Vehicle& out, std::string& err);

}  // namespace nativetm::vehicles
