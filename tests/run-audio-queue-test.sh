#!/usr/bin/env bash
set -euo pipefail

repo_root=$(cd "$(dirname "$0")/.." && pwd)
compiler=${CC:-cc}
temporary_directory=$(mktemp -d)
cleanup() {
	rm -f "$temporary_directory/audio-queue-test"
	rmdir "$temporary_directory"
}
trap cleanup EXIT

"$compiler" -std=c11 -O2 -Wall -Wextra -Werror \
	-I "$repo_root/libretro" \
	"$repo_root/tests/audio_queue_test.c" \
	-o "$temporary_directory/audio-queue-test"
"$temporary_directory/audio-queue-test"
