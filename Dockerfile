# Everything needed to build and test bleep on Linux. `mise run linux` uses it.
FROM ubuntu:26.04

# PulseAudio plays into nothing here, so sound can be tested without a sound card.
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        ca-certificates curl git rsync unzip xz-utils \
        clang gperf lld make nasm pkg-config python3 zlib1g-dev \
        fonts-dejavu-core pulseaudio pulseaudio-utils \
    && rm -rf /var/lib/apt/lists/*

COPY --from=ghcr.io/jdx/mise:2026.12.20 /usr/local/bin/mise /usr/local/bin/mise
ENV MISE_DATA_DIR=/mise MISE_CONFIG_DIR=/mise MISE_CACHE_DIR=/mise/cache \
    MISE_TRUSTED_CONFIG_PATHS=/work PATH=/mise/shims:$PATH

WORKDIR /work
COPY .config/mise.toml .config/mise.toml
RUN mise install && rm -rf /mise/cache
