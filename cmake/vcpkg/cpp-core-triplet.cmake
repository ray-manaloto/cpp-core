# The body every cpp-core vcpkg triplet in triplets/ shares. A triplet file sets four variables and
# includes this one:
#   CPP_CORE_TRIPLET_ARCH       arm64 | x64
#   CPP_CORE_TRIPLET_SYSTEM     Darwin | Linux
#   CPP_CORE_TRIPLET_COMPILER   gcc16 | p2996
#   CPP_CORE_TRIPLET_SANITIZER  none | asan | tsan
#
# vcpkg chain-loads our toolchain, so ports get the same compiler and standard library as the
# project (each port keeps its own C++ standard; see the toolchain). Hardening is not forwarded (it
# is ABI-compatible). The sanitizer is: ASan reports false container-overflow errors when a container
# crosses between instrumented and plain code, and TSan reports false data races on synchronization
# done inside uninstrumented library code.
#
# This file lives outside triplets/ because vcpkg treats every .cmake file in an overlay-triplets
# directory as a triplet.

foreach(_cpp_core_var ARCH SYSTEM COMPILER SANITIZER)
  if(NOT DEFINED CPP_CORE_TRIPLET_${_cpp_core_var})
    message(FATAL_ERROR "cpp-core triplet: CPP_CORE_TRIPLET_${_cpp_core_var} is not set")
  endif()
endforeach()

# Make-based ports such as OpenSSL take CC and CXX from the environment over the compiler vcpkg
# detected from our toolchain, so a shell that exports them would build those ports with another
# compiler. Clear them for the port build (the triplet runs inside it).
unset(ENV{CC})
unset(ENV{CXX})

set(VCPKG_TARGET_ARCHITECTURE ${CPP_CORE_TRIPLET_ARCH})
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME ${CPP_CORE_TRIPLET_SYSTEM})
if(CPP_CORE_TRIPLET_SYSTEM STREQUAL "Darwin")
  set(VCPKG_OSX_ARCHITECTURES ${CPP_CORE_TRIPLET_ARCH})
endif()

set(_cpp_core_toolchain "${CMAKE_CURRENT_LIST_DIR}/../toolchains/cpp-core.cmake")
set(VCPKG_CHAINLOAD_TOOLCHAIN_FILE "${_cpp_core_toolchain}")
set(
  VCPKG_CMAKE_CONFIGURE_OPTIONS
  -DCPP_CORE_COMPILER=${CPP_CORE_TRIPLET_COMPILER}
  -DCPP_CORE_SANITIZER=${CPP_CORE_TRIPLET_SANITIZER}
  -DCPP_CORE_HARDENING=none
  -DCPP_CORE_PORT_BUILD=ON
)
# Compilers chosen outside PATH (see the toolchain); passed through and part of the port hash.
set(VCPKG_ENV_PASSTHROUGH CPP_CORE_CXX CPP_CORE_CC)
# Rebuild every port when the toolchain or this file changes: vcpkg hashes the triplet file itself,
# not the files it includes.
set(VCPKG_HASH_ADDITIONAL_FILES "${_cpp_core_toolchain}" "${CMAKE_CURRENT_LIST_FILE}")
