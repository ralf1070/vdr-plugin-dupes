#!/bin/bash
# In the test container (vdr with the RecordingInfoKey patch): the key in
# VDR's recording info that opens the list of duplicates, for each setting.
set -eu

CFG="/tmp/cfg"

function startVdr() {
    local INFO_KEY="$1"
    : > /tmp/log
    printf 'dupes.InfoKey = %s\n' "${INFO_KEY}" > "${CFG}/setup.conf"
    vdr -c "${CFG}" -v /video --cachedir=/tmp/cache --no-kbd -l 3 \
            -Pdummydev -Pdupes > /dev/null 2>&1 &
    until grep -q "dupes: counted" /tmp/log; do
        sleep 1
    done
}

function stopVdr() {
    kill "$(pidof vdr)"
    while pidof vdr > /dev/null; do
        sleep 1
    done
}

function key() {
    local KEY
    for KEY in "$@"; do
        svdrpsend HITK "${KEY}" > /dev/null
        sleep 0.7
    done
}

# Opens the info of the first recording in Neu and presses the given key.
# The recordings menu opens in the folder it was left in, so only once per
# start of vdr.
function pressInInfo() {
    key Recordings
    sleep 1.5
    key Down Ok Ok Blue "$1"
    sleep 1
}

function report() {
    local LINES
    LINES="$(grep -E "dupes: list|replay" /tmp/log || true)"
    if [ -z "${LINES}" ]; then
        echo "(nothing)"
        return 0
    fi
    echo "${LINES}" | sed "s/.*vdr: //" | cut -c1-60
}

rm -rf /b
cp -R /p /b
rm -rf /b/.git
make -s -C /b install > /dev/null 2>&1
busybox syslogd -n -O /tmp/log &
mkdir -p "${CFG}" /tmp/cache
touch "${CFG}/channels.conf" "${CFG}/sources.conf"
echo 127.0.0.1 > "${CFG}/svdrphosts.conf"

echo "-- InfoKey 3 (yellow), Yellow:"
startVdr 3
pressInInfo Yellow
report
stopVdr
echo "-- InfoKey 3, Red plays:"
startVdr 3
pressInInfo Red
report
stopVdr
echo "-- InfoKey 1 (red), Red:"
startVdr 1
pressInInfo Red
report
stopVdr
echo "-- InfoKey 0 (none), Yellow:"
startVdr 0
pressInInfo Yellow
report
stopVdr
