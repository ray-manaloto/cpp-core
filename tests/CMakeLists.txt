# The tests. They use ut (https://github.com/stephenberry/ut), the same way glaze does.

# cpp-core-demo runs this file in script mode. PASS_REGULAR_EXPRESSION alone
# ignores the exit code and would accept any one of the four messages.
if(CMAKE_SCRIPT_MODE_FILE)
  execute_process(COMMAND "${demo}" OUTPUT_VARIABLE output COMMAND_ERROR_IS_FATAL ANY)
  foreach(
    expected
    IN
    ITEMS
      "LOG_INFO [^\r\n]*compile-time formatted: the answer is 42"
      "LOG_WARNING [^\r\n]*cib levels map onto quill levels: INFO -> Info, WARN -> Warning"
      "LOG_ERROR [^\r\n]*errors are logged too, at quill's Error level"
      "LOG_INFO [^\r\n]*cpp-core: C[+][+]26 static reflection OK [(]point has 2 data members[)]"
  )
    if(NOT output MATCHES "${expected}(\r?\n|$)")
      message(FATAL_ERROR "Missing demo output matching ${expected}\n${output}")
    endif()
  endforeach()
  return()
endif()

find_package(ut CONFIG REQUIRED)

if(TARGET cpp-core::threads)
  add_executable(cpp-core-threads-tests threads_test.cpp)
  target_compile_options(cpp-core-threads-tests PRIVATE -fno-exceptions)
  target_link_libraries(cpp-core-threads-tests PRIVATE cpp-core::threads ut::ut)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    foreach(
      _fn
      fopen
      fopen64
      pthread_getname_np
      pthread_setname_np
      pthread_setschedparam
      sched_getaffinity
      sched_getparam
      sched_getscheduler
      sched_setaffinity
    )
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
  if(CPP_CORE_EXEC_NATIVE)
    target_compile_definitions(cpp-core-loop-tests PRIVATE CPP_CORE_TEST_NATIVE=1)
  endif()
  if(DEFINED CPP_CORE_EXEC_ADDRESS_WAIT)
    target_compile_definitions(
      cpp-core-loop-tests
      PRIVATE "CPP_CORE_TEST_ADDRESS_WAIT=$<BOOL:${CPP_CORE_EXEC_ADDRESS_WAIT}>"
    )
  endif()
  if(APPLE AND CPP_CORE_EXEC_NATIVE)
    # The native loop still sleeps there (#133).
    target_compile_definitions(cpp-core-loop-tests PRIVATE CPP_CORE_TEST_IDLE_POLL_SLEEPS=1)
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
        getsockopt
        inotify_add_watch
        ioctl
        open
        poll
        pthread_create
        read
        realpath
        send
        sendto
        __realpath_chk
        sigaction
        socketpair
        write
    )
      target_link_options(cpp-core-loop-tests PRIVATE "LINKER:--wrap=${_fn}")
    endforeach()
  endif()

  # exec/wakes.hpp alone and first. Without a wake some of the other loop cases hang, and their time
  # limit would hide which wake was lost. The count also fails if a name here matches no case.
  set(
    _wakes
    "a job that ends while the owner sleeps in close releases it"
    "a job that ends while the owner sleeps in the loop wakes it"
    "a job wakes the sleeping helper"
    "a stop from another thread wakes the sleeping owner"
    "a publisher's bell wakes the sleeping owner"
    "a signal wakes the sleeping owner"
    "a child that exits wakes the sleeping owner"
  )
  list(LENGTH _wakes _count)
  list(JOIN _wakes "," _wakes)
  add_test(NAME cpp-core-wake-tests COMMAND cpp-core-loop-tests)
  set_tests_properties(
    cpp-core-wake-tests
    PROPERTIES
      ENVIRONMENT "UT_RUN=[${_wakes}]"
      PASS_REGULAR_EXPRESSION "tests: ${_count} [(]${_count} passed, 0 failed"
      # CTest ignores the exit code here, so a report after that line would go unnoticed.
      FAIL_REGULAR_EXPRESSION "(WARNING|ERROR|SUMMARY): [A-Za-z]+Sanitizer|runtime error:"
      TIMEOUT 40
  )

  add_test(NAME cpp-core-loop-tests COMMAND cpp-core-loop-tests)
  set_tests_properties(cpp-core-loop-tests PROPERTIES TIMEOUT 35)

  # The planted fault makes the standard clocks follow a wall clock that jumps. The loop must not notice.
  add_executable(cpp-core-clock-tests exec/clock_test.cpp)
  target_compile_definitions(cpp-core-clock-tests PRIVATE CPP_CORE_TEST_PLANT_WALL_CLOCK=1)
  target_link_libraries(cpp-core-clock-tests PRIVATE cpp-core::exec ut::ut)
  add_test(NAME cpp-core-clock-tests COMMAND cpp-core-clock-tests)
  set_tests_properties(cpp-core-clock-tests PROPERTIES TIMEOUT 35)
  if(TARGET cpp-core-exec AND NOT CPP_CORE_EXEC_NATIVE)
    # The other engine too, compiled for this test only.
    add_executable(
      cpp-core-native-clock-tests
      exec/clock_test.cpp
      ${PROJECT_SOURCE_DIR}/modules/exec/loop.cpp
    )
    target_compile_definitions(
      cpp-core-native-clock-tests
      PRIVATE CPP_CORE_TEST_PLANT_WALL_CLOCK=1 CPP_CORE_EXEC_NATIVE=1
    )
    target_link_libraries(cpp-core-native-clock-tests PRIVATE cpp-core::exec ut::ut)
    add_test(NAME cpp-core-native-clock-tests COMMAND cpp-core-native-clock-tests)
    set_tests_properties(cpp-core-native-clock-tests PROPERTIES TIMEOUT 35)
  endif()
  if(APPLE)
    # The same cases with the library's own clocks.
    add_library(cpp-core-wall-clock SHARED exec/wall_clock.cpp)
    target_compile_features(cpp-core-wall-clock PRIVATE cxx_std_26)
    add_executable(cpp-core-wall-clock-tests exec/clock_test.cpp)
    target_link_libraries(
      cpp-core-wall-clock-tests
      PRIVATE cpp-core::exec ut::ut cpp-core-wall-clock
    )
    add_test(NAME cpp-core-wall-clock-tests COMMAND cpp-core-wall-clock-tests)
    set_tests_properties(cpp-core-wall-clock-tests PROPERTIES TIMEOUT 35)
  endif()

  # The two files with a notification fence, compiled again with a header that reports each fence.
  # The linker then has no need for the library's own copies. An installed package has no sources.
  if(TARGET cpp-core-exec)
    set(
      _fenced
      ${PROJECT_SOURCE_DIR}/modules/exec/bell.cpp
      ${PROJECT_SOURCE_DIR}/modules/exec/loop.cpp
    )
    add_executable(cpp-core-fence-tests fence_test.cpp ${_fenced})
    target_link_libraries(cpp-core-fence-tests PRIVATE cpp-core::exec ut::ut)
    target_include_directories(cpp-core-fence-tests BEFORE PRIVATE exec/fences)
    foreach(_source IN LISTS _fenced)
      get_source_file_property(
        _definitions
        ${_source}
        TARGET_DIRECTORY cpp-core-exec
        COMPILE_DEFINITIONS
      )
      if(_definitions)
        set_source_files_properties(${_source} PROPERTIES COMPILE_DEFINITIONS "${_definitions}")
      endif()
    endforeach()
    if(NOT CPP_CORE_EXEC_NATIVE)
      find_package(boost_asio CONFIG REQUIRED)
      target_link_libraries(cpp-core-fence-tests PRIVATE Boost::asio)
    endif()
    add_test(NAME cpp-core-fence-tests COMMAND cpp-core-fence-tests)
  endif()
endif()

if(TARGET cpp-core::automation)
  add_executable(cpp-core-automation-tests automation/unit_tests.cpp)
  target_compile_features(cpp-core-automation-tests PRIVATE cxx_std_26)
  target_link_libraries(cpp-core-automation-tests PRIVATE cpp-core::automation)
  add_test(NAME cpp-core-automation-tests COMMAND cpp-core-automation-tests)

  add_executable(cpp-core-automation-parity automation/parity.cpp)
  target_compile_features(cpp-core-automation-parity PRIVATE cxx_std_26)
  target_link_libraries(cpp-core-automation-parity PRIVATE cpp-core::automation)
  add_test(
    NAME cpp-core-automation-parity
    COMMAND
      cpp-core-automation-parity "${CMAKE_CURRENT_SOURCE_DIR}/automation/originals"
      "$<TARGET_FILE:cpp-core-host-check>" "$<TARGET_FILE:cpp-core-link-private-patterns>"
      "$<TARGET_FILE:cpp-core-retry-download>" "$<TARGET_FILE:cpp-core-link-mise-fallback>"
  )

  add_executable(cpp-core-checkout-parity automation/checkout_parity.cpp)
  target_compile_features(cpp-core-checkout-parity PRIVATE cxx_std_26)
  target_link_libraries(cpp-core-checkout-parity PRIVATE cpp-core::automation)
  add_test(
    NAME cpp-core-checkout-parity
    COMMAND
      cpp-core-checkout-parity "${CMAKE_CURRENT_SOURCE_DIR}/automation/originals"
      "$<TARGET_FILE:cpp-core-shared-checkout>" "$<TARGET_FILE:cpp-core-project-checkout-ff>"
  )

  add_executable(cpp-core-helpers-parity automation/helpers_parity.cpp)
  target_compile_features(cpp-core-helpers-parity PRIVATE cxx_std_26)
  target_link_libraries(cpp-core-helpers-parity PRIVATE cpp-core::automation)
  add_test(
    NAME cpp-core-helpers-parity
    COMMAND
      cpp-core-helpers-parity "${CMAKE_CURRENT_SOURCE_DIR}/automation/originals"
      "$<TARGET_FILE:cpp-core-venv>" "$<TARGET_FILE:cpp-core-pc-host>"
      "$<TARGET_FILE:cpp-core-guest-run-flags>" "$<TARGET_FILE:cpp-core-apt-cache-url>"
      "$<TARGET_FILE:cpp-core-agentsview-bin>" "$<TARGET_FILE:cpp-core-secret-helpers>"
      "$<TARGET_FILE:cpp-core-guest-rc>" "$<TARGET_FILE:cpp-core-container-mise-rollback>"
      "$<TARGET_FILE:cpp-core-host-role>" "$<TARGET_FILE:cpp-core-guest-state>"
      "$<TARGET_FILE:cpp-core-pc-docker>" "$<TARGET_FILE:cpp-core-guest-state-check>"
      "$<TARGET_FILE:cpp-core-git-hooks-effective>" "$<TARGET_FILE:cpp-core-maintenance>"
      "$<TARGET_FILE:cpp-core-project-workspace>"
  )

  add_executable(cpp-core-libexec-parity automation/libexec_parity.cpp)
  target_compile_features(cpp-core-libexec-parity PRIVATE cxx_std_26)
  target_link_libraries(cpp-core-libexec-parity PRIVATE cpp-core::automation)
  add_test(
    NAME cpp-core-libexec-parity
    COMMAND
      cpp-core-libexec-parity "${CMAKE_CURRENT_SOURCE_DIR}/automation/originals/libexec"
      "$<TARGET_FILE:cpp-core-remote-legs-guest>"
      "$<TARGET_FILE:cpp-core-pr-draft-gh>"
      "$<TARGET_FILE:cpp-core-pr-ship-git>"
  )
endif()

if(NOT TARGET cpp-core-logging)
  return()
endif()

# The test code is an object library, so that the string catalog tooling can scan it for the
# messages that need a catalog ID (see cmake/catalog.cmake).
add_library(cpp-core-test-code OBJECT logging_test.cpp)
target_compile_features(cpp-core-test-code PRIVATE cxx_std_26)
target_include_directories(cpp-core-test-code PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(cpp-core-test-code PRIVATE cpp-core::logging quill::quill ut::ut)

add_executable(cpp-core-tests)
target_sources(cpp-core-tests PRIVATE $<TARGET_OBJECTS:cpp-core-test-code>)
target_link_libraries(cpp-core-tests PRIVATE cpp-core::logging cpp-core-catalog)

# Numeric inputs cannot reliably make snprintf fail. Wrap it only for the
# Linux debug tests, where the call is not replaced by a fortified builtin.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_BUILD_TYPE STREQUAL "Debug")
  target_compile_definitions(cpp-core-test-code PRIVATE CPP_CORE_WRAP_SNPRINTF=1)
  target_link_options(cpp-core-tests PRIVATE "LINKER:--wrap=snprintf")
endif()

add_test(NAME cpp-core-tests COMMAND cpp-core-tests)
add_test(
  NAME cpp-core-demo
  COMMAND "${CMAKE_COMMAND}" "-Ddemo=$<TARGET_FILE:cpp-core>" -P "${CMAKE_CURRENT_LIST_FILE}"
)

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
