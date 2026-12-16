# The build environment: clang + the PS5 payload SDK v0.50, what FruitBasket's layout tools need, and what NetSurf's and
# the other libraries' builds and the PC tests need on the build machine. build.ps1 uses it.
FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        clang lld llvm libclang-rt-18-dev gcc g++ libc6-dev make cmake ninja-build nasm git perl curl ca-certificates wget unzip \
        python3 python3-numpy python3-pil gperf flex bison pkg-config xxd libhtml-parser-perl fonts-dejavu-core \
        libcurl4-openssl-dev libpng-dev libjpeg-dev libexpat1-dev zlib1g-dev libfreetype-dev ffmpeg \
    && rm -rf /var/lib/apt/lists/*
RUN wget -q https://github.com/ps5-payload-dev/sdk/releases/download/v0.50/ps5-payload-sdk.zip -O /tmp/sdk.zip \
    && unzip -q /tmp/sdk.zip -d /opt && rm /tmp/sdk.zip && ls /opt/ps5-payload-sdk/bin >/dev/null
ENV PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
WORKDIR /src
