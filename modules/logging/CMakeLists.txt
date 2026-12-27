# The logging library: the com.rsm.logging module.
#
# The tracked logging.cppm carries the public API; CMake assembles one self-contained module unit
# from `export module com.rsm.logging;`, the backend declarations in internal.hpp (inside an
# unexported `extern "C++"` block so linkage matches src/logging/quill_logger.cpp), the private
# formatter in format.hpp, and the public API. The assembled unit has no #include directives, so
# an installed consumer can compile it with no private headers installed.
set(_logging_internal_hpp "${PROJECT_SOURCE_DIR}/include/cpp-core/logging/internal.hpp")
set(_logging_format_hpp "${CMAKE_CURRENT_SOURCE_DIR}/format.hpp")
set(_logging_api_cppm "${CMAKE_CURRENT_SOURCE_DIR}/logging.cppm")

set_property(
  DIRECTORY
  APPEND
  PROPERTY
    CMAKE_CONFIGURE_DEPENDS
      "${_logging_internal_hpp}"
      "${_logging_format_hpp}"
      "${_logging_api_cppm}"
)

file(READ "${_logging_internal_hpp}" CPP_CORE_LOGGING_INTERNAL_BODY)
file(READ "${_logging_format_hpp}" CPP_CORE_LOGGING_FORMAT_BODY)
file(READ "${_logging_api_cppm}" CPP_CORE_LOGGING_API_BODY)

string(
  REGEX REPLACE "(^|\n)#pragma once[ \t]*(\r?\n|$)"
  "\\1"
  CPP_CORE_LOGGING_INTERNAL_BODY
  "${CPP_CORE_LOGGING_INTERNAL_BODY}"
)
string(
  REGEX REPLACE "(^|\n)#pragma once[ \t]*(\r?\n|$)"
  "\\1"
  CPP_CORE_LOGGING_FORMAT_BODY
  "${CPP_CORE_LOGGING_FORMAT_BODY}"
)

set(_logging_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(_logging_assembled_module "${_logging_generated_dir}/logging.cppm")
file(
  CONFIGURE
  OUTPUT "${_logging_assembled_module}"
  CONTENT
    "export module com.rsm.logging;\n\nextern \"C++\" {\n@CPP_CORE_LOGGING_INTERNAL_BODY@\n}\n\n@CPP_CORE_LOGGING_FORMAT_BODY@\n\n@CPP_CORE_LOGGING_API_BODY@\n"
  @ONLY
)

add_library(cpp-core-logging STATIC)
add_library(cpp-core::logging ALIAS cpp-core-logging)
set_target_properties(
  cpp-core-logging
  PROPERTIES EXPORT_NAME logging CPP_CORE_ASSEMBLED_MODULE "${_logging_assembled_module}"
)

target_compile_features(cpp-core-logging PUBLIC cxx_std_26)

target_sources(
  cpp-core-logging
  PUBLIC
    FILE_SET CXX_MODULES BASE_DIRS "${_logging_generated_dir}" FILES "${_logging_assembled_module}"
  PRIVATE "${PROJECT_SOURCE_DIR}/src/logging/quill_logger.cpp" format.hpp
)

target_include_directories(
  cpp-core-logging
  PRIVATE "$<BUILD_LOCAL_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
)
target_link_libraries(cpp-core-logging PRIVATE quill::quill)
