cmake_minimum_required(VERSION 3.31)

project(cpp-core-consumer LANGUAGES CXX)

set(CPP_CORE_STAGE "" CACHE PATH "Moved cpp-core installation prefix")
set(CPP_CORE_REQUESTED_VERSION "0.1.0" CACHE STRING "Exact cpp-core version to require")
set(CPP_CORE_REQUIRED_COMPONENTS "logging" CACHE STRING "Required cpp-core components")
set(CPP_CORE_OPTIONAL_COMPONENTS "" CACHE STRING "Optional cpp-core components")
set(CPP_CORE_EXPECT_MISSING_OPTIONAL "" CACHE STRING "Optional component expected to be absent")
set(CPP_CORE_EXPECTED_CONFIG "" CACHE FILEPATH "Canonical path expected for cpp-core_CONFIG")
set(CPP_CORE_EXPECTED_DEPS_DIR "" CACHE PATH "Prefix expected to provide the public dependency")

if(NOT CPP_CORE_STAGE)
  message(FATAL_ERROR "CPP_CORE_STAGE must be set to the moved cpp-core installation prefix")
endif()

string(REPLACE "," ";" _req_components "${CPP_CORE_REQUIRED_COMPONENTS}")
string(REPLACE "," ";" _opt_components "${CPP_CORE_OPTIONAL_COMPONENTS}")

find_package(
  cpp-core
  ${CPP_CORE_REQUESTED_VERSION}
  EXACT
  CONFIG
  REQUIRED
  COMPONENTS ${_req_components}
  OPTIONAL_COMPONENTS ${_opt_components}
  CONFIGS cpp-core-config.cmake
  PATHS "${CPP_CORE_STAGE}"
  NO_DEFAULT_PATH
)

if(CPP_CORE_EXPECTED_CONFIG)
  file(REAL_PATH "${cpp-core_CONFIG}" _found_config)
  file(REAL_PATH "${CPP_CORE_EXPECTED_CONFIG}" _expected_config)
  if(NOT _found_config STREQUAL _expected_config)
    message(
      FATAL_ERROR
      "cpp-core_CONFIG resolved to '${_found_config}', expected '${_expected_config}'"
    )
  endif()
endif()

if(CPP_CORE_EXPECT_MISSING_OPTIONAL)
  if(
    NOT DEFINED cpp-core_${CPP_CORE_EXPECT_MISSING_OPTIONAL}_FOUND
    OR cpp-core_${CPP_CORE_EXPECT_MISSING_OPTIONAL}_FOUND
  )
    message(
      FATAL_ERROR
      "Expected optional component '${CPP_CORE_EXPECT_MISSING_OPTIONAL}' to be unavailable"
    )
  endif()
  if(NOT _req_components)
    return()
  endif()
else()
  foreach(_optional IN LISTS _opt_components)
    if(NOT cpp-core_${_optional}_FOUND OR NOT TARGET cpp-core::${_optional})
      message(FATAL_ERROR "Expected optional component '${_optional}' to be available")
    endif()
  endforeach()
endif()

list(GET _req_components 0 _component)
if(_component STREQUAL "exec")
  set(_dependency stdexec)
else()
  set(_dependency quill)
endif()
if(CPP_CORE_EXPECTED_DEPS_DIR)
  if(NOT EXISTS "${${_dependency}_CONFIG}")
    message(FATAL_ERROR "Transitive ${_dependency}_CONFIG was not set to an existing file")
  endif()
  file(REAL_PATH "${${_dependency}_CONFIG}" _found_dependency)
  file(REAL_PATH "${CPP_CORE_EXPECTED_DEPS_DIR}" _expected_deps_real)
  string(FIND "${_found_dependency}" "${_expected_deps_real}/" _in_deps)
  if(NOT _in_deps EQUAL 0)
    message(
      FATAL_ERROR
      "${_dependency}_CONFIG resolved to '${_found_dependency}', outside '${_expected_deps_real}'"
    )
  endif()
endif()

if(NOT TARGET cpp-core::${_component})
  message(FATAL_ERROR "find_package(cpp-core) did not define TARGET cpp-core::${_component}")
endif()

enable_testing()

function(_add_consumer name source)
  add_executable(${name} ${source})
  set_target_properties(
    ${name}
    PROPERTIES CXX_STANDARD 26 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
  )
  target_compile_features(${name} PRIVATE cxx_std_26)
  target_link_libraries(${name} PRIVATE ${ARGN})
  add_test(NAME ${name} COMMAND ${name})
endfunction()

_add_consumer(installed-${_component} installed_${_component}.cpp cpp-core::${_component})
if(_component STREQUAL "exec")
  _add_consumer(installed-exec-module installed_exec_module.cpp cpp-core::exec)
  foreach(_target installed-exec installed-exec-module)
    target_compile_options(${_target} PRIVATE -fno-exceptions)
  endforeach()
  if("logging" IN_LIST _opt_components AND cpp-core_logging_FOUND)
    _add_consumer(installed-both installed_both.cpp cpp-core::logging cpp-core::exec)
    set_tests_properties(
      installed-both
      PROPERTIES
        PASS_REGULAR_EXPRESSION "installed components work together: calls=1"
        # CTest ignores the exit code here, so a report after that line would go unnoticed.
        FAIL_REGULAR_EXPRESSION "(WARNING|ERROR|SUMMARY): [A-Za-z]+Sanitizer|runtime error:"
    )
  endif()
endif()

file(
  GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/target_file.txt"
  CONTENT "$<TARGET_FILE:cpp-core::${_component}>\n"
)

if(_component STREQUAL "exec")
  set(CMAKE_CXX_EXTENSIONS OFF)
  add_subdirectory(suite)
endif()
