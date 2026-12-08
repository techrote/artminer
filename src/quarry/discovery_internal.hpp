#pragma once
#include "quarry/discovery.hpp"
namespace artminer::quarry::discovery_detail {
[[nodiscard]] core::Result<void, QuarryError> validate_manifest(DiscoveryManifest& manifest);
[[nodiscard]] core::Result<void, QuarryError> write_atomic(const std::filesystem::path& path, std::string_view text);
[[nodiscard]] std::filesystem::path checkpoint_path(const std::filesystem::path& manifest);
[[nodiscard]] core::Result<core::ParameterLocks, QuarryError> parse_parameter_locks(std::string_view text);
[[nodiscard]] std::string catalog_identity();
}  // namespace artminer::quarry::discovery_detail
