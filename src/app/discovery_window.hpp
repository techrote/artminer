#pragma once

#include <functional>
#include <Windows.h>
#include "core/specimen_browser.hpp"
#include "platform/windows/portable_workspace.hpp"

namespace artminer::app {
using DiscoveryAdoptCallback = std::function<void(core::Recipe)>;

// Modeless studio; the ordinary browser keeps its editable history accessible.
// Adoption is an explicit model command, never a side effect of navigation.
[[nodiscard]] HWND open_discovery_window(HWND owner,
    const platform::windows::WorkspaceLayout& workspace,
    const core::Recipe& founder, const core::ParameterLocks& locks,
    DiscoveryAdoptCallback adopt);

[[nodiscard]] int run_discovery_application(
    const platform::windows::WorkspaceLayout& workspace, const core::Recipe& founder);

}  // namespace artminer::app
