# LANTERN toolchain: Debian's clang/lld (WebAssembly emulator) + python (packager).
# JieLi's pi32v2 toolchain is NOT downloaded here: it comes from the docker volume
# `coralflower-jieli`, mounted at /opt/jieli (see ./fm1).
FROM --platform=linux/amd64 debian:bookworm-slim
RUN apt-get update \
  && apt-get install -y --no-install-recommends ca-certificates make python3 python3-pil clang lld \
  && rm -rf /var/lib/apt/lists/*
ENV JIELI_TOOLCHAIN=/opt/jieli/toolchain HOME=/tmp PYTHONUNBUFFERED=1
WORKDIR /work
