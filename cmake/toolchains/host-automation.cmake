# Host toolchain for the automation component when gcc16 / clang-p2996 / vcpkg are absent.
# Required release builds still use cmake/toolchains/cpp-core.cmake.

include_guard(GLOBAL)

if(NOT CMAKE_CXX_COMPILER)
  if(DEFINED ENV{CPP_CORE_CXX} AND NOT "$ENV{CPP_CORE_CXX}" STREQUAL "")
    set(CMAKE_CXX_COMPILER "$ENV{CPP_CORE_CXX}")
  endif()
endif()
if(NOT CMAKE_C_COMPILER)
  if(DEFINED ENV{CPP_CORE_CC} AND NOT "$ENV{CPP_CORE_CC}" STREQUAL "")
    set(CMAKE_C_COMPILER "$ENV{CPP_CORE_CC}")
  endif()
endif()

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(DEFINED CPP_CORE_SANITIZER AND CPP_CORE_SANITIZER STREQUAL "asan")
  add_compile_options(
    -fsanitize=address,undefined
    -fno-omit-frame-pointer
    -fno-sanitize-recover=undefined
  )
  add_link_options(-fsanitize=address,undefined)
endif()
