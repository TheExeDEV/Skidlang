# SkidLang

SkidLang is a compiled language for Windows. It reads like a modern scripting language, runs at the speed of C++, frees memory by itself without a garbage collector, and builds `.exe`, `.dll` and `.sys` files with one command.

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

## Features

- **Speed**: native code through LLVM. See [the measurements](docs/Benchmarks.md).
- **Automatic cleanup**: every value has one owner and is released when the owner goes out of scope. Debug builds report memory leaks.
- **Classes like in C++**: inheritance, virtual and abstract methods, interfaces, operators, destructors.
- **Direct system access**: raw pointers, WinAPI and any DLL function with a single declaration.
- **Drivers**: `type = "driver"` produces a kernel driver. The Windows Driver Kit is not needed.
- **Web interfaces**: an HTTP server and an application window with an HTML page inside one small `.exe`.
- **One tool**: `skid` creates, builds, runs, tests and checks projects.
- **Packages**: a project file is shared with the package manager [crater](https://github.com/TheExeDEV/crater).

## Install

1. Unpack the release and add its directory to `PATH`. It contains `skid.exe` and the `toolchain` directory with the compiler and the linker of LLVM.
2. Open a new terminal and run `skid doctor`.

Visual Studio, the Windows SDK and the WDK are not needed. If you build `skid` from source, run `python scripts/get_toolchain.py` with Python 3.14 and keep `toolchain` next to `skid.exe`, or install LLVM 21 or newer.

## Start

```text
skid new hello
cd hello
skid run
```

| Command | Purpose |
| --- | --- |
| `skid new <name> [--dll \| --driver \| --web \| --package]` | create a project |
| `skid build [path] [--release]` | build a project or a single `.skid` file |
| `skid run [path] [--release] [-- arguments]` | build and run |
| `skid test [path]` | run the `test` blocks |
| `skid check [path]` | look for errors without building |
| `skid clean [path]` | delete build files |
| `skid doctor` | show the compiler and the linker in use |

## Documentation

- [Language guide](docs/Language.md)
- [Projects and packages](docs/Projects.md)
- [Standard library](docs/Library.md)
- [Drivers](docs/Drivers.md)
- [Benchmarks](docs/Benchmarks.md)
- [Examples](examples)

## Build from source

The compiler is written in C++23. It needs CMake 3.28, Ninja and GCC 13 or Clang 18, or newer.

```text
cmake -S . -B build -G Ninja
cmake --build build
python tests/run.py --skid build/skid
```

The tests run offline. On Linux they use Wine.

## Structure

```text
benchmarks/        the same program in SkidLang, C++ and Rust
docs/              guides
examples/          ready projects
library/Std/       the standard library, written in SkidLang
scripts/           build helpers
src/SkidLang/
	Cli/           commands
	Core/          projects, modules and builds
	Features/      lexer, parser, checks and code generation
	Models/        diagnostics and names
	Util/          files, processes and strings
templates/         projects created by 'skid new'
tests/             test runner and fixtures
third_party/       the TOML reader toml++
```

## Limits

- Only 64-bit Windows is supported as a target.
- Raw pointers are not checked, as in C++.
- Debuggers do not see source lines yet.

## License

SkidLang is available under the [MIT license](LICENSE). The bundled toml++ and the LLVM tools in `toolchain` keep their own licenses.
