#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include "app/discovery_window.hpp"
#include "core/local_text.hpp"
#include "platform/windows/browser_store.hpp"
#include "quarry/discovery.hpp"

#ifndef ARTMINER_TEST_SOURCE_DIR
#error ARTMINER_TEST_SOURCE_DIR must identify the checked-out source for native example qualification
#endif

namespace {
int failures = 0;
void expect(const bool value, const std::string_view message) {
    if (!value) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
struct FindControl final { std::wstring text; HWND found{nullptr}; };
BOOL CALLBACK find_child(HWND child, LPARAM parameter) {
    auto* find = reinterpret_cast<FindControl*>(parameter);
    wchar_t text[512]{}; GetWindowTextW(child, text, static_cast<int>(std::size(text)));
    if (find->text == text) { find->found = child; return FALSE; }
    return TRUE;
}
HWND find(const HWND window, const wchar_t* caption) {
    FindControl request{caption, nullptr}; EnumChildWindows(window, find_child, reinterpret_cast<LPARAM>(&request)); return request.found;
}
void click(const HWND window, const wchar_t* caption) {
    const HWND button = find(window, caption); expect(button != nullptr, "named native button exists");
    if (button != nullptr) SendMessageW(button, BM_CLICK, 0U, 0);
}
struct FindEdit final { RECT label{}; HWND found{nullptr}; LONG distance{(std::numeric_limits<LONG>::max)()}; };
BOOL CALLBACK edit_near_label(HWND child, LPARAM parameter) {
    auto* match = reinterpret_cast<FindEdit*>(parameter);
    wchar_t type[32]{}; GetClassNameW(child, type, static_cast<int>(std::size(type)));
    if (lstrcmpiW(type, L"EDIT") != 0) return TRUE;
    RECT bounds{}; GetWindowRect(child, &bounds);
    const LONG delta_y = bounds.top - match->label.top;
    const LONG distance = bounds.left - match->label.right;
    if (delta_y >= -6 && delta_y <= 6 && distance >= -2 && distance < match->distance) { match->found = child; match->distance = distance; }
    return TRUE;
}
void set_edit(const HWND window, const wchar_t* label, const wchar_t* value) {
    const HWND caption = find(window, label); expect(caption != nullptr, "native edit has visible label");
    if (caption == nullptr) return;
    FindEdit match; GetWindowRect(caption, &match.label); EnumChildWindows(window, edit_near_label, reinterpret_cast<LPARAM>(&match));
    expect(match.found != nullptr, "visible label locates adjacent native edit");
    if (match.found != nullptr) SetWindowTextW(match.found, value);
}
struct ControlBounds final { HWND window{nullptr}; RECT client{}; int clipped{0}; };
BOOL CALLBACK check_control_bounds(HWND child, LPARAM parameter) {
    if (IsWindowVisible(child) == FALSE) return TRUE;
    auto* check = reinterpret_cast<ControlBounds*>(parameter);
    RECT rect{}; GetWindowRect(child, &rect);
    POINT first{rect.left, rect.top}, last{rect.right, rect.bottom};
    ScreenToClient(check->window, &first); ScreenToClient(check->window, &last);
    if (first.x < 0 || first.y < 0 || last.x > check->client.right || last.y > check->client.bottom) ++check->clipped;
    return TRUE;
}
void pump() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0U, 0U, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
}
bool wait_until(const std::function<bool()>& predicate, const int seconds = 45) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < deadline) {
        pump(); if (predicate()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}
artminer::core::NodeInstance node(const std::string& id, const std::string& type) {
    artminer::core::NodeInstance result;
    const auto* metadata = artminer::core::builtin_node_registry().find(type); expect(metadata != nullptr, "fixture operator registered");
    if (metadata == nullptr) return result;
    result.id = id; result.type_id = type; result.semantic_version = metadata->semantic_version;
    for (const auto& parameter : metadata->parameters) result.parameters.push_back({parameter.name, parameter.default_value});
    return result;
}
artminer::core::Recipe fixture() {
    artminer::core::Recipe result; result.root_seed = 41U; result.render = {64U, 64U, "reference"};
    result.nodes = {node("radial", "core.scalar.radial"), node("image", "core.image.from_scalar")};
    for (auto& parameter : result.nodes[1].parameters) if (parameter.name == "palette") parameter.value = std::string("heat");
    result.edges.push_back({"radial", "value", "image", "source"}); result.outputs.push_back({"main", "image", "value"});
    expect(artminer::core::validate_recipe(result).empty(), "native seed recipe valid"); return result;
}
std::vector<std::filesystem::path> manifests(const std::filesystem::path& root) {
    std::vector<std::filesystem::path> result; std::error_code error;
    for (std::filesystem::directory_iterator it(root / L"recipes" / L"discovery", error), end; !error && it != end; it.increment(error)) {
        if (it->path().extension() == L".amd") result.push_back(it->path());
    }
    return result;
}
std::string recipe_metadata_value(const artminer::core::Recipe& recipe, const std::string_view key) {
    for (const auto& entry : recipe.metadata) if (entry.key == key) return entry.value;
    return {};
}
void verify_sample_receipt(const artminer::core::Recipe& recipe, const artminer::quarry::DiscoverySnapshot& snapshot,
    const std::string_view mode, const artminer::core::u64 first_tick, const artminer::core::u32 frame_count,
    const artminer::core::u32 tick_stride, const artminer::core::u32 side) {
    const auto id = recipe_metadata_value(recipe, "artminer.discovery.candidate");
    const auto found = std::find_if(snapshot.candidates.begin(), snapshot.candidates.end(), [&](const auto& item) { return item.candidate_id == id; });
    expect(found != snapshot.candidates.end(), "saved observation receipt identifies an actual committed specimen");
    expect(recipe_metadata_value(recipe, "discovery.sample_mode") == mode &&
        recipe_metadata_value(recipe, "discovery.sample_first_tick") == std::to_string(first_tick) &&
        recipe_metadata_value(recipe, "discovery.sample_frame_count") == std::to_string(frame_count) &&
        recipe_metadata_value(recipe, "discovery.sample_tick_stride") == std::to_string(tick_stride) &&
        recipe_metadata_value(recipe, "discovery.sample_width") == std::to_string(side) &&
        recipe_metadata_value(recipe, "discovery.sample_height") == std::to_string(side),
        "standalone recipe retains exact observation mode, tick schedule and sampled dimensions");
    if (found != snapshot.candidates.end()) {
        expect(artminer::core::semantic_fingerprint(recipe) == found->recipe_fingerprint,
            "sampling metadata preserves the canonical recipe identity");
        expect(recipe_metadata_value(recipe, "discovery.sample_pixel_fingerprint") == found->pixel_fingerprint,
            "sampling metadata records the actual campaign pixel fingerprint");
    }
}
bool capture_window(const HWND window, const std::filesystem::path& path) {
    RECT bounds{}; if (!GetWindowRect(window, &bounds)) return false;
    const LONG width = bounds.right - bounds.left; const LONG height = bounds.bottom - bounds.top;
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096) return false;
    HDC screen = GetDC(window); HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1U; info.bmiHeader.biBitCount = 32U; info.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr; HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0U);
    bool captured = false;
    if (bitmap != nullptr && memory != nullptr && pixels != nullptr) {
        HGDIOBJ previous = SelectObject(memory, bitmap); captured = PrintWindow(window, memory, 2U) != FALSE;
        if (captured) {
            const DWORD bytes = static_cast<DWORD>(width) * static_cast<DWORD>(height) * 4U;
            BITMAPFILEHEADER header{}; header.bfType = 0x4d42U;
            header.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER); header.bfSize = header.bfOffBits + bytes;
            std::ofstream output(path, std::ios::binary | std::ios::trunc);
            output.write(reinterpret_cast<const char*>(&header), sizeof(header));
            output.write(reinterpret_cast<const char*>(&info.bmiHeader), sizeof(info.bmiHeader));
            output.write(static_cast<const char*>(pixels), static_cast<std::streamsize>(bytes)); captured = static_cast<bool>(output);
        }
        SelectObject(memory, previous);
    }
    if (bitmap != nullptr) DeleteObject(bitmap); if (memory != nullptr) DeleteDC(memory); if (screen != nullptr) ReleaseDC(window, screen);
    return captured;
}
void exercise_new_system_studio(const std::filesystem::path& root) {
    using namespace artminer;
    const auto source = std::filesystem::path(u8"" ARTMINER_TEST_SOURCE_DIR) / L"examples" / L"discovery" / L"woven-currents.amr";
    const auto text = core::read_local_text_file(source);
    expect(text.is_ok(), "source-matched woven-currents example is readable");
    if (text.is_error()) return;
    const auto parsed = core::parse_recipe(text.value());
    expect(parsed.is_ok() && core::validate_recipe(parsed.value()).empty(), "actual new-system example is graph-valid");
    if (parsed.is_error()) return;
    const auto original = core::semantic_fingerprint(parsed.value());
    auto workspace = platform::windows::PortableWorkspace::open(root);
    expect(workspace.is_ok(), "new-system native workspace opens");
    if (workspace.is_error()) return;
    expect(workspace.value().ensure_layout().is_ok(), "new-system native workspace layout is writable");
    std::optional<core::Recipe> adopted;
    const HWND window = app::open_discovery_window(nullptr, workspace.value().layout(), parsed.value(), {},
        [&](core::Recipe recipe) { adopted = std::move(recipe); });
    expect(window != nullptr, "new-system studio opens its actual native window");
    if (window == nullptr) return;
    SetWindowPos(window, nullptr, 0, 0, 1024, 768, SWP_NOMOVE | SWP_NOZORDER);
    set_edit(window, L"Budget", L"8"); set_edit(window, L"Side", L"64"); set_edit(window, L"Workers", L"1");
    click(window, L"New search");
    expect(wait_until([&]() { return IsWindowEnabled(find(window, L"New search")) != FALSE; }),
        "eight-specimen search of recursive-fold and curl-transport operators completes natively");
    const auto paths = manifests(root);
    expect(paths.size() == 1U, "new-system search records a separate manifest");
    if (paths.size() == 1U) {
        const auto snapshot = quarry::read_discovery_snapshot(paths.front());
        expect(snapshot.is_ok() && snapshot.value().complete && snapshot.value().candidates.size() == 8U,
            "new-system native campaign has eight authoritative receipts");
        click(window, L"Edit selected"); click(window, L"Favourite");
        expect(adopted.has_value() && std::any_of(adopted->nodes.begin(), adopted->nodes.end(),
            [](const auto& item) { return item.type_id.starts_with("core.discovery."); }),
            "native promotion retains the new expressive operators in an editable graph");
        if (adopted && snapshot.is_ok()) {
            verify_sample_receipt(*adopted, snapshot.value(), "stored", 0U, 1U, 1U, 64U);
            expect(adopted->render.width == parsed.value().render.width && adopted->render.height == parsed.value().render.height,
                "new-system promotion preserves the recorded full output dimensions");
        }
        const auto favourites = platform::windows::load_favourites(workspace.value().layout().recipes);
        expect(favourites.is_ok() && !favourites.value().empty(), "new-system favourite reopens through the ordinary store");
        if (favourites.is_ok() && !favourites.value().empty() && snapshot.is_ok()) {
            verify_sample_receipt(favourites.value().front().recipe, snapshot.value(), "stored", 0U, 1U, 1U, 64U);
        }
    }
    expect(core::semantic_fingerprint(parsed.value()) == original, "new-system search never mutates its source example");
    // Keep pumping while the bounded progressive selected/parent views finish.
    // This screenshot is evidence for visual review, not a frame-rate assertion.
    const auto paint_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    (void)wait_until([&]() { return std::chrono::steady_clock::now() >= paint_deadline; }, 5);
    std::cout << "native_woven_screenshot=" << (capture_window(window, L"discovery-studio-woven.bmp") ? "captured" : "unavailable-on-runner") << '\n';
    SendMessageW(window, WM_CLOSE, 0U, 0);
    expect(wait_until([&]() { return !IsWindow(window); }), "new-system window closes after bounded preview work");
}
}  // namespace

int main() {
    using namespace artminer;
    const auto root = std::filesystem::temp_directory_path() / L"artminer-discovery-native-\u53d1\u73b0-\u0394";
    std::error_code error; std::filesystem::remove_all(root, error);
    auto workspace = platform::windows::PortableWorkspace::open(root);
    expect(workspace.is_ok(), "Unicode portable workspace opens"); if (workspace.is_error()) return 1;
    expect(workspace.value().ensure_layout().is_ok(), "Unicode workspace writable");
    const auto seed_recipe = fixture(); const auto original = core::semantic_fingerprint(seed_recipe); std::optional<core::Recipe> adopted;
    const HWND window = app::open_discovery_window(nullptr, workspace.value().layout(), seed_recipe, {}, [&](core::Recipe recipe) { adopted = std::move(recipe); });
    expect(window != nullptr && IsWindow(window), "actual modeless Win32 studio opens"); if (window == nullptr) return 1;
    SetWindowPos(window, nullptr, 0, 0, 1024, 768, SWP_NOMOVE | SWP_NOZORDER);
    pump();
    ControlBounds bounds{window, {}, 0}; GetClientRect(window, &bounds.client);
    EnumChildWindows(window, check_control_bounds, reinterpret_cast<LPARAM>(&bounds));
    expect(bounds.clipped == 0, "all visible controls fit a 1024x768 native window");
    click(window, L"Toggle node lock"); click(window, L"Toggle value lock"); click(window, L"Clear locks");
    expect(find(window, L"Locks: 0 values, 0 groups, 0 nodes") != nullptr, "native clear-lock action removes every lock family");
    set_edit(window, L"Budget", L"32"); set_edit(window, L"Side", L"32"); set_edit(window, L"Workers", L"1");
    click(window, L"New search");
    expect(IsWindowEnabled(find(window, L"New search")) == FALSE, "running search disables conflicting source actions");
    expect(wait_until([&]() { return IsWindowEnabled(find(window, L"New search")) != FALSE; }), "background search completes with active message pump");
    auto paths = manifests(root); expect(paths.size() == 1U, "new-search action saves one manifest");
    if (paths.size() != 1U) { SendMessageW(window, WM_CLOSE, 0U, 0); (void)wait_until([&]() { return !IsWindow(window); }); return 1; }
    auto first = quarry::read_discovery_snapshot(paths.front());
    expect(first.is_ok() && first.value().complete && first.value().candidates.size() == 32U, "native search commits complete engine receipts");
    expect(core::semantic_fingerprint(seed_recipe) == original, "UI leaves caller recipe immutable");
    click(window, L"Edit selected"); expect(adopted.has_value() && core::validate_recipe(*adopted).empty(), "edit replays and delivers editable recipe");
    if (adopted && first.is_ok()) verify_sample_receipt(*adopted, first.value(), "stored", 0U, 1U, 1U, 32U);
    click(window, L"Save .amr"); click(window, L"Favourite");
    const auto favourites = platform::windows::load_favourites(workspace.value().layout().recipes);
    expect(favourites.is_ok() && !favourites.value().empty(), "favourite persists through existing store");
    if (first.is_ok() && favourites.is_ok() && !favourites.value().empty()) {
        verify_sample_receipt(favourites.value().front().recipe, first.value(), "stored", 0U, 1U, 1U, 32U);
    }
    if (adopted) {
        const auto saved_path = workspace.value().layout().recipes / L"saved" / (core::semantic_fingerprint(*adopted) + ".amr");
        const auto saved_text = core::read_local_text_file(saved_path);
        expect(saved_text.is_ok(), "Save .amr creates an independently readable standalone file");
        if (saved_text.is_ok()) {
            const auto saved_recipe = core::parse_recipe(saved_text.value());
            expect(saved_recipe.is_ok(), "saved standalone recipe parses without archive access");
            if (saved_recipe.is_ok() && first.is_ok()) verify_sample_receipt(saved_recipe.value(), first.value(), "stored", 0U, 1U, 1U, 32U);
        }
    }
    click(window, L"Export full PNG");
    expect(wait_until([&]() { return IsWindowEnabled(find(window, L"Export full PNG")) != FALSE; }), "canonical export worker completes");
    bool png_found = false;
    for (std::filesystem::recursive_directory_iterator it(workspace.value().layout().output, error), end; !error && it != end; it.increment(error)) png_found = png_found || it->path().extension() == L".png";
    expect(png_found, "native export produces actual PNG");
    const auto paint_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
    (void)wait_until([&]() { return std::chrono::steady_clock::now() >= paint_deadline; }, 5);
    std::cout << "native_screenshot=" << (capture_window(window, L"discovery-studio-native.bmp") ? "captured" : "unavailable-on-runner") << '\n';
    set_edit(window, L"Seed", L"1002"); set_edit(window, L"Budget", L"256");
    set_edit(window, L"Tick", L"3"); set_edit(window, L"Frames", L"2"); set_edit(window, L"Stride", L"2");
    click(window, L"New search"); click(window, L"Cancel");
    expect(wait_until([&]() { return IsWindowEnabled(find(window, L"New search")) != FALSE; }), "cancel reaches durable boundary and returns controls");
    paths = manifests(root); expect(paths.size() == 2U, "new branch preserves both manifests");
    bool paused = false;
    for (const auto& path : paths) {
        const auto snapshot = quarry::read_discovery_snapshot(path);
        if (snapshot.is_ok() && !snapshot.value().complete) paused = true;
    }
    expect(paused, "immediate native cancel preserves an incomplete resumable checkpoint");
    click(window, L"Run / resume");
    expect(wait_until([&]() { return IsWindowEnabled(find(window, L"New search")) != FALSE; }), "native resume completes saved campaign");
    std::optional<quarry::DiscoverySnapshot> resumed;
    for (const auto& path : paths) {
        auto snapshot = quarry::read_discovery_snapshot(path);
        if (snapshot.is_ok() && snapshot.value().complete && snapshot.value().candidates.size() == 256U) resumed = std::move(snapshot).value();
    }
    expect(resumed.has_value(), "resumed campaign has complete authoritative receipts");
    adopted.reset(); click(window, L"Edit selected");
    expect(adopted.has_value(), "explicit-tick campaign can promote a complete editable recipe");
    if (adopted && resumed) verify_sample_receipt(*adopted, *resumed, "explicit-ticks", 3U, 2U, 2U, 32U);
    adopted.reset(); click(window, L"Back"); click(window, L"Edit selected"); expect(adopted.has_value(), "previous branch remains editable");
    click(window, L"Clear previews");
    set_edit(window, L"Seed", L"1003"); set_edit(window, L"Budget", L"4096"); set_edit(window, L"Side", L"128");
    click(window, L"New search");
    expect(IsWindowEnabled(find(window, L"New search")) == FALSE, "third campaign runs before close request");
    std::optional<std::filesystem::path> interrupted;
    for (const auto& path : manifests(root)) if (std::find(paths.begin(), paths.end(), path) == paths.end()) interrupted = path;
    expect(interrupted.has_value(), "active-close campaign has its own durable manifest");
    const bool observed_active_prefix = interrupted && wait_until([&]() {
        const auto snapshot = quarry::read_discovery_snapshot(*interrupted);
        return snapshot.is_ok() && !snapshot.value().candidates.empty() && !snapshot.value().complete;
    });
    expect(observed_active_prefix, "close is exercised after real work commits and before completion");
    const auto close_begin = std::chrono::steady_clock::now();
    SendMessageW(window, WM_CLOSE, 0U, 0);
    const auto close_dispatch = std::chrono::steady_clock::now() - close_begin;
    expect(close_dispatch < std::chrono::seconds(2), "WM_CLOSE returns promptly while worker reaches its stop boundary");
    std::cout << "native_close_dispatch_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(close_dispatch).count() << '\n';
    const bool closed = wait_until([&]() { return !IsWindow(window); });
    expect(closed, "asynchronous close drains bounded workers with an active message pump");
    if (!closed) return 1;
    if (interrupted) {
        const auto snapshot = quarry::read_discovery_snapshot(*interrupted);
        expect(snapshot.is_ok() && !snapshot.value().candidates.empty() && !snapshot.value().complete,
            "closing an active campaign preserves a valid incomplete checkpoint for resume");
    }
    exercise_new_system_studio(root / L"new-system");
    std::filesystem::remove_all(root, error);
    if (failures != 0) { std::cerr << failures << " native studio tests failed\n"; return 1; }
    std::cout << "Native studio: controls, canonical search, Unicode checkpoint, promotion, export, cancel/resume, history and close passed\n";
    return 0;
}
