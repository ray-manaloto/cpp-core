# vcpkg overlay ports

Libraries vcpkg does not ship, or that need a patch, go here as overlay ports
(one directory per port: `vcpkg.json` + `portfile.cmake`). A port in `ports/`
always wins over a vcpkg port of the same name, so never shadow a vcpkg port by
accident: a shadowed library stops following the baseline pinned in `vcpkg.json`.

The directory is referenced by `vcpkg-configuration.json` (`overlay-ports`).

## Boost.Asio

The `boost-asio` overlay tracks the [registry recipe at the project baseline](https://github.com/microsoft/vcpkg/tree/245d37306671ea67d8f313081a81aae8079f8916/ports/boost-asio).
It preserves the existing feature switches and adds `return-epoll-slot.patch`.
Boost.Asio 1.92.0 takes a descriptor slot before `epoll_ctl`. If registration
fails, the descriptor never becomes open, so closing it cannot return that slot.
The patch returns it on the error path and preserves the original error code.
The special handling of files that report `EPERM` stays intact.
The engine uses a private Asio version namespace. This keeps the linker from
selecting an unpatched inline definition from an application's own Asio headers.

When updating the baseline, try the registry port first. Remove this overlay
once the repeated registration failure test in [the loop suite](../tests/loop_test.cpp)
can still register a valid socket without allocating on both Linux compilers.
