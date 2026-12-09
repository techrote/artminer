#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "core/recipe.hpp"
#include "core/result.hpp"
#include "nodes/static_evaluator.hpp"

namespace artminer::app {

inline constexpr std::size_t kDiscoveryPreviewRequestLimit = 20U;
inline constexpr core::u32 kDiscoveryPreviewDimensionLimit = 512U;

struct DiscoveryPreviewRequest final {
    std::size_t slot{0U};
    core::Recipe recipe;
    core::u64 tick{0U};
    core::u32 maximum_dimension{160U};
    bool fixed_tick{false};
};
struct DiscoveryPreviewResult final {
    core::u64 generation{0U};
    std::size_t slot{0U};
    std::string key;
    std::shared_ptr<const nodes::Image> image;
    std::string error;
    bool cache_hit{false};
};
struct DiscoveryPreviewStats final {
    std::size_t queued{0U};
    std::size_t active{0U};
    std::size_t cached_images{0U};
    std::size_t cached_bytes{0U};
    core::u64 rendered{0U};
    core::u64 cache_hits{0U};
    core::u64 evictions{0U};
    core::u64 stale_discarded{0U};
};

// Opaque black display copy only; source RGBA bytes and canonical hashes remain unchanged.
[[nodiscard]] std::vector<core::u8> composite_preview_bgra(const nodes::Image& image);

// Presentation only: immutable recipes go through the canonical evaluator.
// Navigation replaces pending work, and old-page completions are discarded.
// Cache state is disposable and bounded by bytes and entry count.
class DiscoveryPreviewPool final {
public:
    explicit DiscoveryPreviewPool(std::size_t workers = 2U,
        std::size_t cache_bytes = 16U * 1024U * 1024U, std::size_t cache_entries = 48U);
    ~DiscoveryPreviewPool();
    DiscoveryPreviewPool(const DiscoveryPreviewPool&) = delete;
    DiscoveryPreviewPool& operator=(const DiscoveryPreviewPool&) = delete;
    [[nodiscard]] core::Result<core::u64, std::string> submit(std::vector<DiscoveryPreviewRequest> requests);
    [[nodiscard]] std::vector<DiscoveryPreviewResult> take_completed();
    void cancel_pending();
    void clear_cache();
    void request_stop();
    [[nodiscard]] bool idle() const;
    [[nodiscard]] DiscoveryPreviewStats stats() const;
private:
    struct Job final { core::u64 generation{0U}; DiscoveryPreviewRequest request; };
    struct Cached final { std::shared_ptr<const nodes::Image> image; core::u64 use{0U}; };
    void worker_loop();
    void cache_image(const std::string& key, const std::shared_ptr<const nodes::Image>& image);
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::deque<Job> jobs_;
    std::vector<DiscoveryPreviewResult> completed_;
    std::map<std::string, Cached, std::less<>> cache_;
    std::vector<std::thread> workers_;
    DiscoveryPreviewStats stats_;
    std::size_t cache_byte_limit_{0U};
    std::size_t cache_entry_limit_{0U};
    core::u64 generation_{0U};
    core::u64 use_{0U};
    bool stopping_{false};
};

}  // namespace artminer::app
