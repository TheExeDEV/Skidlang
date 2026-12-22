# Contributing to SkidLang

Thanks for helping! Bug reports, ideas and pull requests are all welcome. This page explains how to build SkidLang, run the tests and get a change merged. Everyone here follows the [code of conduct](CODE_OF_CONDUCT.md).

## Reporting a bug or asking for a feature

Open an [issue](https://github.com/TheExeDEV/Skidlang/issues/new/choose) and pick a template. The smaller the example, the faster it gets fixed: a few lines of SkidLang, the full message of the compiler and the output of `skid doctor`.

Security problems go through a private report instead, see [SECURITY.md](SECURITY.md).

## Building

You need CMake 3.28, Ninja, GCC 13 or Clang 18, and Python. MinGW works on Windows.

```text
git clone https://github.com/TheExeDEV/Skidlang.git
cd Skidlang
cmake -S . -B build -G Ninja
cmake --build build
```

The standard library and the templates are put into `skid` during the build, so build again after changing them.

`library/Std/Win32.skid` is generated, so do not edit it by hand. Change `scripts/make_win32.py` or `scripts/Win32Helpers.skid` and run the script. It needs clang and the headers of mingw-w64.

## Running the tests

```text
python tests/run.py --skid build/skid.exe
```

The tests need the LLVM compiler and linker. `python scripts/get_toolchain.py` downloads them to `toolchain` (Python 3.14), an installed LLVM 21 or newer works too. On Linux the tests use Wine.

Every change in behavior needs a test. A good test fails without your change and passes with it. A new compile error gets a program in `tests/fixtures/Fail`, new behavior gets one in `tests/fixtures/Run`.

A build with `-DCMAKE_BUILD_TYPE=Debug` also checks every index inside the compiler. Run the tests with it when you change code generation.

## Code style

- **Public types live in [`src/SkidLang/core.d.hpp`](src/SkidLang/core.d.hpp)**; a source file implements what is declared there and adds no public members of its own
- **One folder per layer:** `Cli/`, `Core/`, `Features/`, `Models/`, `Util/`
- **`snake_case` for everything**, functions start with a verb (`get_`, `set_`, `is_`, `add_`...), files and folders are `PascalCase`
- **`result<T>`** for anything that can fail, and `relevant_*` tables instead of long `if`/`else` chains over strings or enums
- **No comments in code**: names explain it
- **Formatting** comes from `.clang-format` with clang-format **21.1.8** (`pip install clang-format==21.1.8`): tabs, Allman braces, braces always, 140 characters, explicit types instead of `auto` except for iterators and structured bindings
- **Files** are UTF-8 with LF line endings

`python scripts/check_sources.py` checks the formatting and the files.

## Pull requests

1. Fork the repository and create a branch from `master`
2. Make the change with its tests, and add a line to the `## [Unreleased]` section of [CHANGELOG.md](CHANGELOG.md) under `Added`, `Changed`, `Fixed` or `Removed`
3. Update `docs/` when the language, the library or a command changes
4. Run `python scripts/check_sources.py` and the tests
5. Open the pull request and fill in the template

Every pull request runs these checks:

| Check | What it looks at |
| --- | --- |
| CI | builds SkidLang on Windows and Ubuntu and runs every test |
| Project rules | clang-format, no comments in C++, no version changes, LF line endings |
| Coverage | runs the tests on a debug build and reports the coverage |

CI and the project rules must pass. Do not change the version in `CMakeLists.txt`: it is raised when a release is made.

Never commit passwords, tokens or personal data. Hide your address with [the noreply email of GitHub](https://docs.github.com/en/account-and-profile/reference/email-addresses-reference).

## License

By contributing, you agree that your contribution is released under the [MIT license](LICENSE) of this project.
