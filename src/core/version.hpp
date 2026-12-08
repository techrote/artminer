#pragma once

#include <string_view>

namespace artminer::core {

inline constexpr std::string_view kProductName = "ArtMiner";
inline constexpr std::string_view kVersion = "1.0.0";
inline constexpr std::string_view kVersionDetail = "Autonomous Artistic Discovery 001 — Experimental / Draft / HOLD";
inline constexpr std::string_view kReleaseChannel = "experimental";
#ifdef ARTMINER_BUILD_ID
inline constexpr std::string_view kBuildSource = ARTMINER_BUILD_ID;
#else
inline constexpr std::string_view kBuildSource = "unrecorded";
#endif

}  // namespace artminer::core
