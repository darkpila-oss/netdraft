#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Downloads the test files that are not ours to distribute into tests/downloads/ (not in git).
# fdo73908.vsd: Visio 2003 drawing from the test suite of libvisio.
set -e
dir="$(dirname "$0")/../tests/downloads"
mkdir -p "$dir"
curl -fsSL --retry 3 -o "$dir/fdo73908.vsd.part" \
    https://raw.githubusercontent.com/LibreOffice/libvisio/master/src/test/data/fdo73908.vsd
echo "1af682d5fc1e2f01bd9e9dbc89d2075bca08713ab7dcf1621ceb8d874032700c  $dir/fdo73908.vsd.part" | sha256sum -c - 2>/dev/null ||
    echo "1af682d5fc1e2f01bd9e9dbc89d2075bca08713ab7dcf1621ceb8d874032700c  $dir/fdo73908.vsd.part" | shasum -a 256 -c -
mv "$dir/fdo73908.vsd.part" "$dir/fdo73908.vsd"
