#!/bin/bash
# In the test container: build dupes, start vdr, wait for the index, ask DUPES for every path.
cp -r /p /b && rm -rf /b/.git && make -s -C /b install >/dev/null 2>&1 || { echo "build failed"; exit 1; }
busybox syslogd -n -O /tmp/log &
mkdir -p /tmp/cfg /tmp/cache && touch /tmp/cfg/channels.conf /tmp/cfg/sources.conf && echo 127.0.0.1 > /tmp/cfg/svdrphosts.conf
vdr -c /tmp/cfg -v /video --cachedir=/tmp/cache --no-kbd -l 3 -Pdummydev -Pdupes >/dev/null 2>&1 &
until grep -q "dupes: indexed" /tmp/log; do sleep 1; done
grep -E "scanner thread|dupes:" /tmp/log | sed 's/.*vdr: //'
svdrpsend PLUG dupes STAT | grep "^900"
while IFS= read -r path; do
  echo "== $path"
  svdrpsend PLUG dupes DUPES "$path" 5 | grep -E "^900[- ]" | sed -E 's/^900[- ]//' | grep -v "^No candidates"
done < /paths.txt
