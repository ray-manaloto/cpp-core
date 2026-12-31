# The modular libraries. Each library is a C++ module (see modules/<name>/<name>.cppm) and its
# namespace starts with com::rsm.
if("threads" IN_LIST CPP_CORE_COMPONENTS)
  add_subdirectory(threads)
endif()
if("logging" IN_LIST CPP_CORE_COMPONENTS)
  add_subdirectory(logging)
endif()
if("exec" IN_LIST CPP_CORE_COMPONENTS)
  add_subdirectory(exec)
endif()
