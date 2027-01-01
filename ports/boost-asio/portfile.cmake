# Based on microsoft/vcpkg 245d37306671ea67d8f313081a81aae8079f8916, ports/boost-asio.
# See LICENSE.vcpkg and ports/README.md for the three runtime fixes.

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO boostorg/asio
    REF boost-${VERSION}
    SHA512 9660b986c164597d571c0acbf5b2de98f8c3876b748a7053c32ad04bfd5e2e6d2f216edeec9f92298522ea7004fd0911bfbc75e868fa9e22a949821dc7378442
    HEAD_REF master
    PATCHES
        0001-add-options.patch
        return-epoll-slot.patch
        signal-pipe-owner.patch
        kqueue-immediate.patch
)

set(FEATURE_OPTIONS "")
include("${CMAKE_CURRENT_LIST_DIR}/features.cmake")
boost_configure_and_install(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS ${FEATURE_OPTIONS}
)
