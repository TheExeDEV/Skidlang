# Projects

`skid new hello` creates a project:

```text
hello/
	hello.crater
	src/
		Main.skid
```

## The project file

A project is a directory with one `.crater` file. The file uses the TOML syntax and is shared with the package manager [crater](https://github.com/TheExeDEV/crater), which installs packages. `skid` only compiles, so a project without packages needs nothing else.

```toml
[package]
name = "me/game"
version = "0.0.1"
type = "exe"

[build]
windowed = true

[dependencies]
Engine = "me/engine@path:../Engine"
Json = "theexedev/json^1"
```

| Key in `[package]` | Meaning |
| --- | --- |
| `name` | `scope/name` in lowercase |
| `type` | `exe` by default, `dll`, `driver` or `package` |
| `entry` | the first module, `Main` by default, which is `src/Main.skid` |

`skid` skips the other keys of `[package]` and the sections that belong to `crater`.

| Key in `[build]` | Meaning |
| --- | --- |
| `output` | the name of the built file, `me/web-counter` gives `WebCounter` by default |
| `windowed` | `true` hides the console window |
| `bounds_checks` | `false` removes index checks |
| `cpu` | the oldest processor to support, `x86-64-v2` by default |
| `libraries` | extra `.lib` files |
| `packages` | the directory with installed packages, `SkidPackages` by default |

## Packages

A package is a project with `type = "package"`. It has no `main` and is compiled together with the program that imports it. `skid new tools --package` creates one, `skid test` runs its tests.

The key in `[dependencies]` is the name for `import`:

- `import Json` opens the first module of the package.
- `import Json.Reader` opens `src/Reader.skid` of the package.

A dependency with `@path:` is read from that directory. Any other dependency is installed by `crater install`. A package sees its own modules and its own dependencies, so two packages can have modules with the same name.
