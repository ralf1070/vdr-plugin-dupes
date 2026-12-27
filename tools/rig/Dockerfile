FROM docker.io/library/debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential gettext pkg-config libcap-dev libfontconfig-dev libfreetype-dev libjpeg-dev \
        ffmpeg busybox fonts-dejavu-core >/dev/null && rm -rf /var/lib/apt/lists/*
COPY src /src/vdr
WORKDIR /src/vdr
RUN printf 'PREFIX = /usr\nVIDEODIR = /video\nCONFDIR = /etc/vdr\nLIBDIR = /usr/lib/vdr\nLOCDIR = /usr/share/locale\n' > Make.config \
    && make -j"$(nproc)" vdr i18n vdr.pc include-dir 2>&1 | grep -E 'warning|error' || true
RUN make install-bin install-dirs install-i18n install-includes install-pc >/dev/null
COPY dummydev /src/dummydev
RUN make -C /src/dummydev install >/dev/null
