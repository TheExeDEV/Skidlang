# Security policy

## Supported versions

| Version | Supported |
| --- | --- |
| latest release | yes |
| older releases | no, update first |

## Reporting a vulnerability

Do not open a public issue for a vulnerability. Report it privately through [a new advisory](https://github.com/TheExeDEV/Skidlang/security/advisories/new). Only the maintainers see the report.

Please include the version of `skid`, what an attacker can do and what they need for it, and the smallest program or project that shows the problem.

## What counts

- `skid check` or `skid build` runs code of the project it reads, or writes outside its `build` directory.
- The compiler accepts code without raw pointers that breaks memory safety, for example a use after a move.
- A module of the standard library, such as the web server or the JSON reader, can be broken by the data it receives.
- A release contains files that do not come from this repository or from the official LLVM release.

Mistakes with raw pointers, WinAPI calls and kernel functions in your own program are not vulnerabilities of SkidLang.
