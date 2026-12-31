find_package(stdexec CONFIG REQUIRED)

option(CPP_CORE_EXEC_NATIVE "Compare the native event loop with the default Asio engine" OFF)
option(CPP_CORE_EXEC_ADDRESS_WAIT "Enable shared queue waits on Linux or macOS 14.4+" OFF)
add_library(cpp-core-exec STATIC)
target_sources(cpp-core-exec PRIVATE loop.cpp bell.cpp address.cpp)
if(CPP_CORE_EXEC_ADDRESS_WAIT)
  set_source_files_properties(
    address.cpp
    PROPERTIES COMPILE_DEFINITIONS CPP_CORE_EXEC_ADDRESS_WAIT=1
  )
endif()
if(CPP_CORE_EXEC_NATIVE)
  set_source_files_properties(loop.cpp PROPERTIES COMPILE_DEFINITIONS CPP_CORE_EXEC_NATIVE=1)
else()
  find_package(boost_asio CONFIG REQUIRED)
  # Isolate the patched reactor from a consumer's own inline definitions.
  # Asio stores the header path of each error. Keep the build directory out of it.
  set_source_files_properties(
    loop.cpp
    PROPERTIES
      COMPILE_DEFINITIONS BOOST_ASIO_VERSION_NAMESPACE=cpp_core_exec_v1
      COMPILE_OPTIONS "-fmacro-prefix-map=${CMAKE_BINARY_DIR}/="
  )
  target_link_libraries(cpp-core-exec PRIVATE "$<BUILD_LOCAL_INTERFACE:Boost::asio>")
endif()
add_library(cpp-core::exec ALIAS cpp-core-exec)
set_target_properties(cpp-core-exec PROPERTIES EXPORT_NAME exec)
target_compile_features(cpp-core-exec PUBLIC cxx_std_26)
target_sources(cpp-core-exec PUBLIC FILE_SET CXX_MODULES FILES exec.cppm)
target_include_directories(
  cpp-core-exec
  INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
target_link_libraries(cpp-core-exec INTERFACE STDEXEC::stdexec)
install(FILES include/cpp-core/exec.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cpp-core")
