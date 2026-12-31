# Sending with the SX1262

Design, 2026-12-31. **Nothing here is built.** The choices at the end are made (jeverley, 2026-12-31). Today the SX1262 only listens ([`sx1262.md`](sx1262.md), which has the chip, the boards and the listening image). This is what it takes to answer tado devices and send to them, first on Heltec's V4.

**[D]** is from a datasheet or other code, **[I]** is our own reasoning. "DS" is Semtech's SX1261/2 datasheet, revision 1.2, with its page. Nothing is measured yet.

## In short

- **The shared radio code stays as it is.** It already asks the chip through `radio/radio_chip.h`. A new file behind that header does it for the SX1262, so the IB01 does not change.
- **An answer could start about 0.65 ms after a device's frame,** 0.8 ms at worst, with listening first. The limit is 1 ms.
- **The chip must never fall back to its default rest state.** Its clock stops there and needs up to 5 ms to come back, and the device's next message would be missed.
- **The V4's amplifier gives a second lock.** On version 4.3 one more pin has to be high before anything can leave the antenna amplified, and it is high only while the bridge sends.
- **Two things come first:** the listening test on the real board, and an identity for the bridge, as nothing is sent without one.

## The target

```mermaid
flowchart TB
  P["Shared radio task: protocol, pairing, wake-up"] -->|radio_chip.h| R
  R["radio_sx1262.c (new): frames, answers, listening first"] --> T["txrules.c, txgate.c: may this be sent?"]
  R --> S["sx1262.c: the chip, with the guard on every command"]
  R --> A["Board's file: antenna and amplifier"]
  P -->|write a record| F["Flash helper on core 0 (new)"]
  S --> C["SX1262"]
  C --- A
```

| File | What changes |
| :--- | :--- |
| `radio/radio_sx1262.c` | New. The functions of `radio_chip.h` for this chip, as `radio_cc110l_rx.c`, `radio_cc110l_tx.c` and `radio_bringup.c` have them for the CC110L |
| `radio/sx1262.c`, `.h` | Sending, and the open and closed guard |
| `boards/esp32s3/variants/` | One more function for each board: the antenna sends |
| `boards/esp32s3/devices/radio/storage.c` | The flash helper, see "While the flash is written" |
| `boards/esp32s3/devices/CMakeLists.txt`, `Kconfig.projbuild`, `start.c` | The radio task with this chip, and a setting to allow sending |

No file that came from the original project moves, so its map (`boards/ib01/upstream-files.tsv`) stays right.

## Answering a device

```mermaid
sequenceDiagram
  participant D as Device
  participant C as SX1262
  participant T as Radio task, core 1
  D->>C: frame
  C->>T: a frame is in
  T->>C: checksum good? first 16 bytes
  T->>T: for us, and may it be sent?
  T->>C: load the answer, and listen meanwhile
  T->>C: stand by, length, frequency, send
  C->>D: answer
  C->>T: sent
  T->>C: receive again
```

| Step | Ends at **[I]** |
| :--- | ---: |
| The chip reports the frame. An allowance, which the listening image measures | 0.10 ms |
| The task wakes and asks what came | 0.14 ms |
| First 16 bytes, and the rules | 0.19 ms |
| Listen for 0.24 ms, and load the answer meanwhile | 0.43 ms |
| Stand by, set the length and the frequency | 0.48 ms |
| Start to send: 105 µs (DS p. 53), and up to 40 µs for the power to rise | **0.64 ms** |
| If the signal reading needs 0.25 ms to settle, as on the CC110L | **0.80 ms** |

- **In the task, not in the interrupt.** On the IB01 the interrupt sends an answer that the task has prepared, because the task may be too late. Here the frame comes whole, so the answer can only be prepared after it, with data that belongs to the task. The radio has a core to itself, so the task is woken in microseconds unless it is busy. The longest time that it is busy has to be measured.
- **"This frame and no other"** was open in `sx1262.md`. The chip counts its events: if none came since the frame, the answer is for this one. `radio_ack_consider()` asks through `radio_rx_same()`, whose meaning each chip's file gives, so the shared code need not change.
- **The answer is loaded where the frame is not.** The chip has one buffer of 256 bytes for both ways. The rest of the frame is read after the answer has gone.
- **Too late, or a busy channel:** no answer, and the device sends again, as today.

## Between receiving and sending

**The V4's clock is powered by the chip itself, and only while it is needed.** In the rest state `STDBY_RC` it is off (DS p. 57, 82). The chip goes there after each frame it has sent, unless told otherwise (DS p. 77). Coming back then waits for the clock, for which our set-up allows 5 ms.

| | Needed | Through `STDBY_RC` | Through `STDBY_XOSC` |
| :--- | ---: | ---: | ---: |
| Hear the device's answer to us, after our frame | 0.35 ms | up to about 5 ms | about 0.13 ms **[I]** |

So the chip is told once to rest in `STDBY_XOSC`, where the clock runs on (command `93`), and nothing in the sending path uses the other. `sx1262.md` counted 0.1 ms for this step and did not mention the clock.

- **The length has to be set for each direction:** the frame's own for sending, the longest allowed for receiving. The CC110L does this by itself.
- **The power rises over a set time.** The listening image has 200 µs, which the answer cannot afford. 40 µs is the first try. Too steep a rise spreads into neighbouring channels, so step 3 looks at that.
- **A register that the maker says to set for this kind of signal** (`0889`, bit 2; DS p. 102) is set at each start. The clamping one (`08D8`, DS p. 103) stays as it is, as it is for high power.
- **Every frame has a time limit in the chip itself:** its own time on air plus 2 ms. If the processor stops, so does the signal. The CC110L has no such limit.

## The guard

Every command to the chip passes one function (`sx126x_hal_write()`). "Send" (`83`) is let through only while the guard is open, and it is open only from inside the sending function:

1. The shared rules allow the frame: our network's channel, our address, time on air, pauses (`txrules.c`).
2. The frequency was set again just before, and is that of the network's channel.
3. The power is not above the board's limit.
4. The chip is well: no error flag, and its last calibration succeeded.
5. The channel was quiet, where the rules ask for it.

After the frame the guard closes, the amplifier's pin goes back, and the chip is asked for its state. The test signals (`D1`, `D2`) stay refused always.

**What it cannot see:** a wrong bit on the wires. "Receive" (`82`) and one setting (`8B`) are one bit from "send". As today, the chip is asked for its state after such commands, and reset if it sends. On version 4.3 the amplifier's pin is low then, which keeps such a signal from being amplified.

**The frequency** may not be readable from the chip. The listening image tells, with its log line `frequency set to ..., reads back ...`. If it reads back, it is also compared before each frame, as on the CC110L. If not, it is set again before each frame all the same ("Choices", 2).

## The V4's amplifier

| | Version 4.3 (jeverley's) | Version 4.2 |
| :--- | :--- | :--- |
| Receives | GPIO5 low, DIO2 low | GPIO46 any, DIO2 low |
| **Sends** | **GPIO5 high, DIO2 high.** Always amplified | GPIO46 low, DIO2 high, **not amplified** |

From Meshtastic's `variant.h` and `LoRaFEMInterface.cpp` **[D]**. The chip raises DIO2 itself while it sends, once it is told to (command `9D`). GPIO5 is ours: high just before "send", low as soon as the frame is out.

**Power at the antenna [I]:**

| Setting of the chip | Version 4.3 | Version 4.2 |
| :--- | ---: | ---: |
| -9 dBm, its lowest | about 4 dBm | about -10 dBm |
| -3 dBm | about 10 dBm | about -4 dBm |

- Meshtastic gives the amplifier 13 dB at low power, from 0 dBm up. Below that it is assumed to be the same.
- The IB01 sends at -10 dBm at its chip (`RADIO_PA_LEVEL`, `radio/cc110l.h`), so **version 4.3 at its lowest is already about 14 dB stronger.** The law allows 14 dBm on these channels.
- The image finds out at the start which version it is on, as now, and the limit follows from that.

**Is the channel busy?** The amplifier makes everything read about 20 dB stronger, so the limit of -88 dBm has to move with it. If we assume too much gain, a busy channel looks free. So the image assumes 15 dB, less than either amplifier's 17 and 21, and errs towards "busy". On version 4.3 the real gain can be measured without any instrument: the same device, heard with the amplifier and past it (GPIO5 high, DIO2 low).

## While the flash is written

The program runs from PSRAM, so a flash write no longer stops the cores (`esp32-radio.md`, "Flash"). **But the radio task writes its own records,** the message counter and the device list, and it waits until that is done, tens of milliseconds for an erase. A frame that comes meanwhile gets no answer.

So a small helper on core 0 does the writing, and the radio task goes on taking frames and answering while it waits. The IB01 does the same in another way (`boards/ib01/radio_flash.c`, `mx25r_port_radio_serve()`). The order stays: a counter is used only once it is in the flash.

## What has to be there first

| | Why | State |
| :--- | :--- | :--- |
| **The listening test on the V4** | It tells whether 1 ms can be met at all | With jeverley, on commit `009ea32` |
| **An identity** | Its address is in every frame, and the rules send nothing without one | Built, with every radio, not yet on a real board: the button on the config page, and the mark that it was generated ([`config-page.md`](../../config-page.md), "A generated identity") |
| **Factory reset on this board** | A network keeps its channel. To go from the test's 16 to 26, the network has to be removed | Built, not yet on a real board ([`config-page.md`](../../config-page.md), "The factory reset") |
| **A receiver to check with** | To see what we send, and on which frequency | To get: an RTL-SDR |

## Steps

| | What | Done when |
| :--- | :--- | :--- |
| S1 | **Identity on the config page.** Useful for tanoclo too | Generated only when asked, kept over a restart, never overwritten, and marked |
| S2 | **The chip's part and the guard,** on the simulated chip, in the image that may send | The tests below pass |
| S3 | **The flash helper** | Frames are answered in the emulator while a record is written |
| S4 | **`fw-reviewer`,** for S1 to S3 together | "Safe to flash" for that commit |
| S5 | **Test frames on channel 16,** at lowest power, seen with the receiver | On the right frequency and no other, stops by itself, power and spread as expected |
| S6 | **Start a pairing** with the button (1 to 10 s) and "Add device" on the page, then **pair one spare device** on channel 16, then send it a target | `hardware-plan.md`, A4 |

**Tests on the simulated chip:** every one of the 256 commands with the guard closed and open, each bit of each command turned over, a chip that does not answer at any step, an answer that comes too late, a second frame during the first one's answer, a busy channel, the clock never switched off, and always back to receiving. The code is also broken on purpose, as `CLAUDE.md` asks for radio code.

**Test frames need a sender of their own.** With no device around, the bridge has nothing to say: a network with nobody in it sends nothing, not even in a pairing window (`router_advertisement()`, `radio/link.c`). So a build setting, off by default, sends one broadcast a minute through the normal rules, and refuses to be built for channel 26.

## Choices

All four as recommended (jeverley, 2026-12-31).

| # | Question | Chosen | What speaks against it |
| :--- | :--- | :--- | :--- |
| 1 | **How strong?** | The lowest for S5 and S6. Then up to about 10 dBm at the antenna, set at build time, if a device is not reached | More power reaches further into the home, and also disturbs others further away. On version 4.3 even the lowest is stronger than the IB01 |
| 2 | **What if the frequency cannot be read back?** | Go on, and set it again before every frame. An error then lasts for one frame, 22 ms at most | The guard then knows what it told the chip, not what the chip holds. The other way is not to send with this chip at all |
| 3 | **One image, or a second one that may send?** | A second one. The image that only listens stays the default, and still refuses "send" altogether | Two images to build and to tell apart. The page and the log say which it is |
| 4 | **Build before the listening test is done?** | S1 now, as it is needed in any case. S2 and S3 once the V4's figures are in | S2 waits for the board. If the figures are bad, building it earlier would have been for nothing |

Unchanged: nothing that sends on channel 26 near a live network without the owner's approval and a verdict, the limits on time on air, and no answer to a frame that is not for us.

## Sources

As in [`sx1262.md`](sx1262.md), "Sources". Read again on 2026-12-31: the datasheet, revision 1.2, and Meshtastic's `variant.h` and `LoRaFEMInterface.cpp`, branch `master`.
