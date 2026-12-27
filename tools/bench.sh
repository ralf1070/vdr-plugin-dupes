#!/bin/bash
cp -r /p /b && rm -rf /b/.git && make -s -C /b install >/dev/null 2>&1 || { echo "build failed"; exit 1; }
busybox syslogd -n -O /tmp/log &
mkdir -p /tmp/cfg /tmp/cache && touch /tmp/cfg/channels.conf /tmp/cfg/sources.conf && echo 127.0.0.1 > /tmp/cfg/svdrphosts.conf
vdr -c /tmp/cfg -v /video --cachedir=/tmp/cache --no-kbd -l 3 -Pdummydev -Pdupes >/dev/null 2>&1 &
until grep -q "dupes: indexed" /tmp/log; do sleep 1; done
svdrpsend PLUG dupes BENCH 2000 | grep "^9"
