#!/bin/sh
# LANTERN: build the browser emulator into build/emu/ (firmware.wasm + the page).
# Runs Debian's clang/lld in the local lantern-toolchain image (see Dockerfile).
set -e
cd "$(dirname "$0")/../.."
mkdir -p build/emu
docker run --rm --platform linux/amd64 -u "$(id -u):$(id -g)" -v "$PWD:/work" -w /work lantern-toolchain \
  clang --target=wasm32 -O2 -nostdlib -fno-builtin -Wall -Wno-unused-function -Wno-incompatible-library-redeclaration \
  -Iplatform -Isrc -Wl,--no-entry -Wl,-z,stack-size=262144 -Wl,--initial-memory=4194304 \
  -o build/emu/firmware.wasm tools/web/web_main.c src/*.c
python3 - <<'PY'
import base64
from pathlib import Path
page = Path("tools/web/index.html").read_text()
b64 = base64.b64encode(Path("build/emu/firmware.wasm").read_bytes()).decode()
frag = page.replace("__WASM_B64__", b64)
Path("build/emu/lantern.html").write_text(frag)   # the artifact (the host adds the document skeleton)
Path("build/emu/index.html").write_text('<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover"></head><body>' + frag + "</body></html>")
PY
ls -la build/emu
