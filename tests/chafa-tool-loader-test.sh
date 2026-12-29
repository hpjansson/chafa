#!/bin/sh

[ "x${srcdir}" = "x" ] && srcdir="."
. "${srcdir}/chafa-tool-test-common.sh"

tool_args="-f sixel --threads 12 --animate no"
compare_args="-f symbols -c 256 --animate no"
extensions="$(get_supported_loaders)"

for ext in $extensions; do
    [ "x${ext}" = "ximagemagick" ] && continue
    [ "x${ext}" = "xcoregraphics" ] && continue

    if [ "x${ext}" = "xheif" ]; then
        # libheif loads its codecs as plugins at run time, so a build with
        # the HEIF loader can still lack a decoder for the sample. Let's be
        # lenient.

        cmd="$tool $tool_args ${top_srcdir}/tests/data/good/pixel.heif >/dev/null"
        echo "$cmd" >&2
        sh -c "$cmd"
        result=$?

        if [ $result -eq 2 ]; then
            echo "NOTE: The HEIF loader is built, but libheif could not decode pixel.heif." >&2
            echo "      It probably lacks an AV1 decoder plugin (e.g. libheif-plugin-aomdec" >&2
            echo "      or libheif-plugin-dav1d). Skipping the HEIF loader test." >&2
            continue
        fi

        [ $result -ne 0 ] && exit $result
        continue
    fi

    run_cmd_single_file "$tool $tool_args" "good/pixel.$ext" || exit $?

    # A JPEG file that stops halfway through the image data
    if [ "x${ext}" = "xjpeg" ]; then
        run_cmd_single_file "$tool $tool_args" "good/noise-32x32-truncated.$ext" || exit $?
    fi

    if [ "x${ext}" = "xtiff" ]; then
        # A grayscale image without the SamplesPerPixel field
        run_cmd_single_file "$tool $tool_args" "good/noise-32x32-gray.$ext" || exit $?

        # Uncompressed tiles whose size isn't a multiple of 1 KB
        run_cmd_same_output "$tool $compare_args" "good/noise-32x32-tiled.$ext" "good/noise-32x32.png"

        # A semitransparent pixel with unassociated alpha
        run_cmd_same_output "$tool $compare_args" "good/pixel-alpha.$ext" "good/pixel-alpha.png"

        # An image that's stored on its side
        run_cmd_same_output "$tool $compare_args" "good/noise-32x32-rotated.$ext" "good/noise-32x32.png"
    fi
done
