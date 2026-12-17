#pragma once

// Exports the loaded PlayLayer objects from memory AND parses raw level string
// properties (2.2 trigger parameters, groups, easing, item IDs) into sim::World.

#include <Geode/Geode.hpp>
#include <string>

#include "sim/world.hpp"

namespace fwa {

// Build a sim::World from the live PlayLayer object graph.
sim::World exportWorldFromPlayLayer(PlayLayer* layer);

// Build a sim::World from an encoded level string (k4 format, 2.2081).
sim::World exportWorldFromLevelString(const std::string& levelData, const std::string& headerData);

// Decompress a k4 level string into (objects, header) halves.
bool decodeLevelString(const std::string& encoded, std::string& outHeader, std::string& outObjects);

} // namespace fwa
