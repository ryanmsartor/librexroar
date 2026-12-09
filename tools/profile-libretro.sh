#!/usr/bin/env bash
set -euo pipefail

usage() {
	echo "Usage: $0 [--record PERF_DATA] -- COMMAND [ARG...]" >&2
	exit 2
}

mode=stat
perf_data=
if [[ ${1:-} == --record ]]; then
	mode=record
	perf_data=${2:-}
	[[ -n "$perf_data" ]] || usage
	shift 2
fi
[[ ${1:-} == -- ]] || usage
shift
(("$#")) || usage

if ! command -v perf >/dev/null 2>&1; then
	echo "perf is required (install the Linux perf tools package)." >&2
	exit 1
fi

if [[ $mode == record ]]; then
	exec perf record -g -o "$perf_data" -- "$@"
fi
exec perf stat -d -- "$@"
