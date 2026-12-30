find_package(Threads REQUIRED)
find_package(glaze CONFIG REQUIRED)

add_library(cpp-core-threads STATIC threads.cpp)
add_library(cpp-core::threads ALIAS cpp-core-threads)
set_target_properties(cpp-core-threads PROPERTIES EXPORT_NAME threads)
target_compile_features(cpp-core-threads PUBLIC cxx_std_26)
target_compile_options(cpp-core-threads PRIVATE -fno-exceptions)
# The reflection fork does not always advertise its reflection feature macro.
target_compile_definitions(cpp-core-threads PRIVATE GLZ_REFLECTION26=1)
target_sources(cpp-core-threads PUBLIC FILE_SET CXX_MODULES FILES threads.cppm)
target_link_libraries(
  cpp-core-threads
  PRIVATE Threads::Threads "$<BUILD_LOCAL_INTERFACE:glaze::glaze>"
)
