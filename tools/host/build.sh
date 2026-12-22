#!/bin/sh
# LANTERN: build the host harness (native, no toolchain needed). Extra sources may be given.
set -e
cd "$(dirname "$0")/../.."
mkdir -p build/host
cc -O2 -g -Wall -Wno-unused-function -DLT_HOST -Iplatform -Isrc -o build/host/lantern src/*.c tools/host/host.c "$@" -lz
