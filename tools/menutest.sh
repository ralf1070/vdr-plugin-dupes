#!/bin/bash
cp -r /p /b && rm -rf /b/.git && make -s -C /b install >/dev/null 2>&1 || { echo "build failed"; exit 1; }
busybox syslogd -n -O /tmp/log &
mkdir -p /tmp/cfg /tmp/cache && touch /tmp/cfg/channels.conf /tmp/cfg/sources.conf && echo 127.0.0.1 > /tmp/cfg/svdrphosts.conf
echo "User1 @dupes" > /tmp/cfg/keymacros.conf
vdr -c /tmp/cfg -v /video --cachedir=/tmp/cache --no-kbd -l 3 -Pdummydev -Pdupes >/dev/null 2>&1 &
PID=$!
until grep -q "dupes: counted" /tmp/log; do sleep 1; done
k() { svdrpsend HITK "$@" >/dev/null; sleep 0.4; }
# Filme -> Action -> James_Bond -> list of the first recording -> info -> back -> play
k User1; k Ok; k Ok; k Ok; k Ok; k Ok; k Back; k Red; sleep 2
echo "-- nach Rot:"
grep -E "replay|dupes: (list|playing)" /tmp/log | sed "s/.*vdr: //" | tail -3
# open the plugin again: it must come back to the same list
k Stop; sleep 1; k User1; sleep 1
echo "-- nach erneutem Öffnen:"
grep -E "dupes: (list|playing)" /tmp/log | sed "s/.*vdr: //" | tail -1
# a list with candidates: the Neu folder, its first recording
k Back; k Back; k Back; k Back; k User1; k Down; k Ok; k Ok; sleep 1
grep -E "dupes: list" /tmp/log | sed "s/.*vdr: //" | tail -1
k Back; k Back; k Back
[ -d /proc/$PID ] && echo "vdr läuft noch" || { echo "vdr ist abgestürzt"; tail -20 /tmp/log; }
