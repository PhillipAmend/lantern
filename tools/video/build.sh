#!/bin/sh
# LANTERN: build the video renderer (the host harness with tools/video/video.c drawn in).
set -e
cd "$(dirname "$0")/../.."
mkdir -p build/video
cc -O2 -g -Wall -Wno-unused-function -DLT_HOST -DLT_VIDEO -Iplatform -Isrc -o build/video/lantern-video src/*.c tools/host/host.c -lz -lm
