find_package(stdexec CONFIG REQUIRED)

add_library(cpp-core-exec STATIC)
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
