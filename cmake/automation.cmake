# Stdlib-only automation libraries and the converted CLI binaries.
# Required builds are GCC 16 and clang-p2996 in C++26. FTLC is not a compiler for this component.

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
target_compile_features(cpp-core-automation PUBLIC cxx_std_26)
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
  target_compile_features(${name} PRIVATE cxx_std_26)
  target_link_libraries(${name} PRIVATE cpp-core::automation)
  if(cpp_core_DEVELOPER_MODE)
    target_compile_options(
      ${name}
      PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
    )
  endif()
endfunction()

add_executable(cpp-core-audit src/cli/audit.cpp src/audit/sha256.cpp)
target_compile_features(cpp-core-audit PRIVATE cxx_std_26)
target_link_libraries(cpp-core-audit PRIVATE cpp-core::automation)
if(cpp_core_DEVELOPER_MODE)
  target_compile_options(
    cpp-core-audit
    PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion
  )
endif()

cpp_core_add_pilot(cpp-core-host-check src/cli/host_check.cpp)
cpp_core_add_pilot(cpp-core-link-private-patterns src/cli/link_private_patterns.cpp)
cpp_core_add_pilot(cpp-core-retry-download src/cli/retry_download.cpp)
cpp_core_add_pilot(cpp-core-link-mise-fallback src/cli/link_mise_fallback.cpp)
