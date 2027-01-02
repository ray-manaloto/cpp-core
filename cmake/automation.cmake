# Stdlib-only automation libraries and the four pilot CLIs.
# FTLC 0.6.2 builds each pilot as a complete C++23 program from these sources.
# GCC 16 and clang-p2996 check the same sources. They are not the pilot build.

add_library(
  cpp-core-automation
  STATIC
  src/automation/cli.cpp
  src/automation/fs.cpp
  src/automation/gh.cpp
  src/automation/git.cpp
  src/automation/log.cpp
  src/automation/process.cpp
  src/automation/toml.cpp
)
add_library(cpp-core::automation ALIAS cpp-core-automation)
set_target_properties(cpp-core-automation PROPERTIES EXPORT_NAME automation)
target_compile_features(cpp-core-automation PUBLIC cxx_std_23)
target_include_directories(
  cpp-core-automation
  PUBLIC
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
if(cpp_core_DEVELOPER_MODE)
  target_compile_options(
    cpp-core-automation
    PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
  )
endif()

function(cpp_core_add_pilot name source)
  add_executable(${name} ${source})
  target_compile_features(${name} PRIVATE cxx_std_23)
  target_link_libraries(${name} PRIVATE cpp-core::automation)
  if(cpp_core_DEVELOPER_MODE)
    target_compile_options(
      ${name}
      PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
    )
  endif()
endfunction()

cpp_core_add_pilot(cpp-core-host-check src/cli/host_check.cpp)
cpp_core_add_pilot(cpp-core-link-private-patterns src/cli/link_private_patterns.cpp)
cpp_core_add_pilot(cpp-core-retry-download src/cli/retry_download.cpp)
cpp_core_add_pilot(cpp-core-link-mise-fallback src/cli/link_mise_fallback.cpp)
