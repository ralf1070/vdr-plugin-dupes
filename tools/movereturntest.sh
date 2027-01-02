#!/bin/bash
# In the test container: a list opened from VDR's recording info, a replay
# from it, then the recording replaces a duplicate in a different folder.
# Leaving the list must lead to the folder it was opened from, at the
# recording VDR's menu shows after the moved one (or before it, if it was
# the last). "name" as the argument sorts that folder by name first.
set -eu

SORT="${1:-time}"
CFG="/tmp/cfg"
VIDEO="/tmp/video"
FOLDER="Serien/Krimi/Tatort:_Zabou"
ORIG="${FOLDER}/Fernsehfilm_Deutschland_1990/2022-03-08.22.05.37-0.rec"
NEW="${FOLDER}/%Fernsehfilm_Deutschland_1990/2022-03-08.22.15.37-0.rec"
BOND="Filme/Action/James_Bond/%1962_-_James_Bond_-_007_jagt_Dr._No"
BOND="${BOND}/2012-01-04.22.20.43-0.rec"
OTHER="${FOLDER}/Dr._No/2012-01-04.22.20.43-0.rec"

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

# Opens the list of the recording at the cursor of VDR's recordings menu
# from its info and prints that recording.
function listAtCursor() {
    local COUNT
    COUNT="$(grep -c "dupes: list of" /tmp/log || true)"
    key Blue Yellow
    waitFor "dupes: list of" "${COUNT}" 10
    grep "dupes: list of" /tmp/log | tail -n 1 \
            | sed -E 's/.*dupes: list of (.*) with [0-9]+ candidates.*/\1/' \
            | sed "s|^${VIDEO}/||"
}

rm -rf /b
cp -R /p /b
rm -rf /b/.git
make -s -C /b install > /dev/null 2>&1
cp -a /video "${VIDEO}"
mkdir -p "$(dirname "${VIDEO}/${NEW}")" "$(dirname "${VIDEO}/${OTHER}")"
cp -a "${VIDEO}/${ORIG}" "${VIDEO}/${NEW}"
cp -a "${VIDEO}/${BOND}" "${VIDEO}/${OTHER}"
busybox syslogd -n -O /tmp/log &
mkdir -p "${CFG}" /tmp/cache
touch "${CFG}/channels.conf" "${CFG}/sources.conf"
echo 127.0.0.1 > "${CFG}/svdrphosts.conf"
echo "dupes.InfoKey = 3" > "${CFG}/setup.conf"
vdr -c "${CFG}" -v "${VIDEO}" --cachedir=/tmp/cache --no-kbd -l 3 \
        -Pdummydev -Pdupes > /dev/null 2>&1 &
PID=$!
waitFor "dupes: counted" 0 300

# After a replay each level of the recordings menu is positioned at the
# folder of the recording: Serien, Krimi, Tatort: Zabou. The replay of the
# rig's short recordings ends by itself.
ID="$(svdrpsend LSTR | grep -F "Tatort: Zabou~%Fernsehfilm" \
        | sed -E 's/^250[- ]([0-9]+) .*/\1/')"
svdrpsend PLAY "${ID}" > /dev/null
sleep 2
key Recordings
sleep 1.5
key Ok Ok Ok
if [ "${SORT}" == "name" ]; then
    key 0
fi
echo "-- VDR's menu in ${FOLDER} (sorted by ${SORT}):"
AT="$(listAtCursor)"
echo "at       ${AT}"
key Back Back Down
NEXT="$(listAtCursor)"
key Back Back
if [ "${NEXT}" != "${AT}" ]; then
    key Up
fi
key Up
PREV="$(listAtCursor)"
key Back Back
if [ "${PREV}" != "${AT}" ]; then
    key Down
fi
echo "next     ${NEXT}"
echo "previous ${PREV}"
EXPECTED="${NEXT}"
if [ "${NEXT}" == "${AT}" ]; then
    EXPECTED="${PREV}"
fi

echo "-- the list from the info, a replay, the recording replaces %Zabou:"
LIST="$(listAtCursor)"
echo "list of  ${LIST}"
COUNT="$(grep -c "dupes: list of" /tmp/log || true)"
key Red
# the replay of the rig's short recordings may end by itself
if ! waitFor "dupes: list of" "${COUNT}" 3 > /dev/null; then
    key Back
    waitFor "dupes: list of" "${COUNT}" 10
fi
key Down Down Blue Ok
waitFor "dupes: moved" 0 10
grep "dupes: moved" /tmp/log | sed "s/.*dupes: //; s|${VIDEO}/||g"
sleep 2
key Back
sleep 1.5
BACK="$(listAtCursor)"
echo "back at  ${BACK}"
if [ "${BACK}" == "${EXPECTED}" ]; then
    echo "ok    back in the folder, at the recording after the moved one"
else
    echo "FAIL  expected ${EXPECTED}"
fi
[ -d "/proc/${PID}" ] && echo "vdr is still running" || echo "vdr crashed"
