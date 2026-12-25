#!/bin/bash
# Runs missions with real game data and reports crashes. Not part of CTest, the game data can't be in the repository.
#   tests/run_missions.sh <mc2> <mc2res library> <data folder> <seconds> [missions...]
# The data folder is the one with mission.fst and assets/. Best with a build of the "asan" preset.
# Needs Xvfb. JOBS sets how many run at once (default: a third of the processors).
set -u
if [ $# -lt 4 ]; then sed -n '2,5s/^# *//p' "$0"; exit 2; fi
game=$(realpath "$1") res=$(realpath "$2") data=$(realpath "$3") seconds=$4; shift 4
shaders=$(realpath "$(dirname "$0")/../shaders")
missions=("$@")
[ ${#missions[@]} -gt 0 ] || for i in $(seq 24); do missions+=("$(printf mc2_%02d "$i")"); done
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
export game res data seconds shaders work

run() {
	dir=$work/$1; mkdir -p "$dir/home"; cd "$dir" || exit 1
	for f in "$data"/*; do ln -s "$f" .; done
	rm -rf shaders; cp -r "$shaders" .; ln -sf "$res" .
	# the first start only checks the hardware and writes the settings
	for args in "" "-mission $1"; do
		limit=$seconds; [ -n "$args" ] || limit=15
		HOME=$dir/home SDL_AUDIODRIVER=dummy LP_NUM_THREADS=1 \
		ASAN_OPTIONS=detect_leaks=0:alloc_dealloc_mismatch=0 UBSAN_OPTIONS=print_stacktrace=0 \
			timeout "$limit" xvfb-run -a -s "-screen 0 1280x1024x24 -noreset" "$game" $args > log.txt 2>&1
		code=$?
	done
	if [ $code = 124 ] && ! grep -aq 'ERROR: AddressSanitizer' log.txt; then echo "ok     $1"
	else echo "FAILED $1 (exit code $code)"; grep -a -A8 'ERROR: AddressSanitizer' log.txt; tail -n 3 log.txt; fi
}
export -f run
jobs=${JOBS:-$(( ($(nproc) + 2) / 3 ))}
printf '%s\n' "${missions[@]}" | xargs -P "$jobs" -I{} bash -c 'run {}' | tee "$work/result"
! grep -q '^FAILED' "$work/result"
