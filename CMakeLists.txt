cmake_minimum_required(VERSION 3.24)
project(RepoGuard VERSION 1.0.4 LANGUAGES CXX RC)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR CMAKE_SYSTEM_PROCESSOR MATCHES "ARM|arm")
  message(FATAL_ERROR "RepoGuard requires Windows x64")
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_library(repog_core STATIC src/files.cpp src/scanner.cpp src/state.cpp src/watch.cpp src/launch.cpp src/github.cpp src/github_http.cpp)
target_compile_features(repog_core PUBLIC cxx_std_20)
target_compile_definitions(repog_core PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
target_compile_definitions(repog_core PRIVATE RG_VERSION=L"${PROJECT_VERSION}")
target_include_directories(repog_core PUBLIC src)
target_link_libraries(repog_core PUBLIC bcrypt ntdll shell32 ole32 winhttp advapi32)

configure_file(src/version.rc.in version.rc @ONLY)
add_executable(RepoGuard WIN32 src/gui.cpp src/folder_dialog.cpp src/desktop.cpp src/prompt.cpp
  "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
target_compile_definitions(RepoGuard PRIVATE RG_VERSION=L"${PROJECT_VERSION}")
target_link_libraries(RepoGuard PRIVATE repog_core comctl32 uxtheme dwmapi uuid)
add_custom_target(repog_rules
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:RepoGuard>"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/rules/rules.tsv" "$<TARGET_FILE_DIR:RepoGuard>/rules.tsv"
  VERBATIM)
add_dependencies(RepoGuard repog_rules)
install(TARGETS RepoGuard RUNTIME DESTINATION .)
install(FILES rules/rules.tsv DESTINATION .)

include(CTest)
if(BUILD_TESTING)
  add_executable(repog_tests tests/tests.cpp tests/github_tests.cpp)
  target_link_libraries(repog_tests PRIVATE repog_core psapi)
  add_test(NAME core COMMAND repog_tests "${CMAKE_CURRENT_SOURCE_DIR}/rules/rules.tsv")
  add_test(NAME watch COMMAND repog_tests "${CMAKE_CURRENT_SOURCE_DIR}/rules/rules.tsv" --watch)
  set_tests_properties(watch PROPERTIES TIMEOUT 20)
  add_test(NAME github COMMAND repog_tests "${CMAKE_CURRENT_SOURCE_DIR}/rules/rules.tsv" --github)
  set_tests_properties(github PROPERTIES TIMEOUT 20)
  add_executable(repog_agent_fixture WIN32 tests/agent_fixture.cpp)
  set_target_properties(repog_agent_fixture PROPERTIES OUTPUT_NAME codex
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/agent-fixture")
  target_compile_features(repog_agent_fixture PRIVATE cxx_std_20)
  target_compile_definitions(repog_agent_fixture PRIVATE UNICODE _UNICODE)
  add_test(NAME guard COMMAND repog_tests "${CMAKE_CURRENT_SOURCE_DIR}/rules/rules.tsv" --guard
    "$<TARGET_FILE:repog_agent_fixture>")
  set_tests_properties(guard PROPERTIES TIMEOUT 20)
endif()

if(MSVC)
  foreach(target repog_core RepoGuard repog_tests repog_agent_fixture)
    if(TARGET ${target})
      target_compile_options(${target} PRIVATE /W4 /utf-8 /permissive- /sdl /guard:cf)
      get_target_property(target_type ${target} TYPE)
      if(target_type STREQUAL "EXECUTABLE")
        target_link_options(${target} PRIVATE /guard:cf /DYNAMICBASE /NXCOMPAT /CETCOMPAT /Brepro)
      endif()
    endif()
  endforeach()
endif()
