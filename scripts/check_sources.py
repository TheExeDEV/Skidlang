import argparse
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE_PATTERNS = ("src/**/*.cpp", "src/**/*.hpp", "benchmarks/*.cpp")
LINE_LIMIT = 140
COMMENT_PATTERN = re.compile(r"^\s*(//|/\*)")
EMAIL_PATTERN = re.compile(rb"[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+\.[A-Za-z]{2,}")
ALLOWED_EMAIL = b"@users.noreply.github.com"
VENDORED = "third_party/"
VERSION_PATTERN = re.compile(r"^[+-]project\(SkidLang VERSION", re.MULTILINE)


def run_git(*arguments):
	return subprocess.run(["git", *arguments], cwd=ROOT, capture_output=True, text=True, encoding="utf-8", check=True).stdout


def get_sources():
	return sorted(path for pattern in SOURCE_PATTERNS for path in ROOT.glob(pattern))


def find_format_problems():
	process = subprocess.run(["clang-format", "--dry-run", "--Werror", *map(str, get_sources())], capture_output=True, text=True)

	return [process.stderr.strip() or "clang-format failed"] if process.returncode else []


def find_line_problems():
	problems = []

	for path in get_sources():
		for number, line in enumerate(path.read_text("utf-8").splitlines(), 1):
			place = f"{path.relative_to(ROOT).as_posix()}:{number}"

			if COMMENT_PATTERN.match(line):
				problems.append(f"{place}: comments are not used, names explain the code")

			if len(line.expandtabs(4)) > LINE_LIMIT:
				problems.append(f"{place}: the line is longer than {LINE_LIMIT} characters")

	return problems


def find_file_problems():
	problems = []

	for name in run_git("ls-files", "-z").split("\0"):
		if not name or name.startswith(VENDORED) or not (ROOT / name).is_file():
			continue

		content = (ROOT / name).read_bytes()

		if b"\0" in content:
			continue

		if b"\r\n" in content:
			problems.append(f"{name}: line endings are CRLF, expected LF")

		if any(not email.endswith(ALLOWED_EMAIL) for email in EMAIL_PATTERN.findall(content)):
			problems.append(f"{name}: contains an email address")

	return problems


def find_version_problems(base):
	is_changed = VERSION_PATTERN.search(run_git("diff", "--unified=0", f"{base}...HEAD", "--", "CMakeLists.txt"))

	return ["CMakeLists.txt: the version is raised by a release, not by a pull request"] if is_changed else []


def main():
	parser = argparse.ArgumentParser(description="Check the project rules")
	parser.add_argument("--base", help="check only that the version is the same as in this commit")
	arguments = parser.parse_args()
	problems = find_version_problems(arguments.base) if arguments.base else [*find_format_problems(), *find_line_problems(), *find_file_problems()]

	for problem in problems:
		print(problem)

	return 1 if problems else 0


if __name__ == "__main__":
	sys.exit(main())
