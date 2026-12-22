#!/usr/bin/env bash
set -euo pipefail

llvm_version=22
llvm_directory="/usr/lib/llvm-$llvm_version/bin"

if [ ! -x "$llvm_directory/lld-link" ]; then
	installer="$(mktemp)"
	curl -fsSL -o "$installer" https://apt.llvm.org/llvm.sh
	sudo bash "$installer" "$llvm_version"
fi

sudo apt-get update
sudo apt-get install -y wine
WINEDEBUG=-all wineboot --init
wineserver --wait

if [ -n "${GITHUB_PATH:-}" ]; then
	echo "$llvm_directory" >> "$GITHUB_PATH"
fi
