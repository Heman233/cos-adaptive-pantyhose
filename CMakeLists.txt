cmake_minimum_required(VERSION 3.31)

# This project does not use C++ modules; keep the ordinary MSVC dependency path.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

project(CosAdaptivePantyhose VERSION 2.4.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(COS_PROJECT_CPP_SOURCES
    src/main.cpp
    src/CosAdaptive.cpp
    src/Menu.cpp
    src/SKEEIntegration.cpp
)
set(COS_PROJECT_HEADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/CosAdaptive.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Menu.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/SKEEIntegration.h"
)
set(COS_VERSION_HEADER "${CMAKE_CURRENT_BINARY_DIR}/CosAdaptiveVersion.h")
configure_file(
    src/CosAdaptiveVersion.h.in
    "${COS_VERSION_HEADER}"
    @ONLY
)
configure_file(
    packaging/version.rc.in
    "${CMAKE_CURRENT_BINARY_DIR}/CosAdaptivePantyhose.rc"
    @ONLY
)

set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)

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
    NAME "CosAdaptivePantyhose"
    AUTHOR "Cos Adaptive Pantyhose Project"
    VERSION ${PROJECT_VERSION}
    USE_ADDRESS_LIBRARY
    SOURCES
        ${COS_PROJECT_CPP_SOURCES}
        ${COS_PROJECT_HEADERS}
)

find_package(nlohmann_json CONFIG REQUIRED)
find_package(SimpleIni CONFIG REQUIRED)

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
    OBJECT_DEPENDS "${COS_PROJECT_HEADERS};${COS_VERSION_HEADER}"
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
    DESTINATION "SKSE/Plugins/CosAdaptivePantyhose/profiles"
)

