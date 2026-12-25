cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

# Shared CI retains its existing SDK/package and test switches.
option(ENABLE_TESTS "Build Soma regression tests" OFF)
option(STARTER_ENABLE_HEADLESS_TESTS "Build native tests without a desktop host" OFF)
set(ENABLE_FRONTEND_API ON)
set(ENABLE_QT ON)
if(NOT STARTER_FEATURES STREQUAL "native-dock")
  message(FATAL_ERROR "Soma requires exactly the native-dock feature")
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(STARTER_EXTERNAL_SDK_VERSION "" CACHE STRING "Exact OBS SDK version supplied by shared CI")
option(STARTER_SHARED_PACKAGE "Install only the module and resources for shared package staging" OFF)
include(compilerconfig)
include(external-sdk)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE)

if(NOT TARGET OBS::libobs)
  find_package(libobs REQUIRED)
endif()
target_link_libraries(plugin-support PUBLIC OBS::libobs)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

if(ENABLE_FRONTEND_API)
  if(NOT TARGET OBS::obs-frontend-api)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND libobs_DIR)
      # Avoid silently mixing an explicitly selected libobs with another
      # installation's frontend ABI.
      find_package(obs-frontend-api REQUIRED CONFIG PATHS "${libobs_DIR}/../obs-frontend-api" NO_DEFAULT_PATH)
    else()
      find_package(obs-frontend-api REQUIRED)
    endif()
  endif()
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
endif()

if(ENABLE_QT)
  if(NOT TARGET Qt6::Widgets OR NOT TARGET Qt6::Core)
    find_package(Qt6 REQUIRED COMPONENTS Widgets Core)
  endif()
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets)
  target_compile_options(
    ${CMAKE_PROJECT_NAME}
    PRIVATE $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
  )
  set_target_properties(
    ${CMAKE_PROJECT_NAME}
    PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
  )
endif()

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    src/plugin-main.c
    src/features/native-dock.cpp
    src/framebridge/frame-capture.cpp
    src/framebridge/reference-image.cpp
    src/framebridge/screenshot.cpp
    src/framebridge/lua-api.cpp
    src/framebridge/inspection-dock.cpp
)

target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE SOMA_MODULE_ID="${_name}")
set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})
find_package(Qt6 REQUIRED COMPONENTS Network)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Network)
# Explicit opt-in: distributed builds must not acquire an unbundled runtime dependency.
option(SOMA_ENABLE_OPENCV "Enable native OpenCV visual template search" OFF)
if(SOMA_ENABLE_OPENCV)
  find_package(
    OpenCV
    4
    REQUIRED
    COMPONENTS core imgproc features2d calib3d video
  )
  target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE SOMA_OPENCV=1)
  target_include_directories(${CMAKE_PROJECT_NAME} SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ${OpenCV_LIBS})
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  enable_testing()
  add_executable(soma-logging-test tests/logging.c)
  target_link_libraries(soma-logging-test PRIVATE plugin-support)
  add_test(NAME logging-format COMMAND soma-logging-test)

  add_executable(soma-module-test tests/module-load.c)
  target_link_libraries(soma-module-test PRIVATE OBS::libobs)
  target_compile_definitions(soma-module-test PRIVATE SOMA_MODULE_ID="${_name}")
  # C++ link driver preserves sanitizer runtime for the loaded C++ plugin.
  set_property(TARGET soma-module-test PROPERTY LINKER_LANGUAGE CXX)
  add_test(
    NAME module-load
    COMMAND soma-module-test "$<TARGET_FILE:${CMAKE_PROJECT_NAME}>" "${CMAKE_CURRENT_SOURCE_DIR}/data"
  )

  if(ENABLE_TESTS)
    add_executable(soma-visual-watchers-test tests/visual-watchers.cpp)
    target_include_directories(soma-visual-watchers-test PRIVATE src)
    target_link_libraries(soma-visual-watchers-test PRIVATE Qt6::Core)
    if(SOMA_ENABLE_OPENCV)
      target_compile_definitions(soma-visual-watchers-test PRIVATE SOMA_OPENCV=1)
      target_include_directories(soma-visual-watchers-test SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
      target_link_libraries(soma-visual-watchers-test PRIVATE ${OpenCV_LIBS})
    endif()
    add_test(NAME visual-watchers COMMAND soma-visual-watchers-test)
    add_executable(soma-highlight-montage-test tests/highlight-montage.cpp)
    target_include_directories(soma-highlight-montage-test PRIVATE src)
    target_link_libraries(soma-highlight-montage-test PRIVATE Qt6::Core)
    add_executable(soma-chat-voice-test tests/chat-voice.cpp)
    target_include_directories(soma-chat-voice-test PRIVATE src)
    target_link_libraries(soma-chat-voice-test PRIVATE Qt6::Core OBS::libobs)
    add_test(NAME chat-voice COMMAND soma-chat-voice-test)
    add_executable(soma-highlights-test tests/highlights-widget.cpp)
    target_include_directories(soma-highlights-test PRIVATE src)
    target_link_libraries(soma-highlights-test PRIVATE Qt6::Widgets)
    add_test(NAME highlights-widget COMMAND soma-highlights-test)
    set_tests_properties(highlights-widget PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
    add_executable(soma-dock-test tests/dock-widget.cpp)
    target_link_libraries(soma-dock-test PRIVATE Qt6::Widgets Qt6::Network OBS::libobs)
    target_include_directories(soma-dock-test PRIVATE src/features)
    add_test(NAME dock-widget COMMAND soma-dock-test)
    set_tests_properties(dock-widget PROPERTIES TIMEOUT 20)
    add_executable(soma-audio-graph-widget-test tests/audio-graph-widget.cpp)
    target_include_directories(soma-audio-graph-widget-test PRIVATE src)
    target_link_libraries(soma-audio-graph-widget-test PRIVATE Qt6::Widgets Qt6::Network OBS::libobs)
    add_test(NAME audio-graph-widget COMMAND soma-audio-graph-widget-test $<TARGET_FILE:soma-managed-test>)
    set_tests_properties(audio-graph-widget PROPERTIES TIMEOUT 30)
    add_executable(soma-instrument-widget-test tests/instrument-widget.cpp)
    target_include_directories(soma-instrument-widget-test PRIVATE src)
    target_link_libraries(soma-instrument-widget-test PRIVATE Qt6::Widgets Qt6::Network OBS::libobs)
    add_test(NAME instrument-widget COMMAND soma-instrument-widget-test $<TARGET_FILE:soma-managed-test>)
    set_tests_properties(instrument-widget PROPERTIES TIMEOUT 30)
  endif()
  if(ENABLE_TESTS AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_definitions(soma-logging-test PRIVATE TEST_WRAP_MALLOC)
    target_link_options(soma-logging-test PRIVATE "LINKER:--wrap=malloc")
    add_test(NAME logging-allocation-failure COMMAND soma-logging-test oom)
  endif()
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-inventory-test tests/soma-inventory.cpp)
  target_include_directories(soma-inventory-test PRIVATE src)
  target_link_libraries(soma-inventory-test PRIVATE OBS::libobs)
  add_test(NAME soma-inventory COMMAND soma-inventory-test)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-llama-test tests/soma-llama.cpp)
  target_include_directories(soma-llama-test PRIVATE src)
  target_link_libraries(soma-llama-test PRIVATE Qt6::Core Qt6::Network)
  add_test(NAME soma-llama-client COMMAND soma-llama-test)
  set_tests_properties(soma-llama-client PROPERTIES TIMEOUT 15)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-memory-test tests/soma-memory.cpp)
  target_include_directories(soma-memory-test PRIVATE src)
  target_link_libraries(soma-memory-test PRIVATE Qt6::Core Qt6::Network)
  add_test(NAME soma-memory-client COMMAND soma-memory-test)
  set_tests_properties(soma-memory-client PROPERTIES TIMEOUT 15)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-context-test tests/soma-context.cpp)
  target_include_directories(soma-context-test PRIVATE src)
  target_link_libraries(soma-context-test PRIVATE OBS::libobs)
  add_test(NAME soma-context COMMAND soma-context-test)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-prompt-test tests/soma-prompt.cpp)
  target_include_directories(soma-prompt-test PRIVATE src)
  target_link_libraries(soma-prompt-test PRIVATE Qt6::Core)
  add_test(NAME soma-prompt-context COMMAND soma-prompt-test)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-runtime-test tests/soma-runtime.cpp)
  target_include_directories(soma-runtime-test PRIVATE src)
  target_link_libraries(soma-runtime-test PRIVATE Qt6::Core Qt6::Network OBS::libobs)
  add_test(NAME soma-runtime COMMAND soma-runtime-test)
  set_tests_properties(soma-runtime PROPERTIES TIMEOUT 15)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-peer-test tests/soma-peer.cpp)
  target_include_directories(soma-peer-test PRIVATE src)
  target_link_libraries(soma-peer-test PRIVATE Qt6::Core Qt6::Network)
  add_test(NAME soma-peer COMMAND soma-peer-test)
  set_tests_properties(soma-peer PROPERTIES TIMEOUT 15)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-managed-test tests/soma-managed.cpp)
  target_include_directories(soma-managed-test PRIVATE src)
  target_link_libraries(soma-managed-test PRIVATE Qt6::Core Qt6::Network)
  add_test(NAME soma-managed-model COMMAND soma-managed-test)
  add_test(NAME soma-managed-last-pooling COMMAND soma-managed-test embedding)
  set_tests_properties(
    soma-managed-last-pooling
    PROPERTIES TIMEOUT 35 ENVIRONMENT "SOMA_TEST_EMBEDDING_POOLING=last;SOMA_TEST_EMBEDDING_DIM=3"
  )
  set_tests_properties(soma-managed-model PROPERTIES TIMEOUT 35)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-mcp-test tests/soma-mcp.cpp)
  target_include_directories(soma-mcp-test PRIVATE src)
  target_link_libraries(soma-mcp-test PRIVATE Qt6::Core Qt6::Network)
  add_test(NAME soma-mcp COMMAND soma-mcp-test)

  add_executable(soma-stream-test tests/soma-stream.cpp)
  target_include_directories(soma-stream-test PRIVATE src)
  target_link_libraries(soma-stream-test PRIVATE Qt6::Core Qt6::Network)
  add_test(NAME soma-stream-client COMMAND soma-stream-test)
  set_tests_properties(soma-stream-client PROPERTIES TIMEOUT 15)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-profiles-test tests/soma-profiles.cpp)
  target_include_directories(soma-profiles-test PRIVATE src)
  target_link_libraries(soma-profiles-test PRIVATE Qt6::Core Qt6::Network)
  add_test(NAME soma-model-profiles COMMAND soma-profiles-test)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-actions-test tests/soma-actions.cpp)
  target_include_directories(soma-actions-test PRIVATE src)
  target_link_libraries(soma-actions-test PRIVATE Qt6::Core Qt6::Network OBS::libobs)
  add_test(NAME soma-obs-actions COMMAND soma-actions-test)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-creative-test tests/soma-creative.cpp)
  target_include_directories(soma-creative-test PRIVATE src)
  target_link_libraries(soma-creative-test PRIVATE Qt6::Core OBS::libobs)
  add_test(NAME soma-creative COMMAND soma-creative-test)
  add_executable(soma-audio-graph-test tests/soma-audio-graph.cpp)
  target_include_directories(soma-audio-graph-test PRIVATE src)
  target_link_libraries(soma-audio-graph-test PRIVATE Qt6::Core Qt6::Network OBS::libobs)
  add_test(NAME soma-audio-graph COMMAND soma-audio-graph-test)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-agents-test tests/soma-agents.cpp)
  target_include_directories(soma-agents-test PRIVATE src)
  target_link_libraries(soma-agents-test PRIVATE Qt6::Core Qt6::Network)
  add_test(NAME soma-agents COMMAND soma-agents-test)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-audience-test tests/soma-audience.cpp)
  target_include_directories(soma-audience-test PRIVATE src)
  target_link_libraries(soma-audience-test PRIVATE Qt6::Core OBS::libobs)
  add_test(NAME soma-audience COMMAND soma-audience-test)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-inspection-test tests/soma-inspection.cpp)
  target_include_directories(soma-inspection-test PRIVATE src)
  target_link_libraries(soma-inspection-test PRIVATE Qt6::Core Qt6::Network OBS::libobs)
  add_test(NAME soma-inspection COMMAND soma-inspection-test)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-ledger-test tests/soma-ledger.cpp)
  target_include_directories(soma-ledger-test PRIVATE src)
  target_link_libraries(soma-ledger-test PRIVATE Qt6::Core)
  add_test(NAME soma-settings-ledger COMMAND soma-ledger-test)
endif()

if(ENABLE_TESTS)
  add_executable(soma-ledger-widget-test tests/soma-ledger-widget.cpp)
  target_include_directories(soma-ledger-widget-test PRIVATE src src/features)
  target_link_libraries(soma-ledger-widget-test PRIVATE Qt6::Widgets Qt6::Network OBS::libobs)
  add_test(NAME soma-ledger-widget COMMAND soma-ledger-widget-test)
  set_tests_properties(soma-ledger-widget PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND (ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS))
  add_executable(soma-gpu-admission-test tests/soma-gpu-admission.cpp)
  target_include_directories(soma-gpu-admission-test PRIVATE src)
  target_link_libraries(soma-gpu-admission-test PRIVATE Qt6::Core Qt6::Network)
  add_test(NAME soma-gpu-admission COMMAND soma-gpu-admission-test $<TARGET_FILE:soma-managed-test>)
endif()

if(ENABLE_TESTS OR STARTER_ENABLE_HEADLESS_TESTS)
  add_executable(soma-dispatch-test tests/soma-dispatch.cpp)
  target_include_directories(soma-dispatch-test PRIVATE src)
  target_link_libraries(soma-dispatch-test PRIVATE Qt6::Core Qt6::Network OBS::libobs)
  add_dependencies(soma-dispatch-test soma-managed-test)
  add_test(NAME soma-dispatch COMMAND soma-dispatch-test $<TARGET_FILE:soma-managed-test>)
  set_tests_properties(soma-dispatch PROPERTIES TIMEOUT 30)
endif()

# Standalone tool never enters the module-only shared package.
option(SOMA_BUILD_CLI "Build standalone soma-cli" ON)
if(SOMA_BUILD_CLI AND NOT STARTER_SHARED_PACKAGE)
  add_subdirectory(src/cli)
endif()
