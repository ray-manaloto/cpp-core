# Report the C++ library that the compiler and CMAKE_CXX_FLAGS select: libc++, libstdc++ or an empty
# string, with the compiler's output in <out>_log. The build records the answer in the package, and
# the installed package asks again.
# A later add_compile_options(-stdlib=...) does not count: CMake chooses the standard library's
# module in project(), so a module consumer cannot build that way.
function(_cpp_core_find_library out)
  set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
  set(_macro_libc++ _LIBCPP_VERSION)
  set(_macro_libstdc++ __GLIBCXX__)
  foreach(_library IN ITEMS "libc++" "libstdc++")
    try_compile(
      _found
      SOURCE_FROM_CONTENT
        cpp-core-probe.cpp
        "#include <version>\n#ifndef ${_macro_${_library}}\n#error other C++ library\n#endif\n"
      NO_CACHE
      OUTPUT_VARIABLE _log
      CXX_STANDARD 26
      CXX_STANDARD_REQUIRED ON
    )
    if(_found)
      set(${out} "${_library}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
  set(${out}_log "${_log}" PARENT_SCOPE)
endfunction()
