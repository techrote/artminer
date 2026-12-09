cmake_minimum_required(VERSION 3.24)

project(ArtMiner VERSION 1.0.0 LANGUAGES CXX)

option(ARTMINER_CORE_RESEARCH "Build canonical-core research tools without the Windows application" OFF)

if(NOT WIN32 AND NOT ARTMINER_CORE_RESEARCH)
    message(FATAL_ERROR "ArtMiner targets Windows 10/11 x64.")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "ArtMiner requires a 64-bit build. Configure CMake for x64.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(ARTMINER_WARNINGS_AS_ERRORS "Treat ArtMiner compiler warnings as errors" ON)

function(artminer_apply_warnings target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE
            /W4
            /permissive-
            /Zc:__cplusplus
            /utf-8
            /fp:precise
            $<$<BOOL:${ARTMINER_WARNINGS_AS_ERRORS}>:/WX>
        )
    else()
        target_compile_options(${target_name} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -ffp-contract=off
            $<$<BOOL:${ARTMINER_WARNINGS_AS_ERRORS}>:-Werror>
        )
    endif()
endfunction()

# Domain-neutral deterministic substrate. Downstream forks can link this target
# with their own node catalog while leaving ArtMiner's catalog/application above it.
add_library(artminer_engine STATIC
    src/core/graph.cpp
    src/core/hash.cpp
    src/core/node_registry.cpp
    src/core/prng.cpp
    src/core/recipe.cpp
)
target_include_directories(artminer_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
artminer_apply_warnings(artminer_engine)

add_library(artminer_core STATIC
    src/core/animation.cpp
    src/core/breeding.cpp
    src/core/builtin_node_registry.cpp
    src/core/discovery_nodes.cpp
    src/core/glyph_nodes.cpp
    src/core/growth_nodes.cpp
    src/core/lineage_record.cpp
    src/core/material_nodes.cpp
    src/core/parameter_locks_lineage.cpp
    src/core/specimen_browser.cpp
    src/core/topology_lineage.cpp
    src/core/topology_mutation.cpp
    src/core/topology_specimen.cpp
)
target_include_directories(artminer_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(artminer_core PUBLIC artminer_engine)
artminer_apply_warnings(artminer_core)

add_library(artminer_nodes STATIC
    src/nodes/discovery_evaluator.cpp
    src/nodes/glyph_synthesis.cpp
    src/nodes/growth_evaluator.cpp
    src/nodes/material_evaluator.cpp
    src/nodes/motion_evaluator.cpp
    src/nodes/static_evaluator.cpp
)
target_include_directories(artminer_nodes PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(artminer_nodes PUBLIC artminer_core)
artminer_apply_warnings(artminer_nodes)

add_library(artminer_quarry STATIC
    src/quarry/candidate_recipe.cpp
    src/quarry/discovery.cpp
    src/quarry/discovery_descriptors.cpp
    src/quarry/discovery_manifest.cpp
    src/quarry/diversity.cpp
    src/quarry/metrics.cpp
    src/quarry/quarry.cpp
    src/quarry/seam.cpp
    src/quarry/thumbnail_cache.cpp
    src/quarry/topology_search.cpp
)
target_include_directories(artminer_quarry PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(artminer_quarry PUBLIC artminer_core artminer_nodes)
artminer_apply_warnings(artminer_quarry)

# Bind resumable discovery to the algorithm sources, independently of comments
# in the evidence gallery or changes to unrelated UI files. Normalize checkout
# line endings so the same source has the same identity on Windows and hosts.
file(GLOB_RECURSE ARTMINER_ALGORITHM_FILES CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    src/core/*.cpp src/core/*.hpp src/nodes/*.cpp src/nodes/*.hpp src/quarry/*.cpp src/quarry/*.hpp)
list(SORT ARTMINER_ALGORITHM_FILES)
set(ARTMINER_ALGORITHM_PAYLOAD "artminer-algorithm-source-v1\n")
foreach(source_file IN LISTS ARTMINER_ALGORITHM_FILES)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${source_file}")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/${source_file}" source_text)
    string(REPLACE "\r\n" "\n" source_text "${source_text}")
    string(SHA256 source_hash "${source_text}")
    string(APPEND ARTMINER_ALGORITHM_PAYLOAD "${source_file} ${source_hash}\n")
endforeach()
string(SHA256 ARTMINER_ALGORITHM_SOURCE_ID "${ARTMINER_ALGORITHM_PAYLOAD}")
# Accepted Windows /fp:precise evaluates multiply/add separately. Some host
# toolchains default to FMA contraction, which changes parameter rounding at
# exact 1e-9 boundaries. Bind this execution policy as well as source text.
string(SHA256 ARTMINER_DISCOVERY_SOURCE_ID
    "artminer-fp-policy-1\n${ARTMINER_ALGORITHM_SOURCE_ID}\nseparate-multiply-add\n")
target_compile_definitions(artminer_quarry PRIVATE ARTMINER_DISCOVERY_SOURCE_ID="${ARTMINER_DISCOVERY_SOURCE_ID}")
execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE ARTMINER_BUILD_ID OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT ARTMINER_BUILD_ID)
    set(ARTMINER_BUILD_ID "source-archive")
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/artminer-build-source.txt"
    "git_head ${ARTMINER_BUILD_ID}\nalgorithm_source ${ARTMINER_DISCOVERY_SOURCE_ID}\ncode_source ${ARTMINER_ALGORITHM_SOURCE_ID}\nfloating_contract separate-multiply-add-v1\ncompiler ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}\n")

# Source-bound arithmetic counterexample, captured on both actual platforms.
add_executable(ArtMinerMutationProbe tools/discovery_mutation_probe.cpp)
target_link_libraries(ArtMinerMutationProbe PRIVATE artminer_quarry)
artminer_apply_warnings(ArtMinerMutationProbe)

add_executable(ArtMinerDiscoveryCompatibilityTests tests/discovery_compatibility_test.cpp)
target_link_libraries(ArtMinerDiscoveryCompatibilityTests PRIVATE artminer_core artminer_nodes artminer_quarry)
target_compile_definitions(ArtMinerDiscoveryCompatibilityTests PRIVATE ARTMINER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
artminer_apply_warnings(ArtMinerDiscoveryCompatibilityTests)
enable_testing()
add_test(NAME artminer.discovery-compatibility COMMAND ArtMinerDiscoveryCompatibilityTests)

add_executable(ArtMinerDiscoverySystemsTests tests/discovery_systems_test.cpp)
target_link_libraries(ArtMinerDiscoverySystemsTests PRIVATE artminer_core artminer_nodes)
artminer_apply_warnings(ArtMinerDiscoverySystemsTests)
add_test(NAME artminer.discovery-systems COMMAND ArtMinerDiscoverySystemsTests)

add_executable(ArtMinerDiscoverySearchTests tests/discovery_search_test.cpp)
target_link_libraries(ArtMinerDiscoverySearchTests PRIVATE artminer_core artminer_nodes artminer_quarry)
artminer_apply_warnings(ArtMinerDiscoverySearchTests)
add_test(NAME artminer.discovery-search COMMAND ArtMinerDiscoverySearchTests)

add_library(artminer_discovery_commands STATIC src/app/discovery_command.cpp)
target_link_libraries(artminer_discovery_commands PUBLIC artminer_quarry)
artminer_apply_warnings(artminer_discovery_commands)

add_executable(ArtMinerDiscoveryPreviewTests tests/discovery_preview_test.cpp src/app/discovery_preview.cpp)
target_link_libraries(ArtMinerDiscoveryPreviewTests PRIVATE artminer_core artminer_nodes)
artminer_apply_warnings(ArtMinerDiscoveryPreviewTests)
add_test(NAME artminer.discovery-preview COMMAND ArtMinerDiscoveryPreviewTests)

# A research-only execution surface for the exact canonical libraries. This is
# not a non-Windows application port and supplies no alternate evaluator.
if(ARTMINER_CORE_RESEARCH)
    add_executable(ArtMinerResearch tools/research_main.cpp)
    target_compile_definitions(ArtMinerResearch PRIVATE ARTMINER_BUILD_ID="${ARTMINER_BUILD_ID}")
    target_link_libraries(ArtMinerResearch PRIVATE artminer_core artminer_nodes artminer_quarry artminer_discovery_commands)
    artminer_apply_warnings(ArtMinerResearch)
    enable_testing()
    foreach(pair IN ITEMS
        "EngineFork|engine_fork_readiness"
        "Growth|growth_systems"
        "Motion|motion_systems"
        "Quarry|quarry"
        "QuarryThumbnail|quarry_thumbnail")
        string(REPLACE "|" ";" fields "${pair}")
        list(GET fields 0 target)
        list(GET fields 1 source)
        add_executable(ArtMinerResearch${target}Tests tests/${source}_test.cpp)
        if(target STREQUAL "EngineFork")
            target_link_libraries(ArtMinerResearch${target}Tests PRIVATE artminer_engine)
        else()
            target_link_libraries(ArtMinerResearch${target}Tests PRIVATE artminer_core artminer_nodes artminer_quarry)
        endif()
        artminer_apply_warnings(ArtMinerResearch${target}Tests)
        add_test(NAME artminer.research.${source} COMMAND ArtMinerResearch${target}Tests)
    endforeach()
    if(NOT WIN32)
        return()
    endif()
endif()

add_library(artminer_platform_windows STATIC
    src/platform/windows/browser_store.cpp
    src/platform/windows/lineage_store.cpp
    src/platform/windows/portable_workspace.cpp
)
target_include_directories(artminer_platform_windows PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(artminer_platform_windows PUBLIC artminer_core)
target_compile_definitions(artminer_platform_windows PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(artminer_platform_windows)

add_library(artminer_export_windows STATIC
    src/export/export.cpp
    src/export/glyph_export.cpp
    src/export/windows/wic_image.cpp
    src/export/windows/wic_png.cpp
)
target_include_directories(artminer_export_windows PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(artminer_export_windows PUBLIC artminer_core artminer_nodes windowscodecs ole32)
target_compile_definitions(artminer_export_windows PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(artminer_export_windows)

add_library(artminer_gpu_windows STATIC
    src/gpu/d3d11_preview.cpp
)
target_include_directories(artminer_gpu_windows PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(artminer_gpu_windows PUBLIC artminer_core artminer_nodes d3d11 dxgi d3dcompiler)
target_compile_definitions(artminer_gpu_windows PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(artminer_gpu_windows)

add_executable(ArtMiner
    src/app/browser_window.cpp
    src/app/discovery_window.cpp
    src/app/discovery_preview.cpp
    src/app/export_command.cpp
    src/app/export_window.cpp
    src/app/glyph_preview_window.cpp
    src/app/lineage_window.cpp
    src/app/main_am013.cpp
    src/app/material_command.cpp
    src/app/material_window.cpp
    src/app/playback_window.cpp
    src/app/quarry_command.cpp
    src/app/quarry_diversity_command.cpp
    src/app/quarry_window.cpp
)
target_link_libraries(ArtMiner PRIVATE
    artminer_core
    artminer_nodes
    artminer_quarry
    artminer_discovery_commands
    artminer_platform_windows
    artminer_export_windows
    artminer_gpu_windows
    user32
    gdi32
    comdlg32
    comctl32
)
target_compile_definitions(ArtMiner PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_definitions(ArtMiner PRIVATE ARTMINER_BUILD_ID="${ARTMINER_BUILD_ID}")
artminer_apply_warnings(ArtMiner)

add_executable(ArtMinerEngineForkTests tests/engine_fork_readiness_test.cpp)
target_link_libraries(ArtMinerEngineForkTests PRIVATE artminer_engine)
artminer_apply_warnings(ArtMinerEngineForkTests)

add_executable(ArtMinerTests tests/test_main.cpp)
target_link_libraries(ArtMinerTests PRIVATE artminer_core artminer_nodes artminer_platform_windows artminer_export_windows artminer_gpu_windows)
target_compile_definitions(ArtMinerTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX ARTMINER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
artminer_apply_warnings(ArtMinerTests)

add_executable(ArtMinerGpuTests tests/gpu_preview_test.cpp)
target_link_libraries(ArtMinerGpuTests PRIVATE artminer_core artminer_nodes artminer_gpu_windows)
target_compile_definitions(ArtMinerGpuTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX ARTMINER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
artminer_apply_warnings(ArtMinerGpuTests)

add_executable(ArtMinerSpecimenTests tests/specimen_browser_test.cpp)
target_link_libraries(ArtMinerSpecimenTests PRIVATE artminer_core artminer_platform_windows)
target_compile_definitions(ArtMinerSpecimenTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(ArtMinerSpecimenTests)

add_executable(ArtMinerGrowthTests tests/growth_systems_test.cpp)
target_link_libraries(ArtMinerGrowthTests PRIVATE artminer_core artminer_nodes)
target_compile_definitions(ArtMinerGrowthTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(ArtMinerGrowthTests)

add_executable(ArtMinerMotionTests tests/motion_systems_test.cpp)
target_link_libraries(ArtMinerMotionTests PRIVATE artminer_core artminer_nodes)
target_compile_definitions(ArtMinerMotionTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(ArtMinerMotionTests)

add_executable(ArtMinerBreedingTests tests/breeding_lineage_test.cpp)
target_link_libraries(ArtMinerBreedingTests PRIVATE artminer_core artminer_nodes artminer_platform_windows)
target_compile_definitions(ArtMinerBreedingTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(ArtMinerBreedingTests)

add_executable(ArtMinerExportTests tests/export_test.cpp)
target_link_libraries(ArtMinerExportTests PRIVATE artminer_core artminer_nodes artminer_export_windows)
target_compile_definitions(ArtMinerExportTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX ARTMINER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
artminer_apply_warnings(ArtMinerExportTests)

add_executable(ArtMinerQuarryTests tests/quarry_test.cpp)
target_link_libraries(ArtMinerQuarryTests PRIVATE artminer_core artminer_nodes artminer_quarry)
target_compile_definitions(ArtMinerQuarryTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(ArtMinerQuarryTests)

add_executable(ArtMinerQuarryThumbnailTests tests/quarry_thumbnail_test.cpp)
target_link_libraries(ArtMinerQuarryThumbnailTests PRIVATE artminer_core artminer_nodes artminer_quarry)
target_compile_definitions(ArtMinerQuarryThumbnailTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(ArtMinerQuarryThumbnailTests)

add_executable(ArtMinerQuarryDiversityTests tests/quarry_diversity_test.cpp)
target_link_libraries(ArtMinerQuarryDiversityTests PRIVATE artminer_core artminer_nodes artminer_quarry artminer_platform_windows)
target_compile_definitions(ArtMinerQuarryDiversityTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(ArtMinerQuarryDiversityTests)

add_executable(ArtMinerGlyphTests tests/glyph_synthesis_test.cpp)
target_link_libraries(ArtMinerGlyphTests PRIVATE artminer_core artminer_nodes artminer_export_windows)
target_compile_definitions(ArtMinerGlyphTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX ARTMINER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
artminer_apply_warnings(ArtMinerGlyphTests)

add_executable(ArtMinerMaterialTests tests/material_workflows_test.cpp)
target_link_libraries(ArtMinerMaterialTests PRIVATE artminer_core artminer_nodes artminer_quarry artminer_export_windows)
target_compile_definitions(ArtMinerMaterialTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX ARTMINER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
artminer_apply_warnings(ArtMinerMaterialTests)

add_executable(ArtMinerTopologyTests tests/topology_mutation_test.cpp)
target_link_libraries(ArtMinerTopologyTests PRIVATE artminer_core artminer_nodes artminer_quarry artminer_export_windows)
target_compile_definitions(ArtMinerTopologyTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX ARTMINER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
artminer_apply_warnings(ArtMinerTopologyTests)

add_executable(ArtMinerReleaseHardeningTests tests/release_hardening_test.cpp)
target_link_libraries(ArtMinerReleaseHardeningTests PRIVATE artminer_core artminer_nodes artminer_platform_windows artminer_export_windows)
target_compile_definitions(ArtMinerReleaseHardeningTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
artminer_apply_warnings(ArtMinerReleaseHardeningTests)

add_executable(ArtMinerReleaseBenchmark tests/release_benchmark.cpp)
target_link_libraries(ArtMinerReleaseBenchmark PRIVATE artminer_core artminer_nodes artminer_quarry artminer_export_windows)
target_compile_definitions(ArtMinerReleaseBenchmark PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX ARTMINER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
artminer_apply_warnings(ArtMinerReleaseBenchmark)

enable_testing()
add_test(NAME artminer.engine-fork-readiness COMMAND ArtMinerEngineForkTests)
add_test(NAME artminer.unit COMMAND ArtMinerTests)
add_test(NAME artminer.gpu-preview COMMAND ArtMinerGpuTests)
add_test(NAME artminer.specimen-browser COMMAND ArtMinerSpecimenTests)
add_test(NAME artminer.growth COMMAND ArtMinerGrowthTests)
add_test(NAME artminer.motion COMMAND ArtMinerMotionTests)
add_test(NAME artminer.breeding-lineage COMMAND ArtMinerBreedingTests)
add_test(NAME artminer.export COMMAND ArtMinerExportTests)
add_test(NAME artminer.quarry COMMAND ArtMinerQuarryTests)
add_test(NAME artminer.quarry-thumbnail COMMAND ArtMinerQuarryThumbnailTests)
add_test(NAME artminer.quarry-diversity COMMAND ArtMinerQuarryDiversityTests)
add_test(NAME artminer.glyph-ansi COMMAND ArtMinerGlyphTests)
add_test(NAME artminer.material-workflows COMMAND ArtMinerMaterialTests)
add_test(NAME artminer.topology-mutation COMMAND ArtMinerTopologyTests)
add_test(NAME artminer.release-hardening COMMAND ArtMinerReleaseHardeningTests)
add_test(NAME artminer.version COMMAND ArtMiner --version)
set_tests_properties(artminer.version PROPERTIES PASS_REGULAR_EXPRESSION "ArtMiner 1.0.0")
add_test(NAME artminer.help COMMAND ArtMiner --help)
set_tests_properties(artminer.help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: ArtMiner")
add_test(NAME artminer.workspace COMMAND ArtMiner --workspace "${CMAKE_CURRENT_BINARY_DIR}/ctest-workspace" --check-workspace)
set_tests_properties(artminer.workspace PROPERTIES PASS_REGULAR_EXPRESSION "workspace ready:")
add_test(NAME artminer.recipe.validate COMMAND ArtMiner recipe validate "${CMAKE_CURRENT_SOURCE_DIR}/examples/am002-minimal.amr")
set_tests_properties(artminer.recipe.validate PROPERTIES PASS_REGULAR_EXPRESSION "valid b9aed1288926e59c8c40115733cd32bf")
add_test(NAME artminer.recipe.inspect COMMAND ArtMiner recipe inspect "${CMAKE_CURRENT_SOURCE_DIR}/examples/am002-minimal.amr")
set_tests_properties(artminer.recipe.inspect PROPERTIES PASS_REGULAR_EXPRESSION "fingerprint: b9aed1288926e59c8c40115733cd32bf")
add_test(NAME artminer.recipe.validate.glyph COMMAND ArtMiner recipe validate "${CMAKE_CURRENT_SOURCE_DIR}/examples/am012-glyph-x-lines.amr")
add_test(NAME artminer.recipe.validate.material COMMAND ArtMiner recipe validate "${CMAKE_CURRENT_SOURCE_DIR}/examples/am013-height-normal.amr")
add_test(NAME artminer.render.reference COMMAND ArtMiner render "${CMAKE_CURRENT_SOURCE_DIR}/examples/am003-fbm-warp.amr" "${CMAKE_CURRENT_BINARY_DIR}/ctest-am003-fbm-warp.png")
set_tests_properties(artminer.render.reference PROPERTIES PASS_REGULAR_EXPRESSION "rendered .* image-hash")
add_test(NAME artminer.render.growth COMMAND ArtMiner render "${CMAKE_CURRENT_SOURCE_DIR}/examples/am006-reaction-diffusion.amr" "${CMAKE_CURRENT_BINARY_DIR}/ctest-am006-growth.png")
set_tests_properties(artminer.render.growth PROPERTIES PASS_REGULAR_EXPRESSION "rendered .* image-hash")
add_test(NAME artminer.render.motion-tick COMMAND ArtMiner render-tick "${CMAKE_CURRENT_SOURCE_DIR}/examples/am007-particle-flow.amr" 12 "${CMAKE_CURRENT_BINARY_DIR}/ctest-am007-flow.png")
set_tests_properties(artminer.render.motion-tick PROPERTIES PASS_REGULAR_EXPRESSION "rendered tick 12 .* image-hash")
add_test(NAME artminer.render.feedback-tick COMMAND ArtMiner render-tick "${CMAKE_CURRENT_SOURCE_DIR}/examples/am007-feedback-trails.amr" 4 "${CMAKE_CURRENT_BINARY_DIR}/ctest-am007-feedback.png")
set_tests_properties(artminer.render.feedback-tick PROPERTIES PASS_REGULAR_EXPRESSION "rendered tick 4 .* image-hash")
add_test(NAME artminer.render.motion-range COMMAND ArtMiner render-range "${CMAKE_CURRENT_SOURCE_DIR}/examples/am007-particle-flow.amr" 0 2 "${CMAKE_CURRENT_BINARY_DIR}/ctest-am007-range")
set_tests_properties(artminer.render.motion-range PROPERTIES PASS_REGULAR_EXPRESSION "rendered tick 2 .* image-hash")
add_test(NAME artminer.material.seam COMMAND ArtMiner material seam "${CMAKE_CURRENT_SOURCE_DIR}/examples/am013-seamless-texture.amr" main 0.000001)
set_tests_properties(artminer.material.seam PROPERTIES PASS_REGULAR_EXPRESSION "seam PASS")
add_test(NAME artminer.material.loop COMMAND ArtMiner material loop "${CMAKE_CURRENT_SOURCE_DIR}/examples/am013-validated-loop.amr" 32 main 0.000001)
set_tests_properties(artminer.material.loop PROPERTIES PASS_REGULAR_EXPRESSION "loop VALIDATED")

if(WIN32)
    add_executable(ArtMinerDiscoveryStudioNativeTests
        tests/discovery_studio_native_test.cpp
        src/app/discovery_window.cpp
        src/app/discovery_preview.cpp)
    target_link_libraries(ArtMinerDiscoveryStudioNativeTests PRIVATE
        artminer_core artminer_nodes artminer_quarry artminer_platform_windows artminer_export_windows
        user32 gdi32 comdlg32 comctl32)
    target_compile_definitions(ArtMinerDiscoveryStudioNativeTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
        ARTMINER_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    artminer_apply_warnings(ArtMinerDiscoveryStudioNativeTests)
    add_test(NAME artminer.discovery-studio-native COMMAND ArtMinerDiscoveryStudioNativeTests)
    set_tests_properties(artminer.discovery-studio-native PROPERTIES TIMEOUT 180)
endif()
