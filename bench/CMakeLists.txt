# Compares the two engines of the event loop (see README.md). Off by default. The presets that turn
# it on build in out/ and not in build/, because the header ceilings are measured over build/.
if(NOT TARGET cpp-core::exec)
  message(FATAL_ERROR "CPP_CORE_BENCHMARKS needs the exec component")
endif()

find_package(benchmark CONFIG REQUIRED)

add_executable(cpp-core-exec-bench exec_bench.cpp heap.cpp)
target_compile_features(cpp-core-exec-bench PRIVATE cxx_std_26)
target_include_directories(cpp-core-exec-bench PRIVATE "${PROJECT_SOURCE_DIR}")
target_link_libraries(cpp-core-exec-bench PRIVATE cpp-core::exec benchmark::benchmark)
target_compile_definitions(
  cpp-core-exec-bench
  PRIVATE
    "CPP_CORE_BENCH_ENGINE=\"$<IF:$<BOOL:${CPP_CORE_EXEC_NATIVE}>,native,asio>\""
    "CPP_CORE_BENCH_COMPILER=\"${CPP_CORE_COMPILER} ${CMAKE_CXX_COMPILER_VERSION}\""
)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  foreach(
    _fn
    IN
    ITEMS malloc calloc realloc aligned_alloc posix_memalign
  )
    target_link_options(cpp-core-exec-bench PRIVATE "LINKER:--wrap=${_fn}")
  endforeach()
endif()
