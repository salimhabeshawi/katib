# Builds Katib for Windows from Linux, and can try it with Wine.
FROM docker.io/library/debian:13
RUN apt-get update -q && DEBIAN_FRONTEND=noninteractive apt-get install -qy --no-install-recommends \
    g++-mingw-w64-x86-64-win32 g++ cmake ninja-build patch xz-utils perl python3 file curl ca-certificates \
    nsis wine64 wine xvfb xauth imagemagick \
 && rm -rf /var/lib/apt/lists/*
