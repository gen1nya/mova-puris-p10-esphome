# MOVA Puris P10 for ESPHome

Control a MOVA Puris P10 air purifier locally from Home Assistant. The ESP8684 Wi-Fi module talks to the purifier’s main controller. The panel buttons continue to work, and changes made at the panel appear in Home Assistant.

| Home Assistant entity | Function |
| --- | --- |
| Purifier | Power and four presets: Low, Mid, High, Auto |
| Air quality level | Category reported by the purifier. Values 1, 2 and 3 have been observed. |
| Air quality raw | Numeric reading, available as an optional diagnostic sensor. Its units have not been established. |

Tested on one P10 with an **ESP8684-MINI-1 (ESP32-C2), 4 MiB flash and a 26 MHz crystal**. The first installation uses a 3.3 V USB–UART adapter. Subsequent updates work over Wi-Fi. This release distributes source so each owner builds an image with their own credentials.

For a replacement ESP board or a separate UART implementation, see the [main-controller UART protocol](docs/uart-protocol.md) for wiring, frame layouts and a complete fan-mode exchange.

## 1. Build your firmware

On Linux or macOS, open a terminal in the project directory. Use Python 3.12 or 3.13. The first build downloads the ESP-IDF toolchain.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install 'esphome==2026.7.0'
umask 077
cp secrets.example.yaml secrets.yaml
openssl rand -base64 32
openssl rand -hex 24
```

Edit `secrets.yaml`. Enter your 2.4 GHz Wi-Fi name and password, paste the Base64 output into `api_encryption_key` and the hex output into `ota_password`. Keep this file for Home Assistant setup and future updates. The compiled binary also contains these credentials.

```sh
esphome compile p10.yaml
```

The application image is `.esphome/build/puris-p10/build/firmware.ota.bin`. The serial installer below uses this exact file.

## 2. Connect the serial adapter

Unplug the purifier before opening it or moving jumpers. Power the module from an isolated low-voltage setup for programming. Connect adapter GND, TX and RX. Leave the adapter’s VCC disconnected when the target has its own supply. Verify the programming pads on your board by continuity to the module with power removed.

| Adapter or strap | ESP8684-MINI-1 connection |
| --- | --- |
| Adapter TX, 3.3 V logic | RXD0, GPIO19, module pad 30 |
| Adapter RX | TXD0, GPIO20, module pad 31 |
| Adapter GND | Board GND |
| Boot strap GPIO9 | Low at reset |
| Boot strap GPIO8 | High (3.3 V) at reset |

The module pad numbers refer to the ESP8684-MINI-1 package. On this purifier GPIO6 and GPIO5 carry the separate link to the main controller. Apply the boot straps with the target off, then power it on. [Espressif module pinout](https://documentation.espressif.com/esp8684-mini-1_mini-1u_datasheet_en.html) · [ROM boot mode](https://docs.espressif.com/projects/esptool/en/latest/esp32c2/advanced-topics/boot-mode-selection.html)

## 3. Install over UART

Close any serial monitor. While still in the project directory and virtual environment, pass the adapter’s port to the installer. Substitute your own port, for example `/dev/ttyUSB0` on Linux or `/dev/cu.usbserial-…` on macOS.

```sh
./tools/first-install.sh /dev/ttyUSB0
```

The installer reads the partition table and checks that the original first slot is active and the second boot selector is unused. It saves the factory application and original boot selection under `backups/p10-…/`. Keep a private copy of that directory for this particular unit. It then writes and verifies the ESPHome image in the second slot and changes the boot selection. A different layout or active slot causes the installer to stop before the first write. Allow several minutes at 115200 baud. [esptool flash commands](https://docs.espressif.com/projects/esptool/en/latest/esp32c2/esptool/basic-commands.html)

After the success message, power down, remove both temporary boot straps and restore the board’s normal connections. Close the cover and power up. The fan may stay stopped with its cover removed.

## 4. Add the purifier to Home Assistant

Open **Settings → Devices & services** and select the discovered **puris-p10**. Enter the value of `api_encryption_key` from your own `secrets.yaml`. For manual setup add the **ESPHome** integration, enter `puris-p10.local` (or the IP from your router) and port `6053`. Try a mode change on the panel, then one from Home Assistant. [Home Assistant setup](https://www.home-assistant.io/integrations/esphome/)

## Update over Wi-Fi

Keep your existing `secrets.yaml` when updating the source. Activate the virtual environment, then run:

```sh
esphome compile p10.yaml
esphome upload p10.yaml --device puris-p10.local --ota-platform esphome
```

The first wireless update overwrites the original application in the other slot. The serial backup is the recovery copy. [ESPHome CLI](https://esphome.io/guides/cli/)

## Restore the original application

Use the backup made from this same purifier, enter the ROM bootloader as above, and activate the virtual environment. Set these two shell variables to your actual port and backup directory. Run the commands as a block so the original boot selection is restored only after the original application verifies.

```sh
PORT=/dev/ttyUSB0
BACKUP=backups/p10-XXXXXXXX
(
  set -eu
  esp() {
    esptool --chip esp32c2 --port "$PORT" --baud 115200 --before no-reset --after no-reset --no-stub "$@"
  }
  esp write-flash --flash-size 4MB 0x10000 "$BACKUP/stock-ota0.bin"
  esp verify-flash 0x10000 "$BACKUP/stock-ota0.bin"
  esp write-flash --flash-size 4MB 0xd000 "$BACKUP/otadata.bin"
  esp verify-flash 0xd000 "$BACKUP/otadata.bin"
)
```

Power down, remove the temporary boot straps and restart. This procedure restores the original application and its boot selection. Wi-Fi pairing and other settings stored separately may need to be configured again.
