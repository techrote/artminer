#include "app/discovery_window.hpp"

#include <commdlg.h>
#include <commctrl.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "app/discovery_preview.hpp"
#include "core/breeding.hpp"
#include "core/local_text.hpp"
#include "export/export.hpp"
#include "nodes/motion_evaluator.hpp"
#include "platform/windows/browser_store.hpp"
#include "platform/windows/lineage_store.hpp"
#include "quarry/discovery.hpp"

namespace artminer::app {
namespace {
constexpr wchar_t kClassName[] = L"ArtMinerDiscoveryStudio";
constexpr UINT_PTR kPollTimer = 71U;
constexpr std::size_t kPageSize = 16U;
constexpr std::size_t kSelectedSlot = 16U;
constexpr std::size_t kParentASlot = 17U;
constexpr std::size_t kParentBSlot = 18U;
constexpr int kGridTop = 243;
constexpr int kSideWidth = 414;

enum ControlId : int {
    new_search = 8100, resume, open_archive, cancel, add_founder, centre,
    history_back, history_forward, seed, budget, workers, sample_size,
    tick, frames, stride, radius, exploration, adaptive, strategy,
    family_parameters, family_seed, family_topology, family_crossover,
    allowed_types, objective_a, objective_b, axis_x, axis_x_min, axis_x_max, axis_x_bins,
    axis_y, axis_y_min, axis_y_max, axis_y_bins, constraint_enabled, constraint_name,
    constraint_min, constraint_max, node_choice, lock_node, parameter_choice, lock_parameter,
    archive_view, page_previous, page_next, selected_edit, selected_save, selected_favourite,
    selected_export, clear_cache, descriptor_map, detail_text, preview_selected,
    preview_parent_a, preview_parent_b, founder_summary, lock_summary, status,
    progress_bar, page_summary, clear_locks, tile_first = 8200
};
struct Visual final {
    core::u32 width{0U};
    core::u32 height{0U};
    std::vector<core::u8> bgra;
    std::wstring label;
    std::wstring error;
};
struct SearchMailbox final {
    std::mutex mutex;
    core::u64 generation{0U};
    std::optional<quarry::DiscoveryProgress> progress;
    std::shared_ptr<const quarry::DiscoverySnapshot> snapshot;
    std::string error;
    bool complete{false};
};
struct ExportMailbox final {
    std::mutex mutex;
    std::wstring message;
    bool complete{false};
};
struct ParameterChoice final { std::string node; std::string name; };
struct ControlPlacement final { HWND window{nullptr}; int x{0}; int y{0}; int width{0}; int height{0}; };
struct State final {
    HWND window{nullptr};
    HWND owner{nullptr};
    platform::windows::WorkspaceLayout workspace;
    DiscoveryAdoptCallback adopt;
    bool standalone{false};
    bool closing{false};
    std::map<int, HWND> controls;
    std::vector<ControlPlacement> top_controls;
    std::vector<core::Recipe> founders;
    core::ParameterLocks parameter_locks;
    core::StructuralLocks structural_locks;
    std::vector<ParameterChoice> parameters;
    std::vector<std::string> node_ids;
    std::optional<quarry::DiscoveryManifest> manifest;
    std::filesystem::path manifest_path;
    std::shared_ptr<const quarry::DiscoverySnapshot> snapshot;
    std::vector<core::u32> listed;
    std::optional<core::u32> selected;
    std::optional<core::u32> bin_filter;
    std::size_t page{0U};
    std::vector<std::filesystem::path> campaigns;
    std::size_t campaign_position{0U};
    std::unique_ptr<DiscoveryPreviewPool> previews;
    core::u64 preview_generation{0U};
    std::array<Visual, 19U> visuals;
    std::thread search_thread;
    std::thread export_thread;
    std::unique_ptr<quarry::CancellationToken> cancellation;
    std::atomic<bool> search_running{false};
    std::atomic<bool> export_running{false};
    std::shared_ptr<SearchMailbox> mailbox{std::make_shared<SearchMailbox>()};
    std::shared_ptr<ExportMailbox> export_mailbox{std::make_shared<ExportMailbox>()};
    core::u64 run_generation{0U};
    std::wstring last_status{L"Choose a seed system, set constraints, and start a bounded discovery campaign."};
};
struct CreationContext final { std::unique_ptr<State> state; };

[[nodiscard]] std::wstring widen(const std::string_view text) {
    if (text.empty()) return {};
    if (text.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return L"<text too long>";
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (count <= 0) return L"<invalid UTF-8>";
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), result.data(), count);
    return result;
}
[[nodiscard]] HWND control(const State& state, const int id) {
    const auto found = state.controls.find(id);
    return found == state.controls.end() ? nullptr : found->second;
}
[[nodiscard]] std::wstring text_of(const HWND window) {
    if (window == nullptr) return {};
    const int length = GetWindowTextLengthW(window);
    if (length <= 0 || length > 32768) return {};
    std::wstring result(static_cast<std::size_t>(length) + 1U, L'\0');
    const int copied = GetWindowTextW(window, result.data(), length + 1);
    if (copied <= 0) return {};
    result.resize(static_cast<std::size_t>(copied));
    return result;
}
[[nodiscard]] std::string ascii_of(const HWND window) {
    const auto wide = text_of(window);
    std::string result;
    result.reserve(wide.size());
    for (const wchar_t value : wide) {
        if (static_cast<unsigned int>(value) > 127U) return {};
        result.push_back(static_cast<char>(value));
    }
    return result;
}
void set_status(State& state, std::wstring message) {
    state.last_status = std::move(message);
    SetWindowTextW(control(state, status), state.last_status.c_str());
}
void set_text(const State& state, const int id, const std::wstring& text) { SetWindowTextW(control(state, id), text.c_str()); }
[[nodiscard]] bool checked(const State& state, const int id) { return SendMessageW(control(state, id), BM_GETCHECK, 0U, 0) == BST_CHECKED; }
void check(const State& state, const int id, const bool value) { SendMessageW(control(state, id), BM_SETCHECK, value ? BST_CHECKED : BST_UNCHECKED, 0); }
[[nodiscard]] int combo_index(const State& state, const int id) {
    const LRESULT result = SendMessageW(control(state, id), CB_GETCURSEL, 0U, 0);
    return result == CB_ERR ? -1 : static_cast<int>(result);
}
void select_combo_text(const State& state, const int id, const std::string_view text) {
    const auto value = widen(text);
    const LRESULT found = SendMessageW(control(state, id), CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(value.c_str()));
    if (found != CB_ERR) SendMessageW(control(state, id), CB_SETCURSEL, static_cast<WPARAM>(found), 0);
}
[[nodiscard]] bool read_unsigned(const State& state, const int id, core::u64& value) {
    const auto text = ascii_of(control(state, id));
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return !text.empty() && parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}
[[nodiscard]] bool read_number(const State& state, const int id, double& value) {
    const auto text = ascii_of(control(state, id));
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, std::chars_format::general);
    return !text.empty() && parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && std::isfinite(value);
}
[[nodiscard]] const quarry::DiscoveryCandidate* candidate(const State& state, const core::u32 index) {
    if (!state.snapshot || index >= state.snapshot->candidates.size()) return nullptr;
    const auto& value = state.snapshot->candidates[index];
    return value.index == index ? &value : nullptr;
}
[[nodiscard]] const quarry::DiscoveryCandidate* selected_candidate(const State& state) { return state.selected ? candidate(state, *state.selected) : nullptr; }
[[nodiscard]] std::optional<core::u32> parent_index(const State& state, const std::size_t which) {
    const auto* selected = selected_candidate(state);
    if (selected == nullptr || which >= selected->parent_fingerprints.size()) return std::nullopt;
    if (which < selected->parent_indices.size()) {
        const auto index = selected->parent_indices[which];
        const auto* value = candidate(state, index);
        if (value != nullptr && value->recipe_fingerprint == selected->parent_fingerprints[which]) return index;
    }
    for (const auto& value : state.snapshot->candidates) if (value.recipe_fingerprint == selected->parent_fingerprints[which]) return value.index;
    return std::nullopt;
}
void refresh_lock_choices(State& state) {
    SendMessageW(control(state, node_choice), CB_RESETCONTENT, 0U, 0);
    SendMessageW(control(state, parameter_choice), CB_RESETCONTENT, 0U, 0);
    state.node_ids.clear(); state.parameters.clear();
    if (!state.founders.empty()) for (const auto& node : state.founders.front().nodes) {
        state.node_ids.push_back(node.id);
        const auto label = (state.structural_locks.node_locked(node.id) ? L"[locked] " : L"[ ] ") + widen(node.id + " : " + node.type_id);
        SendMessageW(control(state, node_choice), CB_ADDSTRING, 0U, reinterpret_cast<LPARAM>(label.c_str()));
        const auto* metadata = core::builtin_node_registry().find(node.type_id);
        if (metadata == nullptr) continue;
        for (const auto& parameter : metadata->parameters) {
            state.parameters.push_back({node.id, parameter.name});
            const auto parameter_label = (state.parameter_locks.locked(node.id, parameter) ? L"[locked] " : L"[ ] ") + widen(node.id + "." + parameter.name);
            SendMessageW(control(state, parameter_choice), CB_ADDSTRING, 0U, reinterpret_cast<LPARAM>(parameter_label.c_str()));
        }
    }
    if (!state.node_ids.empty()) SendMessageW(control(state, node_choice), CB_SETCURSEL, 0U, 0);
    if (!state.parameters.empty()) SendMessageW(control(state, parameter_choice), CB_SETCURSEL, 0U, 0);
    set_text(state, lock_summary, L"Locks: " + std::to_wstring(state.parameter_locks.parameter_count()) + L" values, " +
        std::to_wstring(state.parameter_locks.group_count()) + L" groups, " + std::to_wstring(state.structural_locks.size()) + L" nodes");
    set_text(state, founder_summary, std::to_wstring(state.founders.size()) + L" founder(s)" +
        (state.founders.empty() ? L"" : L" | " + widen(core::semantic_fingerprint(state.founders.front()).substr(0U, 12U))));
}
void refresh_enabled(State& state) {
    const bool ready = !state.search_running.load(std::memory_order_acquire) && !state.closing;
    for (const int id : {new_search, resume, open_archive, add_founder, centre}) EnableWindow(control(state, id), ready);
    EnableWindow(control(state, cancel), !ready && !state.closing);
    EnableWindow(control(state, history_back), ready && state.campaign_position > 0U);
    EnableWindow(control(state, history_forward), ready && state.campaign_position + 1U < state.campaigns.size());
    const auto* value = selected_candidate(state);
    const bool selected = value != nullptr && value->rendered && !state.closing;
    for (const int id : {selected_save, selected_favourite}) EnableWindow(control(state, id), selected);
    EnableWindow(control(state, selected_edit), selected && static_cast<bool>(state.adopt));
    EnableWindow(control(state, selected_export), selected && !state.export_running.load(std::memory_order_acquire));
}
void show_selected_details(State& state) {
    const auto* value = selected_candidate(state);
    if (value == nullptr) {
        set_text(state, detail_text, L"Select a specimen to inspect descriptors, graph and ordered parents.\r\n\r\nDescriptor bins guide exploration; archive admission is not artistic acceptance.");
        refresh_enabled(state); return;
    }
    std::ostringstream description;
    description.imbue(std::locale::classic());
    description << "Candidate " << value->index << " | generation " << value->generation << '\n'
        << "Recipe " << value->recipe_fingerprint << '\n' << "Pixels " << value->pixel_fingerprint << '\n'
        << "Operation " << value->operation << " | seed " << value->operation_seed << '\n'
        << "Radius " << value->mutation_strength << " | " << value->disposition << '\n';
    if (state.manifest) {
        const auto& sampling = state.manifest->config;
        const bool stored = sampling.animation.frame_count == 1U && sampling.animation.first_tick == 0U;
        description << "Recorded sample " << sampling.render_width << 'x' << sampling.render_height
            << " | " << (stored ? "stored recipe observation" : "explicit ticks")
            << " | first " << sampling.animation.first_tick << ", frames " << sampling.animation.frame_count
            << ", stride " << sampling.animation.tick_stride << '\n';
    }
    if (value->duplicate_of) description << "Near duplicate of " << *value->duplicate_of << '\n';
    for (std::size_t index = 0U; index < value->parent_fingerprints.size(); ++index) description << "Parent " << (index == 0U ? 'A' : 'B') << ": " << value->parent_fingerprints[index] << '\n';
    description << "\nDescriptors (fixed domains 0..1)\n" << std::fixed << std::setprecision(4);
    for (const auto& descriptor : value->descriptors) description << descriptor.name << " = " << descriptor.value << '\n';
    description << "\nGraph " << value->recipe.nodes.size() << " nodes, " << value->recipe.edges.size() << " edges\n";
    for (const auto& node : value->recipe.nodes) description << node.id << " : " << node.type_id << " v" << node.semantic_version << '\n';
    for (const auto& edge : value->recipe.edges) description << edge.from_node << '.' << edge.from_port << " -> " << edge.to_node << '.' << edge.to_port << '\n';
    if (const auto parent = parent_index(state, 0U); parent) {
        const auto* before = candidate(state, *parent);
        if (before != nullptr) description << "\nChanges from parent A\n" << core::format_recipe_diff(core::diff_recipes(before->recipe, value->recipe));
    }
    std::wstring text;
    for (const wchar_t character : widen(description.str())) { if (character == L'\n') text.push_back(L'\r'); text.push_back(character); }
    set_text(state, detail_text, text); refresh_enabled(state);
}
void request_previews(State& state) {
    if (!state.previews || state.closing) return;
    std::vector<DiscoveryPreviewRequest> requests;
    for (auto& visual : state.visuals) visual = {};
    const core::u64 first_tick = state.manifest ? state.manifest->config.animation.first_tick : 0U;
    const bool fixed_tick = state.manifest && (first_tick != 0U || state.manifest->config.animation.frame_count > 1U);
    const auto add = [&](const core::u32 index, const std::size_t slot, const core::u32 size, const std::wstring& prefix) {
        const auto* value = candidate(state, index);
        if (value == nullptr) return;
        state.visuals[slot].label = prefix + L"#" + std::to_wstring(index) + L" " + widen(value->recipe_fingerprint.substr(0U, 7U));
        if (!value->rendered) { state.visuals[slot].error = widen(value->disposition); return; }
        core::Recipe preview = value->recipe;
        core::u32 dimension = size;
        if (slot < kPageSize && state.manifest) {
            preview.render.width = state.manifest->config.render_width; preview.render.height = state.manifest->config.render_height;
            dimension = (std::max)(preview.render.width, preview.render.height);
        }
        requests.push_back({slot, std::move(preview), first_tick, dimension, fixed_tick});
    };
    for (std::size_t slot = 0U; slot < kPageSize; ++slot) {
        const std::size_t index = state.page * kPageSize + slot;
        if (index < state.listed.size()) add(state.listed[index], slot, 160U, L"");
    }
    if (state.selected) add(*state.selected, kSelectedSlot, 320U, L"Selected ");
    if (const auto parent = parent_index(state, 0U); parent) add(*parent, kParentASlot, 128U, L"Parent A ");
    if (const auto parent = parent_index(state, 1U); parent) add(*parent, kParentBSlot, 128U, L"Parent B ");
    auto submitted = state.previews->submit(std::move(requests));
    if (submitted.is_error()) set_status(state, widen(submitted.error()));
    else state.preview_generation = submitted.value();
    for (std::size_t slot = 0U; slot < kPageSize; ++slot) InvalidateRect(control(state, tile_first + static_cast<int>(slot)), nullptr, FALSE);
    for (const int id : {preview_selected, preview_parent_a, preview_parent_b}) InvalidateRect(control(state, id), nullptr, FALSE);
}
void refresh_listing(State& state) {
    state.listed.clear();
    if (state.snapshot) {
        if (combo_index(state, archive_view) == 1) {
            for (const auto& value : state.snapshot->candidates) {
                if (!state.bin_filter || (state.manifest && value.bin_coordinates.size() >= 2U &&
                    value.bin_coordinates[0] + value.bin_coordinates[1] * state.manifest->config.axes[0].bins == *state.bin_filter)) state.listed.push_back(value.index);
            }
        } else for (const auto& cell : state.snapshot->cells) {
            if (!state.bin_filter || cell.flat_index == *state.bin_filter) state.listed.insert(state.listed.end(), cell.elite_indices.begin(), cell.elite_indices.end());
        }
    }
    const std::size_t pages = (std::max)(std::size_t{1U}, (state.listed.size() + kPageSize - 1U) / kPageSize);
    state.page = (std::min)(state.page, pages - 1U);
    set_text(state, page_summary, L"Page " + std::to_wstring(state.page + 1U) + L" / " + std::to_wstring(pages) +
        L" | " + std::to_wstring(state.listed.size()) + (state.bin_filter ? L" in selected bin" : L" specimens"));
    EnableWindow(control(state, page_previous), state.page > 0U); EnableWindow(control(state, page_next), state.page + 1U < pages);
    if (state.selected && candidate(state, *state.selected) == nullptr) state.selected.reset();
    if (!state.selected && !state.listed.empty()) state.selected = state.listed.front();
    show_selected_details(state); request_previews(state); InvalidateRect(control(state, descriptor_map), nullptr, FALSE);
}
void choose_candidate(State& state, const core::u32 index) {
    if (candidate(state, index) == nullptr) return;
    state.selected = index; show_selected_details(state); request_previews(state); InvalidateRect(control(state, descriptor_map), nullptr, FALSE);
}
[[nodiscard]] bool read_config(State& state, quarry::DiscoveryConfig& config) {
    config.parameter_locks = state.parameter_locks; config.structural_locks = state.structural_locks;
    core::u64 seed_value = 0U, budget_value = 0U, size_value = 0U, tick_value = 0U, frame_value = 0U, stride_value = 0U, worker_value = 0U;
    if (!read_unsigned(state, seed, seed_value) || !read_unsigned(state, budget, budget_value) || !read_unsigned(state, workers, worker_value) ||
        !read_unsigned(state, sample_size, size_value) || !read_unsigned(state, tick, tick_value) || !read_unsigned(state, frames, frame_value) || !read_unsigned(state, stride, stride_value) ||
        budget_value < 1U || budget_value > quarry::kMaximumDiscoveryCandidates || worker_value < 1U || worker_value > quarry::kMaximumDiscoveryWorkers ||
        size_value < 16U || size_value > 256U || tick_value > nodes::kMaximumAnimationTick || frame_value < 1U || frame_value > quarry::kMaximumAnimationSamples ||
        stride_value < 1U || stride_value > nodes::kMaximumAnimationTick) {
        set_status(state, L"Use a valid seed; budget 1..4096; workers 1..8; sample side 16..256; ticks 0..16384; frames 1..16 and positive stride.");
        return false;
    }
    config.root_seed = seed_value; config.candidate_count = static_cast<core::u32>(budget_value);
    config.render_width = static_cast<core::u32>(size_value); config.render_height = static_cast<core::u32>(size_value);
    config.animation = {tick_value, static_cast<core::u32>(frame_value), static_cast<core::u32>(stride_value)};
    if (!read_number(state, radius, config.mutation_strength) || config.mutation_strength < 0.0 || config.mutation_strength > 1.0 ||
        !read_number(state, exploration, config.exploration) || config.exploration < 0.0 || config.exploration > 1.0) {
        set_status(state, L"Mutation radius and founder exploration fraction must each be within 0..1."); return false;
    }
    config.adaptive_radius = checked(state, adaptive);
    config.strategy = combo_index(state, strategy) == 1 ? quarry::DiscoveryStrategy::quarry_baseline : quarry::DiscoveryStrategy::quality_diversity;
    config.families.clear();
    if (checked(state, family_parameters)) config.families.push_back(quarry::DiscoveryMutationFamily::parameters);
    if (checked(state, family_seed)) config.families.push_back(quarry::DiscoveryMutationFamily::seed);
    if (checked(state, family_topology)) config.families.push_back(quarry::DiscoveryMutationFamily::topology);
    if (checked(state, family_crossover)) config.families.push_back(quarry::DiscoveryMutationFamily::crossover);
    if (config.families.empty()) { set_status(state, L"Enable at least one mutation family."); return false; }
    switch (combo_index(state, allowed_types)) {
    case 1: config.allowed_node_prefixes = {"core.discovery."}; break;
    case 2: config.allowed_node_prefixes = {"core.scalar.", "core.vector.", "core.discovery."}; break;
    case 3: config.allowed_node_prefixes = {"core.colour.", "core.palette.", "core.image."}; break;
    default: config.allowed_node_prefixes.clear(); break;
    }
    config.axes.clear();
    for (const auto ids : {std::array<int, 4>{axis_x, axis_x_min, axis_x_max, axis_x_bins}, std::array<int, 4>{axis_y, axis_y_min, axis_y_max, axis_y_bins}}) {
        quarry::DiscoveryAxis axis; axis.descriptor = ascii_of(control(state, ids[0]));
        core::u64 bins = 0U;
        if (!read_number(state, ids[1], axis.minimum) || !read_number(state, ids[2], axis.maximum) || !read_unsigned(state, ids[3], bins) || bins < 2U || bins > 32U) {
            set_status(state, L"Archive axes need numeric bounds and 2..32 bins per axis."); return false;
        }
        axis.bins = static_cast<core::u32>(bins); config.axes.push_back(std::move(axis));
    }
    config.constraints.clear();
    if (checked(state, constraint_enabled)) {
        quarry::DiscoveryConstraint constraint; constraint.descriptor = ascii_of(control(state, constraint_name));
        if (!read_number(state, constraint_min, constraint.minimum) || !read_number(state, constraint_max, constraint.maximum)) {
            set_status(state, L"The admission constraint needs numeric minimum and maximum values."); return false;
        }
        config.constraints.push_back(std::move(constraint));
    }
    config.objectives = {{ascii_of(control(state, objective_a)), true}, {ascii_of(control(state, objective_b)), true}};
    return true;
}
void write_controls(State& state, const quarry::DiscoveryConfig& config) {
    set_text(state, seed, std::to_wstring(config.root_seed)); set_text(state, budget, std::to_wstring(config.candidate_count));
    set_text(state, sample_size, std::to_wstring(config.render_width)); set_text(state, tick, std::to_wstring(config.animation.first_tick));
    set_text(state, frames, std::to_wstring(config.animation.frame_count)); set_text(state, stride, std::to_wstring(config.animation.tick_stride));
    set_text(state, radius, std::to_wstring(config.mutation_strength)); set_text(state, exploration, std::to_wstring(config.exploration)); check(state, adaptive, config.adaptive_radius);
    SendMessageW(control(state, strategy), CB_SETCURSEL, config.strategy == quarry::DiscoveryStrategy::quarry_baseline ? 1U : 0U, 0);
    const auto enabled = [&](const quarry::DiscoveryMutationFamily family) { return std::find(config.families.begin(), config.families.end(), family) != config.families.end(); };
    check(state, family_parameters, enabled(quarry::DiscoveryMutationFamily::parameters)); check(state, family_seed, enabled(quarry::DiscoveryMutationFamily::seed));
    check(state, family_topology, enabled(quarry::DiscoveryMutationFamily::topology)); check(state, family_crossover, enabled(quarry::DiscoveryMutationFamily::crossover));
    for (std::size_t index = 0U; index < (std::min)(std::size_t{2U}, config.axes.size()); ++index) {
        const auto& axis = config.axes[index];
        const auto ids = index == 0U ? std::array<int, 4>{axis_x, axis_x_min, axis_x_max, axis_x_bins} : std::array<int, 4>{axis_y, axis_y_min, axis_y_max, axis_y_bins};
        select_combo_text(state, ids[0], axis.descriptor); set_text(state, ids[1], std::to_wstring(axis.minimum));
        set_text(state, ids[2], std::to_wstring(axis.maximum)); set_text(state, ids[3], std::to_wstring(axis.bins));
    }
    if (!config.objectives.empty()) select_combo_text(state, objective_a, config.objectives[0].descriptor);
    if (config.objectives.size() > 1U) select_combo_text(state, objective_b, config.objectives[1].descriptor);
    check(state, constraint_enabled, !config.constraints.empty());
    if (!config.constraints.empty()) {
        select_combo_text(state, constraint_name, config.constraints.front().descriptor);
        set_text(state, constraint_min, std::to_wstring(config.constraints.front().minimum)); set_text(state, constraint_max, std::to_wstring(config.constraints.front().maximum));
    }
    const int allowed = config.allowed_node_prefixes == std::vector<std::string>{"core.discovery."} ? 1 :
        (config.allowed_node_prefixes == std::vector<std::string>{"core.scalar.", "core.vector.", "core.discovery."} ? 2 :
        (config.allowed_node_prefixes == std::vector<std::string>{"core.colour.", "core.palette.", "core.image."} ? 3 : 0));
    SendMessageW(control(state, allowed_types), CB_SETCURSEL, static_cast<WPARAM>(allowed), 0);
    state.parameter_locks = config.parameter_locks; state.structural_locks = config.structural_locks; refresh_lock_choices(state);
}

void remember_campaign(State& state, const std::filesystem::path& path) {
    if (!state.campaigns.empty() && state.campaigns[state.campaign_position] == path) return;
    if (!state.campaigns.empty()) state.campaigns.resize(state.campaign_position + 1U);
    if (state.campaigns.size() == 64U) state.campaigns.erase(state.campaigns.begin());
    state.campaigns.push_back(path); state.campaign_position = state.campaigns.size() - 1U;
}
void start_worker(State& state) {
    if (state.search_running.load(std::memory_order_acquire) || state.manifest_path.empty()) return;
    core::u64 worker_count = 0U;
    if (!read_unsigned(state, workers, worker_count) || worker_count < 1U || worker_count > quarry::kMaximumDiscoveryWorkers) {
        set_status(state, L"Worker count must be within 1..8."); return;
    }
    if (state.search_thread.joinable()) state.search_thread.join();
    state.cancellation = std::make_unique<quarry::CancellationToken>();
    auto* cancellation = state.cancellation.get();
    const auto path = state.manifest_path; const auto mailbox = state.mailbox; const core::u64 generation = ++state.run_generation;
    {
        std::lock_guard lock(mailbox->mutex);
        mailbox->generation = generation; mailbox->snapshot.reset(); mailbox->progress.reset(); mailbox->error.clear(); mailbox->complete = false;
    }
    state.search_running.store(true, std::memory_order_release); auto* running = &state.search_running;
    try {
        state.search_thread = std::thread([mailbox, cancellation, path, worker_count, generation, running]() {
            try {
                auto result = quarry::run_discovery(path, static_cast<core::u32>(worker_count), cancellation,
                    [mailbox, path, generation](const quarry::DiscoveryProgress& progress) {
                        std::shared_ptr<const quarry::DiscoverySnapshot> view;
                        // The engine invokes this after the whole epoch is durable.
                        if (progress.committed > 0U && (progress.committed <= 16U || progress.committed % 64U == 0U || progress.complete || progress.cancelled)) {
                            auto loaded = quarry::read_discovery_snapshot(path);
                            if (loaded.is_ok()) view = std::make_shared<const quarry::DiscoverySnapshot>(std::move(loaded).value());
                        }
                        std::lock_guard lock(mailbox->mutex);
                        if (mailbox->generation != generation) return;
                        mailbox->progress = progress; if (view) mailbox->snapshot = std::move(view);
                    });
                std::lock_guard lock(mailbox->mutex);
                if (mailbox->generation == generation) {
                    if (result.is_ok()) mailbox->snapshot = std::make_shared<const quarry::DiscoverySnapshot>(std::move(result).value());
                    else mailbox->error = result.error().message;
                    mailbox->complete = true;
                }
            } catch (const std::exception& error) {
                std::lock_guard lock(mailbox->mutex); mailbox->error = error.what(); mailbox->complete = true;
            } catch (...) {
                std::lock_guard lock(mailbox->mutex); mailbox->error = "unexpected discovery worker failure"; mailbox->complete = true;
            }
            running->store(false, std::memory_order_release);
        });
    } catch (const std::exception& error) {
        state.search_running.store(false, std::memory_order_release);
        set_status(state, L"Could not start search worker: " + widen(error.what())); refresh_enabled(state); return;
    }
    set_status(state, L"Searching with canonical CPU samples. Frontiers and commit ordering are independent of worker count."); refresh_enabled(state);
}
void new_campaign(State& state) {
    if (state.search_running.load(std::memory_order_acquire)) return;
    quarry::DiscoveryConfig config;
    if (!read_config(state, config)) return;
    auto made = quarry::make_discovery_manifest(state.founders, std::move(config));
    if (made.is_error()) { set_status(state, L"Settings rejected: " + widen(made.error().message)); return; }
    const auto directory = state.workspace.recipes / L"discovery"; std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) { set_status(state, L"Could not create discovery directory: " + widen(error.message())); return; }
    const auto path = directory / (made.value().identity + ".amd");
    if (std::filesystem::exists(path, error)) {
        auto existing = quarry::read_discovery_manifest(path);
        if (existing.is_error() || existing.value().identity != made.value().identity) {
            set_status(state, L"An incompatible file already occupies this manifest path; it was preserved."); return;
        }
    } else {
        auto written = quarry::write_discovery_manifest(path, made.value());
        if (written.is_error()) { set_status(state, L"Could not save campaign: " + widen(written.error().message)); return; }
    }
    state.manifest = std::move(made).value(); state.manifest_path = path;
    state.snapshot.reset(); state.selected.reset(); state.bin_filter.reset(); state.page = 0U;
    remember_campaign(state, path); refresh_listing(state); start_worker(state);
}
[[nodiscard]] std::optional<std::filesystem::path> choose_file(const State& state, const bool archive) {
    std::vector<wchar_t> buffer(32768U, L'\0');
    OPENFILENAMEW dialog{}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = state.window;
    dialog.lpstrFile = buffer.data(); dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    dialog.lpstrFilter = archive ? L"ArtMiner Discovery (*.amd)\0*.amd\0All Files\0*.*\0\0" : L"ArtMiner Recipes (*.amr)\0*.amr\0All Files\0*.*\0\0";
    const auto initial = (archive ? state.workspace.recipes / L"discovery" : state.workspace.recipes).wstring();
    dialog.lpstrInitialDir = initial.c_str(); dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&dialog) != FALSE ? std::optional<std::filesystem::path>{buffer.data()} : std::nullopt;
}
void load_campaign(State& state, const std::filesystem::path& path, const bool remember) {
    if (state.search_running.load(std::memory_order_acquire)) return;
    auto loaded = quarry::read_discovery_manifest(path);
    if (loaded.is_error()) { set_status(state, L"Manifest rejected: " + widen(loaded.error().message)); return; }
    auto snapshot = quarry::read_discovery_snapshot(path);
    if (snapshot.is_error()) { set_status(state, L"Checkpoint rejected: " + widen(snapshot.error().message)); return; }
    if (snapshot.value().manifest_identity != loaded.value().identity) {
        set_status(state, L"The manifest changed while opening its checkpoint. Reopen the intended archive."); return;
    }
    state.manifest = std::move(loaded).value(); state.snapshot = std::make_shared<const quarry::DiscoverySnapshot>(std::move(snapshot).value());
    state.manifest_path = path; state.founders = state.manifest->founders;
    state.selected.reset(); state.bin_filter.reset(); state.page = 0U; write_controls(state, state.manifest->config);
    if (remember) remember_campaign(state, path);
    refresh_listing(state); set_status(state, L"Reopened " + path.filename().wstring() + L". Resume uses exact saved settings; New Search uses visible controls.");
}
void add_founder_recipe(State& state) {
    if (state.founders.size() >= 16U) { set_status(state, L"The studio accepts at most 16 starting recipes per campaign."); return; }
    const auto path = choose_file(state, false); if (!path) return;
    auto text = core::read_local_text_file(*path);
    if (text.is_error()) { set_status(state, widen(text.error().message)); return; }
    auto recipe = core::parse_recipe(text.value());
    if (recipe.is_error()) { set_status(state, widen(recipe.error().message)); return; }
    const auto validation = core::validate_recipe(recipe.value());
    if (!validation.empty()) { set_status(state, widen(validation.front().message)); return; }
    state.founders.push_back(std::move(recipe).value()); refresh_lock_choices(state);
    set_status(state, L"Added " + path->filename().wstring() + L". Ordered founders are recorded in the next campaign.");
}
void centre_on_selected(State& state) {
    const auto* value = selected_candidate(state);
    if (value == nullptr || !value->rendered) return;
    state.founders = {value->recipe}; set_text(state, radius, L"0.12"); refresh_lock_choices(state);
    set_status(state, L"Selected specimen is the next founder; radius 0.12. Set locks, then New Search. The previous archive remains available through Back.");
}
[[nodiscard]] core::Recipe annotated_recipe(const State& state, const quarry::DiscoveryCandidate& value) {
    core::Recipe recipe = value.recipe;
    const auto metadata = [&](const std::string& key, const std::string& text) {
        recipe.metadata.erase(std::remove_if(recipe.metadata.begin(), recipe.metadata.end(), [&](const auto& entry) { return entry.key == key; }), recipe.metadata.end());
        recipe.metadata.push_back({key, text});
    };
    if (state.manifest) metadata("artminer.discovery.manifest", state.manifest->identity);
    metadata("artminer.discovery.candidate", value.candidate_id); metadata("artminer.discovery.index", std::to_string(value.index));
    if (state.manifest) {
        const auto& sampling = state.manifest->config;
        const bool stored = sampling.animation.frame_count == 1U && sampling.animation.first_tick == 0U;
        metadata("discovery.sample_mode", stored ? "stored" : "explicit-ticks");
        metadata("discovery.sample_first_tick", std::to_string(sampling.animation.first_tick));
        metadata("discovery.sample_frame_count", std::to_string(sampling.animation.frame_count));
        metadata("discovery.sample_tick_stride", std::to_string(sampling.animation.tick_stride));
        metadata("discovery.sample_width", std::to_string(sampling.render_width));
        metadata("discovery.sample_height", std::to_string(sampling.render_height));
        metadata("discovery.sample_pixel_fingerprint", value.pixel_fingerprint);
    }
    return recipe;
}
[[nodiscard]] bool persist_lineage(State& state, const core::Recipe& recipe) {
    auto saved = platform::windows::save_lineage_specimen(state.workspace.recipes, recipe);
    if (saved.is_error()) { set_status(state, L"Lineage snapshot could not be saved: " + saved.error().message); return false; }
    const auto* selected = selected_candidate(state);
    if (selected != nullptr) for (std::size_t which = 0U; which < selected->parent_fingerprints.size(); ++which) {
        if (const auto index = parent_index(state, which); index) {
            const auto* parent = candidate(state, *index);
            if (parent != nullptr) {
                auto parent_saved = platform::windows::save_lineage_specimen(state.workspace.recipes, parent->recipe);
                if (parent_saved.is_error()) { set_status(state, L"Parent snapshot could not be saved: " + parent_saved.error().message); return false; }
            }
        }
    }
    const auto lineage = core::lineage_record_from_recipe(recipe);
    if (lineage.is_ok()) {
        auto record = platform::windows::save_lineage_record(state.workspace.recipes, lineage.value());
        if (record.is_error()) { set_status(state, L"Lineage record could not be saved: " + record.error().message); return false; }
    }
    return true;
}
void promote(State& state, const int action) {
    const auto* selected = selected_candidate(state);
    if (selected == nullptr || !selected->rendered || !state.manifest || !state.snapshot) return;
    auto replayed = quarry::replay_discovery_candidate(*state.manifest, *state.snapshot, selected->index);
    if (replayed.is_error()) { set_status(state, L"Promotion blocked by replay failure: " + widen(replayed.error().message)); return; }
    core::Recipe recipe = annotated_recipe(state, *selected);
    if (core::semantic_fingerprint(recipe) != selected->recipe_fingerprint) {
        set_status(state, L"Promotion blocked: observation metadata changed recipe semantics."); return;
    }
    if (!persist_lineage(state, recipe)) return;
    if (action == selected_edit) {
        if (state.adopt) state.adopt(std::move(recipe));
        if (state.owner != nullptr) SetForegroundWindow(state.owner);
        set_status(state, L"Replayed specimen promoted to the full browser, with editing, history, favourites and existing workflows."); return;
    }
    auto saved = action == selected_favourite ? platform::windows::save_favourite(state.workspace.recipes, recipe) : platform::windows::save_recipe_copy(state.workspace.recipes, recipe);
    if (saved.is_error()) set_status(state, saved.error().message);
    else set_status(state, L"Saved reproducible recipe: " + saved.value().wstring());
}
void export_selected(State& state) {
    const auto* selected = selected_candidate(state);
    if (selected == nullptr || !selected->rendered || state.export_running.load(std::memory_order_acquire) || !state.manifest || !state.snapshot) return;
    auto replayed = quarry::replay_discovery_candidate(*state.manifest, *state.snapshot, selected->index);
    if (replayed.is_error()) { set_status(state, L"Export blocked by replay failure: " + widen(replayed.error().message)); return; }
    if (state.export_thread.joinable()) state.export_thread.join();
    const auto recipe = annotated_recipe(state, *selected);
    exporting::ExportRequest request;
    request.destination_directory = state.workspace.output / L"discovery" / state.manifest->identity / (std::to_string(selected->index) + "-" + selected->recipe_fingerprint);
    request.stem = "discovery";
    if (state.manifest->config.animation.first_tick != 0U || state.manifest->config.animation.frame_count > 1U) {
        request.kind = exporting::ExportKind::frame; request.tick = state.manifest->config.animation.first_tick;
    }
    std::error_code error;
    std::filesystem::create_directories(request.destination_directory.parent_path(), error);
    if (error) { set_status(state, L"Could not create export parent: " + widen(error.message())); return; }
    const auto mailbox = state.export_mailbox;
    { std::lock_guard lock(mailbox->mutex); mailbox->complete = false; mailbox->message.clear(); }
    state.export_running.store(true, std::memory_order_release); auto* running = &state.export_running;
    try {
        state.export_thread = std::thread([mailbox, running, recipe, request]() {
            std::wstring message;
            try {
                const auto result = exporting::export_recipe(recipe, request);
                message = result.is_error() ? L"Export failed: " + widen(result.error().message) : L"Canonical full-size PNG, recipe and checksums: " + result.value().directory.wstring();
            } catch (const std::exception& exception) { message = L"Export failed: " + widen(exception.what()); }
            catch (...) { message = L"Export failed unexpectedly."; }
            { std::lock_guard lock(mailbox->mutex); mailbox->message = std::move(message); mailbox->complete = true; }
            running->store(false, std::memory_order_release);
        });
    } catch (const std::exception& exception) {
        state.export_running.store(false, std::memory_order_release);
        set_status(state, L"Could not start export worker: " + widen(exception.what())); refresh_enabled(state); return;
    }
    set_status(state, L"Exporting at the recipe's full recorded dimensions through the transactional canonical exporter..."); refresh_enabled(state);
}
void paint_visual(const State& state, const DRAWITEMSTRUCT& draw, const std::size_t slot) {
    if (slot >= state.visuals.size()) return;
    const auto& visual = state.visuals[slot]; RECT area = draw.rcItem;
    FillRect(draw.hDC, &area, GetSysColorBrush(COLOR_BTNFACE));
    RECT image_area = area; image_area.bottom -= 22;
    FillRect(draw.hDC, &image_area, reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    if (!visual.bgra.empty() && visual.width > 0U && visual.height > 0U) {
        const int available_width = static_cast<int>((std::max)(1L, image_area.right - image_area.left - 4L));
        const int available_height = static_cast<int>((std::max)(1L, image_area.bottom - image_area.top - 4L));
        const double scale = (std::min)(static_cast<double>(available_width) / visual.width, static_cast<double>(available_height) / visual.height);
        const int width = (std::max)(1, static_cast<int>(visual.width * scale)); const int height = (std::max)(1, static_cast<int>(visual.height * scale));
        BITMAPINFO bitmap{}; bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bitmap.bmiHeader.biWidth = static_cast<LONG>(visual.width);
        bitmap.bmiHeader.biHeight = -static_cast<LONG>(visual.height); bitmap.bmiHeader.biPlanes = 1U; bitmap.bmiHeader.biBitCount = 32U; bitmap.bmiHeader.biCompression = BI_RGB;
        SetStretchBltMode(draw.hDC, HALFTONE);
        (void)StretchDIBits(draw.hDC, image_area.left + (available_width - width) / 2 + 2, image_area.top + (available_height - height) / 2 + 2,
            width, height, 0, 0, static_cast<int>(visual.width), static_cast<int>(visual.height), visual.bgra.data(), &bitmap, DIB_RGB_COLORS, SRCCOPY);
    } else {
        SetTextColor(draw.hDC, RGB(200, 207, 215)); SetBkMode(draw.hDC, TRANSPARENT);
        const auto text = !visual.error.empty() ? visual.error : (visual.label.empty() ? L"" : L"Canonical CPU preview...");
        DrawTextW(draw.hDC, text.c_str(), -1, &image_area, DT_CENTER | DT_VCENTER | DT_WORDBREAK | DT_END_ELLIPSIS);
    }
    RECT label = area; label.top = image_area.bottom;
    SetTextColor(draw.hDC, GetSysColor(COLOR_BTNTEXT)); SetBkMode(draw.hDC, TRANSPARENT);
    DrawTextW(draw.hDC, visual.label.c_str(), -1, &label, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    const std::size_t index = state.page * kPageSize + slot;
    const bool selected = slot < kPageSize && index < state.listed.size() && state.selected == state.listed[index];
    FrameRect(draw.hDC, &area, GetSysColorBrush(selected ? COLOR_HIGHLIGHT : COLOR_BTNSHADOW));
    if ((draw.itemState & ODS_FOCUS) != 0U) DrawFocusRect(draw.hDC, &area);
}
void paint_map(const State& state, const DRAWITEMSTRUCT& draw) {
    RECT area = draw.rcItem; FillRect(draw.hDC, &area, GetSysColorBrush(COLOR_WINDOW)); SetBkMode(draw.hDC, TRANSPARENT);
    if (!state.manifest || state.manifest->config.axes.size() != 2U) {
        DrawTextW(draw.hDC, L"Archive coverage\nChoose two descriptor axes and start a search.", -1, &area, DT_CENTER | DT_VCENTER | DT_WORDBREAK); return;
    }
    const auto& x_axis = state.manifest->config.axes[0]; const auto& y_axis = state.manifest->config.axes[1];
    const int width = static_cast<int>(area.right - area.left); const int height = static_cast<int>(area.bottom - area.top - 22);
    if (width <= 0 || height <= 0) return;
    for (core::u32 y = 0U; y < y_axis.bins; ++y) for (core::u32 x = 0U; x < x_axis.bins; ++x) {
        const core::u32 flat = x + y * x_axis.bins;
        const bool occupied = state.snapshot && std::any_of(state.snapshot->cells.begin(), state.snapshot->cells.end(), [flat](const auto& cell) { return cell.flat_index == flat; });
        RECT bin{area.left + static_cast<LONG>(static_cast<core::u64>(x) * static_cast<core::u32>(width) / x_axis.bins) + 1,
            area.top + static_cast<LONG>(static_cast<core::u64>(y_axis.bins - 1U - y) * static_cast<core::u32>(height) / y_axis.bins) + 1,
            area.left + static_cast<LONG>(static_cast<core::u64>(x + 1U) * static_cast<core::u32>(width) / x_axis.bins) - 1,
            area.top + static_cast<LONG>(static_cast<core::u64>(y_axis.bins - y) * static_cast<core::u32>(height) / y_axis.bins) - 1};
        FillRect(draw.hDC, &bin, GetSysColorBrush(occupied ? COLOR_HIGHLIGHT : COLOR_BTNFACE));
        if (state.bin_filter == flat) FrameRect(draw.hDC, &bin, reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    }
    RECT label = area; label.top = area.bottom - 22;
    const auto text = widen(x_axis.descriptor) + L" (x) / " + widen(y_axis.descriptor) + L" (y); click bin; double-click reset";
    SetTextColor(draw.hDC, GetSysColor(COLOR_WINDOWTEXT));
    DrawTextW(draw.hDC, text.c_str(), -1, &label, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}
void select_bin(State& state, const bool reset) {
    if (reset) state.bin_filter.reset();
    else if (state.manifest && state.manifest->config.axes.size() == 2U) {
        POINT point{}; GetCursorPos(&point); ScreenToClient(control(state, descriptor_map), &point);
        RECT rect{}; GetClientRect(control(state, descriptor_map), &rect);
        const int width = static_cast<int>(rect.right); const int height = static_cast<int>(rect.bottom - 22);
        if (point.x < 0 || point.y < 0 || point.x >= width || point.y >= height || width <= 0 || height <= 0) return;
        const auto& axes = state.manifest->config.axes;
        const auto x = static_cast<core::u32>(static_cast<core::u64>(point.x) * axes[0].bins / static_cast<core::u32>(width));
        const auto y = axes[1].bins - 1U - static_cast<core::u32>(static_cast<core::u64>(point.y) * axes[1].bins / static_cast<core::u32>(height));
        const core::u32 flat = x + y * axes[0].bins;
        state.bin_filter = state.bin_filter == flat ? std::nullopt : std::optional<core::u32>{flat};
    }
    state.page = 0U; refresh_listing(state);
}
void poll(State& state) {
    std::shared_ptr<const quarry::DiscoverySnapshot> view; std::optional<quarry::DiscoveryProgress> progress; std::string error; bool complete = false;
    {
        std::lock_guard lock(state.mailbox->mutex);
        if (state.mailbox->generation == state.run_generation) {
            view.swap(state.mailbox->snapshot); progress.swap(state.mailbox->progress); error.swap(state.mailbox->error);
            complete = state.mailbox->complete; state.mailbox->complete = false;
        }
    }
    if (view && (!state.manifest || view->manifest_identity != state.manifest->identity)) {
        error = "worker snapshot belongs to a changed manifest; reopen the intended archive";
        if (state.cancellation) state.cancellation->cancel();
        view.reset();
    }
    if (view) { state.snapshot = std::move(view); refresh_listing(state); }
    if (progress) {
        SendMessageW(control(state, progress_bar), PBM_SETRANGE32, 0U, progress->total); SendMessageW(control(state, progress_bar), PBM_SETPOS, progress->committed, 0);
        set_status(state, L"Committed " + std::to_wstring(progress->committed) + L" / " + std::to_wstring(progress->total) +
            L" | bins " + std::to_wstring(progress->occupied_bins) + L" / " + std::to_wstring(progress->total_bins) +
            L" | elites " + std::to_wstring(progress->elite_count) + L" | near duplicates " + std::to_wstring(progress->duplicate_count));
    }
    if (complete || !error.empty()) {
        if (!state.search_running.load(std::memory_order_acquire) && state.search_thread.joinable()) state.search_thread.join();
        if (!error.empty()) set_status(state, L"Search stopped: " + widen(error) + L". A previous durable checkpoint is preserved.");
        else if (state.snapshot) set_status(state, (state.snapshot->complete ? L"Campaign complete. " : L"Campaign paused; Resume preserves the search. ") +
            std::to_wstring(state.snapshot->render_count) + L" renders, " + std::to_wstring(state.snapshot->unique_pixel_count) + L" unique pixels, " +
            std::to_wstring(state.snapshot->cells.size()) + L" occupied bins. Inspect and curate the works.");
    }
    if (state.previews) for (auto& result : state.previews->take_completed()) {
        if (result.generation != state.preview_generation || result.slot >= state.visuals.size()) continue;
        auto& visual = state.visuals[result.slot]; visual.error = widen(result.error);
        if (result.image) {
            visual.width = result.image->width; visual.height = result.image->height; visual.bgra.resize(result.image->rgba.size());
            for (std::size_t offset = 0U; offset + 3U < visual.bgra.size(); offset += 4U) {
                visual.bgra[offset] = result.image->rgba[offset + 2U]; visual.bgra[offset + 1U] = result.image->rgba[offset + 1U];
                visual.bgra[offset + 2U] = result.image->rgba[offset]; visual.bgra[offset + 3U] = result.image->rgba[offset + 3U];
            }
        }
        const int id = result.slot < kPageSize ? tile_first + static_cast<int>(result.slot) : (result.slot == kSelectedSlot ? preview_selected : (result.slot == kParentASlot ? preview_parent_a : preview_parent_b));
        InvalidateRect(control(state, id), nullptr, FALSE);
    }
    { std::lock_guard lock(state.export_mailbox->mutex); if (state.export_mailbox->complete) { state.export_mailbox->complete = false; set_status(state, state.export_mailbox->message); } }
    if (!state.export_running.load(std::memory_order_acquire) && state.export_thread.joinable()) state.export_thread.join();
    refresh_enabled(state);
    if (state.closing && !state.search_running.load(std::memory_order_acquire) && !state.export_running.load(std::memory_order_acquire) &&
        (!state.previews || state.previews->idle())) DestroyWindow(state.window);
}

[[nodiscard]] HWND make_control(State& state, const int id, const wchar_t* class_name, const wchar_t* text,
    const DWORD style, const int x, const int y, const int width, const int height, const DWORD extended = 0U) {
    const HWND item = CreateWindowExW(extended, class_name, text, WS_CHILD | WS_VISIBLE | style,
        x, y, width, height, state.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    if (item != nullptr) {
        SendMessageW(item, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        if (id != 0) state.controls[id] = item;
        if (y > 0 && y < kGridTop && id != status && id != progress_bar) state.top_controls.push_back({item, x, y, width, height});
    }
    return item;
}
void label(State& state, const wchar_t* text, const int x, const int y, const int width) { (void)make_control(state, 0, L"STATIC", text, SS_LEFT, x, y + 4, width, 20); }
void button(State& state, const int id, const wchar_t* text, const int x, const int y, const int width) {
    (void)make_control(state, id, L"BUTTON", text, BS_PUSHBUTTON | WS_TABSTOP, x, y, width, 27);
}
void edit(State& state, const int id, const wchar_t* text, const int x, const int y, const int width) {
    (void)make_control(state, id, L"EDIT", text, ES_AUTOHSCROLL | WS_TABSTOP, x, y, width, 24, WS_EX_CLIENTEDGE);
    SendMessageW(control(state, id), EM_SETLIMITTEXT, 64U, 0);
}
void checkbox(State& state, const int id, const wchar_t* text, const int x, const int y, const int width, const bool value) {
    (void)make_control(state, id, L"BUTTON", text, BS_AUTOCHECKBOX | WS_TABSTOP, x, y, width, 25); check(state, id, value);
}
void combo(State& state, const int id, const int x, const int y, const int width, const std::vector<std::wstring>& items, const std::size_t selected = 0U) {
    (void)make_control(state, id, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, x, y, width, 300);
    for (const auto& item : items) SendMessageW(control(state, id), CB_ADDSTRING, 0U, reinterpret_cast<LPARAM>(item.c_str()));
    if (!items.empty()) SendMessageW(control(state, id), CB_SETCURSEL, static_cast<WPARAM>(selected), 0);
}
void create_controls(State& state) {
    button(state, new_search, L"New search", 8, 8, 100); button(state, resume, L"Run / resume", 114, 8, 104);
    button(state, open_archive, L"Open archive", 224, 8, 104); button(state, cancel, L"Cancel", 334, 8, 76);
    button(state, add_founder, L"Add founder", 416, 8, 100); button(state, centre, L"Centre selected", 522, 8, 116);
    button(state, history_back, L"Back", 644, 8, 60); button(state, history_forward, L"Forward", 710, 8, 68);
    (void)make_control(state, founder_summary, L"STATIC", L"", SS_LEFTNOWORDWRAP, 790, 13, 380, 22);
    label(state, L"Seed", 8, 42, 30); edit(state, seed, L"1001", 42, 42, 90);
    label(state, L"Budget", 140, 42, 43); edit(state, budget, L"128", 185, 42, 52);
    label(state, L"Workers", 245, 42, 51); edit(state, workers, L"2", 299, 42, 34);
    label(state, L"Side", 341, 42, 30); edit(state, sample_size, L"96", 375, 42, 42);
    label(state, L"Tick", 425, 42, 27); edit(state, tick, L"0", 456, 42, 50);
    label(state, L"Frames", 514, 42, 45); edit(state, frames, L"1", 563, 42, 34);
    label(state, L"Stride", 605, 42, 36); edit(state, stride, L"1", 645, 42, 35);
    label(state, L"Radius", 688, 42, 42); edit(state, radius, L"0.25", 734, 42, 49);
    label(state, L"Explore", 791, 42, 45); edit(state, exploration, L"0.25", 840, 42, 49);
    checkbox(state, adaptive, L"Adaptive radius", 899, 42, 116, true);
    combo(state, strategy, 1022, 42, 145, {L"Quality diversity", L"Quarry baseline"});
    checkbox(state, family_parameters, L"Parameters", 8, 75, 100, true); checkbox(state, family_seed, L"Seeds", 111, 75, 70, true);
    checkbox(state, family_topology, L"Topology", 184, 75, 85, false); checkbox(state, family_crossover, L"Crossover", 272, 75, 92, false);
    label(state, L"Allowed types", 373, 75, 85);
    combo(state, allowed_types, 463, 75, 182, {L"All node types", L"Discovery operators", L"Field / discovery nodes", L"Colour / palette nodes"});
    std::vector<std::wstring> descriptors;
    for (const auto& descriptor : quarry::discovery_descriptor_catalog()) descriptors.push_back(widen(descriptor.name));
    label(state, L"Pareto maximize", 658, 75, 102);
    combo(state, objective_a, 766, 75, 140, descriptors); combo(state, objective_b, 914, 75, 140, descriptors);
    select_combo_text(state, objective_a, "contrast"); select_combo_text(state, objective_b, "coherence");
    label(state, L"Canonical CPU", 1062, 75, 110);
    label(state, L"X", 8, 108, 12); combo(state, axis_x, 24, 108, 135, descriptors);
    edit(state, axis_x_min, L"0", 164, 108, 44); edit(state, axis_x_max, L"1", 213, 108, 44);
    label(state, L"bins", 263, 108, 25); edit(state, axis_x_bins, L"8", 292, 108, 34);
    label(state, L"Y", 338, 108, 12); combo(state, axis_y, 354, 108, 135, descriptors);
    edit(state, axis_y_min, L"0", 494, 108, 44); edit(state, axis_y_max, L"1", 543, 108, 44);
    label(state, L"bins", 593, 108, 25); edit(state, axis_y_bins, L"8", 622, 108, 34);
    select_combo_text(state, axis_x, "hierarchy"); select_combo_text(state, axis_y, "anisotropy");
    checkbox(state, constraint_enabled, L"Require", 672, 108, 75, false); combo(state, constraint_name, 752, 108, 135, descriptors);
    edit(state, constraint_min, L"0", 894, 108, 50); edit(state, constraint_max, L"1", 951, 108, 50);
    label(state, L"min / max; all axes 0..1", 1008, 108, 170);
    combo(state, node_choice, 8, 141, 255, {}); button(state, lock_node, L"Toggle node lock", 269, 139, 122);
    combo(state, parameter_choice, 402, 141, 277, {}); button(state, lock_parameter, L"Toggle value lock", 685, 139, 122);
    button(state, clear_locks, L"Clear locks", 818, 139, 92);
    (void)make_control(state, lock_summary, L"STATIC", L"", SS_LEFTNOWORDWRAP, 920, 145, 255, 22);
    (void)make_control(state, status, L"STATIC", state.last_status.c_str(), SS_LEFTNOWORDWRAP, 8, 177, 1160, 22);
    (void)make_control(state, progress_bar, PROGRESS_CLASSW, L"", 0U, 8, 203, 1160, 10);
    label(state, L"1 frame + tick 0 = stored recipe observation; otherwise explicit ticks.", 8, 214, 1160);
    for (std::size_t slot = 0U; slot < kPageSize; ++slot) {
        (void)make_control(state, tile_first + static_cast<int>(slot), L"BUTTON", L"", BS_OWNERDRAW | BS_NOTIFY | WS_TABSTOP, 8, kGridTop, 100, 100);
    }
    for (const int id : {preview_selected, preview_parent_a, preview_parent_b}) (void)make_control(state, id, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 0, 0, 1, 1);
    (void)make_control(state, descriptor_map, L"BUTTON", L"", BS_OWNERDRAW | BS_NOTIFY | WS_TABSTOP, 0, 0, 1, 1);
    (void)make_control(state, detail_text, L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP, 0, 0, 1, 1, WS_EX_CLIENTEDGE);
    SendMessageW(control(state, detail_text), EM_SETLIMITTEXT, 512U * 1024U, 0);
    combo(state, archive_view, 8, 0, 150, {L"Current archive elites", L"All receipts / rejects"});
    button(state, page_previous, L"Previous", 0, 0, 78); button(state, page_next, L"Next", 0, 0, 62);
    (void)make_control(state, page_summary, L"STATIC", L"Page 1 / 1", SS_LEFTNOWORDWRAP, 0, 0, 1, 1);
    button(state, selected_edit, L"Edit selected", 0, 0, 102); button(state, selected_save, L"Save .amr", 0, 0, 88);
    button(state, selected_favourite, L"Favourite", 0, 0, 86); button(state, selected_export, L"Export full PNG", 0, 0, 120);
    button(state, clear_cache, L"Clear previews", 0, 0, 110);
    refresh_lock_choices(state); show_selected_details(state);
}
void layout(State& state, const int width, const int height) {
    // Small desktops can constrain the initial window despite its requested size.
    // Preserve native control heights while fitting every top-row control inside.
    const double top_scale = (std::min)(1.0, static_cast<double>((std::max)(600, width - 16)) / 1170.0);
    for (const auto& item : state.top_controls) {
        const int x = 8 + static_cast<int>(std::lround(static_cast<double>(item.x - 8) * top_scale));
        const int item_width = (std::max)(1, static_cast<int>(std::lround(static_cast<double>(item.width) * top_scale)));
        MoveWindow(item.window, x, item.y, item_width, item.height, TRUE);
    }
    const int grid_width = (std::max)(400, width - kSideWidth - 24);
    const int bottom = (std::max)(kGridTop + 280, height - 78);
    const int cell_width = (grid_width - 18) / 4; const int cell_height = (bottom - kGridTop - 18) / 4;
    for (std::size_t slot = 0U; slot < kPageSize; ++slot) {
        MoveWindow(control(state, tile_first + static_cast<int>(slot)), 8 + static_cast<int>(slot % 4U) * (cell_width + 6),
            kGridTop + static_cast<int>(slot / 4U) * (cell_height + 6), cell_width, cell_height, TRUE);
    }
    const int right_x = grid_width + 16; const int right_width = (std::max)(1, width - right_x - 8);
    constexpr int parent_width = 126;
    MoveWindow(control(state, preview_selected), right_x, kGridTop, right_width - parent_width - 6, 226, TRUE);
    MoveWindow(control(state, preview_parent_a), right_x + right_width - parent_width, kGridTop, parent_width, 110, TRUE);
    MoveWindow(control(state, preview_parent_b), right_x + right_width - parent_width, kGridTop + 116, parent_width, 110, TRUE);
    MoveWindow(control(state, descriptor_map), right_x, kGridTop + 232, right_width, 152, TRUE);
    MoveWindow(control(state, detail_text), right_x, kGridTop + 390, right_width, (std::max)(70, bottom - kGridTop - 390), TRUE);
    MoveWindow(control(state, archive_view), 8, bottom + 7, 164, 250, TRUE);
    MoveWindow(control(state, page_previous), 180, bottom + 6, 80, 27, TRUE); MoveWindow(control(state, page_next), 266, bottom + 6, 62, 27, TRUE);
    MoveWindow(control(state, page_summary), 338, bottom + 11, grid_width - 330, 22, TRUE);
    MoveWindow(control(state, selected_edit), 8, bottom + 41, 106, 27, TRUE); MoveWindow(control(state, selected_save), 120, bottom + 41, 92, 27, TRUE);
    MoveWindow(control(state, selected_favourite), 218, bottom + 41, 94, 27, TRUE); MoveWindow(control(state, selected_export), 318, bottom + 41, 130, 27, TRUE);
    MoveWindow(control(state, clear_cache), 454, bottom + 41, 120, 27, TRUE);
    MoveWindow(control(state, status), 8, 177, width - 16, 22, TRUE); MoveWindow(control(state, progress_bar), 8, 203, width - 16, 10, TRUE);
}
void command(State& state, const int id, const int notification) {
    if (id >= tile_first && id < tile_first + static_cast<int>(kPageSize)) {
        const std::size_t index = state.page * kPageSize + static_cast<std::size_t>(id - tile_first);
        if (index < state.listed.size()) { choose_candidate(state, state.listed[index]); if (notification == BN_DOUBLECLICKED && state.adopt) promote(state, selected_edit); }
        return;
    }
    if (id == archive_view && notification == CBN_SELCHANGE) { state.page = 0U; refresh_listing(state); return; }
    if (notification != BN_CLICKED && notification != BN_DOUBLECLICKED) return;
    switch (id) {
    case new_search: new_campaign(state); break;
    case resume: start_worker(state); break;
    case open_archive: if (const auto path = choose_file(state, true); path) load_campaign(state, *path, true); break;
    case cancel:
        if (state.cancellation) state.cancellation->cancel();
        set_status(state, L"Cancellation requested; the current bounded epoch commits before pausing. The window remains responsive."); break;
    case add_founder: add_founder_recipe(state); break;
    case centre: centre_on_selected(state); break;
    case history_back: if (state.campaign_position > 0U) { --state.campaign_position; load_campaign(state, state.campaigns[state.campaign_position], false); } break;
    case history_forward: if (state.campaign_position + 1U < state.campaigns.size()) { ++state.campaign_position; load_campaign(state, state.campaigns[state.campaign_position], false); } break;
    case lock_node: {
        const int selected = combo_index(state, node_choice);
        if (selected >= 0 && static_cast<std::size_t>(selected) < state.node_ids.size()) {
            const auto node = state.node_ids[static_cast<std::size_t>(selected)];
            state.structural_locks.set_node(node, !state.structural_locks.node_locked(node)); refresh_lock_choices(state);
            SendMessageW(control(state, node_choice), CB_SETCURSEL, static_cast<WPARAM>(selected), 0);
            set_status(state, L"Structural lock changed for next search. Values have separate locks; the current manifest is unchanged.");
        }
        break;
    }
    case clear_locks:
        state.parameter_locks = {}; state.structural_locks = {}; refresh_lock_choices(state);
        set_status(state, L"Cleared value, group and structural locks for the next search. Saved campaigns retain their recorded locks."); break;
    case lock_parameter: {
        const int selected = combo_index(state, parameter_choice);
        if (selected >= 0 && static_cast<std::size_t>(selected) < state.parameters.size()) {
            const auto parameter = state.parameters[static_cast<std::size_t>(selected)];
            state.parameter_locks.toggle_parameter(parameter.node, parameter.name); refresh_lock_choices(state);
            SendMessageW(control(state, parameter_choice), CB_SETCURSEL, static_cast<WPARAM>(selected), 0);
            set_status(state, L"Value lock changed for next search. Imported group locks still apply; edit those in the browser.");
        }
        break;
    }
    case page_previous: if (state.page > 0U) { --state.page; refresh_listing(state); } break;
    case page_next: if ((state.page + 1U) * kPageSize < state.listed.size()) { ++state.page; refresh_listing(state); } break;
    case selected_edit: case selected_save: case selected_favourite: promote(state, id); break;
    case selected_export: export_selected(state); break;
    case clear_cache: state.previews->clear_cache(); request_previews(state); set_status(state, L"Disposable previews cleared. Recipes, receipts and canonical identities are unchanged."); break;
    case preview_parent_a: if (const auto parent = parent_index(state, 0U); parent) choose_candidate(state, *parent); break;
    case preview_parent_b: if (const auto parent = parent_index(state, 1U); parent) choose_candidate(state, *parent); break;
    case descriptor_map: select_bin(state, notification == BN_DOUBLECLICKED); break;
    default: break;
    }
}
LRESULT CALLBACK window_proc(HWND window, const UINT message, const WPARAM wparam, const LPARAM lparam) {
    auto* state = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* creation = reinterpret_cast<CREATESTRUCTW*>(lparam); auto* context = static_cast<CreationContext*>(creation->lpCreateParams);
        state = context->state.release(); state->window = window; SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }
    if (state == nullptr) return DefWindowProcW(window, message, wparam, lparam);
    switch (message) {
    case WM_CREATE:
        try {
            state->previews = std::make_unique<DiscoveryPreviewPool>(); create_controls(*state);
            if (SetTimer(window, kPollTimer, 100U, nullptr) == 0U) return -1;
        }
        catch (...) { return -1; }
        return 0;
    case WM_SIZE: layout(*state, LOWORD(lparam), HIWORD(lparam)); return 0;
    case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lparam)->ptMinTrackSize = POINT{1000, 760}; return 0;
    case WM_COMMAND: command(*state, LOWORD(wparam), HIWORD(wparam)); return 0;
    case WM_DRAWITEM: {
        const auto* draw = reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
        if (draw == nullptr) return FALSE;
        if (draw->CtlID >= static_cast<UINT>(tile_first) && draw->CtlID < static_cast<UINT>(tile_first + kPageSize)) paint_visual(*state, *draw, draw->CtlID - static_cast<UINT>(tile_first));
        else if (draw->CtlID == preview_selected) paint_visual(*state, *draw, kSelectedSlot);
        else if (draw->CtlID == preview_parent_a) paint_visual(*state, *draw, kParentASlot);
        else if (draw->CtlID == preview_parent_b) paint_visual(*state, *draw, kParentBSlot);
        else if (draw->CtlID == descriptor_map) paint_map(*state, *draw);
        return TRUE;
    }
    case WM_TIMER: if (wparam == kPollTimer) poll(*state); return 0;
    case WM_CLOSE:
        state->closing = true; state->adopt = {};
        if (state->cancellation) state->cancellation->cancel();
        if (state->previews) state->previews->request_stop();
        set_status(*state, L"Closing after active canonical work reaches its bounded stop point..."); refresh_enabled(*state); poll(*state); return 0;
    case WM_DESTROY:
        KillTimer(window, kPollTimer);
        if (state->cancellation) state->cancellation->cancel();
        if (state->search_thread.joinable()) state->search_thread.join();
        if (state->export_thread.joinable()) state->export_thread.join();
        state->previews.reset(); if (state->standalone) PostQuitMessage(0); return 0;
    case WM_NCDESTROY: SetWindowLongPtrW(window, GWLP_USERDATA, 0); delete state; return DefWindowProcW(window, message, wparam, lparam);
    default: break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
[[nodiscard]] HWND create_window(HWND owner, const platform::windows::WorkspaceLayout& workspace,
    const core::Recipe& founder, const core::ParameterLocks& locks, DiscoveryAdoptCallback adopt, const bool standalone) {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    INITCOMMONCONTROLSEX controls{}; controls.dwSize = sizeof(controls); controls.dwICC = ICC_PROGRESS_CLASS; InitCommonControlsEx(&controls);
    WNDCLASSEXW window_class{}; window_class.cbSize = sizeof(window_class); window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance; window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW); window_class.hbrBackground = GetSysColorBrush(COLOR_BTNFACE); window_class.lpszClassName = kClassName;
    if (RegisterClassExW(&window_class) == 0U && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    CreationContext context{std::make_unique<State>()};
    auto* state = context.state.get(); state->owner = owner; state->workspace = workspace; state->founders = {founder};
    state->parameter_locks = locks; state->adopt = std::move(adopt); state->standalone = standalone;
    // WM_NCCREATE transfers ownership; an earlier failure is cleaned by context.
    return CreateWindowExW(WS_EX_CONTROLPARENT, kClassName, L"ArtMiner — Discovery Studio — Experimental / HOLD",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1320, 960, owner, nullptr, instance, &context);
}
}  // namespace

HWND open_discovery_window(HWND owner, const platform::windows::WorkspaceLayout& workspace,
    const core::Recipe& founder, const core::ParameterLocks& locks, DiscoveryAdoptCallback adopt) {
    return create_window(owner, workspace, founder, locks, std::move(adopt), false);
}
int run_discovery_application(const platform::windows::WorkspaceLayout& workspace, const core::Recipe& founder) {
    const HWND window = create_window(nullptr, workspace, founder, {}, {}, true);
    if (window == nullptr) return 5;
    MSG message{}; BOOL received = 0;
    while ((received = GetMessageW(&message, nullptr, 0U, 0U)) > 0) {
        if (!IsDialogMessageW(window, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
    }
    return received < 0 ? 5 : static_cast<int>(message.wParam);
}
}  // namespace artminer::app
