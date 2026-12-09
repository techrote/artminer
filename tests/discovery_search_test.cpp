#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>
#include "core/hash.hpp"
#include "core/local_text.hpp"
#include "nodes/material_evaluator.hpp"
#include "quarry/discovery.hpp"

namespace {
using namespace artminer;
int failures = 0;
void expect(const bool condition, const std::string_view message) {
    if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
core::Recipe fixture(const bool noisy = true) {
    const std::string source = noisy ? R"AMR(amr 1
evaluator 1
seed 71
render 64 48 reference
node source core.noise.value 1
param source frequency f64 5
param source offset_x f64 0
param source offset_y f64 0
node image core.image.from_scalar 1
param image palette enum heat
edge source value image source
output main image value
)AMR" : R"AMR(amr 1
evaluator 1
seed 71
render 64 48 reference
node source core.scalar.constant 1
param source value f64 0.5
node image core.image.from_scalar 1
param image palette enum grayscale
edge source value image source
output main image value
)AMR";
    auto parsed = core::parse_recipe(source);
    expect(parsed.is_ok(), "fixture parses");
    if (parsed.is_error()) { return {}; }
    expect(core::validate_recipe(parsed.value()).empty(), "fixture validates");
    return std::move(parsed).value();
}
std::string read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
void write(const std::filesystem::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc); file << text;
    expect(static_cast<bool>(file), "fixture writes completely");
}
std::filesystem::path checkpoint(std::filesystem::path path) { path += ".checkpoint"; return path; }
quarry::DiscoveryConfig settings() {
    quarry::DiscoveryConfig config;
    config.root_seed = 92473U; config.candidate_count = 25U; config.generation_size = 6U;
    config.render_width = 24U; config.render_height = 24U;
    return config;
}
double value(const quarry::MetricVector& values, const std::string_view name) {
    const auto found = quarry::discovery_descriptor_value(values, name);
    expect(found.has_value(), std::string("descriptor exists: ") + std::string(name));
    return found.value_or(-1.0);
}
nodes::Image grey(const std::size_t size, const int mode) {
    nodes::Image image{static_cast<core::u32>(size), static_cast<core::u32>(size), {}};
    for (std::size_t y = 0U; y < size; ++y) {
        for (std::size_t x = 0U; x < size; ++x) {
            unsigned int v = 0U;
            if (mode == 0) { v = (x + y) % 2U != 0U ? 255U : 0U; }
            if (mode == 1) { v = x < size / 2U ? 0U : 255U; }
            if (mode == 2) { v = static_cast<unsigned int>(32U + x * 160U / (size - 1U)); }
            if (mode == 3) { v = static_cast<unsigned int>(32U + y * 160U / (size - 1U)); }
            if (mode == 4) { v = 128U; }
            image.rgba.insert(image.rgba.end(), {static_cast<core::u8>(v), static_cast<core::u8>(v), static_cast<core::u8>(v), 255U});
        }
    }
    return image;
}
void parameter_mutation_portability_regression() {
    // Historical candidate22 parent8. This guards the accepted separate
    // multiplication/addition policy without changing operator1 or old goldens.
    // A failure is a portability finding; do not replace the expected value.
    auto parent = core::parse_recipe(R"AMR(amr 1
evaluator 1
seed 1101
render 512 512 "reference"
node "colour" "core.colour.from_palette" 1
param "colour" "mode" enum "linear"
node "image" "core.image.from_colour" 1
node "palette" "core.palette.gradient2" 1
param "palette" "a0" f64 0.95426364200000002
param "palette" "a1" f64 1
param "palette" "b0" f64 0.12749572300000001
param "palette" "b1" f64 0.858082079
param "palette" "g0" f64 0
param "palette" "g1" f64 0.96861496800000002
param "palette" "r0" f64 0
param "palette" "r1" f64 0.84404687099999998
node "recurrence" "core.discovery.recursive_fold" 1
param "recurrence" "fold" enum "kaleidoscope"
param "recurrence" "iterations" i64 8
param "recurrence" "offset_x" f64 0.73643742199999995
param "recurrence" "offset_y" f64 0.82781276800000003
param "recurrence" "rotation" f64 0.23915600000000001
param "recurrence" "scale" f64 2.0143726599999998
param "recurrence" "sharpness" f64 35.085387656000002
param "recurrence" "source_coupling" f64 0.017833091999999998
param "recurrence" "texture" f64 0.011141008000000001
param "recurrence" "trap" enum "cross"
param "recurrence" "trap_radius" f64 0.33268825600000002
param "recurrence" "zoom" f64 2.719701981
node "source" "core.noise.value" 1
param "source" "frequency" f64 2.2841690749999999
param "source" "offset_x" f64 -42403.939347713997
param "source" "offset_y" f64 -58122.647255659002
edge "colour" "value" "image" "source"
edge "palette" "value" "colour" "palette"
edge "recurrence" "value" "colour" "source"
edge "source" "value" "recurrence" "source"
output "main" "image" "value"
meta "artminer.mutation.kind" "parameter"
meta "artminer.mutation.operator" "1"
meta "artminer.mutation.parent" "e4e9c2e67a1f045fcdb261d2b1f6b65a"
meta "artminer.mutation.seed" "12810469407110901141"
meta "artminer.mutation.strength" "0.17999999999999999"
meta "discovery.disposition" "Experimental starting recipe; no artistic admission"
meta "discovery.index" "8"
meta "discovery.manifest" "bc9776e3c86cbb31"
meta "discovery.mechanism" "Mirror-fold recurrence observed through a box-distance orbit trap; source modulates successive offsets."
meta "discovery.operation" "parameters"
meta "discovery.source" "b5b337769f2a1809acfd3b02e395fb9d26cbba0338d32d3d073311320058ef87"
meta "discovery.title" "Nested civic voids"
)AMR");
    expect(parent.is_ok(), "candidate22 parent8 parses");
    if (parent.is_error()) { return; }
    expect(core::validate_recipe(parent.value()).empty(), "candidate22 parent8 validates");
    expect(core::semantic_fingerprint(parent.value()) == "9bd3a72c22adcd0da1921106a0b169d8",
           "candidate22 exact original parent identity");
    auto child = core::mutate_recipe_parameters(parent.value(), 17452683708703465810ULL,
        1U, 0.18, {});
    expect(child.is_ok(), "candidate22 accepted mutation operator1 replays");
    if (child.is_error()) { return; }
    bool found = false;
    for (const auto& node : child.value().nodes) {
        if (node.id != "source") { continue; }
        for (const auto& assignment : node.parameters) {
            if (assignment.name != "offset_x") { continue; }
            const auto* observed = std::get_if<double>(&assignment.value);
            expect(observed != nullptr, "candidate22 offset retains real type");
            if (observed != nullptr) {
                found = true;
                expect(*observed == 101051.739491523,
                       "candidate22 offset_x preserves separate multiply/add before stable_round");
            }
        }
    }
    expect(found, "candidate22 offset_x exists");
    std::cout << "candidate22_observed_child " << core::semantic_fingerprint(child.value()) << '\n';
}

void descriptor_fixtures() {
    auto checker = quarry::compute_discovery_descriptors({grey(16U, 0)});
    auto coarse = quarry::compute_discovery_descriptors({grey(16U, 1)});
    auto horizontal = quarry::compute_discovery_descriptors({grey(16U, 2)});
    auto vertical = quarry::compute_discovery_descriptors({grey(16U, 3)});
    auto flat = quarry::compute_discovery_descriptors({grey(16U, 4)});
    expect(checker.is_ok() && coarse.is_ok() && horizontal.is_ok() && vertical.is_ok() && flat.is_ok(), "constructed descriptors evaluate");
    if (checker.is_error() || coarse.is_error() || horizontal.is_error() || vertical.is_error() || flat.is_error()) { return; }
    expect(value(checker.value(), "contrast") == 1.0, "binary contrast reference");
    expect(value(checker.value(), "entropy") == 0.25, "two-bin entropy is one of four possible bits");
    expect(value(checker.value(), "sparsity") == 0.5, "checker dark occupancy");
    expect(value(checker.value(), "connectivity") == 0.0078125, "checker bright components remain disconnected");
    expect(value(coarse.value(), "hierarchy") > 0.99 && value(checker.value(), "hierarchy") == 0.0, "hierarchy separates broad shape from checker texture");
    expect(value(coarse.value(), "connectivity") == 1.0, "single broad connected region");
    expect(value(horizontal.value(), "anisotropy") == 1.0 && value(vertical.value(), "anisotropy") == 1.0, "directional strength is rotation invariant");
    expect(std::abs(value(horizontal.value(), "orientation") - value(vertical.value(), "orientation")) == 0.5, "orthogonal gradients have different orientations");
    expect(value(horizontal.value(), "hierarchy") == value(vertical.value(), "hierarchy"), "hierarchy invariant to square quarter-turn");
    expect(value(flat.value(), "contrast") == 0.0 && value(flat.value(), "repetition") == 0.0, "flat fields do not claim structural repetition");
    auto invisible = grey(16U, 0); auto hidden_colour = grey(16U, 2);
    for (std::size_t i = 3U; i < invisible.rgba.size(); i += 4U) { invisible.rgba[i] = 0U; hidden_colour.rgba[i] = 0U; }
    auto empty_a = quarry::compute_discovery_descriptors({invisible}), empty_b = quarry::compute_discovery_descriptors({hidden_colour});
    expect(empty_a.is_ok() && empty_b.is_ok(), "transparent fixtures evaluate");
    if (empty_a.is_ok() && empty_b.is_ok()) {
        for (std::size_t i = 0U; i < empty_a.value().size(); ++i) { expect(empty_a.value()[i].value == empty_b.value()[i].value, "hidden RGB does not influence descriptors"); }
    }
    auto inverted = grey(16U, 0);
    for (std::size_t i = 0U; i < inverted.rgba.size(); i += 4U) { for (std::size_t c = 0U; c < 3U; ++c) { inverted.rgba[i + c] = static_cast<core::u8>(255U - inverted.rgba[i + c]); } }
    auto temporal = quarry::compute_discovery_descriptors({grey(16U, 0), inverted});
    expect(temporal.is_ok(), "temporal descriptors evaluate");
    if (temporal.is_ok()) { expect(value(temporal.value(), "motion") == 1.0 && value(temporal.value(), "flicker") == 0.0, "full local motion with unchanged global brightness"); }
    expect(quarry::compute_discovery_descriptors({}).is_error(), "empty frame list rejected");
    auto malformed = grey(16U, 0); malformed.rgba.pop_back();
    expect(quarry::compute_discovery_descriptors({malformed}).is_error(), "truncated canonical frame rejected");
    expect(quarry::compute_discovery_descriptors({grey(16U, 0), grey(8U, 0)}).is_error(), "mismatched frame dimensions rejected");
    auto tiny = quarry::compute_discovery_descriptors({grey(1U, 4)});
    expect(tiny.is_ok(), "single pixel descriptor edge handling");
    if (tiny.is_ok()) { for (const auto& d : tiny.value()) { expect(std::isfinite(d.value) && d.value >= 0.0 && d.value <= 1.0, "all tiny-frame descriptors bounded finite"); } }
}
void manifest_contracts() {
    const auto base = fixture(); auto config = settings();
    auto made = quarry::make_discovery_manifest({base}, config);
    expect(made.is_ok(), "manifest construction"); if (made.is_error()) { return; }
    const auto text = quarry::serialize_discovery_manifest(made.value());
    auto parsed = quarry::parse_discovery_manifest(text);
    expect(parsed.is_ok() && quarry::serialize_discovery_manifest(parsed.value()) == text, "canonical manifest round trip");
    auto altered = made.value(); altered.source_identity = "different-algorithm";
    auto incompatible = quarry::parse_discovery_manifest(quarry::serialize_discovery_manifest(altered));
    expect(incompatible.is_error() && incompatible.error().code == quarry::QuarryErrorCode::checkpoint_incompatible, "source identity mismatch rejected");
    altered = made.value(); altered.founders[0].root_seed ^= 1U;
    expect(quarry::parse_discovery_manifest(quarry::serialize_discovery_manifest(altered)).is_error(), "altered embedded recipe identity rejected");
    expect(quarry::parse_discovery_manifest(text + "garbage\n").is_error(), "trailing input rejected");
    expect(quarry::parse_discovery_manifest(text + std::string(1U, '\0')).is_error(), "raw NUL rejected");
    config.candidate_count = quarry::kMaximumDiscoveryCandidates + 1U;
    expect(quarry::make_discovery_manifest({base}, config).is_error(), "candidate budget hard limit");
    config = settings(); config.mutation_strength = (std::numeric_limits<double>::quiet_NaN)();
    expect(quarry::make_discovery_manifest({base}, config).is_error(), "NaN radius rejected");
    config = settings(); config.axes = {{"motion", 0.0, 1.0, 8U}};
    expect(quarry::make_discovery_manifest({base}, config).is_error(), "unmeasured temporal axis rejected");
    config = settings(); config.axes = {{"brightness", 0.0, 1.0, 64U}, {"contrast", 0.0, 1.0, 64U}, {"hierarchy", 0.0, 1.0, 64U}};
    expect(quarry::make_discovery_manifest({base}, config).is_error(), "archive size hard limit");
    config = settings(); config.allowed_node_prefixes = {"does.not.exist"};
    expect(quarry::make_discovery_manifest({base}, config).is_error(), "unknown operator family rejected");
    config = settings(); config.families = {quarry::DiscoveryMutationFamily::parameters, quarry::DiscoveryMutationFamily::parameters};
    expect(quarry::make_discovery_manifest({base}, config).is_error(), "duplicate mutation families rejected");
    expect(quarry::make_discovery_manifest({base, base}, settings()).is_error(), "duplicate founders rejected");
    config = settings(); config.parameter_locks.set_parameter("source", "typo", true);
    expect(quarry::make_discovery_manifest({base}, config).is_error(), "unknown parameter lock rejected");
    config = settings(); config.structural_locks.set_node("missing-node", true);
    expect(quarry::make_discovery_manifest({base}, config).is_error(), "unknown structural lock rejected");
    auto cycle = base; cycle.edges.push_back({"source", "value", "source", "invalid"});
    expect(quarry::make_discovery_manifest({cycle}, settings()).is_error(), "invalid typed graph rejected before search");
}
void replay_pixels(const quarry::DiscoveryManifest& manifest, const quarry::DiscoverySnapshot& snapshot) {
    for (const auto& candidate : snapshot.candidates) {
        if (!candidate.rendered) { continue; }
        auto replayed = quarry::replay_discovery_candidate(manifest, snapshot, candidate.index);
        expect(replayed.is_ok(), "ordered lineage independently replays");
        if (replayed.is_error()) { std::cerr << replayed.error().message << '\n'; continue; }
        expect(replayed.value().render.width == 64U && replayed.value().render.height == 48U, "editable dimensions preserved separately from samples");
        auto recipe = replayed.value(); recipe.render.width = manifest.config.render_width; recipe.render.height = manifest.config.render_height;
        std::vector<nodes::Image> frames;
        for (core::u32 f = 0U; f < manifest.config.animation.frame_count; ++f) {
            const auto tick = manifest.config.animation.first_tick + static_cast<core::u64>(f) * manifest.config.animation.tick_stride;
            auto image = manifest.config.animation.frame_count == 1U && tick == 0U ? nodes::render_workflow_reference(recipe) : nodes::render_workflow_tick_reference(recipe, tick);
            expect(image.is_ok(), "independent sampled canonical render"); if (image.is_ok()) { frames.push_back(std::move(image).value()); }
        }
        expect(quarry::discovery_pixel_fingerprint(frames) == candidate.pixel_fingerprint, "all ordered sampled canonical pixels reproduce");
        auto descriptors = quarry::compute_discovery_descriptors(frames);
        expect(descriptors.is_ok(), "independent descriptor recomputation");
        if (descriptors.is_ok()) { for (std::size_t i = 0U; i < candidate.descriptors.size(); ++i) { expect(descriptors.value()[i].value == candidate.descriptors[i].value, "descriptor replay matches receipt"); } }
    }
}
void search_replay(const std::filesystem::path& root) {
    auto made = quarry::make_discovery_manifest({fixture()}, settings()); expect(made.is_ok(), "search manifest"); if (made.is_error()) { return; }
    const auto manifest = made.value(); const auto one = root / "one.amd", three = root / "three.amd", resumed = root / "resumed.amd";
    for (const auto& path : {one, three, resumed}) { expect(quarry::write_discovery_manifest(path, manifest).is_ok(), "write discovery manifest"); }
    auto a = quarry::run_discovery(one, 1U), b = quarry::run_discovery(three, 3U);
    expect(a.is_ok() && b.is_ok(), "one and three worker runs complete");
    if (a.is_error()) { std::cerr << a.error().message << '\n'; return; }
    if (b.is_error()) { std::cerr << b.error().message << '\n'; return; }
    expect(a.value().complete && b.value().complete, "runs report completion");
    expect(read(checkpoint(one)) == read(checkpoint(three)), "worker count and ordering yield byte-identical checkpoint");
    expect(a.value().render_count == manifest.config.candidate_count, "exact canonical image invocation budget counted");
    quarry::CancellationToken cancellation;
    auto partial = quarry::run_discovery(resumed, 2U, &cancellation, [&](const auto& progress) {
        if (progress.committed == 7U) { cancellation.cancel(); }
    });
    expect(partial.is_ok() && partial.value().cancelled && partial.value().candidates.size() == 7U, "cancel stops after immutable six-candidate epoch plus founder");
    auto continued = quarry::run_discovery(resumed, 3U);
    expect(continued.is_ok() && continued.value().complete, "resume with changed worker count");
    expect(read(checkpoint(one)) == read(checkpoint(resumed)), "resumed and uninterrupted checkpoints identical");
    const auto cancelled_before_start = root / "before-start.amd";
    expect(quarry::write_discovery_manifest(cancelled_before_start, manifest).is_ok(), "pre-cancel manifest written");
    quarry::CancellationToken pre_cancel; pre_cancel.cancel();
    auto untouched = quarry::run_discovery(cancelled_before_start, 1U, &pre_cancel);
    expect(untouched.is_ok() && untouched.value().cancelled && untouched.value().candidates.empty(), "cancel before first epoch produces empty snapshot");
    expect(std::filesystem::exists(checkpoint(cancelled_before_start)) && quarry::read_discovery_snapshot(cancelled_before_start).is_ok(), "empty cancelled prefix is durable and readable");
    auto restarted = quarry::run_discovery(cancelled_before_start, 2U);
    expect(restarted.is_ok() && read(checkpoint(one)) == read(checkpoint(cancelled_before_start)), "zero-prefix cancellation resumes identically");
    auto inspected = quarry::read_discovery_snapshot(one);
    expect(inspected.is_ok() && inspected.value().cells.size() == a.value().cells.size(), "checkpoint archive reconstructed and verified");
    replay_pixels(manifest, a.value());
    expect(quarry::run_discovery(one, 0U).is_error(), "zero workers rejected even for completed checkpoint");
    auto altered = a.value(); altered.candidates.front().recipe.root_seed ^= 1U;
    expect(quarry::replay_discovery_candidate(manifest, altered, 1U).is_error(), "altered parent identity rejected");
    expect(quarry::replay_discovery_candidate(manifest, altered, 0U).is_error(), "altered founder content rejected");
    const auto original = read(checkpoint(one)); auto corrupt = original;
    corrupt[corrupt.size() / 2U] ^= 1;
    write(checkpoint(one), corrupt);
    expect(quarry::run_discovery(one).is_error(), "checksum corruption stops resume");
    write(checkpoint(one), original);
    auto changed_config = settings(); ++changed_config.root_seed;
    auto changed = quarry::make_discovery_manifest({fixture()}, changed_config);
    const auto other = root / "other.amd";
    expect(changed.is_ok() && quarry::write_discovery_manifest(other, changed.value()).is_ok(), "different manifest created");
    write(checkpoint(other), original);
    auto mismatch = quarry::read_discovery_snapshot(other);
    expect(mismatch.is_error() && mismatch.error().code == quarry::QuarryErrorCode::checkpoint_incompatible, "checkpoint/manifest mismatch rejected");
    expect(quarry::write_discovery_manifest(one, changed.value()).is_error(), "existing different job cannot be overwritten");
}
void locks_baseline_and_failures(const std::filesystem::path& root) {
    auto config = settings(); config.candidate_count = 9U; config.mutation_strength = 0.0;
    config.families = {quarry::DiscoveryMutationFamily::parameters};
    auto made = quarry::make_discovery_manifest({fixture(false)}, config);
    const auto path = root / "duplicates.amd";
    expect(made.is_ok() && quarry::write_discovery_manifest(path, made.value()).is_ok(), "duplicate campaign create");
    auto run = quarry::run_discovery(path);
    expect(run.is_ok() && run.value().unique_pixel_count == 1U && run.value().duplicate_count == 8U, "near duplicates separated while all raw receipts retained");
    if (run.is_ok()) { expect(run.value().candidates.size() == 9U && run.value().cells.size() == 1U, "no gallery-count inflation from duplicate receipts"); }
    config = settings(); config.candidate_count = 13U; config.families = {quarry::DiscoveryMutationFamily::parameters};
    config.parameter_locks.set_parameter("source", "frequency", true); config.allowed_node_prefixes = {"core.noise."};
    made = quarry::make_discovery_manifest({fixture()}, config);
    const auto locked = root / "locked.amd";
    expect(made.is_ok() && quarry::write_discovery_manifest(locked, made.value()).is_ok(), "locked follow-up create");
    run = quarry::run_discovery(locked, 2U);
    expect(run.is_ok(), "locked follow-up evaluates");
    if (run.is_ok()) {
        for (const auto& candidate : run.value().candidates) {
            for (const auto& node : candidate.recipe.nodes) {
                for (const auto& parameter : node.parameters) {
                    if (node.id == "source" && parameter.name == "frequency") { expect(std::get<double>(parameter.value) == 5.0, "locked structural frequency preserved"); }
                    if (node.id == "image" && parameter.name == "palette") { expect(std::get<std::string>(parameter.value) == "heat", "disallowed operator family parameters preserved"); }
                }
            }
        }
    }
    config = settings(); config.candidate_count = 9U; config.strategy = quarry::DiscoveryStrategy::quarry_baseline;
    made = quarry::make_discovery_manifest({fixture()}, config);
    const auto baseline = root / "baseline.amd";
    expect(made.is_ok() && quarry::write_discovery_manifest(baseline, made.value()).is_ok(), "baseline create");
    run = quarry::run_discovery(baseline);
    expect(run.is_ok(), "actual Quarry baseline runs");
    if (run.is_ok()) {
        auto old = quarry::make_job_manifest(fixture(), config.root_seed, 8U, config.render_width, config.render_height, config.mutation_strength);
        expect(old.is_ok(), "AM010 matching manifest");
        if (old.is_ok()) {
            for (core::u32 i = 0U; i < 8U; ++i) {
                auto reconstructed = quarry::reconstruct_candidate_recipe(old.value(), i);
                expect(reconstructed.is_ok(), "AM010 baseline candidate reconstructs");
                if (reconstructed.is_ok()) { expect(core::semantic_fingerprint(reconstructed.value()) == run.value().candidates[i + 1U].render_fingerprint, "baseline exactly matches accepted AM010 candidate semantics"); }
            }
        }
    }
    config = settings(); config.candidate_count = 10U; config.families = {quarry::DiscoveryMutationFamily::topology};
    config.structural_locks.set_node("source", true); config.structural_locks.set_node("image", true);
    made = quarry::make_discovery_manifest({fixture()}, config);
    const auto topology = root / "topology-locked.amd";
    expect(made.is_ok() && quarry::write_discovery_manifest(topology, made.value()).is_ok(), "fully locked topology campaign create");
    run = quarry::run_discovery(topology, 2U);
    expect(run.is_ok(), "fully locked topology produces bounded failure receipts");
    if (run.is_ok()) { expect(run.value().render_count == 1U && run.value().rejected_count == 9U, "no-legal-edit failures cannot become hidden renders"); }
    config = settings(); config.candidate_count = 14U; config.families = {quarry::DiscoveryMutationFamily::crossover};
    made = quarry::make_discovery_manifest({fixture(), fixture(false)}, config);
    const auto crossing = root / "crossing.amd";
    expect(made.is_ok() && quarry::write_discovery_manifest(crossing, made.value()).is_ok(), "mixed topology crossover create");
    run = quarry::run_discovery(crossing, 2U);
    expect(run.is_ok(), "incompatible crossing retained as bounded receipts");
    if (run.is_ok()) {
        bool incompatible = false;
        for (const auto& candidate : run.value().candidates) { incompatible = incompatible || candidate.disposition.starts_with("mutation-rejected:"); }
        expect(incompatible, "incompatible crossover failure exercised");
        replay_pixels(made.value(), run.value());
    }
    config = settings(); config.render_width = 512U; config.render_height = 512U; config.families = {quarry::DiscoveryMutationFamily::topology};
    made = quarry::make_discovery_manifest({fixture()}, config);
    const auto huge = root / "bounded-memory.amd";
    expect(made.is_ok() && quarry::write_discovery_manifest(huge, made.value()).is_ok(), "bounded scheduler manifest create");
    auto denied = quarry::run_discovery(huge, 8U);
    expect(denied.is_error() && denied.error().code == quarry::QuarryErrorCode::resource_limit, "whole-worker evaluator memory estimate enforced");
}
void temporal_recovery(const std::filesystem::path& root) {
    auto loop = core::parse_recipe(R"AMR(amr 1
evaluator 1
seed 13016
render 64 48 reference
node phase core.loop.phase 1
param phase loop_length i64 32
param phase phase_offset f64 0
node wave core.loop.wave_image 1
param wave axis enum x
param wave spatial_cycles i64 5
param wave phase_cycles i64 1
param wave contrast f64 1
edge phase phase wave phase
output main wave value
)AMR");
    expect(loop.is_ok(), "temporal fixture parses"); if (loop.is_error()) { return; }
    auto config = settings(); config.candidate_count = 9U;
    config.animation = {2U, 3U, 3U}; config.axes = {{"motion", 0.0, 1.0, 8U}, {"hierarchy", 0.0, 1.0, 8U}};
    config.families = {quarry::DiscoveryMutationFamily::parameters};
    auto made = quarry::make_discovery_manifest({loop.value()}, config);
    expect(made.is_ok(), "explicit temporal campaign created"); if (made.is_error()) { return; }
    const auto whole = root / "temporal-whole.amd", resumed = root / "temporal-resumed.amd";
    expect(quarry::write_discovery_manifest(whole, made.value()).is_ok(), "write whole temporal campaign");
    expect(quarry::write_discovery_manifest(resumed, made.value()).is_ok(), "write resumed temporal campaign");
    auto result = quarry::run_discovery(whole, 2U);
    expect(result.is_ok(), "temporal campaign renders"); if (result.is_error()) { std::cerr << result.error().message << '\n'; return; }
    expect(result.value().render_count == 27U, "all three sampled frame invocations count per candidate");
    expect(value(result.value().candidates.front().descriptors, "motion") > 0.0, "actual loop movement observed");
    replay_pixels(made.value(), result.value());
    quarry::CancellationToken token;
    bool lease_refused = false;
    auto partial = quarry::run_discovery(resumed, 1U, &token, [&](const auto& progress) {
        if (progress.committed == 1U) {
            const auto competing = quarry::run_discovery(resumed, 1U);
            lease_refused = competing.is_error() && competing.error().code == quarry::QuarryErrorCode::io_error;
        }
        if (progress.committed == 7U) { token.cancel(); }
    });
    expect(lease_refused, "same-job concurrent writer refused by process lease");
    expect(partial.is_ok() && partial.value().cancelled, "temporal cancellation preserves completed epoch");
    auto pending = checkpoint(resumed); pending += ".pending";
    write(pending, "interrupted uncommitted staging bytes\n");
    auto complete = quarry::run_discovery(resumed, 3U);
    expect(complete.is_ok() && complete.value().complete, "temporal resume ignores disposable interrupted staging file");
    expect(read(checkpoint(whole)) == read(checkpoint(resumed)), "temporal resume is byte identical across worker counts");
}
}  // namespace
int main() {
    const auto root = std::filesystem::temp_directory_path() / std::filesystem::path(u8"artminer-discovery-étude-λ");
    std::error_code ignored; std::filesystem::remove_all(root, ignored); std::filesystem::create_directories(root);
    parameter_mutation_portability_regression(); descriptor_fixtures(); manifest_contracts(); search_replay(root); locks_baseline_and_failures(root); temporal_recovery(root);
    std::filesystem::remove_all(root, ignored);
    if (failures != 0) { std::cerr << failures << " discovery test(s) failed\n"; return 1; }
    std::cout << "ArtMiner discovery search and descriptor tests passed\n"; return 0;
}
