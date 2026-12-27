cmake_minimum_required(VERSION 3.31)

project(cpp-core-consumer LANGUAGES CXX)

set(CPP_CORE_STAGE "" CACHE PATH "Moved cpp-core installation prefix")
set(CPP_CORE_REQUESTED_VERSION "0.1.0" CACHE STRING "Exact cpp-core version to require")
set(CPP_CORE_REQUIRED_COMPONENTS "logging" CACHE STRING "Required cpp-core components")
set(CPP_CORE_OPTIONAL_COMPONENTS "" CACHE STRING "Optional cpp-core components")
set(CPP_CORE_EXPECT_MISSING_OPTIONAL "" CACHE STRING "Optional component expected to be absent")
set(CPP_CORE_EXPECTED_CONFIG "" CACHE FILEPATH "Canonical path expected for cpp-core_CONFIG")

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

if(NOT TARGET cpp-core::logging)
  message(FATAL_ERROR "find_package(cpp-core) did not define TARGET cpp-core::logging")
endif()

if(CPP_CORE_EXPECT_MISSING_OPTIONAL)
  if(cpp-core_${CPP_CORE_EXPECT_MISSING_OPTIONAL}_FOUND)
    message(
      FATAL_ERROR
      "Optional component '${CPP_CORE_EXPECT_MISSING_OPTIONAL}' was unexpectedly marked FOUND"
    )
  endif()
endif()

add_executable(installed-logging installed_logging.cpp)
set_target_properties(
  installed-logging
  PROPERTIES CXX_STANDARD 26 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
)
target_compile_features(installed-logging PRIVATE cxx_std_26)
target_link_libraries(installed-logging PRIVATE cpp-core::logging)

file(
  GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/target_file.txt"
  CONTENT "$<TARGET_FILE:cpp-core::logging>\n"
)

enable_testing()
add_test(NAME installed-logging COMMAND installed-logging)
