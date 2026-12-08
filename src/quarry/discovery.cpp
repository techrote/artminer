#include "quarry/discovery_internal.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <new>
#include <set>
#include <sstream>
#include <thread>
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
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
#include "core/hash.hpp"
#include "core/local_text.hpp"
#include "core/prng.hpp"
#include "core/topology_lineage.hpp"
#include "nodes/material_evaluator.hpp"

namespace artminer::quarry {
namespace {
constexpr core::u64 kDiscoverySeedDomain = 0x414d444953434f31ULL;
constexpr core::u64 kQuarrySeedDomain = 0x514152525943414eULL;
constexpr std::size_t kMaximumPopulationRecipeBytes = 16U * 1024U * 1024U;
constexpr core::u64 kConcurrentEvaluationBudget = 192ULL * 1024ULL * 1024ULL;

class JobLease final {
public:
    explicit JobLease(const std::filesystem::path& manifest) {
        auto path = manifest; path += ".lock";
#if defined(_WIN32)
        handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0U, nullptr, OPEN_ALWAYS,
            FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
#else
        handle_ = ::open(path.c_str(), O_CREAT | O_RDWR, 0600);
        if (handle_ >= 0 && ::flock(handle_, LOCK_EX | LOCK_NB) != 0) { ::close(handle_); handle_ = -1; }
#endif
    }
    ~JobLease() {
#if defined(_WIN32)
        if (handle_ != INVALID_HANDLE_VALUE) { CloseHandle(handle_); }
#else
        if (handle_ >= 0) { static_cast<void>(::flock(handle_, LOCK_UN)); ::close(handle_); }
#endif
    }
    JobLease(const JobLease&) = delete;
    JobLease& operator=(const JobLease&) = delete;
    [[nodiscard]] bool acquired() const noexcept {
#if defined(_WIN32)
        return handle_ != INVALID_HANDLE_VALUE;
#else
        return handle_ >= 0;
#endif
    }
private:
#if defined(_WIN32)
    HANDLE handle_{INVALID_HANDLE_VALUE};
#else
    int handle_{-1};
#endif
};
void metadata(core::Recipe& recipe, const std::string& key, const std::string& value) {
    auto found = std::find_if(recipe.metadata.begin(), recipe.metadata.end(), [&](const auto& item) { return item.key == key; });
    if (found == recipe.metadata.end()) { recipe.metadata.push_back({key, value}); }
    else { found->value = value; }
}
bool allowed(const DiscoveryConfig& config, const std::string_view type) {
    return config.allowed_node_prefixes.empty() || std::any_of(config.allowed_node_prefixes.begin(), config.allowed_node_prefixes.end(),
        [&](const auto& prefix) { return type.starts_with(prefix); });
}
core::ParameterLocks effective_parameter_locks(const DiscoveryConfig& config, const core::Recipe& recipe) {
    auto locks = config.parameter_locks;
    for (const auto& node : recipe.nodes) {
        if (!allowed(config, node.type_id)) {
            for (const auto& parameter : node.parameters) { locks.set_parameter(node.id, parameter.name, true); }
        }
    }
    return locks;
}
core::StructuralLocks effective_structural_locks(const DiscoveryConfig& config, const core::Recipe& recipe) {
    auto locks = config.structural_locks;
    for (const auto& node : recipe.nodes) {
        const auto* info = core::builtin_node_registry().find(node.type_id);
        bool parameter_locked = false;
        if (info != nullptr) {
            for (const auto& parameter : info->parameters) { parameter_locked = parameter_locked || config.parameter_locks.locked(node.id, parameter); }
        }
        if (!allowed(config, node.type_id) || parameter_locked) { locks.set_node(node.id, true); }
    }
    return locks;
}
core::Recipe sampled_recipe(const DiscoveryManifest& manifest, const core::Recipe& original) {
    auto recipe = original;
    recipe.render.width = manifest.config.render_width;
    recipe.render.height = manifest.config.render_height;
    return recipe;
}
std::string candidate_identity(const DiscoveryManifest& manifest, const DiscoveryCandidate& candidate) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17) << "artminer-discovery-candidate-v1\n" << manifest.identity << '\n'
        << candidate.index << ' ' << candidate.generation << ' ' << candidate.operation << ' '
        << candidate.operation_seed << ' ' << candidate.mutation_strength << '\n' << candidate.recipe_fingerprint << '\n';
    for (std::size_t i = 0U; i < candidate.parent_indices.size(); ++i) {
        out << candidate.parent_indices[i] << ' ' << candidate.parent_fingerprints[i] << '\n';
    }
    return core::hex_u64(core::fnv1a64(out.str()));
}
std::vector<core::u32> frontier(const DiscoverySnapshot& snapshot) {
    std::vector<core::u32> result;
    for (const auto& cell : snapshot.cells) { result.insert(result.end(), cell.elite_indices.begin(), cell.elite_indices.end()); }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}
double radius(const DiscoveryManifest& manifest, const DiscoverySnapshot& snapshot) {
    const auto& config = manifest.config;
    if (!config.adaptive_radius || config.mutation_strength == 0.0 || snapshot.candidates.size() <= manifest.founders.size()) { return config.mutation_strength; }
    const std::size_t count = (std::min)(static_cast<std::size_t>(config.generation_size), snapshot.candidates.size() - manifest.founders.size());
    std::size_t admissions = 0U;
    for (std::size_t i = snapshot.candidates.size() - count; i < snapshot.candidates.size(); ++i) {
        admissions += snapshot.candidates[i].admitted ? 1U : 0U;
    }
    const double rate = static_cast<double>(admissions) / static_cast<double>(count);
    const double factor = rate < 0.15 ? 1.5 : (rate > 0.5 ? 0.7 : 1.0);
    return (std::clamp)(config.mutation_strength * factor, 0.001, 1.0);
}

// All parent selection and mutation happens against the immutable prior epoch.
DiscoveryCandidate plan_candidate(const DiscoveryManifest& manifest, const DiscoverySnapshot& prior, const core::u32 index) {
    DiscoveryCandidate candidate;
    candidate.index = index;
    const auto& config = manifest.config;
    const auto founder_count = static_cast<core::u32>(manifest.founders.size());
    if (index < founder_count) {
        candidate.operation = "founder";
        candidate.recipe = manifest.founders[index];
    } else {
        candidate.generation = 1U + (index - founder_count) / config.generation_size;
        candidate.operation_seed = core::derive_seed(config.root_seed, core::splitmix64(kDiscoverySeedDomain ^ index));
        candidate.mutation_strength = radius(manifest, prior);
        core::Pcg32 random(candidate.operation_seed, kDiscoverySeedDomain);
        auto available = frontier(prior);
        const bool explore = available.empty() || static_cast<double>(random.next_u32()) / 4294967296.0 < config.exploration;
        core::u32 parent_index = explore ? random.next_u32() % founder_count : available[random.next_u32() % available.size()];
        auto family = config.families[random.next_u32() % config.families.size()];
        if (config.strategy == DiscoveryStrategy::quarry_baseline) {
            parent_index = (index - founder_count) % founder_count;
            const core::u64 ordinal = (index - founder_count) / founder_count;
            candidate.operation_seed = core::derive_seed(config.root_seed, core::splitmix64(kQuarrySeedDomain ^ ordinal));
            candidate.mutation_strength = config.mutation_strength;
            family = DiscoveryMutationFamily::parameters;
        }
        const core::Recipe& parent = prior.candidates[parent_index].recipe;
        candidate.parent_indices.push_back(parent_index);
        candidate.parent_fingerprints.push_back(core::semantic_fingerprint(parent));
        candidate.recipe = parent;
        candidate.operation = std::string(to_string(family));
        const auto locks = effective_parameter_locks(config, parent);
        const auto reject = [&](const std::string& reason) { candidate.disposition = "mutation-rejected: " + reason; };
        if (config.strategy == DiscoveryStrategy::quarry_baseline) {
            auto baseline = make_job_manifest(parent, config.root_seed, config.candidate_count,
                config.render_width, config.render_height, config.mutation_strength, {"entropy"}, config.animation);
            if (baseline.is_error()) { reject(baseline.error().message); }
            else {
                auto child = reconstruct_candidate_recipe(baseline.value(), (index - founder_count) / founder_count);
                if (child.is_error()) { reject(child.error().message); }
                else {
                    candidate.recipe = std::move(child).value();
                    candidate.recipe.render = parent.render;
                    candidate.lineage_record = core::serialize_lineage_record(core::make_parameter_mutation_lineage_record(
                        candidate.recipe, parent, candidate.operation_seed, core::kParameterMutationOperatorVersion,
                        candidate.mutation_strength, {}));
                }
            }
        } else if (family == DiscoveryMutationFamily::parameters) {
            auto child = core::mutate_recipe_parameters(parent, candidate.operation_seed, core::kParameterMutationOperatorVersion,
                candidate.mutation_strength, locks);
            if (child.is_error()) { reject(child.error().message); }
            else {
                candidate.recipe = std::move(child).value();
                candidate.lineage_record = core::serialize_lineage_record(core::make_parameter_mutation_lineage_record(candidate.recipe,
                    parent, candidate.operation_seed, core::kParameterMutationOperatorVersion, candidate.mutation_strength, locks));
            }
        } else if (family == DiscoveryMutationFamily::seed) {
            auto child = core::make_seed_variant(parent, candidate.operation_seed);
            if (child.is_error()) { reject(child.error().message); }
            else {
                candidate.recipe = std::move(child).value();
                candidate.lineage_record = core::serialize_lineage_record(core::make_seed_variant_lineage_record(candidate.recipe, parent, candidate.operation_seed));
            }
        } else if (family == DiscoveryMutationFamily::topology) {
            core::TopologyMutationOptions options;
            options.seed = candidate.operation_seed;
            options.operator_version = config.topology_operator_version;
            options.budget = config.topology_budget;
            options.limits = config.topology_limits;
            auto child = core::mutate_recipe_topology(parent, options, effective_structural_locks(config, parent));
            if (child.is_error()) { reject(child.error().message); }
            else {
                bool legal = true;
                for (const auto& node : child.value().recipe.nodes) {
                    const auto previous = std::find_if(parent.nodes.begin(), parent.nodes.end(), [&](const auto& n) { return n.id == node.id; });
                    if ((previous == parent.nodes.end() || previous->type_id != node.type_id) && !allowed(config, node.type_id)) { legal = false; }
                }
                if (!legal) { reject("topology edit introduced a disallowed operator family"); }
                else {
                    candidate.recipe = std::move(child).value().recipe;
                    auto lineage = core::topology_lineage_record_from_recipe(candidate.recipe);
                    if (lineage.is_error()) { reject(lineage.error().message); }
                    else { candidate.lineage_record = core::serialize_topology_lineage_record(lineage.value()); }
                }
            }
        } else {
            for (core::u32 i = 0U; i < founder_count; ++i) { available.push_back(i); }
            std::sort(available.begin(), available.end());
            available.erase(std::unique(available.begin(), available.end()), available.end());
            const core::u32 second_index = available[random.next_u32() % available.size()];
            const core::Recipe& second = prior.candidates[second_index].recipe;
            candidate.parent_indices.push_back(second_index);
            candidate.parent_fingerprints.push_back(core::semantic_fingerprint(second));
            auto child = core::crossover_recipes(parent, second, candidate.operation_seed, core::kCrossoverOperatorVersion, locks);
            if (child.is_error()) { reject(child.error().message); }
            else {
                candidate.recipe = std::move(child).value();
                candidate.lineage_record = core::serialize_lineage_record(core::make_crossover_lineage_record(candidate.recipe,
                    parent, second, candidate.operation_seed, core::kCrossoverOperatorVersion, locks));
            }
        }
    }
    metadata(candidate.recipe, "discovery.manifest", manifest.identity);
    metadata(candidate.recipe, "discovery.index", std::to_string(index));
    metadata(candidate.recipe, "discovery.operation", candidate.operation);
    metadata(candidate.recipe, "discovery.source", manifest.source_identity);
    candidate.recipe_fingerprint = core::semantic_fingerprint(candidate.recipe);
    candidate.render_fingerprint = core::semantic_fingerprint(sampled_recipe(manifest, candidate.recipe));
    candidate.candidate_id = candidate_identity(manifest, candidate);
    if (core::serialize_recipe_canonical(candidate.recipe).size() > kMaximumDiscoveryRecipeBytes) {
        candidate.disposition = "mutation-rejected: candidate exceeds recipe text budget";
    }
    return candidate;
}

std::array<core::u8, 192U> signature(const nodes::Image& image) {
    std::array<core::u8, 192U> result{};
    for (std::size_t by = 0U; by < 8U; ++by) {
        for (std::size_t bx = 0U; bx < 8U; ++bx) {
            std::array<core::u64, 3U> sums{};
            core::u64 count = 0U;
            for (std::size_t y = by * image.height / 8U; y < (by + 1U) * image.height / 8U; ++y) {
                for (std::size_t x = bx * image.width / 8U; x < (bx + 1U) * image.width / 8U; ++x) {
                    const std::size_t offset = (y * image.width + x) * 4U;
                    for (std::size_t channel = 0U; channel < 3U; ++channel) {
                        sums[channel] += (static_cast<unsigned int>(image.rgba[offset + channel]) * image.rgba[offset + 3U] + 127U) / 255U;
                    }
                    ++count;
                }
            }
            if (count != 0U) {
                for (std::size_t channel = 0U; channel < 3U; ++channel) {
                    result[(by * 8U + bx) * 3U + channel] = static_cast<core::u8>((sums[channel] + count / 2U) / count);
                }
            }
        }
    }
    return result;
}
void evaluate(const DiscoveryManifest& manifest, DiscoveryCandidate& candidate) {
    if (!candidate.disposition.empty()) { return; }
    const auto recipe = sampled_recipe(manifest, candidate.recipe);
    std::vector<nodes::Image> frames;
    try {
        for (core::u32 frame = 0U; frame < manifest.config.animation.frame_count; ++frame) {
            const auto tick = manifest.config.animation.first_tick + static_cast<core::u64>(frame) * manifest.config.animation.tick_stride;
            ++candidate.render_attempts;
            auto rendered = manifest.config.animation.frame_count == 1U && tick == 0U ?
                nodes::render_workflow_reference(recipe) : nodes::render_workflow_tick_reference(recipe, tick);
            if (rendered.is_error()) { candidate.disposition = "render-rejected: " + rendered.error().message; return; }
            frames.push_back(std::move(rendered).value());
        }
        auto descriptors = compute_discovery_descriptors(frames);
        if (descriptors.is_error()) { candidate.disposition = "render-rejected: " + descriptors.error().message; return; }
        candidate.descriptors = std::move(descriptors).value();
        candidate.image_signature = signature(frames.front());
        candidate.pixel_fingerprint = discovery_pixel_fingerprint(frames);
        candidate.rendered = true;
    } catch (const std::bad_alloc&) {
        candidate.descriptors.clear(); candidate.pixel_fingerprint.clear(); candidate.image_signature.fill(0U);
        candidate.disposition = "render-rejected: evaluator allocation failed within bounded discovery task";
    } catch (const std::exception& exception) {
        candidate.descriptors.clear(); candidate.pixel_fingerprint.clear(); candidate.image_signature.fill(0U);
        candidate.disposition = "render-rejected: " + std::string(exception.what());
    }
}
double descriptor_distance(const DiscoveryCandidate& a, const DiscoveryCandidate& b) {
    double sum = 0.0;
    for (std::size_t i = 0U; i < a.descriptors.size(); ++i) {
        double difference = std::abs(a.descriptors[i].value - b.descriptors[i].value);
        if (a.descriptors[i].name == "orientation") { difference = 2.0 * (std::min)(difference, 1.0 - difference); }
        sum += difference * difference;
    }
    return a.descriptors.empty() ? 0.0 : std::sqrt(sum / static_cast<double>(a.descriptors.size()));
}
double image_distance(const DiscoveryCandidate& a, const DiscoveryCandidate& b) {
    unsigned int sum = 0U;
    for (std::size_t i = 0U; i < a.image_signature.size(); ++i) {
        sum += static_cast<unsigned int>(std::abs(static_cast<int>(a.image_signature[i]) - b.image_signature[i]));
    }
    return static_cast<double>(sum) / (255.0 * static_cast<double>(a.image_signature.size()));
}
std::map<std::string, std::size_t> topology_features(const core::Recipe& recipe) {
    std::map<std::string, std::size_t> result;
    std::map<std::string, std::string> types;
    for (const auto& node : recipe.nodes) { ++result["node:" + node.type_id]; types[node.id] = node.type_id; }
    for (const auto& edge : recipe.edges) { ++result["edge:" + types[edge.from_node] + "." + edge.from_port + ">" + types[edge.to_node] + "." + edge.to_port]; }
    return result;
}
double topology_distance(const core::Recipe& a, const core::Recipe& b) {
    const auto left = topology_features(a), right = topology_features(b);
    std::size_t intersection = 0U, total = 0U;
    for (const auto& [key, count] : left) {
        const auto found = right.find(key);
        const std::size_t other = found == right.end() ? 0U : found->second;
        intersection += (std::min)(count, other); total += (std::max)(count, other);
    }
    for (const auto& [key, count] : right) { if (!left.contains(key)) { total += count; } }
    return total == 0U ? 0.0 : 1.0 - static_cast<double>(intersection) / static_cast<double>(total);
}
double spread_distance(const DiscoveryCandidate& a, const DiscoveryCandidate& b) {
    const double descriptor = descriptor_distance(a, b), topology = topology_distance(a.recipe, b.recipe);
    return std::sqrt(0.85 * descriptor * descriptor + 0.15 * topology * topology);
}
bool dominates(const DiscoveryConfig& config, const DiscoveryCandidate& a, const DiscoveryCandidate& b) {
    bool strictly = false;
    for (const auto& objective : config.objectives) {
        const double left = *discovery_descriptor_value(a.descriptors, objective.descriptor);
        const double right = *discovery_descriptor_value(b.descriptors, objective.descriptor);
        if (objective.maximize ? left < right : left > right) { return false; }
        strictly = strictly || (objective.maximize ? left > right : left < right);
    }
    return strictly;
}

void admit_last(const DiscoveryManifest& manifest, DiscoverySnapshot& snapshot) {
    auto& candidate = snapshot.candidates.back();
    const auto& config = manifest.config;
    snapshot.render_count += candidate.render_attempts;
    candidate.admitted = false; candidate.duplicate_of.reset(); candidate.bin_coordinates.clear();
    const auto reject = [&](const std::string& disposition) { candidate.disposition = disposition; ++snapshot.rejected_count; };
    if (!candidate.rendered) { ++snapshot.rejected_count; return; }
    bool unique = true;
    for (std::size_t i = 0U; i + 1U < snapshot.candidates.size(); ++i) {
        if (snapshot.candidates[i].rendered && snapshot.candidates[i].pixel_fingerprint == candidate.pixel_fingerprint) { unique = false; break; }
    }
    snapshot.unique_pixel_count += unique ? 1U : 0U;
    for (const auto& constraint : config.constraints) {
        const double value = *discovery_descriptor_value(candidate.descriptors, constraint.descriptor);
        if (value < constraint.minimum || value > constraint.maximum) { reject("constraint: " + constraint.descriptor); return; }
    }
    core::u32 flat = 0U, stride = 1U;
    for (const auto& axis : config.axes) {
        const double value = *discovery_descriptor_value(candidate.descriptors, axis.descriptor);
        if (value < axis.minimum || value > axis.maximum) { candidate.bin_coordinates.clear(); reject("outside-axis: " + axis.descriptor); return; }
        const auto coordinate = (std::min)(axis.bins - 1U, static_cast<core::u32>((value - axis.minimum) / (axis.maximum - axis.minimum) * axis.bins));
        candidate.bin_coordinates.push_back(coordinate); flat += stride * coordinate; stride *= axis.bins;
    }
    for (std::size_t i = 0U; i + 1U < snapshot.candidates.size(); ++i) {
        const auto& other = snapshot.candidates[i];
        if (!other.rendered || other.bin_coordinates.size() != config.axes.size() || other.duplicate_of) { continue; }
        if (candidate.pixel_fingerprint == other.pixel_fingerprint ||
            (descriptor_distance(candidate, other) <= config.duplicate_descriptor_distance && image_distance(candidate, other) <= config.duplicate_image_distance)) {
            candidate.duplicate_of = static_cast<core::u32>(i); ++snapshot.duplicate_count; reject("near-duplicate"); return;
        }
    }
    auto cell = std::lower_bound(snapshot.cells.begin(), snapshot.cells.end(), flat, [](const auto& item, const auto value) { return item.flat_index < value; });
    if (cell == snapshot.cells.end() || cell->flat_index != flat) {
        cell = snapshot.cells.insert(cell, DiscoveryCell{flat, candidate.bin_coordinates, {}});
    }
    const auto previous = cell->elite_indices;
    for (const auto index : previous) {
        if (dominates(config, snapshot.candidates[index], candidate)) { reject("pareto-dominated"); return; }
    }
    std::vector<core::u32> proposed;
    for (const auto index : previous) { if (!dominates(config, candidate, snapshot.candidates[index])) { proposed.push_back(index); } }
    proposed.push_back(candidate.index);
    while (proposed.size() > config.elites_per_bin) {
        std::size_t remove = 0U;
        double least = (std::numeric_limits<double>::max)();
        for (std::size_t i = 0U; i < proposed.size(); ++i) {
            double nearest = (std::numeric_limits<double>::max)();
            for (std::size_t j = 0U; j < proposed.size(); ++j) {
                if (i != j) { nearest = (std::min)(nearest, spread_distance(snapshot.candidates[proposed[i]], snapshot.candidates[proposed[j]])); }
            }
            if (nearest < least || (nearest == least && proposed[i] > proposed[remove])) { least = nearest; remove = i; }
        }
        proposed.erase(proposed.begin() + static_cast<std::ptrdiff_t>(remove));
    }
    if (std::find(proposed.begin(), proposed.end(), candidate.index) == proposed.end()) { reject("archive-spread"); return; }
    std::sort(proposed.begin(), proposed.end());
    cell->elite_indices = std::move(proposed);
    candidate.admitted = true;
    candidate.disposition = cell->elite_indices.size() > previous.size() ? "archive-add" : "archive-replace";
}
std::string serialize_candidate(const DiscoveryCandidate& c) {
    std::ostringstream out; out.imbue(std::locale::classic()); out << std::setprecision(17);
    out << "candidate " << c.index << ' ' << c.generation << ' ' << std::quoted(c.candidate_id) << ' ' << c.operation << ' '
        << c.operation_seed << ' ' << c.mutation_strength << ' ' << c.render_attempts << ' ' << (c.rendered ? 1 : 0) << '\n';
    out << "parents " << c.parent_indices.size();
    for (std::size_t i = 0U; i < c.parent_indices.size(); ++i) { out << ' ' << c.parent_indices[i] << ' ' << std::quoted(c.parent_fingerprints[i]); }
    out << '\n' << "recipe " << std::quoted(core::serialize_recipe_canonical(c.recipe)) << '\n';
    out << "lineage " << std::quoted(c.lineage_record) << '\n';
    out << "identities " << std::quoted(c.recipe_fingerprint) << ' ' << std::quoted(c.render_fingerprint) << ' ' << std::quoted(c.pixel_fingerprint) << '\n';
    out << "descriptors " << c.descriptors.size();
    for (const auto& value : c.descriptors) { out << ' ' << value.name << ' ' << value.value; }
    out << '\n' << "signature";
    for (const auto value : c.image_signature) { out << ' ' << static_cast<unsigned int>(value); }
    out << '\n' << "coordinates " << c.bin_coordinates.size();
    for (const auto value : c.bin_coordinates) { out << ' ' << value; }
    out << '\n' << "admission " << (c.admitted ? 1 : 0) << ' ' << (c.duplicate_of ? static_cast<core::i64>(*c.duplicate_of) : -1) << ' '
        << std::quoted(c.disposition) << '\n';
    return out.str();
}
std::string serialize_checkpoint(const DiscoverySnapshot& snapshot) {
    std::string result = "ARTMINER_DISCOVERY_CHECKPOINT 1 " + snapshot.manifest_identity + "\ncount " + std::to_string(snapshot.candidates.size()) + "\n";
    for (const auto& candidate : snapshot.candidates) { result += serialize_candidate(candidate); }
    result += "checksum " + core::hex_u64(core::fnv1a64(result)) + "\n";
    return result;
}
class Reader final {
public:
    explicit Reader(const std::string_view text) : input_(std::string(text)) { input_.imbue(std::locale::classic()); }
    bool label(const std::string_view expected) { std::string token; return static_cast<bool>(input_ >> token) && token == expected; }
    template <typename T> bool value(T& target) {
        if constexpr (std::is_same_v<T, std::string>) { return static_cast<bool>(input_ >> std::quoted(target)); }
        else { return static_cast<bool>(input_ >> target); }
    }
    template <typename... T> bool values(T&... items) { return (value(items) && ...); }
    bool done() { input_ >> std::ws; return input_.eof(); }
private:
    std::istringstream input_;
};

core::Result<DiscoverySnapshot, QuarryError> parse_checkpoint(const DiscoveryManifest& manifest, const std::string_view text) {
    const auto corrupt = [](std::string message) { return core::Result<DiscoverySnapshot, QuarryError>::failure({QuarryErrorCode::checkpoint_corrupt, std::move(message)}); };
    const auto marker = text.rfind("checksum ");
    if (marker == std::string_view::npos || text.substr(marker) != "checksum " + core::hex_u64(core::fnv1a64(text.substr(0U, marker))) + "\n") { return corrupt("discovery checkpoint checksum mismatch"); }
    Reader r(text.substr(0U, marker)); DiscoverySnapshot result;
    core::u32 version = 0U; std::size_t count = 0U;
    if (!r.label("ARTMINER_DISCOVERY_CHECKPOINT") || !r.values(version, result.manifest_identity) || version != 1U ||
        !r.label("count") || !r.value(count) || count > manifest.config.candidate_count) { return corrupt("malformed discovery checkpoint header"); }
    if (result.manifest_identity != manifest.identity) { return core::Result<DiscoverySnapshot, QuarryError>::failure({QuarryErrorCode::checkpoint_incompatible, "checkpoint belongs to a different discovery manifest"}); }
    const std::size_t founders = manifest.founders.size();
    if (count != 0U && count != manifest.config.candidate_count && (count < founders || (count - founders) % manifest.config.generation_size != 0U)) { return corrupt("checkpoint is not a committed complete epoch"); }
    std::size_t population_bytes = 0U;
    result.candidates.reserve(count);
    for (std::size_t i = 0U; i < count; ++i) {
        DiscoveryCandidate c; unsigned int rendered = 0U;
        if (!r.label("candidate") || !r.values(c.index, c.generation, c.candidate_id, c.operation, c.operation_seed, c.mutation_strength, c.render_attempts, rendered) ||
            c.index != i || rendered > 1U || !std::isfinite(c.mutation_strength) || c.mutation_strength < 0.0 || c.mutation_strength > 1.0 ||
            c.render_attempts > manifest.config.animation.frame_count) { return corrupt("malformed candidate header or noncontiguous index"); }
        c.rendered = rendered != 0U;
        std::size_t parents = 0U;
        if (!r.label("parents") || !r.value(parents) || parents > 2U) { return corrupt("invalid ordered parent list"); }
        for (std::size_t j = 0U; j < parents; ++j) {
            core::u32 parent = 0U; std::string identity;
            if (!r.values(parent, identity) || parent >= i) { return corrupt("parent must precede its child"); }
            c.parent_indices.push_back(parent); c.parent_fingerprints.push_back(std::move(identity));
        }
        std::string recipe_text;
        if (!r.label("recipe") || !r.value(recipe_text) || recipe_text.size() > kMaximumDiscoveryRecipeBytes) { return corrupt("candidate recipe exceeds bounded checkpoint grammar"); }
        population_bytes += recipe_text.size();
        if (population_bytes > kMaximumPopulationRecipeBytes) { return corrupt("checkpoint recipe population exceeds 16 MiB"); }
        auto recipe = core::parse_recipe(recipe_text);
        if (recipe.is_error() || !core::validate_recipe(recipe.value()).empty()) { return corrupt("invalid candidate recipe in checkpoint"); }
        c.recipe = std::move(recipe).value();
        if (!r.label("lineage") || !r.value(c.lineage_record) || c.lineage_record.size() > 128U * 1024U ||
            !r.label("identities") || !r.values(c.recipe_fingerprint, c.render_fingerprint, c.pixel_fingerprint) ||
            c.recipe_fingerprint != core::semantic_fingerprint(c.recipe) ||
            c.render_fingerprint != core::semantic_fingerprint(sampled_recipe(manifest, c.recipe)) || c.candidate_id != candidate_identity(manifest, c)) { return corrupt("candidate semantic identity does not match its receipt"); }
        std::size_t metrics = 0U;
        if (!r.label("descriptors") || !r.value(metrics) || metrics != (c.rendered ? discovery_descriptor_catalog().size() : 0U)) { return corrupt("invalid candidate descriptor count"); }
        for (std::size_t j = 0U; j < metrics; ++j) {
            MetricValue descriptor;
            if (!r.values(descriptor.name, descriptor.value) || descriptor.name != discovery_descriptor_catalog()[j].name ||
                !std::isfinite(descriptor.value) || descriptor.value < 0.0 || descriptor.value > 1.0) { return corrupt("invalid normalized discovery descriptor"); }
            c.descriptors.push_back(std::move(descriptor));
        }
        if (!r.label("signature")) { return corrupt("missing image signature"); }
        for (auto& byte : c.image_signature) { unsigned int v = 0U; if (!r.value(v) || v > 255U) { return corrupt("invalid image signature byte"); } byte = static_cast<core::u8>(v); }
        std::size_t coordinates = 0U;
        if (!r.label("coordinates") || !r.value(coordinates) || coordinates > manifest.config.axes.size()) { return corrupt("invalid archive coordinates"); }
        for (std::size_t j = 0U; j < coordinates; ++j) { core::u32 v = 0U; if (!r.value(v) || v >= manifest.config.axes[j].bins) { return corrupt("archive coordinate out of bounds"); } c.bin_coordinates.push_back(v); }
        unsigned int admitted = 0U; core::i64 duplicate = -1;
        if (!r.label("admission") || !r.values(admitted, duplicate, c.disposition) || admitted > 1U || duplicate < -1 ||
            (duplicate >= 0 && static_cast<core::u64>(duplicate) >= i) || c.disposition.size() > 4096U) { return corrupt("invalid archive admission receipt"); }
        c.admitted = admitted != 0U;
        if (duplicate >= 0) { c.duplicate_of = static_cast<core::u32>(duplicate); }
        if (c.rendered && (c.pixel_fingerprint.size() != 16U || c.render_attempts != manifest.config.animation.frame_count)) { return corrupt("rendered candidate has incomplete pixel evidence"); }
        if (!c.rendered && (!c.pixel_fingerprint.empty() || (!c.disposition.starts_with("mutation-rejected:") && !c.disposition.starts_with("render-rejected:")))) { return corrupt("unrendered candidate has an invalid rejection receipt"); }
        const std::string receipt = serialize_candidate(c);
        result.candidates.push_back(std::move(c));
        admit_last(manifest, result);
        if (serialize_candidate(result.candidates.back()) != receipt) { return corrupt("archive admission does not reproduce from canonical receipt order"); }
    }
    if (!r.done() || serialize_checkpoint(result) != text) { return corrupt("checkpoint is not canonical or has trailing input"); }
    // Verify frontier selection and ordered provenance without trusting recipes alone.
    DiscoverySnapshot verified; verified.manifest_identity = manifest.identity;
    for (std::size_t begin = 0U; begin < result.candidates.size();) {
        const std::size_t end = (std::min)(result.candidates.size(), begin == 0U ? founders : begin + manifest.config.generation_size);
        for (std::size_t i = begin; i < end; ++i) {
            const auto planned = plan_candidate(manifest, verified, static_cast<core::u32>(i));
            const auto& actual = result.candidates[i];
            if (planned.candidate_id != actual.candidate_id || planned.lineage_record != actual.lineage_record ||
                core::serialize_recipe_canonical(planned.recipe) != core::serialize_recipe_canonical(actual.recipe) ||
                (!planned.disposition.empty() && planned.disposition != actual.disposition)) { return corrupt("candidate lineage/frontier does not replay from its ordered parents"); }
        }
        for (std::size_t i = begin; i < end; ++i) { verified.candidates.push_back(result.candidates[i]); admit_last(manifest, verified); }
        begin = end;
    }
    result.complete = count == manifest.config.candidate_count;
    return core::Result<DiscoverySnapshot, QuarryError>::success(std::move(result));
}
core::Result<DiscoverySnapshot, QuarryError> load_snapshot(const DiscoveryManifest& manifest, const std::filesystem::path& path) {
    const auto checkpoint = discovery_detail::checkpoint_path(path);
    std::error_code ec; const bool exists = std::filesystem::exists(checkpoint, ec);
    if (ec) { return core::Result<DiscoverySnapshot, QuarryError>::failure({QuarryErrorCode::io_error, "cannot inspect discovery checkpoint"}); }
    if (!exists) { DiscoverySnapshot empty; empty.manifest_identity = manifest.identity; return core::Result<DiscoverySnapshot, QuarryError>::success(std::move(empty)); }
    auto text = core::read_local_text_file(checkpoint, kMaximumDiscoveryReceiptBytes, 512U * 1024U);
    if (text.is_error()) { return core::Result<DiscoverySnapshot, QuarryError>::failure({QuarryErrorCode::checkpoint_corrupt, text.error().message}); }
    return parse_checkpoint(manifest, text.value());
}
core::Result<void, QuarryError> budget(const DiscoveryManifest& manifest, const core::u32 workers) {
    if (workers == 0U || workers > kMaximumDiscoveryWorkers) { return core::Result<void, QuarryError>::failure({QuarryErrorCode::resource_limit, "discovery workers must be 1..8"}); }
    std::size_t nodes = 0U; bool feedback = false;
    for (const auto& recipe : manifest.founders) {
        nodes = (std::max)(nodes, recipe.nodes.size());
        for (const auto& node : recipe.nodes) { feedback = feedback || core::builtin_node_registry().find(node.type_id)->state_class == core::NodeStateClass::state_boundary; }
    }
    if (std::find(manifest.config.families.begin(), manifest.config.families.end(), DiscoveryMutationFamily::topology) != manifest.config.families.end()) { nodes = manifest.config.topology_limits.max_nodes; }
    const core::u64 pixels = static_cast<core::u64>(manifest.config.render_width) * manifest.config.render_height;
    const core::u64 last_tick = manifest.config.animation.first_tick + static_cast<core::u64>(manifest.config.animation.frame_count - 1U) * manifest.config.animation.tick_stride;
    const core::u64 temporal_multiplier = feedback ? last_tick + 1U : 1U;
    const core::u64 per_worker = pixels * (32ULL * nodes * temporal_multiplier + 4ULL * manifest.config.animation.frame_count + 64ULL) + 16ULL * 1024ULL * 1024ULL;
    if (per_worker * workers > kConcurrentEvaluationBudget) {
        return core::Result<void, QuarryError>::failure({QuarryErrorCode::resource_limit, "discovery concurrent evaluator estimate exceeds 192 MiB; lower workers, dimensions, graph limits or feedback ticks"});
    }
    return core::Result<void, QuarryError>::success();
}
}  // namespace

std::string discovery_pixel_fingerprint(const std::vector<nodes::Image>& frames) {
    if (frames.empty()) { return {}; }
    std::string payload = "artminer-discovery-pixels-v1\n" + std::to_string(frames.size()) + "\n";
    for (const auto& frame : frames) { payload += std::to_string(frame.width) + " " + std::to_string(frame.height) + " " + nodes::image_fingerprint(frame) + "\n"; }
    return core::hex_u64(core::fnv1a64(payload));
}
DiscoveryProgress discovery_progress(const DiscoveryManifest& manifest, const DiscoverySnapshot& snapshot) {
    DiscoveryProgress progress;
    progress.committed = static_cast<core::u32>(snapshot.candidates.size()); progress.total = manifest.config.candidate_count;
    progress.render_count = snapshot.render_count; progress.occupied_bins = static_cast<core::u32>(snapshot.cells.size()); progress.total_bins = 1U;
    for (const auto& axis : manifest.config.axes) { progress.total_bins *= axis.bins; }
    for (const auto& cell : snapshot.cells) { progress.elite_count += static_cast<core::u32>(cell.elite_indices.size()); }
    progress.duplicate_count = snapshot.duplicate_count; progress.complete = snapshot.complete; progress.cancelled = snapshot.cancelled;
    return progress;
}
core::Result<DiscoverySnapshot, QuarryError> read_discovery_snapshot(const std::filesystem::path& path) {
    auto manifest = read_discovery_manifest(path);
    if (manifest.is_error()) { return core::Result<DiscoverySnapshot, QuarryError>::failure(manifest.error()); }
    return load_snapshot(manifest.value(), path);
}
core::Result<DiscoverySnapshot, QuarryError> run_discovery(const std::filesystem::path& path, const core::u32 workers,
    CancellationToken* cancellation, DiscoveryProgressCallback progress) {
    try {
    auto manifest_result = read_discovery_manifest(path);
    if (manifest_result.is_error()) { return core::Result<DiscoverySnapshot, QuarryError>::failure(manifest_result.error()); }
    const auto manifest = std::move(manifest_result).value();
    auto valid_budget = budget(manifest, workers);
    if (valid_budget.is_error()) { return core::Result<DiscoverySnapshot, QuarryError>::failure(valid_budget.error()); }
    JobLease lease(path);
    if (!lease.acquired()) { return core::Result<DiscoverySnapshot, QuarryError>::failure({QuarryErrorCode::io_error, "another writer owns this discovery job, or its lock cannot be opened"}); }
    auto loaded = load_snapshot(manifest, path);
    if (loaded.is_error()) { return loaded; }
    auto snapshot = std::move(loaded).value();
    if (snapshot.candidates.empty()) {
        auto initial = discovery_detail::write_atomic(discovery_detail::checkpoint_path(path), serialize_checkpoint(snapshot));
        if (initial.is_error()) { return core::Result<DiscoverySnapshot, QuarryError>::failure(initial.error()); }
    }
    if (progress) { progress(discovery_progress(manifest, snapshot)); }
    while (snapshot.candidates.size() < manifest.config.candidate_count) {
        if (cancellation != nullptr && cancellation->cancelled()) { snapshot.cancelled = true; break; }
        const auto begin = static_cast<core::u32>(snapshot.candidates.size());
        const auto end = (std::min)(manifest.config.candidate_count,
            begin == 0U ? static_cast<core::u32>(manifest.founders.size()) : begin + manifest.config.generation_size);
        std::vector<DiscoveryCandidate> tasks;
        for (core::u32 i = begin; i < end; ++i) { tasks.push_back(plan_candidate(manifest, snapshot, i)); }
        std::atomic<std::size_t> next{0U};
        {
            std::vector<std::jthread> threads;
            const auto active = (std::min)(static_cast<std::size_t>(workers), tasks.size());
            for (std::size_t i = 0U; i < active; ++i) {
                threads.emplace_back([&] {
                    for (;;) {
                        const std::size_t index = next.fetch_add(1U, std::memory_order_relaxed);
                        if (index >= tasks.size()) { break; }
                        evaluate(manifest, tasks[index]);
                    }
                });
            }
        }
        for (auto& candidate : tasks) { snapshot.candidates.push_back(std::move(candidate)); admit_last(manifest, snapshot); }
        std::size_t recipe_bytes = 0U;
        for (const auto& candidate : snapshot.candidates) { recipe_bytes += core::serialize_recipe_canonical(candidate.recipe).size(); }
        if (recipe_bytes > kMaximumPopulationRecipeBytes) { return core::Result<DiscoverySnapshot, QuarryError>::failure({QuarryErrorCode::resource_limit, "discovery embedded recipe population exceeds 16 MiB; previous checkpoint remains valid"}); }
        const std::string checkpoint = serialize_checkpoint(snapshot);
        if (checkpoint.size() > kMaximumDiscoveryReceiptBytes) { return core::Result<DiscoverySnapshot, QuarryError>::failure({QuarryErrorCode::resource_limit, "discovery checkpoint exceeds 64 MiB; previous checkpoint remains valid"}); }
        auto written = discovery_detail::write_atomic(discovery_detail::checkpoint_path(path), checkpoint);
        if (written.is_error()) { return core::Result<DiscoverySnapshot, QuarryError>::failure(written.error()); }
        snapshot.complete = snapshot.candidates.size() == manifest.config.candidate_count;
        if (progress) { progress(discovery_progress(manifest, snapshot)); }
    }
    snapshot.complete = snapshot.candidates.size() == manifest.config.candidate_count;
    if (snapshot.cancelled && progress) { progress(discovery_progress(manifest, snapshot)); }
    return core::Result<DiscoverySnapshot, QuarryError>::success(std::move(snapshot));
    } catch (const std::bad_alloc&) {
        return core::Result<DiscoverySnapshot, QuarryError>::failure({QuarryErrorCode::resource_limit, "discovery allocation failed; last complete checkpoint remains valid"});
    } catch (const std::exception& exception) {
        return core::Result<DiscoverySnapshot, QuarryError>::failure({QuarryErrorCode::io_error, std::string("discovery execution stopped: ") + exception.what()});
    }
}
core::Result<core::Recipe, QuarryError> replay_discovery_candidate(const DiscoveryManifest& manifest, const DiscoverySnapshot& snapshot, const core::u32 index) {
    const auto fail = [](std::string message) { return core::Result<core::Recipe, QuarryError>::failure({QuarryErrorCode::checkpoint_corrupt, std::move(message)}); };
    if (manifest.identity != snapshot.manifest_identity || index >= snapshot.candidates.size()) { return fail("candidate/manifest identity mismatch"); }
    const auto& candidate = snapshot.candidates[index];
    if (candidate.index != index || candidate.parent_indices.size() != candidate.parent_fingerprints.size() ||
        core::semantic_fingerprint(candidate.recipe) != candidate.recipe_fingerprint ||
        candidate.candidate_id != candidate_identity(manifest, candidate)) {
        return fail("candidate content does not match its semantic receipt");
    }
    if (candidate.operation == "founder") {
        if (index >= manifest.founders.size() || core::semantic_fingerprint(manifest.founders[index]) != candidate.recipe_fingerprint) { return fail("founder identity mismatch"); }
        return core::Result<core::Recipe, QuarryError>::success(candidate.recipe);
    }
    if (candidate.lineage_record.empty()) { return fail("rejected operation has no successful lineage to replay"); }
    if (candidate.parent_indices.empty() || candidate.parent_indices.size() > 2U || candidate.parent_indices.size() != candidate.parent_fingerprints.size()) { return fail("invalid parent list"); }
    for (std::size_t i = 0U; i < candidate.parent_indices.size(); ++i) {
        const auto parent = candidate.parent_indices[i];
        if (parent >= index || core::semantic_fingerprint(snapshot.candidates[parent].recipe) != candidate.parent_fingerprints[i]) { return fail("ordered parent semantic identity mismatch"); }
    }
    const auto& parent = snapshot.candidates[candidate.parent_indices[0U]].recipe;
    core::Recipe replayed;
    if (candidate.operation == "topology") {
        auto record = core::parse_topology_lineage_record(candidate.lineage_record);
        if (record.is_error()) { return fail(record.error().message); }
        auto result = core::replay_topology_lineage_record(record.value(), parent);
        if (result.is_error()) { return fail(result.error().message); }
        replayed = std::move(result).value();
    } else {
        auto record = core::parse_lineage_record(candidate.lineage_record);
        if (record.is_error()) { return fail(record.error().message); }
        const core::Recipe* second = candidate.parent_indices.size() == 2U ? &snapshot.candidates[candidate.parent_indices[1U]].recipe : nullptr;
        auto result = core::replay_lineage_record(record.value(), parent, second);
        if (result.is_error()) { return fail(result.error().message); }
        replayed = std::move(result).value();
    }
    if (core::semantic_fingerprint(replayed) != candidate.recipe_fingerprint) { return fail("lineage replay changed canonical editable recipe identity"); }
    replayed.metadata = candidate.recipe.metadata;
    return core::Result<core::Recipe, QuarryError>::success(std::move(replayed));
}
core::Result<nodes::Image, QuarryError> render_discovery_thumbnail(const DiscoveryManifest& manifest, const DiscoveryCandidate& candidate) {
    if (!candidate.rendered || core::semantic_fingerprint(candidate.recipe) != candidate.recipe_fingerprint ||
        candidate.render_fingerprint != core::semantic_fingerprint(sampled_recipe(manifest, candidate.recipe))) {
        return core::Result<nodes::Image, QuarryError>::failure({QuarryErrorCode::invalid_recipe, "thumbnail receipt is not a rendered matching recipe"});
    }
    const auto recipe = sampled_recipe(manifest, candidate.recipe);
    const auto tick = manifest.config.animation.first_tick;
    auto result = manifest.config.animation.frame_count == 1U && tick == 0U ? nodes::render_workflow_reference(recipe) : nodes::render_workflow_tick_reference(recipe, tick);
    if (result.is_error()) { return core::Result<nodes::Image, QuarryError>::failure({QuarryErrorCode::render_failed, result.error().message}); }
    return core::Result<nodes::Image, QuarryError>::success(std::move(result).value());
}
}  // namespace artminer::quarry
