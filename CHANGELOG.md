# Changelog

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

## [0.0.4] - 2026-12-22

### Added

- The MIT license.
- Builds and tests on GitHub, rulesets, issue and pull request templates.
- WinAPI in `Std.Win32` from more than 50 system libraries: 6286 functions, 3780 structures and 42001 constants, checked against the C headers. COM interfaces are not included yet. Only the declarations in use are compiled.
- `Std.Modules` for DLLs, `Std.Handles` for handles and shared memory, `Std.Registry` for the registry.
- `struct Name align(16)`.
- Releases come with SHA-256 checksums and a signed proof of where they were built.
- Static functions and enumeration values through the module name, as `Shapes.Color.Red`.

### Changed

- `Std.Win32` uses the original names of WinAPI for types and fields, for example `HWND` instead of `Window` and `lpfnWndProc` instead of `procedure`.

### Fixed

- `skid test` could stop with "cannot find module" and a cut name.
- `unwrap` works for `Result<void, Error>`.
- Lists of `String` can be sorted.
- `list_directory` cut the first characters of every name.
- Values that were already made leaked when a later argument, field or element left the function with `?`.
- The compiler read outside an array after an `if` with variables of its own.

## [0.0.3] - 2026-12-22

### Added

- Packages: `type = "package"`, `skid new name --package` and dependencies installed by `crater`.
- An error when two imported modules have the same name and the code does not say which one it means.

### Changed

- The project file is `<name>.crater` instead of `Skid.toml`. The syntax is still TOML.
- `skid test` runs only the tests of the project and not the tests of its dependencies.

### Fixed

- Modules of a dependency can import their neighbours and packages of their own.

## [0.0.2] - 2026-12-22

### Added

- Lambdas use variables of the outer function.
- `Thread.run`, `each` for lists and `join` for lists of `String`.
- The release contains the compiler and the linker of LLVM, so nothing else has to be installed.

### Changed

- C function pointers are written as `extern fn(...)`. `fn(...)` is a function value that can hold variables.
- A list cannot be changed by a lambda that walks over it.

### Fixed

- Release builds with LLVM 23 did not link programs that read UTF-16 text.

## [0.0.1] - 2026-12-21

### Added

- Compiler for `.exe`, `.dll` and `.sys` files through LLVM.
- Commands `new`, `build`, `run`, `test`, `check`, `clean` and `doctor`.
- Structures, classes, interfaces, enumerations, generics, optional values and errors as values.
- Automatic memory release with move checks, view checks and leak reports in debug builds.
- Standard library with collections, files, threads, network, web server, JSON, WinAPI and kernel modules.
- Examples, benchmarks and tests.
