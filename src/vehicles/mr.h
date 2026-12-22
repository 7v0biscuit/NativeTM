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
// A car such as DATA/AXEL.MR.
bool read_mr_car(const std::vector<uint8_t>& file, Vehicle& out, std::string& err);

}  // namespace nativetm::vehicles
