#!/bin/bash
# In the test container: the list shows the length of a recording that
# grows while the list is open, and reads it again up to LIVETIME (70 s)
# after the last change of its index file, as a cut on a different VDR
# seen over NFS needs it.
set -eu

CFG="/tmp/cfg"
VIDEO="/tmp/video"

function key() {
    local KEY
    for KEY in "$@"; do
        svdrpsend HITK "${KEY}" > /dev/null
        sleep 0.7
    done
}

# Waits until the log has more than COUNT lines matching PATTERN, or fails
# after LIMIT seconds.
function waitFor() {
    local PATTERN="$1"
    local COUNT="$2"
    local LIMIT="$3"
    local START="${SECONDS}"
    while [ "$(grep -c "${PATTERN}" /tmp/log || true)" -le "${COUNT}" ]
    do
        if [ $((SECONDS - START)) -ge "${LIMIT}" ]; then
            echo "timeout waiting for '${PATTERN}'"
            return 1
        fi
        sleep 0.5
    done
}

rm -rf /b
cp -R /p /b
rm -rf /b/.git
make -s -C /b install > /dev/null 2>&1
cp -a /video "${VIDEO}"
busybox syslogd -n -O /tmp/log &
mkdir -p "${CFG}" /tmp/cache
touch "${CFG}/channels.conf" "${CFG}/sources.conf"
echo 127.0.0.1 > "${CFG}/svdrphosts.conf"
echo "User1 @dupes" > "${CFG}/keymacros.conf"
vdr -c "${CFG}" -v "${VIDEO}" --cachedir=/tmp/cache --no-kbd -l 3 \
        -Pdummydev -Pdupes > /dev/null 2>&1 &
PID=$!
waitFor "dupes: counted" 0 300

# the list of the first recording in Neu
key User1
sleep 2
key Down Ok Ok Ok
waitFor "dupes: list of" 0 10
REC="$(grep "dupes: list of" /tmp/log | tail -n 1 \
        | sed -E 's/.*dupes: list of (.*) with [0-9]+ candidates.*/\1/')"
echo "list of ${REC}"
BEFORE="$(( $(stat -c %s "${REC}/index") / 8 ))"
printf '0:00:10.00\n0:01:00.00\n' > "${REC}/marks"

echo "-- the recording grows for 20 s while the list is open"
# as at the start of a cut, VDR's list of recordings changes
touch "${REC}/.timer" "${VIDEO}/.update"
for _ in $(seq 1 20); do
    head -c 80000 /dev/zero >> "${REC}/index"
    sleep 1
done
rm -f "${REC}/.timer"
LAST="$(date +%s)"
FINAL="$(( $(stat -c %s "${REC}/index") / 8 ))"
echo "frames before ${BEFORE}, after ${FINAL}"
waitFor "dupes: final length of " 0 120
LINE="$(grep -F "dupes: final length of ${REC}" /tmp/log | tail -n 1)"
SHOWN="$(echo "${LINE}" | sed -E 's/.*: ([0-9]+) frames/\1/')"
echo "final length shown: ${SHOWN} frames, $(( $(date +%s) - LAST )) s" \
        "after the last change"
if [ "${SHOWN}" == "${FINAL}" ]; then
    echo "ok    the final length"
else
    echo "FAIL  the final length"
fi
# only a rebuild of the list (logged) reads the marks, not the updates of
# the lengths after it
LOADS="$(awk '/dupes: list of/ { n = 0 } /loading .*\/marks/ { n++ }
        END { print n + 0 }' /tmp/log)"
echo "the marks were read ${LOADS} times after the last rebuild"
if [ "${LOADS}" -eq 0 ]; then
    echo "ok    the marks"
else
    echo "FAIL  the marks"
fi
[ -d "/proc/${PID}" ] && echo "vdr is still running" || echo "vdr crashed"
