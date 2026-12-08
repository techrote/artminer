#pragma once
#include <vector>
#include "core/graph.hpp"
namespace artminer::core {
// ArtMiner-specific catalog; the neutral artminer_engine remains unaware.
void append_discovery_node_metadata(std::vector<NodeMetadata>& nodes);
}  // namespace artminer::core
