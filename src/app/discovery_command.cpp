#include "app/discovery_command.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include "core/local_text.hpp"
#include "nodes/material_evaluator.hpp"
#include "quarry/discovery.hpp"

namespace artminer::app {
namespace {
using namespace artminer;

std::filesystem::path path(const std::string& text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}
template<class T, class E> T checked(core::Result<T, E> result) {
    if (result.is_error()) { throw std::runtime_error(result.error().message); }
    return std::move(result).value();
}
core::u64 unsigned_number(const std::string_view text) {
    core::u64 value = 0U;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
        throw std::runtime_error("invalid unsigned integer: " + std::string(text));
    }
    return value;
}
core::u32 small_number(const std::string_view text) {
    const auto value = unsigned_number(text);
    if (value > 0xffffffffULL) { throw std::runtime_error("integer exceeds 32-bit bound"); }
    return static_cast<core::u32>(value);
}
double real_number(const std::string& text) {
    std::istringstream input(text); input.imbue(std::locale::classic());
    double value = 0.0; input >> value;
    if (!input || !input.eof() || !std::isfinite(value)) { throw std::runtime_error("invalid finite real: " + text); }
    return value;
}
std::vector<std::string> split(const std::string& text, const char separator) {
    std::vector<std::string> fields;
    std::istringstream input(text); std::string field;
    while (std::getline(input, field, separator)) {
        if (field.empty()) { throw std::runtime_error("empty option field"); }
        fields.push_back(field);
    }
    if (fields.empty() || (!text.empty() && text.back() == separator)) { throw std::runtime_error("empty option value"); }
    return fields;
}
core::Recipe read_recipe(const std::filesystem::path& filename) {
    auto recipe = checked(core::parse_recipe(checked(core::read_local_text_file(filename))));
    const auto errors = core::validate_recipe(recipe);
    if (!errors.empty()) { throw std::runtime_error(errors.front().message); }
    return recipe;
}
void write_text(const std::filesystem::path& filename, const std::string& text) {
    std::ofstream output(filename, std::ios::binary);
    output.write(text.data(), static_cast<std::streamsize>(text.size())); output.flush();
    if (!output) { throw std::runtime_error("could not finish output file"); }
}
std::string clean_field(std::string text) {
    for (char& ch : text) { if (ch == '\t' || ch == '\r' || ch == '\n') { ch = ' '; } }
    return text;
}
void print_receipts(std::ostream& output, const quarry::DiscoverySnapshot& snapshot) {
    output.imbue(std::locale::classic());
    output << "index\tgeneration\toperation\toperation_seed\tradius\trecipe\trender\tpixels\tparent_a\tparent_b\tadmitted\tduplicate_of\tdisposition";
    for (const auto& info : quarry::discovery_descriptor_catalog()) { output << '\t' << info.name; }
    output << '\n' << std::setprecision(17);
    for (const auto& c : snapshot.candidates) {
        output << c.index << '\t' << c.generation << '\t' << c.operation << '\t' << c.operation_seed << '\t'
               << c.mutation_strength << '\t' << c.recipe_fingerprint << '\t' << c.render_fingerprint << '\t' << c.pixel_fingerprint << '\t';
        if (!c.parent_fingerprints.empty()) { output << c.parent_fingerprints[0]; }
        output << '\t';
        if (c.parent_fingerprints.size() > 1U) { output << c.parent_fingerprints[1]; }
        output << '\t' << c.admitted << '\t';
        if (c.duplicate_of) { output << *c.duplicate_of; }
        output << '\t' << clean_field(c.disposition);
        for (const auto& info : quarry::discovery_descriptor_catalog()) {
            const auto value = quarry::discovery_descriptor_value(c.descriptors, info.name);
            output << '\t'; if (value) { output << *value; }
        }
        output << '\n';
    }
}
void print_summary(const quarry::DiscoveryManifest& manifest, const quarry::DiscoverySnapshot& snapshot) {
    const auto p = quarry::discovery_progress(manifest, snapshot);
    std::cout << "manifest " << manifest.identity << "\nsource " << manifest.source_identity
              << "\ncatalog " << manifest.catalog_identity << "\ncommitted " << p.committed << '/' << p.total
              << "\nrenders " << snapshot.render_count << "\nunique_pixels " << snapshot.unique_pixel_count
              << "\nnear_duplicates " << snapshot.duplicate_count << "\nrejected " << snapshot.rejected_count
              << "\ncoverage " << p.occupied_bins << '/' << p.total_bins << "\nelites " << p.elite_count
              << "\ncomplete " << snapshot.complete << '\n';
}
void create(const std::span<const std::string> args) {
    if (args.size() < 4U) { throw std::runtime_error("create needs founder.amr job.amd count"); }
    std::vector<core::Recipe> founders{read_recipe(path(args[1]))};
    quarry::DiscoveryConfig config; config.candidate_count = small_number(args[3]);
    std::size_t cursor = 4U;
    if (cursor < args.size() && !args[cursor].starts_with("--")) { config.root_seed = unsigned_number(args[cursor++]); }
    if (cursor < args.size() && !args[cursor].starts_with("--")) {
        config.render_width = small_number(args[cursor++]); config.render_height = config.render_width;
    }
    auto next = [&]() -> const std::string& {
        if (cursor >= args.size()) { throw std::runtime_error("option is missing its value"); }
        return args[cursor++];
    };
    while (cursor < args.size()) {
        const std::string option = next();
        if (option == "--founder") { founders.push_back(read_recipe(path(next()))); }
        else if (option == "--radius") { config.mutation_strength = real_number(next()); }
        else if (option == "--exploration") { config.exploration = real_number(next()); }
        else if (option == "--generation") { config.generation_size = small_number(next()); }
        else if (option == "--elites") { config.elites_per_bin = small_number(next()); }
        else if (option == "--topology-budget") { config.topology_budget = small_number(next()); }
        else if (option == "--fixed-radius") { config.adaptive_radius = false; }
        else if (option == "--baseline") { config.strategy = quarry::DiscoveryStrategy::quarry_baseline; }
        else if (option == "--allow") { config.allowed_node_prefixes.push_back(next()); }
        else if (option == "--lock-node") { config.structural_locks.set_node(next(), true); }
        else if (option == "--lock" || option == "--lock-group") {
            const auto fields = split(next(), ':');
            if (fields.size() != 2U) { throw std::runtime_error("lock must be node:parameter or node:group"); }
            if (option == "--lock") { config.parameter_locks.set_parameter(fields[0], fields[1], true); }
            else { config.parameter_locks.set_group(fields[0], fields[1], true); }
        } else if (option == "--ticks") {
            config.animation.first_tick = unsigned_number(next());
            config.animation.frame_count = small_number(next());
            config.animation.tick_stride = small_number(next());
        } else if (option == "--families") {
            config.families.clear();
            for (const auto& name : split(next(), ',')) {
                if (name == "parameters") { config.families.push_back(quarry::DiscoveryMutationFamily::parameters); }
                else if (name == "seed") { config.families.push_back(quarry::DiscoveryMutationFamily::seed); }
                else if (name == "topology") { config.families.push_back(quarry::DiscoveryMutationFamily::topology); }
                else if (name == "crossover") { config.families.push_back(quarry::DiscoveryMutationFamily::crossover); }
                else { throw std::runtime_error("unknown mutation family " + name); }
            }
        } else if (option == "--axes") {
            config.axes.clear();
            for (const auto& axis : split(next(), ',')) {
                const auto fields = split(axis, ':');
                if (fields.size() != 4U) { throw std::runtime_error("axis must be descriptor:min:max:bins"); }
                config.axes.push_back({fields[0], real_number(fields[1]), real_number(fields[2]), small_number(fields[3])});
            }
        } else if (option == "--constraint") {
            const auto fields = split(next(), ':');
            if (fields.size() != 3U) { throw std::runtime_error("constraint must be descriptor:min:max"); }
            config.constraints.push_back({fields[0], real_number(fields[1]), real_number(fields[2])});
        } else if (option == "--objectives") {
            config.objectives.clear();
            for (const auto& objective : split(next(), ',')) {
                const auto fields = split(objective, ':');
                if (fields.size() != 2U || (fields[1] != "min" && fields[1] != "max")) {
                    throw std::runtime_error("objective must be descriptor:min or descriptor:max");
                }
                config.objectives.push_back({fields[0], fields[1] == "max"});
            }
        } else { throw std::runtime_error("unknown discovery option " + option); }
    }
    auto manifest = checked(quarry::make_discovery_manifest(std::move(founders), std::move(config)));
    const auto filename = path(args[2]);
    if (std::filesystem::exists(filename)) { throw std::runtime_error("manifest destination already exists"); }
    auto written = quarry::write_discovery_manifest(filename, manifest);
    if (written.is_error()) { throw std::runtime_error(written.error().message); }
    std::cout << "created " << manifest.identity << '\n';
}
void save_specimen(const quarry::DiscoveryManifest& manifest, const quarry::DiscoverySnapshot& snapshot,
    const core::u32 index, const std::filesystem::path& destination) {
    if (index >= snapshot.candidates.size()) { throw std::runtime_error("candidate index outside committed prefix"); }
    if (std::filesystem::exists(destination)) { throw std::runtime_error("specimen destination already exists"); }
    auto staged = destination; staged += ".staging";
    if (!std::filesystem::create_directory(staged)) { throw std::runtime_error("specimen staging path already exists"); }
    try {
        auto selected = checked(quarry::replay_discovery_candidate(manifest, snapshot, index));
        const auto& sampling = manifest.config;
        const bool stored = sampling.animation.frame_count == 1U && sampling.animation.first_tick == 0U;
        const auto metadata = [&](const std::string& key, const std::string& value) {
            selected.metadata.erase(std::remove_if(selected.metadata.begin(), selected.metadata.end(),
                [&](const auto& entry) { return entry.key == key; }), selected.metadata.end());
            selected.metadata.push_back({key, value});
        };
        metadata("discovery.sample_mode", stored ? "stored" : "explicit-ticks");
        metadata("discovery.sample_first_tick", std::to_string(sampling.animation.first_tick));
        metadata("discovery.sample_frame_count", std::to_string(sampling.animation.frame_count));
        metadata("discovery.sample_tick_stride", std::to_string(sampling.animation.tick_stride));
        metadata("discovery.sample_width", std::to_string(sampling.render_width));
        metadata("discovery.sample_height", std::to_string(sampling.render_height));
        metadata("discovery.sample_pixel_fingerprint", snapshot.candidates[index].pixel_fingerprint);
        if (core::semantic_fingerprint(selected) != snapshot.candidates[index].recipe_fingerprint) {
            throw std::runtime_error("sampling annotation changed the canonical recipe identity");
        }
        write_text(staged / "specimen.amr", core::serialize_recipe_canonical(selected));
        auto sampled = selected;
        sampled.render.width = sampling.render_width; sampled.render.height = sampling.render_height;
        write_text(staged / "sampled.amr", core::serialize_recipe_canonical(sampled));
        std::string reproduction = "Recorded sampled observation (sampled.amr uses the campaign dimensions):\n";
        if (stored) { reproduction += "ArtMiner.exe export still sampled.amr sampled-output png\n"; }
        else {
            for (core::u32 i = 0U; i < sampling.animation.frame_count; ++i) {
                const auto tick = sampling.animation.first_tick + static_cast<core::u64>(i) * sampling.animation.tick_stride;
                reproduction += "ArtMiner.exe export frame sampled.amr " + std::to_string(tick)
                    + " frame-" + std::to_string(tick) + " png\n";
            }
        }
        write_text(staged / "REPRODUCE.txt", reproduction
            + "\nThe ordered sampled RGBA8 frames have identity " + snapshot.candidates[index].pixel_fingerprint
            + ". specimen.amr preserves the original full output settings and stored observation.\n"
              "Explicit sampled ticks do not silently alter that recipe's temporal parameters.\n");
        write_text(staged / "campaign.amd", quarry::serialize_discovery_manifest(manifest));
        std::filesystem::create_directory(staged / "ancestry");
        std::filesystem::create_directory(staged / "lineage");
        if (!snapshot.candidates[index].lineage_record.empty()) {
            write_text(staged / "selected.aml", snapshot.candidates[index].lineage_record);
        }
        std::set<core::u32> ancestors; std::vector<core::u32> queue{index};
        while (!queue.empty()) {
            const auto current = queue.back(); queue.pop_back();
            if (!ancestors.insert(current).second) { continue; }
            if (current >= snapshot.candidates.size()) { throw std::runtime_error("invalid lineage index"); }
            const auto& candidate = snapshot.candidates[current];
            write_text(staged / "ancestry" / (std::to_string(current) + ".amr"), core::serialize_recipe_canonical(candidate.recipe));
            if (!candidate.lineage_record.empty()) {
                write_text(staged / "lineage" / (std::to_string(current) + ".aml"), candidate.lineage_record);
            }
            for (const auto ancestor : candidate.parent_indices) { queue.push_back(ancestor); }
        }
        std::ofstream receipt(staged / "receipts.tsv", std::ios::binary);
        print_receipts(receipt, snapshot); receipt.close();
        if (!receipt) { throw std::runtime_error("could not write lineage receipts"); }
        write_text(staged / "README.txt", "Editable canonical ArtMiner specimen\nCandidate " + std::to_string(index)
            + "\nCampaign " + manifest.identity + "\nAlgorithm source " + manifest.source_identity
            + "\nOpen specimen.amr in the native browser. It does not require the archive.\n"
              "campaign.amd and receipts.tsv document provenance; ancestry contains parent recipes and lineage contains exact operation records.\n"
              "Numeric archive admission does not mean owner artistic acceptance.\n");
        if (std::filesystem::exists(destination)) { throw std::runtime_error("specimen destination appeared during save"); }
        std::filesystem::rename(staged, destination);
    } catch (...) {
        std::error_code ignored; std::filesystem::remove_all(staged, ignored); throw;
    }
    std::cout << "saved candidate " << index << '\n';
}
void verify_pixels(const quarry::DiscoveryManifest& manifest, const quarry::DiscoveryCandidate& candidate,
    core::Recipe recipe) {
    if (!candidate.rendered) { return; }
    recipe.render.width = manifest.config.render_width; recipe.render.height = manifest.config.render_height;
    std::vector<nodes::Image> frames;
    const auto& sampling = manifest.config.animation;
    for (core::u32 i = 0U; i < sampling.frame_count; ++i) {
        const auto tick = sampling.first_tick + static_cast<core::u64>(i) * sampling.tick_stride;
        frames.push_back(checked(sampling.frame_count == 1U && tick == 0U
            ? nodes::render_workflow_reference(recipe) : nodes::render_workflow_tick_reference(recipe, tick)));
    }
    if (quarry::discovery_pixel_fingerprint(frames) != candidate.pixel_fingerprint) {
        throw std::runtime_error("independent sampled pixel replay mismatch at " + std::to_string(candidate.index));
    }
    const auto descriptors = checked(quarry::compute_discovery_descriptors(frames));
    if (descriptors.size() != candidate.descriptors.size()) { throw std::runtime_error("descriptor count mismatch"); }
    for (const auto& descriptor : descriptors) {
        const auto expected = quarry::discovery_descriptor_value(candidate.descriptors, descriptor.name);
        if (!expected || *expected != descriptor.value) { throw std::runtime_error("descriptor replay mismatch: " + descriptor.name); }
    }
}
}
void print_discovery_help() {
    std::cout << "Discovery (Experimental / Draft / HOLD):\n"
        "  discovery create founder.amr job.amd count [seed] [dimension] [options]\n"
        "  discovery run|resume job.amd [workers] [--epochs count]\n"
        "  discovery inspect job.amd\n"
        "  discovery receipts job.amd [new-output.tsv]\n"
        "  discovery replay job.amd [index|all] [--pixels]\n"
        "  discovery save job.amd index new-directory\n"
        "  discovery descriptors\n"
        "Options: --founder file --radius n --exploration n --generation n --elites n\n"
        "  --families parameters,seed,topology,crossover --fixed-radius --baseline\n"
        "  --axes descriptor:min:max:bins,descriptor:min:max:bins\n"
        "  --constraint descriptor:min:max --objectives descriptor:max,descriptor:min\n"
        "  --lock node:parameter --lock-group node:group --lock-node node --allow type-prefix\n"
        "  --topology-budget n --ticks first-tick frame-count tick-stride\n";
}
int run_discovery_command(const std::span<const std::string> args) {
    try {
        if (args.empty() || args[0] == "help") { print_discovery_help(); return 0; }
        if (args[0] == "descriptors") {
            for (const auto& info : quarry::discovery_descriptor_catalog()) {
                std::cout << info.name << '\t' << info.label << '\t' << info.description << '\n';
            }
            return 0;
        }
        if (args[0] == "create") { create(args); return 0; }
        if (args.size() < 2U) { throw std::runtime_error("discovery command requires a manifest path"); }
        const auto manifest_path = path(args[1]);
        const auto manifest = checked(quarry::read_discovery_manifest(manifest_path));
        if (args[0] == "run" || args[0] == "resume") {
            std::size_t cursor = 2U; core::u32 workers = 1U, epochs = 0U;
            if (cursor < args.size() && args[cursor] != "--epochs") { workers = small_number(args[cursor++]); }
            if (cursor < args.size()) {
                if (args[cursor++] != "--epochs" || cursor >= args.size()) { throw std::runtime_error("expected --epochs count"); }
                epochs = small_number(args[cursor++]); if (epochs == 0U) { throw std::runtime_error("epoch limit must be positive"); }
            }
            if (cursor != args.size()) { throw std::runtime_error("unexpected run arguments"); }
            quarry::CancellationToken cancellation;
            core::u32 boundaries = 0U, previous = 0U;
            const auto started = std::chrono::steady_clock::now();
            auto snapshot = checked(quarry::run_discovery(manifest_path, workers, &cancellation,
                [&](const quarry::DiscoveryProgress& progress) {
                    if (progress.committed != previous) {
                        previous = progress.committed; ++boundaries;
                        std::cout << "progress " << progress.committed << '/' << progress.total << " bins "
                                  << progress.occupied_bins << '/' << progress.total_bins << '\n';
                        if (epochs != 0U && boundaries >= epochs) { cancellation.cancel(); }
                    }
                }));
            print_summary(manifest, snapshot);
            std::cout << "wall_ms " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() << '\n';
            return 0;
        }
        const auto snapshot = checked(quarry::read_discovery_snapshot(manifest_path));
        if (args[0] == "inspect") { print_summary(manifest, snapshot); return 0; }
        if (args[0] == "receipts") {
            if (args.size() > 2U) {
                const auto output = path(args[2]);
                if (std::filesystem::exists(output)) { throw std::runtime_error("receipt destination already exists"); }
                std::ofstream file(output, std::ios::binary); print_receipts(file, snapshot);
                file.close(); if (!file) { throw std::runtime_error("could not write receipts"); }
            } else { print_receipts(std::cout, snapshot); }
            return 0;
        }
        if (args[0] == "replay") {
            const bool all = args.size() < 3U || args[2] == "all" || args[2] == "--pixels";
            const core::u32 start = all ? 0U : small_number(args[2]);
            const auto end = all ? snapshot.candidates.size() : static_cast<std::size_t>(start) + 1U;
            const bool pixels = std::find(args.begin(), args.end(), "--pixels") != args.end();
            if (end > snapshot.candidates.size()) { throw std::runtime_error("replay index outside committed prefix"); }
            for (std::size_t i = start; i < end; ++i) {
                const auto& candidate = snapshot.candidates[i];
                if (all && (candidate.recipe_fingerprint.empty()
                    || (candidate.operation != "founder" && candidate.lineage_record.empty()))) {
                    std::cout << "rejected " << i << ' ' << candidate.disposition << '\n'; continue;
                }
                const auto recipe = checked(quarry::replay_discovery_candidate(manifest, snapshot, static_cast<core::u32>(i)));
                if (pixels) { verify_pixels(manifest, candidate, recipe); }
                std::cout << "replayed " << i << ' ' << core::semantic_fingerprint(recipe) << (pixels ? (candidate.rendered ? " sampled-pixels-verified" : " no-recorded-render") : "") << '\n';
            }
            return 0;
        }
        if (args[0] == "save" && args.size() == 4U) {
            save_specimen(manifest, snapshot, small_number(args[2]), path(args[3])); return 0;
        }
        throw std::runtime_error("unknown discovery command or wrong arguments");
    } catch (const std::exception& error) {
        std::cerr << "discovery error: " << error.what() << '\n'; return 1;
    }
}
}
