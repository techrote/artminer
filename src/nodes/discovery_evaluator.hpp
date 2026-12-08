#pragma once
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "core/recipe.hpp"
#include "core/result.hpp"
#include "core/types.hpp"

namespace artminer::nodes {
inline constexpr core::u64 kMaximumDiscoveryWork = 134'217'728ULL;
inline constexpr core::u64 kMaximumDiscoveryGraphWork = 268'435'456ULL;
inline constexpr core::u64 kMaximumDiscoveryPixels = 4'194'304ULL;
struct DiscoveryField final {
    core::u32 width{0U}, height{0U};
    std::vector<double> values;
};
struct DiscoveryResourceEstimate final {
    // Conservative iteration/nearest-node/raster operations, not CPU cycles.
    core::u64 work_units{0U};
    // Additional storage; caller owns input fields.
    core::u64 working_bytes{0U};
};
enum class DiscoveryErrorCode { invalid_input, resource_limit, unsupported_node };
struct DiscoveryError final {
    DiscoveryErrorCode code{DiscoveryErrorCode::invalid_input};
    std::string message;
};
[[nodiscard]] bool is_discovery_node(std::string_view type_id) noexcept;
[[nodiscard]] bool is_discovery_temporal_node(std::string_view type_id) noexcept;
[[nodiscard]] bool output_uses_discovery_nodes(const core::Recipe& recipe, std::string_view output_name);
// Public low-level boundaries independently validate parameter types/domains,
// versions, dimensions, finite field values and resource limits.
[[nodiscard]] core::Result<DiscoveryResourceEstimate, DiscoveryError> estimate_discovery_resources(
    const core::NodeInstance& node, core::u32 width, core::u32 height);
[[nodiscard]] core::Result<DiscoveryField, DiscoveryError> evaluate_discovery_node(
    const core::Recipe& recipe, const core::NodeInstance& node, core::u32 width, core::u32 height,
    std::span<const double> source, std::span<const double> potential = {});
// Execution-surface tick replaces only new temporal nodes' observation ticks.
// Existing growth ticks retain their semantics; particle/delay/loop mixtures fail.
[[nodiscard]] core::Result<core::Recipe, DiscoveryError> discovery_recipe_at_tick(
    const core::Recipe& recipe, core::u64 tick, std::string_view output_name);
}  // namespace artminer::nodes
