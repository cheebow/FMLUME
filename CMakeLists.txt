cmake_minimum_required(VERSION 3.25)

# Target platform (docs/DECISIONS.md D-049, same policy as POLYBRISK). Must be set before project().
# Development builds are arm64 only (fast). Distribution builds are Universal (arm64 + x86_64):
# scripts/package.sh passes -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64".
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target architectures")
endif()

project(FMLUME VERSION 0.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_XCODE_GENERATE_SCHEME OFF)

option(FMLUME_BUILD_PLUGIN "Build the AU/VST3 plug-in (requires external/JUCE)" ON)
option(FMLUME_BUILD_TESTS  "Build unit tests and tools" ON)
option(FMLUME_COPY_PLUGIN  "Copy plug-ins to ~/Library/Audio/Plug-Ins after build" ON)
# Development builds are a separate plug-in ("FMLUME Dev") with their own identifiers, so they sit
# next to an installed release in the DAW and can never be mistaken for it or overwrite it.
# Projects saved with the Dev plug-in do not open with the release one (different ids): the Dev
# build is for testing. Release builds: -DFMLUME_DEV_BUILD=OFF. See docs/DECISIONS.md D-047.
option(FMLUME_DEV_BUILD "Build the development plug-in 'FMLUME Dev' (separate ids) instead of the release 'FMLUME'" ON)
option(FMLUME_BUILD_UI_SNAPSHOT "Build the off-screen editor snapshot tool (development only)" OFF)

# ---------------------------------------------------------------- configure-time guards
# A build must never change the installed plug-ins by accident (CLAUDE.md "ビルドと検証", LEGACY-014).
# These three checks stop the configuration before anything is generated. They are the last line of
# defence: the checks of CMakeCache.txt described in CLAUDE.md are still required before a build.
#
# 1. The auto-copy switch must be exactly ON or OFF. When a shell passes several -D options as one
#    string, the value becomes e.g. "OFF -DCMAKE_BUILD_TYPE=Release", which CMake treats as "true":
#    the plug-ins would be copied to ~/Library/Audio/Plug-Ins although OFF was meant.
if(NOT "${FMLUME_COPY_PLUGIN}" MATCHES "^(ON|OFF)$")
    message(FATAL_ERROR "FMLUME_COPY_PLUGIN must be exactly ON or OFF, but is \"${FMLUME_COPY_PLUGIN}\". "
                        "Pass each -D option as a separate argument (see CLAUDE.md).")
endif()
# 2. Several -D options in one string: the first option's value swallows the rest (e.g. CMAKE_BUILD_TYPE
#    is "Release -DFMLUME_COPY_PLUGIN=OFF"). If FMLUME_COPY_PLUGIN is not the first one, check 1 passes
#    and the auto-copy silently stays at its default (ON). So: no cache variable may contain
#    "<space>-D<name>=" (also with a space after -D, which cmake accepts: "-D name=value").
get_cmake_property(FMLUME_CACHE_VARIABLES CACHE_VARIABLES)
foreach(FMLUME_CACHE_VARIABLE IN LISTS FMLUME_CACHE_VARIABLES)
    if("${FMLUME_CACHE_VARIABLE} ${${FMLUME_CACHE_VARIABLE}}" MATCHES "[ \t]-D[ \t]*[A-Za-z_][A-Za-z0-9_]*(:[A-Za-z]+)?=")
        message(FATAL_ERROR "Several -D options were passed as one string: \"${FMLUME_CACHE_VARIABLE}\" is "
                            "\"${${FMLUME_CACHE_VARIABLE}}\". Pass each -D option as a separate argument (see CLAUDE.md). "
                            "Nothing was configured; delete this build folder before trying again.")
    endif()
endforeach()
# 3. The release identity is installed by the installer only (D-047): never auto-copied.
if(FMLUME_BUILD_PLUGIN AND FMLUME_COPY_PLUGIN AND NOT FMLUME_DEV_BUILD)
    message(FATAL_ERROR "FMLUME_COPY_PLUGIN=ON cannot be combined with FMLUME_DEV_BUILD=OFF: "
                        "the release identity is installed only by the installer. Add -DFMLUME_COPY_PLUGIN=OFF.")
endif()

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
set(FMLUME_KIT_SDK_VERSION "0.12.0")
set(FMLUME_KIT_SDK_COMMIT "a079e6b310297a272a0cf00aefabd6bd023bca98")
set(FMLUME_KIT_SOURCE_COMMIT "91c50cf1108eb14ae0668a98922f4a748d27cab7")
# The public repository was renamed from CheebowAudioKit-SDK to CheebowAudioKit-Shared (2026-12-07); the old URL
# redirects, history, tags and commit SHAs are the same. The name inside SDK-MANIFEST.json ("CheebowAudioKit-SDK",
# checked below) identifies the manifest and was not renamed.
set(FMLUME_KIT_SDK_REPOSITORY "https://github.com/cheebow/CheebowAudioKit-Shared.git" CACHE STRING
    "Git URL of the CheebowAudioKit SDK (the pinned commit decides the content)")
option(FMLUME_DISTRIBUTION_BUILD "Distribution build (scripts/package.sh): release identity, no auto-copy, the pinned SDK only" OFF)

set(_fmlume_kit_override "")
if(DEFINED FETCHCONTENT_SOURCE_DIR_CHEEBOWAUDIOKIT AND NOT "${FETCHCONTENT_SOURCE_DIR_CHEEBOWAUDIOKIT}" STREQUAL "")
    set(_fmlume_kit_override "${FETCHCONTENT_SOURCE_DIR_CHEEBOWAUDIOKIT}")
endif()
if(FMLUME_DISTRIBUTION_BUILD)
    if(FMLUME_DEV_BUILD)
        message(FATAL_ERROR "FMLUME_DISTRIBUTION_BUILD=ON needs FMLUME_DEV_BUILD=OFF (the release identity)")
    endif()
    if(NOT FMLUME_COPY_PLUGIN STREQUAL "OFF")
        message(FATAL_ERROR "FMLUME_DISTRIBUTION_BUILD=ON needs FMLUME_COPY_PLUGIN=OFF")
    endif()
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

# JUCE first: the Kit's common UI uses FMLUME's JUCE (external/JUCE, a submodule at JUCE 9.0.6) and verifies it.
if(FMLUME_BUILD_PLUGIN)
    add_subdirectory(external/JUCE EXCLUDE_FROM_ALL)
endif()
# The common UI needs JUCE: only with the plug-in. Core-only builds (FMLUME_BUILD_PLUGIN=OFF) use only the Kit's Core.
set(CHEEBOW_KIT_WITH_JUCE ${FMLUME_BUILD_PLUGIN} CACHE BOOL "FMLUME uses the Kit's Core, and its common UI with the plug-in" FORCE)
include(FetchContent)
FetchContent_Declare(CheebowAudioKit GIT_REPOSITORY "${FMLUME_KIT_SDK_REPOSITORY}" GIT_TAG "${FMLUME_KIT_SDK_COMMIT}" EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(CheebowAudioKit)
find_package(Git REQUIRED)

# Is <dir> exactly the SDK export its SDK-MANIFEST.json describes, made from FMLUME_KIT_SOURCE_COMMIT?
function(fmlume_check_sdk dir out_problem)
    set(_problem "")
    file(READ "${dir}/SDK-MANIFEST.json" _manifest)
    string(JSON _name GET "${_manifest}" name)
    string(JSON _version GET "${_manifest}" version)
    string(JSON _source GET "${_manifest}" source commit)
    if(NOT _name STREQUAL "CheebowAudioKit-SDK" OR NOT _version STREQUAL FMLUME_KIT_SDK_VERSION OR NOT _source STREQUAL FMLUME_KIT_SOURCE_COMMIT)
        set(_problem "it is ${_name} ${_version} from ${_source}, not CheebowAudioKit-SDK ${FMLUME_KIT_SDK_VERSION} from ${FMLUME_KIT_SOURCE_COMMIT}")
    endif()
    set(_listed "SDK-MANIFEST.json")
    string(JSON _count LENGTH "${_manifest}" files)
    math(EXPR _last "${_count} - 1")
    foreach(_i RANGE ${_last})
        string(JSON _path GET "${_manifest}" files ${_i} path)
        string(JSON _sha GET "${_manifest}" files ${_i} sha256)
        list(APPEND _listed "${_path}")
        if(NOT EXISTS "${dir}/${_path}")
            string(APPEND _problem " ${_path} is missing;")
        else()
            file(SHA256 "${dir}/${_path}" _actual)
            if(NOT _actual STREQUAL _sha)
                string(APPEND _problem " ${_path} differs from SDK-MANIFEST.json;")
            endif()
        endif()
    endforeach()
    file(GLOB_RECURSE _present LIST_DIRECTORIES false RELATIVE "${dir}" "${dir}/*")
    list(FILTER _present EXCLUDE REGEX "^\\.git/")
    list(REMOVE_ITEM _present ".git")
    list(REMOVE_ITEM _present ${_listed})
    if(_present)
        string(APPEND _problem " files that are not part of the SDK: ${_present};")
    endif()
    set(${out_problem} "${_problem}" PARENT_SCOPE)
endfunction()

set(_fmlume_kit_dir "${cheebowaudiokit_SOURCE_DIR}")
execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${_fmlume_kit_dir}" rev-parse HEAD
                OUTPUT_VARIABLE _fmlume_kit_head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${_fmlume_kit_dir}" status --porcelain --untracked-files=all
                OUTPUT_VARIABLE _fmlume_kit_status OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(EXISTS "${_fmlume_kit_dir}/SDK-MANIFEST.json")
    fmlume_check_sdk("${_fmlume_kit_dir}" _fmlume_sdk_problem)
    if(NOT _fmlume_kit_head STREQUAL FMLUME_KIT_SDK_COMMIT)
        string(APPEND _fmlume_sdk_problem " the commit is ${_fmlume_kit_head}, not the pinned ${FMLUME_KIT_SDK_COMMIT};")
    endif()
    if(NOT _fmlume_kit_status STREQUAL "")
        string(APPEND _fmlume_sdk_problem " it has uncommitted changes;")
    endif()
    if(_fmlume_sdk_problem STREQUAL "")
        set(FMLUME_KIT_SOURCE_KIND "sdk")
        message(STATUS "CheebowAudioKit: the pinned SDK ${FMLUME_KIT_SDK_VERSION} (${FMLUME_KIT_SDK_COMMIT}, from CheebowAudioKit ${FMLUME_KIT_SOURCE_COMMIT}), verified")
    elseif(FMLUME_DISTRIBUTION_BUILD)
        message(FATAL_ERROR "The CheebowAudioKit SDK in ${_fmlume_kit_dir} is not the pinned one:${_fmlume_sdk_problem}")
    else()
        set(FMLUME_KIT_SOURCE_KIND "other-sdk")
        message(WARNING "CheebowAudioKit: ${_fmlume_kit_dir} is not the pinned SDK:${_fmlume_sdk_problem} (development only)")
    endif()
elseif(FMLUME_DISTRIBUTION_BUILD)
    message(FATAL_ERROR "A distribution build needs the CheebowAudioKit SDK, but ${_fmlume_kit_dir} is not an SDK (no SDK-MANIFEST.json)")
else()
    # The development repository (local override): does it still have the pinned SDK's source?
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${_fmlume_kit_dir}" diff --quiet "${FMLUME_KIT_SOURCE_COMMIT}" --
                            core testing/core juce cmake CMakeLists.txt sdk/template sdk/sdk.json
                    RESULT_VARIABLE _fmlume_kit_differs ERROR_QUIET)
    if(_fmlume_kit_differs EQUAL 0)
        set(FMLUME_KIT_SOURCE_KIND "local-kit-matching")
        message(STATUS "CheebowAudioKit: local development checkout ${_fmlume_kit_dir}; its core/, testing/core/, juce/, cmake/, sdk/template/, "
                       "sdk/sdk.json and CMakeLists.txt are those of ${FMLUME_KIT_SOURCE_COMMIT}, the source of the pinned SDK ${FMLUME_KIT_SDK_VERSION}")
    else()
        set(FMLUME_KIT_SOURCE_KIND "local-kit-different")
        message(WARNING "CheebowAudioKit: the local development checkout ${_fmlume_kit_dir} differs from ${FMLUME_KIT_SOURCE_COMMIT}, the "
                        "source of the pinned SDK ${FMLUME_KIT_SDK_VERSION} (or does not have that commit). Fine while the Kit and FMLUME "
                        "are changed together; distribution builds use the pinned SDK only. "
                        "Compare: CheebowAudioKit/scripts/cheebow_sdk.py compare-local --sdk <SDK checkout>")
    endif()
endif()
# Which CheebowAudioKit this build folder uses (read by people and scripts; not built into the binaries)
file(WRITE "${CMAKE_BINARY_DIR}/fmlume-kit-source.txt"
     "kind=${FMLUME_KIT_SOURCE_KIND}\npath=${_fmlume_kit_dir}\nhead=${_fmlume_kit_head}\n"
     "pinnedSdkVersion=${FMLUME_KIT_SDK_VERSION}\npinnedSdkCommit=${FMLUME_KIT_SDK_COMMIT}\nsourceCommit=${FMLUME_KIT_SOURCE_COMMIT}\n"
     "distribution=${FMLUME_DISTRIBUTION_BUILD}\n")

# ---------------------------------------------------------------- FMLUMECore
# Host-independent DSP / model / preset library. No JUCE dependency.
file(GLOB_RECURSE FMLUME_CORE_SOURCES CONFIGURE_DEPENDS
    Source/Core/*.cpp Source/Core/*.h
    Source/DSP/*.cpp Source/DSP/*.h
    Source/Exploration/*.cpp Source/Exploration/*.h
    Source/Presets/*.cpp Source/Presets/*.h)
add_library(FMLUMECore STATIC ${FMLUME_CORE_SOURCES})
target_include_directories(FMLUMECore PUBLIC Source)
target_compile_definitions(FMLUMECore PUBLIC FMLUME_VERSION_STRING="${PROJECT_VERSION}")
target_compile_options(FMLUMECore PRIVATE -Wall -Wextra -Wno-unused-parameter)
if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_options(FMLUMECore PRIVATE $<$<NOT:$<CONFIG:Debug>>:-O3>)
endif()
target_link_libraries(FMLUMECore PUBLIC CheebowAudioKit::core)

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
    target_compile_options(FMLUMECoreFaults PRIVATE -Wall -Wextra -Wno-unused-parameter)
    if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
        target_compile_options(FMLUMECoreFaults PRIVATE $<$<NOT:$<CONFIG:Debug>>:-O3>)
    endif()
endif()

if(FMLUME_BUILD_TESTS)
    enable_testing()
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

    file(GLOB_RECURSE FMLUME_PLUGIN_SOURCES CONFIGURE_DEPENDS
        Source/Plugin/*.cpp Source/Plugin/*.h Source/UI/*.cpp Source/UI/*.h)
    target_sources(FMLUME PRIVATE ${FMLUME_PLUGIN_SOURCES})
    if(FMLUME_DEV_BUILD)
        target_compile_definitions(FMLUME PRIVATE FMLUME_DEV_BUILD=1)
    endif()
    target_compile_definitions(FMLUME PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_MODAL_LOOPS_PERMITTED=0)
    target_link_libraries(FMLUME
        PRIVATE FMLUMECore CheebowAudioKit::juce_ui CheebowAudioKit::juce_parameters CheebowAudioKit::juce_host juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
    if(TARGET FMLUMEFactoryData)
        target_link_libraries(FMLUME PRIVATE FMLUMEFactoryData)
        target_compile_definitions(FMLUME PRIVATE FMLUME_HAS_FACTORY_DATA=1)
    endif()

    if(FMLUME_BUILD_UI_SNAPSHOT)
        juce_add_gui_app(fmlume-uisnap PRODUCT_NAME "fmlume-uisnap")
        target_sources(fmlume-uisnap PRIVATE tools/UiSnapshot/main.cpp ${FMLUME_PLUGIN_SOURCES})
        target_compile_definitions(fmlume-uisnap PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
            FMLUME_HAS_FACTORY_DATA=1)
        target_link_libraries(fmlume-uisnap PRIVATE FMLUMECore FMLUMEFactoryData CheebowAudioKit::juce_ui CheebowAudioKit::juce_parameters CheebowAudioKit::juce_host juce::juce_audio_utils
            PUBLIC juce::juce_recommended_config_flags)
    endif()

    if(FMLUME_BUILD_TESTS)
        # Development tools that need the processor (JUCE): the record tool used to compare two builds
        # (tools/QaDump) and the plug-in level regression tests (tests/Plugin, docs/TEST_PLAN.md).
        juce_add_console_app(fmlume-qa PRODUCT_NAME "fmlume-qa")
        target_sources(fmlume-qa PRIVATE tools/QaDump/main.cpp ${FMLUME_PLUGIN_SOURCES})
        juce_add_console_app(FMLUMEPluginTests PRODUCT_NAME "FMLUMEPluginTests")
        file(GLOB FMLUME_PLUGIN_TEST_SOURCES CONFIGURE_DEPENDS tests/Plugin/*.cpp tests/Plugin/*.h)
        target_sources(FMLUMEPluginTests PRIVATE ${FMLUME_PLUGIN_TEST_SOURCES} ${FMLUME_PLUGIN_SOURCES})
        target_include_directories(FMLUMEPluginTests PRIVATE tests)
        foreach(tool fmlume-qa FMLUMEPluginTests)
            target_compile_definitions(${tool} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0
                FMLUME_HAS_FACTORY_DATA=1 FMLUME_DEV_BUILD=1 FMLUME_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
        endforeach()
        target_link_libraries(fmlume-qa PRIVATE FMLUMECore FMLUMEFactoryData CheebowAudioKit::juce_ui CheebowAudioKit::juce_parameters CheebowAudioKit::juce_host juce::juce_audio_utils
            PUBLIC juce::juce_recommended_config_flags)
        target_link_libraries(FMLUMEPluginTests PRIVATE FMLUMECoreFaults FMLUMEFactoryData CheebowAudioKit::juce_ui CheebowAudioKit::juce_parameters CheebowAudioKit::juce_host juce::juce_audio_utils
            PUBLIC juce::juce_recommended_config_flags)
        add_test(NAME fmlume_plugin COMMAND FMLUMEPluginTests)
        # The plug-in and fmlume-qa have no file-writing test hooks (Presets/SafeFileFaults.h); the test program does.
        add_test(NAME fmlume_no_file_faults COMMAND "${CMAKE_SOURCE_DIR}/tests/no_file_faults.sh"
            $<TARGET_FILE:FMLUMEPluginTests> $<TARGET_FILE:FMLUME_VST3> $<TARGET_FILE:FMLUME_AU> $<TARGET_FILE:FMLUME_Standalone>
            $<TARGET_FILE:fmlume-qa>)
    endif()
endif()

# ---------------------------------------------------------------- Tests / tools
if(FMLUME_BUILD_TESTS)
    add_subdirectory(tools)
    add_subdirectory(tests)
endif()
