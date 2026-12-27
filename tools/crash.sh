#!/bin/bash
apt-get -qq update >/dev/null 2>&1 && apt-get -qq install -y gdb >/dev/null 2>&1
cp -r /p /b && rm -rf /b/.git && make -s -C /b install >/dev/null 2>&1 || { echo "build failed"; exit 1; }
busybox syslogd -n -O /tmp/log &
mkdir -p /tmp/cfg /tmp/cache && touch /tmp/cfg/channels.conf /tmp/cfg/sources.conf && echo 127.0.0.1 > /tmp/cfg/svdrphosts.conf
echo "User1 @dupes" > /tmp/cfg/keymacros.conf
gdb -q -batch -ex "set pagination off" -ex "catch throw" -ex run -ex bt --args vdr -c /tmp/cfg -v /video --cachedir=/tmp/cache --no-kbd -l 3 -Pdummydev -Pdupes > /tmp/gdb.txt 2>&1 &
until svdrpsend PING >/dev/null 2>&1; do sleep 1; done
svdrpsend HITK User1 >/dev/null
for i in $(seq 150); do grep -q "exception thrown\|exited normally\|exited with" /tmp/gdb.txt && break; grep -q "dupes: counted" /tmp/log && break; sleep 1; done
grep "dupes:" /tmp/log | sed 's/.*vdr: //'
grep -A25 "exception thrown" /tmp/gdb.txt | grep -E "^#|exception" | head -25
