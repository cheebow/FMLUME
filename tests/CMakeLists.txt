file(GLOB_RECURSE FMLUME_TEST_SOURCES CONFIGURE_DEPENDS *.cpp *.h)
# tests/Plugin needs the processor (JUCE): it is built as FMLUMEPluginTests by the top-level CMakeLists.txt.
list(FILTER FMLUME_TEST_SOURCES EXCLUDE REGEX "/tests/Plugin/")
list(FILTER FMLUME_TEST_SOURCES EXCLUDE REGEX "/TestOs[A-Z][a-z]+[.]cpp$") # one of them, from FMLUME_TEST_OS_SOURCES
add_executable(FMLUMETests ${FMLUME_TEST_SOURCES} ${FMLUME_TEST_OS_SOURCES})
if(MSVC)
    target_link_options(FMLUMETests PRIVATE /STACK:8388608) # as on macOS (see FMLUMEPluginTests)
endif()
target_include_directories(FMLUMETests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(FMLUMETests PRIVATE FMLUMECoreFaults)
if(APPLE)
    target_link_libraries(FMLUMETests PRIVATE "-framework CoreFoundation") # the run loop in TestOsPosix.cpp (FMLUMEPluginTests has it from JUCE)
endif()
target_compile_definitions(FMLUMETests PRIVATE
    FMLUME_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
# One CTest entry per test group (file-level tag) keeps failures readable.
foreach(group dsp unit integration stress files paths presetguard numbertext statesafety midi realtime soundswitch)
    add_test(NAME fmlume_${group} COMMAND FMLUMETests ${group})
endforeach()
