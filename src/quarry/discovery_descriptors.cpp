#include "quarry/discovery.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace artminer::quarry {
namespace {
double unit(const double value) noexcept {
    return std::round((std::clamp)(value, 0.0, 1.0) * 1'000'000'000.0) / 1'000'000'000.0;
}
core::u8 luma(const nodes::Image& image, const std::size_t index) noexcept {
    const std::size_t offset = index * 4U;
    const unsigned int value = (54U * image.rgba[offset] + 183U * image.rgba[offset + 1U] +
        19U * image.rgba[offset + 2U] + 128U) >> 8U;
    return static_cast<core::u8>((value * image.rgba[offset + 3U] + 127U) / 255U);
}
bool valid(const nodes::Image& image) noexcept {
    const core::u64 pixels = static_cast<core::u64>(image.width) * image.height;
    return image.width != 0U && image.height != 0U && pixels <= 4'194'304ULL && pixels * 4ULL == image.rgba.size();
}
template <std::size_t Size>
double histogram_entropy(const std::array<core::u64, Size>& histogram, const double pixels) {
    double result = 0.0;
    for (const core::u64 count : histogram) {
        if (count != 0U) {
            const double probability = static_cast<double>(count) / pixels;
            result -= probability * std::log2(probability);
        }
    }
    return result / std::log2(static_cast<double>(Size));
}
double coarse_variance(const std::vector<core::u8>& values, const std::size_t width,
    const std::size_t height, const std::size_t divisions, const double mean) {
    double result = 0.0;
    for (std::size_t by = 0U; by < divisions; ++by) {
        const std::size_t y0 = by * height / divisions, y1 = (by + 1U) * height / divisions;
        for (std::size_t bx = 0U; bx < divisions; ++bx) {
            const std::size_t x0 = bx * width / divisions, x1 = (bx + 1U) * width / divisions;
            const std::size_t count = (x1 - x0) * (y1 - y0);
            if (count == 0U) { continue; }
            core::u64 sum = 0U;
            for (std::size_t y = y0; y < y1; ++y) {
                for (std::size_t x = x0; x < x1; ++x) { sum += values[y * width + x]; }
            }
            const double delta = static_cast<double>(sum) / static_cast<double>(count) - mean;
            result += delta * delta * static_cast<double>(count);
        }
    }
    return result / static_cast<double>(values.size());
}
double connectivity(const std::vector<core::u8>& values, const std::size_t width, const std::size_t height) {
    std::vector<core::u8> visited(values.size(), 0U);
    std::vector<std::size_t> stack;
    stack.reserve(values.size());
    std::size_t occupied = 0U, largest = 0U;
    for (std::size_t start = 0U; start < values.size(); ++start) {
        if (values[start] < 128U) { continue; }
        ++occupied;
        if (visited[start] != 0U) { continue; }
        std::size_t count = 0U;
        stack.push_back(start);
        visited[start] = 1U;
        while (!stack.empty()) {
            const std::size_t index = stack.back();
            stack.pop_back();
            ++count;
            const std::size_t x = index % width, y = index / width;
            const auto visit = [&](const std::size_t target) {
                if (visited[target] == 0U && values[target] >= 128U) {
                    visited[target] = 1U;
                    stack.push_back(target);
                }
            };
            if (x != 0U) { visit(index - 1U); }
            if (x + 1U < width) { visit(index + 1U); }
            if (y != 0U) { visit(index - width); }
            if (y + 1U < height) { visit(index + width); }
        }
        largest = (std::max)(largest, count);
    }
    return occupied == 0U ? 0.0 : static_cast<double>(largest) / static_cast<double>(occupied);
}
double repetition(const std::vector<core::u8>& values, const std::size_t width,
    const std::size_t height, const double variance) {
    if (variance < 1.0) { return 0.0; }
    double best = 0.0;
    for (const std::size_t denominator : {8U, 4U, 2U}) {
        for (const bool horizontal : {true, false}) {
            const std::size_t extent = horizontal ? width : height, shift = extent / denominator;
            if (shift == 0U || shift >= extent) { continue; }
            core::u64 error = 0U, count = 0U;
            for (std::size_t y = 0U; y < height - (horizontal ? 0U : shift); ++y) {
                for (std::size_t x = 0U; x < width - (horizontal ? shift : 0U); ++x) {
                    const std::size_t index = y * width + x;
                    const int delta = static_cast<int>(values[index]) - values[index + (horizontal ? shift : shift * width)];
                    error += static_cast<core::u64>(delta * delta);
                    ++count;
                }
            }
            best = (std::max)(best, 1.0 - static_cast<double>(error) / (static_cast<double>(count) * 2.0 * variance));
        }
    }
    return best;
}
}  // namespace

const std::vector<DiscoveryDescriptorInfo>& discovery_descriptor_catalog() {
    static const std::vector<DiscoveryDescriptorInfo> catalog{
        {"brightness", "Brightness", "Mean alpha-premultiplied integer luminance / 255."},
        {"contrast", "Contrast", "Twice luminance standard deviation / 255."},
        {"entropy", "Tone entropy", "Sixteen-bin luminance entropy / 4 bits."},
        {"edge_density", "Edge energy", "Twice mean adjacent luminance difference / 255, clamped."},
        {"hierarchy", "Spatial hierarchy", "Mean 2x2, 4x4 and 8x8 block variance / total luminance variance."},
        {"anisotropy", "Directional strength", "Central-gradient structure tensor anisotropy."},
        {"orientation", "Dominant normal", "Gradient-normal angle [-pi/2,pi/2] mapped to [0,1]."},
        {"symmetry", "Bilateral symmetry", "One minus mean left-right and top-bottom luminance error."},
        {"sparsity", "Dark/empty fraction", "Fraction with alpha-premultiplied luminance below 32."},
        {"colour_spread", "Chromatic spread", "Mean alpha-premultiplied RGB maximum minus minimum / 255."},
        {"colour_entropy", "Colour entropy", "Fixed 4x4x4 alpha-premultiplied RGB-bin entropy / 6 bits."},
        {"connectivity", "Bright connectivity", "Largest four-connected component / pixels with luminance >=128."},
        {"repetition", "Fractional repetition", "Best contrast-normalized similarity at 1/8,1/4,1/2 canvas shifts."},
        {"coherence", "Flow coherence", "Positive normalized dot-product sum of adjacent central gradients."},
        {"motion", "Temporal activity", "Mean absolute luminance change between sampled ticks / 255."},
        {"flicker", "Global flicker", "Mean absolute whole-frame brightness change between sampled ticks / 255."},
    };
    return catalog;
}
std::optional<double> discovery_descriptor_value(const MetricVector& values, const std::string_view name) noexcept {
    for (const auto& value : values) { if (value.name == name) { return value.value; } }
    return std::nullopt;
}
core::Result<MetricVector, QuarryError> compute_discovery_descriptors(const std::vector<nodes::Image>& frames) {
    if (frames.empty() || frames.size() > 16U || !valid(frames.front())) {
        return core::Result<MetricVector, QuarryError>::failure({QuarryErrorCode::metric_failed, "descriptors require 1..16 bounded canonical frames"});
    }
    const auto& image = frames.front();
    for (const auto& frame : frames) {
        if (!valid(frame) || frame.width != image.width || frame.height != image.height) {
            return core::Result<MetricVector, QuarryError>::failure({QuarryErrorCode::metric_failed, "descriptor frames must share valid dimensions"});
        }
    }
    const std::size_t width = image.width, height = image.height, count = width * height;
    const double pixels = static_cast<double>(count);
    std::vector<core::u8> values(count);
    std::vector<std::array<int, 2U>> gradients(count);
    std::array<core::u64, 16U> tones{};
    std::array<core::u64, 64U> colours{};
    core::u64 sum = 0U, squares = 0U, dark = 0U, chroma = 0U;
    for (std::size_t i = 0U; i < count; ++i) {
        values[i] = luma(image, i);
        sum += values[i];
        squares += static_cast<core::u64>(values[i]) * values[i];
        dark += values[i] < 32U ? 1U : 0U;
        ++tones[values[i] >> 4U];
        const unsigned int alpha = image.rgba[i * 4U + 3U];
        const unsigned int r = (image.rgba[i * 4U] * alpha + 127U) / 255U;
        const unsigned int g = (image.rgba[i * 4U + 1U] * alpha + 127U) / 255U;
        const unsigned int b = (image.rgba[i * 4U + 2U] * alpha + 127U) / 255U;
        chroma += (std::max)({r, g, b}) - (std::min)({r, g, b});
        ++colours[((r >> 6U) << 4U) | ((g >> 6U) << 2U) | (b >> 6U)];
    }
    const double mean = static_cast<double>(sum) / pixels;
    const double variance = (std::max)(0.0, static_cast<double>(squares) / pixels - mean * mean);
    double hierarchy = 0.0;
    if (variance >= 1.0) {
        for (const std::size_t divisions : {2U, 4U, 8U}) { hierarchy += coarse_variance(values, width, height, divisions, mean) / variance; }
        hierarchy /= 3.0;
    }
    core::u64 edge_sum = 0U, edge_count = 0U, symmetry_error = 0U;
    double xx = 0.0, xy = 0.0, yy = 0.0;
    for (std::size_t y = 0U; y < height; ++y) {
        for (std::size_t x = 0U; x < width; ++x) {
            const std::size_t i = y * width + x;
            const int here = values[i];
            const int gx = static_cast<int>(values[y * width + (std::min)(x + 1U, width - 1U)]) - values[y * width + (x == 0U ? 0U : x - 1U)];
            const int gy = static_cast<int>(values[(std::min)(y + 1U, height - 1U) * width + x]) - values[(y == 0U ? 0U : y - 1U) * width + x];
            gradients[i] = {gx, gy};
            xx += static_cast<double>(gx) * gx;
            xy += static_cast<double>(gx) * gy;
            yy += static_cast<double>(gy) * gy;
            if (x + 1U < width) { edge_sum += static_cast<core::u64>(std::abs(here - values[i + 1U])); ++edge_count; }
            if (y + 1U < height) { edge_sum += static_cast<core::u64>(std::abs(here - values[i + width])); ++edge_count; }
            symmetry_error += static_cast<core::u64>(std::abs(here - values[y * width + width - 1U - x]));
            symmetry_error += static_cast<core::u64>(std::abs(here - values[(height - 1U - y) * width + x]));
        }
    }
    double dot = 0.0, norm = 0.0;
    const auto pair = [&](const std::size_t a, const std::size_t b) {
        const double ax = gradients[a][0U], ay = gradients[a][1U], bx = gradients[b][0U], by = gradients[b][1U];
        dot += ax * bx + ay * by;
        norm += std::sqrt((ax * ax + ay * ay) * (bx * bx + by * by));
    };
    for (std::size_t y = 0U; y < height; ++y) {
        for (std::size_t x = 0U; x < width; ++x) {
            const std::size_t i = y * width + x;
            if (x + 1U < width) { pair(i, i + 1U); }
            if (y + 1U < height) { pair(i, i + width); }
        }
    }
    double motion = 0.0, flicker = 0.0;
    for (std::size_t f = 1U; f < frames.size(); ++f) {
        core::u64 difference = 0U;
        core::i64 brightness_change = 0;
        for (std::size_t i = 0U; i < count; ++i) {
            const int delta = static_cast<int>(luma(frames[f], i)) - luma(frames[f - 1U], i);
            difference += static_cast<core::u64>(std::abs(delta));
            brightness_change += delta;
        }
        motion += static_cast<double>(difference) / (pixels * 255.0);
        flicker += std::abs(static_cast<double>(brightness_change)) / (pixels * 255.0);
    }
    if (frames.size() > 1U) { motion /= static_cast<double>(frames.size() - 1U); flicker /= static_cast<double>(frames.size() - 1U); }
    MetricVector result{
        {"brightness", unit(mean / 255.0)}, {"contrast", unit(2.0 * std::sqrt(variance) / 255.0)},
        {"entropy", unit(histogram_entropy(tones, pixels))},
        {"edge_density", unit(edge_count == 0U ? 0.0 : 2.0 * static_cast<double>(edge_sum) / (static_cast<double>(edge_count) * 255.0))},
        {"hierarchy", unit(hierarchy)},
        {"anisotropy", unit(xx + yy == 0.0 ? 0.0 : std::sqrt((xx - yy) * (xx - yy) + 4.0 * xy * xy) / (xx + yy))},
        {"orientation", unit(xx + yy == 0.0 ? 0.5 : 0.5 + 0.5 * std::atan2(2.0 * xy, xx - yy) / std::numbers::pi)},
        {"symmetry", unit(1.0 - static_cast<double>(symmetry_error) / (pixels * 510.0))},
        {"sparsity", unit(static_cast<double>(dark) / pixels)}, {"colour_spread", unit(static_cast<double>(chroma) / (pixels * 255.0))},
        {"colour_entropy", unit(histogram_entropy(colours, pixels))}, {"connectivity", unit(connectivity(values, width, height))},
        {"repetition", unit(repetition(values, width, height, variance))}, {"coherence", unit(norm == 0.0 ? 0.0 : dot / norm)},
        {"motion", unit(motion)}, {"flicker", unit(flicker)},
    };
    return core::Result<MetricVector, QuarryError>::success(std::move(result));
}
}  // namespace artminer::quarry
