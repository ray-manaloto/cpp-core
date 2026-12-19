# vcpkg triplet x64-linux-gcc16-asan: x86-64 Linux (the pc container guest), ports built with the cpp-core toolchain and
# compiler gcc16, AddressSanitizer and UBSan (asan preset). The shared body and its reasons are in
# cmake/vcpkg/cpp-core-triplet.cmake; cmake/toolchains/vcpkg-host.cmake picks this triplet.
set(CPP_CORE_TRIPLET_ARCH x64)
set(CPP_CORE_TRIPLET_SYSTEM Linux)
set(CPP_CORE_TRIPLET_COMPILER gcc16)
set(CPP_CORE_TRIPLET_SANITIZER asan)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/vcpkg/cpp-core-triplet.cmake")
