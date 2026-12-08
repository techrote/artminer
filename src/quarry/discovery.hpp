#pragma once
#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "core/breeding.hpp"
#include "core/topology_mutation.hpp"
#include "quarry/quarry.hpp"

namespace artminer::quarry {
inline constexpr core::u32 kDiscoveryVersion = 1U;
inline constexpr core::u32 kDiscoveryDescriptorVersion = 1U;
inline constexpr core::u32 kMaximumDiscoveryCandidates = 4096U;
inline constexpr core::u32 kMaximumDiscoveryWorkers = 8U;
inline constexpr std::size_t kMaximumDiscoveryRecipeBytes = 128U * 1024U;
inline constexpr std::size_t kMaximumDiscoveryReceiptBytes = 64U * 1024U * 1024U;
struct DiscoveryDescriptorInfo final {
    std::string_view name;
    std::string_view label;
    std::string_view description;
};
// Fixed normalized domains, separate from untouched AM-010 metrics.
[[nodiscard]] const std::vector<DiscoveryDescriptorInfo>& discovery_descriptor_catalog();
[[nodiscard]] core::Result<MetricVector, QuarryError> compute_discovery_descriptors(const std::vector<nodes::Image>& frames);
[[nodiscard]] std::optional<double> discovery_descriptor_value(const MetricVector& descriptors, std::string_view name) noexcept;
[[nodiscard]] std::string discovery_pixel_fingerprint(const std::vector<nodes::Image>& frames);
enum class DiscoveryStrategy { quality_diversity, quarry_baseline };
enum class DiscoveryMutationFamily { parameters, seed, topology, crossover };
[[nodiscard]] std::string_view to_string(DiscoveryMutationFamily family) noexcept;
struct DiscoveryAxis final {
    std::string descriptor{"hierarchy"};
    double minimum{0.0};
    double maximum{1.0};
    core::u32 bins{8U};
};
struct DiscoveryConstraint final {
    std::string descriptor;
    double minimum{0.0};
    double maximum{1.0};
};
struct DiscoveryObjective final {
    std::string descriptor;
    bool maximize{true};
};
struct DiscoveryConfig final {
    core::u64 root_seed{1U};
    core::u32 candidate_count{128U};
    core::u32 generation_size{16U};
    core::u32 render_width{96U};
    core::u32 render_height{96U};
    AnimationSampling animation{};
    double mutation_strength{0.25};
    double exploration{0.25};
    bool adaptive_radius{true};
    DiscoveryStrategy strategy{DiscoveryStrategy::quality_diversity};
    std::vector<DiscoveryMutationFamily> families{DiscoveryMutationFamily::parameters, DiscoveryMutationFamily::seed};
    std::vector<std::string> allowed_node_prefixes;
    core::ParameterLocks parameter_locks;
    core::StructuralLocks structural_locks;
    core::TopologyLimits topology_limits{64U, 128U, 32U};
    core::u32 topology_operator_version{2U};
    core::u32 topology_budget{1U};
    std::vector<DiscoveryAxis> axes{{"hierarchy", 0.0, 1.0, 8U}, {"anisotropy", 0.0, 1.0, 8U}};
    std::vector<DiscoveryConstraint> constraints;
    std::vector<DiscoveryObjective> objectives{{"contrast", true}, {"coherence", true}};
    core::u32 elites_per_bin{2U};
    double duplicate_descriptor_distance{0.018};
    double duplicate_image_distance{0.020};
};
struct DiscoveryManifest final {
    core::u32 version{kDiscoveryVersion};
    core::u32 descriptor_version{kDiscoveryDescriptorVersion};
    std::string source_identity;
    std::string catalog_identity;
    DiscoveryConfig config;
    std::vector<core::Recipe> founders;
    std::string identity;
};
struct DiscoveryCandidate final {
    core::u32 index{0U};
    core::u32 generation{0U};
    std::string candidate_id;
    std::string operation;
    core::u64 operation_seed{0U};
    double mutation_strength{0.0};
    std::vector<std::string> parent_fingerprints;
    std::vector<core::u32> parent_indices;
    std::string lineage_record;
    core::Recipe recipe;
    std::string recipe_fingerprint;
    std::string render_fingerprint;
    std::string pixel_fingerprint;
    MetricVector descriptors;
    std::array<core::u8, 192U> image_signature{};
    std::vector<core::u32> bin_coordinates;
    core::u32 render_attempts{0U};
    bool rendered{false};
    bool admitted{false};
    std::optional<core::u32> duplicate_of;
    std::string disposition;
};
struct DiscoveryCell final {
    core::u32 flat_index{0U};
    std::vector<core::u32> coordinates;
    std::vector<core::u32> elite_indices;
};
struct DiscoverySnapshot final {
    std::string manifest_identity;
    std::vector<DiscoveryCandidate> candidates;
    std::vector<DiscoveryCell> cells;
    core::u32 render_count{0U};
    core::u32 unique_pixel_count{0U};
    core::u32 duplicate_count{0U};
    core::u32 rejected_count{0U};
    bool complete{false};
    bool cancelled{false};
};
struct DiscoveryProgress final {
    core::u32 committed{0U};
    core::u32 total{0U};
    core::u32 render_count{0U};
    core::u32 occupied_bins{0U};
    core::u32 total_bins{0U};
    core::u32 elite_count{0U};
    core::u32 duplicate_count{0U};
    bool complete{false};
    bool cancelled{false};
};
using DiscoveryProgressCallback = std::function<void(const DiscoveryProgress&)>;
[[nodiscard]] std::string discovery_source_identity();
[[nodiscard]] core::Result<DiscoveryManifest, QuarryError> make_discovery_manifest(std::vector<core::Recipe> founders, DiscoveryConfig config = {});
[[nodiscard]] std::string serialize_discovery_manifest(const DiscoveryManifest& manifest);
[[nodiscard]] core::Result<DiscoveryManifest, QuarryError> parse_discovery_manifest(std::string_view text);
[[nodiscard]] core::Result<void, QuarryError> write_discovery_manifest(const std::filesystem::path& path, const DiscoveryManifest& manifest);
[[nodiscard]] core::Result<DiscoveryManifest, QuarryError> read_discovery_manifest(const std::filesystem::path& path);
// Epoch frontiers are independent of worker count; callbacks follow atomic commit.
[[nodiscard]] core::Result<DiscoverySnapshot, QuarryError> run_discovery(const std::filesystem::path& manifest_path, core::u32 worker_count = 1U, CancellationToken* cancellation = nullptr, DiscoveryProgressCallback progress = {});
[[nodiscard]] core::Result<DiscoverySnapshot, QuarryError> read_discovery_snapshot(const std::filesystem::path& manifest_path);
[[nodiscard]] core::Result<core::Recipe, QuarryError> replay_discovery_candidate(const DiscoveryManifest& manifest, const DiscoverySnapshot& snapshot, core::u32 index);
[[nodiscard]] core::Result<nodes::Image, QuarryError> render_discovery_thumbnail(const DiscoveryManifest& manifest, const DiscoveryCandidate& candidate);
[[nodiscard]] DiscoveryProgress discovery_progress(const DiscoveryManifest& manifest, const DiscoverySnapshot& snapshot);
}  // namespace artminer::quarry
