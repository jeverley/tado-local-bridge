#!/bin/bash
# Builds the trial (home_assistant.yaml) and runs it in Espressif's emulator with a new Home
# Assistant (home_assistant.py), which has to find it by itself. As run.sh, and it needs root, and in
# HA_PYTHON a Python with homeassistant and the requirements of its esphome integration.
#   HA_PYTHON=<python> ./home_assistant.sh [build folder]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-$here/build/home_assistant}
mkdir -p "$out"
out=$(cd "$out" && pwd)
key=$(head -c 32 /dev/urandom | base64)

ESPHOME_DATA_DIR=$out esphome -s api_key "$key" compile "$here/home_assistant.yaml" \
    > "$out/build.log" 2>&1 \
    || { echo "home_assistant.sh: it does not build, see $out/build.log"; exit 1; }
flash=$out/trial.flash.bin
head -c $((8 * 1024 * 1024)) /dev/zero | tr '\0' '\377' > "$flash"
dd if="$out/build/tado-trial/build/firmware.factory.bin" of="$flash" conv=notrunc status=none
"${HA_PYTHON:-python3}" "$here/home_assistant.py" "$flash" "$out" --key "$key"
