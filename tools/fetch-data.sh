#!/bin/bash
# Fetches what the comparison needs from a VDR's video directory, read only:
# every info/info.vdr and marks file, and the size of every index file.
#
# Usage: fetch-data.sh HOST VIDEODIR DESTDIR
#   e.g. fetch-data.sh myvdr /srv/vdr/video ~/dupes-data
#
# DESTDIR gets info.tgz, infovdr.tgz and index-sizes.bin (NUL separated
# "<size>\t<directory>" entries). Names are kept as bytes: some recordings
# have names that are not valid UTF-8, which macOS can't unpack - leave the
# archives packed (the prototype reads them as they are) or unpack them on
# Linux (make-volume.sh).
set -euo pipefail
HOST=$1
VIDEODIR=$2
DEST=$3
mkdir -p "$DEST"
ssh "$HOST" "cd '$VIDEODIR' && find . -path '*.rec/*' \( -name info -o -name marks \) -print0 2>/dev/null | tar -cz --null --no-recursion -T - 2>/dev/null" > "$DEST/info.tgz"
ssh "$HOST" "cd '$VIDEODIR' && find . -path '*.rec/*' -name info.vdr -print0 2>/dev/null | tar -cz --null --no-recursion -T - 2>/dev/null" > "$DEST/infovdr.tgz"
ssh "$HOST" "cd '$VIDEODIR' && find . -path '*.rec/index' -printf '%s\t%h\0' 2>/dev/null" > "$DEST/index-sizes.bin"
ls -l "$DEST"
