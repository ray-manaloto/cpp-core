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

cpp_core_add_pilot(cpp-core-host-check src/cli/host_check.cpp)
cpp_core_add_pilot(cpp-core-link-private-patterns src/cli/link_private_patterns.cpp)
cpp_core_add_pilot(cpp-core-retry-download src/cli/retry_download.cpp)
cpp_core_add_pilot(cpp-core-link-mise-fallback src/cli/link_mise_fallback.cpp)
cpp_core_add_pilot(cpp-core-shared-checkout src/cli/shared_checkout.cpp)
cpp_core_add_pilot(cpp-core-project-checkout-ff src/cli/project_checkout_ff.cpp)
cpp_core_add_pilot(cpp-core-venv src/cli/venv.cpp)
cpp_core_add_pilot(cpp-core-pc-host src/cli/pc_host.cpp)
cpp_core_add_pilot(cpp-core-guest-run-flags src/cli/guest_run_flags.cpp)
cpp_core_add_pilot(cpp-core-apt-cache-url src/cli/apt_cache_url.cpp)
cpp_core_add_pilot(cpp-core-agentsview-bin src/cli/agentsview_bin.cpp)
cpp_core_add_pilot(cpp-core-secret-helpers src/cli/secret_helpers.cpp)
cpp_core_add_pilot(cpp-core-guest-rc src/cli/guest_rc.cpp)
cpp_core_add_pilot(cpp-core-container-mise-rollback src/cli/container_mise_rollback.cpp)
cpp_core_add_pilot(cpp-core-host-role src/cli/host_role.cpp)
cpp_core_add_pilot(cpp-core-guest-state src/cli/guest_state.cpp)
cpp_core_add_pilot(cpp-core-pc-docker src/cli/pc_docker.cpp)
cpp_core_add_pilot(cpp-core-guest-state-check src/cli/guest_state_check.cpp)
cpp_core_add_pilot(cpp-core-git-hooks-effective src/cli/git_hooks_effective.cpp)
cpp_core_add_pilot(cpp-core-maintenance src/cli/maintenance.cpp)
cpp_core_add_pilot(cpp-core-project-lock src/cli/project_lock.cpp)
cpp_core_add_pilot(cpp-core-project-workspace src/cli/project_workspace.cpp)
cpp_core_add_pilot(cpp-core-remote-legs-guest src/cli/remote_legs_guest.cpp)
cpp_core_add_pilot(cpp-core-pr-draft-gh src/cli/pr_draft_gh.cpp)
cpp_core_add_pilot(cpp-core-pr-ship-git src/cli/pr_ship_git.cpp)
