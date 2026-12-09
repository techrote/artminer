#include "quarry/discovery_internal.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>
#include <type_traits>
#include <utility>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include "core/hash.hpp"
#include "core/local_text.hpp"

namespace artminer::quarry {
namespace {
constexpr std::size_t kMaximumManifestBytes = 8U * 1024U * 1024U;
QuarryError error(std::string text) { return {QuarryErrorCode::invalid_manifest, std::move(text)}; }
bool unit(const double x) noexcept { return std::isfinite(x) && x >= 0.0 && x <= 1.0; }
bool known(const std::string_view name) {
    const auto& catalog = discovery_descriptor_catalog();
    return std::any_of(catalog.begin(), catalog.end(), [&](const auto& item) { return item.name == name; });
}
bool temporal(const std::string_view name) noexcept { return name == "motion" || name == "flicker"; }
std::string payload(const DiscoveryManifest& m) {
    const auto& c = m.config;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17);
    out << "ARTMINER_DISCOVERY " << m.version << '\n' << "descriptor " << m.descriptor_version << '\n';
    out << "source " << std::quoted(m.source_identity) << '\n' << "catalog " << std::quoted(m.catalog_identity) << '\n';
    out << "seed " << c.root_seed << '\n' << "budget " << c.candidate_count << ' ' << c.generation_size << '\n';
    out << "render " << c.render_width << ' ' << c.render_height << '\n';
    out << "animation " << c.animation.first_tick << ' ' << c.animation.frame_count << ' ' << c.animation.tick_stride << '\n';
    out << "radius " << c.mutation_strength << ' ' << c.exploration << ' ' << (c.adaptive_radius ? 1 : 0) << '\n';
    out << "strategy " << (c.strategy == DiscoveryStrategy::quality_diversity ? "archive" : "quarry") << '\n';
    out << "families " << c.families.size();
    for (const auto family : c.families) { out << ' ' << to_string(family); }
    out << '\n' << "prefixes " << c.allowed_node_prefixes.size();
    for (const auto& prefix : c.allowed_node_prefixes) { out << ' ' << std::quoted(prefix); }
    out << '\n' << "parameter-locks " << std::quoted(c.parameter_locks.serialize_canonical()) << '\n';
    out << "structural-locks " << std::quoted(c.structural_locks.serialize_canonical()) << '\n';
    out << "topology " << c.topology_operator_version << ' ' << c.topology_budget << ' '
        << std::quoted(core::serialize_topology_limits(c.topology_limits)) << '\n';
    out << "axes " << c.axes.size() << '\n';
    for (const auto& axis : c.axes) { out << std::quoted(axis.descriptor) << ' ' << axis.minimum << ' ' << axis.maximum << ' ' << axis.bins << '\n'; }
    out << "constraints " << c.constraints.size() << '\n';
    for (const auto& constraint : c.constraints) { out << std::quoted(constraint.descriptor) << ' ' << constraint.minimum << ' ' << constraint.maximum << '\n'; }
    out << "objectives " << c.objectives.size() << '\n';
    for (const auto& objective : c.objectives) { out << std::quoted(objective.descriptor) << ' ' << (objective.maximize ? 1 : 0) << '\n'; }
    out << "archive " << c.elites_per_bin << ' ' << c.duplicate_descriptor_distance << ' ' << c.duplicate_image_distance << '\n';
    out << "founders " << m.founders.size() << '\n';
    for (const auto& recipe : m.founders) { out << std::quoted(core::serialize_recipe_canonical(recipe)) << '\n'; }
    return out.str();
}
class Reader final {
public:
    explicit Reader(const std::string_view text) : input_(std::string(text)) { input_.imbue(std::locale::classic()); }
    bool label(const std::string_view expected) { std::string actual; return static_cast<bool>(input_ >> actual) && actual == expected; }
    template <typename T> bool value(T& v) {
        if constexpr (std::is_same_v<T, std::string>) { return static_cast<bool>(input_ >> std::quoted(v)); }
        else { return static_cast<bool>(input_ >> v); }
    }
    template <typename... T> bool values(T&... v) { return (value(v) && ...); }
    bool done() { input_ >> std::ws; return input_.eof(); }
private:
    std::istringstream input_;
};
}  // namespace

std::string_view to_string(const DiscoveryMutationFamily family) noexcept {
    switch (family) {
    case DiscoveryMutationFamily::parameters: return "parameters";
    case DiscoveryMutationFamily::seed: return "seed";
    case DiscoveryMutationFamily::topology: return "topology";
    case DiscoveryMutationFamily::crossover: return "crossover";
    }
    return "invalid";
}
std::string discovery_source_identity() {
#if defined(ARTMINER_DISCOVERY_SOURCE_ID)
    return ARTMINER_DISCOVERY_SOURCE_ID;
#else
    return "unidentified-development-build";
#endif
}
namespace discovery_detail {
std::string catalog_identity() {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17) << "artminer-discovery-catalog-v1\n";
    for (const auto& node : core::builtin_node_registry().nodes()) {
        out << node.type_id << ' ' << node.semantic_version << ' ' << static_cast<int>(node.state_class) << '\n';
        for (const auto& input : node.inputs) {
            out << "in " << input.name << ' ' << core::to_string(input.kind) << ' ' << input.required << ' ' << input.allow_multiple << '\n';
        }
        for (const auto& output : node.outputs) { out << "out " << output.name << ' ' << core::to_string(output.kind) << '\n'; }
        for (const auto& p : node.parameters) {
            out << "param " << p.name << ' ' << core::to_string(p.kind) << ' ' << std::quoted(core::format_parameter_value(p.default_value))
                << ' ' << p.mutation.mutable_parameter << ' ' << static_cast<int>(p.mutation.scale) << ' ' << std::quoted(p.mutation.group);
            const auto optional = [&](const auto& value) { if (value) { out << ' ' << *value; } else { out << " *"; } };
            optional(p.domain.integer_min); optional(p.domain.integer_max); optional(p.domain.real_min); optional(p.domain.real_max);
            for (const auto& item : p.domain.enum_values) { out << ' ' << std::quoted(item); }
            out << '\n';
        }
        for (const auto& relation : node.parameter_relations) { out << "relation " << relation.left << ' ' << static_cast<int>(relation.relation) << ' ' << relation.right << '\n'; }
    }
    return core::hex_u64(core::fnv1a64(out.str()));
}
core::Result<core::ParameterLocks, QuarryError> parse_parameter_locks(const std::string_view text) {
    core::ParameterLocks locks;
    std::size_t begin = 0U;
    while (begin < text.size()) {
        const std::size_t delimiter = text.find(';', begin);
        const std::size_t end = delimiter == std::string_view::npos ? text.size() : delimiter;
        const auto part = text.substr(begin, end - begin);
        const auto slash = part.find('/', 2U);
        if (part.size() < 5U || part[1U] != '/' || (part[0U] != 'p' && part[0U] != 'g') ||
            slash == std::string_view::npos || slash == 2U || slash + 1U == part.size() || part.find('/', slash + 1U) != std::string_view::npos) {
            return core::Result<core::ParameterLocks, QuarryError>::failure(error("malformed parameter lock"));
        }
        if (part[0U] == 'p') { locks.set_parameter(std::string(part.substr(2U, slash - 2U)), std::string(part.substr(slash + 1U)), true); }
        else { locks.set_group(std::string(part.substr(2U, slash - 2U)), std::string(part.substr(slash + 1U)), true); }
        begin = end + 1U;
    }
    if (locks.serialize_canonical() != text) { return core::Result<core::ParameterLocks, QuarryError>::failure(error("locks must be canonical unique entries")); }
    return core::Result<core::ParameterLocks, QuarryError>::success(std::move(locks));
}
core::Result<void, QuarryError> validate_manifest(DiscoveryManifest& m) {
    auto& c = m.config;
    const auto fail = [](std::string text) { return core::Result<void, QuarryError>::failure(error(std::move(text))); };
    if (m.version != kDiscoveryVersion || m.descriptor_version != kDiscoveryDescriptorVersion) {
        return core::Result<void, QuarryError>::failure({QuarryErrorCode::unsupported_version, "unsupported discovery manifest/descriptor version"});
    }
    if (m.source_identity != discovery_source_identity() || m.catalog_identity != catalog_identity()) {
        return core::Result<void, QuarryError>::failure({QuarryErrorCode::checkpoint_incompatible, "discovery source/catalog identity differs from this evaluator build"});
    }
    if (c.candidate_count == 0U || c.candidate_count > kMaximumDiscoveryCandidates || c.generation_size == 0U || c.generation_size > 64U ||
        c.render_width == 0U || c.render_width > 512U || c.render_height == 0U || c.render_height > 512U ||
        m.founders.empty() || m.founders.size() > 32U || m.founders.size() > c.candidate_count) {
        return core::Result<void, QuarryError>::failure({QuarryErrorCode::resource_limit, "discovery bounds: 1..4096 candidates, 1..64 epoch size, 1..512 dimensions, 1..32 founders"});
    }
    if (!unit(c.mutation_strength) || !unit(c.exploration) || !unit(c.duplicate_descriptor_distance) || !unit(c.duplicate_image_distance)) { return fail("radii, probabilities and duplicate thresholds must be finite in [0,1]"); }
    if (c.animation.frame_count == 0U || c.animation.frame_count > 4U || c.animation.tick_stride == 0U || c.animation.tick_stride > 256U ||
        c.animation.first_tick > 256U || c.animation.first_tick + static_cast<core::u64>(c.animation.frame_count - 1U) * c.animation.tick_stride > 256U) {
        return core::Result<void, QuarryError>::failure({QuarryErrorCode::resource_limit, "discovery sampling is bounded to 1..4 frames within ticks 0..256"});
    }
    if (c.strategy != DiscoveryStrategy::quality_diversity && c.strategy != DiscoveryStrategy::quarry_baseline) { return fail("unknown discovery strategy"); }
    if (c.families.empty() || c.families.size() > 4U || !std::is_sorted(c.families.begin(), c.families.end())) { return fail("select 1..4 mutation families in canonical order"); }
    std::set<std::string_view> family_names;
    for (const auto family : c.families) { if (to_string(family) == "invalid" || !family_names.insert(to_string(family)).second) { return fail("mutation families must be known and unique"); } }
    if (c.allowed_node_prefixes.size() > 32U || !std::is_sorted(c.allowed_node_prefixes.begin(), c.allowed_node_prefixes.end()) ||
        std::adjacent_find(c.allowed_node_prefixes.begin(), c.allowed_node_prefixes.end()) != c.allowed_node_prefixes.end()) { return fail("node prefixes must be <=32 sorted unique items"); }
    for (const auto& prefix : c.allowed_node_prefixes) {
        if (prefix.empty() || prefix.size() > 128U || prefix.find_first_of(" \t\r\n") != std::string::npos ||
            std::none_of(core::builtin_node_registry().nodes().begin(), core::builtin_node_registry().nodes().end(), [&](const auto& n) { return n.type_id.starts_with(prefix); })) { return fail("allowed prefix identifies no built-in operator family"); }
    }
    if (c.topology_operator_version != 2U || c.topology_budget == 0U || c.topology_budget > 4U || c.topology_limits.max_nodes == 0U ||
        c.topology_limits.max_nodes > 64U || c.topology_limits.max_edges == 0U || c.topology_limits.max_edges > 128U ||
        c.topology_limits.max_depth == 0U || c.topology_limits.max_depth > 32U) {
        return core::Result<void, QuarryError>::failure({QuarryErrorCode::resource_limit, "discovery topology v2 requires 1..4 edits and <=64 nodes/128 edges/32 depth"});
    }
    std::set<std::string> fingerprints;
    for (const auto& founder : m.founders) {
        const auto errors = core::validate_recipe(founder);
        if (!errors.empty()) { return core::Result<void, QuarryError>::failure({QuarryErrorCode::invalid_recipe, errors.front().message}); }
        if (founder.nodes.size() > c.topology_limits.max_nodes || founder.edges.size() > c.topology_limits.max_edges ||
            core::topology_depth(founder) > c.topology_limits.max_depth || core::serialize_recipe_canonical(founder).size() > kMaximumDiscoveryRecipeBytes) {
            return core::Result<void, QuarryError>::failure({QuarryErrorCode::resource_limit, "founder exceeds explicit discovery graph/text bounds"});
        }
        if (!fingerprints.insert(core::semantic_fingerprint(founder)).second) { return fail("founders must have distinct semantic identities"); }
        if (std::none_of(founder.outputs.begin(), founder.outputs.end(), [](const auto& o) { return o.name == "main"; })) { return fail("discovery requires an output named main"); }
    }
    const std::string parameter_text = c.parameter_locks.serialize_canonical();
    auto parsed_locks = parse_parameter_locks(parameter_text);
    if (parsed_locks.is_error()) { return fail(parsed_locks.error().message); }
    std::size_t lock_begin = 0U;
    while (lock_begin < parameter_text.size()) {
        const auto separator = parameter_text.find(';', lock_begin);
        const auto lock_end = separator == std::string::npos ? parameter_text.size() : separator;
        const std::string_view token(parameter_text.data() + lock_begin, lock_end - lock_begin);
        const auto slash = token.find('/', 2U);
        const auto node_id = token.substr(2U, slash - 2U), parameter_name = token.substr(slash + 1U);
        bool found = false;
        for (const auto& founder : m.founders) {
            for (const auto& node : founder.nodes) {
                if (node.id != node_id) { continue; }
                const auto* info = core::builtin_node_registry().find(node.type_id);
                for (const auto& parameter : info->parameters) {
                    found = found || (token[0U] == 'p' ? parameter.name == parameter_name : parameter.mutation.group == parameter_name);
                }
            }
        }
        if (!found) { return fail("parameter/group lock identifies no trait in any founder"); }
        lock_begin = lock_end + 1U;
    }
    const std::string structure_text = c.structural_locks.serialize_canonical();
    auto parsed_structure = core::parse_structural_locks(structure_text);
    if (parsed_structure.is_error()) { return fail(parsed_structure.error()); }
    lock_begin = 0U;
    while (lock_begin < structure_text.size()) {
        const auto separator = structure_text.find(';', lock_begin);
        const auto lock_end = separator == std::string::npos ? structure_text.size() : separator;
        const std::string_view node_id(structure_text.data() + lock_begin + 2U, lock_end - lock_begin - 2U);
        bool found = false;
        for (const auto& founder : m.founders) {
            found = found || std::any_of(founder.nodes.begin(), founder.nodes.end(), [&](const auto& node) { return node.id == node_id; });
        }
        if (!found) { return fail("structural lock identifies no node in any founder"); }
        lock_begin = lock_end + 1U;
    }
    if (c.axes.empty() || c.axes.size() > 3U || c.constraints.size() > 16U || c.objectives.size() > 4U || c.elites_per_bin == 0U || c.elites_per_bin > 4U) { return fail("archive bounds: 1..3 axes, <=16 constraints, <=4 objectives, 1..4 elites/bin"); }
    core::u64 bins = 1U;
    std::set<std::string> names;
    for (const auto& axis : c.axes) {
        if (!known(axis.descriptor) || !names.insert(axis.descriptor).second || !unit(axis.minimum) || !unit(axis.maximum) || axis.minimum >= axis.maximum ||
            axis.bins == 0U || axis.bins > 64U || (temporal(axis.descriptor) && c.animation.frame_count < 2U)) { return fail("invalid or duplicate discovery axis"); }
        bins *= axis.bins;
    }
    if (bins * c.elites_per_bin > 4096U) { return core::Result<void, QuarryError>::failure({QuarryErrorCode::resource_limit, "archive exceeds 4096 elite slots"}); }
    names.clear();
    for (const auto& constraint : c.constraints) {
        if (!known(constraint.descriptor) || !names.insert(constraint.descriptor).second || !unit(constraint.minimum) || !unit(constraint.maximum) ||
            constraint.minimum > constraint.maximum || (temporal(constraint.descriptor) && c.animation.frame_count < 2U)) { return fail("invalid or duplicate constraint"); }
    }
    names.clear();
    for (const auto& objective : c.objectives) {
        if (!known(objective.descriptor) || !names.insert(objective.descriptor).second || (temporal(objective.descriptor) && c.animation.frame_count < 2U)) { return fail("invalid or duplicate objective"); }
    }
    if (c.strategy == DiscoveryStrategy::quarry_baseline && (c.parameter_locks.parameter_count() != 0U || c.parameter_locks.group_count() != 0U || c.structural_locks.size() != 0U || !c.allowed_node_prefixes.empty())) { return fail("AM-010 baseline has no lock or operator-family restrictions"); }
    const auto calculated = core::hex_u64(core::fnv1a64(payload(m)));
    if (!m.identity.empty() && m.identity != calculated) { return fail("manifest identity differs from complete semantic payload"); }
    m.identity = calculated;
    return core::Result<void, QuarryError>::success();
}
std::filesystem::path checkpoint_path(const std::filesystem::path& manifest) { auto result = manifest; result += ".checkpoint"; return result; }
core::Result<void, QuarryError> write_atomic(const std::filesystem::path& path, const std::string_view text) {
    std::error_code ec;
    if (!path.parent_path().empty()) { std::filesystem::create_directories(path.parent_path(), ec); }
    if (ec) { return core::Result<void, QuarryError>::failure({QuarryErrorCode::io_error, "cannot create discovery directory"}); }
    auto temporary = path; temporary += ".pending";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) { return core::Result<void, QuarryError>::failure({QuarryErrorCode::io_error, "cannot create discovery staging file"}); }
        out.write(text.data(), static_cast<std::streamsize>(text.size())); out.flush();
        if (!out) { return core::Result<void, QuarryError>::failure({QuarryErrorCode::io_error, "cannot flush complete discovery checkpoint"}); }
    }
#if defined(_WIN32)
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return core::Result<void, QuarryError>::failure({QuarryErrorCode::io_error, "cannot atomically replace discovery checkpoint"});
    }
#else
    std::filesystem::rename(temporary, path, ec);
    if (ec) { return core::Result<void, QuarryError>::failure({QuarryErrorCode::io_error, "cannot atomically replace discovery checkpoint"}); }
#endif
    return core::Result<void, QuarryError>::success();
}
}  // namespace discovery_detail

core::Result<DiscoveryManifest, QuarryError> make_discovery_manifest(std::vector<core::Recipe> founders, DiscoveryConfig config) {
    std::sort(config.families.begin(), config.families.end()); std::sort(config.allowed_node_prefixes.begin(), config.allowed_node_prefixes.end());
    DiscoveryManifest m;
    m.source_identity = discovery_source_identity(); m.catalog_identity = discovery_detail::catalog_identity();
    m.config = std::move(config); m.founders = std::move(founders);
    auto validation = discovery_detail::validate_manifest(m);
    if (validation.is_error()) { return core::Result<DiscoveryManifest, QuarryError>::failure(validation.error()); }
    return core::Result<DiscoveryManifest, QuarryError>::success(std::move(m));
}
std::string serialize_discovery_manifest(const DiscoveryManifest& m) { return payload(m) + "identity " + m.identity + "\n"; }
core::Result<DiscoveryManifest, QuarryError> parse_discovery_manifest(const std::string_view text) {
    const auto local = core::validate_local_text(text, kMaximumManifestBytes, 512U * 1024U);
    if (local.is_error()) { return core::Result<DiscoveryManifest, QuarryError>::failure(error(local.error().message)); }
    const auto malformed = [] { return core::Result<DiscoveryManifest, QuarryError>::failure(error("malformed or noncanonical discovery manifest")); };
    Reader r(text); DiscoveryManifest m; auto& c = m.config;
    unsigned int adaptive = 0U; std::string strategy;
    if (!r.label("ARTMINER_DISCOVERY") || !r.value(m.version) || !r.label("descriptor") || !r.value(m.descriptor_version) ||
        !r.label("source") || !r.value(m.source_identity) || !r.label("catalog") || !r.value(m.catalog_identity) ||
        !r.label("seed") || !r.value(c.root_seed) || !r.label("budget") || !r.values(c.candidate_count, c.generation_size) ||
        !r.label("render") || !r.values(c.render_width, c.render_height) || !r.label("animation") || !r.values(c.animation.first_tick, c.animation.frame_count, c.animation.tick_stride) ||
        !r.label("radius") || !r.values(c.mutation_strength, c.exploration, adaptive) || adaptive > 1U ||
        !r.label("strategy") || !r.value(strategy) || (strategy != "archive" && strategy != "quarry")) { return malformed(); }
    c.adaptive_radius = adaptive != 0U; c.strategy = strategy == "archive" ? DiscoveryStrategy::quality_diversity : DiscoveryStrategy::quarry_baseline;
    std::size_t count = 0U;
    if (!r.label("families") || !r.value(count) || count == 0U || count > 4U) { return malformed(); }
    c.families.clear();
    for (std::size_t i = 0U; i < count; ++i) {
        std::string name; if (!r.value(name)) { return malformed(); }
        if (name == "parameters") { c.families.push_back(DiscoveryMutationFamily::parameters); }
        else if (name == "seed") { c.families.push_back(DiscoveryMutationFamily::seed); }
        else if (name == "topology") { c.families.push_back(DiscoveryMutationFamily::topology); }
        else if (name == "crossover") { c.families.push_back(DiscoveryMutationFamily::crossover); }
        else { return malformed(); }
    }
    if (!r.label("prefixes") || !r.value(count) || count > 32U) { return malformed(); }
    for (std::size_t i = 0U; i < count; ++i) { std::string prefix; if (!r.value(prefix)) { return malformed(); } c.allowed_node_prefixes.push_back(std::move(prefix)); }
    std::string parameter_locks, structural_locks, limits;
    if (!r.label("parameter-locks") || !r.value(parameter_locks) || !r.label("structural-locks") || !r.value(structural_locks) ||
        !r.label("topology") || !r.values(c.topology_operator_version, c.topology_budget, limits)) { return malformed(); }
    auto p = discovery_detail::parse_parameter_locks(parameter_locks); auto s = core::parse_structural_locks(structural_locks); auto l = core::parse_topology_limits(limits);
    if (p.is_error() || s.is_error() || l.is_error()) { return malformed(); }
    c.parameter_locks = std::move(p).value(); c.structural_locks = std::move(s).value(); c.topology_limits = std::move(l).value();
    if (!r.label("axes") || !r.value(count) || count == 0U || count > 3U) { return malformed(); }
    c.axes.clear();
    for (std::size_t i = 0U; i < count; ++i) { DiscoveryAxis axis; if (!r.values(axis.descriptor, axis.minimum, axis.maximum, axis.bins)) { return malformed(); } c.axes.push_back(std::move(axis)); }
    if (!r.label("constraints") || !r.value(count) || count > 16U) { return malformed(); }
    for (std::size_t i = 0U; i < count; ++i) { DiscoveryConstraint item; if (!r.values(item.descriptor, item.minimum, item.maximum)) { return malformed(); } c.constraints.push_back(std::move(item)); }
    if (!r.label("objectives") || !r.value(count) || count > 4U) { return malformed(); }
    c.objectives.clear();
    for (std::size_t i = 0U; i < count; ++i) { DiscoveryObjective item; unsigned int maximize = 0U; if (!r.values(item.descriptor, maximize) || maximize > 1U) { return malformed(); } item.maximize = maximize != 0U; c.objectives.push_back(std::move(item)); }
    if (!r.label("archive") || !r.values(c.elites_per_bin, c.duplicate_descriptor_distance, c.duplicate_image_distance) ||
        !r.label("founders") || !r.value(count) || count == 0U || count > 32U) { return malformed(); }
    for (std::size_t i = 0U; i < count; ++i) {
        std::string recipe_text; if (!r.value(recipe_text) || recipe_text.size() > kMaximumDiscoveryRecipeBytes) { return malformed(); }
        auto recipe = core::parse_recipe(recipe_text); if (recipe.is_error()) { return malformed(); } m.founders.push_back(std::move(recipe).value());
    }
    if (!r.label("identity") || !r.value(m.identity) || !r.done()) { return malformed(); }
    auto validation = discovery_detail::validate_manifest(m);
    if (validation.is_error()) { return core::Result<DiscoveryManifest, QuarryError>::failure(validation.error()); }
    if (serialize_discovery_manifest(m) != text) { return malformed(); }
    return core::Result<DiscoveryManifest, QuarryError>::success(std::move(m));
}
core::Result<void, QuarryError> write_discovery_manifest(const std::filesystem::path& path, const DiscoveryManifest& manifest) {
    auto copy = manifest; auto validation = discovery_detail::validate_manifest(copy); if (validation.is_error()) { return validation; }
    const std::string text = serialize_discovery_manifest(copy);
    std::error_code ec; const bool exists = std::filesystem::exists(path, ec);
    if (ec) { return core::Result<void, QuarryError>::failure({QuarryErrorCode::io_error, "cannot inspect manifest destination"}); }
    if (exists) {
        auto old = core::read_local_text_file(path, kMaximumManifestBytes, 512U * 1024U);
        if (old.is_error() || old.value() != text) { return core::Result<void, QuarryError>::failure({QuarryErrorCode::io_error, "manifest destination exists with different content"}); }
        return core::Result<void, QuarryError>::success();
    }
    return discovery_detail::write_atomic(path, text);
}
core::Result<DiscoveryManifest, QuarryError> read_discovery_manifest(const std::filesystem::path& path) {
    auto text = core::read_local_text_file(path, kMaximumManifestBytes, 512U * 1024U);
    if (text.is_error()) { return core::Result<DiscoveryManifest, QuarryError>::failure({QuarryErrorCode::io_error, text.error().message}); }
    return parse_discovery_manifest(text.value());
}
}  // namespace artminer::quarry
