#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "core/local_text.hpp"
#include "core/recipe.hpp"
#include "core/topology_lineage.hpp"
#include "quarry/topology_search.hpp"

namespace {
int failures = 0;
void expect(const bool condition, const std::string& message) {
    if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
}
int main() {
    using namespace artminer;
    const auto root = std::filesystem::path(ARTMINER_SOURCE_DIR);
    // Captured against original main 57cb375 before adding the new catalogue.
    for (const std::string stem : {"am002-minimal","am003-fbm-warp","am007-feedback-trails","am013-height-normal"}) {
        auto text = core::read_local_text_file(root / "examples" / (stem + ".amr"));
        expect(text.is_ok(), "read baseline " + stem); if (text.is_error()) { continue; }
        auto parent = core::parse_recipe(text.value());
        expect(parent.is_ok(), "parse baseline " + stem); if (parent.is_error()) { continue; }
        std::ifstream fixtures(root / "tests/fixtures/discovery-compatibility" / (stem + ".tsv"));
        expect(static_cast<bool>(fixtures), "read frozen receipts " + stem);
        for (core::u64 seed = 0U; seed < 32U; ++seed) {
            std::string expected;
            expect(static_cast<bool>(std::getline(fixtures, expected)), "read receipt row");
            if (!expected.empty() && expected.back() == '\r') { expected.pop_back(); }
            core::TopologyMutationOptions options; options.seed = seed;
            auto child = core::mutate_recipe_topology(parent.value(), options, {});
            std::string actual = std::to_string(seed) + "\t";
            actual += child.is_ok() ? core::semantic_fingerprint(child.value().recipe) : "ERROR\t" + child.error().message;
            expect(actual == expected, stem + " preserves v1 seed " + std::to_string(seed));
        }
    }
    auto text = core::read_local_text_file(root / "examples/am002-minimal.amr");
    if (text.is_error()) { return 1; }
    auto parent = core::parse_recipe(text.value()); if (parent.is_error()) { return 1; }
    std::vector<core::NodeMetadata> catalog = core::builtin_node_registry().nodes();
    core::NodeMetadata probe = *core::builtin_node_registry().find("core.scalar.pass");
    probe.type_id = "core.discovery.compatibility_probe"; catalog.push_back(std::move(probe));
    const core::NodeRegistry expanded(std::move(catalog));
    bool found_extension = false;
    for (core::u64 seed = 0U; seed < 96U; ++seed) {
        core::TopologyMutationOptions options; options.seed = seed;
        auto before = core::mutate_recipe_topology(parent.value(), options, {});
        auto after = core::mutate_recipe_topology(parent.value(), options, {}, expanded);
        expect(before.is_ok() == after.is_ok(), "v1 extension preserves success");
        if (before.is_ok() && after.is_ok()) {
            expect(core::semantic_fingerprint(before.value().recipe) == core::semantic_fingerprint(after.value().recipe),
                "v1 extension preserves selected opportunity");
        }
        options.operator_version = core::kDiscoveryTopologyMutationOperatorVersion;
        auto next = core::mutate_recipe_topology(parent.value(), options, {}, expanded);
        expect(next.is_ok(), "v2 has opportunities"); if (next.is_error()) { continue; }
        found_extension |= std::any_of(next.value().recipe.nodes.begin(), next.value().recipe.nodes.end(),
            [](const core::NodeInstance& n) { return n.type_id == "core.discovery.compatibility_probe"; });
        auto receipt = core::topology_lineage_record_from_recipe(next.value().recipe);
        expect(receipt.is_ok(), "v2 lineage recorded"); if (receipt.is_error()) { continue; }
        auto parsed = core::parse_topology_lineage_record(core::serialize_topology_lineage_record(receipt.value()));
        expect(parsed.is_ok(), "v2 lineage round trips");
        if (parsed.is_ok()) {
            auto replay = core::replay_topology_lineage_record(parsed.value(), parent.value(), expanded);
            expect(replay.is_ok() && core::semantic_fingerprint(replay.value()) == core::semantic_fingerprint(next.value().recipe),
                "v2 lineage exact replay");
        }
    }
    expect(found_extension, "v2 actually enumerates new catalogue");
    core::TopologyMutationOptions unsupported; unsupported.operator_version = 3U;
    expect(core::mutate_recipe_topology(parent.value(), unsupported, {}).is_error(), "future version rejected");
    quarry::TopologySearchConfig config; config.operator_version = core::kDiscoveryTopologyMutationOperatorVersion;
    auto parsed = quarry::parse_topology_search_config(quarry::serialize_topology_search_config(config));
    expect(parsed.is_ok() && parsed.value().operator_version == 2U, "Quarry explicit v2 option round trip");
    std::cout << "discovery compatibility failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
