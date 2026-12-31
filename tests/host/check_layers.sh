#!/bin/sh
# The layers of the bridge framework (docs/bridge-framework.md): the firmware
# includes only what is in bridge/include, the status page only the
# interface, the core never uses the parts above it, and the model never uses
# the coordinator. That the framework needs nothing of the firmware shows when
# it builds without the firmware (Makefile, framework-neutral).
#   ./check_layers.sh [repository]
root="${1:-$(dirname "$0")/../..}"
fail=0
# refuse <why> <folder> <pattern of an include that is not allowed>
refuse() {
    [ -d "$2" ] || { echo "check_layers: no $2"; fail=1; return; }
    found=$(grep -rnE --include='*.[ch]' "^[[:space:]]*#[[:space:]]*include[[:space:]]*\"[^\"]*($3)" "$2")
    [ -z "$found" ] || { echo "check_layers: $1:"; echo "$found"; fail=1; }
}
inside='(model|messaging|coordinator|storage)/|bridge_(internal|crc32)\.h'
coordinator='coordinator/'
for folder in boards/ib01 radio network common protocols; do
    refuse "the firmware may use only bridge/include" "$root/$folder" "$inside|bridge/"
done
refuse "the status page may use only bridge/include" "$root/bridge/status" "$inside|config"
refuse "the config page may use only bridge/include" "$root/bridge/config" "$inside"
for part in model messaging storage; do
    refuse "$part may not use the coordinator" "$root/bridge/$part" "$coordinator"
done
refuse "the core may not use the parts above it" "$root/bridge/core" \
    '(model|messaging|coordinator|storage|status|config)/|(bridge|bridge_internal|bridge_crc32|status_page|config_page)\.h'
for part in model messaging storage coordinator; do
    refuse "$part may not use the pages, which an image may leave out" "$root/bridge/$part" \
        '(status|config)/|(status|config)_page\.h'
done
# Matter's stack knows no board, no operating system and not the network's code
# (docs/matter.md), so that another board can use it as it is. Of the framework it
# uses bridge.h, and bridge_apps.h for its place on the config page. matter_bridge.c
# and matter_net.c beside it connect it to the framework and to lwIP.
found=$(grep -rnE --include='mt*.[ch]' --include='matter.h' --include='matter_port.h' \
    '^[[:space:]]*#[[:space:]]*include' "$root/protocols/matter" \
    | grep -vE '"(matter(_port)?|bridge(_apps)?|mt(_[a-z]+)?|mbedtls/[a-z0-9_]+)\.h"|<(std(bool|def|int)|string)\.h>')
[ -z "$found" ] || { echo "check_layers: Matter's stack may use only mbedTLS, matter_port.h, bridge.h and bridge_apps.h:"; echo "$found"; fail=1; }
found=$(grep -nE '^[[:space:]]*#[[:space:]]*include' "$root"/protocols/matter/matter_*.[ch] /dev/null \
    | grep -vE '"(matter(_port|_net)?|board_system|bridge(_protocol|_records)?|lwip/[a-z0-9_]+)\.h"|<(std(bool|def|int|io)|string)\.h>')
[ -z "$found" ] || { echo "check_layers: Matter may use only the framework and lwIP:"; echo "$found"; fail=1; }
# Of a board, a protocol uses only what the machine offers (board_system.h).
refuse "a protocol may use a board only through board_system.h" "$root/protocols" 'board_interface\.h'
# So none names a file of a board's, but the storage layout that every board has.
found=$(cd "$root" && grep -rHoE --include='*.[ch]' '^[[:space:]]*#[[:space:]]*include[[:space:]]*"[^"]+"' protocols \
    | sed 's/"$//; s/:.*"/ /' | while read -r file name; do
        [ "$name" = store_layout.h ] && continue
        [ -f "$(dirname "$file")/$name" ] || [ -f "protocols/$name" ] || [ -f "radio/$name" ] || [ -f "network/$name" ] \
            || [ -f "common/$name" ] || [ -f "bridge/include/$name" ] \
            || [ -z "$(find boards -name "$(basename "$name")" -not -path "*/shim/*")" ] || echo "$file: $name"
    done)
[ -z "$found" ] || { echo "check_layers: a protocol may not name a board's file:"; echo "$found"; fail=1; }
# ... nor an operating system's: the clock, the lock, memory and waking the loop are in
# board_system.h too.
refuse "a protocol may not use the operating system" "$root/protocols" '(FreeRTOS|task|queue|semphr|timers|event_groups)\.h'
# HomeKit asks the framework for its devices, not the radio's list.
refuse "HomeKit may not use the radio" "$root/protocols/homekit" '(devlist|link|radio(_[a-z]+)?|store)\.h'
# What an image has is chosen by which files are built (cmake/CMakeLists.txt),
# so the framework and the server's connection never ask.
found=$(grep -rnE --include='*.[ch]' '^[[:space:]]*#[[:space:]]*(el)?if.*(BRIDGE_MODEL|STATUS_PAGE([^_]|$))' \
    "$root/bridge" "$root/protocols/server")
[ -z "$found" ] || { echo "check_layers: a part may not ask which others are built:"; echo "$found"; fail=1; }
# Every message to a device passes the core's check that it is one of the home's.
found=$(grep -rn --include='*.[ch]' 'board_message_send(' "$root/bridge" "$root/boards/ib01" "$root/radio" "$root/network" "$root/common" "$root/protocols" \
    | grep -vE '/bridge/(core/relay\.c|include/board_interface\.h):|/radio/devices\.c:')
[ -z "$found" ] || { echo "check_layers: only bridge/core may send to a device:"; echo "$found"; fail=1; }
# The server's connection (protocols/server) reaches the bridge through the
# framework's interfaces alone: not its radio, update task or board.
board='(board_interface|radio(_[a-z]+)?|link|csl(_[a-z]+)?|cc110l|mac|lowpan|txgate|network|pair|pair_found|devlist|identity|board|fault_led|fwupd_task|watchdog|build_id)\.h|board/'
found=$(grep -rnE --include='*.[ch]' "^[[:space:]]*#[[:space:]]*include[[:space:]]*\"($board)" "$root/protocols/server")
[ -z "$found" ] || { echo "check_layers: protocols/server may use the bridge only through the framework:"
    echo "$found"; fail=1; }
# The radio task's shared files know no chip (radio/radio_chip.h): no register, buffer or pin.
# What may be sent is the same for every chip, so its rules know none either (radio/txrules.h).
chip='radio_gdo|gdo0_|cc110l|sx126[12]|(^|[^A-Z_])CC_[A-Z]'
shared='radio.c radio_rx.c radio_csl.c radio_pair.c radio_chip.h radio_internal.h radio_network.c txrules.c txrules.h txgate.c txgate.h psa.h'
for f in $shared; do
    [ -f "$root/radio/$f" ] || { echo "check_layers: no radio/$f"; fail=1; }
done
# shellcheck disable=SC2086
found=$(cd "$root/radio" && grep -n '' $shared | grep -vE '^[^:]+:[0-9]+:[[:space:]]*(/\*|\*( |/|$)|//)' \
    | grep -E "$chip")
[ -z "$found" ] || { echo "check_layers: the radio's shared files may not know the chip:"
    echo "$found"; fail=1; }
# The shared code takes nothing from a board but the two headers that every board
# with the radio code has under the same name.
found=$(cd "$root" && grep -HoE '^[[:space:]]*#[[:space:]]*include[[:space:]]*"[^"]+"' radio/*.[ch] network/*.[ch] common/*.[ch] \
    | sed 's/"$//; s/:.*"/ /' | while read -r file name; do
        case "$name" in radio_pins.h|store_layout.h) continue ;; esac
        [ -f "$(dirname "$file")/$name" ] || [ -f "radio/$name" ] || [ -f "common/$name" ] || [ -f "bridge/include/$name" ] \
            || [ -z "$(find boards protocols -name "$(basename "$name")" -not -path "*/shim/*")" ] || echo "$file: $name"
    done)
[ -z "$found" ] || { echo "check_layers: radio/, network/ and common/ may use a board only through radio_pins.h and store_layout.h, and no protocol:"
    echo "$found"; fail=1; }
# The factory reset, which no host test runs, clears a protocol's keys in every image, the network last.
order=$(sed -n '/^void factory_reset/,/^}/p' "$root/boards/ib01/radio_flash.c" \
    | grep -oE 'bridge_clear\(true\)|bridge_protocol_storage_erase\(\)|radio_network_factory_reset\(\)' | tr '\n' ' ')
[ "$order" = "bridge_clear(true) bridge_protocol_storage_erase() radio_network_factory_reset() " ] \
    || { echo "check_layers: factory_reset() erases: $order"; fail=1; }
# The ESP-IDF component has every file of the framework.
for f in $(cd "$root/bridge" && find . -name '*.c' | sed 's|^\./||'); do
    grep -qE "(^|[ (])$f([ )]|\$)" "$root/bridge/CMakeLists.txt" \
        || { echo "check_layers: bridge/CMakeLists.txt leaves out $f"; fail=1; }
done
[ "$fail" = 0 ] && echo "check_layers: the layers hold"
exit "$fail"
