cmake_minimum_required(VERSION 3.31)

# This project does not use C++ modules; keep the ordinary MSVC dependency path.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

project(CosAdaptivePantyhose VERSION 2.7.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
option(ENABLE_SKYRIM_SE "Build support for Skyrim SE 1.5.97" ON)
option(ENABLE_SKYRIM_AE "Build support for explicitly allowed AE 1.6.x and 1.7.104 candidates" OFF)
option(ENABLE_SKYRIM_VR "Build support for Skyrim VR" OFF)
option(COS_BUILD_SAFETY_TESTS "Build dependency-light native safety behavior tests" OFF)
option(COS_BUILD_UNKNOWN_SHOE_CLIPPING_TOOLS
    "Build the offline unknown-shoe clipping planner, tests, and JSON probe" OFF)
option(COS_BUILD_UNKNOWN_SHOE_CLIPPING_RUNTIME
    "Build the isolated SE+AE runtime clipping experiment into the plugin" OFF)
option(COS_BUILD_AUTO_FIT_DIAGNOSTICS
    "Build the read-only experimental auto-fit diagnostic observer" OFF)
option(COS_BUILD_SCENE_RECONSTRUCTION_DIAGNOSTICS
    "Build the temporary scene-switch/3D reconstruction diagnostic observer" OFF)

if((COS_BUILD_AUTO_FIT_DIAGNOSTICS OR
    COS_BUILD_SCENE_RECONSTRUCTION_DIAGNOSTICS) AND
   NOT COS_BUILD_UNKNOWN_SHOE_CLIPPING_RUNTIME)
    message(FATAL_ERROR
        "COS_BUILD_AUTO_FIT_DIAGNOSTICS requires "
        "COS_BUILD_UNKNOWN_SHOE_CLIPPING_RUNTIME")
endif()

if(ENABLE_SKYRIM_VR)
    message(FATAL_ERROR "CosAdaptivePantyhose does not target Skyrim VR")
endif()
if(NOT ENABLE_SKYRIM_SE AND NOT ENABLE_SKYRIM_AE)
    message(FATAL_ERROR "At least one of ENABLE_SKYRIM_SE or ENABLE_SKYRIM_AE must be enabled")
endif()
if(ENABLE_SKYRIM_SE AND ENABLE_SKYRIM_AE)
    set(COS_ADAPTIVE_RUNTIME_FAMILY "SE+AE")
elseif(ENABLE_SKYRIM_SE)
    set(COS_ADAPTIVE_RUNTIME_FAMILY "SE")
else()
    set(COS_ADAPTIVE_RUNTIME_FAMILY "AE")
endif()
set(COS_ADAPTIVE_RUNTIME_MARKER
    "CosAdaptivePantyhose runtime family: ${COS_ADAPTIVE_RUNTIME_FAMILY}")

set(COS_PROJECT_CPP_SOURCES
    src/main.cpp
    src/CosAdaptive.cpp
    src/Localization.cpp
    src/Menu.cpp
    src/MenuFrameworkCompatibility.cpp
    src/NpcSupport.cpp
    src/SKEEIntegration.cpp
)
set(COS_PROJECT_HEADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/CosAdaptive.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/JsonSupport.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Localization.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Menu.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/MenuFrameworkCompatibility.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/MorphRead.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/NpcSupport.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/OverrideScope.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/RuntimePolicy.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/SKEEIntegration.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/SKEEModelUpdateBatch.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UnknownShoeClipping/ClipPlanner.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UnknownShoeClipping/ClipMaskStore.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UnknownShoeClipping/ClippingRuntime.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UnknownShoeClipping/MaskPainterMath.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UnknownShoeClipping/MeshSubdivision.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UnknownShoeClipping/TuningCurve.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UnknownShoeClipping/VertexCodec.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UnknownShoeShapeFit/ShapeFitPlanner.h"
)
set(COS_VERSION_HEADER "${CMAKE_CURRENT_BINARY_DIR}/CosAdaptiveVersion.h")
set(COS_LOCALIZATION_DEFAULTS_HEADER
    "${CMAKE_CURRENT_BINARY_DIR}/LocalizationDefaults.h")
file(READ
    "${CMAKE_CURRENT_SOURCE_DIR}/data/localization/zh-CN.json"
    COS_LOCALIZATION_ZH_HEX
    HEX)
file(READ
    "${CMAKE_CURRENT_SOURCE_DIR}/data/localization/en.json"
    COS_LOCALIZATION_EN_HEX
    HEX)
string(LENGTH "${COS_LOCALIZATION_ZH_HEX}" COS_LOCALIZATION_ZH_HEX_LENGTH)
string(LENGTH "${COS_LOCALIZATION_EN_HEX}" COS_LOCALIZATION_EN_HEX_LENGTH)
math(EXPR COS_LOCALIZATION_ZH_BYTES "${COS_LOCALIZATION_ZH_HEX_LENGTH} / 2")
math(EXPR COS_LOCALIZATION_EN_BYTES "${COS_LOCALIZATION_EN_HEX_LENGTH} / 2")
string(REGEX REPLACE
    "([0-9a-f][0-9a-f])"
    "0x\\1,"
    COS_LOCALIZATION_ZH_BYTES_DATA
    "${COS_LOCALIZATION_ZH_HEX}")
string(REGEX REPLACE
    "([0-9a-f][0-9a-f])"
    "0x\\1,"
    COS_LOCALIZATION_EN_BYTES_DATA
    "${COS_LOCALIZATION_EN_HEX}")
configure_file(
    src/CosAdaptiveVersion.h.in
    "${COS_VERSION_HEADER}"
    @ONLY
)
configure_file(
    src/LocalizationDefaults.h.in
    "${COS_LOCALIZATION_DEFAULTS_HEADER}"
    @ONLY
)
configure_file(
    packaging/version.rc.in
    "${CMAKE_CURRENT_BINARY_DIR}/CosAdaptivePantyhose.rc"
    @ONLY
)

if(NOT COMMONLIBSSE_NG_ROOT)
    if(DEFINED ENV{COMMONLIBSSE_NG_ROOT})
        set(COMMONLIBSSE_NG_ROOT "$ENV{COMMONLIBSSE_NG_ROOT}")
    else()
        message(FATAL_ERROR "COMMONLIBSSE_NG_ROOT is not set")
    endif()
endif()

if(NOT EXISTS "${COMMONLIBSSE_NG_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR "CommonLibSSE-NG checkout not found: ${COMMONLIBSSE_NG_ROOT}")
endif()

add_subdirectory("${COMMONLIBSSE_NG_ROOT}" commonlib EXCLUDE_FROM_ALL SYSTEM)

if(NOT COMMAND add_commonlibsse_plugin)
    include("${COMMONLIBSSE_NG_ROOT}/cmake/CommonLibSSE.cmake")
endif()

add_commonlibsse_plugin(
    ${PROJECT_NAME}
    NAME "Adjustable Pantyhose"
    AUTHOR "Adjustable Pantyhose Project"
    VERSION ${PROJECT_VERSION}
    USE_ADDRESS_LIBRARY
    SOURCES
        ${COS_PROJECT_CPP_SOURCES}
        ${COS_PROJECT_HEADERS}
)

find_package(nlohmann_json CONFIG REQUIRED)
find_package(SimpleIni CONFIG REQUIRED)

if(COS_BUILD_SAFETY_TESTS)
    enable_testing()
    add_executable(cos_adaptive_safety_tests
        tests/native/safety_contract_tests.cpp
    )
    target_compile_features(cos_adaptive_safety_tests PRIVATE cxx_std_23)
    target_compile_options(cos_adaptive_safety_tests PRIVATE
        /Zc:preprocessor
        /utf-8
        /permissive-
        /EHsc
        /DNOMINMAX
        /DWIN32_LEAN_AND_MEAN
    )
    target_include_directories(cos_adaptive_safety_tests PRIVATE src)
    target_link_libraries(cos_adaptive_safety_tests PRIVATE
        nlohmann_json::nlohmann_json
    )
    add_test(NAME cos_adaptive_safety_tests COMMAND cos_adaptive_safety_tests)
endif()

if(COS_BUILD_UNKNOWN_SHOE_CLIPPING_TOOLS OR COS_BUILD_UNKNOWN_SHOE_CLIPPING_RUNTIME)
    add_library(cos_unknown_shoe_clipping_core STATIC
        src/UnknownShoeClipping/ClipPlanner.cpp
        src/UnknownShoeClipping/ClipPlanner.h
        src/UnknownShoeClipping/ClipMaskStore.cpp
        src/UnknownShoeClipping/ClipMaskStore.h
        src/UnknownShoeClipping/MaskPainterMath.cpp
        src/UnknownShoeClipping/MaskPainterMath.h
        src/UnknownShoeClipping/MeshSubdivision.cpp
        src/UnknownShoeClipping/MeshSubdivision.h
        src/UnknownShoeShapeFit/ShapeFitPlanner.cpp
        src/UnknownShoeShapeFit/ShapeFitPlanner.h
        src/UnknownShoeShapeFit/ShapeFitTrust.cpp
        src/UnknownShoeShapeFit/ShapeFitTrust.h
    )
    target_compile_features(cos_unknown_shoe_clipping_core PUBLIC cxx_std_23)
    target_compile_options(cos_unknown_shoe_clipping_core PRIVATE
        /Zc:preprocessor
        /utf-8
        /permissive-
        /EHsc
        /DNOMINMAX
        /DWIN32_LEAN_AND_MEAN
    )
    target_include_directories(cos_unknown_shoe_clipping_core PUBLIC src)
    target_link_libraries(cos_unknown_shoe_clipping_core PUBLIC
        nlohmann_json::nlohmann_json
    )
endif()

if(COS_BUILD_UNKNOWN_SHOE_CLIPPING_TOOLS)
    enable_testing()
    add_executable(cos_unknown_shoe_clipping_tests
        tests/native/unknown_shoe_clipping_tests.cpp
    )
    target_compile_features(cos_unknown_shoe_clipping_tests PRIVATE cxx_std_23)
    target_compile_options(cos_unknown_shoe_clipping_tests PRIVATE
        /Zc:preprocessor
        /utf-8
        /permissive-
        /EHsc
        /DNOMINMAX
        /DWIN32_LEAN_AND_MEAN
    )
    target_link_libraries(cos_unknown_shoe_clipping_tests PRIVATE
        cos_unknown_shoe_clipping_core
    )
    add_test(
        NAME cos_unknown_shoe_clipping_tests
        COMMAND cos_unknown_shoe_clipping_tests
    )

    add_executable(cos_unknown_shoe_shape_fit_tests
        tests/native/unknown_shoe_shape_fit_tests.cpp
    )
    target_compile_features(cos_unknown_shoe_shape_fit_tests PRIVATE cxx_std_23)
    target_compile_options(cos_unknown_shoe_shape_fit_tests PRIVATE
        /Zc:preprocessor
        /utf-8
        /permissive-
        /EHsc
        /DNOMINMAX
        /DWIN32_LEAN_AND_MEAN
    )
    target_link_libraries(cos_unknown_shoe_shape_fit_tests PRIVATE
        cos_unknown_shoe_clipping_core
    )
    add_test(
        NAME cos_unknown_shoe_shape_fit_tests
        COMMAND cos_unknown_shoe_shape_fit_tests
    )

    add_executable(cos_clip_mask_painter_tests
        tests/native/clip_mask_painter_tests.cpp
    )
    target_compile_features(cos_clip_mask_painter_tests PRIVATE cxx_std_23)
    target_compile_options(cos_clip_mask_painter_tests PRIVATE
        /Zc:preprocessor
        /utf-8
        /permissive-
        /EHsc
        /DNOMINMAX
        /DWIN32_LEAN_AND_MEAN
    )
    target_link_libraries(cos_clip_mask_painter_tests PRIVATE
        cos_unknown_shoe_clipping_core
    )
    add_test(
        NAME cos_clip_mask_painter_tests
        COMMAND cos_clip_mask_painter_tests
    )

    add_executable(cos_mesh_subdivision_tests
        tests/native/mesh_subdivision_tests.cpp
    )
    target_compile_features(cos_mesh_subdivision_tests PRIVATE cxx_std_23)
    target_compile_options(cos_mesh_subdivision_tests PRIVATE
        /Zc:preprocessor
        /utf-8
        /permissive-
        /EHsc
        /DNOMINMAX
        /DWIN32_LEAN_AND_MEAN
    )
    target_link_libraries(cos_mesh_subdivision_tests PRIVATE
        cos_unknown_shoe_clipping_core
    )
    add_test(
        NAME cos_mesh_subdivision_tests
        COMMAND cos_mesh_subdivision_tests
    )

    add_executable(cos_clipping_planner_probe
        tools/clipping_planner_probe_main.cpp
    )
    target_compile_features(cos_clipping_planner_probe PRIVATE cxx_std_23)
    target_compile_options(cos_clipping_planner_probe PRIVATE
        /Zc:preprocessor
        /utf-8
        /permissive-
        /EHsc
        /DNOMINMAX
        /DWIN32_LEAN_AND_MEAN
    )
    target_link_libraries(cos_clipping_planner_probe PRIVATE
        cos_unknown_shoe_clipping_core
        nlohmann_json::nlohmann_json
    )
endif()

if(COS_BUILD_UNKNOWN_SHOE_CLIPPING_RUNTIME)
    target_sources(${PROJECT_NAME} PRIVATE
        src/UnknownShoeClipping/ClippingRuntime.cpp
        src/UnknownShoeClipping/ClippingRuntime.h
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        COS_UNKNOWN_SHOE_CLIPPING_EXPERIMENT=1
    )
    target_link_libraries(${PROJECT_NAME} PRIVATE
        cos_unknown_shoe_clipping_core
        d3d11
    )
endif()

if(COS_BUILD_AUTO_FIT_DIAGNOSTICS)
    target_sources(${PROJECT_NAME} PRIVATE
        src/AutoFitDiagnostics.cpp
        src/AutoFitDiagnostics.h
        src/AutoFitDiagnosticsSKEE.inl
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        COS_AUTO_FIT_DIAGNOSTIC_BUILD=1
    )
endif()

if(COS_BUILD_SCENE_RECONSTRUCTION_DIAGNOSTICS)
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD=1
    )
endif()

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_compile_options(${PROJECT_NAME} PRIVATE
    /Zc:preprocessor
    /utf-8
    /permissive-
    /EHsc
    /DNOMINMAX
    /DWIN32_LEAN_AND_MEAN
    $<$<CONFIG:Release>:/Z7>
)
target_link_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Release>:/DEBUG:FULL>)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/pch.h)
set_source_files_properties(
    ${COS_PROJECT_CPP_SOURCES}
    PROPERTIES
    OBJECT_DEPENDS
        "${COS_PROJECT_HEADERS};${COS_VERSION_HEADER};${COS_LOCALIZATION_DEFAULTS_HEADER}"
)
target_include_directories(${PROJECT_NAME} PRIVATE
    src
    "${CMAKE_CURRENT_BINARY_DIR}"
    vendor/SKEE/include
    vendor/SKSEMenuFramework/include
)
target_sources(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/CosAdaptivePantyhose.rc"
)
target_link_libraries(${PROJECT_NAME} PRIVATE
    bcrypt
    nlohmann_json::nlohmann_json
    SimpleIni::SimpleIni
)

set_target_properties(${PROJECT_NAME} PROPERTIES
    OUTPUT_NAME "CosAdaptivePantyhose"
    PREFIX ""
)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION "SKSE/Plugins")
install(FILES
    data/baseline.json
    data/overrides.json
    data/settings.ini
    evidence/asset-morph-index.json
    evidence/profile-verification.json
    DESTINATION "SKSE/Plugins/CosAdaptivePantyhose"
)
install(FILES
    data/profiles/cos-caenarvon.json
    data/profiles/cos-caenarvon-paired.json
    DESTINATION "SKSE/Plugins/CosAdaptivePantyhose/profiles"
)
install(DIRECTORY
    data/localization
    DESTINATION "SKSE/Plugins/CosAdaptivePantyhose"
    FILES_MATCHING PATTERN "*.json"
)

