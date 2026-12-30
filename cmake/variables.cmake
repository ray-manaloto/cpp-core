include(CMakeDependentOption)

# ---- Developer mode ----

# Developer mode enables targets and code paths in the CMake scripts that are only relevant for
# the developer(s) of cpp-core. Targets necessary to build the project must be provided
# unconditionally, so consumers can trivially build and package the project.
if(PROJECT_IS_TOP_LEVEL)
  cmake_dependent_option(
    cpp_core_DEVELOPER_MODE
    "Enable developer mode"
    ON
    "PROJECT_IS_TOP_LEVEL"
    OFF
  )
endif()

if(PROJECT_IS_TOP_LEVEL)
  option(CPP_CORE_XRAY "Instrument the application with LLVM XRay" OFF)
  if(CPP_CORE_XRAY)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CPP_CORE_COMPILER STREQUAL "p2996")
      message(FATAL_ERROR "The XRay profile requires clang-p2996 on Linux")
    endif()
    # Cover small functions in the demo as well as the logging implementation.
    add_compile_options(-fxray-instrument -fxray-instruction-threshold=1)
    add_link_options(-fxray-instrument)
  endif()
endif()

# ---- Warning guard ----

# target_include_directories with the SYSTEM modifier will request the compiler to omit warnings
# from the provided paths, if the compiler supports that. This is to provide a user experience
# similar to find_package when add_subdirectory or FetchContent is used to consume this project.
set(warning_guard "")
if(NOT PROJECT_IS_TOP_LEVEL)
  option(
    cpp_core_INCLUDES_WITH_SYSTEM
    "Use SYSTEM modifier for cpp-core's includes, disabling warnings"
    ON
  )
  mark_as_advanced(cpp_core_INCLUDES_WITH_SYSTEM)
  if(cpp_core_INCLUDES_WITH_SYSTEM)
    set(warning_guard SYSTEM)
  endif()
endif()

if(PROJECT_IS_TOP_LEVEL)
  option(CPP_CORE_BUILD_METRICS "Collect build timings for the complete CMake workflow" OFF)
  if(CPP_CORE_BUILD_METRICS)
    if(CMAKE_VERSION VERSION_LESS 4.5)
      message(FATAL_ERROR "Build metrics require CMake 4.5 or newer for process metrics")
    endif()
    # Index once so the test step cannot replace the compile and link records.
    cmake_instrumentation(
      API_VERSION 1
      DATA_VERSION 1.2
      HOOKS postCMakeWorkflow
      OPTIONS trace processMetrics compileTrace
    )
    add_compile_options("$<$<COMPILE_LANG_AND_ID:CXX,Clang>:-ftime-trace>")
  endif()
endif()
