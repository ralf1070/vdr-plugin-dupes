#!/bin/bash
# Play from a list, leave the replay with Back: the list must open again by itself.
cp -r /p /b && rm -rf /b/.git && make -C /b -j4 2>&1 | grep -E "warning|error"; make -s -C /b install >/dev/null 2>&1 || { echo "build failed"; exit 1; }
busybox syslogd -n -O /tmp/log &
mkdir -p /tmp/cfg /tmp/cache && touch /tmp/cfg/channels.conf /tmp/cfg/sources.conf && echo 127.0.0.1 > /tmp/cfg/svdrphosts.conf
echo "User1 @dupes" > /tmp/cfg/keymacros.conf
vdr -c /tmp/cfg -v /video --cachedir=/tmp/cache --no-kbd -l 3 -Pdummydev -Pdupes >/dev/null 2>&1 &
PID=$!
until grep -q "dupes: indexed" /tmp/log; do sleep 1; done
k() { svdrpsend HITK "$@" >/dev/null; sleep 0.5; }
# Filme -> Action -> James_Bond -> list of the first recording -> play
k User1; k Ok; k Ok; k Ok; k Ok; k Red; sleep 2
k Back; sleep 3
grep -E "replay|dupes: (list|playing)|Recordings" /tmp/log | sed 's/.*vdr: //' | tail -5
[ -d /proc/$PID ] && echo "vdr läuft noch" || { echo "vdr ist abgestürzt"; tail -20 /tmp/log; }
