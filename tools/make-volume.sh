#!/bin/bash
# Builds a Docker volume with a video directory VDR can scan, from the data
# of fetch-data.sh: the info and marks files, and sparse index files of the
# right size (VDR takes the length of a recording from the size of its index
# and never reads it unless the recording is replayed).
#
# Usage: make-volume.sh DATADIR [VOLUME] [IMAGE]
#   VOLUME defaults to dupesvideo, IMAGE to vdrcuttest (any image with bash,
#   tar and truncate will do).
set -euo pipefail
DATA=$(cd "$1" && pwd)
VOLUME=${2:-dupesvideo}
IMAGE=${3:-vdrcuttest}
docker volume create "$VOLUME" >/dev/null
docker run --rm -v "$VOLUME":/video -v "$DATA":/data:ro "$IMAGE" bash -c '
  cd /video &&
  tar -xzf /data/info.tgz &&
  tar -xzf /data/infovdr.tgz &&
  tr "\0" "\n" < /data/index-sizes.bin | while IFS=$(printf "\t") read -r size path; do
    [ -d "$path" ] && truncate -s "$size" "$path/index"
  done
  echo "$(find . -name "*.rec" -type d | wc -l) recordings, $(find . -name index | wc -l) index files"'
