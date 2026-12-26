#!/bin/sh

[ "x${srcdir}" = "x" ] && srcdir="."
. "${srcdir}/chafa-tool-test-common.sh"

# Test frame delays without having to wait for them. With --speed max, nothing
# sleeps, but the delays still count towards --duration. The animation always
# plays once in full, and then repeats until the duration is reached. We print
# one 'X' per frame, so the number of 'X'es tells us which delays were used.

count_frames () {
    cmd="$tool -f symbols --symbols 0x58 --fill none -c none --size 1x1 --animate on --speed max --duration $2 ${top_srcdir}/tests/data/$1"
    echo "$cmd" >&2
    n_frames="$(sh -c "$cmd" | tr -cd X | wc -c)"
}

expect_frames () {
    count_frames "$1" "$2"
    [ $n_frames -eq $3 ] && return
    echo "$1: Expected $3 frames in $2s, got $n_frames." >&2
    exit 1
}

extensions="$(get_supported_loaders)"

for ext in $extensions; do
    [ "x${ext}" = "xwebp" ] || continue

    # The delays are 1s, 2s and 4s, so the frames end at 1s, 3s and 7s, and in
    # the second round at 8s, 10s and 14s.

    expect_frames "good/anim-delays.$ext" 7 3
    expect_frames "good/anim-delays.$ext" 7.5 4
    expect_frames "good/anim-delays.$ext" 9 5
    expect_frames "good/anim-delays.$ext" 13 6
done
