#include "nodes/discovery_evaluator.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <new>
#include <numbers>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/graph.hpp"
#include "core/hash.hpp"
#include "core/prng.hpp"

namespace artminer::nodes {
namespace {
using core::i64;
using core::u32;
using core::u64;
constexpr double kInvU53 = 1.0 / 9007199254740992.0;
constexpr u32 kNoNode = (std::numeric_limits<u32>::max)();
struct Vec2 final { double x{0.0}; double y{0.0}; };

[[nodiscard]] DiscoveryError error(const DiscoveryErrorCode code, std::string message) {
    return DiscoveryError{code, std::move(message)};
}
[[nodiscard]] const core::ParameterAssignment* parameter(
    const core::NodeInstance& node, const std::string_view name) noexcept {
    const auto found = std::find_if(node.parameters.begin(), node.parameters.end(),
        [name](const core::ParameterAssignment& value) { return value.name == name; });
    return found == node.parameters.end() ? nullptr : &*found;
}
[[nodiscard]] double real(const core::NodeInstance& node, const std::string_view name) {
    return std::get<double>(parameter(node, name)->value);
}
[[nodiscard]] u64 integer(const core::NodeInstance& node, const std::string_view name) {
    return static_cast<u64>(std::get<i64>(parameter(node, name)->value));
}
[[nodiscard]] const std::string& enumeration(const core::NodeInstance& node, const std::string_view name) {
    return std::get<std::string>(parameter(node, name)->value);
}
[[nodiscard]] bool valid_parameters(const core::NodeInstance& node) {
    const auto* metadata = core::builtin_node_registry().find(node.type_id);
    if (metadata == nullptr || metadata->semantic_version != node.semantic_version ||
        node.parameters.size() != metadata->parameters.size()) { return false; }
    std::set<std::string, std::less<>> seen;
    for (const auto& spec : metadata->parameters) {
        const auto* value = parameter(node, spec.name);
        if (value == nullptr || !seen.insert(value->name).second) { return false; }
        if (spec.kind == core::ParameterKind::real) {
            if (!std::holds_alternative<double>(value->value)) { return false; }
            const double number = std::get<double>(value->value);
            if (!std::isfinite(number) || (spec.domain.real_min && number < *spec.domain.real_min) ||
                (spec.domain.real_max && number > *spec.domain.real_max)) { return false; }
        } else if (spec.kind == core::ParameterKind::integer) {
            if (!std::holds_alternative<i64>(value->value)) { return false; }
            const i64 number = std::get<i64>(value->value);
            if ((spec.domain.integer_min && number < *spec.domain.integer_min) ||
                (spec.domain.integer_max && number > *spec.domain.integer_max)) { return false; }
        } else if (spec.kind == core::ParameterKind::enumeration) {
            if (!std::holds_alternative<std::string>(value->value)) { return false; }
            const std::string& text = std::get<std::string>(value->value);
            if (std::find(spec.domain.enum_values.begin(), spec.domain.enum_values.end(), text) ==
                spec.domain.enum_values.end()) { return false; }
        } else { return false; }
    }
    return true;
}
[[nodiscard]] double clamp01(const double value) noexcept { return std::clamp(value, 0.0, 1.0); }
[[nodiscard]] double unit(const u64 hash) noexcept { return static_cast<double>(hash >> 11U) * kInvU53; }
[[nodiscard]] u64 node_seed(const core::Recipe& recipe, const core::NodeInstance& node) {
    return core::derive_seed(recipe.root_seed, core::fnv1a64(node.id + "\n" + node.type_id));
}
[[nodiscard]] std::size_t index_of(const u32 width, const u32 x, const u32 y) noexcept {
    return static_cast<std::size_t>(y) * width + x;
}
[[nodiscard]] u32 resolve(const i64 coordinate, const u32 extent, const bool repeat) noexcept {
    const i64 size = static_cast<i64>(extent);
    return static_cast<u32>(repeat ? ((coordinate % size) + size) % size
                                  : std::clamp<i64>(coordinate, 0, size - 1));
}
[[nodiscard]] Vec2 bounded(Vec2 p, const bool repeat) noexcept {
    if (repeat) { p.x -= std::floor(p.x); p.y -= std::floor(p.y); }
    else { p.x = clamp01(p.x); p.y = clamp01(p.y); }
    return p;
}
[[nodiscard]] double sample(const std::span<const double> field, const u32 width, const u32 height,
    Vec2 position, const bool repeat) noexcept {
    position = bounded(position, repeat);
    const double fx = position.x * static_cast<double>(width) - 0.5;
    const double fy = position.y * static_cast<double>(height) - 0.5;
    const auto x0 = static_cast<i64>(std::floor(fx));
    const auto y0 = static_cast<i64>(std::floor(fy));
    const double tx = fx - static_cast<double>(x0), ty = fy - static_cast<double>(y0);
    const auto fetch = [&](const i64 x, const i64 y) noexcept {
        return clamp01(field[index_of(width, resolve(x, width, repeat), resolve(y, height, repeat))]);
    };
    const double a = fetch(x0, y0) * (1.0 - tx) + fetch(x0 + 1, y0) * tx;
    const double b = fetch(x0, y0 + 1) * (1.0 - tx) + fetch(x0 + 1, y0 + 1) * tx;
    return a * (1.0 - ty) + b * ty;
}
[[nodiscard]] Vec2 sample_vector(const std::vector<Vec2>& field, const u32 width, const u32 height,
    Vec2 position, const bool repeat) noexcept {
    position = bounded(position, repeat);
    const double fx = position.x * static_cast<double>(width) - 0.5;
    const double fy = position.y * static_cast<double>(height) - 0.5;
    const auto x0 = static_cast<i64>(std::floor(fx));
    const auto y0 = static_cast<i64>(std::floor(fy));
    const double tx = fx - static_cast<double>(x0), ty = fy - static_cast<double>(y0);
    const auto fetch = [&](const i64 x, const i64 y) noexcept -> const Vec2& {
        return field[index_of(width, resolve(x, width, repeat), resolve(y, height, repeat))];
    };
    const Vec2& a = fetch(x0, y0); const Vec2& b = fetch(x0 + 1, y0);
    const Vec2& c = fetch(x0, y0 + 1); const Vec2& d = fetch(x0 + 1, y0 + 1);
    return {((1.0 - tx) * a.x + tx * b.x) * (1.0 - ty) + ((1.0 - tx) * c.x + tx * d.x) * ty,
            ((1.0 - tx) * a.y + tx * b.y) * (1.0 - ty) + ((1.0 - tx) * c.y + tx * d.y) * ty};
}
[[nodiscard]] Vec2 normalized(const Vec2 p) noexcept {
    const double length = std::sqrt(p.x * p.x + p.y * p.y);
    return length < 1.0e-12 ? Vec2{} : Vec2{p.x / length, p.y / length};
}
[[nodiscard]] std::set<std::string, std::less<>> reachable_nodes(
    const core::Recipe& recipe, const std::string_view output_name) {
    const auto output = std::find_if(recipe.outputs.begin(), recipe.outputs.end(),
        [output_name](const core::OutputBinding& value) { return value.name == output_name; });
    std::set<std::string, std::less<>> reachable;
    if (output == recipe.outputs.end()) { return reachable; }
    std::vector<std::string> pending{output->node_id};
    while (!pending.empty()) {
        std::string id = std::move(pending.back()); pending.pop_back();
        if (!reachable.insert(id).second) { continue; }
        for (const auto& edge : recipe.edges) { if (edge.to_node == id) { pending.push_back(edge.from_node); } }
    }
    return reachable;
}

[[nodiscard]] DiscoveryField recursive_fold(const core::Recipe& recipe, const core::NodeInstance& node,
    const u32 width, const u32 height, const std::span<const double> source) {
    DiscoveryField result{width, height, std::vector<double>(static_cast<std::size_t>(width) * height)};
    const u64 iterations = integer(node, "iterations");
    const double zoom = real(node, "zoom"), scale = real(node, "scale");
    const double sine = std::sin(real(node, "rotation")), cosine = std::cos(real(node, "rotation"));
    const double ox = real(node, "offset_x"), oy = real(node, "offset_y");
    const double coupling = real(node, "source_coupling"), radius = real(node, "trap_radius");
    const double sharpness = real(node, "sharpness"), texture = real(node, "texture");
    const bool diagonal_fold = enumeration(node, "fold") == "kaleidoscope";
    const std::string& trap = enumeration(node, "trap");
    const u64 seed = node_seed(recipe, node);
    const Vec2 phase{unit(core::splitmix64(seed ^ 0x464f4c4443544c58ULL)),
                     unit(core::splitmix64(seed ^ 0x464f4c4443544c59ULL))};
    for (u32 y = 0; y < height; ++y) {
        for (u32 x = 0; x < width; ++x) {
            Vec2 p{((static_cast<double>(x) + 0.5) / width - 0.5) * zoom,
                   ((static_cast<double>(y) + 0.5) / height - 0.5) * zoom};
            double closest = 1.0e6, ink = 0.0, weight = 1.0, weights = 0.0;
            for (u64 level = 0; level < iterations; ++level) {
                Vec2 q{std::abs(p.x * cosine - p.y * sine), std::abs(p.x * sine + p.y * cosine)};
                if (diagonal_fold && q.y > q.x) { std::swap(q.x, q.y); }
                const double control = sample(source, width, height,
                    {q.x * 0.5 + phase.x, q.y * 0.5 + phase.y}, true);
                const double modulation = coupling * (control - 0.5);
                p = {q.x * scale - ox * (1.0 + modulation), q.y * scale - oy * (1.0 - modulation)};
                double distance = 0.0;
                if (trap == "ring") { distance = std::abs(std::sqrt(p.x * p.x + p.y * p.y) - radius); }
                else if (trap == "cross") { distance = std::abs((std::min)(std::abs(p.x), std::abs(p.y)) - radius * 0.25); }
                else { distance = std::abs((std::max)(std::abs(p.x), std::abs(p.y)) - radius); }
                closest = (std::min)(closest, distance);
                ink += weight * control; weights += weight; weight *= 0.65;
                // Bounded domain escape is part of v1, keeping sample coordinates finite.
                if (std::abs(p.x) > 1024.0 || std::abs(p.y) > 1024.0) { break; }
            }
            const double scaled = closest * sharpness;
            const double structure = 1.0 / (1.0 + scaled * scaled);
            result.values[index_of(width, x, y)] = clamp01((1.0 - texture) * structure + texture * ink / weights);
        }
    }
    return result;
}

[[nodiscard]] DiscoveryField curl_transport(const core::NodeInstance& node, const u32 width, const u32 height,
    const std::span<const double> source, const std::span<const double> potential) {
    const std::size_t count = static_cast<std::size_t>(width) * height;
    DiscoveryField result{width, height, std::vector<double>(count)};
    std::vector<Vec2> flow(count);
    const bool repeat = enumeration(node, "boundary") == "repeat";
    const u64 steps = integer(node, "steps");
    const double step_size = real(node, "step_size"), spin = real(node, "curl");
    const double attraction = real(node, "attraction"), decay = real(node, "decay"), mix = real(node, "mix");
    const std::string& accumulation = enumeration(node, "accumulation");
    const auto fetch = [&](const i64 x, const i64 y) noexcept {
        return clamp01(potential[index_of(width, resolve(x, width, repeat), resolve(y, height, repeat))]);
    };
    for (u32 y = 0; y < height; ++y) {
        for (u32 x = 0; x < width; ++x) {
            const double dx = (fetch(static_cast<i64>(x) + 1, y) - fetch(static_cast<i64>(x) - 1, y)) * width * 0.5;
            const double dy = (fetch(x, static_cast<i64>(y) + 1) - fetch(x, static_cast<i64>(y) - 1)) * height * 0.5;
            const double divisor = 1.0 + std::sqrt(dx * dx + dy * dy);
            flow[index_of(width, x, y)] = {(-dy * spin + dx * attraction) / divisor,
                                         (dx * spin + dy * attraction) / divisor};
        }
    }
    for (u32 y = 0; y < height; ++y) {
        for (u32 x = 0; x < width; ++x) {
            Vec2 p{(static_cast<double>(x) + 0.5) / width, (static_cast<double>(y) + 0.5) / height};
            const double initial = clamp01(source[index_of(width, x, y)]);
            double value = initial, total_weight = 1.0, weight = 1.0;
            for (u64 step = 0; step < steps; ++step) {
                const Vec2 v = sample_vector(flow, width, height, p, repeat);
                const Vec2 midpoint{p.x - step_size * 0.5 * v.x, p.y - step_size * 0.5 * v.y};
                const Vec2 mid_velocity = sample_vector(flow, width, height, midpoint, repeat);
                p = bounded({p.x - step_size * mid_velocity.x, p.y - step_size * mid_velocity.y}, repeat);
                weight *= decay;
                const double observation = sample(source, width, height, p, repeat);
                if (accumulation == "maximum") { value = (std::max)(value, observation * weight); }
                else if (accumulation == "minimum") { value = (std::min)(value, 1.0 - (1.0 - observation) * weight); }
                else { value += observation * weight; total_weight += weight; }
            }
            result.values[index_of(width, x, y)] = clamp01(initial * (1.0 - mix) + mix * value / total_weight);
        }
    }
    return result;
}

struct GrowthNode final {
    Vec2 position;
    Vec2 direction;
    u32 parent{kNoNode}, first_child{kNoNode}, sibling{kNoNode};
};
struct Attractor final { Vec2 position; bool alive{true}; };

void raster_segment(DiscoveryField& field, const Vec2 a, const Vec2 b, const double radius) {
    const double aa = 0.75 / static_cast<double>((std::min)(field.width, field.height));
    const double reach = radius + aa;
    const auto low_x = static_cast<i64>(std::floor(((std::min)(a.x, b.x) - reach) * field.width));
    const auto high_x = static_cast<i64>(std::ceil(((std::max)(a.x, b.x) + reach) * field.width));
    const auto low_y = static_cast<i64>(std::floor(((std::min)(a.y, b.y) - reach) * field.height));
    const auto high_y = static_cast<i64>(std::ceil(((std::max)(a.y, b.y) + reach) * field.height));
    const u32 x0 = resolve(low_x, field.width, false), x1 = resolve(high_x, field.width, false);
    const u32 y0 = resolve(low_y, field.height, false), y1 = resolve(high_y, field.height, false);
    const Vec2 direction{b.x - a.x, b.y - a.y};
    const double length_squared = direction.x * direction.x + direction.y * direction.y;
    for (u32 y = y0; y <= y1; ++y) {
        for (u32 x = x0; x <= x1; ++x) {
            const Vec2 relative{(static_cast<double>(x) + 0.5) / field.width - a.x,
                                (static_cast<double>(y) + 0.5) / field.height - a.y};
            const double t = length_squared < 1.0e-20 ? 0.0
                : clamp01((relative.x * direction.x + relative.y * direction.y) / length_squared);
            const double dx = relative.x - direction.x * t, dy = relative.y - direction.y * t;
            const double coverage = clamp01((radius + aa - std::sqrt(dx * dx + dy * dy)) / (2.0 * aa));
            double& value = field.values[index_of(field.width, x, y)];
            value = (std::max)(value, coverage);
        }
    }
}

[[nodiscard]] DiscoveryField colonization(const core::Recipe& recipe, const core::NodeInstance& node,
    const u32 width, const u32 height, const std::span<const double> source) {
    const u32 ticks = static_cast<u32>(integer(node, "tick"));
    const u32 attractor_count = static_cast<u32>(integer(node, "attractors"));
    const u32 maximum = static_cast<u32>(integer(node, "max_nodes")), roots = static_cast<u32>(integer(node, "roots"));
    const double cx = real(node, "center_x"), cy = real(node, "center_y"), root_radius = real(node, "root_radius");
    const double step_size = real(node, "step_size");
    const double influence_squared = real(node, "influence") * real(node, "influence");
    const double kill_squared = real(node, "kill_radius") * real(node, "kill_radius");
    const double bias = real(node, "source_bias"), inertia = real(node, "inertia"), tropism = real(node, "tropism");
    const double thickness = real(node, "thickness"), taper = real(node, "taper"), bed = real(node, "bed");
    const u64 seed = node_seed(recipe, node);
    std::vector<Attractor> attractors;
    attractors.reserve(attractor_count);
    for (u32 id = 0; id < attractor_count; ++id) {
        Vec2 chosen{};
        double best = -1.0;
        for (u64 attempt = 0; attempt < 8; ++attempt) {
            const u64 address = static_cast<u64>(id) * 8U + attempt;
            const u64 h = core::derive_seed(seed, core::splitmix64(address ^ 0x415454524143544fULL));
            const Vec2 p{unit(core::splitmix64(h ^ 0x58ULL)), unit(core::splitmix64(h ^ 0x59ULL))};
            const double density = (1.0 - bias) + bias * sample(source, width, height, p, false);
            if (density > best) { best = density; chosen = p; }
            if (unit(core::splitmix64(h ^ 0x414343455054ULL)) < density) { chosen = p; break; }
        }
        attractors.push_back({chosen, true});
    }
    std::vector<GrowthNode> tree;
    tree.reserve(maximum);
    const double root_phase = unit(core::splitmix64(seed ^ 0x524f4f5450484153ULL)) * 2.0 * std::numbers::pi_v<double>;
    for (u32 id = 0; id < roots; ++id) {
        const double angle = root_phase + static_cast<double>(id) * 2.0 * std::numbers::pi_v<double> / roots;
        const Vec2 direction{std::cos(angle), std::sin(angle)};
        tree.push_back({bounded({cx + direction.x * root_radius, cy + direction.y * root_radius}, false),
                        direction, kNoNode, kNoNode, kNoNode});
    }
    std::vector<Vec2> sums(maximum);
    std::vector<u32> counts(maximum);
    for (u32 tick = 0; tick < ticks && tree.size() < maximum; ++tick) {
        std::fill(sums.begin(), sums.end(), Vec2{}); std::fill(counts.begin(), counts.end(), 0U);
        const u32 previous_size = static_cast<u32>(tree.size());
        for (auto& attractor : attractors) {
            if (!attractor.alive) { continue; }
            double best = (std::numeric_limits<double>::max)();
            u32 nearest = 0;
            for (u32 index = 0; index < previous_size; ++index) {
                const Vec2 p = tree[index].position;
                const double dx = attractor.position.x - p.x, dy = attractor.position.y - p.y;
                const double distance = dx * dx + dy * dy;
                if (distance < best) { best = distance; nearest = index; }
            }
            if (best <= kill_squared) { attractor.alive = false; continue; }
            if (best > influence_squared) { continue; }
            const Vec2 direction = normalized({attractor.position.x - tree[nearest].position.x,
                                              attractor.position.y - tree[nearest].position.y});
            sums[nearest].x += direction.x; sums[nearest].y += direction.y; ++counts[nearest];
        }
        for (u32 index = 0; index < previous_size && tree.size() < maximum; ++index) {
            if (counts[index] == 0U) { continue; }
            Vec2 direction = normalized(sums[index]);
            direction = normalized({direction.x * (1.0 - inertia) + tree[index].direction.x * inertia,
                                    direction.y * (1.0 - inertia) + tree[index].direction.y * inertia + tropism});
            if (direction.x == 0.0 && direction.y == 0.0) { continue; }
            const Vec2 origin = tree[index].position;
            const Vec2 next{origin.x + direction.x * step_size, origin.y + direction.y * step_size};
            if (next.x < 0.0 || next.x > 1.0 || next.y < 0.0 || next.y > 1.0) { continue; }
            bool duplicate = false;
            for (u32 child = tree[index].first_child; child != kNoNode; child = tree[child].sibling) {
                const double dx = tree[child].position.x - next.x, dy = tree[child].position.y - next.y;
                if (dx * dx + dy * dy < step_size * step_size * 0.25) { duplicate = true; break; }
            }
            if (duplicate) { continue; }
            const u32 new_id = static_cast<u32>(tree.size()), sibling = tree[index].first_child;
            tree.push_back({next, direction, index, kNoNode, sibling}); tree[index].first_child = new_id;
        }
        if (tree.size() == previous_size) { break; }
    }
    std::vector<double> mass(tree.size(), 1.0);
    for (std::size_t reverse = tree.size(); reverse > 0; --reverse) {
        const std::size_t index = reverse - 1;
        if (tree[index].parent != kNoNode) { mass[tree[index].parent] += mass[index]; }
    }
    DiscoveryField result{width, height, std::vector<double>(static_cast<std::size_t>(width) * height)};
    for (std::size_t index = 0; index < result.values.size(); ++index) { result.values[index] = clamp01(source[index]) * bed; }
    const double total = static_cast<double>(tree.size());
    for (std::size_t index = 0; index < tree.size(); ++index) {
        const Vec2 origin = tree[index].parent == kNoNode ? tree[index].position : tree[tree[index].parent].position;
        const double radius = thickness * (1.0 + 2.0 * taper * std::sqrt(mass[index] / total));
        raster_segment(result, origin, tree[index].position, radius);
    }
    return result;
}

[[nodiscard]] DiscoveryField coupled_lattice(const core::Recipe& recipe, const core::NodeInstance& node,
    const u32 width, const u32 height, const std::span<const double> source) {
    const u32 size = static_cast<u32>(integer(node, "lattice_size"));
    const std::size_t count = static_cast<std::size_t>(size) * size;
    const u64 ticks = integer(node, "tick");
    const double dt = real(node, "dt"), diffusion = real(node, "diffusion"), inhibitor_spread = real(node, "inhibitor_spread");
    const double recovery = real(node, "recovery"), bias = real(node, "bias"), damping = real(node, "damping");
    const double drive = real(node, "drive"), gain = real(node, "source_gain"), anisotropy = real(node, "anisotropy");
    const double noise = real(node, "seed_noise"), contrast = real(node, "contrast");
    const bool repeat = enumeration(node, "boundary") == "repeat";
    const std::string& observe = enumeration(node, "observe");
    const u64 seed = node_seed(recipe, node);
    std::vector<double> activator(count), inhibitor(count), next_a(count), next_b(count), environment(count);
    for (u32 y = 0; y < size; ++y) {
        for (u32 x = 0; x < size; ++x) {
            const std::size_t index = index_of(size, x, y);
            const double stimulus = sample(source, width, height,
                {(static_cast<double>(x) + 0.5) / size, (static_cast<double>(y) + 0.5) / size}, repeat);
            const double jitter = unit(core::derive_seed(seed,
                core::splitmix64(static_cast<u64>(index) ^ 0x4c41545449434549ULL))) * 2.0 - 1.0;
            environment[index] = drive + gain * (stimulus - 0.5);
            activator[index] = -1.0 + 2.0 * stimulus + jitter * noise;
            inhibitor[index] = -0.45 + stimulus * 0.35 - jitter * noise * 0.1;
        }
    }
    const auto laplacian = [&](const std::vector<double>& field, const u32 x, const u32 y) noexcept {
        const double horizontal = field[index_of(size, resolve(static_cast<i64>(x) - 1, size, repeat), y)] +
                                  field[index_of(size, resolve(static_cast<i64>(x) + 1, size, repeat), y)];
        const double vertical = field[index_of(size, x, resolve(static_cast<i64>(y) - 1, size, repeat))] +
                                field[index_of(size, x, resolve(static_cast<i64>(y) + 1, size, repeat))];
        return horizontal * (1.0 + anisotropy) * 0.25 + vertical * (1.0 - anisotropy) * 0.25 - field[index_of(size, x, y)];
    };
    for (u64 tick = 0; tick < ticks; ++tick) {
        for (u32 y = 0; y < size; ++y) {
            for (u32 x = 0; x < size; ++x) {
                const std::size_t index = index_of(size, x, y);
                const double a = activator[index], b = inhibitor[index];
                const double reaction = a - a * a * a / 3.0 - b + environment[index];
                next_a[index] = std::clamp(a + dt * (reaction + diffusion * laplacian(activator, x, y)), -3.0, 3.0);
                next_b[index] = std::clamp(b + dt * (recovery * (a + bias - damping * b) +
                    inhibitor_spread * laplacian(inhibitor, x, y)), -3.0, 3.0);
            }
        }
        activator.swap(next_a); inhibitor.swap(next_b);
    }
    for (std::size_t index = 0; index < count; ++index) {
        double value = activator[index];
        if (observe == "inhibitor") { value = inhibitor[index]; }
        else if (observe == "difference") { value -= inhibitor[index]; }
        next_a[index] = clamp01(0.5 + value * contrast * 0.25);
    }
    DiscoveryField result{width, height, std::vector<double>(static_cast<std::size_t>(width) * height)};
    for (u32 y = 0; y < height; ++y) {
        for (u32 x = 0; x < width; ++x) {
            result.values[index_of(width, x, y)] = sample(next_a, size, size,
                {(static_cast<double>(x) + 0.5) / width, (static_cast<double>(y) + 0.5) / height}, repeat);
        }
    }
    return result;
}
}  // namespace

bool is_discovery_node(const std::string_view type_id) noexcept {
    return type_id == "core.discovery.recursive_fold" || type_id == "core.discovery.curl_transport" ||
           is_discovery_temporal_node(type_id);
}
bool is_discovery_temporal_node(const std::string_view type_id) noexcept {
    return type_id == "core.discovery.colonization" || type_id == "core.discovery.coupled_lattice";
}
bool output_uses_discovery_nodes(const core::Recipe& recipe, const std::string_view output_name) {
    const auto reachable = reachable_nodes(recipe, output_name);
    return std::any_of(recipe.nodes.begin(), recipe.nodes.end(), [&](const core::NodeInstance& node) {
        return reachable.contains(node.id) && is_discovery_node(node.type_id);
    });
}

core::Result<DiscoveryResourceEstimate, DiscoveryError> estimate_discovery_resources(
    const core::NodeInstance& node, const u32 width, const u32 height) {
    if (!is_discovery_node(node.type_id)) {
        return core::Result<DiscoveryResourceEstimate, DiscoveryError>::failure(error(
            DiscoveryErrorCode::unsupported_node, "unknown discovery node type '" + node.type_id + "'"));
    }
    if (!valid_parameters(node)) {
        return core::Result<DiscoveryResourceEstimate, DiscoveryError>::failure(error(
            DiscoveryErrorCode::invalid_input, "discovery node has invalid, duplicate, missing or unsupported parameters"));
    }
    const u64 pixels = static_cast<u64>(width) * height;
    if (width == 0 || height == 0 || pixels > kMaximumDiscoveryPixels) {
        return core::Result<DiscoveryResourceEstimate, DiscoveryError>::failure(error(
            DiscoveryErrorCode::resource_limit, "discovery dimensions exceed the canonical 4,194,304 pixel limit"));
    }
    DiscoveryResourceEstimate estimate{pixels, pixels * 8U};
    if (node.type_id == "core.discovery.recursive_fold") {
        estimate.work_units = pixels * (integer(node, "iterations") + 1U);
    } else if (node.type_id == "core.discovery.curl_transport") {
        estimate.work_units = pixels * (integer(node, "steps") * 3U + 1U);
        estimate.working_bytes = pixels * 24U;
    } else if (node.type_id == "core.discovery.colonization") {
        const u64 count = integer(node, "max_nodes"), ticks = integer(node, "tick"), attractors = integer(node, "attractors");
        const double extent = real(node, "step_size") + 6.0 * real(node, "thickness") +
            1.5 / static_cast<double>((std::min)(width, height));
        const u64 raster_width = (std::min)(static_cast<u64>(width), static_cast<u64>(std::ceil(extent * width)) + 4U);
        const u64 raster_height = (std::min)(static_cast<u64>(height), static_cast<u64>(std::ceil(extent * height)) + 4U);
        // Tick zero still initializes source-conditioned sites and node arrays.
        estimate.work_units += attractors * 8U + count * 4U +
            (attractors * count + count * count) * ticks + count * raster_width * raster_height;
        estimate.working_bytes += count * 128U + attractors * 32U;
    } else {
        const u64 side = integer(node, "lattice_size"), cells = side * side;
        estimate.work_units += cells * (integer(node, "tick") + 1U) * 10U;
        estimate.working_bytes += cells * 40U;
    }
    if (estimate.work_units > kMaximumDiscoveryWork) {
        return core::Result<DiscoveryResourceEstimate, DiscoveryError>::failure(error(
            DiscoveryErrorCode::resource_limit,
            "discovery operator exceeds 134,217,728 conservative work units; reduce tick, steps, population or dimensions"));
    }
    return core::Result<DiscoveryResourceEstimate, DiscoveryError>::success(estimate);
}

core::Result<DiscoveryField, DiscoveryError> evaluate_discovery_node(
    const core::Recipe& recipe, const core::NodeInstance& node, const u32 width, const u32 height,
    const std::span<const double> source, const std::span<const double> potential) {
    auto estimate = estimate_discovery_resources(node, width, height);
    if (estimate.is_error()) { return core::Result<DiscoveryField, DiscoveryError>::failure(estimate.error()); }
    const std::size_t count = static_cast<std::size_t>(width) * height;
    const std::size_t potential_count = node.type_id == "core.discovery.curl_transport" ? count : 0U;
    if (source.size() != count || potential.size() != potential_count ||
        std::any_of(source.begin(), source.end(), [](const double value) { return !std::isfinite(value); }) ||
        std::any_of(potential.begin(), potential.end(), [](const double value) { return !std::isfinite(value); })) {
        return core::Result<DiscoveryField, DiscoveryError>::failure(error(
            DiscoveryErrorCode::invalid_input, "discovery input fields must match the raster dimensions and contain finite values"));
    }
    try {
        DiscoveryField result;
        if (node.type_id == "core.discovery.recursive_fold") { result = recursive_fold(recipe, node, width, height, source); }
        else if (node.type_id == "core.discovery.curl_transport") { result = curl_transport(node, width, height, source, potential); }
        else if (node.type_id == "core.discovery.colonization") { result = colonization(recipe, node, width, height, source); }
        else { result = coupled_lattice(recipe, node, width, height, source); }
        return core::Result<DiscoveryField, DiscoveryError>::success(std::move(result));
    } catch (const std::bad_alloc&) {
        return core::Result<DiscoveryField, DiscoveryError>::failure(error(
            DiscoveryErrorCode::resource_limit, "discovery could not allocate its bounded working set"));
    }
}

core::Result<core::Recipe, DiscoveryError> discovery_recipe_at_tick(
    const core::Recipe& recipe, const u64 tick, const std::string_view output_name) {
    const auto validation = core::validate_recipe(recipe);
    if (!validation.empty()) {
        return core::Result<core::Recipe, DiscoveryError>::failure(error(
            DiscoveryErrorCode::invalid_input, "discovery observation requires a valid recipe: " + validation.front().message));
    }
    const auto reachable = reachable_nodes(recipe, output_name);
    if (reachable.empty()) {
        return core::Result<core::Recipe, DiscoveryError>::failure(error(
            DiscoveryErrorCode::invalid_input, "discovery observation references a missing output"));
    }
    core::Recipe observed = recipe;
    for (auto& node : observed.nodes) {
        if (!reachable.contains(node.id)) { continue; }
        const auto* metadata = core::builtin_node_registry().find(node.type_id);
        if (metadata == nullptr || node.type_id.starts_with("core.motion.") || node.type_id == "core.palette.cycle" ||
            node.type_id.starts_with("core.loop.") || metadata->state_class == core::NodeStateClass::state_boundary) {
            return core::Result<core::Recipe, DiscoveryError>::failure(error(DiscoveryErrorCode::unsupported_node,
                "discovery fixed-tick graphs cannot mix particle, palette-clock, analytic-loop or delay-boundary execution; offending node '" + node.id + "'"));
        }
        if (!is_discovery_temporal_node(node.type_id)) { continue; }
        const auto spec = std::find_if(metadata->parameters.begin(), metadata->parameters.end(),
            [](const core::ParameterSpec& value) { return value.name == "tick"; });
        if (spec == metadata->parameters.end() || !spec->domain.integer_max || tick > static_cast<u64>(*spec->domain.integer_max)) {
            return core::Result<core::Recipe, DiscoveryError>::failure(error(
                DiscoveryErrorCode::resource_limit, "requested tick exceeds the discovery node's explicit tick limit"));
        }
        const auto assignment = std::find_if(node.parameters.begin(), node.parameters.end(),
            [](const core::ParameterAssignment& value) { return value.name == "tick"; });
        if (assignment == node.parameters.end()) {
            return core::Result<core::Recipe, DiscoveryError>::failure(error(
                DiscoveryErrorCode::invalid_input, "discovery temporal node is missing its explicit tick"));
        }
        assignment->value = static_cast<i64>(tick);
    }
    return core::Result<core::Recipe, DiscoveryError>::success(std::move(observed));
}
}  // namespace artminer::nodes
