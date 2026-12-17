# Win32 / CRT shim (type-check only)

These headers stand in for the Windows SDK and the MSVC CRT so that GCC on a
POSIX host can parse Geode's Win64 headers. **Nothing here is compiled into the
mod** and nothing here is used by the real MSVC build on Windows - the real
build gets the genuine SDK from Visual Studio.

| file            | stands in for                                          |
|-----------------|--------------------------------------------------------|
| `Windows.h`     | the handful of `windows.h` types/macros Geode touches  |
| `intrin.h`      | `_ReadWriteBarrier`, `__faststorefence`                |
| `Xinput.h`      | `XINPUT_STATE`, `XInputGetState`                       |
| `io.h`          | `_fileno`, `_isatty` (used by fmt's `ostream.h`)       |
| `fmod.hpp`      | the FMOD handle/result typedefs GD's bindings name     |
| `GL/*`, `gl/*`  | empty `gl.h` / `glu.h` / `glext.h` - we only need the |
|                 | declarations to exist, never to link                   |
| `prelude.h`     | pre-includes the std library with `_WIN32` undefined,  |
|                 | then defines `_WIN32`/`_WIN64`; also supplies `_popen`,|
|                 | `_pclose`, `localtime_s`, `gmtime_s`                   |

`prelude.h` exists because libstdc++ keys `std::filesystem::path::value_type`
off `_WIN32`: in Windows mode it becomes `wchar_t`, while `std::ofstream` stays
`char`-based. MSVC ships a `wchar_t` `ofstream` overload, so the source pattern
is correct and portable - it simply cannot be *type-checked* by GCC in Windows
mode. Pre-including the affected headers locks in the `char`-based definitions
before the Win64 state is switched on.
