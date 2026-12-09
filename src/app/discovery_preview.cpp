#include "app/discovery_preview.hpp"

#include <algorithm>
#include <exception>
#include <limits>
#include <set>
#include <utility>
#include "core/topology_mutation.hpp"
#include "nodes/material_evaluator.hpp"
#include "nodes/motion_evaluator.hpp"

namespace artminer::app {
namespace {
void size_thumbnail(core::Recipe& recipe, const core::u32 maximum) {
    const core::u32 width = (std::max)(1U, recipe.render.width);
    const core::u32 height = (std::max)(1U, recipe.render.height);
    const core::u32 longer = (std::max)(width, height);
    recipe.render.width = (std::max)(1U, static_cast<core::u32>(static_cast<core::u64>(width) * maximum / longer));
    recipe.render.height = (std::max)(1U, static_cast<core::u32>(static_cast<core::u64>(height) * maximum / longer));
}
}  // namespace

std::vector<core::u8> composite_preview_bgra(const nodes::Image& image) {
    std::vector<core::u8> result(image.rgba.size(), 0U);
    for (std::size_t offset = 0U; offset + 3U < image.rgba.size(); offset += 4U) {
        const core::u32 alpha = image.rgba[offset + 3U];
        const auto on_black = [alpha](const core::u8 channel) {
            return static_cast<core::u8>((static_cast<core::u32>(channel) * alpha + 127U) / 255U);
        };
        result[offset] = on_black(image.rgba[offset + 2U]);
        result[offset + 1U] = on_black(image.rgba[offset + 1U]);
        result[offset + 2U] = on_black(image.rgba[offset]);
        result[offset + 3U] = 255U;
    }
    return result;
}

DiscoveryPreviewPool::DiscoveryPreviewPool(const std::size_t workers,
    const std::size_t cache_bytes, const std::size_t cache_entries)
    : cache_byte_limit_((std::min)(cache_bytes, std::size_t{64U * 1024U * 1024U})),
      cache_entry_limit_((std::min)(cache_entries, std::size_t{128U})) {
    const std::size_t count = std::clamp(workers, std::size_t{1U}, std::size_t{4U});
    completed_.reserve(kDiscoveryPreviewRequestLimit);
    workers_.reserve(count);
    try {
        for (std::size_t index = 0U; index < count; ++index) workers_.emplace_back([this]() { worker_loop(); });
    } catch (...) {
        request_stop();
        for (auto& worker : workers_) if (worker.joinable()) worker.join();
        throw;
    }
}
DiscoveryPreviewPool::~DiscoveryPreviewPool() {
    request_stop();
    for (auto& worker : workers_) if (worker.joinable()) worker.join();
}

core::Result<core::u64, std::string> DiscoveryPreviewPool::submit(std::vector<DiscoveryPreviewRequest> requests) {
    if (requests.size() > kDiscoveryPreviewRequestLimit) {
        return core::Result<core::u64, std::string>::failure("preview page exceeds its 20-request limit");
    }
    std::set<std::size_t> slots;
    for (const auto& request : requests) {
        if (!slots.insert(request.slot).second) return core::Result<core::u64, std::string>::failure("preview page repeats a slot");
        if (request.maximum_dimension == 0U || request.maximum_dimension > kDiscoveryPreviewDimensionLimit ||
            request.tick > nodes::kMaximumAnimationTick || request.recipe.nodes.size() > core::kHardMaximumTopologyNodes) {
            return core::Result<core::u64, std::string>::failure("preview exceeds its dimension, tick or graph limit");
        }
    }
    std::lock_guard lock(mutex_);
    if (stopping_ || generation_ == (std::numeric_limits<core::u64>::max)()) {
        return core::Result<core::u64, std::string>::failure("preview worker is closed");
    }
    ++generation_;
    jobs_.clear();
    completed_.clear();
    for (auto& request : requests) jobs_.push_back(Job{generation_, std::move(request)});
    condition_.notify_all();
    return core::Result<core::u64, std::string>::success(generation_);
}
std::vector<DiscoveryPreviewResult> DiscoveryPreviewPool::take_completed() {
    std::vector<DiscoveryPreviewResult> result;
    result.reserve(kDiscoveryPreviewRequestLimit);
    std::lock_guard lock(mutex_);
    result.swap(completed_);
    return result;
}
void DiscoveryPreviewPool::cancel_pending() {
    std::lock_guard lock(mutex_);
    if (generation_ != (std::numeric_limits<core::u64>::max)()) ++generation_;
    jobs_.clear(); completed_.clear();
}
void DiscoveryPreviewPool::clear_cache() {
    std::lock_guard lock(mutex_);
    cache_.clear(); stats_.cached_bytes = 0U;
}
void DiscoveryPreviewPool::request_stop() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true; jobs_.clear(); completed_.clear();
    }
    condition_.notify_all();
}
bool DiscoveryPreviewPool::idle() const {
    std::lock_guard lock(mutex_);
    return jobs_.empty() && stats_.active == 0U;
}
DiscoveryPreviewStats DiscoveryPreviewPool::stats() const {
    std::lock_guard lock(mutex_);
    auto result = stats_;
    result.queued = jobs_.size(); result.cached_images = cache_.size();
    return result;
}
void DiscoveryPreviewPool::cache_image(const std::string& key, const std::shared_ptr<const nodes::Image>& image) {
    if (cache_entry_limit_ == 0U || image->rgba.size() > cache_byte_limit_) return;
    const auto existing = cache_.find(key);
    if (existing != cache_.end()) { existing->second.use = ++use_; return; }
    while (!cache_.empty() && (cache_.size() >= cache_entry_limit_ || image->rgba.size() > cache_byte_limit_ - stats_.cached_bytes)) {
        const auto oldest = std::min_element(cache_.begin(), cache_.end(), [](const auto& a, const auto& b) { return a.second.use < b.second.use; });
        stats_.cached_bytes -= oldest->second.image->rgba.size(); cache_.erase(oldest); ++stats_.evictions;
    }
    cache_.emplace(key, Cached{image, ++use_});
    stats_.cached_bytes += image->rgba.size();
}
void DiscoveryPreviewPool::worker_loop() {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            condition_.wait(lock, [this]() { return stopping_ || !jobs_.empty(); });
            if (stopping_) return;
            job = std::move(jobs_.front()); jobs_.pop_front(); ++stats_.active;
        }
        DiscoveryPreviewResult result;
        result.generation = job.generation; result.slot = job.request.slot;
        try {
            size_thumbnail(job.request.recipe, job.request.maximum_dimension);
            result.key = core::semantic_fingerprint(job.request.recipe) +
                (job.request.fixed_tick ? ":tick:" + std::to_string(job.request.tick) : ":still");
            {
                std::lock_guard lock(mutex_);
                const auto found = cache_.find(result.key);
                if (found != cache_.end()) {
                    result.image = found->second.image; found->second.use = ++use_;
                    result.cache_hit = true; ++stats_.cache_hits;
                }
            }
            if (!result.image) {
                const core::u64 working_bytes = static_cast<core::u64>(job.request.recipe.render.width) * job.request.recipe.render.height *
                    (std::max)(core::u64{1U}, static_cast<core::u64>(job.request.recipe.nodes.size())) * 32U;
                if (working_bytes > 256U * 1024U * 1024U) {
                    result.error = "preview estimated working set exceeds 256 MiB per worker";
                } else {
                    auto rendered = job.request.fixed_tick
                        ? nodes::render_workflow_tick_reference(job.request.recipe, job.request.tick)
                        : nodes::render_workflow_reference(job.request.recipe);
                    if (rendered.is_error()) result.error = rendered.error().message;
                    else result.image = std::make_shared<const nodes::Image>(std::move(rendered).value());
                }
                std::lock_guard lock(mutex_);
                ++stats_.rendered;
            }
        } catch (const std::exception& error) { result.error = error.what(); }
        catch (...) { result.error = "unexpected preview failure"; }
        std::lock_guard lock(mutex_);
        --stats_.active;
        if (stopping_ || result.generation != generation_) { ++stats_.stale_discarded; continue; }
        if (result.image && !result.cache_hit) {
            try { cache_image(result.key, result.image); } catch (...) { /* Cache is disposable. */ }
        }
        completed_.push_back(std::move(result));
    }
}
}  // namespace artminer::app
