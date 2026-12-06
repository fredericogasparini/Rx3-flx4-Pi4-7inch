# PC only: the container image pc/run.sh runs the player in (qemu-user) and pc/arm-linux-gnueabi-gcc compiles with.
#   docker build -t rx3-pc pc/
# The player is ARM32 soft-float EABI5 linked against the firmware's glibc, hence arm-linux-gnueabi (armel), not
# arm-linux-gnueabihf.
FROM debian:bookworm
RUN apt-get update && apt-get install -y --no-install-recommends \
        gcc-arm-linux-gnueabi libc6-dev-armel-cross binutils-arm-linux-gnueabi \
        qemu-user python3 procps util-linux mount ca-certificates \
    && rm -rf /var/lib/apt/lists/*
