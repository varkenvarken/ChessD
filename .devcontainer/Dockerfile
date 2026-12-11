FROM ubuntu:26.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        binutils \
        cmake \
        gdb \
        git \
        linux-tools-common \
        linux-tools-generic \
        ninja-build \
        pkg-config \
        python3 \
        python3-gcovr \
    && rm -rf /var/lib/apt/lists/*
