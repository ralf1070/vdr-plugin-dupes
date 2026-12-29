#!/bin/bash
# In a test container: build dupes and run vdr as the server or the client
# of tools/decisiontest.sh. Usage: decisionvdr.sh server|client
set -eu

ROLE="$1"
CFG="/tmp/cfg"

rm -rf /b
cp -R /p /b
rm -rf /b/.git
if ! make -s -C /b install > /dev/null 2>&1; then
    echo "build failed" > /dev/stderr
    exit 1
fi
busybox syslogd -n -O /tmp/log &
mkdir -p "${CFG}" /tmp/cache
touch "${CFG}/channels.conf" "${CFG}/sources.conf"
printf '127.0.0.1\n0.0.0.0/0\n' > "${CFG}/svdrphosts.conf"
echo "User1 @dupes" > "${CFG}/keymacros.conf"
if [ "${ROLE}" == "server" ]; then
    printf 'SVDRPHostName = srv\nSVDRPPeering = 1\n' > "${CFG}/setup.conf"
else
    printf 'SVDRPHostName = cli\nSVDRPPeering = 2\nSVDRPDefaultHost = srv\n' \
            > "${CFG}/setup.conf"
fi
exec vdr -c "${CFG}" -v /video --cachedir=/tmp/cache --no-kbd -l 3 \
        -Pdummydev -Pdupes > /dev/null 2>&1
