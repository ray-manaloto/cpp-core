# Stage, relocate, audit, and verify the selected cpp-core package from an isolated
# outside consumer project (positive run plus negative/optional controls).
#
# Usage:
#   cmake -DCPP_CORE_PRESET=gcc16-debug -P tests/consumer/check.cmake

cmake_minimum_required(VERSION 3.31)

set(
  _allowed_presets
  gcc16-debug
  gcc16-release
  gcc16-asan
  p2996-debug
  p2996-release
  p2996-asan
  p2996-tsan
  gcc16-exec-debug
  p2996-exec-debug
  gcc16-address-debug
  p2996-address-debug
  gcc16-mixed-debug
  p2996-mixed-debug
  gcc16-mixed-asan
  p2996-mixed-asan
  p2996-mixed-tsan
)
if(NOT DEFINED CPP_CORE_PRESET OR NOT CPP_CORE_PRESET IN_LIST _allowed_presets)
  message(
    FATAL_ERROR
    "CPP_CORE_PRESET must be one of: ${_allowed_presets} "
    "(got '${CPP_CORE_PRESET}')"
  )
endif()

get_filename_component(_repo_root "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
file(REAL_PATH "${_repo_root}" _repo_root_real)

set(_build_dir "${_repo_root}/build/${CPP_CORE_PRESET}")
set(_cache_file "${_build_dir}/CMakeCache.txt")
if(NOT EXISTS "${_cache_file}")
  message(
    FATAL_ERROR
    "Build directory '${_build_dir}' is missing CMakeCache.txt; run "
    "'cmake --workflow --preset ${CPP_CORE_PRESET}' first."
  )
endif()

# Run the consumers with the sanitizer options of the preset's own tests. A mixed preset inherits them.
string(REPLACE "-mixed-" "-" _options_preset "${CPP_CORE_PRESET}")
file(READ "${_repo_root}/cmake/presets/cpp-core.json" _presets)
string(JSON _count LENGTH "${_presets}" testPresets)
math(EXPR _last "${_count} - 1")
foreach(_i RANGE ${_last})
  string(JSON _name GET "${_presets}" testPresets ${_i} name)
  if(NOT _name STREQUAL _options_preset)
    continue()
  endif()
  string(JSON _count ERROR_VARIABLE _none LENGTH "${_presets}" testPresets ${_i} environment)
  if(_none)
    break()
  endif()
  math(EXPR _last "${_count} - 1")
  foreach(_j RANGE ${_last})
    string(JSON _key MEMBER "${_presets}" testPresets ${_i} environment ${_j})
    string(JSON _value GET "${_presets}" testPresets ${_i} environment "${_key}")
    string(REPLACE "\${sourceDir}" "${_repo_root}" _value "${_value}")
    set(ENV{${_key}} "${_value}")
  endforeach()
  break()
endforeach()
set(_expected_sanitizer none)
if(CPP_CORE_PRESET MATCHES "-([at]san)$")
  set(_expected_sanitizer "${CMAKE_MATCH_1}")
  string(TOUPPER "${CMAKE_MATCH_1}_OPTIONS" _key)
  if("$ENV{${_key}}" STREQUAL "")
    message(FATAL_ERROR "No ${_key} in the test preset ${CPP_CORE_PRESET}")
  endif()
endif()

# Read the authoritative project version from CMakeLists.txt.
file(READ "${_repo_root}/CMakeLists.txt" _root_cmakelists)
if(
  NOT
    _root_cmakelists
      MATCHES
      "project\\(cpp-core[ \t\r\n]+VERSION[ \t\r\n]+([0-9]+\\.[0-9]+\\.[0-9]+)"
)
  message(FATAL_ERROR "Could not parse project(cpp-core VERSION ...) from CMakeLists.txt")
endif()
set(_project_version "${CMAKE_MATCH_1}")

# Parse needed values from the producer's CMakeCache.txt.
file(STRINGS "${_cache_file}" _cache_lines)
function(_read_cache_var out_var key)
  set(_val "")
  foreach(_line IN LISTS _cache_lines)
    if(_line MATCHES "^${key}:[^=]+=(.*)$")
      set(_val "${CMAKE_MATCH_1}")
      break()
    endif()
  endforeach()
  set(${out_var} "${_val}" PARENT_SCOPE)
endfunction()

_read_cache_var(_cxx_compiler CMAKE_CXX_COMPILER)
_read_cache_var(_c_compiler CMAKE_C_COMPILER)
_read_cache_var(_build_type CMAKE_BUILD_TYPE)
_read_cache_var(_configured_components CPP_CORE_COMPONENTS)
_read_cache_var(_address_wait CPP_CORE_EXEC_ADDRESS_WAIT)
_read_cache_var(_sanitizer CPP_CORE_SANITIZER)
_read_cache_var(_native CPP_CORE_EXEC_NATIVE)
_read_cache_var(_vcpkg_triplet VCPKG_TARGET_TRIPLET)
_read_cache_var(_vcpkg_installed_dir VCPKG_INSTALLED_DIR)
_read_cache_var(_clang_scan_deps CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS)
_read_cache_var(_osx_sysroot CMAKE_OSX_SYSROOT)
_read_cache_var(_cm_major CMAKE_CACHE_MAJOR_VERSION)
_read_cache_var(_cm_minor CMAKE_CACHE_MINOR_VERSION)
_read_cache_var(_cm_patch CMAKE_CACHE_PATCH_VERSION)

# The package check can run without reconfiguring the producer. Check the flags it will reuse.
if(NOT _sanitizer STREQUAL _expected_sanitizer)
  message(
    FATAL_ERROR
    "${CPP_CORE_PRESET} expects CPP_CORE_SANITIZER=${_expected_sanitizer}, "
    "got '${_sanitizer}' in ${_cache_file}"
  )
endif()
set(_required_none "")
set(_required_asan address undefined)
set(_required_tsan thread)
function(_read_checked_flags out_var key)
  _read_cache_var(_flags ${key})
  separate_arguments(_args UNIX_COMMAND "${_flags}")
  set(_enabled "")
  foreach(_arg IN LISTS _args)
    if(_arg MATCHES "^-f(no-)?sanitize=(.+)$")
      string(REPLACE "," ";" _names "${CMAKE_MATCH_2}")
      if(CMAKE_MATCH_1 AND "all" IN_LIST _names)
        set(_enabled "")
      elseif(CMAKE_MATCH_1)
        list(REMOVE_ITEM _enabled ${_names})
      else()
        list(APPEND _enabled ${_names})
      endif()
    endif()
  endforeach()
  list(REMOVE_DUPLICATES _enabled)
  list(SORT _enabled)
  if(NOT _enabled STREQUAL _required_${_sanitizer})
    message(FATAL_ERROR "${CPP_CORE_PRESET} does not match ${key}='${_flags}' in ${_cache_file}")
  endif()
  set(${out_var} "${_flags}" PARENT_SCOPE)
endfunction()
_read_checked_flags(_cxx_flags CMAKE_CXX_FLAGS)
_read_checked_flags(_exe_linker_flags CMAKE_EXE_LINKER_FLAGS)

# The project toolchain sets CMAKE_CXX_COMPILER as a normal variable, so CMake records the
# resolved compiler and module scanner in CMakeFiles/<version>/CMakeCXXCompiler.cmake.
set(_compiler_file "")
if(
  NOT "${_cm_major}" STREQUAL ""
  AND NOT "${_cm_minor}" STREQUAL ""
  AND NOT "${_cm_patch}" STREQUAL ""
)
  set(
    _exact_compiler_file
    "${_build_dir}/CMakeFiles/${_cm_major}.${_cm_minor}.${_cm_patch}/CMakeCXXCompiler.cmake"
  )
  if(EXISTS "${_exact_compiler_file}")
    set(_compiler_file "${_exact_compiler_file}")
  endif()
endif()
if("${_compiler_file}" STREQUAL "")
  file(GLOB _compiler_files "${_build_dir}/CMakeFiles/*/CMakeCXXCompiler.cmake")
  if(_compiler_files)
    list(SORT _compiler_files COMPARE NATURAL)
    list(GET _compiler_files -1 _compiler_file)
  endif()
endif()
if(NOT "${_compiler_file}" STREQUAL "")
  file(STRINGS "${_compiler_file}" _compiler_lines)
  foreach(_line IN LISTS _compiler_lines)
    if(
      "${_cxx_compiler}" STREQUAL ""
      AND _line MATCHES "^set\\(CMAKE_CXX_COMPILER \"([^\"]+)\"\\)$"
    )
      set(_cxx_compiler "${CMAKE_MATCH_1}")
    endif()
    if(
      "${_clang_scan_deps}" STREQUAL ""
      AND _line MATCHES "^set\\(CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS \"([^\"]+)\"\\)$"
    )
      set(_clang_scan_deps "${CMAKE_MATCH_1}")
    endif()
  endforeach()
endif()

foreach(_req _cxx_compiler _build_type _vcpkg_triplet _vcpkg_installed_dir)
  if("${${_req}}" STREQUAL "")
    message(FATAL_ERROR "Missing ${_req} in ${_cache_file}")
  endif()
endforeach()

set(_triplet_root "${_vcpkg_installed_dir}/${_vcpkg_triplet}")
if(CPP_CORE_PRESET MATCHES "-(exec|address|mixed)-")
  set(_component exec)
  set(_dependency stdexec)
else()
  set(_component logging)
  set(_dependency quill)
endif()
set(_expected_components "${_component}")
if(CPP_CORE_PRESET MATCHES "-mixed-")
  set(_expected_components "logging;exec;threads")
endif()
if(NOT _configured_components STREQUAL _expected_components)
  message(
    FATAL_ERROR
    "Expected '${_expected_components}', got '${_configured_components}' in ${_cache_file}"
  )
endif()
if(NOT EXISTS "${_triplet_root}/share/${_dependency}/${_dependency}-config.cmake")
  message(FATAL_ERROR "Missing ${_dependency} in ${_triplet_root}")
endif()

# Create a fresh isolated scratch root outside the repository.
string(RANDOM LENGTH 8 ALPHABET "0123456789abcdef" _rand)
set(_scratch_root "/tmp/cpp-core-package-${CPP_CORE_PRESET}-${_rand}")
if(DEFINED ENV{TMPDIR} AND NOT "$ENV{TMPDIR}" STREQUAL "")
  set(_scratch_root "$ENV{TMPDIR}/cpp-core-package-${CPP_CORE_PRESET}-${_rand}")
endif()
file(MAKE_DIRECTORY "${_scratch_root}")
file(REAL_PATH "${_scratch_root}" _scratch_real)

set(_stage_orig "${_scratch_real}/stage-orig")
set(_stage_moved "${_scratch_real}/stage-moved")
set(_deps_dir "${_scratch_real}/deps")
set(_consumer_src "${_scratch_real}/consumer-src")
set(_empty_prefix "${_scratch_real}/empty-prefix")
file(MAKE_DIRECTORY "${_empty_prefix}")

function(_fail msg)
  if(NOT "$ENV{CPP_CORE_KEEP_STAGE}" STREQUAL "1" AND EXISTS "${_scratch_real}")
    file(REMOVE_RECURSE "${_scratch_real}")
  elseif(EXISTS "${_scratch_real}")
    set(msg "${msg}\n(scratch preserved at ${_scratch_real})")
  endif()
  message(FATAL_ERROR "${msg}")
endfunction()

# 1. Stage install into stage-orig (unsetting DESTDIR), then relocate to stage-moved.
message(STATUS "[audit:package:${CPP_CORE_PRESET}] staging install to ${_stage_orig}")
execute_process(
  COMMAND
    "${CMAKE_COMMAND}" -E env --unset=DESTDIR "${CMAKE_COMMAND}" --install "${_build_dir}" --prefix
    "${_stage_orig}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _out
  ERROR_VARIABLE _err
)
if(NOT _rc EQUAL 0)
  _fail("cmake --install failed (rc=${_rc}):\n${_out}\n${_err}")
endif()

file(RENAME "${_stage_orig}" "${_stage_moved}")
if(EXISTS "${_stage_orig}" OR NOT EXISTS "${_stage_moved}")
  _fail("Failed to relocate ${_stage_orig} -> ${_stage_moved}")
endif()

# 2. Verify installed layout: required artifacts exist, zero private headers, zero leaked paths.
set(_expected_config "")
foreach(_libdir lib lib64)
  if(EXISTS "${_stage_moved}/${_libdir}/cmake/cpp-core/cpp-core-config.cmake")
    set(_expected_config "${_stage_moved}/${_libdir}/cmake/cpp-core/cpp-core-config.cmake")
    set(_installed_libdir "${_libdir}")
    break()
  endif()
endforeach()
if("${_expected_config}" STREQUAL "")
  _fail("Installed cpp-core-config.cmake not found under ${_stage_moved}")
endif()

foreach(
  _rel
  "${_installed_libdir}/cmake/cpp-core/cpp-core-config-version.cmake"
  "${_installed_libdir}/cmake/cpp-core/cpp-core-targets.cmake"
  "${_installed_libdir}/libcpp-core-${_component}.a"
  "share/cpp-core/modules/${_component}.cppm"
)
  if(NOT EXISTS "${_stage_moved}/${_rel}")
    _fail("Missing expected installed file: ${_stage_moved}/${_rel}")
  endif()
endforeach()

file(GLOB_RECURSE _cxx_meta "${_stage_moved}/${_installed_libdir}/cmake/cpp-core/cxx/*.cmake")
if(NOT _cxx_meta)
  _fail("No exported C++ module metadata under ${_installed_libdir}/cmake/cpp-core/cxx")
endif()

file(GLOB_RECURSE _bmi_files "${_stage_moved}/${_installed_libdir}/cpp-core/bmi/${_build_type}/*")
if(NOT _bmi_files)
  _fail("No installed BMI files under ${_installed_libdir}/cpp-core/bmi/${_build_type}")
endif()

if(_component STREQUAL "exec")
  file(GLOB_RECURSE _headers RELATIVE "${_stage_moved}" "${_stage_moved}/include/*")
  if(NOT _headers STREQUAL "include/cpp-core/exec.hpp")
    _fail("Unexpected public header set: ${_headers}")
  endif()
elseif(EXISTS "${_stage_moved}/include")
  _fail("Private include directory was unexpectedly installed under ${_stage_moved}/include")
endif()

file(GLOB_RECURSE _all_installed LIST_DIRECTORIES false "${_stage_moved}/*")
file(REAL_PATH "${_build_dir}" _build_dir_real)
file(REAL_PATH "${_vcpkg_installed_dir}" _vcpkg_installed_real)
set(
  _forbidden_paths
  "${_repo_root}"
  "${_repo_root_real}"
  "${_build_dir}"
  "${_build_dir_real}"
  "${_stage_orig}"
  "${_vcpkg_installed_dir}"
  "${_vcpkg_installed_real}"
)
list(REMOVE_DUPLICATES _forbidden_paths)

set(
  _forbidden_cmake_tokens
  ${_forbidden_paths}
  "internal.hpp"
  "cib_quill.hpp"
  "quill_logger.hpp"
  "format.hpp"
  "include/cpp-core"
  "intel::cib"
  "intel-cib"
  "Boost::asio"
  "boost_asio"
  "boost-asio"
  "BOOST_ASIO"
  "glaze::glaze"
)
list(REMOVE_DUPLICATES _forbidden_cmake_tokens)

set(_scanned_files 0)
foreach(_path IN LISTS _all_installed)
  if(
    _path MATCHES "\\.(h|hpp|hxx|hh)$"
    AND
      NOT
        (_component STREQUAL "exec" AND _path STREQUAL "${_stage_moved}/include/cpp-core/exec.hpp")
  )
    _fail("Private header unexpectedly installed: ${_path}")
  endif()
  # Scan installed text only. Archives and BMIs can carry debug info.
  if(_path MATCHES "\\.(cmake|json)$")
    math(EXPR _scanned_files "${_scanned_files} + 1")
    file(READ "${_path}" _content)
    foreach(_tok IN LISTS _forbidden_cmake_tokens)
      if(NOT "${_tok}" STREQUAL "")
        string(FIND "${_content}" "${_tok}" _pos)
        if(NOT _pos EQUAL -1)
          _fail("Metadata leak scan failed: '${_tok}' found in ${_path}")
        endif()
      endif()
    endforeach()
    if(_content MATCHES "IMPORTED_CXX_MODULES_INCLUDE_DIRECTORIES[ \t]+\"[^\"]+\"")
      _fail("Metadata leak scan failed: non-empty IMPORTED_CXX_MODULES_INCLUDE_DIRECTORIES in ${_path}")
    endif()
  elseif(_path MATCHES "\\.(cppm|hpp)$")
    math(EXPR _scanned_files "${_scanned_files} + 1")
    file(READ "${_path}" _content)
    foreach(_tok IN LISTS _forbidden_paths)
      if(NOT "${_tok}" STREQUAL "")
        string(FIND "${_content}" "${_tok}" _pos)
        if(NOT _pos EQUAL -1)
          _fail("Public source path leak scan failed: '${_tok}' found in ${_path}")
        endif()
      endif()
    endforeach()
    if(_component STREQUAL "exec" AND _content MATCHES "(^|[^a-zA-Z0-9])[aA][sS][iI][oO]")
      _fail("Private engine name in public source: ${_path}")
    endif()
    if(_path MATCHES "\\.hpp$")
      continue()
    endif()
    if(_content MATCHES "(^|\n)[ \t]*#[ \t]*include([ \t<\"])")
      _fail("Installed module source unexpectedly contains an #include directive: ${_path}"
      )
    endif()
    if(_content MATCHES "(^|\n)[ \t]*#[ \t]*pragma[ \t]+once([ \t\r\n]|$)")
      _fail("Installed module source unexpectedly contains #pragma once: ${_path}"
      )
    endif()
  endif()
endforeach()
if(_scanned_files EQUAL 0)
  _fail("Metadata leak scan scanned zero files")
endif()
message(STATUS "[audit:package:${CPP_CORE_PRESET}] metadata scan clean (${_scanned_files} files)")

# 3. Copy only public dependencies and the consumer sources.
foreach(_part IN LISTS _expected_components)
  if(_part STREQUAL "threads")
    # Only the module and archive ship. The reader stays in the producer.
    file(COPY "${CMAKE_CURRENT_LIST_DIR}/../threads_test.cpp" DESTINATION "${_consumer_src}/suite")
    continue()
  endif()
  if(_part STREQUAL "exec")
    set(_dep stdexec)
  else()
    set(_dep quill)
  endif()
  file(COPY "${_triplet_root}/share/${_dep}" DESTINATION "${_deps_dir}/share")
  file(COPY "${_triplet_root}/include/${_dep}" DESTINATION "${_deps_dir}/include")
  file(COPY "${CMAKE_CURRENT_LIST_DIR}/installed_${_part}.cpp" DESTINATION "${_consumer_src}")
endforeach()
if(CPP_CORE_PRESET MATCHES "-mixed-")
  file(COPY "${CMAKE_CURRENT_LIST_DIR}/installed_both.cpp" DESTINATION "${_consumer_src}")
endif()
if(_component STREQUAL "exec")
  file(COPY "${CMAKE_CURRENT_LIST_DIR}/installed_exec_module.cpp" DESTINATION "${_consumer_src}")
  # Build the same tests from a fresh source tree against the moved package.
  file(COPY "${_triplet_root}/share/ut" DESTINATION "${_deps_dir}/share")
  file(COPY "${_triplet_root}/include/ut" DESTINATION "${_deps_dir}/include")
  file(
    COPY
      "${CMAKE_CURRENT_LIST_DIR}/../CMakeLists.txt"
      "${CMAKE_CURRENT_LIST_DIR}/../exec_test.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/../loop_test.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/../exec"
    DESTINATION "${_consumer_src}/suite"
  )
  file(
    COPY "${_triplet_root}/include/exec" "${_triplet_root}/include/stdexec_version_config.hpp"
    DESTINATION "${_deps_dir}/include"
  )
  # The package import validates both configurations even for header-only users.
  foreach(_dir lib debug/lib)
    file(COPY "${_triplet_root}/${_dir}/libparallel_scheduler.a" DESTINATION "${_deps_dir}/${_dir}")
  endforeach()
endif()
file(MAKE_DIRECTORY "${_consumer_src}")
file(COPY "${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt" DESTINATION "${_consumer_src}")

# Common isolated configure arguments (no producer toolchain, no env search paths, no registries).
set(
  _base_cmake_args
  -G
  Ninja
  "-DCMAKE_CXX_COMPILER=${_cxx_compiler}"
  "-DCMAKE_BUILD_TYPE=${_build_type}"
  "-DCMAKE_CXX_FLAGS=${_cxx_flags}"
  "-DCMAKE_EXE_LINKER_FLAGS=${_exe_linker_flags}"
  "-DCMAKE_PREFIX_PATH=${_deps_dir}"
  "-DCPP_CORE_REQUIRED_COMPONENTS=${_component}"
  -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF
  -DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF
  -DCMAKE_FIND_USE_PACKAGE_ROOT_PATH=OFF
  -DCMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH=OFF
)
if(_component STREQUAL "exec")
  # The installed suite compares this with what the moved archive can do.
  list(APPEND _base_cmake_args "-DCPP_CORE_EXEC_ADDRESS_WAIT=${_address_wait}")
  # Its allocation monitor needs the shared runtime of ThreadSanitizer.
  list(APPEND _base_cmake_args "-DCPP_CORE_SANITIZER=${_sanitizer}")
  # It leaves out a case that the native loop does not pass on macOS.
  list(APPEND _base_cmake_args "-DCPP_CORE_EXEC_NATIVE=${_native}")
endif()
if(NOT "${_c_compiler}" STREQUAL "")
  list(APPEND _base_cmake_args "-DCMAKE_C_COMPILER=${_c_compiler}")
endif()
if(NOT "${_clang_scan_deps}" STREQUAL "")
  list(APPEND _base_cmake_args "-DCMAKE_CXX_COMPILER_CLANG_SCAN_DEPS=${_clang_scan_deps}")
endif()
if(NOT "${_osx_sysroot}" STREQUAL "")
  list(APPEND _base_cmake_args "-DCMAKE_OSX_SYSROOT=${_osx_sysroot}")
endif()

# Strip inherited producer and package search env overrides inside consumer subprocesses, and the
# test filter, which would leave out cases.
set(
  _clean_env
  "${CMAKE_COMMAND}"
  -E
  env
  --unset=UT_RUN
  --unset=CMAKE_PROJECT_INCLUDE
  --unset=CMAKE_TOOLCHAIN_FILE
  --unset=VCPKG_ROOT
  --unset=CMAKE_PREFIX_PATH
  --unset=quill_DIR
  --unset=quill_ROOT
  --unset=QUILL_ROOT
  --unset=stdexec_DIR
  --unset=stdexec_ROOT
  --unset=cpp-core_DIR
  --unset=cpp-core_ROOT
)

function(_run_consumer_configure build_dir out_rc out_log)
  execute_process(
    COMMAND
      ${_clean_env} "${CMAKE_COMMAND}" -S "${_consumer_src}" -B "${build_dir}" ${_base_cmake_args}
      ${ARGN}
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _err
  )
  set(${out_rc} "${_rc}" PARENT_SCOPE)
  set(${out_log} "${_out}\n${_err}" PARENT_SCOPE)
endfunction()

function(_require_passed test_name output)
  if(NOT output MATCHES "Test +#[0-9]+: ${test_name} +[.]+ +Passed")
    _fail("Expected a passing installed test named ${test_name} in:\n${output}")
  endif()
  message(STATUS "[audit:package:${CPP_CORE_PRESET}] ${test_name} PASS")
endfunction()

# Respect tighter job limits when building all the installed suites.
set(_jobs 4)
set(_selection_jobs 3)
if("$ENV{CMAKE_BUILD_PARALLEL_LEVEL}" MATCHES "^[12]$")
  set(_jobs "$ENV{CMAKE_BUILD_PARALLEL_LEVEL}")
  set(_selection_jobs "${_jobs}")
endif()

# A combined installation must let a consumer use either component alone, or both in one program.
function(_check_selection required other dependency)
  foreach(_mode IN ITEMS unrequested unavailable available)
    set(_args "")
    if(NOT _mode STREQUAL "unrequested")
      list(APPEND _args "-DCPP_CORE_OPTIONAL_COMPONENTS=${other}")
    endif()
    if(NOT _mode STREQUAL "available")
      list(
        APPEND _args
        "-DCMAKE_DISABLE_FIND_PACKAGE_${dependency}=ON"
        "-DCPP_CORE_EXPECT_MISSING_OPTIONAL=${other}"
      )
    endif()
    set(_dir "${_scratch_real}/${required}-${_mode}")
    _run_consumer_configure(
      "${_dir}" _rc _log
      "-DCPP_CORE_STAGE=${_stage_moved}"
      "-DCPP_CORE_REQUESTED_VERSION=${_project_version}"
      "-DCPP_CORE_EXPECTED_CONFIG=${_expected_config}"
      "-DCPP_CORE_EXPECTED_DEPS_DIR=${_deps_dir}"
      "-DCPP_CORE_REQUIRED_COMPONENTS=${required}"
      ${_args}
    )
    if(NOT _rc EQUAL 0)
      _fail("Required ${required} with ${other} ${_mode} failed:\n${_log}")
    endif()
    set(_target "")
    if(_mode STREQUAL "unavailable")
      set(_target "installed-${required}")
    elseif(_mode STREQUAL "available" AND required STREQUAL "exec")
      set(_target installed-both)
    endif()
    if(_target)
      execute_process(
        COMMAND
          ${_clean_env} "${CMAKE_COMMAND}" --build "${_dir}" --target "${_target}" --parallel
          "${_selection_jobs}"
        RESULT_VARIABLE _rc
      )
      if(NOT _rc EQUAL 0)
        _fail("Could not build ${_target} with ${other} ${_mode}")
      endif()
      execute_process(
        COMMAND
          ${_clean_env} "${CMAKE_CTEST_COMMAND}" --test-dir "${_dir}" --no-tests=error
          --output-on-failure -R "^${_target}$"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err
      )
      if(NOT _rc EQUAL 0)
        _fail("Could not run ${_target} with ${other} ${_mode}:\n${_out}\n${_err}")
      endif()
      _require_passed("${_target}" "${_out}")
    endif()
    message(STATUS "[audit:package:${CPP_CORE_PRESET}] ${required} with ${other} ${_mode} PASS")
  endforeach()
endfunction()

if(CPP_CORE_PRESET MATCHES "-mixed-")
  _check_selection(exec logging quill)
  _check_selection(logging exec stdexec)
endif()

# 4. Positive outside consumer test.
set(_build_ok "${_scratch_real}/build-ok")
set(_required "${_component}")
if("threads" IN_LIST _expected_components)
  string(APPEND _required ",threads")
endif()
_run_consumer_configure(
  "${_build_ok}"
  _rc
  _log
  "-DCPP_CORE_STAGE=${_stage_moved}"
  "-DCPP_CORE_REQUESTED_VERSION=${_project_version}"
  "-DCPP_CORE_EXPECTED_CONFIG=${_expected_config}"
  "-DCPP_CORE_EXPECTED_DEPS_DIR=${_deps_dir}"
  "-DCPP_CORE_REQUIRED_COMPONENTS=${_required}"
)
if(NOT _rc EQUAL 0)
  _fail("Positive consumer configure failed (rc=${_rc}):\n${_log}")
endif()

if(NOT EXISTS "${_build_ok}/target_file.txt")
  _fail("Positive consumer did not generate target_file.txt")
endif()
file(READ "${_build_ok}/target_file.txt" _target_file)
string(STRIP "${_target_file}" _target_file)
file(REAL_PATH "${_target_file}" _target_file_real)
string(FIND "${_target_file_real}" "${_stage_moved}/" _in_stage)
if(NOT _in_stage EQUAL 0 OR NOT EXISTS "${_target_file_real}")
  _fail("Imported archive '${_target_file_real}' is missing or outside moved stage '${_stage_moved}'")
endif()

execute_process(
  COMMAND ${_clean_env} "${CMAKE_COMMAND}" --build "${_build_ok}" --parallel "${_jobs}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _out
  ERROR_VARIABLE _err
)
if(NOT _rc EQUAL 0)
  _fail("Positive consumer build failed (rc=${_rc}):\n${_out}\n${_err}")
endif()

execute_process(
  COMMAND
    ${_clean_env} "${CMAKE_CTEST_COMMAND}" --test-dir "${_build_ok}" --output-on-failure
    --no-tests=error
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _out
  ERROR_VARIABLE _err
)
if(NOT _rc EQUAL 0)
  _fail("Positive consumer ctest failed (rc=${_rc}):\n${_out}\n${_err}")
endif()
set(_expected_tests "installed-${_component}")
if(_component STREQUAL "exec")
  list(
    APPEND _expected_tests
    installed-exec-module
    cpp-core-exec-tests
    cpp-core-wake-tests
    cpp-core-loop-tests
  )
endif()
if("threads" IN_LIST _expected_components)
  list(APPEND _expected_tests cpp-core-threads-tests)
endif()
foreach(_test IN LISTS _expected_tests)
  _require_passed("${_test}" "${_out}")
endforeach()
message(
  STATUS
  "[audit:package:${CPP_CORE_PRESET}] positive consumer PASS (archive=${_target_file_real})"
)

# 5. Negative control 1: unavailable package in empty prefix.
_run_consumer_configure(
  "${_scratch_real}/build-neg-missing"
  _rc
  _log
  "-DCPP_CORE_STAGE=${_empty_prefix}"
  "-DCPP_CORE_REQUESTED_VERSION=${_project_version}"
)
if(
  _rc EQUAL 0
  OR
    NOT
      _log
        MATCHES
        "Could not find a package configuration file.*provided by (package )?\"cpp-core\""
)
  _fail("Negative control (unavailable package) failed to fail with expected diagnostic (rc=${_rc}):\n${_log}")
endif()
message(STATUS "[audit:package:${CPP_CORE_PRESET}] negative control (unavailable package) PASS")

# 6. Negative control 2: different exact version.
_run_consumer_configure(
  "${_scratch_real}/build-neg-version"
  _rc
  _log
  "-DCPP_CORE_STAGE=${_stage_moved}"
  "-DCPP_CORE_REQUESTED_VERSION=9.9.9"
)
string(FIND "${_log}" "version: ${_project_version}" _ver_pos)
if(_rc EQUAL 0 OR NOT _log MATCHES "requested version \"9\\.9\\.9\"" OR _ver_pos EQUAL -1)
  _fail("Negative control (wrong exact version) failed to fail with expected diagnostic (rc=${_rc}):\n${_log}")
endif()
message(STATUS "[audit:package:${CPP_CORE_PRESET}] negative control (wrong exact version) PASS")

# 7. Negative control 3: missing required component.
_run_consumer_configure(
  "${_scratch_real}/build-neg-req-comp"
  _rc
  _log
  "-DCPP_CORE_STAGE=${_stage_moved}"
  "-DCPP_CORE_REQUESTED_VERSION=${_project_version}"
  "-DCPP_CORE_REQUIRED_COMPONENTS=${_component},nonexistent"
)
if(_rc EQUAL 0 OR NOT _log MATCHES "Unsupported component: nonexistent")
  _fail("Negative control (missing required component) failed to fail with expected diagnostic (rc=${_rc}):\n${_log}")
endif()
message(
  STATUS
  "[audit:package:${CPP_CORE_PRESET}] negative control (missing required component) PASS"
)

# 8. Positive control 4: missing optional component allowed.
_run_consumer_configure(
  "${_scratch_real}/build-opt-comp"
  _rc
  _log
  "-DCPP_CORE_STAGE=${_stage_moved}"
  "-DCPP_CORE_REQUESTED_VERSION=${_project_version}"
  "-DCPP_CORE_REQUIRED_COMPONENTS=${_component}"
  "-DCPP_CORE_OPTIONAL_COMPONENTS=nonexistent"
  "-DCPP_CORE_EXPECT_MISSING_OPTIONAL=nonexistent"
  "-DCPP_CORE_EXPECTED_DEPS_DIR=${_deps_dir}"
)
if(NOT _rc EQUAL 0)
  _fail("Optional component control unexpectedly failed (rc=${_rc}):\n${_log}")
endif()
message(
  STATUS
  "[audit:package:${CPP_CORE_PRESET}] positive control (missing optional component allowed) PASS"
)

# A supported component is unavailable when its own dependency is absent.
_run_consumer_configure(
  "${_scratch_real}/build-optional-no-dep"
  _rc
  _log
  "-DCPP_CORE_STAGE=${_stage_moved}"
  "-DCPP_CORE_REQUESTED_VERSION=${_project_version}"
  "-DCPP_CORE_REQUIRED_COMPONENTS="
  "-DCPP_CORE_OPTIONAL_COMPONENTS=${_component}"
  "-DCPP_CORE_EXPECT_MISSING_OPTIONAL=${_component}"
  "-DCMAKE_DISABLE_FIND_PACKAGE_${_dependency}=ON"
)
if(NOT _rc EQUAL 0)
  _fail("Optional component without ${_dependency} broke package discovery:\n${_log}")
endif()
message(STATUS "[audit:package:${CPP_CORE_PRESET}] optional component without ${_dependency} PASS")

# 9. Negative control 5: the package comes from another compiler or uses another C++ library. Change
# the recorded one in a copy, because a CI job installs only its own compiler.
file(READ "${_expected_config}" _recorded)
if(_recorded MATCHES "set\\(_library \"libc[+][+]\"\\)")
  set(_other_library "libstdc++")
else()
  set(_other_library "libc++")
endif()
set(_other_compiler OtherCompiler)
foreach(_part IN ITEMS compiler library)
  set(_stage_foreign "${_scratch_real}/stage-other-${_part}")
  file(COPY "${_stage_moved}/" DESTINATION "${_stage_foreign}")
  string(REPLACE "${_stage_moved}" "${_stage_foreign}" _foreign_config "${_expected_config}")
  string(
    REGEX REPLACE "set\\(_${_part} \"[^\"]+\"\\)"
    "set(_${_part} \"${_other_${_part}}\")"
    _changed
    "${_recorded}"
  )
  if(_changed STREQUAL _recorded)
    _fail("The installed package does not record its ${_part}: ${_expected_config}")
  endif()
  file(WRITE "${_foreign_config}" "${_changed}")
  _run_consumer_configure(
    "${_scratch_real}/build-neg-${_part}"
    _rc
    _log
    "-DCPP_CORE_STAGE=${_stage_foreign}"
    "-DCPP_CORE_REQUESTED_VERSION=${_project_version}"
  )
  string(REGEX REPLACE "[ \n]+" " " _log_line "${_log}")
  string(FIND "${_log_line}" "${_other_${_part}}" _named)
  if(
    _rc EQUAL 0
    OR _named EQUAL -1
    OR NOT _log_line MATCHES "cpp-core was built with .* compiler does not match"
  )
    _fail("Negative control (other ${_part}) failed to fail with expected diagnostic (rc=${_rc}):\n${_log}")
  endif()
  message(STATUS "[audit:package:${CPP_CORE_PRESET}] negative control (other ${_part}) PASS")
endforeach()

# 10. The probe for the C++ library must accept flags that need C++26 before the project chooses a
# standard. An optional lookup with a compiler too old for C++26 must refuse the package and go on.
# The wrapper changes only the version that the compiler reports.
file(
  WRITE "${_scratch_real}/flags-src/CMakeLists.txt"
  [=[
cmake_minimum_required(VERSION 3.31)
project(cpp-core-global-flags LANGUAGES CXX)
string(APPEND CMAKE_CXX_FLAGS " -freflection")
include("${CPP_CORE_PROBE}")
_cpp_core_find_library(_library)
message(STATUS "probe result: [${_library}] ${_library_log}")
]=]
)
cmake_path(REPLACE_FILENAME _expected_config cpp-core-library.cmake OUTPUT_VARIABLE _probe)
execute_process(
  COMMAND
    ${_clean_env} "${CMAKE_COMMAND}" -S "${_scratch_real}/flags-src" -B
    "${_scratch_real}/build-flags" ${_base_cmake_args} "-DCPP_CORE_PROBE=${_probe}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _out
  ERROR_VARIABLE _err
)
if(NOT _rc EQUAL 0 OR NOT _out MATCHES "probe result: \\[lib(std)?c[+][+]\\]")
  _fail("The library probe failed with -freflection (rc=${_rc}):\n${_out}\n${_err}")
endif()
message(STATUS "[audit:package:${CPP_CORE_PRESET}] library probe with -freflection PASS")

set(_old_cxx "${_scratch_real}/old-cxx")
file(
  WRITE "${_old_cxx}"
  "#!/bin/sh\nexec \"${_cxx_compiler}\" -w -U__GNUC__ -D__GNUC__=10 -U__clang_major__ -D__clang_major__=10 \"$@\"\n"
)
file(CHMOD "${_old_cxx}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
file(
  WRITE "${_scratch_real}/old-src/CMakeLists.txt"
  [=[
cmake_minimum_required(VERSION 3.31)
project(cpp-core-old-compiler LANGUAGES CXX)
if("cxx_std_26" IN_LIST CMAKE_CXX_COMPILE_FEATURES)
  message(FATAL_ERROR "The wrapper still offers C++26")
endif()
find_package(cpp-core CONFIG QUIET PATHS "${CPP_CORE_STAGE}" NO_DEFAULT_PATH)
message(STATUS "optional lookup: found=[${cpp-core_FOUND}] ${cpp-core_NOT_FOUND_MESSAGE}")
]=]
)
execute_process(
  COMMAND
    ${_clean_env} "${CMAKE_COMMAND}" -S "${_scratch_real}/old-src" -B "${_scratch_real}/build-old"
    ${_base_cmake_args} "-DCMAKE_CXX_COMPILER=${_old_cxx}" "-DCPP_CORE_STAGE=${_stage_moved}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _out
  ERROR_VARIABLE _err
)
if(
  NOT _rc EQUAL 0
  OR NOT _out MATCHES "found=\\[(0|FALSE)\\] cpp-core was built with .* needs C[+][+]26"
)
  _fail("Optional lookup with a compiler without C++26 was not refused (rc=${_rc}):\n${_out}\n${_err}")
endif()
message(STATUS "[audit:package:${CPP_CORE_PRESET}] optional lookup without C++26 PASS")

# 11. Negative control 6: hide installed module source in a disposable copy of the moved prefix.
set(_stage_broken "${_scratch_real}/stage-broken-module")
file(COPY "${_stage_moved}/" DESTINATION "${_stage_broken}")
file(REMOVE "${_stage_broken}/share/cpp-core/modules/${_component}.cppm")
set(_build_broken "${_scratch_real}/build-neg-hidden-module")
_run_consumer_configure(
  "${_build_broken}"
  _rc
  _log
  "-DCPP_CORE_STAGE=${_stage_broken}"
  "-DCPP_CORE_REQUESTED_VERSION=${_project_version}"
)
if(_rc EQUAL 0)
  execute_process(
    COMMAND ${_clean_env} "${CMAKE_COMMAND}" --build "${_build_broken}" --parallel "${_jobs}"
    RESULT_VARIABLE _brc
    OUTPUT_VARIABLE _bout
    ERROR_VARIABLE _berr
  )
  set(_rc "${_brc}")
  set(_log "${_bout}\n${_berr}")
endif()
if(_rc EQUAL 0 OR NOT _log MATCHES "${_component}\\.cppm")
  _fail("Negative control (hidden installed module source) failed to fail citing ${_component}.cppm (rc=${_rc}):\n${_log}")
endif()
message(
  STATUS
  "[audit:package:${CPP_CORE_PRESET}] negative control (hidden installed module source) PASS"
)

if(NOT "$ENV{CPP_CORE_KEEP_STAGE}" STREQUAL "1")
  file(REMOVE_RECURSE "${_scratch_real}")
endif()

message(
  STATUS
  "[audit:package:${CPP_CORE_PRESET}] ALL CHECKS PASSED (version=${_project_version}, triplet=${_vcpkg_triplet}, build_type=${_build_type})"
)
