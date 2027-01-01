cmake_minimum_required(VERSION 3.22)
project(drums LANGUAGES C CXX)   # C (and OBJC/OBJCXX on macOS) for the plugin build
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

add_subdirectory(synthkit)
include(CTest)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/samples/drums.pack")
  message(FATAL_ERROR "samples/drums.pack isn't there yet. Make it: python3 tools/pack/build.py (README.md, The samples)")
endif()
synthkit_add_synth(drums SOURCES src/Synth.cpp PACK samples/drums.pack)

# What the render tool's scenarios can't say (tests/engine_tests.cpp).
if(NOT SYNTHKIT_WASM AND BUILD_TESTING)
  add_executable(drums_tests tests/engine_tests.cpp tests/qoa_reference.c)
  target_include_directories(drums_tests PRIVATE src)
  target_link_libraries(drums_tests PRIVATE drums_synth)
  add_test(NAME drums_tests COMMAND drums_tests)
endif()
