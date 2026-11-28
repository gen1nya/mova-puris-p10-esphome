# MOVA Puris P10 main-controller UART

The purifier’s main controller (MCU) operates the fan and panel. The Wi-Fi module acts as a bridge. The MCU initiates each exchange, including the one that lets the bridge deliver a new fan setting. The frames below were observed on one P10 with an ESP8684-MINI-1. The reference ESPHome firmware has been tested on that module. A separate replacement board has yet to be tested.

## Connecting a replacement ESP

Use a 3.3 V logic UART at **115200 baud, 8 data bits, no parity, 1 stop bit**, with a common ground and no hardware flow control. With power removed, identify the two board connections by continuity to the original module pads. The table gives the signal directions from the perspective of the replacement.

| Replacement board | Purifier board connection | Original module signal |
| --- | --- | --- |
| UART TX | Main controller RX | GPIO6, module pad 20 |
| UART RX | Main controller TX | GPIO5, module pad 19 |
| GND | Logic ground | GND |

For passive observation, attach receiver inputs only. Before enabling TX on a replacement, disconnect the original module’s TX from that line so only one output drives the MCU’s RX. Use an isolated low-voltage setup while working on the open appliance. The serial **programming** connections are a separate pair, on module pads 30 and 31. [Espressif module pinout, Table 3](https://documentation.espressif.com/esp8684-mini-1_mini-1u_datasheet_en.pdf)

On another board, choose a hardware UART and free pins appropriate to that ESP. Keep boot and debug output off the MCU connection. The portable codec and command handling live in [protocol.cpp](../components/puris_p10/protocol.cpp). The [ESPHome adapter](../components/puris_p10/puris_p10.cpp) selects UART1 and the P10 module pins. A different ESP board also needs its own ESPHome chip and flash configuration.

## Frame format

All byte strings and message types below are hexadecimal. Property IDs and values in the property table are decimal.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 1 | Start byte `AC` |
| 1 | 1 | Message type |
| 2 | 2 | Payload length `L`, little-endian |
| 4 | L | Payload, including any padding |
| 4 + L | 2 | Checksum, little-endian |

If the logical payload has odd length, append one zero byte and include it in `L`. An empty payload has length zero. The frame occupies `L + 6` bytes. Add the type byte, both length bytes and all `L` payload bytes, then take the low 16 bits. For example, the empty type-02 poll is `AC 02 00 00 02 00`. Bound the advertised length before buffering, and check the checksum before acting. The reference implementation accepts payloads up to 256 bytes.

## Startup and command delivery

At startup the MCU sent type `00` (46 payload bytes), then type `15` (12 bytes). The bridge replied to each with the same type and zero payload bytes. For local fan control, the reference bridge discards those startup payloads, clears stale commands at type `00`, and fetches current properties once polling begins.

Here is a complete exchange for **set mode to Mid**. Each line is one whole frame in wire order.

```text
MCU -> ESP   AC 01 00 00 01 00
ESP -> MCU   AC 01 08 00 06 01 01 01 05 02 C2 CB A6 01
MCU -> ESP   AC 02 00 00 02 00
ESP -> MCU   AC 02 06 00 00 01 04 02 00 00 0F 00
MCU -> ESP   AC 04 06 00 00 01 04 02 00 00 11 00
ESP -> MCU   AC 04 02 00 00 00 06 00
MCU -> ESP   AC 05 26 00 00 01 01 01 00 01 04 02 00 01 0B 00 00 02 09 00 00 03 12 00 00 02 02 29 00 02 15 01 00 02 05 64 00 02 0B 00 00 00 1E 01
ESP -> MCU   AC 05 02 00 00 00 07 00
```

1. **Poll, type 01.** The MCU polls with an empty payload. In the ready state the observed eight-byte reply was `06 QQ 01 01 05 02 C2 RR`. The second payload byte was `00` when idle and changed to `01` before each captured single write. The reference uses it as a pending-work flag. The last byte carries signed Wi-Fi RSSI (`CB` represents −53 dBm). Other status combinations were observed. The full meaning of the status bytes is open.
2. **Fetch, type 02.** When the MCU sends its empty fetch, return the queued read or write as a type-02 reply. In this example `00 01 04 02 00` is the logical write payload, followed by one padding byte. It sets property (1,4) to 2.
3. **Result, type 04.** The MCU returns the operation and a status with each property. The bridge acknowledges the result. A repeated fetch before the result can be answered with the same absolute setting.
4. **State report, type 05.** The MCU reports the applied state. Here the first two records say that power is on and the mode is Mid. The bridge acknowledges the report. Panel changes also produce type-05 frames, so a replacement can keep its UI synchronized without sending a write back to the panel.

## Property payloads

The layouts below omit the frame header, checksum and final alignment byte. `S` and `P` are one-byte service and property IDs. `Vlo Vhi` encodes an unsigned 16-bit value, little-endian.

| Direction and type | Logical payload | Interpretation |
| --- | --- | --- |
| ESP → MCU, 02 | `00 S P Vlo Vhi` | Write one property |
| ESP → MCU, 02 | `01` followed by one or more `S P 00 00` records | Read the listed properties |
| MCU → ESP, 04 | Operation byte followed by one or more `S P Vlo Vhi status` records | Result of a write (00) or read (01). Status 00 indicates success in the tested exchanges. |
| MCU → ESP, 05 | Prefix byte followed by one or more `S P Vlo Vhi` records | State report. The observed prefix was 00. Reports may contain a subset of properties. |
| ESP → MCU, 04 or 05 | One status byte, padded to two bytes on the wire | The local bridge sends 00 for a well-formed report. The device also produced replies with status 01 during testing. |

A read of the power property provides a short example. The final `00` before the checksum of the type-02 frame is padding. In the type-04 frame the corresponding byte is the record’s status.

```text
ESP -> MCU   AC 02 06 00 01 01 01 00 00 00 0B 00
MCU -> ESP   AC 04 06 00 01 01 01 01 00 00 0E 00
ESP -> MCU   AC 04 02 00 00 00 06 00
```

| Service | Property | Observed meaning | Access exercised |
| ---: | ---: | --- | --- |
| 1 | 1 | Power. 0 off, 1 on | Read, report, write |
| 1 | 4 | Mode. 1 Low, 2 Mid, 3 High, 4 Auto | Read, report, write |
| 2 | 2 | Raw air-quality reading. Units unconfirmed. | Read, report |
| 2 | 21 | Air-quality category. Levels 1, 2 and 3 have been observed. Category names and thresholds are unconfirmed. | Read, report |

For a receiver-only bench check, this report followed a Mid selection on the panel. Its three records decode to mode 2, raw air reading 31, and air-quality category 1.

```text
MCU -> ESP   AC 05 0E 00 00 01 04 02 00 02 02 1F 00 02 15 01 00 00 55 00
```

The behavior of the fan during a prolonged loss of bridge replies is unverified. Use the [host-side codec tests](../tests/protocol_test.cpp) to exercise framing and command sequencing before trying a replacement transmitter.
