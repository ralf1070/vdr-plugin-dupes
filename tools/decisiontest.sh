#!/bin/bash
# Decisions between two VDRs, each in a container of the image vdrcuttest
# with the volume dupesvideo: "srv" keeps them, "cli" has srv as its
# default SVDRP host and decides with Green. Run on the host, from the
# repository.
set -eu

NETWORK="dupestest"
IMAGE="vdrcuttest"

function cleanup() {
    docker rm -f dupes-srv dupes-cli > /dev/null 2>&1 || true
    docker network rm "${NETWORK}" > /dev/null 2>&1 || true
}

function start() {
    local ROLE="$1"
    local NAME="$2"
    docker run -d --name "dupes-${NAME}" --hostname "${NAME}" \
            --network "${NETWORK}" -v dupesvideo:/video \
            -v "${PWD}:/p:ro" "${IMAGE}" /p/tools/decisionvdr.sh "${ROLE}" \
            > /dev/null
}

# Waits until the log of the container has a line matching the pattern.
function waitFor() {
    local NAME="$1"
    local PATTERN="$2"
    local COUNT=0
    until docker exec "dupes-${NAME}" grep -q -E "${PATTERN}" /tmp/log \
            2> /dev/null; do
        COUNT=$((COUNT + 1))
        if [ "${COUNT}" -gt 180 ]; then
            echo "timeout waiting for '${PATTERN}' in ${NAME}" > /dev/stderr
            exit 1
        fi
        sleep 1
    done
}

function key() {
    local KEY
    for KEY in "$@"; do
        docker exec dupes-cli svdrpsend HITK "${KEY}" > /dev/null
        sleep 0.5
    done
}

# Opens the list of the first recording in Neu. The plugin's menu opens a
# moment after the key macro; keys pressed before are lost.
function openList() {
    key User1
    sleep 2
    key Down Ok Ok Ok
    sleep 1
}

function decisions() {
    docker exec dupes-srv svdrpsend PLUG dupes DECISIONS \
            | grep -E "^9[0-9]{2}[- ]" | cut -c1-110
}

function lastList() {
    docker exec dupes-cli grep "dupes: list" /tmp/log | tail -1 \
            | sed "s/.*dupes: //"
}

cleanup
trap cleanup EXIT
docker network create "${NETWORK}" > /dev/null
start server srv
start client cli
waitFor srv "dupes: counted"
waitFor cli "dupes: counted"
waitFor cli "client created for 'srv'"

echo "-- server, before:"
decisions
echo "-- client, a list with candidates (Neu, the first recording):"
openList
lastList
echo "-- Green on the first candidate: duplicate"
key Down Green
decisions
echo "-- Green again: no duplicate, stays visible in this list"
key Green
decisions
lastList
NO_LINE="$(docker exec dupes-srv svdrpsend PLUG dupes DECISIONS \
        | grep "^900" | sed "s/^900.//" | tr -d "\r")"
echo "-- reopened: hidden"
key Back Ok
sleep 1
lastList
CANDIDATES="$(lastList | sed -E 's/.* with ([0-9]+) candidates.*/\1/')"
echo "-- Ok on the line of the hidden ones: shown again"
for ((I = 0; I <= CANDIDATES; I++)); do
    key Down
done
key Ok
sleep 1
lastList
echo "-- Green on the first candidate: undecided"
for ((I = 0; I <= CANDIDATES; I++)); do
    key Up
done
key Down Green
decisions
echo "-- a decision made on the server, the client restarted: hidden"
docker exec dupes-srv svdrpsend PLUG dupes DECIDE "${NO_LINE}" \
        | grep -E "^[59][0-9]{2} "
docker exec dupes-cli sh -c ": > /tmp/log"
docker restart dupes-cli > /dev/null
waitFor cli "dupes: fetched 1 decisions"
waitFor cli "dupes: counted"
openList
lastList
echo "-- invalid decision:"
docker exec dupes-srv svdrpsend PLUG dupes DECIDE "x" | grep -E "^5[0-9]{2} "
echo "-- server restarted: the decision is still there"
docker restart dupes-srv > /dev/null
sleep 2
waitFor srv "dupes: loaded 1 decisions"
decisions
docker exec dupes-srv cat /tmp/cfg/plugins/dupes/decisions.conf | cut -c1-110
for NAME in srv cli; do
    if ! docker exec "dupes-${NAME}" pidof vdr > /dev/null; then
        echo "vdr in ${NAME} has crashed"
    fi
done
