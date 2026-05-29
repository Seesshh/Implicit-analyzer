#!/usr/bin/env bash
# eval/fetch_oss.sh
#
# Clones three small, well-known C/C++ codebases with documented
# implicit-conversion CVEs, into eval/corpora/.  These are the targets used
# for Deliverable 4.
#
# We pick small repos so the evaluation runs in minutes, not hours:
#   - zlib       (compression; CVE history around length math)
#   - libpng     (image decode; CVE-2015-8540 negative index)
#   - libtiff    (image decode; CVE-2014-8128, CVE-2016-9533)
#
# Usage:  ./eval/fetch_oss.sh
# Then:   python3 eval/run_evaluation.py \
#             --target zlib=eval/corpora/zlib \
#             --target libpng=eval/corpora/libpng \
#             --target libtiff=eval/corpora/libtiff \
#             --file-limit 60 \
#             --out eval/results

set -e

CORPORA="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/corpora"
mkdir -p "$CORPORA"

clone() {
    local url="$1" dir="$2"
    if [[ -d "$CORPORA/$dir" ]]; then
        echo "  $dir already present, skipping"
    else
        echo "  cloning $dir ..."
        git clone --depth 1 "$url" "$CORPORA/$dir"
    fi
}

echo "Fetching OSS corpora into $CORPORA"
clone https://github.com/madler/zlib.git        zlib
clone https://github.com/pnggroup/libpng.git     libpng
clone https://gitlab.com/libtiff/libtiff.git     libtiff

echo
echo "Done. Now run:"
echo "  python3 eval/run_evaluation.py \\"
echo "    --target zlib=eval/corpora/zlib \\"
echo "    --target libpng=eval/corpora/libpng \\"
echo "    --target libtiff=eval/corpora/libtiff \\"
echo "    --file-limit 60 --out eval/results"
