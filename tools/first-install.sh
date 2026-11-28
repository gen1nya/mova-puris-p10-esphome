#!/bin/sh
# Run from the repository root with the target already in serial download mode.
set -eu
umask 077
port=${1:?Usage: tools/first-install.sh SERIAL_PORT}
image=.esphome/build/puris-p10/build/firmware.ota.bin

if [ ! -s "$image" ] || [ "$(wc -c < "$image")" -gt $((0x1f0000)) ]; then
    echo "Build p10.yaml first. The OTA application must fit in one slot." >&2
    exit 1
fi
esptool --chip esp32c2 image-info "$image"
esp() {
    esptool --chip esp32c2 --port "$port" --baud 115200 --before no-reset --after no-reset --no-stub "$@"
}
esp flash-id
mkdir -p backups
backup=$(mktemp -d backups/p10-XXXXXXXX)
printf 'Keep this backup with the unit it came from: %s\n' "$backup"
esp read-flash 0x8000 0x1000 "$backup/partitions.bin"
esp read-flash 0xd000 0x2000 "$backup/otadata.bin"
python3 tools/prepare_slot.py "$backup"
esp read-flash 0x10000 0x1f0000 "$backup/stock-ota0.bin"
esp verify-flash 0x10000 "$backup/stock-ota0.bin"
esp write-flash --flash-size 4MB 0x200000 "$image"
esp verify-flash 0x200000 "$image"
esp write-flash --flash-size 4MB 0xe000 "$backup/select-ota1.bin"
esp verify-flash 0xe000 "$backup/select-ota1.bin"
echo "ESPHome was written and selected. Power down, release the boot straps and restart."
