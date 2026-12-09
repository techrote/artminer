// Forensic command-line probe only; never accepts or repairs a discovery archive.
// Link against the frozen production libraries. It replays each recorded
// parameter mutation from its ordered parent and reports exact differing fields.
#include <algorithm>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/breeding.hpp"
#include "core/hash.hpp"
#include "core/local_text.hpp"
#include "core/prng.hpp"
#include "quarry/discovery.hpp"

namespace {
using namespace artminer;
core::Recipe read_recipe(const std::filesystem::path& path) {
    auto text = core::read_local_text_file(path);
    if (text.is_error()) { throw std::runtime_error(text.error().message); }
    auto recipe = core::parse_recipe(text.value());
    if (recipe.is_error()) { throw std::runtime_error(recipe.error().message); }
    const auto errors = core::validate_recipe(recipe.value());
    if (!errors.empty()) { throw std::runtime_error(errors.front().message); }
    return std::move(recipe).value();
}
core::ParameterLocks read_locks(const std::string& text) {
    core::ParameterLocks locks;
    std::size_t begin = 0U;
    while (begin < text.size()) {
        const auto end = text.find(';', begin);
        const auto token = text.substr(begin, end == std::string::npos ? text.size() - begin : end - begin);
        const auto slash = token.find('/', 2U);
        if (token.size() < 5U || token[1U] != '/' || slash == std::string::npos || slash + 1U >= token.size()) {
            throw std::runtime_error("malformed diagnostic lock token");
        }
        if (token[0U] == 'p') { locks.set_parameter(token.substr(2U, slash - 2U), token.substr(slash + 1U), true); }
        else if (token[0U] == 'g') { locks.set_group(token.substr(2U, slash - 2U), token.substr(slash + 1U), true); }
        else { throw std::runtime_error("unknown diagnostic lock token"); }
        if (end == std::string::npos) { break; }
        begin = end + 1U;
    }
    if (locks.serialize_canonical() != text) { throw std::runtime_error("noncanonical diagnostic locks"); }
    return locks;
}
void number(const std::string_view name, const double value) {
    std::cout << name << '=' << std::setprecision(17) << value << " hex=" << std::hexfloat << value
              << std::defaultfloat << " bits=" << std::hex << std::bit_cast<core::u64>(value) << std::dec << '\n';
}
void scalar_trace(const core::Recipe& parent, const core::LineageRecord& record,
                  const std::string& node_id, const std::string& parameter) {
    const auto node = std::find_if(parent.nodes.begin(), parent.nodes.end(), [&](const auto& n) { return n.id == node_id; });
    if (node == parent.nodes.end()) { return; }
    const auto assignment = std::find_if(node->parameters.begin(), node->parameters.end(), [&](const auto& p) { return p.name == parameter; });
    const auto* metadata = core::builtin_node_registry().find(node->type_id);
    if (assignment == node->parameters.end() || metadata == nullptr || !std::holds_alternative<double>(assignment->value)) { return; }
    const auto spec = std::find_if(metadata->parameters.begin(), metadata->parameters.end(), [&](const auto& p) { return p.name == parameter; });
    if (spec == metadata->parameters.end() || !spec->domain.real_min || !spec->domain.real_max || !record.mutation_strength) { return; }
    const double current = std::get<double>(assignment->value);
    const double minimum = *spec->domain.real_min, maximum = *spec->domain.real_max;
    const double strength = *record.mutation_strength;
    const auto root = core::derive_seed(record.operation_seed,
        core::fnv1a64(core::semantic_fingerprint(parent)) ^ (static_cast<core::u64>(record.operator_version) << 32U));
    const auto domain = core::fnv1a64(node_id + "." + parameter) ^ 0x4d55544154494f4eULL;
    const auto local = core::derive_seed(root, domain), sequence = core::derive_seed(root, core::splitmix64(domain));
    core::Pcg32 random(local, sequence);
    const auto draw = random.next_u32();
    const double signed_unit = (static_cast<double>(draw) / 4294967296.0) * 2.0 - 1.0;
    std::cout << "SCALAR_TRACE_FIRST_ATTEMPT " << node_id << '.' << parameter << " seed=" << record.operation_seed
              << " root=" << root << " local=" << local << " sequence=" << sequence << " draw=" << draw
              << " scale=" << static_cast<int>(spec->mutation.scale) << '\n';
    number("minimum", minimum); number("maximum", maximum); number("current", current);
    number("strength", strength); number("signed_unit", signed_unit);
    double candidate = current;
    if (spec->mutation.scale == core::MutationScale::logarithmic && minimum > 0.0 && current > 0.0) {
        const double log_min = std::log(minimum), log_max = std::log(maximum), log_current = std::log((std::clamp)(current, minimum, maximum));
        const double delta = signed_unit * 0.5 * strength * (log_max - log_min);
        const double exponent = (std::clamp)(log_current + delta, log_min, log_max);
        candidate = std::exp(exponent);
        number("log_min", log_min); number("log_max", log_max); number("log_current", log_current);
        number("delta", delta); number("exponent", exponent);
    } else {
        const double delta = signed_unit * 0.5 * strength * (maximum - minimum);
        candidate = current + delta; number("delta", delta); number("before_clamp", candidate);
        if (spec->mutation.scale == core::MutationScale::periodic) {
            double wrapped = std::fmod(candidate - minimum, maximum - minimum);
            if (wrapped < 0.0) { wrapped += maximum - minimum; }
            candidate = minimum + wrapped;
        } else { candidate = (std::clamp)(candidate, minimum, maximum); }
    }
    number("candidate", candidate); number("scaled", candidate * 1000000000.0);
    number("rounded", std::round(candidate * 1000000000.0) / 1000000000.0);
}
int scalar_case(const std::filesystem::path& path) {
    std::ifstream input(path); input.imbue(std::locale::classic());
    std::string magic, source, parent_name, parent_fingerprint, node_id, parameter;
    core::u32 index = 0U, version = 0U; core::u64 seed = 0U;
    double strength = 0.0, expected = 0.0;
    const auto label = [&](const std::string_view wanted) {
        std::string token;
        if (!(input >> token) || token != wanted) { throw std::runtime_error("malformed scalar case field"); }
    };
    if (!(input >> magic) || magic != "ARTMINER_MUTATION_SCALAR_CASE_1") { throw std::runtime_error("malformed scalar case"); }
    label("source"); input >> source;
    label("index"); input >> index;
    label("parent"); input >> std::quoted(parent_name);
    label("parent_fingerprint"); input >> parent_fingerprint;
    label("operator"); input >> version;
    label("seed"); input >> seed;
    label("strength"); input >> strength;
    label("parameter"); input >> std::quoted(node_id) >> std::quoted(parameter) >> expected;
    if (!input || !std::isfinite(strength) || !std::isfinite(expected)) { throw std::runtime_error("invalid scalar case numeric input"); }
    input >> std::ws;
    if (!input.eof()) { throw std::runtime_error("trailing scalar case input"); }
    if (source != quarry::discovery_source_identity()) { throw std::runtime_error("scalar case uses another canonical source"); }
    const auto parent = read_recipe(path.parent_path() / parent_name);
    if (core::semantic_fingerprint(parent) != parent_fingerprint) { throw std::runtime_error("scalar case parent identity mismatch"); }
    auto child = core::mutate_recipe_parameters(parent, seed, version, strength, {});
    if (child.is_error()) { throw std::runtime_error(child.error().message); }
    const auto record = core::make_parameter_mutation_lineage_record(child.value(), parent, seed, version, strength, {});
    bool found = false; double observed = 0.0;
    for (const auto& node : child.value().nodes) {
        if (node.id != node_id) { continue; }
        for (const auto& assignment : node.parameters) {
            if (assignment.name != parameter) { continue; }
            const auto* real = std::get_if<double>(&assignment.value);
            if (real == nullptr) { throw std::runtime_error("scalar case target is not a real parameter"); }
            observed = *real; found = true;
        }
    }
    if (!found) { throw std::runtime_error("scalar case target parameter is absent"); }
    const auto prefix = path.parent_path() / ("native-" + std::to_string(index));
    const auto write = [&](const std::string_view extension, const std::string& data) {
        auto output_path = prefix; output_path += extension;
        if (std::filesystem::exists(output_path)) { throw std::runtime_error("refusing to overwrite prior native scalar observation"); }
        std::ofstream output(output_path, std::ios::binary);
        output << data;
        if (!output) { throw std::runtime_error("cannot preserve native scalar observation"); }
    };
    write(".amr", core::serialize_recipe_canonical(child.value()));
    write(".aml", core::serialize_lineage_record(record));
    std::ostringstream report; report.imbue(std::locale::classic()); report << std::setprecision(17);
    report << "{\n  \"schema\": \"artminer.parameter-mutation-native-observation.v1\",\n"
           << "  \"source_identity\": " << std::quoted(source) << ",\n"
           << "  \"index\": " << index << ",\n"
           << "  \"parent_fingerprint\": " << std::quoted(parent_fingerprint) << ",\n"
           << "  \"operator_version\": " << version << ",\n"
           << "  \"operation_seed\": " << std::quoted(std::to_string(seed)) << ",\n"
           << "  \"strength\": " << strength << ",\n"
           << "  \"node\": " << std::quoted(node_id) << ",\n"
           << "  \"parameter\": " << std::quoted(parameter) << ",\n"
           << "  \"expected_value\": " << expected << ",\n"
           << "  \"observed_value\": " << observed << ",\n"
           << "  \"native_child_fingerprint\": " << std::quoted(core::semantic_fingerprint(child.value())) << ",\n"
           << "  \"matches_expected\": " << (observed == expected ? "true" : "false") << "\n}\n";
    write(".json", report.str());
    std::cout << "SCALAR_CASE " << index << " parent=" << parent_fingerprint
              << " native_child=" << core::semantic_fingerprint(child.value())
              << " matches_expected=" << (observed == expected ? 1 : 0) << '\n';
    number("expected", expected); number("observed", observed);
    scalar_trace(parent, record, node_id, parameter);
    return observed == expected ? 0 : 1;
}
}
int main(const int argc, char* argv[]) {
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--scalar-case") { return scalar_case(std::filesystem::path(argv[2])); }
        if (argc != 2) { throw std::runtime_error("usage: ArtMinerMutationProbe <cases.txt> | --scalar-case <case.txt>"); }
        const std::filesystem::path path(argv[1]);
        std::ifstream input(path); input.imbue(std::locale::classic());
        std::string magic, source; std::size_t count = 0U;
        if (!(input >> magic >> source >> count) || magic != "ARTMINER_MUTATION_DIAGNOSTIC_1" || count > 4096U) {
            throw std::runtime_error("malformed diagnostic header");
        }
        if (source != quarry::discovery_source_identity()) { throw std::runtime_error("diagnostic inputs use another canonical source"); }
        std::size_t different = 0U;
        for (std::size_t c = 0U; c < count; ++c) {
            core::u32 index = 0U; std::string parent_name, child_name, lineage_name;
            if (!(input >> index >> std::quoted(parent_name) >> std::quoted(child_name) >> std::quoted(lineage_name))) {
                throw std::runtime_error("truncated diagnostic case");
            }
            const auto parent = read_recipe(path.parent_path() / parent_name);
            const auto expected = read_recipe(path.parent_path() / child_name);
            auto text = core::read_local_text_file(path.parent_path() / lineage_name);
            if (text.is_error()) { throw std::runtime_error(text.error().message); }
            auto parsed = core::parse_lineage_record(text.value());
            if (parsed.is_error()) { throw std::runtime_error(parsed.error().message); }
            const auto& record = parsed.value();
            if (record.kind != core::LineageOperationKind::parameter_mutation || !record.mutation_strength ||
                record.child_fingerprint != core::semantic_fingerprint(expected) ||
                record.parent_a_fingerprint != core::semantic_fingerprint(parent) || record.parent_b_fingerprint) {
                throw std::runtime_error("diagnostic case identities/type mismatch");
            }
            const auto locks = read_locks(record.locks);
            auto child = core::mutate_recipe_parameters(parent, record.operation_seed, record.operator_version, *record.mutation_strength, locks);
            if (child.is_error()) { std::cout << "MUTATION_REJECTED " << index << ' ' << child.error().message << '\n'; ++different; continue; }
            // The search command writes these presentation/provenance keys after
            // the mutation call. Restore those exact recorded keys for byte comparison.
            for (const auto& item : expected.metadata) {
                if (!item.key.starts_with("discovery.")) { continue; }
                auto found = std::find_if(child.value().metadata.begin(), child.value().metadata.end(), [&](const auto& m) { return m.key == item.key; });
                if (found == child.value().metadata.end()) { child.value().metadata.push_back(item); }
                else { found->value = item.value; }
            }
            const auto native_lineage = core::serialize_lineage_record(core::make_parameter_mutation_lineage_record(
                child.value(), parent, record.operation_seed, record.operator_version, *record.mutation_strength, locks));
            const bool same_recipe = core::serialize_recipe_canonical(child.value()) == core::serialize_recipe_canonical(expected);
            const bool same_lineage = native_lineage == text.value();
            std::cout << "MUTATION_CASE " << index << " recipe=" << (same_recipe ? "same" : "different")
                      << " lineage=" << (same_lineage ? "same" : "different")
                      << " expected=" << core::semantic_fingerprint(expected) << " native=" << core::semantic_fingerprint(child.value()) << '\n';
            if (same_recipe && same_lineage) { continue; }
            ++different;
            const auto diff = core::diff_recipes(expected, child.value());
            std::cout << core::format_recipe_diff(diff);
            std::cout << "EXPECTED_LINEAGE\n" << text.value() << "NATIVE_LINEAGE\n" << native_lineage;
            for (const auto& item : diff.semantic) {
                if (!item.path.starts_with("node.")) { continue; }
                const auto separator = item.path.find(".param.", 5U);
                if (separator != std::string::npos) { scalar_trace(parent, record, item.path.substr(5U, separator - 5U), item.path.substr(separator + 7U)); }
            }
            std::ofstream output(path.parent_path() / ("native-" + std::to_string(index) + ".amr"), std::ios::binary);
            output << core::serialize_recipe_canonical(child.value());
            if (!output) { throw std::runtime_error("cannot write diagnostic native recipe"); }
        }
        input >> std::ws;
        if (!input.eof()) { throw std::runtime_error("trailing diagnostic cases"); }
        std::cout << "MUTATION_DIAGNOSTIC cases=" << count << " differing=" << different << '\n';
        return different == 0U ? 0 : 1;
    } catch (const std::exception& exception) {
        std::cerr << "diagnostic error: " << exception.what() << '\n'; return 2;
    }
}
