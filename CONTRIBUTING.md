# Contributing to SkidLang

Bug reports, ideas and pull requests are welcome. Security problems go through [SECURITY.md](SECURITY.md).

## Build and test

You need CMake 3.28, Ninja, GCC 13 or Clang 18, and Python. MinGW works on Windows.

```text
cmake -S . -B build -G Ninja
cmake --build build
python tests/run.py --skid build/skid.exe
```

The tests need the LLVM compiler and linker. `python scripts/get_toolchain.py` downloads them to `toolchain` (Python 3.14), an installed LLVM 21 or newer works too. The tests run on Linux through Wine.

## Rules

- Public types are declared in `src/SkidLang/core.d.hpp`. Source files add no public members of their own.
- Each layer has its directory: `Cli`, `Core`, `Features`, `Models`, `Util`.
- Names are `snake_case` and functions start with a verb. Files and directories are `PascalCase`.
- Operations that can fail return `result<T>`. Tables named `relevant_*` replace long `if` chains.
- There are no comments in code. Types are written out instead of `auto`, except for iterators and structured bindings.
- C++ is formatted with clang-format 21.1.8: tabs, Allman braces, 140 characters.
- Files are UTF-8 with LF line endings.

`python scripts/check_sources.py` checks the formatting and the files.

## Pull requests

1. Create a branch from `master`.
2. Make the change with a test, and add a line to `[Unreleased]` in [CHANGELOG.md](CHANGELOG.md).
3. Update `docs/` when the language, the library or a command changes.
4. Open the pull request and fill in the template.

The builds on Windows and Ubuntu and the project rules must pass. Do not change the version, it is raised by a release.

Never commit passwords, tokens or personal data. Hide your address with [the noreply email of GitHub](https://docs.github.com/en/account-and-profile/reference/email-addresses-reference).

## License

Your contribution is released under the [MIT license](LICENSE) of this project.
