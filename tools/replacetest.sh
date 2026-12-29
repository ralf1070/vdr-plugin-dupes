#!/bin/bash
# Replace the archived Zabou by an edited new one, on a copy of the test video directory.
cp -r /p /b && rm -rf /b/.git && make -C /b -j4 2>&1 | grep -E "warning|error"; make -s -C /b install >/dev/null 2>&1 || { echo "build failed"; exit 1; }
cp -a /video /tmp/video
NEW="Serien/Krimi/Tatort:_Zabou/%Fernsehfilm_Deutschland_1990/2022-03-08.22.15.37-0.rec"
OLD="Serien/Krimi/Tatort/Schimanski/%Zabou/2018-07-27.22.33.20-0.rec"
mkdir -p "/tmp/video/$(dirname "$NEW")" && cp -a "/tmp/video/Serien/Krimi/Tatort:_Zabou/Fernsehfilm_Deutschland_1990/2022-03-08.22.05.37-0.rec" "/tmp/video/$NEW"
rm -f "/tmp/video/$NEW/resume"
echo "I 100000" > "/tmp/video/$OLD/resume"   # the old one has been watched
busybox syslogd -n -O /tmp/log &
mkdir -p /tmp/cfg /tmp/cache && touch /tmp/cfg/channels.conf /tmp/cfg/sources.conf && echo 127.0.0.1 > /tmp/cfg/svdrphosts.conf
vdr -c /tmp/cfg -v /tmp/video --cachedir=/tmp/cache --no-kbd -l 3 -Pdummydev -Pdupes >/dev/null 2>&1 &
PID=$!
until grep -q "dupes: indexed" /tmp/log; do sleep 1; done
s() { svdrpsend PLUG dupes "$@" | grep -E "^[0-9]{3}[- ]" | grep -v "^22[01]" | cut -c1-150; }
echo "-- DUPES der neuen, geschnittenen Fassung:"; s DUPES "$NEW" 3
echo "-- REPLACE:"; s REPLACE "$NEW" "$OLD"
echo "-- the decision stored with it:"; s DECISIONS
echo "-- Dateisystem:"
find "/tmp/video/Serien/Krimi/Tatort/Schimanski/%Zabou" "/tmp/video/Serien/Krimi/Tatort:_Zabou" -maxdepth 1 | sed 's|/tmp/video/||'
echo "-- resume der verschobenen Aufnahme (vorher keine, die alte hatte I 100000):"
cat "/tmp/video/Serien/Krimi/Tatort/Schimanski/%Zabou/2022-03-08.22.15.37-0.rec/resume"
echo "-- noch einmal REPLACE (die Dublette ist weg):"; s REPLACE "$NEW" "$OLD"
sleep 15
echo "-- DUPES am neuen Ort nach dem Neuaufbau:"; s DUPES "Serien/Krimi/Tatort/Schimanski/%Zabou/2022-03-08.22.15.37-0.rec" 3
grep -E "dupes: (moved|deleted|indexed)" /tmp/log | sed 's/.*vdr: //'
[ -d /proc/$PID ] && echo "vdr läuft noch" || { echo "vdr ist abgestürzt"; tail -20 /tmp/log; }
