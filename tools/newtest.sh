#!/bin/bash
# In the test container: a scan of the video directory that finds nothing
# new leaves the index alone; a new recording is counted first, within
# seconds, even while another one is still being recorded and grows; a
# changed error count is shown within seconds; with "MainMenu = 0" the key
# macro still opens the plugin.
set -eu

CFG="/tmp/cfg"
VIDEO="/tmp/video"
SRC="Serien/Krimi/Tatort:_Zabou/Fernsehfilm_Deutschland_1990"
NEW="Serien/Krimi/Tatort:_Zabou/%Fernsehfilm_Deutschland_1990"
REC="2022-03-08.22.05.37-0.rec"

function key() {
    local KEY
    for KEY in "$@"; do
        svdrpsend HITK "${KEY}" > /dev/null
        sleep 0.7
    done
}

# Waits until the log has more than COUNT lines matching PATTERN and
# prints how many seconds that took, or "timeout" after LIMIT seconds.
function waitFor() {
    local PATTERN="$1"
    local COUNT="$2"
    local LIMIT="$3"
    local START="${SECONDS}"
    while [ "$(grep -c "${PATTERN}" /tmp/log || true)" -le "${COUNT}" ]
    do
        if [ $((SECONDS - START)) -ge "${LIMIT}" ]; then
            echo "timeout"
            return 1
        fi
        sleep 0.5
    done
    echo "$((SECONDS - START)) s"
}

# Lets the recording in DIR grow for SECONDS as if it was being recorded.
function grow() {
    local DIR="$1"
    local SECONDS_LEFT="$2"
    touch "${DIR}/.timer"
    while [ "${SECONDS_LEFT}" -gt 0 ]; do
        head -c 8000 /dev/zero >> "${DIR}/index"
        sleep 1
        SECONDS_LEFT=$((SECONDS_LEFT - 1))
    done
    rm -f "${DIR}/.timer"
}

function report() {
    grep -E "dupes: (indexed|counted|list)" /tmp/log \
            | tail -n "$1" | sed "s/.*vdr: //"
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
printf 'dupes.InfoKey = 3\ndupes.MainMenu = 0\n' > "${CFG}/setup.conf"
vdr -c "${CFG}" -v "${VIDEO}" --cachedir=/tmp/cache --no-kbd -l 3 \
        -Pdummydev -Pdupes > /dev/null 2>&1 &
PID=$!
waitFor "dupes: counted" 0 300 > /dev/null
report 2

echo "-- a scan that finds nothing new (no new index expected):"
INDEXED="$(grep -c "dupes: indexed" /tmp/log)"
touch "${VIDEO}/.update"
waitFor "scanner thread ended" 1 120 > /dev/null
sleep 10
echo "new indexes: $(($(grep -c "dupes: indexed" /tmp/log) - INDEXED))"

echo "-- a new edited version while another recording grows:"
COUNTS="$(grep -c "counted the candidates of [0-9]* of" /tmp/log)"
grow "${VIDEO}/${SRC}/${REC}" 60 &
sleep 2
SCANS="$(grep -c "scanner thread ended" /tmp/log)"
mkdir -p "${VIDEO}/${NEW}"
cp -a "${VIDEO}/${SRC}/${REC}" "${VIDEO}/${NEW}/${REC}"
touch "${VIDEO}/.update"
waitFor "new recordings" 0 90 > /dev/null
waitFor "scanner thread ended" "${SCANS}" 120 > /dev/null
grep -E "scanner thread|dupes: (indexed|counted|the file)" /tmp/log \
        | tail -n 6 | sed -E "s/^... .. (..:..:..).*vdr: /\1 /"
svdrpsend PLUG dupes DUPES "${NEW}/${REC}" 3 | grep -E "^900" \
        | cut -c1-100

echo "-- the error count of a recording changes (as after GENINDEX):"
waitFor "counted the candidates of [0-9]* of" "${COUNTS}" 120 > /dev/null
INFO="${VIDEO}/${SRC}/${REC}/info"
sed -i "/^O /d" "${INFO}"
echo "O 4711" >> "${INFO}"
SCANS="$(grep -c "scanner thread ended" /tmp/log)"
INDEXED="$(grep -c "dupes: indexed" /tmp/log)"
touch "${VIDEO}/.update"
waitFor "scanner thread ended" "${SCANS}" 120 > /dev/null
echo "indexed after $(waitFor "dupes: indexed" "${INDEXED}" 30)"
grep -E "scanner thread|dupes: (indexed|counted|the )" /tmp/log \
        | tail -n 4 | sed -E "s/^... .. (..:..:..).*vdr: /\1 /"

echo "-- MainMenu = 0, the key macro opens the plugin:"
key User1
sleep 2
key Down Ok Ok Ok
report 1
[ -d "/proc/${PID}" ] && echo "vdr is still running" || echo "vdr crashed"
