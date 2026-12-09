#include <chrono>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include "app/discovery_preview.hpp"
#include "app/preview_recipe.hpp"
#include "nodes/material_evaluator.hpp"

namespace {
int failures = 0;
void expect(const bool value, const std::string_view message) {
    if (!value) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
artminer::core::Recipe recipe(const double value = 0.5) {
    auto parsed = artminer::core::parse_recipe(R"AMR(amr 1
evaluator 1
seed 19
render 32 24 reference
node source core.scalar.constant 1
param source value f64 0.5
node image core.image.from_scalar 1
param image palette enum grayscale
edge source value image source
output main image value
)AMR");
    expect(parsed.is_ok(), "preview fixture parses");
    if (parsed.is_error()) return {};
    auto result = std::move(parsed).value();
    result.nodes[0].parameters[0].value = value;
    return result;
}
std::vector<artminer::app::DiscoveryPreviewResult> wait(artminer::app::DiscoveryPreviewPool& pool) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!pool.idle() && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    expect(pool.idle(), "bounded preview work finishes within test deadline");
    return pool.take_completed();
}
std::vector<artminer::app::DiscoveryPreviewRequest> page(const std::size_t count, const artminer::core::u32 size = 32U) {
    std::vector<artminer::app::DiscoveryPreviewRequest> result;
    for (std::size_t index = 0U; index < count; ++index) result.push_back({index, recipe(static_cast<double>(index + 1U) / static_cast<double>(count + 1U)), 0U, size, false});
    return result;
}
void canonical_and_worker_equivalence() {
    auto requests = page(12U);
    const auto original = artminer::core::semantic_fingerprint(requests.front().recipe);
    artminer::app::DiscoveryPreviewPool serial(1U), parallel(4U);
    expect(serial.submit(requests).is_ok() && parallel.submit(requests).is_ok(), "same page admitted to serial and parallel pools");
    const auto a = wait(serial); const auto b = wait(parallel);
    expect(a.size() == requests.size() && b.size() == a.size(), "each request completes exactly once");
    std::map<std::size_t, std::string> hashes;
    for (const auto& result : a) {
        expect(result.image != nullptr && result.error.empty(), "serial preview renders successfully");
        if (!result.image) continue;
        hashes[result.slot] = artminer::nodes::image_fingerprint(*result.image);
        const auto expected = artminer::nodes::render_workflow_reference(requests[result.slot].recipe);
        expect(expected.is_ok() && artminer::nodes::image_fingerprint(expected.value()) == hashes[result.slot], "presentation bytes equal canonical bytes at identical dimensions");
    }
    for (const auto& result : b) expect(result.image && artminer::nodes::image_fingerprint(*result.image) == hashes[result.slot], "worker count and completion order preserve pixels");
    expect(original == artminer::core::semantic_fingerprint(requests.front().recipe), "submission preserves source recipe");
    expect(serial.submit(requests).is_ok(), "same page can be requested again");
    const auto cached = wait(serial);
    expect(cached.size() == requests.size(), "cached page returns all slots");
    for (const auto& result : cached) expect(result.cache_hit && result.image && artminer::nodes::image_fingerprint(*result.image) == hashes[result.slot], "cache reuse changes cost only");
    serial.clear_cache();
    expect(serial.stats().cached_bytes == 0U && serial.stats().cached_images == 0U, "clearing cache frees accounting");
    expect(serial.submit(requests).is_ok(), "cache deletion permits regeneration");
    for (const auto& result : wait(serial)) expect(!result.cache_hit && result.image && artminer::nodes::image_fingerprint(*result.image) == hashes[result.slot], "deleted cache regenerates exactly");
}
void stale_generation_and_shutdown() {
    artminer::app::DiscoveryPreviewPool pool(2U);
    const auto first = pool.submit(page(20U, 160U));
    expect(first.is_ok(), "full bounded page admitted");
    pool.cancel_pending();
    const auto latest = pool.submit(page(3U));
    expect(latest.is_ok() && first.is_ok() && latest.value() > first.value(), "replacement advances generation");
    const auto results = wait(pool);
    expect(results.size() == 3U, "old page cannot leak completions");
    for (const auto& result : results) expect(latest.is_ok() && result.generation == latest.value() && result.slot < 3U, "all results belong to current generation");
    expect(pool.submit(page(20U, 160U)).is_ok(), "another page queues before close");
    pool.request_stop();
    expect(wait(pool).empty(), "close drops queued and active completions");
    expect(pool.submit(page(1U)).is_error(), "closed worker refuses work");
}
void cache_bounds_and_identity() {
    constexpr std::size_t image_bytes = 32U * 24U * 4U;
    artminer::app::DiscoveryPreviewPool pool(1U, image_bytes * 2U, 2U);
    expect(pool.submit(page(7U)).is_ok(), "eviction page admitted");
    expect(wait(pool).size() == 7U, "small cache cannot discard requested results");
    const auto stats = pool.stats();
    expect(stats.cached_bytes <= image_bytes * 2U && stats.cached_images <= 2U && stats.evictions >= 5U, "byte and entry ceilings trigger eviction");
    auto a = page(1U);
    a[0].fixed_tick = true; a[0].tick = 0U;
    expect(pool.submit(a).is_ok(), "explicit tick zero admitted"); const auto zero = wait(pool);
    a[0].tick = 1U;
    expect(pool.submit(a).is_ok(), "another tick admitted"); const auto one = wait(pool);
    expect(!zero.empty() && !one.empty() && zero.front().key != one.front().key && !one.front().cache_hit, "tick participates in identity even for static recipe");
    a[0].fixed_tick = false;
    expect(pool.submit(a).is_ok(), "ordinary still admitted"); const auto still = wait(pool);
    expect(!still.empty() && !zero.empty() && still.front().key != zero.front().key, "still and explicit tick zero have separate identity");
}
void alpha_presentation_preserves_canonical_pixels() {
    artminer::nodes::Image source; source.width = 4U; source.height = 1U;
    source.rgba = {255U, 80U, 20U, 0U, 200U, 100U, 50U, 128U, 12U, 34U, 56U, 255U, 255U, 255U, 255U, 1U};
    const auto original = source.rgba;
    const auto fingerprint = artminer::nodes::image_fingerprint(source);
    const std::vector<artminer::core::u8> expected{0U, 0U, 0U, 255U, 25U, 50U, 100U, 255U, 56U, 34U, 12U, 255U, 1U, 1U, 1U, 255U};
    expect(artminer::app::composite_preview_bgra(source) == expected,
        "black display handles transparent, half-alpha, opaque and faint pixels with BGRA channel order");
    expect(source.rgba == original && artminer::nodes::image_fingerprint(source) == fingerprint,
        "display compositing preserves cached canonical RGBA bytes and fingerprint");
}
void browser_display_preserves_recipe() {
    auto full = recipe(); full.render.width = 2048U; full.render.height = 1536U;
    const auto recorded = artminer::core::serialize_recipe_canonical(full);
    const auto fingerprint = artminer::core::semantic_fingerprint(full);
    auto display = artminer::app::bounded_cpu_display_recipe(full);
    expect(display.render.width == 384U && display.render.height == 288U, "browser CPU display has bounded aspect-preserving dimensions");
    expect(artminer::core::serialize_recipe_canonical(full) == recorded &&
        artminer::core::semantic_fingerprint(full) == fingerprint, "browser sampling leaves complete editable/export recipe exactly unchanged");
    display.render = full.render;
    expect(artminer::core::serialize_recipe_canonical(display) == recorded, "display sample differs only in its temporary resolution");
    const auto small = recipe();
    expect(artminer::core::serialize_recipe_canonical(artminer::app::bounded_cpu_display_recipe(small)) ==
        artminer::core::serialize_recipe_canonical(small), "browser never enlarges an already small CPU recipe");
}
void input_limits() {
    artminer::app::DiscoveryPreviewPool pool;
    expect(pool.submit(page(21U)).is_error(), "oversized page rejected");
    auto requests = page(2U); requests[1].slot = requests[0].slot;
    expect(pool.submit(requests).is_error(), "ambiguous repeated slots rejected");
    requests = page(1U); requests[0].maximum_dimension = 513U;
    expect(pool.submit(requests).is_error(), "unbounded dimension rejected");
    requests[0].maximum_dimension = 0U;
    expect(pool.submit(requests).is_error(), "zero dimension rejected");
    requests[0].maximum_dimension = 32U; requests[0].tick = 16385U;
    expect(pool.submit(requests).is_error(), "tick above evaluator limit rejected");
}
}  // namespace
int main() {
    canonical_and_worker_equivalence(); stale_generation_and_shutdown(); cache_bounds_and_identity(); alpha_presentation_preserves_canonical_pixels(); browser_display_preserves_recipe(); input_limits();
    if (failures != 0) { std::cerr << failures << " discovery preview tests failed\n"; return 1; }
    std::cout << "Discovery preview worker: canonical pixels, worker equivalence, eviction, stale pages and cancellation passed\n";
    return 0;
}
