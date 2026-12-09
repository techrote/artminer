#pragma once

#include <algorithm>
#include "core/recipe.hpp"

namespace artminer::app {

// Presentation dimensions only. The caller retains the complete editable recipe.
// Unsupported GPU graphs otherwise run their full-size CPU evaluator on the UI
// thread when adopted; cap that display sample without changing export intent.
[[nodiscard]] inline core::Recipe bounded_cpu_display_recipe(const core::Recipe& recipe) {
    constexpr core::u32 maximum_dimension = 384U;
    core::Recipe display = recipe;
    const core::u32 longest = (std::max)(display.render.width, display.render.height);
    if (longest > maximum_dimension) {
        display.render.width = (std::max)(1U, static_cast<core::u32>(
            static_cast<core::u64>(recipe.render.width) * maximum_dimension / longest));
        display.render.height = (std::max)(1U, static_cast<core::u32>(
            static_cast<core::u64>(recipe.render.height) * maximum_dimension / longest));
    }
    return display;
}

}  // namespace artminer::app
