#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "core/graph.hpp"
#include "core/recipe.hpp"
#include "core/specimen_browser.hpp"
#include "nodes/discovery_evaluator.hpp"
#include "nodes/material_evaluator.hpp"
#include "nodes/motion_evaluator.hpp"
#include "nodes/static_evaluator.hpp"

namespace {
using namespace artminer;
int failures = 0;
constexpr std::array<std::string_view, 4> types{
    "core.discovery.recursive_fold", "core.discovery.curl_transport",
    "core.discovery.colonization", "core.discovery.coupled_lattice"};
void expect(const bool result, const std::string_view message) {
    if (!result) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
core::NodeInstance default_node(const std::string_view id, const std::string_view type) {
    const auto* metadata = core::builtin_node_registry().find(type);
    expect(metadata != nullptr, "fixture metadata exists");
    if (metadata == nullptr) { return {}; }
    core::NodeInstance node;
    node.id = id; node.type_id = type; node.semantic_version = metadata->semantic_version;
    for (const auto& spec : metadata->parameters) { node.parameters.push_back({spec.name, spec.default_value}); }
    return node;
}
void set(core::NodeInstance& node, const std::string_view name, core::ParameterValue value) {
    const auto found = std::find_if(node.parameters.begin(), node.parameters.end(),
        [name](const core::ParameterAssignment& assignment) { return assignment.name == name; });
    expect(found != node.parameters.end(), "fixture parameter exists");
    if (found != node.parameters.end()) { found->value = std::move(value); }
}
core::Recipe fixture(const std::string_view type, const core::u32 width = 24U, const core::u32 height = 20U) {
    core::Recipe recipe;
    recipe.root_seed = 0x4453434f56455259ULL;
    recipe.render.width = width; recipe.render.height = height; recipe.render.quality = "reference";
    recipe.nodes.push_back(default_node("source", "core.noise.value"));
    set(recipe.nodes.back(), "frequency", 4.0);
    recipe.nodes.push_back(default_node("system", type));
    if (type == types[2]) {
        set(recipe.nodes.back(), "tick", core::i64{24});
        set(recipe.nodes.back(), "attractors", core::i64{64});
        set(recipe.nodes.back(), "max_nodes", core::i64{128});
    } else if (type == types[3]) {
        set(recipe.nodes.back(), "tick", core::i64{16});
        set(recipe.nodes.back(), "lattice_size", core::i64{16});
    }
    recipe.nodes.push_back(default_node("image", "core.image.from_scalar"));
    recipe.edges = {{"source", "value", "system", "source"}, {"system", "value", "image", "source"}};
    if (type == types[1]) {
        recipe.nodes.push_back(default_node("potential", "core.noise.gradient"));
        set(recipe.nodes.back(), "frequency", 2.5);
        recipe.edges.push_back({"potential", "value", "system", "potential"});
    }
    recipe.outputs.push_back({"main", "image", "value"});
    return recipe;
}
std::string hash(const core::Recipe& recipe) {
    const auto rendered = nodes::render_reference(recipe);
    expect(rendered.is_ok(), "canonical discovery fixture renders");
    if (rendered.is_error()) { std::cerr << rendered.error().message << '\n'; return {}; }
    return nodes::image_fingerprint(rendered.value());
}
void metadata_and_replay() {
    for (const auto type : types) {
        const auto* metadata = core::builtin_node_registry().find(type);
        expect(metadata != nullptr, "new operator is registered");
        if (metadata == nullptr) { continue; }
        expect(metadata->semantic_version == 1U && metadata->evaluators.cpu && !metadata->evaluators.gpu,
            "operator has v1 canonical CPU-only capability");
        expect(metadata->inputs.front().kind == core::DataKind::scalar_field && metadata->inputs.front().required,
            "operator composes through a required typed scalar source");
        auto recipe = fixture(type);
        expect(core::validate_recipe(recipe).empty(), "discovery graph validates");
        const std::string first = hash(recipe);
        expect(first == hash(recipe), "repeated evaluation has identical pixels");
        auto parsed = core::parse_recipe(core::serialize_recipe_canonical(recipe));
        expect(parsed.is_ok(), "discovery recipe parses after canonical serialization");
        if (parsed.is_ok()) {
            expect(core::semantic_fingerprint(parsed.value()) == core::semantic_fingerprint(recipe),
                "round-trip preserves semantic identity");
            expect(hash(parsed.value()) == first, "round-trip independently reproduces canonical pixels");
        }
        std::reverse(recipe.nodes.begin(), recipe.nodes.end()); std::reverse(recipe.edges.begin(), recipe.edges.end());
        expect(hash(recipe) == first, "storage order does not change evaluation");
        recipe.root_seed ^= 0x12345678ULL;
        expect(hash(recipe) != first, "seeded input or model-owned randomness affects representative output");
    }
}
void transport_identities() {
    auto transported = fixture(types[1], 16U, 16U);
    auto original = transported; original.edges[1].from_node = "source";
    set(transported.nodes[1], "mix", 0.0);
    expect(hash(transported) == hash(original), "zero deposition mix is exact identity");
    set(transported.nodes[1], "mix", 1.0); set(transported.nodes[1], "curl", 0.0); set(transported.nodes[1], "attraction", 0.0);
    expect(hash(transported) == hash(original), "zero velocity preserves the source");
    set(transported.nodes[1], "curl", 1.4); set(transported.nodes[1], "attraction", 0.7);
    std::vector<double> source(256U, 0.375), potential(256U, 0.5);
    auto field = nodes::evaluate_discovery_node(transported, transported.nodes[1], 16U, 16U, source, potential);
    expect(field.is_ok(), "direct bounded evaluator accepts valid scalar inputs");
    if (field.is_ok()) {
        for (const double value : field.value().values) {
            expect(std::abs(value - 0.375) < 1.0e-14, "constant scalar survives spatial transport");
        }
    }
}
void structural_invariants() {
    auto geometric = fixture(types[0], 16U, 16U);
    set(geometric.nodes[1], "source_coupling", 0.0);
    set(geometric.nodes[1], "texture", 0.0);
    set(geometric.nodes[1], "rotation", 0.0);
    const auto first = nodes::render_reference(geometric);
    geometric.root_seed ^= 0x5eedeedULL;
    expect(first.is_ok(), "pure recurrence renders");
    const auto second = nodes::render_reference(geometric);
    expect(first.is_ok() && second.is_ok() && first.value().rgba == second.value().rgba,
        "zero coupling and texture make geometry independent of source randomness");
    if (first.is_ok()) {
        const auto& pixels = first.value().rgba;
        for (std::size_t y = 0; y < 16U; ++y) {
            for (std::size_t x = 0; x < 16U; ++x) {
                expect(pixels[(y * 16U + x) * 4U] == pixels[(y * 16U + (15U - x)) * 4U],
                    "zero-angle fold has horizontal reflection symmetry");
                expect(pixels[(y * 16U + x) * 4U] == pixels[((15U - y) * 16U + x) * 4U],
                    "zero-angle fold has vertical reflection symmetry");
            }
        }
    }
    auto uniform = fixture(types[3], 16U, 16U);
    uniform.nodes[0] = default_node("source", "core.scalar.constant");
    set(uniform.nodes[0], "value", 0.4);
    set(uniform.nodes[1], "seed_noise", 0.0);
    for (core::u64 tick : {0ULL, 8ULL, 24ULL}) {
        auto rendered = nodes::render_animation_reference(uniform, tick);
        expect(rendered.is_ok(), "uniform lattice fixture renders");
        if (rendered.is_ok()) {
            const auto& pixels = rendered.value().rgba;
            for (std::size_t index = 4; index < pixels.size(); index += 4U) {
                expect(pixels[index] == pixels[0], "synchronous coupling preserves uniform state under uniform forcing");
            }
        }
    }
    auto legacy_source = fixture(types[3]);
    legacy_source.nodes[0] = default_node("source", "core.growth.reaction_diffusion");
    set(legacy_source.nodes[0], "tick", core::i64{5});
    const auto observed = nodes::discovery_recipe_at_tick(legacy_source, 24U, "main");
    expect(observed.is_ok(), "new systems may consume explicit legacy growth observations");
    if (observed.is_ok()) {
        const auto found = std::find_if(observed.value().nodes[0].parameters.begin(),
            observed.value().nodes[0].parameters.end(),
            [](const core::ParameterAssignment& value) { return value.name == "tick"; });
        expect(found != observed.value().nodes[0].parameters.end() &&
            std::get<core::i64>(found->value) == 5, "new observation tick does not reinterpret old growth tick semantics");
    }
}
void temporal_semantics() {
    for (const auto type : {types[2], types[3]}) {
        auto recipe = fixture(type);
        auto zero = nodes::render_animation_reference(recipe, 0U);
        nodes::FrameSnapshotCache cache(1U);
        auto evolved = nodes::render_animation_reference(recipe, 24U, "main", &cache);
        auto again = nodes::render_animation_reference(recipe, 24U, "main", &cache);
        auto earlier = nodes::render_animation_reference(recipe, 8U, "main", &cache);
        cache.clear();
        auto reset = nodes::render_animation_reference(recipe, 0U, "main", &cache);
        expect(zero.is_ok() && evolved.is_ok() && again.is_ok() && earlier.is_ok() && reset.is_ok(),
            "fixed-tick observations, cache eviction and reset execute");
        if (zero.is_ok() && evolved.is_ok() && again.is_ok() && reset.is_ok()) {
            expect(zero.value().rgba != evolved.value().rgba, "actual temporal evolution changes pixels");
            expect(evolved.value().rgba == again.value().rgba, "same tick replays exactly");
            expect(zero.value().rgba == reset.value().rgba, "reset reconstructs exact initial state");
            set(recipe.nodes[1], "tick", core::i64{24});
            const auto local = nodes::render_reference(recipe);
            expect(local.is_ok() && local.value().rgba == evolved.value().rgba,
                "execution-surface tick equals explicit node-local observation");
            auto workflow = nodes::render_workflow_tick_reference(recipe, 24U);
            expect(workflow.is_ok() && workflow.value().rgba == evolved.value().rgba,
                "common export workflow observes the exact same frame");
        }
        const auto excessive = nodes::render_animation_reference(recipe, 513U);
        expect(excessive.is_error() && excessive.error().code == nodes::MotionErrorCode::resource_limit,
            "temporal node hard tick ceiling is enforced");
        expect(nodes::render_workflow_tick_reference(recipe, 513U).is_error(),
            "common exporter cannot hide a tick failure behind a still fallback");
        recipe.nodes.push_back(default_node("delay", "core.state.delay.scalar"));
        recipe.edges[0].from_node = "delay"; recipe.edges[0].from_port = "previous";
        recipe.edges.push_back({"source", "value", "delay", "next"});
        auto mixed = nodes::render_animation_reference(recipe, 2U);
        expect(mixed.is_error() && mixed.error().code == nodes::MotionErrorCode::unsupported_node,
            "mixed delay and discovery temporal semantics are explicitly rejected");
    }
    auto recipe = fixture(types[0]);
    auto frame = nodes::render_animation_reference(recipe, 27U); auto still = nodes::render_reference(recipe);
    expect(frame.is_ok() && still.is_ok() && frame.value().rgba == still.value().rgba,
        "new static operators work in tick execution without invented motion");
}
void material_ticks() {
    auto recipe = fixture(types[2]);
    recipe.nodes.push_back(default_node("height", "core.material.height_from_image"));
    recipe.nodes.push_back(default_node("height-image", "core.material.height_image"));
    recipe.edges.push_back({"image", "value", "height", "source"});
    recipe.edges.push_back({"height", "height", "height-image", "height"});
    recipe.outputs.push_back({"material", "height-image", "value"});
    auto still = nodes::render_workflow_reference(recipe, "material");
    auto same_tick = nodes::render_workflow_tick_reference(recipe, 24U, "material");
    auto zero = nodes::render_workflow_tick_reference(recipe, 0U, "material");
    expect(still.is_ok() && same_tick.is_ok() && zero.is_ok(), "material conversion supports discovery fields");
    if (still.is_ok() && same_tick.is_ok() && zero.is_ok()) {
        expect(still.value().rgba == same_tick.value().rgba, "material still retains stored tick");
        expect(still.value().rgba != zero.value().rgba, "material tick zero explicitly observes initial state");
    }
    expect(nodes::render_workflow_tick_reference(recipe, 513U, "material").is_error(),
        "material source does not hide excessive tick through static fallback");
}
void mutation_locks_and_edges() {
    for (const auto type : types) {
        auto recipe = fixture(type, 8U, 8U);
        const auto* metadata = core::builtin_node_registry().find(type);
        if (metadata == nullptr) { continue; }
        core::ParameterLocks locks; locks.set_group("system", "observation", true);
        for (core::u64 seed = 0; seed < 8U; ++seed) {
            auto child = core::mutate_recipe_parameters(recipe, seed, core::kParameterMutationOperatorVersion, 0.4, locks);
            expect(child.is_ok(), "metadata-driven parameter mutation supports new systems");
            if (child.is_error()) { continue; }
            expect(core::validate_recipe(child.value()).empty(), "mutated system remains typed and valid");
            auto estimate = nodes::estimate_discovery_resources(child.value().nodes[1], 8U, 8U);
            if (estimate.is_ok()) { expect(!hash(child.value()).empty(), "admitted mutated system executes"); }
            for (const auto& spec : metadata->parameters) {
                if (spec.mutation.mutable_parameter && spec.mutation.group != "observation") { continue; }
                const auto original = std::find_if(recipe.nodes[1].parameters.begin(), recipe.nodes[1].parameters.end(),
                    [&](const core::ParameterAssignment& value) { return value.name == spec.name; });
                const auto changed = std::find_if(child.value().nodes[1].parameters.begin(), child.value().nodes[1].parameters.end(),
                    [&](const core::ParameterAssignment& value) { return value.name == spec.name; });
                expect(original != recipe.nodes[1].parameters.end() && changed != child.value().nodes[1].parameters.end() &&
                    original->value == changed->value, "locks and immutable tick/grid observation budgets are preserved");
            }
        }
        for (const auto& spec : metadata->parameters) {
            std::vector<core::ParameterValue> values;
            if (spec.domain.real_min) { values.emplace_back(*spec.domain.real_min); }
            if (spec.domain.real_max) { values.emplace_back(*spec.domain.real_max); }
            if (spec.domain.integer_min) { values.emplace_back(*spec.domain.integer_min); }
            if (spec.domain.integer_max) { values.emplace_back(*spec.domain.integer_max); }
            for (const auto& text : spec.domain.enum_values) { values.emplace_back(text); }
            for (const auto& value : values) {
                auto changed = recipe; set(changed.nodes[1], spec.name, value);
                expect(core::validate_recipe(changed).empty(), "declared parameter boundary is graph-valid");
                auto estimate = nodes::estimate_discovery_resources(changed.nodes[1], 8U, 8U);
                auto rendered = nodes::render_reference(changed);
                if (estimate.is_error()) {
                    expect(rendered.is_error() && rendered.error().code == nodes::EvaluationErrorCode::resource_limit,
                        "expensive legal edge is refused under explicit resource policy");
                } else { expect(rendered.is_ok(), "bounded edge value executes safely"); }
            }
        }
    }
}
void hostile_inputs_and_resources() {
    auto recipe = fixture(types[0]); recipe.edges[0].from_node = "system";
    const auto cyclic = core::validate_recipe(recipe);
    expect(std::any_of(cyclic.begin(), cyclic.end(), [](const core::ValidationError& value) {
        return value.code == core::ValidationErrorCode::cycle_detected;
    }), "recursive geometry does not authorize ordinary graph cycles");
    recipe = fixture(types[0]); recipe.nodes[0] = default_node("source", "core.palette.default");
    const auto wrong_kind = core::validate_recipe(recipe);
    expect(std::any_of(wrong_kind.begin(), wrong_kind.end(), [](const core::ValidationError& value) {
        return value.code == core::ValidationErrorCode::incompatible_port_kind;
    }), "palette cannot masquerade as scalar source");
    for (const auto type : types) {
        recipe = fixture(type, 8U, 8U);
        auto broken = recipe.nodes[1]; broken.semantic_version = 2U;
        expect(nodes::estimate_discovery_resources(broken, 8U, 8U).is_error(), "unsupported version fails");
        broken = recipe.nodes[1]; broken.parameters.erase(broken.parameters.begin());
        expect(nodes::estimate_discovery_resources(broken, 8U, 8U).is_error(), "missing parameter fails safely");
        broken = recipe.nodes[1]; broken.parameters.push_back(broken.parameters.front());
        expect(nodes::estimate_discovery_resources(broken, 8U, 8U).is_error(), "duplicate parameter fails safely");
        expect(nodes::estimate_discovery_resources(recipe.nodes[1], 0U, 8U).is_error(), "zero dimension fails");
        expect(nodes::estimate_discovery_resources(recipe.nodes[1], 65536U, 65536U).is_error(), "oversized raster fails before allocation");
        std::vector<double> field(64U, 0.5); field.front() = (std::numeric_limits<double>::quiet_NaN)();
        expect(nodes::evaluate_discovery_node(recipe, recipe.nodes[1], 8U, 8U, field, field).is_error(), "nonfinite input fails");
        field.assign(63U, 0.5);
        expect(nodes::evaluate_discovery_node(recipe, recipe.nodes[1], 8U, 8U, field, field).is_error(), "undersized span fails");
        if (type != types[1]) {
            field.assign(64U, 0.5);
            expect(nodes::evaluate_discovery_node(recipe, recipe.nodes[1], 8U, 8U, field, field).is_error(),
                "single-input operators reject unexpected potential spans instead of scanning unbounded extra input");
        }
        recipe.render.width = 1U; recipe.render.height = 1U;
        expect(!hash(recipe).empty(), "one-cell raster avoids division by zero");
    }
    recipe = fixture(types[1], 2048U, 2048U);
    auto refused = nodes::render_reference(recipe);
    expect(refused.is_error() && refused.error().code == nodes::EvaluationErrorCode::resource_limit,
        "transport work limit is enforced before source evaluation");
    recipe = fixture(types[0], 2048U, 2048U);
    set(recipe.nodes[1], "iterations", core::i64{24});
    for (const std::string id : {"second", "third"}) {
        auto node = recipe.nodes[1]; node.id = id; recipe.nodes.push_back(std::move(node));
    }
    recipe.edges[1].from_node = "third";
    recipe.edges.push_back({"system", "value", "second", "source"});
    recipe.edges.push_back({"second", "value", "third", "source"});
    refused = nodes::render_reference(recipe);
    expect(refused.is_error() && refused.error().message.find("combined discovery graph") != std::string::npos,
        "individually legal recurrences cannot evade the aggregate graph work limit");
    recipe = fixture(types[2], 1U, 1U);
    set(recipe.nodes[1], "tick", core::i64{0});
    set(recipe.nodes[1], "max_nodes", core::i64{16});
    set(recipe.nodes[1], "attractors", core::i64{512});
    const auto initialization = nodes::estimate_discovery_resources(recipe.nodes[1], 1U, 1U);
    expect(initialization.is_ok() && initialization.value().work_units >= 512U * 8U,
        "tick zero accounts for bounded source-conditioned attraction initialization");
    recipe = fixture(types[2]);
    set(recipe.nodes[1], "tick", core::i64{256}); set(recipe.nodes[1], "max_nodes", core::i64{1024});
    set(recipe.nodes[1], "attractors", core::i64{512});
    refused = nodes::render_reference(recipe);
    expect(refused.is_error() && refused.error().code == nodes::EvaluationErrorCode::resource_limit,
        "nearest-attractor/topology work has a strict preflight ceiling");
}
}  // namespace

int main() {
    metadata_and_replay(); transport_identities(); structural_invariants(); temporal_semantics(); material_ticks();
    mutation_locks_and_edges(); hostile_inputs_and_resources();
    if (failures != 0) { std::cerr << failures << " discovery systems tests failed\n"; return 1; }
    std::cout << "ArtMiner discovery systems tests passed\n";
    return 0;
}
