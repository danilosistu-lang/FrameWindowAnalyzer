cmake_minimum_required(VERSION 3.25)

project(FrameWindowAnalyzer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ------------------------------------------------------------------------------
# Global compile settings
# ------------------------------------------------------------------------------
add_library(fwa_warnings INTERFACE)
target_compile_features(fwa_warnings INTERFACE cxx_std_20)

if(MSVC)
    target_compile_options(fwa_warnings INTERFACE /W4 /utf-8 /permissive-)
else()
    target_compile_options(fwa_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Strict floating point determinism, applied to sim + mod (GD 2.2081 parity:
# IEEE-754, no FMA contraction, no fast math, no reassociation).
add_library(fwa_strict_fp INTERFACE)
if(MSVC)
    target_compile_options(fwa_strict_fp INTERFACE /fp:precise /arch:SSE2)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(fwa_strict_fp INTERFACE
        -ffp-contract=off -fno-fast-math -fno-associative-math -fno-reciprocal-math)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(fwa_strict_fp INTERFACE
        -ffp-contract=off -fno-fast-math -fno-associative-math -fno-reciprocal-math)
endif()

# ------------------------------------------------------------------------------
# fwa_sim : deterministic physics / analysis static library (no Geode, no UI)
# ------------------------------------------------------------------------------
file(GLOB FWA_SIM_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/sim/*.cpp")

add_library(fwa_sim STATIC ${FWA_SIM_SOURCES})
target_include_directories(fwa_sim PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(fwa_sim PUBLIC fwa_warnings fwa_strict_fp)
if(NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(fwa_sim PUBLIC Threads::Threads)
endif()

# ------------------------------------------------------------------------------
# fwa_vulkan : runtime-loaded compute backend (zero link dep on Vulkan SDK)
# ------------------------------------------------------------------------------
file(GLOB FWA_VULKAN_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/vulkan/*.cpp")

add_library(fwa_vulkan STATIC ${FWA_VULKAN_SOURCES})
target_include_directories(fwa_vulkan PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(fwa_vulkan PUBLIC fwa_sim fwa_warnings fwa_strict_fp)
if(WIN32)
    # The loader is LoadLibraryA("vulkan-1.dll") at runtime. Never link vulkan-1.lib.
else()
    find_package(Threads REQUIRED)
    target_link_libraries(fwa_vulkan PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()

# Optional: recompile shaders -> compiled_shaders.hpp when a Glslang tool exists.
find_program(FWA_GLSLANG_VALIDATOR NAMES glslangValidator glslang)
find_program(FWA_GLSLC NAMES glslc)
set(FWA_SHADER_TOOL "")
if(FWA_GLSLANG_VALIDATOR)
    set(FWA_SHADER_TOOL "${FWA_GLSLANG_VALIDATOR}")
elseif(FWA_GLSLC)
    set(FWA_SHADER_TOOL "${FWA_GLSLC}")
endif()
if(FWA_SHADER_TOOL)
    add_custom_target(fwa_compile_shaders
        COMMAND ${CMAKE_COMMAND}
            -DTOOL=${FWA_SHADER_TOOL}
            -DSHADER_DIR=${CMAKE_CURRENT_SOURCE_DIR}/vulkan/shaders
            -DOUT=${CMAKE_CURRENT_SOURCE_DIR}/vulkan/shaders/compiled_shaders.hpp
            -P ${CMAKE_CURRENT_SOURCE_DIR}/vulkan/shaders/compile_shaders.cmake
        COMMENT "Regenerating vulkan/shaders/compiled_shaders.hpp")
endif()

# ------------------------------------------------------------------------------
# fwacli : standalone tool (count / solve / convert / verify / bench)
# ------------------------------------------------------------------------------
# video_renderer is deliberately Geode-free so fwacli can exercise the exact
# frame compositor the mod's render page uses.
add_library(fwa_video STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/video_renderer.cpp")
target_include_directories(fwa_video PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(fwa_video PUBLIC fwa_sim fwa_warnings fwa_strict_fp)

add_executable(fwacli "${CMAKE_CURRENT_SOURCE_DIR}/tools/fwacli.cpp")
target_include_directories(fwacli PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(fwacli PRIVATE fwa_sim fwa_vulkan fwa_video)

# ------------------------------------------------------------------------------
# FrameWindowAnalyzer : the Geode mod (built only when a Geode SDK is present)
# ------------------------------------------------------------------------------
# Resolve the SDK path from -DGEODE_SDK first, then the environment variable.
if(NOT GEODE_SDK AND DEFINED ENV{GEODE_SDK})
    set(GEODE_SDK "$ENV{GEODE_SDK}")
endif()
# Tolerate a path with stray surrounding quotes or trailing separators - hand
# edited CMakeCache entries and Explorer's "Copy as path" both produce them.
if(GEODE_SDK MATCHES "^\".*\"$")
    string(LENGTH "${GEODE_SDK}" FWA_SDK_LEN)
    math(EXPR FWA_SDK_LEN "${FWA_SDK_LEN} - 2")
    string(SUBSTRING "${GEODE_SDK}" 1 ${FWA_SDK_LEN} GEODE_SDK)
endif()
string(REGEX REPLACE "[\\/]+$" "" GEODE_SDK "${GEODE_SDK}")

if(GEODE_SDK)
    # The SDK is a CMake project, not an includable script: there has never been
    # a cmake/Geode.cmake (not in 2.x, 3.x, 4.x or 5.x). `setup_geode_mod()` is
    # defined in cmake/GeodeFile.cmake, which only runs once the SDK has been
    # added as a subdirectory - so `include()` can never work here.
    if(NOT EXISTS "${GEODE_SDK}/CMakeLists.txt")
        message(FATAL_ERROR
            "GEODE_SDK is set to '${GEODE_SDK}' but that folder has no CMakeLists.txt. "
            "Point it at the folder that 'geode sdk install' created "
            "(the one containing CMakeLists.txt, cmake/, loader/ and bin/). "
            "Remove the variable entirely to build fwacli only.")
    endif()

    # The SDK's setup_geode_mod() reads mod.json and hard-errors on a mismatch,
    # so report it up front with an actionable message instead.
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/mod.json")
        file(READ "${CMAKE_CURRENT_SOURCE_DIR}/mod.json" FWA_MOD_JSON)
        string(JSON FWA_MOD_GEODE_VERSION GET "${FWA_MOD_JSON}" "geode")
        string(REGEX MATCH "^[0-9]+\\.[0-9]+" FWA_MOD_GEODE_SHORT "${FWA_MOD_GEODE_VERSION}")
    endif()

    message(STATUS "Geode SDK : ${GEODE_SDK} (mod targets Geode ${FWA_MOD_GEODE_VERSION})")
    add_subdirectory("${GEODE_SDK}" "${CMAKE_CURRENT_BINARY_DIR}/geode" EXCLUDE_FROM_ALL)

    if(NOT COMMAND setup_geode_mod)
        message(FATAL_ERROR
            "The Geode SDK at '${GEODE_SDK}' did not provide setup_geode_mod(). "
            "This usually means the SDK folder is incomplete - run "
            "'geode sdk update' then 'geode sdk install-binaries' and try again.")
    endif()

    file(GLOB FWA_MOD_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.cpp")
    # video_renderer.cpp is Geode-free and already lives in the fwa_video static
    # library, which the mod links. Keeping it in the glob as well would define
    # every fwa::vid:: symbol twice inside the DLL (LNK2005 on MSVC), so drop it
    # from the mod's own source list; the symbols still arrive via fwa_video.
    list(FILTER FWA_MOD_SOURCES EXCLUDE REGEX ".*/src/video_renderer\.cpp$")
    add_library(FrameWindowAnalyzer SHARED ${FWA_MOD_SOURCES})
    # src/ must be on the include path: the mod's own headers are included as
    # "ui/menu.hpp", "engine.hpp" etc. (relative to src/), not "src/ui/menu.hpp".
    target_include_directories(FrameWindowAnalyzer PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src")
    # MSVC's deprecation nag about fopen/popen; the portable wrappers are fine.
    if(MSVC)
        target_compile_definitions(FrameWindowAnalyzer PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    # Geode insists on hidden visibility for its bindings.
    set_target_properties(FrameWindowAnalyzer PROPERTIES CXX_VISIBILITY_PRESET hidden)
    # NOTE: plain (keyword-less) target_link_libraries is required here.
    # setup_geode_mod() itself links geode-sdk with the plain signature, and
    # CMake forbids mixing that with PRIVATE/PUBLIC/INTERFACE on one target.
    target_link_libraries(FrameWindowAnalyzer
        fwa_sim fwa_vulkan fwa_video fwa_warnings fwa_strict_fp)
    # DONT_INSTALL: never copy the .geode into the user's GD mods folder from a
    # plain build; `geode package` / build.bat handles distribution instead.
    setup_geode_mod(${PROJECT_NAME} DONT_INSTALL)
endif()

install(TARGETS fwacli RUNTIME DESTINATION bin)
