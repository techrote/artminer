// Research execution surface: uses the same canonical C++ libraries as the
// native product. PPM/raw output exists only for dependency-free host inspection.
#include <algorithm>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "app/discovery_command.hpp"
#include "quarry/discovery.hpp"
#include "core/local_text.hpp"
#include <set>
#include <vector>
#include "core/recipe.hpp"
#include "core/topology_mutation.hpp"
#include "nodes/motion_evaluator.hpp"
#include "nodes/material_evaluator.hpp"
#include "nodes/static_evaluator.hpp"
#include "quarry/quarry.hpp"

namespace {
using namespace artminer;

core::u64 number(const std::string_view text) {
    core::u64 value = 0U;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
        throw std::runtime_error("invalid unsigned integer: " + std::string(text));
    }
    return value;
}

core::Recipe read_recipe(const std::filesystem::path& path) {
    auto text = core::read_local_text_file(path);
    if (text.is_error()) { throw std::runtime_error(text.error().message); }
    auto recipe = core::parse_recipe(text.value());
    if (recipe.is_error()) { throw std::runtime_error(recipe.error().message); }
    auto errors = core::validate_recipe(recipe.value());
    if (!errors.empty()) { throw std::runtime_error(errors.front().message); }
    return std::move(recipe).value();
}

void write_image(const std::filesystem::path& path, const nodes::Image& image) {
    if (path.has_parent_path()) { std::filesystem::create_directories(path.parent_path()); }
    std::ofstream file(path, std::ios::binary);
    if (!file) { throw std::runtime_error("cannot create research image"); }
    if (path.extension() == ".rgba") {
        file.write(reinterpret_cast<const char*>(image.rgba.data()), static_cast<std::streamsize>(image.rgba.size()));
    } else {
        file << "P6\n" << image.width << ' ' << image.height << "\n255\n";
        for (std::size_t i = 0U; i < image.rgba.size(); i += 4U) {
            // PPM is a black-background display derivative. Raw RGBA retains
            // every canonical byte, including straight alpha and hidden colour.
            const core::u32 alpha = image.rgba[i + 3U];
            const unsigned char rgb[3] = {
                static_cast<unsigned char>((static_cast<core::u32>(image.rgba[i]) * alpha + 127U) / 255U),
                static_cast<unsigned char>((static_cast<core::u32>(image.rgba[i + 1U]) * alpha + 127U) / 255U),
                static_cast<unsigned char>((static_cast<core::u32>(image.rgba[i + 2U]) * alpha + 127U) / 255U)};
            file.write(reinterpret_cast<const char*>(rgb), 3);
        }
    }
    if (!file) { throw std::runtime_error("cannot finish research image"); }
}
}

int main(const int argc, char* argv[]) {
    try {
        if (argc >= 2 && std::string_view(argv[1]) == "discovery") {
            std::vector<std::string> arguments;
            for (int i = 2; i < argc; ++i) { arguments.emplace_back(argv[i]); }
            return artminer::app::run_discovery_command(arguments);
        }
        if (argc >= 4 && std::string_view(argv[1]) == "discovery-dump") {
            auto manifest = artminer::quarry::read_discovery_manifest(argv[2]);
            if (manifest.is_error()) { throw std::runtime_error(manifest.error().message); }
            auto snapshot = artminer::quarry::read_discovery_snapshot(argv[2]);
            if (snapshot.is_error()) { throw std::runtime_error(snapshot.error().message); }
            const auto destination = std::filesystem::path(argv[3]);
            if (std::filesystem::exists(destination)) { throw std::runtime_error("dump destination exists"); }
            std::filesystem::create_directories(destination);
            std::set<artminer::core::u32> selected;
            if (argc >= 5 && std::string_view(argv[4]) == "all") {
                for (const auto& c : snapshot.value().candidates) { if (c.rendered) { selected.insert(c.index); } }
            } else {
                for (const auto& cell : snapshot.value().cells) {
                    selected.insert(cell.elite_indices.begin(), cell.elite_indices.end());
                }
            }
            for (const auto index : selected) {
                const auto& candidate = snapshot.value().candidates.at(index);
                auto rendered = artminer::quarry::render_discovery_thumbnail(manifest.value(), candidate);
                if (rendered.is_error()) { throw std::runtime_error(rendered.error().message); }
                auto recipe = artminer::quarry::replay_discovery_candidate(manifest.value(), snapshot.value(), index);
                if (recipe.is_error()) { throw std::runtime_error(recipe.error().message); }
                const auto stem = std::to_string(index);
                write_image(destination / (stem + ".ppm"), rendered.value());
                std::ofstream output(destination / (stem + ".amr"), std::ios::binary);
                output << artminer::core::serialize_recipe_canonical(recipe.value());
                if (!output) { throw std::runtime_error("recipe dump failed"); }
            }
            std::cout << "dumped " << selected.size() << " editable canonical specimens\n";
            return 0;
        }
        if (argc < 3) {
            std::cout << "ArtMiner canonical-core research tool (no native UI)\n"
                         "render <recipe.amr> <output.ppm|output.rgba> [width height [tick]]\n"
                         "validate <recipe.amr>\n"
                         "topology-receipts <recipe.amr> [count]\n"
                         "quarry-create <recipe.amr> <job.amq> <count> <seed> [dimension]\n"
                         "quarry-run <job.amq> [workers]\n"
                         "discovery <create|run|resume|inspect|replay|save> ...\n"
                         "discovery-dump <job.amd> <new-directory> [all|elites]\n";
            return argc == 1 ? 0 : 2;
        }
        const std::string_view command(argv[1]);
        if (command == "quarry-run") {
            const auto workers = argc > 3 ? number(argv[3]) : 1U;
            if (workers > quarry::kMaximumQuarryWorkers) { throw std::runtime_error("workers exceed limit"); }
            const auto started = std::chrono::steady_clock::now();
            auto result = quarry::run_job(argv[2], static_cast<core::u32>(workers));
            if (result.is_error()) { throw std::runtime_error(result.error().message); }
            std::cout << "committed=" << result.value().committed << " ms="
                      << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() << '\n';
            return 0;
        }
        auto recipe = read_recipe(argv[2]);
        if (command == "descriptor-benchmark") {
            const auto dimension = argc > 3 ? number(argv[3]) : 96U;
            const auto repeats = argc > 4 ? number(argv[4]) : 64U;
            if (dimension == 0U || dimension > 512U || repeats == 0U || repeats > 1000U) {
                throw std::runtime_error("descriptor benchmark bounds exceeded");
            }
            recipe.render.width = static_cast<core::u32>(dimension);
            recipe.render.height = static_cast<core::u32>(dimension);
            auto rendered = nodes::render_workflow_reference(recipe);
            if (rendered.is_error()) { throw std::runtime_error(rendered.error().message); }
            std::vector<nodes::Image> frames{std::move(rendered).value()};
            std::vector<double> timings;
            double checksum = 0.0;
            for (core::u64 i = 0U; i < repeats; ++i) {
                const auto started = std::chrono::steady_clock::now();
                auto descriptors = quarry::compute_discovery_descriptors(frames);
                if (descriptors.is_error()) { throw std::runtime_error(descriptors.error().message); }
                timings.push_back(std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - started).count());
                for (const auto& descriptor : descriptors.value()) { checksum += descriptor.value; }
            }
            std::sort(timings.begin(), timings.end());
            double total = 0.0; for (const auto ms : timings) { total += ms; }
            std::cout << "recipe=" << core::semantic_fingerprint(recipe)
                      << " pixels=" << nodes::image_fingerprint(frames.front())
                      << " dimension=" << dimension << " repeats=" << repeats
                      << " descriptor_mean_ms=" << total / static_cast<double>(repeats)
                      << " descriptor_median_ms=" << timings[timings.size() / 2U]
                      << " descriptor_min_ms=" << timings.front() << " descriptor_max_ms=" << timings.back()
                      << " observation_checksum=" << checksum << '\n';
            return 0;
        }
        if (command == "validate") {
            std::cout << core::semantic_fingerprint(recipe) << '\n';
            return 0;
        }
        if (command == "topology-receipts") {
            const auto count = argc > 3 ? number(argv[3]) : 32U;
            if (count > 256U) { throw std::runtime_error("receipt budget exceeds limit"); }
            for (core::u64 seed = 0U; seed < count; ++seed) {
                core::TopologyMutationOptions options;
                options.seed = seed;
                auto result = core::mutate_recipe_topology(recipe, options, {});
                std::cout << seed << '\t';
                if (result.is_error()) { std::cout << "ERROR\t" << result.error().message; }
                else { std::cout << core::semantic_fingerprint(result.value().recipe); }
                std::cout << '\n';
            }
            return 0;
        }
        if (command == "quarry-create" && argc >= 6) {
            const auto dimension = argc > 6 ? number(argv[6]) : 96U;
            if (dimension > 4096U) { throw std::runtime_error("dimension exceeds limit"); }
            auto manifest = quarry::make_job_manifest(recipe, number(argv[5]), number(argv[4]),
                static_cast<core::u32>(dimension), static_cast<core::u32>(dimension));
            if (manifest.is_error()) { throw std::runtime_error(manifest.error().message); }
            auto written = quarry::write_job_manifest(argv[3], manifest.value());
            if (written.is_error()) { throw std::runtime_error(written.error().message); }
            std::cout << manifest.value().identity << '\n';
            return 0;
        }
        if (command == "render" && argc >= 4) {
            if (argc >= 6) {
                const auto width = number(argv[4]), height = number(argv[5]);
                if (width > 16384U || height > 16384U) { throw std::runtime_error("dimensions exceed limit"); }
                recipe.render.width = static_cast<core::u32>(width);
                recipe.render.height = static_cast<core::u32>(height);
            }
            const auto started = std::chrono::steady_clock::now();
            nodes::Image image;
            if (argc >= 7) {
                auto result = nodes::render_workflow_tick_reference(recipe, number(argv[6]));
                if (result.is_error()) { throw std::runtime_error(result.error().message); }
                image = std::move(result).value();
            } else {
                auto result = nodes::render_workflow_reference(recipe);
                if (result.is_error()) { throw std::runtime_error(result.error().message); }
                image = std::move(result).value();
            }
            const auto milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            write_image(argv[3], image);
            std::cout << "recipe=" << core::semantic_fingerprint(recipe) << " pixels=" << nodes::image_fingerprint(image)
                      << " width=" << image.width << " height=" << image.height << " render_ms=" << std::setprecision(12) << milliseconds << '\n';
            return 0;
        }
        throw std::runtime_error("unknown command or wrong argument count");
    } catch (const std::exception& error) {
        std::cerr << "research error: " << error.what() << '\n';
        return 1;
    }
}
