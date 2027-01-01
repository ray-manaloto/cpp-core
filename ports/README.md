# vcpkg overlay ports

Libraries vcpkg does not ship, or that need a patch, go here as overlay ports
(one directory per port: `vcpkg.json` + `portfile.cmake`). A port in `ports/`
always wins over a vcpkg port of the same name, so never shadow a vcpkg port by
accident: a shadowed library stops following the baseline pinned in `vcpkg.json`.

The directory is referenced by `vcpkg-configuration.json` (`overlay-ports`).

## Boost.Asio

The `boost-asio` overlay tracks the [registry recipe at the project baseline](https://github.com/microsoft/vcpkg/tree/245d37306671ea67d8f313081a81aae8079f8916/ports/boost-asio).
It preserves the existing feature switches and applies three runtime fixes.

Boost.Asio 1.92.0 takes a descriptor slot before `epoll_ctl`. If registration
fails, the descriptor never becomes open, so closing it cannot return that slot.
`return-epoll-slot.patch` returns it on the error path and preserves the original error code.
The special handling of files that report `EPERM` stays intact.

After a fork, the inherited signal handler can write to the parent's notification
pipe before the child calls exec. `signal-pipe-owner.patch` records the process
that opened the pipe. Only that process can send a notification through the handler.
Opening a replacement pipe also updates the owner.

On macOS, `kevent` with a zero timeout puts the thread to sleep for about 12 microseconds
if nothing is ready. `kqueue-immediate.patch` calls `kevent64` with `KEVENT_FLAG_IMMEDIATE`
instead, which returns at once. A kqueue accepts only the kind of call it was first used with,
so the patch changes every call of the reactor. Apple's published kernel source has the flag
since [OS X 10.11](https://github.com/apple-oss-distributions/xnu/blob/xnu-3247.1.106/bsd/sys/event.h#L178).
The other tests pass without this patch. Only the case "an idle poll does not put its thread
to sleep" fails, and only on macOS.

The engine uses a private Asio version namespace. This keeps the linker from
selecting an unpatched inline definition from an application's own Asio headers.

When updating the baseline, try the registry port first. Remove each patch once
[the loop suite](../tests/loop_test.cpp) passes its regression without it on both
compilers. Check that repeated registration failures leave room for a valid socket
without allocating and that a child's signal cannot satisfy the parent's wait.

## Glaze

The `glaze` overlay keeps [the registry's 9.1.0 recipe](https://github.com/microsoft/vcpkg/tree/245d37306671ea67d8f313081a81aae8079f8916/ports/glaze),
including its Asio patch. Glaze opens a file and then looks up its size by path.
If a shorter file replaces the path in between, the reader can return a prefix
of the open file as a successful read. That can make a valid thread profile
fail to load with `bad_json` ([#153](https://github.com/ray-manaloto/cpp-core/issues/153)).
`read-open-file.patch` takes the size from the open file instead.

When updating the baseline, try the registry port without the overlay. Remove
the overlay when [the thread test](../tests/threads_test.cpp) sees the complete
old profile on the first load and the shorter replacement on the next load
with both compilers.

## stdexec

The [registry recipe](https://github.com/microsoft/vcpkg/tree/245d37306671ea67d8f313081a81aae8079f8916/ports/stdexec)
pins a snapshot that crashes GCC 16.2 on macOS when modules are enabled.
This overlay keeps the recipe's Asio, Taskflow and TBB patches and pins
[stdexec from 26 November](https://github.com/NVIDIA/stdexec/commit/f362c38950fda877b0221a05bd7df1a8636a52e8).
It includes [the fix for forward declarations of inline variables](https://github.com/NVIDIA/stdexec/pull/2473).

When mise updates `builtin-baseline`, check the registry's stdexec revision.
The overlay still takes priority. Once the baseline includes the fix, remove
`ports/stdexec` and run the exec and mixed presets and their installed consumers
on both compilers. Both GCC presets must pass on macOS.
