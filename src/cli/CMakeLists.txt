# Also usable on its own, without an OBS SDK or Qt Widgets.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  cmake_minimum_required(VERSION 3.20)
  project(soma-cli LANGUAGES CXX)
  option(ENABLE_TESTS "Build Soma CLI contract tests" ON)
  enable_testing()
endif()
find_package(Qt6 REQUIRED COMPONENTS Core Network)
add_executable(soma-cli main.cpp)
target_compile_features(soma-cli PRIVATE cxx_std_17)
target_include_directories(soma-cli PRIVATE ..)
target_link_libraries(soma-cli PRIVATE Qt6::Core Qt6::Network)
if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(
    NAME soma-cli
    COMMAND
      "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/soma-cli-contract.py" "$<TARGET_FILE:soma-cli>"
  )
  set_tests_properties(soma-cli PROPERTIES TIMEOUT 90)
endif()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  install(TARGETS soma-cli RUNTIME DESTINATION bin)
endif()
