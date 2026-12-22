import argparse
import datetime
import hashlib
import pathlib
import re
import subprocess
import sys
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
CMAKE = ROOT / "CMakeLists.txt"
CHANGELOG = ROOT / "CHANGELOG.md"
TOOLCHAIN = ROOT / "toolchain"
TOOLCHAIN_FILES = ("clang.exe", "lld-link.exe", "LICENSE.TXT")
PACKAGED = ("LICENSE", "README.md", "CHANGELOG.md", "docs", "examples", "third_party/tomlplusplus/LICENSE")
CHECKSUMS = "SHA256SUMS"
TAG_PREFIX = "refs/tags/"
UNRELEASED = "## [Unreleased]"
VERSION_PATTERN = re.compile(r"^\d+\.\d+\.\d+$")
PROJECT_PATTERN = re.compile(r"(project\(SkidLang VERSION )(\d+\.\d+\.\d+)")


def get_version():
	match = PROJECT_PATTERN.search(CMAKE.read_text("utf-8"))

	if not match:
		raise SystemExit("CMakeLists.txt has no project version")

	return match.group(2)


def parse_version(version):
	if not VERSION_PATTERN.match(version):
		raise SystemExit(f"invalid version: {version}")

	return tuple(int(part) for part in version.split("."))


def get_next(version):
	major, minor, patch = parse_version(version)
	patch += 1

	if patch == 10:
		patch = 0
		minor += 1

	if minor == 10:
		minor = 0
		major += 1

	return f"{major}.{minor}.{patch}"


def get_notes(version):
	lines = CHANGELOG.read_text("utf-8").splitlines()
	start = next((index for index, line in enumerate(lines) if line.startswith(f"## [{version}]")), None)

	if start is None:
		raise SystemExit(f"CHANGELOG.md has no section for {version}")

	end = next((index for index in range(start + 1, len(lines)) if lines[index].startswith("## ")), len(lines))

	return "\n".join(lines[start + 1:end]).strip()


def command_bump(arguments):
	current = get_version()
	version = arguments.version or get_next(current)

	if parse_version(version) <= parse_version(current):
		raise SystemExit(f"{version} is not newer than {current}")

	changes = CHANGELOG.read_text("utf-8")

	if UNRELEASED not in changes:
		raise SystemExit(f"CHANGELOG.md has no {UNRELEASED} section")

	date = datetime.date.today().isoformat()
	CHANGELOG.write_text(changes.replace(UNRELEASED, f"{UNRELEASED}\n\n## [{version}] - {date}", 1), "utf-8", newline="\n")
	CMAKE.write_text(PROJECT_PATTERN.sub(lambda match: match.group(1) + version, CMAKE.read_text("utf-8")), "utf-8", newline="\n")
	print(version)


def command_notes(arguments):
	print(get_notes(get_version()))


def command_check(arguments):
	version = get_version()

	if arguments.ref.startswith(TAG_PREFIX) and arguments.ref != f"{TAG_PREFIX}v{version}":
		raise SystemExit(f"the tag must be v{version}, found {arguments.ref.removeprefix(TAG_PREFIX)}")

	command = ["gh", "api", f"repos/{arguments.repository}/releases", "--paginate", "--jq", ".[].tag_name"]
	released = subprocess.run(command, capture_output=True, text=True, check=True).stdout.split()
	print(f"version={version}")
	print(f"is_new={str(f'v{version}' not in released).lower()}")


def command_package(arguments):
	arguments.output.mkdir(parents=True, exist_ok=True)
	files = {"skid.exe": arguments.skid, **{f"toolchain/{name}": TOOLCHAIN / name for name in TOOLCHAIN_FILES}}

	for name in PACKAGED:
		tracked = subprocess.run(["git", "ls-files", "-z", name], cwd=ROOT, capture_output=True, text=True, encoding="utf-8", check=True).stdout
		files.update({file: ROOT / file for file in tracked.split("\0") if file})

	target = arguments.output / f"SkidLang-{get_version()}-win-x64.zip"

	with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as archive:
		for name, path in files.items():
			archive.write(path, f"SkidLang/{name}")

	line = f"{hashlib.sha256(target.read_bytes()).hexdigest()}  {target.name}\n"
	target.with_name(f"{target.name}.sha256").write_text(line, "utf-8", newline="\n")
	print(target)


def command_checksums(arguments):
	lines = [path.read_text("utf-8") for path in sorted(arguments.directory.glob("*.sha256"))]
	(arguments.directory / CHECKSUMS).write_text("".join(lines), "utf-8", newline="\n")


def main():
	parser = argparse.ArgumentParser(description="SkidLang release helper")
	commands = parser.add_subparsers(dest="command", required=True)

	bump = commands.add_parser("bump", help="raise the version, 0.0.9 is followed by 0.1.0")
	bump.add_argument("version", nargs="?")
	bump.set_defaults(handler=command_bump)

	commands.add_parser("notes", help="print the changes of the current version").set_defaults(handler=command_notes)

	check = commands.add_parser("check", help="tell whether the current version is released")
	check.add_argument("--repository", required=True)
	check.add_argument("--ref", default="")
	check.set_defaults(handler=command_check)

	package = commands.add_parser("package", help="make the archive that users download")
	package.add_argument("--skid", type=pathlib.Path, required=True)
	package.add_argument("--output", type=pathlib.Path, required=True)
	package.set_defaults(handler=command_package)

	checksums = commands.add_parser("checksums", help="join the checksums of all release files")
	checksums.add_argument("directory", type=pathlib.Path)
	checksums.set_defaults(handler=command_checksums)

	arguments = parser.parse_args()
	arguments.handler(arguments)

	return 0


if __name__ == "__main__":
	sys.exit(main())
