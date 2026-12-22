#!/bin/sh
# Collects the interface strings from the sources into translations/*.ts.
# Run it after changing texts in the code, then translate the new entries
# with Qt Linguist (or any text editor: .ts files are XML).
# netdraft_en.ts only holds plural forms ("1 shape" / "2 shapes"): the texts
# in the code are already English.
# Needs lupdate from Qt 6 (Debian/Ubuntu: qt6-l10n-tools).
set -e
cd "$(dirname "$0")/.."
LUPDATE=${LUPDATE:-$(command -v lupdate6 || command -v lupdate || echo /usr/lib/qt6/bin/lupdate)}
for ts in translations/netdraft_*.ts; do
    case "$ts" in
        *_en.ts) "$LUPDATE" -locations relative -no-obsolete -pluralonly src -ts "$ts" ;;
        *)       "$LUPDATE" -locations relative -no-obsolete src -ts "$ts" ;;
    esac
done
