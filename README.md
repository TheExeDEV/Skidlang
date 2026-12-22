<h1 align="center">SkidLang</h1>

[![CI](https://github.com/TheExeDEV/Skidlang/actions/workflows/ci.yml/badge.svg)](https://github.com/TheExeDEV/Skidlang/actions/workflows/ci.yml) [![Coverage](https://github.com/TheExeDEV/Skidlang/actions/workflows/coverage.yml/badge.svg)](https://github.com/TheExeDEV/Skidlang/actions/workflows/coverage.yml) [![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A compiled language for Windows that reads like a scripting language and runs at the speed of C++.

SkidLang frees memory by itself without a garbage collector, talks to WinAPI and the kernel directly, and builds `.exe`, `.dll` and `.sys` files with one command. Nothing else has to be installed: the release carries its own compiler and linker.

```skid
class Greeter
{
	private name: String

	init(name: str)
	{
		self.name = String.from(name)
	}

	fn greet() -> String => "Hello, {self.name}!"
}

fn main()
{
	let greeter = new Greeter("world")
	print(greeter.greet())
}
```

**The language**

- Classes like in C++: inheritance, virtual and abstract methods, interfaces, operators, destructors
- Structures that live inside their variable, enumerations with data, `match` that must handle every variant
- Generics compiled separately for every type, lambdas that use outer variables
- Optional values with `T?`, errors with `Result` and `?`, no exceptions
- Types are found by the compiler, `let` and `var` are usually all you write

**Memory**

- Every value has one owner and is released when the owner goes out of scope
- A value used after a move, a view that outlives its owner and a list changed inside its own loop are compile errors
- Debug builds report memory leaks on exit, and a test that leaks is a failed test
- Raw pointers, `heap_allocate` and `Arena` when you want to do it by hand

**Windows**

- WinAPI in `Std.Win32`: 6286 functions, 3780 structures and 42001 constants, any other DLL function with a single `extern` declaration
- `Module`, `Handle` and `RegistryKey` that release themselves
- Kernel drivers without the Windows Driver Kit
- DLLs for other languages, with a C header and a `.lib` file made by the build
- An HTTP server and an application window with an HTML page inside one `.exe`

**The tool**

- `skid` creates, builds, runs, tests and checks projects
- Packages come from the package manager [crater](https://github.com/TheExeDEV/crater), both use the same project file
- Errors show the line, the reason and what to write instead

---

## Contents

1. [Installation](#installation)
2. [Quick start](#quick-start)
3. [A tour of the language](#a-tour-of-the-language)
4. [WinAPI and DLLs](#winapi-and-dlls)
5. [Drivers](#drivers)
6. [Web interfaces](#web-interfaces)
7. [Standard library](#standard-library)
8. [Projects and packages](#projects-and-packages)
9. [Command reference](#command-reference)
10. [Speed](#speed)
11. [Building from source](#building-from-source)
12. [Tests](#tests)
13. [Releasing](#releasing)
14. [Source layout](#source-layout)
15. [Limitations](#limitations)
16. [Contributing](#contributing)
17. [Acknowledgements](#acknowledgements)
18. [License](#license)

---

## Installation

SkidLang runs on 64-bit Windows. Visual Studio, the Windows SDK and the WDK are not needed.

1. Download the archive from the [releases](https://github.com/TheExeDEV/Skidlang/releases) and unpack it. When there is no release yet, [build from source](#building-from-source).
2. Add the unpacked directory to `PATH`.
3. Open a new terminal and run `skid doctor`. It shows the compiler and the linker in use.

The archive contains `skid.exe` and the `toolchain` directory with the compiler and the linker of LLVM. Keep them next to each other.

**Check the download.** Every archive has a `.sha256` file, and `SHA256SUMS` lists all of them. Compare it with the result of this command:

```powershell
Get-FileHash SkidLang-*-win-x64.zip
```

The archives are signed by GitHub as built from this repository. With the [GitHub CLI](https://cli.github.com) the signature is checked by `gh attestation verify <archive> --repo TheExeDEV/Skidlang`.

---

## Quick start

```text
skid new hello
cd hello
skid run
```

`skid new` makes `hello.crater`, the project file, and `src/Main.skid`. A single file works without a project too:

```text
skid run Main.skid
```

Add `--release` for an optimized build.

---

## A tour of the language

The [language guide](docs/Language.md) covers everything. This is the short version.

A function that can fail returns `Result`, and `?` passes the error to the caller:

```skid
fn read_age(text: str) -> Result<int, Error>
{
	let value = text.to_int()
	if value.is_none()
	{
		return Err(Error.from("'{text}' is not a number"))
	}

	return Ok(value.unwrap())
}

fn get_next_age(text: str) -> Result<int, Error>
{
	let age = read_age(text)?
	return Ok(age + 1)
}

fn main()
{
	match get_next_age("41")
	{
		Ok(age) => print(age)
		Err(error) => print(error)
	}
}
```

A parameter is borrowed. `mut` lets the function change it, `own` takes it away from the caller:

```skid
fn grow(mut items: List<int>)
{
	items.add(items.len)
}

fn consume(own items: List<int>)
{
	print(items.get_sum())
}

fn main()
{
	var items = List.from([10, 20])
	grow(mut items)
	consume(items)
}
```

After `consume(items)` the variable is gone, and using it again is a compile error.

Tests live next to the code and run with `skid test`:

```skid
fn add(left: int, right: int) -> int => left + right

test "adds numbers"
{
	assert(add(2, 3) == 5)
}

fn main() {}
```

---

## WinAPI and DLLs

`Std.Win32` declares WinAPI under its original names. Any other DLL is described with `extern`:

```skid
extern "user32.dll"
{
	fn GetSystemMetrics(index: i32) -> i32
}

fn main()
{
	print("the screen is {GetSystemMetrics(0)} pixels wide")
}
```

See the [Window](examples/Window) example for a window without any library. `export fn` in a project with `type = "dll"` makes a function visible to other languages, see [MathLibrary](examples/MathLibrary).

---

## Drivers

```text
skid new MyDriver --driver
cd MyDriver
skid build
```

This produces a `.sys` file. `String`, `List`, `Map` and classes work inside a driver, and a call to a user mode function is a compile error. [Drivers](docs/Drivers.md) explains how to sign and load it, [EchoDriver](examples/EchoDriver) and [EchoClient](examples/EchoClient) show a driver that talks to a program.

---

## Web interfaces

```text
skid new panel --web
cd panel
skid run
```

The program serves its own page and opens it in a window. `embed("Index.html")` puts the page into the program, so the result is one `.exe`. See [WebCounter](examples/WebCounter).

---

## Standard library

| Module | Contents |
| --- | --- |
| `Std.Core` | text, lists, maps, sets, `Option`, `Result`, `Shared`, printing, sorting; always available |
| `Std.Math`, `Std.Random` | trigonometry, vectors, random numbers |
| `Std.Collections` | `Queue`, `Heap` |
| `Std.Time`, `Std.Threads` | dates, timers, threads, mutexes, `run_parallel` |
| `Std.Files`, `Std.Json` | files, directories, JSON |
| `Std.Network`, `Std.Web` | TCP sockets, HTTP server, application window |
| `Std.Processes`, `Std.Memory` | processes, memory pages, memory of other processes, pattern search |
| `Std.Modules`, `Std.Handles`, `Std.Registry` | DLLs, handles, shared memory, the registry |
| `Std.Win32`, `Std.Kernel` | WinAPI and kernel declarations |

Examples are in [the library guide](docs/Library.md).

---

## Projects and packages

A project is a directory with one `.crater` file in the TOML syntax:

```toml
[package]
name = "me/game"
version = "0.0.1"
type = "exe"

[dependencies]
Json = "theexedev/json^1"
```

`type` is `exe`, `dll`, `driver` or `package`. `crater install` downloads the dependencies, and `skid build` compiles them together with the program. Every key is described in [Projects](docs/Projects.md).

---

## Command reference

| Command | What it does |
| --- | --- |
| `skid new <name> [--dll \| --driver \| --web \| --package]` | creates a project |
| `skid build [path] [--release]` | builds a project or a single `.skid` file |
| `skid run [path] [--release] [-- arguments]` | builds and runs |
| `skid test [path]` | runs the `test` blocks |
| `skid check [path]` | looks for errors without building |
| `skid clean [path]` | deletes build files |
| `skid doctor` | shows the compiler and the linker in use |

---

## Speed

SkidLang goes through LLVM, like Clang and Rust, and lands in the same range as both. The numbers, the conditions and the programs are in [Benchmarks](docs/Benchmarks.md).

---

## Building from source

The compiler is written in C++23. It needs CMake 3.28, Ninja and GCC 13 or Clang 18, or newer. MinGW works on Windows.

```text
git clone https://github.com/TheExeDEV/Skidlang.git
cd Skidlang
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

`skid` needs the LLVM compiler and linker to build programs. `python scripts/get_toolchain.py` downloads them to `toolchain` with Python 3.14. Put that directory next to `skid.exe`, or install LLVM 21 or newer.

---

## Tests

```text
python tests/run.py --skid build/skid.exe
```

The tests run offline. On Linux they use Wine. Add a part of a name to run only some of them, for example `python tests/run.py --skid build/skid.exe Example`.

| Group | Checks |
| --- | --- |
| `Fail` | programs that must not compile, with the expected error |
| `Run` | programs in debug and release builds, with the expected output |
| `Project` | project files, packages and imports |
| `Example`, `Document` | every example and every code block in the guides |
| `Template` | projects made by `skid new` |
| `Unit` | `skid test`, failed tests and leaks |

---

## Releasing

The version lives in one place, `project(SkidLang VERSION x.y.z)` in `CMakeLists.txt`.

```text
python scripts/release.py bump
```

Versions count up by `0.0.1` and carry over every ten: `0.0.9` is followed by `0.1.0`. `bump` also moves the `[Unreleased]` changes of the [changelog](CHANGELOG.md) under the new version. Pushing the tag `v<version>` starts the [Release](.github/workflows/release.yml) workflow. It builds, tests, signs and publishes the archive with its checksums.

---

## Source layout

```text
benchmarks/        the same program in SkidLang, C++ and Rust
docs/              guides
examples/          ready projects
library/Std/       the standard library, written in SkidLang
scripts/           build and release helpers
src/SkidLang/
	core.d.hpp     every public type: the contract
	Program.cpp    entry point
	Cli/           commands
	Core/          projects, modules and builds
	Features/      lexer, parser, checks and code generation
	Models/        diagnostics and names
	Util/          files, processes and strings
templates/         projects created by 'skid new'
tests/             test runner and fixtures
third_party/       the TOML reader toml++
```

---

## Limitations

- Only 64-bit Windows is supported as a target
- Raw pointers are not checked, as in C++
- Debuggers do not see source lines yet
- Drivers do not report memory leaks yet
- COM interfaces are not declared yet
- There is no editor extension yet

---

## Contributing

Bug reports, ideas and pull requests are welcome, see [CONTRIBUTING.md](CONTRIBUTING.md) and the [code of conduct](CODE_OF_CONDUCT.md). Vulnerabilities are reported privately, see [SECURITY.md](SECURITY.md). Questions are answered in [SUPPORT.md](SUPPORT.md).

---

## Acknowledgements

SkidLang is built on [LLVM](https://llvm.org) and reads project files with [toml++](https://github.com/marzer/tomlplusplus). Both keep their own licenses. `Std.Win32` is generated from the headers of [mingw-w64](https://www.mingw-w64.org).

---

## License

MIT, see [LICENSE](LICENSE).
