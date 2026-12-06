#!/bin/sh
# Renders docs/demo.gif from the real firmware screens.
# Compiles src/ + U8g2 for the PC inside a gcc Docker container (nothing is
# installed on the host), runs the scripted demo, then builds the GIF with Pillow.
# Run `pio run` once first so .pio/libdeps holds U8g2 and ArduinoJson.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
LIB=.pio/libdeps/esp32-c3-devkitm-1
if [ -n "$DEMO_OUT" ]; then  # keep the raw recording (frames.bin, captions.tsv) here
  OUT=$DEMO_OUT; mkdir -p "$OUT"
else
  OUT=$(mktemp -d); trap 'rm -rf "$OUT"' EXIT
fi

docker run --rm -v "$ROOT":/p:ro -v "$OUT":/out gcc:14 sh -c "
  set -e; cd /tmp; mkdir o
  for f in /p/$LIB/U8g2/src/clib/*.c; do gcc -O1 -c \$f -I/p/$LIB/U8g2/src/clib -o o/\$(basename \$f).o; done
  g++ -std=c++17 -O1 -w -I/p/tools/demo/stubs -I/p/src -I/p/$LIB/U8g2/src/clib -I/p/$LIB/ArduinoJson/src \
    /p/tools/demo/demo.cpp /p/tools/demo/fakes.cpp /p/src/app.cpp /p/src/alerts.cpp /p/src/gfx.cpp \
    /p/src/ui.cpp /p/src/screens_common.cpp /p/src/screens_servers.cpp /p/src/screens_settings.cpp \
    /p/src/screens_monitor.cpp /p/src/games.cpp /p/src/parse.cpp o/*.o -o demo
  ./demo /out"

python3 "$ROOT/tools/demo/make_gif.py" "$OUT" "$ROOT/docs/demo.gif"
