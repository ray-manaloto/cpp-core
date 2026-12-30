# The tests. They use ut (https://github.com/stephenberry/ut), the same way glaze does.
find_package(ut CONFIG REQUIRED)

if(TARGET cpp-core::threads)
  add_executable(cpp-core-threads-tests threads_test.cpp)
  target_compile_options(cpp-core-threads-tests PRIVATE -fno-exceptions)
  target_link_libraries(cpp-core-threads-tests PRIVATE cpp-core::threads ut::ut)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    foreach(_fn pthread_getname_np pthread_setname_np sched_getaffinity sched_setaffinity)
      target_link_options(cpp-core-threads-tests PRIVATE "LINKER:--wrap=${_fn}")
    endforeach()
  endif()
  add_test(NAME cpp-core-threads-tests COMMAND cpp-core-threads-tests)
endif()

if(TARGET cpp-core::exec)
  add_executable(cpp-core-exec-tests exec_test.cpp)
  target_link_libraries(cpp-core-exec-tests PRIVATE cpp-core::exec ut::ut)
  add_test(NAME cpp-core-exec-tests COMMAND cpp-core-exec-tests)
  add_executable(cpp-core-loop-tests loop_test.cpp)
  target_link_libraries(cpp-core-loop-tests PRIVATE cpp-core::exec ut::ut)
  if(DEFINED CPP_CORE_EXEC_ADDRESS_WAIT)
    target_compile_definitions(
      cpp-core-loop-tests
      PRIVATE "CPP_CORE_TEST_ADDRESS_WAIT=$<BOOL:${CPP_CORE_EXEC_ADDRESS_WAIT}>"
    )
  endif()
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(CPP_CORE_SANITIZER STREQUAL "tsan" AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
      # The static TSan runtime defines the same new/delete symbols as the allocation monitor.
      target_link_options(cpp-core-loop-tests PRIVATE -shared-libsan -frtlib-add-rpath)
    endif()

    target_compile_definitions(cpp-core-loop-tests PRIVATE CPP_CORE_WRAP_CALLS=1)
    foreach(
      _fn
      IN
      ITEMS
        malloc
        calloc
        realloc
        aligned_alloc
        posix_memalign
        epoll_ctl
        inotify_add_watch
        open
        poll
        pthread_create
        read
        realpath
        send
        __realpath_chk
        sigaction
        socketpair
        write
    )
      target_link_options(cpp-core-loop-tests PRIVATE "LINKER:--wrap=${_fn}")
    endforeach()
  endif()

  add_test(NAME cpp-core-loop-tests COMMAND cpp-core-loop-tests)
  set_tests_properties(cpp-core-loop-tests PROPERTIES TIMEOUT 35)
endif()

if(NOT TARGET cpp-core-logging)
  return()
endif()

# The test code is an object library, so that the string catalog tooling can scan it for the
# messages that need a catalog ID (see cmake/catalog.cmake).
add_library(cpp-core-test-code OBJECT logging_test.cpp)
target_compile_features(cpp-core-test-code PRIVATE cxx_std_26)
target_link_libraries(cpp-core-test-code PRIVATE cpp-core::logging ut::ut)

add_executable(cpp-core-tests)
target_sources(cpp-core-tests PRIVATE $<TARGET_OBJECTS:cpp-core-test-code>)
target_link_libraries(cpp-core-tests PRIVATE cpp-core::logging cpp-core-catalog)

add_test(NAME cpp-core-tests COMMAND cpp-core-tests)

if(CPP_CORE_SANITIZER STREQUAL "rtsan")
  add_executable(cpp-core-realtime realtime.cpp)
  target_compile_features(cpp-core-realtime PRIVATE cxx_std_26)
  target_link_libraries(cpp-core-realtime PRIVATE cpp-core::logging ut::ut)
  add_test(NAME realtime-level COMMAND cpp-core-realtime)
  add_test(NAME realtime-must-detect COMMAND cpp-core-realtime --allocate)
  # A missing runtime, crash or arbitrary nonzero exit cannot satisfy this check.
  set_tests_properties(
    realtime-must-detect
    PROPERTIES
      PASS_REGULAR_EXPRESSION
        "RealtimeSanitizer: unsafe-library-call[\r\n]+Intercepted call to real-time unsafe function .malloc."
  )
endif()
