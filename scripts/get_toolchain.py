import argparse
import compression.zstd
import hashlib
import pathlib
import shutil
import sys
import tarfile
import tempfile
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
LICENSE = ROOT / "third_party" / "llvm" / "LICENSE.TXT"
VERSION = "23.1.4"
NAME = f"clang+llvm-{VERSION}-x86_64-pc-windows-msvc"
URL = f"https://github.com/llvm/llvm-project/releases/download/llvmorg-{VERSION}/{NAME}.tar.zst"
DIGEST = "1a3f2f998e230b5791cc4e2bfe11a1f7c07fe42c96ff44f227c9db0bedfaf091"
TOOLS = ("clang.exe", "lld-link.exe")
WINDOW_OPTIONS = {compression.zstd.DecompressionParameter.window_log_max: 31}


def download_archive(target):
	with urllib.request.urlopen(URL) as response, target.open("wb") as file:
		shutil.copyfileobj(response, file)

	with target.open("rb") as file:
		found = hashlib.file_digest(file, "sha256").hexdigest()

	if found != DIGEST:
		raise SystemExit(f"{URL} has the checksum {found}, expected {DIGEST}")


def extract_tools(archive, output):
	with compression.zstd.open(archive, "rb", options=WINDOW_OPTIONS) as stream, tarfile.open(fileobj=stream, mode="r:") as reader:
		for tool in TOOLS:
			with reader.extractfile(f"{NAME}/bin/{tool}") as source, (output / tool).open("wb") as target:
				shutil.copyfileobj(source, target)


def main():
	parser = argparse.ArgumentParser(description="Download the LLVM tools that skid runs, needs Python 3.14")
	parser.add_argument("--output", type=pathlib.Path, default=ROOT / "toolchain")
	arguments = parser.parse_args()

	if all((arguments.output / tool).exists() for tool in TOOLS):
		print(f"{arguments.output} is ready")
		return 0

	arguments.output.mkdir(parents=True, exist_ok=True)

	with tempfile.TemporaryDirectory() as directory:
		archive = pathlib.Path(directory) / "llvm.tar.zst"
		download_archive(archive)
		extract_tools(archive, arguments.output)

	shutil.copy(LICENSE, arguments.output)
	print(f"LLVM {VERSION} is in {arguments.output}")
	return 0


if __name__ == "__main__":
	sys.exit(main())
