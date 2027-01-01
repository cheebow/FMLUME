cmake_minimum_required(VERSION 3.25)

# Target platform (docs/DECISIONS.md D-049, same policy as POLYBRISK). Must be set before project().
# Development builds are arm64 only (fast). Distribution builds are Universal (arm64 + x86_64):
# scripts/package.sh passes -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64".
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target architectures")
endif()

project(FMLUME VERSION 0.2.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_XCODE_GENERATE_SCHEME OFF)

if(MSVC)
    # The sources are UTF-8 without a BOM: without this MSVC reads them in the system's code page (932 on a Japanese
    # Windows). Also for JUCE and CheebowAudioKit-Shared, which are added below.
    add_compile_options(/utf-8)
endif()

option(FMLUME_BUILD_PLUGIN "Build the AU/VST3 plug-in (requires external/JUCE)" ON)
option(FMLUME_BUILD_TESTS  "Build unit tests and tools" ON)
option(FMLUME_COPY_PLUGIN  "Development builds only: copy the plug-ins to ~/Library/Audio/Plug-Ins after the build (the default is OFF)" OFF)
# Development builds are a separate plug-in ("FMLUME Dev") with their own identifiers, so they sit
# next to an installed release in the DAW and can never be mistaken for it or overwrite it.
# Projects saved with the Dev plug-in do not open with the release one (different ids): the Dev
# build is for testing. Release builds: -DFMLUME_DEV_BUILD=OFF. See docs/DECISIONS.md D-047.
option(FMLUME_DEV_BUILD "Build the development plug-in 'FMLUME Dev' (separate ids) instead of the release 'FMLUME'" ON)
option(FMLUME_BUILD_UI_SNAPSHOT "Build the off-screen editor snapshot tool (development only)" OFF)

# A build must never change the installed plug-ins by accident (CLAUDE.md "ビルドと検証", LEGACY-014): the checks of
# the auto-copy option (exactly ON / OFF, several -D options in one string, the release identity, distribution
# builds, CI) are those of the series, in CheebowAudioKit-Shared (cheebow_product_check_copy, below). They stop the
# configuration before anything is generated. The checks of CMakeCache.txt described in CLAUDE.md are still required.

# ---------------------------------------------------------------- CheebowAudioKit SDK (Core and common UI)
# Safe file writing and the folder lock come from CheebowAudioKit's Core (no JUCE). The series UI (theme, look
# and feel, knobs and sliders, header, wheels, focus, menus and dialogs) comes from the Kit's common UI,
# CheebowAudioKit::juce_ui (stage 6E-2, docs/DECISIONS.md), built with FMLUME's own JUCE (external/JUCE): the Kit
# checks that it is the pinned JUCE and does not fetch another one. The frame of the relay for what the plug-in
# tells the host is CheebowAudioKit::juce_host (stage 6G-3, D-075; the policy stays in Source/Plugin/HostNotifier.h).
# CheebowAudioKit is developed in a private repository; what products build
# from is published as the CheebowAudioKit SDK, generated from it (one SDK commit = one export of one Kit
# commit, recorded in the SDK's SDK-MANIFEST.json). FMLUME pins a full commit of the SDK.
#   FMLUME_KIT_SDK_COMMIT    the SDK commit (a commit of the SDK repository)
#   FMLUME_KIT_SOURCE_COMMIT the CheebowAudioKit commit it was exported from (a different repository and SHA)
# The repository URL can be changed (e.g. a local copy of the SDK repository before it is published): the
# pinned commit SHA alone decides the content.
#
# Development: -DFETCHCONTENT_SOURCE_DIR_CHEEBOWAUDIOKIT=<local CheebowAudioKit> uses a local checkout of the
# development repository, so that the Kit and FMLUME can be changed together without exporting an SDK. The
# configuration says whether it still corresponds to FMLUME_KIT_SOURCE_COMMIT (a warning if not).
# Distribution (-DFMLUME_DISTRIBUTION_BUILD=ON, scripts/package.sh): no local override (also not one left in
# the cache), no disconnected FetchContent, the release identity and no auto-copy; after fetching, the
# source must be the pinned SDK commit with nothing changed, added or missing (SDK-MANIFEST.json).
# 0.18.0: the file layer for Windows (SafeFile, FolderLock; since 0.17.0), and an About and update check that know Windows (D-097).
set(FMLUME_KIT_SDK_VERSION "0.18.0")
set(FMLUME_KIT_SDK_COMMIT "4addbaed33e6206f3584ee6d977cac66530a5f57")
set(FMLUME_KIT_SOURCE_COMMIT "1a3c16af4ba7d5b632411fc843ff1104c89ba0c4")
# The public repository was renamed from CheebowAudioKit-SDK to CheebowAudioKit-Shared (2026-12-07); the old URL
# redirects, history, tags and commit SHAs are the same. The name inside SDK-MANIFEST.json ("CheebowAudioKit-SDK",
# checked below) identifies the manifest and was not renamed.
set(FMLUME_KIT_SDK_REPOSITORY "https://github.com/cheebow/CheebowAudioKit-Shared.git" CACHE STRING
    "Git URL of the CheebowAudioKit SDK (the pinned commit decides the content)")
option(FMLUME_DISTRIBUTION_BUILD "Distribution build (scripts/package.sh): release identity, no auto-copy, the pinned SDK only" OFF)

# Before the shared library is fetched (so these cannot come from it): a distribution build does not use a local
# CheebowAudioKit (also not one left in the cache) and does not skip the fetch of the pinned commit.
set(_fmlume_kit_override "")
if(DEFINED FETCHCONTENT_SOURCE_DIR_CHEEBOWAUDIOKIT AND NOT "${FETCHCONTENT_SOURCE_DIR_CHEEBOWAUDIOKIT}" STREQUAL "")
    set(_fmlume_kit_override "${FETCHCONTENT_SOURCE_DIR_CHEEBOWAUDIOKIT}")
endif()
if(FMLUME_DISTRIBUTION_BUILD)
    if(NOT _fmlume_kit_override STREQUAL "")
        message(FATAL_ERROR "A distribution build does not accept the local CheebowAudioKit FETCHCONTENT_SOURCE_DIR_CHEEBOWAUDIOKIT="
                            "\"${_fmlume_kit_override}\" (possibly left in the CMake cache): it builds from the pinned SDK only. "
                            "Use a new build folder without it.")
    endif()
    foreach(_fmlume_disconnected FETCHCONTENT_FULLY_DISCONNECTED FETCHCONTENT_UPDATES_DISCONNECTED FETCHCONTENT_UPDATES_DISCONNECTED_CHEEBOWAUDIOKIT)
        if(${_fmlume_disconnected})
            message(FATAL_ERROR "A distribution build does not accept ${_fmlume_disconnected}=ON: the SDK must be fetched at the pinned commit")
        endif()
    endforeach()
endif()

# ---------------------------------------------------------------------------
# CheebowAudioKit-Shared: fetch, the build checks it brings (cmake/CheebowProductBuild.cmake), and the dependencies
# ---------------------------------------------------------------------------
# The shared library is fetched here and added further down, after JUCE (SOURCE_SUBDIR names a folder without a
# CMakeLists.txt, so FetchContent_MakeAvailable fetches and does not add it): its checks run before anything else
# is fetched or configured. The checks are the same for every product of the series:
#   - the auto-copy of built plug-ins is OFF unless an explicit development build asks for it (never a
#     distribution build, CI, or a build with -DCHEEBOW_FORBID_PLUGIN_COPY=ON); values that are not exactly
#     ON / OFF, several -D options in one string and contradicting settings stop the configuration
#   - the fetched library is the pinned export (SDK-MANIFEST.json), or it says what it is instead
#   - the dependencies are the pinned ones
include(FetchContent)
FetchContent_Declare(CheebowAudioKit GIT_REPOSITORY "${FMLUME_KIT_SDK_REPOSITORY}" GIT_TAG "${FMLUME_KIT_SDK_COMMIT}" SOURCE_SUBDIR cmake)
FetchContent_MakeAvailable(CheebowAudioKit)
if(FMLUME_DISTRIBUTION_BUILD)
    # Before any code of the fetched tree runs: it is the pinned commit, with nothing changed or added.
    find_package(Git REQUIRED)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${cheebowaudiokit_SOURCE_DIR}" rev-parse HEAD
                    OUTPUT_VARIABLE _fmlume_kit_head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${cheebowaudiokit_SOURCE_DIR}" status --porcelain --untracked-files=all
                    OUTPUT_VARIABLE _fmlume_kit_status OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT _fmlume_kit_head STREQUAL FMLUME_KIT_SDK_COMMIT OR NOT _fmlume_kit_status STREQUAL "")
        message(FATAL_ERROR "The CheebowAudioKit SDK in ${cheebowaudiokit_SOURCE_DIR} is not the pinned commit ${FMLUME_KIT_SDK_COMMIT}: "
                            "it is at \"${_fmlume_kit_head}\", changed or added files: \"${_fmlume_kit_status}\"")
    endif()
endif()
if(NOT EXISTS "${cheebowaudiokit_SOURCE_DIR}/cmake/CheebowProductBuild.cmake")
    message(FATAL_ERROR "FMLUME needs CheebowAudioKit-Shared 0.13.0 or later (cmake/CheebowProductBuild.cmake), "
                        "which ${cheebowaudiokit_SOURCE_DIR} does not have")
endif()
include("${cheebowaudiokit_SOURCE_DIR}/cmake/CheebowProductBuild.cmake")
cheebow_product_check_copy(PREFIX FMLUME COPY_VARIABLE FMLUME_COPY_PLUGIN DEV_VARIABLE FMLUME_DEV_BUILD DISTRIBUTION_VARIABLE FMLUME_DISTRIBUTION_BUILD)
# SOURCE_PATHS: the folders read with file(GLOB) below. A distribution build stops when one has a file that Git ignores
# (and when the work tree has changed or untracked files): it is made of the files of one commit.
cheebow_product_verify_shared(PREFIX FMLUME DISTRIBUTION_VARIABLE FMLUME_DISTRIBUTION_BUILD SOURCE_PATHS Source Resources tests)

# JUCE is a submodule (external/JUCE) at JUCE 9.0.6, the same commit as CheebowAudioKit and the other plug-ins of the
# series. The checkout must be that commit, unchanged (after updating the submodule, update these two values too).
set(FMLUME_JUCE_VERSION "9.0.6")
set(FMLUME_JUCE_COMMIT "654bdbc7a9db0dae90849b44abe91f339e9f0768")
# The content hash of that commit (modules, extras/Build, CMakeLists.txt; the same value as in the shared library's
# cmake/CheebowJuce.cmake). Compared in a distribution build, in a verification build
# (-DCHEEBOW_VERIFY_DEPENDENCY_CONTENT=ON) and when external/JUCE is not a Git checkout (an export of a commit).
set(FMLUME_JUCE_TREE_SHA256 "2a6559e25b08315e07b6740c33613bc31edd4c864f2c5b05fa5113c5803b299b")
if(FMLUME_BUILD_PLUGIN)
    cheebow_product_verify_dependency(NAME JUCE SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE"
                                      VERSION "${FMLUME_JUCE_VERSION}" COMMIT "${FMLUME_JUCE_COMMIT}"
                                      TREE_SHA256 "${FMLUME_JUCE_TREE_SHA256}" TREE_PATHS modules extras/Build LOCAL)
    add_subdirectory(external/JUCE EXCLUDE_FROM_ALL)
endif()
# The common UI needs JUCE: only with the plug-in. Core-only builds (FMLUME_BUILD_PLUGIN=OFF) use only the Kit's Core.
# The shared library itself: Core, and the parts built with this product's JUCE (added above).
set(CHEEBOW_KIT_WITH_JUCE ${FMLUME_BUILD_PLUGIN} CACHE BOOL "FMLUME uses the Kit's Core, and its common UI with the plug-in" FORCE)
# Built inside this build folder (never in a folder shared with another build folder).
add_subdirectory("${cheebowaudiokit_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/_deps/cheebowaudiokit-build" EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------- FMLUMECore
# Host-independent DSP / model / preset library. No JUCE dependency.
file(GLOB_RECURSE FMLUME_CORE_SOURCES CONFIGURE_DEPENDS
    Source/Core/*.cpp Source/Core/*.h
    Source/DSP/*.cpp Source/DSP/*.h
    Source/Exploration/*.cpp Source/Exploration/*.h
    Source/Presets/*.cpp Source/Presets/*.h)
add_library(FMLUMECore STATIC ${FMLUME_CORE_SOURCES})
if(MSVC)
    # __VA_OPT__ (C++20) needs MSVC's conforming preprocessor
    set_source_files_properties(Source/Core/Templates.cpp PROPERTIES COMPILE_OPTIONS /Zc:preprocessor)
endif()
target_include_directories(FMLUMECore PUBLIC Source)
target_compile_definitions(FMLUMECore PUBLIC FMLUME_VERSION_STRING="${PROJECT_VERSION}")
# MSVC does not take the options of GCC / Clang (its Release build is /O2; nothing that changes floating point is set)
if(MSVC)
    target_compile_options(FMLUMECore PRIVATE /W4 /wd4100)
else()
    target_compile_options(FMLUMECore PRIVATE -Wall -Wextra -Wno-unused-parameter)
    if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
        target_compile_options(FMLUMECore PRIVATE $<$<NOT:$<CONFIG:Debug>>:-O3>)
    endif()
endif()
target_link_libraries(FMLUMECore PUBLIC CheebowAudioKit::core)
if(WIN32)
    target_link_libraries(FMLUMECore PUBLIC shell32 ole32 uuid) # where %APPDATA% is (Presets/PresetManager.cpp)
endif()

# The same library with the file-writing test hooks (Presets/SafeFileFaults.h, and the Kit's SafeFile
# compiled with CHEEBOW_AUDIO_FILE_FAULTS=1). Only the test programs link it; the plug-in, fmlume-qa and
# the tools link FMLUMECore, which has no hooks (CTest fmlume_no_file_faults).
# It does not link CheebowAudioKit::core (whose SafeFile has no hooks), so the Kit's strict number parsing, which
# Source/Core/NumberText.cpp calls (Kit stage 6F-4, D-072), is compiled into it as well.
if(FMLUME_BUILD_TESTS)
    add_library(FMLUMECoreFaults STATIC EXCLUDE_FROM_ALL ${FMLUME_CORE_SOURCES} ${CHEEBOW_CORE_SAFEFILE_SOURCES}
        "${cheebowaudiokit_SOURCE_DIR}/core/src/StrictNumberText.cpp")
    target_include_directories(FMLUMECoreFaults PUBLIC Source
        "${cheebowaudiokit_SOURCE_DIR}/core/include" "${cheebowaudiokit_SOURCE_DIR}/testing/core/include")
    target_compile_definitions(FMLUMECoreFaults PUBLIC FMLUME_VERSION_STRING="${PROJECT_VERSION}" FMLUME_FILE_FAULTS=1 CHEEBOW_AUDIO_FILE_FAULTS=1)
    if(MSVC)
        target_compile_options(FMLUMECoreFaults PRIVATE /W4 /wd4100)
    else()
        target_compile_options(FMLUMECoreFaults PRIVATE -Wall -Wextra -Wno-unused-parameter)
        if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
            target_compile_options(FMLUMECoreFaults PRIVATE $<$<NOT:$<CONFIG:Debug>>:-O3>)
        endif()
    endif()
    if(WIN32)
        target_link_libraries(FMLUMECoreFaults PUBLIC shell32 ole32 uuid)
    endif()
endif()

if(FMLUME_BUILD_TESTS)
    enable_testing()
    # What the tests need from the operating system (locks, permissions, links, the message loop): one file per system
    # (tests/TestOs.h). On Windows the heap watch is CheebowAudioKit's (macOS: malloc_logger, tests/TestFramework.h).
    if(WIN32)
        set(FMLUME_TEST_OS_SOURCES "${CMAKE_SOURCE_DIR}/tests/TestOsWindows.cpp" "${cheebowaudiokit_SOURCE_DIR}/testing/core/src/AllocationWatch.cpp")
    else()
        set(FMLUME_TEST_OS_SOURCES "${CMAKE_SOURCE_DIR}/tests/TestOsPosix.cpp")
    endif()
endif()

# ---------------------------------------------------------------- Plug-in
if(FMLUME_BUILD_PLUGIN)
    file(GLOB FMLUME_FACTORY_PRESETS CONFIGURE_DEPENDS Resources/Presets/*.fmlume)
    if(FMLUME_FACTORY_PRESETS)
        juce_add_binary_data(FMLUMEFactoryData
            HEADER_NAME FactoryData.h NAMESPACE FactoryData
            SOURCES ${FMLUME_FACTORY_PRESETS})
    endif()

    if(FMLUME_DEV_BUILD)
        set(FMLUME_PRODUCT_NAME "FMLUME Dev")
        set(FMLUME_PLUGIN_CODE Fmld)
        set(FMLUME_BUNDLE_ID info.cheebow.fmlume.dev)
    else()
        set(FMLUME_PRODUCT_NAME "FMLUME")
        set(FMLUME_PLUGIN_CODE Fmlu)
        set(FMLUME_BUNDLE_ID info.cheebow.fmlume)
    endif()
    message(STATUS "FMLUME plug-in: ${FMLUME_PRODUCT_NAME} (code ${FMLUME_PLUGIN_CODE}, ${FMLUME_BUNDLE_ID})")

    juce_add_plugin(FMLUME
        # Company, manufacturer code and bundle-id prefix are shared with POLYBRISK (same maker).
        COMPANY_NAME "CHEEBOW"
        BUNDLE_ID ${FMLUME_BUNDLE_ID}
        PLUGIN_MANUFACTURER_CODE Chbw
        PLUGIN_CODE ${FMLUME_PLUGIN_CODE}
        FORMATS AU VST3 Standalone
        PRODUCT_NAME "${FMLUME_PRODUCT_NAME}"
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        AU_MAIN_TYPE kAudioUnitType_MusicDevice
        VST3_CATEGORIES Instrument Synth
        NEEDS_WEB_BROWSER FALSE
        NEEDS_CURL FALSE
        ICON_BIG "${CMAKE_SOURCE_DIR}/assets/branding/icon-1024.png"
        COPY_PLUGIN_AFTER_BUILD ${FMLUME_COPY_PLUGIN})
    # What JUCE will do agrees with FMLUME_COPY_PLUGIN (also for each format target)
    cheebow_product_verify_copy_targets(FMLUME COPY_VARIABLE FMLUME_COPY_PLUGIN)

    # The About panel's version, build kind (Release / Trial / Dev) and commit (CheebowBuildInfo.h). The version is
    # project(VERSION); the kind is -DCHEEBOW_BUILD_KIND (empty: Release for a distribution build, Dev otherwise;
    # Release only for a distribution build). Every target that compiles the editor links this.
    add_library(fmlume_build_info INTERFACE)
    cheebow_product_build_info(TARGET fmlume_build_info DISTRIBUTION_VARIABLE FMLUME_DISTRIBUTION_BUILD)

    file(GLOB_RECURSE FMLUME_PLUGIN_SOURCES CONFIGURE_DEPENDS
        Source/Plugin/*.cpp Source/Plugin/*.h Source/UI/*.cpp Source/UI/*.h)
    target_sources(FMLUME PRIVATE ${FMLUME_PLUGIN_SOURCES})
    if(FMLUME_DEV_BUILD)
        target_compile_definitions(FMLUME PRIVATE FMLUME_DEV_BUILD=1)
    endif()
    target_compile_definitions(FMLUME PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_MODAL_LOOPS_PERMITTED=0)
    # Linked into the plug-in as static libraries: their symbols are not exported from it (the plug-in exports only the
    # entry points of its formats), so that two plug-ins in one host cannot share, or clash over, a copy (review S-1).
    cheebow_hide_symbols(FMLUMECore)
    target_link_libraries(FMLUME
        PRIVATE FMLUMECore CheebowAudioKit::juce_ui fmlume_build_info CheebowAudioKit::juce_parameters CheebowAudioKit::juce_host juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
    if(TARGET FMLUMEFactoryData)
        cheebow_hide_symbols(FMLUMEFactoryData)
        target_link_libraries(FMLUME PRIVATE FMLUMEFactoryData)
        target_compile_definitions(FMLUME PRIVATE FMLUME_HAS_FACTORY_DATA=1)
    endif()

    if(FMLUME_BUILD_UI_SNAPSHOT)
        juce_add_gui_app(fmlume-uisnap PRODUCT_NAME "fmlume-uisnap")
        target_sources(fmlume-uisnap PRIVATE tools/UiSnapshot/main.cpp ${FMLUME_PLUGIN_SOURCES})
        target_compile_definitions(fmlume-uisnap PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
            FMLUME_HAS_FACTORY_DATA=1)
        target_link_libraries(fmlume-uisnap PRIVATE FMLUMECore FMLUMEFactoryData CheebowAudioKit::juce_ui fmlume_build_info CheebowAudioKit::juce_parameters CheebowAudioKit::juce_host juce::juce_audio_utils
            PUBLIC juce::juce_recommended_config_flags)
    endif()

    if(FMLUME_BUILD_TESTS)
        # Development tools that need the processor (JUCE): the record tool used to compare two builds
        # (tools/QaDump) and the plug-in level regression tests (tests/Plugin, docs/TEST_PLAN.md).
        juce_add_console_app(fmlume-qa PRODUCT_NAME "fmlume-qa")
        target_sources(fmlume-qa PRIVATE tools/QaDump/main.cpp ${FMLUME_PLUGIN_SOURCES})
        juce_add_console_app(FMLUMEPluginTests PRODUCT_NAME "FMLUMEPluginTests")
        file(GLOB FMLUME_PLUGIN_TEST_SOURCES CONFIGURE_DEPENDS tests/Plugin/*.cpp tests/Plugin/*.h)
        target_sources(FMLUMEPluginTests PRIVATE ${FMLUME_PLUGIN_TEST_SOURCES} ${FMLUME_TEST_OS_SOURCES} ${FMLUME_PLUGIN_SOURCES})
        target_include_directories(FMLUMEPluginTests PRIVATE tests)
        foreach(tool fmlume-qa FMLUMEPluginTests)
            target_compile_definitions(${tool} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0
                FMLUME_HAS_FACTORY_DATA=1 FMLUME_DEV_BUILD=1 FMLUME_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
                FMLUME_TEST_VERSION="${PROJECT_VERSION}")
        endforeach()
        target_link_libraries(fmlume-qa PRIVATE FMLUMECore FMLUMEFactoryData CheebowAudioKit::juce_ui fmlume_build_info CheebowAudioKit::juce_parameters CheebowAudioKit::juce_host juce::juce_audio_utils
            PUBLIC juce::juce_recommended_config_flags)
        target_link_libraries(FMLUMEPluginTests PRIVATE FMLUMECoreFaults FMLUMEFactoryData CheebowAudioKit::juce_ui fmlume_build_info CheebowAudioKit::juce_parameters CheebowAudioKit::juce_host juce::juce_audio_utils
            PUBLIC juce::juce_recommended_config_flags)
        if(MSVC)
            # The main thread has a stack of 1 MB on Windows (8 MB on macOS), and MSVC gives every variable of a function
            # a place of its own. The test programs only: nothing changes for the plug-in.
            target_link_options(FMLUMEPluginTests PRIVATE /STACK:8388608)
            target_link_options(fmlume-qa PRIVATE /STACK:8388608)
        endif()
        add_test(NAME fmlume_plugin COMMAND FMLUMEPluginTests)
        # The plug-in and fmlume-qa have no file-writing test hooks (Presets/SafeFileFaults.h); the test program does.
        if(WIN32)
            # No AU here, and no shell: the same check as a CMake script. The format that is built and verified is VST3 (D-097).
            add_test(NAME fmlume_no_file_faults COMMAND "${CMAKE_COMMAND}" "-DFAULTY=$<TARGET_FILE:FMLUMEPluginTests>"
                "-DBINARIES=$<TARGET_FILE:FMLUME_VST3>|$<TARGET_FILE:fmlume-qa>" -P "${CMAKE_SOURCE_DIR}/tests/no_file_faults.cmake")
        else()
            add_test(NAME fmlume_no_file_faults COMMAND "${CMAKE_SOURCE_DIR}/tests/no_file_faults.sh"
                $<TARGET_FILE:FMLUMEPluginTests> $<TARGET_FILE:FMLUME_VST3> $<TARGET_FILE:FMLUME_AU> $<TARGET_FILE:FMLUME_Standalone>
                $<TARGET_FILE:fmlume-qa>)
        endif()
    endif()
endif()

# ---------------------------------------------------------------- Tests / tools
if(FMLUME_BUILD_TESTS)
    add_subdirectory(tools)
    add_subdirectory(tests)
endif()
