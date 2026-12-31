#!/bin/bash
# Builds the trial (trial.yaml) with ESPHome and runs it in Espressif's emulator, twice on the same
# flash, with Home Assistant's own ESPHome client. Needs esphome in the PATH's Python, and
# Espressif's qemu-system-xtensa with libslirp. It uses the ports 12190 and 12191.
#   ./run.sh [build folder]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-$here/build}
mkdir -p "$out"
out=$(cd "$out" && pwd)
api=12190
page=12191
key=$(head -c 32 /dev/urandom | base64)

ESPHOME_DATA_DIR=$out esphome -s api_key "$key" compile "$here/trial.yaml" > "$out/build.log" 2>&1 \
    || { echo "run.sh: it does not build, see $out/build.log"; exit 1; }
flash=$out/trial.flash.bin
head -c $((8 * 1024 * 1024)) /dev/zero | tr '\0' '\377' > "$flash"
dd if="$out/build/tado-trial/build/firmware.factory.bin" of="$flash" conv=notrunc status=none

pid=
stop() {
    [ -z "$pid" ] || { kill "$pid" 2> /dev/null; wait "$pid" 2> /dev/null; } || true
    pid=
}
trap stop EXIT
for run in first second; do
    qemu-system-xtensa -nographic -machine esp32s3 -no-reboot \
        -drive "file=$flash,if=mtd,format=raw" \
        -nic "user,model=open_eth,hostfwd=tcp:127.0.0.1:$api-:6053,hostfwd=tcp:127.0.0.1:$page-:80" \
        > "$out/$run.log" 2>&1 < /dev/null &
    pid=$!
    for ((i = 0; i < 60; i++)); do
        grep -q "10\.0\.2\.15" "$out/$run.log" && break
        kill -0 "$pid" 2> /dev/null || break
        sleep 0.5
    done
    timeout 200 python3 "$here/client.py" "$run" "$api" "$page" "$key" \
        || { echo "run.sh: the $run start failed, see $out/$run.log"; exit 1; }
    stop
done
# The valve's own log is on the serial port alone: the schedule's target and the four commands.
got=$(grep -c "sent to slot 3: code 0.03" "$out/first.log" || true)
[ "$got" -ge 5 ] || { echo "run.sh: the valve got $got changes, not 5"; exit 1; }
echo "ok: the valve got $got changes"
kept="kept from the last run: value yes, schedule yes, zone yes"
grep -qF "$kept" "$out/second.log" || { echo "run.sh: second.log has no \"$kept\""; exit 1; }
echo "ok: the framework's own check found the same"
