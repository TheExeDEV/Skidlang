import argparse
import concurrent.futures
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent
FIXTURES = ROOT / "fixtures"
EXAMPLES = ROOT.parent / "examples"
LIBRARY = ROOT.parent / "library"
DOCUMENTS = (ROOT.parent / "README.md", *sorted((ROOT.parent / "docs").glob("*.md")))
SNIPPET_PATTERN = re.compile(r"^```skid\n(.*?)^```$", re.MULTILINE | re.DOTALL)
IS_WINDOWS = os.name == "nt"
PROCESS_TIMEOUT = 120
SERVER_PORT = 8080
SERVER_ATTEMPTS = 60
EXPECTED_CODES = {"Panic": 101, "Overflow": 101}
EXPECTED_UNIT_TEXTS = ("ok      adds numbers", "FAILED  fails on purpose", "FAILED  leaks on purpose, 1 blocks leaked", "1 passed, 2 failed")
TEMPLATE_FLAGS = {"Program": (), "Library": ("--dll",), "Driver": ("--driver",), "Web": ("--web",), "Package": ("--package",)}
TEMPLATE_SUFFIXES = {"Program": ".exe", "Library": ".dll", "Driver": ".sys", "Web": ".exe"}


def run_process(arguments, directory=None):
	arguments = get_launch_line(arguments[0]) + list(arguments[1:])
	process = subprocess.run([str(argument) for argument in arguments], capture_output=True, timeout=PROCESS_TIMEOUT, cwd=directory, env=get_environment())
	text = (process.stdout + process.stderr).decode("utf-8", "replace").replace("\r\n", "\n")
	return process.returncode, text


def get_environment():
	return {**os.environ, "WINEDEBUG": "-all"}


def get_launch_line(path):
	is_foreign = not IS_WINDOWS and pathlib.Path(path).suffix == ".exe"

	return ["wine", path] if is_foreign else [path]


def check_equal(expected, found):
	if expected != found:
		raise AssertionError(f"expected:\n{expected}\nfound:\n{found}")


def check_contains(part, text):
	if part not in text:
		raise AssertionError(f"expected to find: {part}\nin:\n{text}")


def copy_fixture(source, directory):
	for file in source.parent.glob(source.stem + ".*"):
		shutil.copy(file, directory)

	return directory / source.name


def test_failure(skid, source, directory):
	target = copy_fixture(source, directory)
	arguments = source.with_suffix(".args")
	flags = arguments.read_text("utf-8").split() if arguments.exists() else []
	code, text = run_process([skid, "check", target, *flags])
	check_equal(1, code)
	check_contains(source.with_suffix(".txt").read_text("utf-8").strip(), text)


def test_program(skid, source, directory, profile):
	target = copy_fixture(source, directory)
	flags = ["--release"] if profile == "release" else []
	code, text = run_process([skid, "build", target, *flags])
	check_equal((0, ""), (code, text if code else ""))
	code, text = run_process([directory / "build" / profile / f"{source.stem}.exe"], directory)
	expected = source.with_suffix(f".{profile}.txt")
	expected = expected if expected.exists() else source.with_suffix(".txt")
	check_equal(expected.read_text("utf-8").strip(), text.strip())
	check_equal(EXPECTED_CODES.get(source.stem, 0), code)


def test_unit(skid, source, directory):
	code, text = run_process([skid, "test", copy_fixture(source, directory)])
	check_equal(1, code)
	for part in EXPECTED_UNIT_TEXTS:
		check_contains(part, text)


def test_template(skid, name, directory):
	code, text = run_process([skid, "new", "Sample", *TEMPLATE_FLAGS[name]], directory)
	check_equal((0, ""), (code, text if code else ""))
	for profile, flags in (("debug", []), ("release", ["--release"])):
		code, text = run_process([skid, "build", directory / "Sample", *flags])
		check_equal((0, ""), (code, text if code else ""))
		artifact = directory / "Sample" / "build" / profile / f"Sample{TEMPLATE_SUFFIXES[name]}"
		check_equal(b"MZ", artifact.read_bytes()[:2])


def test_package(skid, directory):
	code, text = run_process([skid, "new", "JsonTools", "--package"], directory)
	check_equal((0, ""), (code, text if code else ""))
	code, text = run_process([skid, "test", directory / "JsonTools"])
	check_equal(0, code)
	check_contains("1 passed, 0 failed", text)
	code, text = run_process([skid, "build", directory / "JsonTools"])
	check_equal(1, code)
	check_contains("a package is built together with", text)


def test_project(skid, source, directory):
	target = directory / source.name
	shutil.copytree(source, target)
	expected = (source / "Expected.txt").read_text("utf-8").strip()
	code, text = run_process([skid, "run", target])
	if expected.startswith("error: "):
		check_equal(1, code)
		check_contains(expected.removeprefix("error: "), text.replace("\\", "/"))
	else:
		check_equal((0, expected), (code, text.strip()))


def test_library(skid, directory):
	test_template(skid, "Library", directory)
	shutil.copy(directory / "Sample" / "build" / "release" / "Sample.dll", directory)
	source = directory / "Caller.skid"
	source.write_text('extern "Sample.dll"\n{\n\tfn add_numbers(left: i32, right: i32) -> i32\n}\n\nfn main()\n{\n\tprint(add_numbers(40, 2))\n}\n', "utf-8")
	code, text = run_process([skid, "build", source])
	check_equal((0, ""), (code, text if code else ""))
	shutil.copy(directory / "build" / "debug" / "Caller.exe", directory)
	code, text = run_process([directory / "Caller.exe"], directory)
	check_equal((0, "42"), (code, text.strip()))


def test_server(skid, directory):
	test_template(skid, "Web", directory)
	source = directory / "Sample" / "src" / "Main.skid"
	source.write_text(source.read_text("utf-8").replace('\topen_window("http://127.0.0.1:{PORT}/")\n', ""), "utf-8")
	code, text = run_process([skid, "build", directory / "Sample"])
	check_equal((0, ""), (code, text if code else ""))
	server = subprocess.Popen([str(part) for part in get_launch_line(directory / "Sample" / "build" / "debug" / "Sample.exe")], env=get_environment())
	try:
		check_contains("<!doctype html>", read_page("/"))
		check_equal('{"message": "Hello, Мир!"}', read_page("/api/hello?name=%D0%9C%D0%B8%D1%80"))
	finally:
		server.kill()
		server.wait()


def read_page(path):
	opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
	for attempt in range(SERVER_ATTEMPTS):
		try:
			with opener.open(f"http://127.0.0.1:{SERVER_PORT}{path}", timeout=5) as response:
				return response.read().decode("utf-8")
		except OSError:
			if attempt + 1 == SERVER_ATTEMPTS:
				raise
			time.sleep(0.25)


def test_example(skid, source, directory):
	target = directory / source.name
	shutil.copytree(source, target, ignore=shutil.ignore_patterns("build"))
	code, text = run_process([skid, "build", target, "--release"])
	check_equal((0, ""), (code, text if code else ""))


def test_declarations(skid, directory):
	shutil.copy(LIBRARY / "Std" / "Win32.skid", directory)
	source = directory / "Main.skid"
	source.write_text("import Win32\n\nfn main() {}\n", "utf-8")
	code, text = run_process([skid, "check", source])
	check_equal((0, ""), (code, text if code else ""))


def test_document(skid, source, directory):
	for index, snippet in enumerate(SNIPPET_PATTERN.findall(source.read_text("utf-8")), 1):
		target = directory / f"Snippet{index}.skid"
		target.write_text(snippet, "utf-8")
		code, text = run_process([skid, "check", target])
		check_equal((0, ""), (code, f"snippet {index}\n{text}" if code else ""))


def get_cases(skid):
	cases = {}
	for source in sorted((FIXTURES / "Fail").glob("*.skid")):
		cases[f"Fail/{source.stem}"] = lambda directory, source=source: test_failure(skid, source, directory)

	for source in sorted((FIXTURES / "Run").glob("*.skid")):
		for profile in ("debug", "release"):
			cases[f"Run/{source.stem}/{profile}"] = lambda directory, source=source, profile=profile: test_program(skid, source, directory, profile)

	for source in sorted(EXAMPLES.iterdir()) if EXAMPLES.exists() else ():
		cases[f"Example/{source.name}"] = lambda directory, source=source: test_example(skid, source, directory)

	for source in sorted((FIXTURES / "Project").iterdir()):
		cases[f"Project/{source.name}"] = lambda directory, source=source: test_project(skid, source, directory)

	for source in DOCUMENTS:
		cases[f"Document/{source.stem}"] = lambda directory, source=source: test_document(skid, source, directory)

	cases["Library/Win32"] = lambda directory: test_declarations(skid, directory)
	cases["Unit/Suite"] = lambda directory: test_unit(skid, FIXTURES / "Unit" / "Suite.skid", directory)
	cases["Template/Program"] = lambda directory: test_template(skid, "Program", directory)
	cases["Template/Driver"] = lambda directory: test_template(skid, "Driver", directory)
	cases["Template/Package"] = lambda directory: test_package(skid, directory)
	cases["Template/Library"] = lambda directory: test_library(skid, directory)
	cases["Template/Web"] = lambda directory: test_server(skid, directory)
	return cases


def run_case(action):
	with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as directory:
		try:
			action(pathlib.Path(directory))
		except (AssertionError, OSError, subprocess.SubprocessError) as error:
			return str(error) or type(error).__name__

	return None


def show_annotation(name, message):
	if os.environ.get("GITHUB_ACTIONS") == "true":
		text = message.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
		print(f"::error title={name}::{text}")


def main():
	reader = argparse.ArgumentParser()
	reader.add_argument("--skid", default=shutil.which("skid") or "skid")
	reader.add_argument("--jobs", type=int, default=os.cpu_count())
	reader.add_argument("filters", nargs="*")
	arguments = reader.parse_args()
	cases = get_cases(pathlib.Path(arguments.skid).resolve())
	chosen = {name: action for name, action in cases.items() if not arguments.filters or any(part in name for part in arguments.filters)}
	failures = 0
	with concurrent.futures.ThreadPoolExecutor(arguments.jobs) as pool:
		results = {name: pool.submit(run_case, action) for name, action in chosen.items()}
		for name, result in results.items():
			message = result.result()
			failures += message is not None
			print(f"{'ok    ' if message is None else 'FAILED'} {name}")
			if message:
				print(message)
				show_annotation(name, message)

	print(f"{len(chosen) - failures} passed, {failures} failed")
	return 1 if failures or not chosen else 0


if __name__ == "__main__":
	sys.exit(main())
