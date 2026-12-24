FROM --platform=linux/amd64 ubuntu:20.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      python3 python3-pip python-is-python3 scons device-tree-compiler \
      build-essential libncurses5-dev git bc unzip rsync file ca-certificates \
      libc6 zlib1g && \
    pip3 install --no-cache-dir pycryptodomex && \
    rm -rf /var/lib/apt/lists/*
WORKDIR /sdk
