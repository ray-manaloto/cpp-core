# Stub used only by host-automation presets, which do not install vcpkg's ut.
# The logging, exec and threads tests are not built in those presets.
if(NOT TARGET ut::ut)
  add_library(ut::ut INTERFACE IMPORTED)
endif()
