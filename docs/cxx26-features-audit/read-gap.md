# The read gap, closed

> **A dated record since 2026-12-31.** The rule that every library line has to be cited here is gone
> ([#135](https://github.com/ray-manaloto/cpp-core/issues/135)). The line numbers belong to commit
> `b7392b41c1392c5c62ee1ed5a291d200890420e9` and are not updated any more.

**Date:** 2026-11-13
**Status:** research. The reading is done. The build lane is still parked, so nothing here is
applied to the code.

**What this part is.** The measurement harness counts the library's source lines the audit has
read at line granularity - cited with a line number, not merely named as a file
(`scripts/measure.py`; the `audit.read_coverage_share` metric in
[measurements.md](measurements.md)). On 2026-11-12 that share was **0.633**: 895 of 1415 lines,
with **520 lines** read by nobody.

This part is the record of the pass that closed the gap. Every one of those 520 lines is listed
below, file by file, largest gap first, with what the lines say and what the reading found. The
pass found six things the audit had not seen, and each is recorded here and in the part it
belongs to:

1. **a new defect** - `DEF-7`, the catalog path's level mapping is inverted at both ends
   ([open-items.md](open-items.md));
2. **a missing function name** on the catalog path, which quill's `%(caller_function)` attribute
   would have shown;
3. **a dead assignment** in the formatter, which made a coverage-table row describe a branch that
   does nothing;
4. **a coverage table that said what to log but not what to assert** - four of the eight existing
   tests assert `expect(true)`;
5. **a counterexample to the audit's own module matrix** - the project's own test translation
   unit imports the module *and* includes six standard headers, and it builds;
6. **a misplaced section header** in the formatter, which names a function 59 lines away
   (`DEF-8`).

**The method.** Read the source, line by line, in the order the files are listed. Where a line
made a claim about a third-party library, the claim was checked against the installed header, and
the header is cited. Where a line was a claim about the standard, the standard is cited as the
other parts cite it. **No build, no compiler, no CMake, no test** - the lane is parked, and
anything that would need a compile is written down as an open item instead.

**The library is byte-identical to the baseline.** This pass moved the process, not the code.

## 1. What the gap was

| File | Lines | Read | Unread |
|---|---|---|---|
| `tests/logging_test.cpp` | 162 | 37 | 125 |
| `modules/logging/format.hpp` | 602 | 502 | 100 |
| `include/cpp-core/logging/cib_quill.hpp` | 171 | 105 | 66 |
| `modules/logging/logging.cppm` | 153 | 105 | 48 |
| `include/cpp-core/logging/internal.hpp` | 55 | 8 | 47 |
| `src/logging/quill_logger.cpp` | 169 | 124 | 45 |
| `src/reflection_demo.cpp` | 31 | 3 | 28 |
| `src/app.cpp` | 35 | 10 | 25 |
| `include/cpp-core/logging/quill_logger.hpp` | 20 | 0 | 20 |
| `src/main.cpp` | 17 | 1 | 16 |
| **total** | **1415** | **895** | **520** |

## 2. `tests/logging_test.cpp` - the suite

The gap was almost three quarters of the file, and it was the biggest gap in the project: the
audit knew what the tests *did* and had never read *how* they do it.

| Lines | What they say | What the reading found |
|---|---|---|
| `tests/logging_test.cpp:1-8` | the file's header comment: the tests use `ut` "the same way glaze does", and "the import comes first: an import declaration has to precede every other declaration of the translation unit" | the comment is about the **import**, not the includes - and the file then includes three standard headers after the import (`:11-14`). That is the shape the audit's matrix says fails on GCC 16 |
| `tests/logging_test.cpp:9-17` | `import com.rsm.logging;`, then `#include "ut/ut.hpp"` | the module is imported and `ut` is included **textually**. The installed `ut` 1.2.1 header includes six standard headers - `<concepts>`, `<cstdint>`, `<cstdlib>`, `<iostream>`, `<source_location>`, `<string_view>` - so this translation unit mixes an import with six standard headers. **It builds.** Part 18's matrix says that shape fails on GCC 16 (`import-std.md:188`); the project's own test file is the counterexample, and `MOD-11` is the open question that says so |
| `tests/logging_test.cpp:17-27` | `using namespace ut;`, the anonymous namespace, and the comment on the capture: "The sink writes to the stdout stream, so the capture redirects the file descriptor of stdout to a temporary file and puts it back afterwards" | the capture works at the **file-descriptor** level, not at the `std::cout` level, because quill's console sink writes to the C `stdout` stream |
| `tests/logging_test.cpp:48-79` | the rest of `stdout_capture` (the destructor, `ok()`, `contents()`), the end of the anonymous namespace, and the start of the `suite` | the destructor flushes stdout, restores the saved descriptor with `dup2` and closes it; `contents()` flushes, rewinds the temporary file and reads up to 4095 bytes into a stack buffer. The capture is **per-test and stack-allocated**, and it restores the descriptor in its destructor - so a test that fails an assertion still restores stdout |
| `tests/logging_test.cpp:90-99` | the test "the levels are ordered from the least to the most severe" | it asserts the **order** of the enum's values (`trace` < `debug` < `info` < `warning` < `error` < `critical`), and nothing else. It says nothing about what those levels *do* |
| `tests/logging_test.cpp:107-176` | the six remaining tests and `int main() {}` | **four of the six assert `expect(true)`** - "logging a message does not throw" (`:105`), "a message can be logged with every kind of value" (`:119`), "a message that is already formatted can be logged" (`:126`) and "the format string is checked at compile time" (`:133`). The two source-location tests do assert (`:151`, `:171`), and the level round-trip test does (`:82-83`, `:87-88`). `int main() {}` at `:176` is empty, because `ut`'s own `main` is not used: the suite is a global object |

**What this means.** The suite proves the library **does not throw** and that the source location
is **right**. It proves nothing about what any message says. Six of the eight tests would pass
against a logger that discarded every message it was given.

That is the gap part 7 (the coverage plan) had to close, and it is why the plan's table now says
what each test must **assert**, not merely what it must log.

## 3. `modules/logging/format.hpp` - the module's private formatter

| Lines | What they say | What the reading found |
|---|---|---|
| `format.hpp:1-4` | the opening comment: "the module-private formatting helpers of the logging module" | the file is **private by construction**, not by convention - CMake assembles it into the module purview (`modules/logging/logging.cppm:30-37`, `modules/logging/CMakeLists.txt:39-47`), so nothing outside the module can reach it |
| `format.hpp:8-22` | the rest of the header comment (the format follows the shape of `std::format`; the supported specifications are `[[fill]align][sign][#][0][width][.precision][type]`), `#pragma once`, the namespace opening, and the type-traits section header | the comment states the **structure**, and part 13 shows it implements the **specification** loosely. The list of supported specifications is the grammar the parser actually accepts |
| `format.hpp:151-153` | `is_signed_v` - `T(-1) < T(0)` - and the blank line after it | the unsigned wrap-around makes this false for an unsigned type, which is why the smallest value's negation is done in unsigned arithmetic later (`format.hpp:418-421`) - and why the test "a negative integer" is the one that exercises it |
| `format.hpp:154-174` | the three concepts: `convertible_to`, `string_like` (a `c_str()` and a `size()`), `self_formatting` (a `format_to(buffer, capacity)` member), and the blank line after them | `string_like` is how `std::string` and `std::string_view` are formatted **without naming them** - the module's interface may not name standard-library types, so it recognises them by shape instead. `self_formatting` is the extension point the project has no user of |
| `format.hpp:175-202` | `forward` (the two overloads) and `field_spec` - the nine members of a parsed specification: `fill`, `align`, `sign`, `alternate`, `zero_pad`, `width`, `precision`, `type`, `default_align` - and the blank line after them | `default_align` is the interesting one: it is the **type-dependent** default alignment (`<` for strings and `bool`, `>` for numbers), and it is the reason the parser can be type-agnostic while the output still matches the standard's Table 104 |
| `format.hpp:206` | the blank line before `message_buffer` | - |
| `format.hpp:261-272` | the blank line, the scanner's section comment and `scan_result` - `fields`, `max_index`, `valid`, `manual_index` | the scanner is a `consteval` function, so it produces no runtime arcs. `manual_index` is the flag that rejects mixing automatic and manual indexing (`format.hpp:331-334`) |
| `format.hpp:351-357` | the blank line, the comment before the value formatters, and `copy_text`'s signature | `copy_text` is the only place a string is copied, and it is where both the precision branch and the capacity branch live |
| `format.hpp:370-385` | the blank line, `string_length` (a null-terminated string) and `digit_char` (two 16-entry digit tables) | `digit_char`'s tables are `constexpr char[]` inside the function, so the uppercase table is a **separate 17-byte object** from the lowercase one; `format.hpp:383-384` is the coverage row that logs `"{:X}"` |
| `format.hpp:386` | the blank line before `format_integer` | - |
| `format.hpp:481` | the blank line before `format_value` | the comment is at `format.hpp:482-483` |
| `format.hpp:531-539` | the blank line, then `argument_value` - "the address of the argument itself. The formatter knows the type of the argument, so it reads the object at that address - an array is read as an array, not as a pointer" | this is the type-erasure mechanism the whole formatter rests on: the pack is flattened into two parallel arrays, a function pointer per type and the address of each argument (`format.hpp:610-613`) |
| `format.hpp:540-544` | the blank line, the section header "The formatter of a whole message" - and then the comment "Parses a format specification" | **the section header is misplaced.** It heads `parse_spec`, not `format_message`; `format_message` is at `format.hpp:604-605`. A **sixth** finding, and the smallest one - it is `DEF-8` |
| `format.hpp:585-602` | `append_escaped` - the unescaping of `{{` and `}}` | this is the **only** place the escapes are handled for a message with no arguments; the field loop handles its own (`format.hpp:620-623`, `:660-663`). Two copies of the same rule, in two functions |
| `format.hpp:674-675` | the closing namespace | - |

**The dead assignment.** `format.hpp:458-460` clamps a `total` that is never read again:

```cpp
if (total >= capacity) {
  total = capacity - 1U;
}
```

`total` is not used after this - the writes are bounded by the `at < capacity` guards at
`format.hpp:463`, `:466` and `:469` instead. So the "truncation at the capacity" branch
computes a length and throws it away. Part 7's coverage table listed it as a branch to cover;
the reading says it is a **no-op**, and the test that covers the real behaviour is "log a very
wide integer", which exercises the `at < capacity` guards.

## 4. `include/cpp-core/logging/cib_quill.hpp` - the catalog path

| Lines | What they say | What the reading found |
|---|---|---|
| `cib_quill.hpp:1-34` | the file's header comment: the two parts of cib's logging, the "binary loggers" model, and the ODR note ("every translation unit that logs must see the same specialization of `logging::config<>`") | the ODR note is the reason the header defines `logging::config<>` as an explicit specialization (`cib_quill.hpp:202-205`) rather than leaving it to the application to pick |
| `cib_quill.hpp:49-53` | the namespace opening and the comment on `level_of` | - |
| `cib_quill.hpp:62-65` | the blank line, and the comment on `decay_enum_value` - "fmt (and therefore quill) cannot format a scoped enum that has no formatter of its own" | this is the reason the catalog path decays its one project type to its underlying integer, and the reason a custom formatter is written for `fmt` only |
| `cib_quill.hpp:74-76` | the blank line, and the comment that begins the level mapping: "cib's levels follow the MIPI Sys-T severity scale (0 = most severe, 7 = most verbose); quill's scale runs the other way (higher = more severe). This mapping preserves the relative order" | **the comment is wrong, and so is the mapping.** It is the finding `DEF-7` |
| `cib_quill.hpp:103-124` | `string_type`, `message_type_t` - the catalog's string and message types | the format string becomes **part of the message's type**, so the string data never reaches the payload; the catalog tooling assigns an ID to each distinct type (`sc::undefined<sc::args<Args...>, -1, ...>`) |
| `cib_quill.hpp:136-147` | `module_type_t` and the comment on `quill_config` | the module name is kept in a `static constexpr` so that the characters have static storage duration - "a string_view of a temporary would not be a constant expression" |
| `cib_quill.hpp:197-205` | the closing namespace, the ODR comment, and the `logging::config<>` specialization | - |

### 4.1 `DEF-7` - the level mapping is inverted at both ends

The mapping is at `cib_quill.hpp:81-102`. The two scales are:

| | The scale | Where |
|---|---|---|
| cib | `MAX = 0` (most severe) … `TRACE = 7` (least severe) | `log/level.hpp:8-17` |
| quill | `TraceL3` (least severe) … `Critical` (most severe) | `quill/core/LogLevel.h:26-44` |

The mapping sends cib's **most severe** level to quill's **least severe** one, and cib's **least
severe** level to quill's second-least severe one:

| cib | quill | Severity, on quill's scale |
|---|---|---|
| `MAX` | `TraceL3` | **least severe** - the bottom of the whole scale |
| `FATAL` | `Critical` | **most severe** - the top of the whole scale |
| `ERROR` | `Error` | severe |
| `WARN` | `Warning` | - |
| `INFO` | `Info` | - |
| `USER1` | `Debug` | - |
| `USER2` | `TraceL1` | - |
| `TRACE` | `TraceL2` | second least severe |

The comment above the mapping prints the two scales side by side and says the mapping "preserves
the relative order" (`cib_quill.hpp:75-80`). Its own table puts quill's order as
`TrL3 Crit Error Warn Info Debug TrL1 TrL2` - that is, it treats `TrL3` as quill's most severe
level. Quill says the opposite: "TraceL3 is the most detailed trace level", and `Critical` is the
top of the scale (`quill/core/LogLevel.h:26-44`).

**What it costs.** The sink drops anything less severe than its threshold
(`quill/sinks/Sink.h:204`: `if (log_level < _log_level.load(...)) return false;`). With a sink at
`Error`, a `MAX` message is **dropped** and a `FATAL` message is **kept** - the exact opposite of
the intent. The two ends of the scale are swapped.

**Reachability.** `CIB_LOG_WITH_LEVEL(logging::level::MAX, ...)` reaches it
(`log/log.hpp:66-69`). The project never logs at `MAX` - the three calls in `src/app.cpp:29-33`
are `CIB_INFO`, `CIB_WARN` and `CIB_ERROR` - so **nothing misbehaves today**. It is a latent
defect, and it is one line of mapping to get wrong.

**Why it is not a one-line fix.** quill has exactly one level more severe than `Error`
(`Critical`), so eight cib levels cannot map one-to-one onto quill's ten; the mapping has to
decide which cib levels share a quill level, and the two ends are where it goes wrong. The fix
belongs with `DEF-1` (the level filter does not work at all) and with the level table in part 2.

### 4.2 The catalog path carries no function name

`quill::Logger::log_statement_runtime_metadata` takes the function name as its **fourth**
parameter (`quill/Logger.h:427-433`):

```cpp
log_statement_runtime_metadata(MacroMetadata const* macro_metadata, char const* fmt,
                                char const* file_path, char const* function_name,
                                char const* tags, uint32_t line_number, LogLevel log_level, ...)
```

The module path passes the real one (`src/logging/quill_logger.cpp:125-127`: `file, function`).
The catalog path passes an **empty string** (`cib_quill.hpp:189-192`: `file, ""`).

**The cause is upstream.** cib's `CIB_LOG` hands the customization point only the file and the
line (`log/log.hpp:63-64`):

```cpp
#define CIB_LOG(...) \
    logging::log<cib_log_env_t>(__FILE__, __LINE__, STDX_CT_FORMAT(__VA_ARGS__))
```

There is no function name in the interface, so there is none to pass. **No visible effect today**

- the project's pattern prints `%(short_source_location)`, not `%(caller_function)` - but quill's
`%(caller_function)` attribute would show the module path's function and nothing at all for the
catalog path. Part 6's option (e) (`std::source_location::current()`) is the way to fix it, and
part 2's `MAC-1` is the open question about whether it works through cib's template.

## 5. `include/cpp-core/logging/internal.hpp` - the standard-library-free bridge

| Lines | What they say | What the reading found |
|---|---|---|
| `internal.hpp:1-2` | the opening comment: "the interface between the logging module and its implementation" | the header is **the boundary**. Everything on one side of it is standard-library-free, and everything on the other side is free |
| `internal.hpp:3-58` | the two compiler errors the rule avoids, the six integer level constants (`:25-30`), the six function declarations (`start_logger`, `flush_logger`, `set_log_level`, `get_log_level`, `emit`, `format_double`) and their comments | **the header includes nothing at all** - no `#include`, not even a standard one. That is what makes it safe to put in the module's global module fragment, and it is why the module's global fragment contributes no standard headers to the importing translation unit |
| `internal.hpp:59-60` | the closing namespace | - |

**The levels are plain integers** (`:22-27`), 0 to 5, from `trace_level` to `critical_level`. The
module's own `level` enum lives in the module's purview, so this interface - which is in the
global module - cannot name it; it uses `int` instead, and the module casts in both directions
(`logging.cppm:101`, `:104-106`).

**`emit` takes plain values** (`:46-47`): the level as an `int`, the file and the function as
`char const*`, the line as an `unsigned`. The comment explains why the pointers are safe: "The
file and the function name are string literals with static storage duration (they come from
`__builtin_FILE()` and `__builtin_FUNCTION()`), so they outlive the call." That is the whole
reason the module can pass a source location without naming `std::source_location`.

**`format_double` is on the other side of the boundary** (`:52-53`) - it takes a `double` and a
`char*` and returns a length. It is a plain function, not a template, so it lives in the
implementation translation unit and the module calls it through this declaration.

## 6. `modules/logging/logging.cppm` - the module interface

| Lines | What they say | What the reading found |
|---|---|---|
| `logging.cppm:1-8` | the module's header comment: the usage (`import com.rsm.logging;` then `com::rsm::logging::info(...)`) | - |
| `logging.cppm:23-29` | the end of the header comment (the catalog path) and the blank line after it | explains how the `CIB_*` catalog path differs from the module path (`cib_quill.hpp`) |
| `logging.cppm:30-37` | the assembly comment pointing to `modules/logging/CMakeLists.txt` | CMake assembles the compiled and installed module unit from `export module com.rsm.logging;`, `include/cpp-core/logging/internal.hpp` (inside an unexported `extern "C++"` block so linkage matches `src/logging/quill_logger.cpp`), `modules/logging/format.hpp` (in the module purview), and the tracked public API (`modules/logging/CMakeLists.txt:39-47`). Because `internal.hpp` includes nothing and the assembled unit carries no `#include` directives, an installed consumer compiles it without private headers or producer include paths |
| `logging.cppm:38-50` | `export namespace com::rsm::logging {` and the `level` enum | the enum is `unsigned char` with six values, `trace = 0` to `critical = 5` - the same order as the integer constants in `internal.hpp` |
| `logging.cppm:54-64` | the comment on `format_string`: the `consteval` constructor, the source location, and "That is how the module path gets a source location without a macro" | the comment says a macro "cannot be used because a macro defined in this module's global module fragment is not visible in the importing translation units (clang and GCC both drop it)". The default-argument idiom is the whole trick |
| `logging.cppm:67-70` | the comment on the template parameter: each argument is wrapped in a `type_identity` "so that the format string is not used to deduce them" | this is why `format_string<detail::type_identity_t<Args>...>` can be a parameter of `log` without the format string participating in deduction |
| `logging.cppm:93-95` | the `setup` declaration and its comment | the module's whole public surface is a thin forwarding layer: `setup`, `flush`, `set_level`, `current_level`, `log_raw`, `log` and the six level-named wrappers |
| `logging.cppm:175-176` | the closing namespace | - |

**What this settles.** The module interface is **19 lines of interface and 9 of declarations**, and
it reaches the implementation through six plain declarations in a header that includes nothing.
The audit's rule - "the module interface stays free of the C++ standard library" - is not a
convention; it is a property of `internal.hpp` having no `#include` in it.

## 7. `include/cpp-core/logging/quill_logger.hpp` - the one declaration the catalog path needs

| Lines | What they say | What the reading found |
|---|---|---|
| `quill_logger.hpp:1-22` | the whole header: the comment that says "This header is used by the `CIB_*` macro path (cpp-core/logging/cib_quill.hpp), which calls quill's templated API directly", and the one declaration, `auto quill_logger() -> quill::Logger *;` | the header is **20 lines and declares one function**. The module path does not use it - the module reaches the implementation through `internal.hpp`. The catalog path does use it, because the catalog path is allowed to name quill |

**And it is not standard-library-free** - it includes `<quill/Logger.h>` (`:13`). That is fine,
because the catalog path is not the module: `internal.hpp` is the boundary, and the catalog path
is outside it.

## 8. `src/logging/quill_logger.cpp` - the implementation

| Lines | What they say | What the reading found |
|---|---|---|
| `quill_logger.cpp:1-38` | the file's header comment, the two includes of the project's own headers, quill's headers, the standard headers, the namespace opening, and the three constants (`logger_name`, `sink_id`, `pattern`) | the pattern is `"%(time) [%(thread_id)] %(short_source_location:<28) LOG_%(log_level:<9) %(logger:<12) [%(tags)] %(message)"` - it prints the **short source location**, never the function name. That is why the missing function name on the catalog path has no visible effect today |
| `quill_logger.cpp:39` | the blank line before `to_quill_level` | - |
| `quill_logger.cpp:77-85` | the end of `from_quill_level` (the `Backtrace` / `None` cases and the fallback to `info_level`), the closing of the anonymous namespace | the fallback is `info_level`, and the module's `level` enum has no value for `Backtrace` or `None` - so those two cases are unreachable from the module |
| `quill_logger.cpp:96-103` | `start_logger` and `flush_logger` | `start_logger` is `(void)quill_logger();` - it starts the backend by creating the logger |
| `quill_logger.cpp:103-104` | the end of `flush_logger` and the blank line after it | - |
| `quill_logger.cpp:105-108` | `set_log_level` and the blank line after it | `set_log_level` calls `quill_logger()->set_log_level(to_quill_level(level))` - the **logger's** threshold, which is what `DEF-1` is about |
| `quill_logger.cpp:109-112` | `get_log_level` and the blank line after it | - |
| `quill_logger.cpp:129` | the blank line before `format_double` | - |
| `quill_logger.cpp:184-185` | the closing namespace | - |

**The module path's level mapping is correct** (`quill_logger.cpp:40-58`): `trace` to `TraceL2`,
`debug` to `Debug`, `info` to `Info`, `warning` to `Warning`, `error` to `Error`, `critical` to
`Critical`. The defect is only in the catalog path's separate mapping (`DEF-7`).

**`format_double` is the other side of the boundary** (`quill_logger.cpp:130-183`) and is the
only place the standard library's `snprintf` is used. Its `'f'` case is **DEF-2**.

## 9. `src/app.cpp` - the catalog path's application

| Lines | What they say | What the reading found |
|---|---|---|
| `app.cpp:1-23` | the file's header comment ("The log calls live here (and not in main.cpp), so that the string catalog tooling can scan the object files"), the include of `cib_quill.hpp`, the `demo` namespace, the declaration of `reflection_demo`, and `CIB_LOG_MODULE("cpp_core")` with its comment | the comment on `CIB_LOG_MODULE` explains a real constraint: it "declares `cib_log_env_t` in the enclosing namespace (it shadows the global alias of that name), so it goes inside a namespace rather than at global scope". The module name is `"cpp_core"` - and the **catalog's module ID** is derived from it (`cib_quill.hpp:125-140`) |
| `app.cpp:34-38` | `reflection_demo();` and the closing namespace | the application calls the reflection demo, and the demo's message is on the **module path** - so one executable exercises both paths, and the module path is reached from a translation unit that includes `cib_quill.hpp` |

**The three catalog calls** (`app.cpp:29-33`) are `CIB_INFO` with a **compile-time** argument
(`constexpr auto answer = 42`), `CIB_WARN` with a runtime argument, and `CIB_ERROR` with none.
That is the whole of the catalog path's use in the project - which is why the level mapping's
`MAX` case is never reached.

## 10. `src/main.cpp` - the entry point

| Lines | What they say | What the reading found |
|---|---|---|
| `main.cpp:1-14` | the header comment ("The main is a stub: the log calls live in the application library, so that the string catalog tooling can find them"), `import com.rsm.logging;`, the declaration of `demo::run`, and `main()` | `main` is on the **module path** - it imports the module - while the log calls it makes (`setup`, `flush`) are the module's. The catalog path is reached only through `demo::run()`, which is a **separate library** (`src/app.cpp`) |
| `main.cpp:16-17` | `return 0;` and the closing brace | - |

**One executable, two paths, and they never meet in a translation unit.** `main.cpp` imports the
module; `app.cpp` includes `cib_quill.hpp` and does not import it. That is the shape `MOD-10`
describes.

## 11. `src/reflection_demo.cpp` - the reflection demo

| Lines | What they say | What the reading found |
|---|---|---|
| `reflection_demo.cpp:1-24` | the file's header comment (its own translation unit, because the reflection header is not part of the standard library the include-what-you-use checks use), `import com.rsm.logging;`, `#include <meta>`, the `demo` namespace, `struct point`, and `reflection_demo()` | the header comment says the checks "run with the Homebrew toolchain, whose standard library has no reflection header yet". **This is the one translation unit that imports the module and includes a standard header** (`<meta>`) - and it is a *different* standard header from the six the test file picks up through `ut` |
| `reflection_demo.cpp:30-36` | the `info` call and the closing namespace | the `static_assert(member_count == 2)` at `:29` is the **compile-time** half of the reflection check; the `info` call is the run-time half. The comment above it - "GCC 16's member range cannot outlive constant evaluation, so call size() on the temporary" - is a real portability constraint, written down |

### 11.1 `tests/consumer/installed_logging.cpp` - the installed-package consumer test

| Lines | What they say | What the reading found |
|---|---|---|
| `tests/consumer/installed_logging.cpp:1-6` | the file's header comment: standalone consumer test for the installed `com.rsm.logging` module | states the contract under test: import only the public module interface, run `setup`, level get/set, formatted logging, and `flush`, and verify the formatted text on stdout without binding to a timestamp |
| `tests/consumer/installed_logging.cpp:7-12` | `import com.rsm.logging;` followed by `<unistd.h>`, `<cstdio>`, and `<string>` | imports the installed module alongside consumer standard headers and POSIX descriptor helpers, confirming no global-module collision and no dependency on private `cpp-core` headers |
| `tests/consumer/installed_logging.cpp:13-67` | the anonymous namespace, `stdout_capture` RAII helper, and its closing namespace line | non-copyable, non-movable capture class using `std::tmpfile`, `dup`, and `dup2` to redirect `stdout`, expose `ok()` and `contents()` (up to 4,095 bytes), and restore the original descriptor in `restore()` / `~stdout_capture()` |
| `tests/consumer/installed_logging.cpp:68-81` | `main()` start: `setup()` and `set_level` / `current_level` checks for `level::warning` and `level::info` | verifies backend initialization and exact level round-tripping through the installed module, returning exit codes `1` or `2` on mismatch |
| `tests/consumer/installed_logging.cpp:82-102` | stdout capture around `info("installed consumer check: answer={}", 42)` and `flush()`, substring check, and `return 0;` | fails with exit code `3` if stdout redirection fails or `4` if `"installed consumer check: answer=42"` is absent from the captured output, proving the installed archive and module format and emit a real log line |

### 11.2 The exec component

| Lines | Responsibility | What the reading found |
|---|---|---|
| `modules/exec/exec.cppm:1-8` | Shared word type | The module uses the compiler's underlying type for `std::uint64_t` without including a standard header. |
| `modules/exec/exec.cppm:9-48` | Completion reference, result and slot lifetime | The owner holds one pointer to the caller's operation. Closing prevents a handler from arming the dying slot again. Reconstructed storage can resume the last generation. |
| `modules/exec/exec.cppm:49-92` | Arm, cancel and finish | The slot address and generation identify a wait. A duplicate cannot replace it. Cancellation holds its place until the owner finishes it. |
| `modules/exec/exec.cppm:93-137` | Manual source and delivery | The source points to a stable slot. The owner consumes a pending notification only if it wins the final stop check, then clears the slot before the receiver can rearm it. |
| `modules/exec/exec.cppm:138-182` | Capacity, handle and source | The caller chooses counts and five operation sizes. A handle identifies its loop, position and generation. Each source describes a wait without moving the receiver into the loop. |
| `modules/exec/exec.cppm:183-224` | Registration and dispatch | The owner loans descriptors and delegates process and folder watches to the loop. The safety timer has its own slot. |
| `modules/exec/exec.cppm:225-268` | Shared wakeups | Each follower has its own page and wait identity. The loop owns the receive end and retires it on replacement. The caller owns the path of a named one and its permissions. |
| `modules/exec/exec.cppm:269-291` | Helper submission | One caller-owned context stays live until completion. Only the implementation sees the engine. |
| `modules/exec/exec.cppm:292-337` | Publishing a wake | The caller supplies a lookup over a bounded set of slots. The caller keeps the writer flags stable. A full nonblocking socket counts as a wake. A ring by path tells a full reader from a sender that has no room of its own. The caller advances its progress record only if the entire pass succeeds. |
| `modules/exec/exec.cppm:338-365` | Recovery checks | Each source tracks whether a confirmed change still lacks a wake. The first deadline reports a late publication or starts the grace period. The next detects a lost wake unless the reader heard one. |
| `modules/exec/exec.cppm:366-389` | Optional queue wait | A single reader supplies an accessible four-byte word and limits retries by an overall deadline. Publishers can tell a missing waiter from a failed wake. |
| `modules/exec/address.cpp:1-72` | Platform wait | On macOS, Clang checks the OS version and GCC requires both weak imports. The kernel parks a reader only while its word is armed. On macOS a transient page fault prompts one atomic load and a queue recheck. Kernel allocation failure lets the caller back off. |
| `modules/exec/address.cpp:73-99` | Reader order | The build switch defaults to off. The reader arms once, fences and tests again before blocking. Only that reader resets the word. |
| `modules/exec/address.cpp:100-129` | Publisher order | A publisher fences and changes the word before waking. A later publisher still issues a wake if the first publisher stopped between those steps. |
| `modules/exec/bell.cpp:1-35` | Who refused a datagram | On Linux the sender's unread bytes and its send buffer tell a full sender from a full reader. On macOS `ENOBUFS` counts as a full reader only for a datagram socket. |
| `modules/exec/bell.cpp:36-76` | One send | macOS can wait for space despite `MSG_DONTWAIT`. Reject a blocking writer before sending. Both systems suppress the broken-pipe signal per send. Only an interrupted call spends the retry budget. With room in its own buffer a sender by path tries once more, and a second refusal comes from the reader. |
| `modules/exec/bell.cpp:77-90` | By handle or by path | A path that does not fit the address fails before the call. |
| `modules/exec/bell.cpp:91-126` | Publication order | A full fence precedes even the first lookup. A missing or stale endpoint leaves the pass incomplete while other readers still get a wake. Only the observed stamp can be cleared. |
| `modules/exec/include/cpp-core/exec.hpp:1-39` | Sender and operation | The header imports the module and exposes the execution library through one alias. The operation owns the receiver and its stop callback. A stop can wake a const source from another thread. |
| `modules/exec/include/cpp-core/exec.hpp:40-79` | Delivery and connection | A stop before start leaves the slot free. Completion detaches the callback before handing control to the receiver. |
| `tests/exec_test.cpp:1-61` | Receiver and composition | A chain rearms one place inside a join. A 4 KiB capture remains in caller storage. A stale ticket cannot finish the second wait. |
| `tests/exec_test.cpp:62-99` | Cancellation | The tests distinguish a duplicate from a wait still ending, and check a stop from another thread and a stop before start. |
| `tests/exec_test.cpp:100-132` | Ownership and teardown | Another thread and a ticket from a different slot cannot finish the wait. A late stop after destruction produces no second call. |
| `tests/exec_test.cpp:133-167` | Rearming and storage reuse | Destruction rejects an immediate rearm. A new lifetime in the same storage refuses an old ticket and reports exhaustion before the generation wraps. |
| `tests/consumer/installed_exec.cpp:1-27` | Installed adapter and engine | The consumer includes only the installed header and checks one manual delivery and one real timer with exceptions disabled. |
| `tests/consumer/installed_exec_module.cpp:1-22` | A completion without the adapter | The program imports only the module, with no header. It fills in the two callbacks of `completion` itself. |
| `tests/consumer/installed_exec_module.cpp:23-36` | Manual and timed delivery | One manual wait and one real timer must each deliver exactly once without an error. |
| `tests/consumer/installed_both.cpp:1-15` | Both components in one source file | One translation unit imports the logging module and includes the exec header. |
| `tests/consumer/installed_both.cpp:16-33` | Both archives in one program | The log line appears only after the timer checks pass, and the test requires that line. |

### 11.3 The first event loop

The header counts have no limit. The logging build reached 106 third-party headers on
2026-11-12, and the owner accepted that count in a list of proposed limits. In
[PR #78](https://github.com/ray-manaloto/cpp-core/pull/78) the exec builds reached 347 with
GCC 16 and 352 with clang-p2996. An agent set 352 as the exec limit without asking the owner:
the approval cited there (D479) was about 106. On 2026-12-30 the owner removed both limits
([#126](https://github.com/ray-manaloto/cpp-core/issues/126)). `measure.py` still counts,
and CI prints both counts for each compiler.

| Lines | Responsibility | What the reading found |
|---|---|---|
| `modules/exec/loop.cpp:1-60` | Private dependencies | The engine option selects the headers. Asio's timer comes from the generic timer header, because the loop brings its own clock. |
| `modules/exec/loop.cpp:61-81` | Timer clock | GCC 16.2 returns the wall clock from `steady_clock` on macOS. Both engines read the clock behind the kernel's own waits instead. It is monotonic and stops while the computer sleeps. |
| `modules/exec/loop.cpp:82-108` | Descriptor checks | The nine-descriptor preflight captures the open error before releasing the temporary descriptors. Exhausting file descriptors or memory reports `no_room`. Other failures report `bad_handle`. |
| `modules/exec/loop.cpp:109-120` | Readiness probe | `probe()` retries interrupted nonblocking polls, checks both directions for writers and leaves pending socket errors visible to callers. |
| `modules/exec/loop.cpp:121-216` | Directory notifications | The inotify reader checks each queued batch for watch loss and for deletion, move or replacement of the named entry in its parent. After overflow it verifies the watch descriptors for the saved path and its parent before asking the caller to rescan. The Mac checks deletion, rename and revocation. Unrelated entries leave the wait pending. |
| `modules/exec/loop.cpp:217-263` | Handler storage | Each action has an aligned buffer and a pending notification flag. Only construction can reject a short buffer. A kernel watch limit maps to the same error as descriptor exhaustion. |
| `modules/exec/loop.cpp:264-288` | Private sockets | Creation sets close-on-exec and nonblocking operation. |
| `modules/exec/loop.cpp:289-335` | One message of a bell | macOS opens every handle that arrives, so the reader makes room for all of them and closes them. Linux drops them without a place to put them. |
| `modules/exec/loop.cpp:336-362` | Draining a stream bell | The reader bounds each drain by the bytes queued when dispatch starts and treats stream EOF as loss of the peer. |
| `modules/exec/loop.cpp:363-402` | Draining a bell with a path | One turn takes at most 64 messages, and the next wait reports the rest. On Linux a socket that was shut down stays ready without a message, so `POLLRDHUP` marks it as lost. A usable socket has a file name and no peer. |
| `modules/exec/loop.cpp:403-439` | Dedicated signal | Both engines claim a process-wide flag before reading the previous disposition. The owner blocks the signal, detaches the listener, restores the action and mask and then releases the claim. Other threads keep this signal blocked through close. |
| `modules/exec/loop.cpp:440-529` | Engine selection and service lifetime | The native option selects a private implementation. In the default engine the Asio scheduler supports nested completions. Descriptors and timers detach before their services die. |
| `modules/exec/loop.cpp:530-585` | Bell registration and replacement | Only one read owns the reserved place. A retired callback inspects the current socket. The owner validates the new peer and its registration before releasing the old bell and waking pending followers. |
| `modules/exec/loop.cpp:586-647` | Startup | A failed start releases the signal claim. The default loop exercises all five waits, tests storage for posted events and starts the wake reader and bell before launching its helper. |
| `modules/exec/loop.cpp:648-687` | Registration and reuse | A stale handle fails lookup. A new registration clears any retained change. Removing the handle releases the descriptor at once and the slot after the last wait ends. |
| `modules/exec/loop.cpp:688-751` | Timer and wait admission | Real delays saturate before conversion. The injected clock drives its own deadlines. Retained events and positive Mac readiness probes schedule a callback using the reserved buffer. |
| `modules/exec/loop.cpp:752-802` | Stop requests | The owner checks stop tokens and the injected clock. An immediate cancellation counts as a dispatch. A wake callback retries interrupted reads but consumes at most one buffer. It rearms and delivers finished work before a cancellation callback can nest another wait. A dequeued signal survives cancellation. |
| `modules/exec/loop.cpp:803-835` | Readiness before delivery | When Boost.Asio invokes the completion handler, the owner calls `probe()` before delivering a new readiness notification to the receiver. A stale hint can require another wait. A drained directory change survives cancellation. Watch loss reports an error. |
| `modules/exec/loop.cpp:836-854` | Shutdown | Close joins the helper, cancels followers and waits, restores the previous signal action and drains pending completions. |
| `modules/exec/loop.cpp:855-891` | Creation failures and readiness | Construction returns an error for insufficient storage, unavailable descriptors or a bad signal. Close restores the prior action once. |
| `modules/exec/loop.cpp:892-963` | Owner and wake paths | A nonblocking pass limits the number of callbacks by capacity. A wake hint alone can return control from `run_one()` so the caller can recheck its state. An internal signal-pipe read alone does not count. The owner validates the key before detaching a descriptor. |
| `modules/exec/loop.cpp:964-1026` | Shared waits and jobs | The owner checks loop state before registration, replacement, cancellation and job submission. Both engines reject an unconnected stream. The default engine also takes a datagram socket with a path and no peer. External stops only wake the loop. |
| `modules/exec/loop.cpp:1027-1117` | Platform watches | Linux uses pidfd and inotify. The loop resolves the path in a fixed buffer, watches its parent except for `/`, and verifies that the directory still has the original watch descriptor. Parent permission denial has its own error. Failed registration closes the descriptor. The Mac uses an inner kqueue and can verify an exited child without reaping it. |
| `modules/exec/detail/native.hpp:1-27` | Signal delivery | The handler checks the process and descriptor in one lock-free load. It writes a counter value on Linux or one byte on macOS, retries interruptions and restores errno. A full descriptor already holds a wake. |
| `modules/exec/detail/native.hpp:28-81` | Private reactor | The comparison engine reserves one kernel queue. Linux changes a descriptor mask in epoll. Darwin adds or removes individual kqueue filters. |
| `modules/exec/detail/native.hpp:82-102` | Readiness | Read one event per kernel call. Linux hangup and error can indicate readiness for either direction. On macOS the filter identifies the direction. |
| `modules/exec/detail/native.hpp:103-145` | Signal ownership | Claim the signal and register the nonblocking eventfd or socket reader before installing the handler. A process or thread can signal the owner. One eventfd read or a bounded socket drain consumes the queued batch. Close clears the target before restoring the previous action. |
| `modules/exec/detail/native.hpp:146-189` | Reserved storage | Each channel has two wait slots. The loop reserves one extra timer and starts with the same follower storage and helper as the default engine. Positive real deadlines round up. |
| `modules/exec/detail/native.hpp:190-226` | Construction | Check the wake and bell socket pairs, both kernel directions and all five wait sizes before launching the worker. |
| `modules/exec/detail/native.hpp:227-295` | Handle ownership | Reject duplicate descriptors, including either end of the signal socket, and stale keys. The kernel tests registration before assigning a place. On Linux an unsupported file reports its error on dispatch, allowing an intervening cancellation. |
| `modules/exec/detail/native.hpp:296-334` | Wait admission | Reserve the safety timer separately. Probe the descriptor on every start. A retained directory event or immediate readiness can satisfy a later pass. |
| `modules/exec/detail/native.hpp:335-384` | Bell and descriptor delivery | Register the incoming bell before releasing its predecessor. Check current readiness again and remove interest before a callback can replace a handle. |
| `modules/exec/detail/native.hpp:385-423` | Dispatch order | Rotate through the read, write, signal and timer slots, advancing the cursor before invoking a receiver. One complete scan also serves shutdown. |
| `modules/exec/detail/native.hpp:424-512` | Bounded turns and close | Between local turns a nonblocking kernel probe gives busy descriptors a chance to run. Each descriptor alternates directions when both are ready. A nonblocking pass sweeps local slots before and after the kernel batch and serves at most one batch of followers. Interrupts deliver completed work first. Closing joins the helper and cancels the remaining waits. |
| `modules/exec/detail/notifications.hpp:1-64` | Single helper | The owner publishes the job and acquires its result. Cancellation keeps the context alive until return. Closing joins the thread before completing its pending slot. |
| `modules/exec/detail/notifications.hpp:65-117` | Follower storage | Page and flag references are unique. Cancellation clears only the matching stamp. Ending detaches the entry before the receiver can reuse it. |
| `modules/exec/detail/notifications.hpp:118-174` | Arming and dispatch | A full fence separates flag publication from the second look. A saved ticket protects against cancellation or reuse. A nested call can deliver the remainder of the marked batch. |
| `tests/loop_test.cpp:1-288` | Allocation and failure controls | Linux wraps C allocations and selected system calls to inject errors, counted watch refusals, queue overflow, a stop after reading a directory batch, `realpath` failures or oversized names, socket creation and helper launch failures, and the first `sigaction` transition during signal restoration in either engine. The test also counts C++ allocations. |
| `tests/loop_test.cpp:289-374` | Fixtures | The socket pair owns both ends. The receiver records thread, outcome and call count. The allocation counter sees a real heap request. |
| `tests/loop_test.cpp:375-458` | Startup and lifetime | Invalid limits and foreign handles fail. Closing inside a callback drains other waits, and destruction detaches the stop callback. |
| `tests/loop_test.cpp:459-503` | Reserved resources | Tests fill the ordinary timer pool and rearm the independent deadline and signal. |
| `tests/loop_test.cpp:504-643` | Signals and children | A sibling can own a different signal. A signal sent to the owner thread completes once without allocating and leaves a second wait pending. The first loop still receives its signal after rejecting a duplicate. A notification already dequeued by that loop survives cancellation but does not reach a later owner after close. A child signal stays in the child. The caller can collect an exited child even when the loop receives SIGCHLD. |
| `tests/loop_test.cpp:644-727` | Dispatch and rearming | A self-rearming timer must yield to the safety timer and to a ready socket. The Mac test waits on a file at EOF. Cancelling a write leaves the read pending. Invalid watches leave room for valid ones. |
| `tests/loop_test.cpp:728-829` | Directory identity | An invalid watch leaves the reserved slot usable. The tests replace a pinned directory, substitute a directory before parent registration and deny parent access. A simulated overflow after an unrelated sibling deletion prompts a rescan and leaves the watch live. The fortified test double checks its output bound. |
| `tests/loop_test.cpp:830-972` | Watch and socket failures | Tests inject overflow after removal, a stop during a read and kernel limits on both watches. A pending write must complete both when each read drains and refills a socket and when the peer closes. A real socket reset leaves buffered data available both before and after arming. |
| `tests/loop_test.cpp:973-1017` | Nested dispatch | Rejected descriptor reads must reach a nested dispatcher. Closing in a receiver must drain all eight pending reads before returning. |
| `tests/loop_test.cpp:1018-1141` | Kernel failure cases | A drained hint leaves the wait pending. A change after the read reaches the next wait and a hard read failure ends it. Refused registration leaves the pool reusable. A wake after each read tests the callback bound across eight rearming timers. A single wake can return without calling a receiver and a ready socket still gets service. Interrupted probes and wakes retry. |
| `tests/loop_test.cpp:1142-1180` | Early event | Readiness survives a change between the probe and registration with a large capture. An idle poll must not put its thread to sleep. |
| `tests/loop_test.cpp:1181-1217` | Directory burst | Eighty create and delete pairs exercise multiple reads. Removal at the end of the batch takes precedence. Rearming after a surviving burst waits for a fresh change. |
| `tests/loop_test.cpp:1218-1254` | Watch loss and unsupported descriptors | Losing the watched directory reports an error. A pollable descriptor can still fail registration. |
| `tests/loop_test.cpp:1255-1319` | Allocation limits | Eight reads and eight timers start in a handler. A thousand registrations turn over. Each undersized place fails at startup. |
| `tests/loop_test.cpp:1320-1414` | Descriptor lifetime | The child uses the ninth free descriptor to set its soft limit. It checks failure with eight free places and success with nine, without closing inherited descriptors. The Linux tests inject access failures and resource exhaustion partway through the reserve. Late stops cannot reach a recycled descriptor, and closing preserves borrowed handles. |
| `tests/loop_test.cpp:1415-1485` | Exhaustion and cancellation | Tests exercise a zero file limit, a very long delay, closed descriptors and cancellation with a concurrent write. |
| `tests/loop_test.cpp:1486-1537` | Replacement and deadlines | Tests reuse a descriptor number, switch gateways while a wait retires and advance a test clock through a deadline. |
| `tests/loop_test.cpp:1538-1584` | Real watches | The test creates and removes a directory entry, then observes the exit of a child that waits for a message. |
| `tests/loop_test.cpp:1585-1739` | Held-directory removal, signal restoration, and fail-closed paths | A held directory reports removal before the safety timer. Close and failed startup restore a custom signal action and allow another owner. Linux covers failure to launch the helper. Closing cancels the wait without raising the signal again. The root directory remains valid. Invalid resolved paths fail closed. |
| `tests/exec/notifications.hpp:1-36` | Shared fixtures | The page stores a `std::uint64_t` flag. |
| `tests/exec/notifications.hpp:37-209` | Handles in a ring | A ring can bring handles. None stays open, also with no byte, in a full bell or in a process without free places. |
| `tests/exec/notifications.hpp:210-232` | Cancellation | A stopped receiver in the first sweep satisfies a blocking dispatch without consuming an unrelated timer. |
| `tests/exec/notifications.hpp:233-315` | Draining and lifetime | A queued batch wakes a receiver once. An unconnected socket cannot replace the bell. Stale stamps and old keys leave later registrations intact. |
| `tests/exec/notifications.hpp:316-390` | Shutdown and setup faults | A callback can close with pending work. The helper keeps its context until return. Failing to create the second socket pair or launch the helper releases the descriptors. |
| `tests/exec/notifications.hpp:391-470` | Nested replacement and peer loss | A new wait survives a prior replacement and a late stop. Losing the peer reports an error until the next valid replacement. |
| `tests/exec/notifications.hpp:471-557` | Reentrant work and ownership | Both threads count heap requests around consecutive jobs. Replacing a borrowed descriptor fails. Repeated replacement with a pending read leaves only the last bell active. |
| `tests/exec/notifications.hpp:558-654` | Shared dispatch | The first callback can end a later wait and rearm itself. Registration leaves queued rings for the loop. The second check sees news that arrived during registration. |
| `tests/exec/notifications.hpp:655-734` | Cancellation and delivery | Rearming a later follower skips the current batch. Only the owner delivers results. A queued ring wakes two followers and preserves their separate page lifetimes. |
| `tests/exec/notifications.hpp:735-807` | Nested dispatch | A cancellation callback can observe a completed job. Another callback can run the loop to reach a second wait in the same drained batch. A timer bounds both regressions. |
| `tests/exec/protocol.hpp:1-101` | Publisher fixture and visibility model | The publisher passes a `std::uint64_t` flag by address and records the latest completed pass. The model delays the visibility of an unfenced store on either side and uses the real registration and send paths. |
| `tests/exec/protocol.hpp:102-162` | Send faults | The Linux wrapper interrupts, rearms or discards a wake. A discarded wake becomes a loss only at the second deadline. |
| `tests/exec/protocol.hpp:163-197` | Alternate sender and ordering | Another sender can cover a failed publication. The visibility model shows how omitting either fence or the second observation admits a missed wake. |
| `tests/exec/protocol.hpp:198-244` | Full writers | Fill in nonblocking mode down to a single byte. A child with a deadline clears the flag through a duplicate. The publisher leaves the flags untouched and reaches the next reader. Linux counts the queued wake. macOS leaves progress unconfirmed. |
| `tests/exec/protocol.hpp:245-317` | Lifetime and independent progress | A stale page fails the pass. A second source needs only two counters. With the default broken-pipe action a publisher survives a closed peer and wakes the next one. |
| `tests/exec/ring_path.hpp:1-111` | Named readers | Wrappers refuse either size or interrupt a send. Each named reader removes its own path. |
| `tests/exec/ring_path.hpp:112-301` | Rings by path | One sender reaches every reader. A full reader counts as a wake, a full sender does not. The cases also cover a program without a free handle, names at the limit and a blocking sender. A second `notify_all` rings only the target that the first one missed. |
| `tests/exec/ring_path_loop.hpp:1-55` | Helpers for named bells | The loop owns a socket that it accepted. A look at the next message leaves it in place. |
| `tests/exec/ring_path_loop.hpp:56-163` | Accepting a named bell | Another program rings by path. A replacement retires the first socket, and a stream can follow. A socket without a file name, with a peer or of another family is refused and the old bell still works. |
| `tests/exec/ring_path_loop.hpp:164-303` | Draining a named bell | A full socket takes one turn for each 64 messages, without a further ring or a heap request. Empty messages count, handles are closed, and the end of a sender changes nothing. A shutdown ends the wait on Linux. A blocking socket never stops the loop. |
| `tests/exec/address.hpp:1-82` | Cross-process wake | A shared mapping keeps the wait word, a neighbor and a lifetime apart. A publisher changes the value and pauses or exits. The other process must wake a parked child before the timeout. |
| `tests/exec/address.hpp:83-136` | Selection and release | On macOS the test looks up both API symbols independently. An unavailable implementation leaves the callback and word untouched. The enabled path checks before parking, bounds the sleep, rejects invalid inputs and makes no heap request. |
| `tests/exec/address.hpp:137-160` | Registration race | The reader rejects a second waiter and handles a wake before the kernel comparison. The word stays taken after that wake until the reader resets it. |
| `tests/exec/address.hpp:161-187` | Transient page fault | A child removes and restores access after arming. A recheck or timeout leaves the word ready for a second timed wait. |
| `tests/exec/address.hpp:188-195` | Writer loss | The reader wakes after the first publisher pauses or exits. |
| `tests/exec/wakes.hpp:1-105` | Sleeping reader | The notice waits until the kernel shows the reader blocked. Linux names the call. macOS compares processor time between samples. Each case runs in a child with an alarm, so a lost wake fails the check without a hang. |
| `tests/exec/wakes.hpp:106-239` | Wakes of a sleeping owner | A finished job, a stop, a bell, a signal and a child exit each wake the owner in the loop. A finished job also releases `close()`, and a new job wakes the helper. |
| `tests/exec/clock_test.cpp:1-108` | Timers and the wall clock | A planted fault makes both standard clocks follow a wall clock that jumps an hour. Neither timer may end late or early, with either engine. The first case proves that the jump arrives. No system clock changes. |
| `tests/exec/wall_clock.cpp:1-36` | Real library clocks on macOS | A linked library replaces two system functions for one test process, so the same cases also run against the unmodified standard library. |
| `tests/exec/fences/atomic:1-8` | Fence report | One test target finds this header before the standard one. Each fence reports its order and still runs. |
| `tests/fence_test.cpp:1-82` | Position of both fences | The library's own files are compiled again. A full fence must see the armed flag before the second look, and must precede the publisher's first lookup. |

### 11.4 `tests/realtime.cpp` - the nonblocking log-level read

| Lines | What they say | What the reading found |
|---|---|---|
| `tests/realtime.cpp:1-9` | Imports the logging module and includes the test and standard headers. | The test uses the header form of ut and keeps its helpers in an anonymous namespace. |
| `tests/realtime.cpp:10-14` | `read_level()` calls `current_level()` inside a nonblocking function. | The check covers a level read on an initialized logger. It makes no claim about startup, writing a message or flushing. |
| `tests/realtime.cpp:15-23` | The second nonblocking function allocates a byte and frees it. | The volatile pointer keeps the allocation observable. The separate control requires a RealtimeSanitizer diagnostic naming `malloc`. |
| `tests/realtime.cpp:24-29` | The control argument selects the allocation path before normal setup. | An uninstrumented binary returning 1 produces no matching diagnostic and fails the CTest control. |
| `tests/realtime.cpp:30-37` | The ut case sets up the backend, selects the warning level and checks the value returned. | The comparison and test harness run outside the nonblocking function. The value check also catches a stale level. |

### 11.5 Thread startup

| Lines | What they say | What the reading found |
|---|---|---|
| `modules/threads/threads.cppm:1-31` | Status and observed state | The interface uses built-in types. A native error distinguishes a failed read from an unconstrained CPU. |
| `modules/threads/threads.cppm:32-49` | Configuration lifetime | One noncopyable owner outlives the workers. Checking and applying a profile only read the table. |
| `modules/threads/threads.cpp:1-46` | Private Glaze reader | Typed fields distinguish omissions from nulls and reject duplicates. The reader checks UTF-8 and trailing input. |
| `modules/threads/threads.cpp:47-67` | Platform limits | Linux checks the index before reading a mask bit. Darwin rejects fixed cores. |
| `modules/threads/threads.cpp:68-104` | Load and preflight | A failed reload clears the old entries. The table owns each validated name after the file closes. |
| `modules/threads/threads.cpp:105-136` | Apply a profile | The caller rechecks its own mask. If pinning fails, it attempts to restore its previous name and reports a failed restoration. |
| `modules/threads/threads.cpp:137-151` | Read back state | A Linux mask identifies a core only if exactly one bit is set. Both platforms read the native name. |
| `tests/threads_test.cpp:1-52` | System call controls | The Linux linker wrappers inject a failure only on the worker that selects it. |
| `tests/threads_test.cpp:53-90` | File lifetime and invalid profiles | Temporary input is gone before workers start. Malformed files cannot activate even a valid first row. |
| `tests/threads_test.cpp:91-124` | Independent callers | Two workers share a configuration and separately check their names. Reloading malformed input invalidates the table. |
| `tests/threads_test.cpp:125-148` | Linux affinity | The worker checks its actual mask and attempts to select a different CPU from within that mask. |
| `tests/threads_test.cpp:149-171` | Linux errors | Reads, writes and rollback fail independently, including permission denial. |
| `tests/threads_test.cpp:172-181` | Darwin affinity | The test expects an explicit unsupported result for a fixed CPU. |

## 12. What the pass changed in the other parts

| Part | What changed |
|---|---|
| 1 - [README.md](README.md) | the defect table gains **DEF-7** and **DEF-8**; the "honest 100% coverage" section now says what the eight tests actually assert; the open-item counts are corrected |
| 2 - [intel-libraries.md](intel-libraries.md) | the cib level table is corrected, with the two scales side by side |
| 6 - [macro-reduction.md](macro-reduction.md) | the catalog path's missing function name is recorded against option (e) |
| 7 - [coverage-gaps.md](coverage-gaps.md) | every row now says what the test must **assert**; the dead "truncation at the capacity" row is corrected; the four `expect(true)` tests are named, one by one |
| 8 - [quill-runtime-formatting.md](quill-runtime-formatting.md) | the catalog path's empty function name is recorded, next to `DEF-1` |
| 9 - [constexpr-and-fmt.md](constexpr-and-fmt.md) | the dead assignment in `format_integer` is recorded, next to **DEF-8** |
| 10 - [open-items.md](open-items.md) | **DEF-7** and **DEF-8** are new open items |
| 13 - [format-dialect.md](format-dialect.md) | the parser's grammar is completed - the six branches it really has, read line by line |
| 15 - [catalog-ids.md](catalog-ids.md) | the catalog path's identifiers are traced from `app.cpp` to the queue |
| 19 - [measurements.md](measurements.md) | the read-coverage table is corrected (the denominator was wrong) and the share is now 1.0 |

## 13. What the pass did not do

- **It did not build anything.** The build lane is parked; no compiler was invoked, no preset was
  run, no test was executed. Every claim here is read from the source or from an installed
  header.
- **It did not change the library.** The source is byte-identical to the baseline. The pass moved
  the audit, not the code.
- **It did not settle what needs a compile.** The 68 compile/run/preprocessor items are still
  open, and the pass added no new ones of that kind: `DEF-7` is settled by reading, not by
  running.
- **It did not make the coverage plan executable.** The plan in part 7 says what each test must
  assert; writing those tests needs the build lane.
