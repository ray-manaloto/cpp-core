cmake_minimum_required(VERSION 3.31)

include(cmake/prelude.cmake)

# Select the dependency set before project() runs the vcpkg toolchain.
set(
  CPP_CORE_COMPONENTS
  "logging"
  CACHE STRING
  "Components to build (logging, exec, threads, automation or a semicolon-separated list)"
)
if(NOT CPP_CORE_COMPONENTS)
  message(FATAL_ERROR "Select at least one cpp-core component")
endif()
set(VCPKG_MANIFEST_NO_DEFAULT_FEATURES ON)
set(VCPKG_MANIFEST_FEATURES ${CPP_CORE_COMPONENTS})
option(CPP_CORE_BENCHMARKS "Build the event loop benchmark in bench/" OFF)
if(CPP_CORE_BENCHMARKS)
  list(APPEND VCPKG_MANIFEST_FEATURES benchmarks)
endif()

project(cpp-core VERSION 0.1.0 LANGUAGES CXX)

include(cmake/project-is-top-level.cmake)
include(cmake/variables.cmake)

include(GNUInstallDirs)
if("logging" IN_LIST CPP_CORE_COMPONENTS)
  find_package(intel-cib CONFIG REQUIRED CONFIGS intel-cib-config.cmake)
  find_package(quill CONFIG REQUIRED CONFIGS quill-config.cmake)
endif()

# The modular libraries: each library is a C++ module.
add_subdirectory(modules)
if("automation" IN_LIST CPP_CORE_COMPONENTS)
  include(cmake/automation.cmake)
endif()
if(TARGET cpp-core-logging)
  get_target_property(CPP_CORE_LOGGING_ASSEMBLED_MODULE cpp-core-logging CPP_CORE_ASSEMBLED_MODULE)

  # The application. The log calls live in an object library (and not in main.cpp), so that the
  # string catalog tooling can scan them for the catalog IDs (see cmake/catalog.cmake).
  add_library(cpp-core-app OBJECT src/app.cpp src/reflection_demo.cpp)
  target_compile_features(cpp-core-app PRIVATE cxx_std_26)
  target_include_directories(cpp-core-app PRIVATE "${PROJECT_SOURCE_DIR}/include")
  target_link_libraries(cpp-core-app PRIVATE cpp-core::logging intel::cib quill::quill)

  add_executable(cpp-core src/main.cpp)
  target_compile_features(cpp-core PRIVATE cxx_std_26)
  target_link_libraries(cpp-core PRIVATE cpp-core-app cpp-core::logging cpp-core-catalog)
endif()

if(cpp_core_DEVELOPER_MODE)
  include(cmake/dev-mode.cmake)
endif()
if(CPP_CORE_BENCHMARKS)
  add_subdirectory(bench)
endif()

# The string catalog: the IDs of the log messages of the application and of the tests.
if(TARGET cpp-core-logging)
  include(cmake/catalog.cmake)
endif()

# Export the public modules and the sender adapter. The logging backend stays private.
include(CMakePackageConfigHelpers)

set(_targets ${CPP_CORE_COMPONENTS})
list(TRANSFORM _targets PREPEND "cpp-core-")
if("automation" IN_LIST CPP_CORE_COMPONENTS)
  install(
    TARGETS
      cpp-core-automation
      cpp-core-host-check
      cpp-core-link-private-patterns
      cpp-core-retry-download
      cpp-core-link-mise-fallback
      cpp-core-shared-checkout
      cpp-core-project-checkout-ff
      cpp-core-venv
      cpp-core-pc-host
      cpp-core-guest-run-flags
      cpp-core-apt-cache-url
      cpp-core-agentsview-bin
      cpp-core-secret-helpers
      cpp-core-guest-rc
      cpp-core-container-mise-rollback
      cpp-core-host-role
      cpp-core-guest-state
      cpp-core-pc-docker
      cpp-core-guest-state-check
      cpp-core-git-hooks-effective
      cpp-core-maintenance
      cpp-core-project-lock
      cpp-core-project-workspace
      cpp-core-remote-legs-guest
      cpp-core-pr-draft-gh
      cpp-core-pr-ship-git
    EXPORT CoreTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  )
  install(DIRECTORY include/cpp-core/automation DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cpp-core")
  list(REMOVE_ITEM _targets cpp-core-automation)
endif()
if(_targets)
  install(
    TARGETS ${_targets}
    EXPORT CoreTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    FILE_SET CXX_MODULES DESTINATION "${CMAKE_INSTALL_DATADIR}/cpp-core/modules"
    CXX_MODULES_BMI DESTINATION "${CMAKE_INSTALL_LIBDIR}/cpp-core/bmi/$<CONFIG>"
  )
endif()

install(
  EXPORT CoreTargets
  FILE cpp-core-targets.cmake
  NAMESPACE cpp-core::
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/cpp-core"
  CXX_MODULES_DIRECTORY
  cxx
)

# The package refuses a consumer with another C++ library.
include(cmake/cpp-core-library.cmake)
_cpp_core_find_library(_cpp_core_library)
if(NOT _cpp_core_library)
  message(FATAL_ERROR "The compiler uses neither libc++ nor libstdc++:\n${_cpp_core_library_log}")
endif()

configure_package_config_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/cpp-core-config.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/cpp-core-config.cmake"
  INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/cpp-core"
)

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/cpp-core-config-version.cmake"
  VERSION "${PROJECT_VERSION}"
  COMPATIBILITY ExactVersion
)

install(
  FILES
    "${CMAKE_CURRENT_BINARY_DIR}/cpp-core-config.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/cpp-core-config-version.cmake"
    cmake/cpp-core-library.cmake
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/cpp-core"
)
