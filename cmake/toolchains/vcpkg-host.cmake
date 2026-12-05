# The presets' toolchain file. It picks the vcpkg triplet for this host, then hands over to vcpkg's
# own toolchain, which chain-loads cmake/toolchains/cpp-core.cmake (VCPKG_CHAINLOAD_TOOLCHAIN_FILE).
#
# The triplet is <arch>-<os>-<compiler>[-<sanitizer>], one of the files in triplets/:
#   arch       arm64 (Apple silicon, aarch64) or x64 (x86_64)
#   os         osx (macOS) or linux
#   compiler   CPP_CORE_COMPILER from the preset: gcc16 or p2996
#   sanitizer  CPP_CORE_SANITIZER from the preset, when it is asan or tsan
# So one preset set builds on the Mac (arm64-osx), in the pc container guest (x64-linux) and in a
# Linux container on Apple silicon (arm64-linux). Pass -DVCPKG_TARGET_TRIPLET=... to choose another.

include_guard(GLOBAL)

if(NOT DEFINED VCPKG_TARGET_TRIPLET)
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    set(_cpp_core_os osx)
  elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    set(_cpp_core_os linux)
  else()
    message(FATAL_ERROR "cpp-core has no vcpkg triplet for host system '${CMAKE_HOST_SYSTEM_NAME}'")
  endif()

  # macOS means Apple silicon: the only macOS triplets are arm64-osx-*, and CMake running under
  # Rosetta reports x86_64 even though the compilers target arm64.
  if(_cpp_core_os STREQUAL "osx")
    set(_cpp_core_arch arm64)
  elseif(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64|ARM64)$")
    set(_cpp_core_arch arm64)
  elseif(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    set(_cpp_core_arch x64)
  else()
    message(
      FATAL_ERROR
      "cpp-core has no vcpkg triplet for host processor '${CMAKE_HOST_SYSTEM_PROCESSOR}'"
    )
  endif()

  if(NOT DEFINED CPP_CORE_COMPILER)
    message(FATAL_ERROR "Set CPP_CORE_COMPILER (a preset does) so the vcpkg triplet can be chosen")
  endif()

  set(_cpp_core_triplet "${_cpp_core_arch}-${_cpp_core_os}-${CPP_CORE_COMPILER}")
  if(CPP_CORE_SANITIZER MATCHES "^(asan|tsan)$")
    string(APPEND _cpp_core_triplet "-${CPP_CORE_SANITIZER}")
  endif()
  if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/../../triplets/${_cpp_core_triplet}.cmake")
    message(FATAL_ERROR "cpp-core has no vcpkg triplet '${_cpp_core_triplet}' in triplets/")
  endif()
  set(VCPKG_TARGET_TRIPLET "${_cpp_core_triplet}" CACHE STRING "vcpkg target triplet")
endif()

# Resolve vcpkg's toolchain once and cache it, so a regeneration or a try_compile project that runs
# without VCPKG_ROOT in its environment still loads the same vcpkg installation.
if(NOT CPP_CORE_VCPKG_TOOLCHAIN)
  if(NOT DEFINED ENV{VCPKG_ROOT} OR "$ENV{VCPKG_ROOT}" STREQUAL "")
    message(
      FATAL_ERROR
      "VCPKG_ROOT is not set; it must name a vcpkg root with scripts/buildsystems"
    )
  endif()
  # A relative VCPKG_ROOT is taken from the source directory and stored absolute, so a later
  # regeneration from the build directory still finds it.
  get_filename_component(
    _cpp_core_vcpkg_root
    "$ENV{VCPKG_ROOT}"
    ABSOLUTE
    BASE_DIR "${CMAKE_SOURCE_DIR}"
  )
  set(
    CPP_CORE_VCPKG_TOOLCHAIN
    "${_cpp_core_vcpkg_root}/scripts/buildsystems/vcpkg.cmake"
    CACHE FILEPATH
    "vcpkg's toolchain file, resolved from VCPKG_ROOT at the first configure"
  )
endif()
if(NOT EXISTS "${CPP_CORE_VCPKG_TOOLCHAIN}")
  message(FATAL_ERROR "vcpkg toolchain not found: ${CPP_CORE_VCPKG_TOOLCHAIN}")
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES CPP_CORE_VCPKG_TOOLCHAIN)
include("${CPP_CORE_VCPKG_TOOLCHAIN}")
