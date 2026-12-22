# Security policy

## Supported versions

Only the latest release of SkidLang gets security fixes.

| Version | Fixes |
| --- | --- |
| latest release | yes |
| older releases | no, update first |

## Reporting a vulnerability

Please do not open a public issue for a security problem. Report it privately through [GitHub's vulnerability reporting](https://github.com/TheExeDEV/Skidlang/security/advisories/new) instead. If that does not work for you, write to the Discord user `__ncall` and ask for a private way to send the details.

Include what an attacker can do, the version of `skid`, the version of Windows, and the smallest program or project that shows it. Once a fix is released, the advisory is published with credit unless you ask otherwise.

## What counts

Problems in these places are security issues:

- **Reading a project**: `skid check` or `skid build` runs code of the project it reads, or writes outside its `build` directory
- **Memory safety**: the compiler accepts code without raw pointers that breaks memory, for example a use after a move
- **The standard library**: the web server, the JSON reader or another module can be broken by the data it receives
- **Releases**: an archive contains files that do not come from this repository or from the official LLVM release

What SkidLang does on purpose, so it is not a vulnerability by itself:

- `skid run` and `skid test` run the code of the project, so use them only with projects you trust
- raw pointers, `extern` functions, WinAPI and kernel calls are not checked, mistakes with them belong to the program
- `Std.Memory` reads and writes the memory of other processes when Windows allows it
