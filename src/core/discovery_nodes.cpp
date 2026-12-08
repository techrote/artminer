#include "core/discovery_nodes.hpp"
#include <string>
#include <utility>
#include <vector>

namespace artminer::core {
namespace {
[[nodiscard]] PortSpec input(std::string name) {
    return PortSpec{std::move(name), DataKind::scalar_field, true, false};
}
[[nodiscard]] PortSpec output() {
    return PortSpec{"value", DataKind::scalar_field, false, false};
}
[[nodiscard]] ParameterSpec real_parameter(std::string name, const double value,
    const double low, const double high, std::string group,
    const MutationScale scale = MutationScale::linear) {
    ParameterDomain domain;
    domain.real_min = low; domain.real_max = high;
    return ParameterSpec{std::move(name), ParameterKind::real, value, std::move(domain),
        MutationMetadata{true, scale, std::move(group)}};
}
[[nodiscard]] ParameterSpec integer_parameter(std::string name, const i64 value,
    const i64 low, const i64 high, std::string group, const bool mutable_parameter = true) {
    ParameterDomain domain;
    domain.integer_min = low; domain.integer_max = high;
    return ParameterSpec{std::move(name), ParameterKind::integer, value, std::move(domain),
        MutationMetadata{mutable_parameter,
            mutable_parameter ? MutationScale::discrete : MutationScale::none, std::move(group)}};
}
[[nodiscard]] ParameterSpec enum_parameter(std::string name, std::string value,
    std::vector<std::string> values, std::string group) {
    ParameterDomain domain;
    domain.enum_values = std::move(values);
    return ParameterSpec{std::move(name), ParameterKind::enumeration, std::move(value), std::move(domain),
        MutationMetadata{true, MutationScale::discrete, std::move(group)}};
}
}  // namespace

void append_discovery_node_metadata(std::vector<NodeMetadata>& nodes) {
    constexpr EvaluatorCapabilities cpu_only{true, false};
    nodes.push_back(NodeMetadata{
        "core.discovery.recursive_fold", 1U, {input("source")}, {output()},
        {
            integer_parameter("iterations", 9, 1, 24, "hierarchy"),
            real_parameter("zoom", 2.4, 0.25, 8.0, "domain", MutationScale::logarithmic),
            real_parameter("scale", 1.8, 1.01, 3.0, "hierarchy"),
            real_parameter("rotation", 0.22, -3.141592653589793, 3.141592653589793, "domain", MutationScale::periodic),
            real_parameter("offset_x", 0.85, 0.0, 2.0, "domain"),
            real_parameter("offset_y", 0.55, 0.0, 2.0, "domain"),
            real_parameter("source_coupling", 0.28, 0.0, 1.0, "coupling"),
            real_parameter("trap_radius", 0.42, 0.02, 2.0, "observation", MutationScale::logarithmic),
            real_parameter("sharpness", 14.0, 0.5, 64.0, "observation", MutationScale::logarithmic),
            real_parameter("texture", 0.16, 0.0, 1.0, "observation"),
            enum_parameter("fold", "kaleidoscope", {"mirror", "kaleidoscope"}, "hierarchy"),
            enum_parameter("trap", "ring", {"ring", "cross", "box"}, "observation"),
        }, NodeStateClass::stateless, cpu_only, {},
    });
    nodes.push_back(NodeMetadata{
        "core.discovery.curl_transport", 1U, {input("source"), input("potential")}, {output()},
        {
            integer_parameter("steps", 24, 1, 64, "transport"),
            real_parameter("step_size", 0.012, 0.0001, 0.05, "transport", MutationScale::logarithmic),
            real_parameter("curl", 1.0, -2.0, 2.0, "flow"),
            real_parameter("attraction", 0.0, -2.0, 2.0, "flow"),
            real_parameter("decay", 0.97, 0.0, 1.0, "deposition"),
            real_parameter("mix", 1.0, 0.0, 1.0, "deposition"),
            enum_parameter("boundary", "repeat", {"repeat", "clamp"}, "boundary"),
            enum_parameter("accumulation", "average", {"average", "maximum", "minimum"}, "deposition"),
        }, NodeStateClass::stateless, cpu_only, {},
    });
    nodes.push_back(NodeMetadata{
        "core.discovery.colonization", 1U, {input("source")}, {output()},
        {
            integer_parameter("tick", 64, 0, 256, "simulation", false),
            integer_parameter("attractors", 256, 8, 512, "population"),
            integer_parameter("max_nodes", 512, 16, 1024, "population"),
            integer_parameter("roots", 3, 1, 8, "initial"),
            real_parameter("center_x", 0.5, 0.0, 1.0, "initial"),
            real_parameter("center_y", 0.5, 0.0, 1.0, "initial"),
            real_parameter("root_radius", 0.035, 0.0, 0.35, "initial"),
            real_parameter("step_size", 0.014, 0.002, 0.06, "growth", MutationScale::logarithmic),
            real_parameter("influence", 0.28, 0.03, 2.0, "growth", MutationScale::logarithmic),
            real_parameter("kill_radius", 0.024, 0.001, 0.12, "growth", MutationScale::logarithmic),
            real_parameter("source_bias", 0.9, 0.0, 1.0, "coupling"),
            real_parameter("inertia", 0.25, 0.0, 0.95, "growth"),
            real_parameter("tropism", 0.0, -1.0, 1.0, "growth"),
            real_parameter("thickness", 0.0025, 0.0002, 0.02, "observation", MutationScale::logarithmic),
            real_parameter("taper", 0.65, 0.0, 1.0, "observation"),
            real_parameter("bed", 0.0, 0.0, 0.5, "observation"),
        }, NodeStateClass::stateful, cpu_only, {},
    });
    nodes.push_back(NodeMetadata{
        "core.discovery.coupled_lattice", 1U, {input("source")}, {output()},
        {
            integer_parameter("tick", 128, 0, 512, "simulation", false),
            integer_parameter("lattice_size", 96, 16, 256, "resolution", false),
            real_parameter("dt", 0.12, 0.01, 0.2, "dynamics"),
            real_parameter("diffusion", 1.2, 0.0, 3.0, "dynamics"),
            real_parameter("inhibitor_spread", 0.35, 0.0, 3.0, "dynamics"),
            real_parameter("recovery", 0.12, 0.02, 0.5, "dynamics"),
            real_parameter("bias", 0.7, 0.0, 1.5, "dynamics"),
            real_parameter("damping", 0.8, 0.1, 2.0, "dynamics"),
            real_parameter("drive", 0.35, -0.5, 1.0, "dynamics"),
            real_parameter("source_gain", 0.65, 0.0, 2.0, "coupling"),
            real_parameter("anisotropy", 0.0, -0.9, 0.9, "flow"),
            real_parameter("seed_noise", 0.08, 0.0, 1.0, "initial"),
            real_parameter("contrast", 1.1, 0.1, 4.0, "observation"),
            enum_parameter("boundary", "repeat", {"repeat", "clamp"}, "boundary"),
            enum_parameter("observe", "activator", {"activator", "inhibitor", "difference"}, "observation"),
        }, NodeStateClass::stateful, cpu_only, {},
    });
}
}  // namespace artminer::core
