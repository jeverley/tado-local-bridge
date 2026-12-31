# Sending with the SX1262

Design, 2026-12-31. **Sending and the flash helper (S2 and S3) are built, in an image of their own, and run on a simulated chip only.** No real board has sent anything, and no review has called that image safe to flash. The choices at the end are made (jeverley, 2026-12-31). The default image still only listens ([`sx1262.md`](sx1262.md), which has the chip, the boards and the listening image). This is what it takes to answer tado devices and send to them, first on Heltec's V4.

**[D]** is from a datasheet or other code, **[I]** is our own reasoning. "DS" is Semtech's SX1261/2 datasheet, revision 1.2, with its page. Nothing is measured yet.

## In short

- **The shared radio code stays as it is.** It already asks the chip through `radio/radio_chip.h`. A new file behind that header does it for the SX1262, so the IB01 does not change.
- **An answer could start about 0.65 ms after a device's frame,** 0.8 ms at worst, with listening first. The limit is 1 ms.
- **The chip must never fall back to its default rest state.** Its clock stops there and needs up to 5 ms to come back, and the device's next message would be missed.
- **The V4's amplifier gives a second lock.** On version 4.3 one more pin has to be high before anything can leave the antenna amplified, and it is high only while the bridge sends.
- **Two things come before a real board sends:** the listening test on it, and an identity for the bridge, as nothing is sent without one.

## What is built

```mermaid
flowchart TB
  P["Shared radio task: protocol, pairing, wake-up"] -->|radio_chip.h| R
  R["radio_sx1262.c: frames, answers, listening first"] --> T["txrules.c, txgate.c: may this be sent?"]
  R --> S["sx1262.c: the chip, with the guard on every command"]
  R --> A["Board's file: antenna and amplifier"]
  P -->|write a record| F["Flash helper on core 0"]
  S --> C["SX1262"]
  C --- A
```

| File | What it has |
| :--- | :--- |
| `radio/radio_sx1262.c` | The functions of `radio_chip.h` for this chip, as `radio_cc110l_rx.c`, `radio_cc110l_tx.c` and `radio_bringup.c` have them for the CC110L |
| `radio/sx1262.c`, `.h` | Sending, and the open and closed guard |
| `boards/esp32s3/variants/` | `board_antenna_sends()` for each board, and how much its amplifier surely adds (`BOARD_GAIN_DB`) |
| `boards/esp32s3/devices/radio/storage_helper.c` | The flash helper, see "While the flash is written" |
| `boards/esp32s3/devices/CMakeLists.txt`, `Kconfig.projbuild`, `start.c` | The radio task with this chip, if the build allows sending |
| `boards/esp32s3/sdkconfig.sends` | Allows it (`BRIDGE_RADIO_SENDS`). How to build: [`boards/esp32s3/README.md`](../../../boards/esp32s3/README.md#an-image-that-may-send) |

**Which image is it?** Both say it in the log at the start and on the config page beside the firmware: `this image receives only, and cannot send` and "receives only, does not send to devices", or `this image MAY SEND to devices` and "can send to devices". An image from before 2026-12-31 says nothing on the page. The listener does not send with either, and says so in the log.

**A new network's channel** is 16 in the image that may send (`BRIDGE_RADIO_CHANNEL`), and stays 26 elsewhere, where nothing is sent. A network keeps the channel that it began with, so an image for daily use has to be built for 26, and the network of the tests removed.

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
  T->>C: load the answer, then listen
  T->>C: stand by, length, frequency, power, send
  C->>D: answer
  C->>T: sent
  T->>C: receive again
```

| Step | Ends at **[I]** |
| :--- | ---: |
| The chip reports the frame. An allowance, which the listening image measures | 0.10 ms |
| The task wakes and asks what came | 0.14 ms |
| First 16 bytes, and the rules | 0.19 ms |
| Load the answer | 0.23 ms |
| Listen for 0.24 ms | 0.47 ms |
| Stand by, set the length, the frequency and the power | 0.54 ms |
| Start to send: 105 µs (DS p. 53), and up to 40 µs for the power to rise | **0.69 ms** |
| If the device's signal takes 0.4 ms to go from the reading | **0.90 ms** |

**These count 1 µs for a byte to the chip.** On the board it may be 2 to 3 µs, as `bus.c` sends one by one, which makes the last line up to about 0.95 ms **[I]**. The latest moment for "send" (0.75 ms) also allows only 0.1 ms for the chip's report. So the limit has to be set again from the listening test's figures before anything is flashed.

- **In the task, not in the interrupt.** On the IB01 the interrupt sends an answer that the task has prepared, because the task may be too late. Here the frame comes whole, so the answer can only be prepared after it, with data that belongs to the task. The radio has a core to itself, so the task is woken in microseconds unless it is busy. The longest time that it is busy has to be measured.
- **"This frame and no other"** was open in `sx1262.md`. The chip counts its events: if none came since the frame, the answer is for this one. `radio_ack_consider()` asks through `radio_rx_same()`, whose meaning each chip's file gives, so the shared code need not change.
- **The answer is loaded where the frame is not.** The chip has one buffer of 256 bytes for both ways. The rest of the frame is read after the answer has gone.
- **Too late, or a busy channel:** no answer, and the device sends again, as today. "Send" goes at most 0.75 ms after the frame was reported (`ANSWER_LATEST_US`).
- **When does listening begin?** At the first reading without the device's own signal, for which it waits up to 0.4 ms. From then on every reading for 0.24 ms has to be quiet.
- **Two frames in one look:** if another frame has begun by the time the task looks, the first gets no answer, and both are read.
- **A frame that begins in the last 0.07 ms before "send"** is not noticed, and is lost. Its signal is there 1.3 ms before that moment, so the listening finds it unless it is fainter than the limit **[I]**.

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

Every command to the chip passes one function (`sx126x_hal_write()`). "Send" (`83`) is let through only while the guard is open, once, and only as the very command it was opened for, time limit included. `sx1262_send()` alone opens it. What has to hold by then:

1. The shared rules allow the frame: our network's channel, our address, time on air, pauses (`txrules.c`).
2. The frequency was set again just before, and is that of the network's channel.
3. The power is not above the board's limit.
4. The chip is well: no error flag, and its last calibration succeeded.
5. The channel was quiet, where the rules ask for it.

After the frame the guard closes, the amplifier's pin goes back, and the chip is asked for its state. The test signals (`D1`, `D2`) stay refused always.

**The power is told again before every frame,** like the frequency: the commands for length, frequency and buffer are each one bit from "power" (`8E`), and the chip cannot be asked for it. So such an error lasts until the next frame at most.

**What it cannot see:** a wrong bit on the wires. "Receive" (`82`) and one setting (`8B`) are one bit from "send". As today, the chip is asked for its state after such commands, and reset if it sends. On version 4.3 the amplifier's pin is low then, which keeps such a signal from being amplified.

**The frequency** may not be readable from the chip. The listening image tells, with its log line `frequency set to ..., reads back ...`. If it reads back, it is also compared before each frame, as on the CC110L. If not, it is set again before each frame all the same ("Choices", 2). Once it has read back since the start, a set-up after which it does not counts as failed, and the log gives both values.

## The V4's amplifier

| | Version 4.3 (jeverley's) | Version 4.2 |
| :--- | :--- | :--- |
| Receives | GPIO5 low, DIO2 low | GPIO46 any, DIO2 low |
| **Sends** | **GPIO5 high, DIO2 high.** Always amplified | GPIO5 low, GPIO46 low, DIO2 high, **not amplified** |

From Meshtastic's `variant.h` and `LoRaFEMInterface.cpp` **[D]**. The chip raises DIO2 itself while it sends, once it is told to (command `9D`). GPIO5 is ours: high just before "send", low as soon as the frame is out.

**Power at the antenna [I]:**

| Setting of the chip | Version 4.3 | Version 4.2 |
| :--- | ---: | ---: |
| -9 dBm, its lowest | about 4 dBm at most | about -10 dBm at most |
| -3 dBm | about 10 dBm at most | about -4 dBm at most |

- **These are upper bounds.** The chip's amplifier has its smallest setting (`02 02 00 01`), with which it gives up to about 8 dB less than the number says (DS table 13-21). Meshtastic's figures are for another setting. S5 measures it.

- Meshtastic gives the amplifier 13 dB at low power, from 0 dBm up. Below that it is assumed to be the same.
- The IB01 sends at -10 dBm at its chip (`RADIO_PA_LEVEL`, `radio/cc110l.h`), so **version 4.3 at its lowest is already about 14 dB stronger.** The law allows 14 dBm on these channels.
- The image finds out at the start which version it is on, and moves GPIO5 on version 4.3 only. The chip's setting is the same for both, -9 to -3 dBm (`BRIDGE_RADIO_POWER`), so on version 4.2 the most is about -4 dBm.

**Is the channel busy?** The amplifier makes everything read about 20 dB stronger, so the limit of -88 dBm has to move with it. If we assume too much gain, a busy channel looks free. So the image assumes 15 dB, less than either amplifier's 17 and 21, and errs towards "busy". On version 4.3 the real gain can be measured without any instrument: the same device, heard with the amplifier and past it (GPIO5 high, DIO2 low).

## While the flash is written

The program runs from PSRAM, so a flash write no longer stops the cores (`esp32-radio.md`, "Flash"). **But the radio task writes its own records,** the message counter and the device list, and it waits until that is done, tens of milliseconds for an erase. A frame that comes meanwhile gets no answer.

So a small helper on core 0 does the writing (`storage_helper.c`), and the radio task goes on taking frames and answering while it waits. It starts no transmission of its own meanwhile. The IB01 does the same in another way (`boards/ib01/radio_flash.c`, `mx25r_port_radio_serve()`). The order stays: a counter is used only once it is in the flash. If a write does not end, the watchdog restarts the board after about 10 s.

**Reading is not covered.** The radio task reads a record back itself after the write, and waits if the bridge's own task is erasing just then. A frame that comes in that moment gets no answer.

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
| S2 | **The chip's part and the guard,** on the simulated chip, in the image that may send. **Built 2026-12-31** | The tests below pass. They do |
| S3 | **The flash helper. Built 2026-12-31** | A frame is taken in the emulator while the radio task waits for a record. The emulator's flash is too quick, so the helper waits 60 ms more there, and the frame falls into that. Answering is not shown there, as the emulator's pretend radio is the CC110L in an image that cannot send. The answer runs the same code as at any other time (`rx_service()`), and `test_storage_helper.c` shows that it is called |
| S4 | **`fw-reviewer`,** for S1 to S3 together | "Safe to flash" for that commit |
| S5 | **Test frames on channel 16,** at lowest power, seen with the receiver | On the right frequency and no other, stops by itself, power and spread as expected |
| S6 | **Start a pairing** with the button (1 to 10 s) and "Add device" on the page, then **pair one spare device** on channel 16, then send it a target | `hardware-plan.md`, A4 |

**Tests on the simulated chip** (`tests/host/test_radio_sx1262.c`)**:** every one of the 256 commands with the guard closed and open, each bit of each command turned over, a chip that does not answer at any step, an answer that comes too late, a second frame during the first one's answer, a busy channel, the clock never switched off, and always back to receiving. The code was also broken on purpose in 51 places, one at a time, and each was noticed (2026-12-31). **What the simulated chip cannot show** is the real time of each step, how fast the bus is, the power, the spread and whether a real device accepts the answer.

**Before the first flash,** besides the review: the listening test and the limit for "send" from its figures, the sender below, the channel of the network record on that board (16, or no network yet), and a receiver watching. Also a figure of its own for `PSA_SETUP_US` (`radio/psa.h`), the time from the last check to "send": 0.2 ms is the CC110L's, and this chip may need up to 0.6 ms for a long frame **[I]**.

**Test frames need a sender of their own.** With no device around, the bridge has nothing to say: a network with nobody in it sends nothing, not even in a pairing window (`router_advertisement()`, `radio/link.c`). So a build setting, off by default, is to send one broadcast a minute through the normal rules, and refuse to be built for channel 26. It is not built yet, and belongs to S5.

## Choices

All four as recommended (jeverley, 2026-12-31). The fourth was changed on the same day.

| # | Question | Chosen | What speaks against it |
| :--- | :--- | :--- | :--- |
| 1 | **How strong?** | The lowest for S5 and S6. Then up to about 10 dBm at the antenna, set at build time, if a device is not reached | More power reaches further into the home, and also disturbs others further away. On version 4.3 even the lowest is stronger than the IB01 |
| 2 | **What if the frequency cannot be read back?** | Go on, and set it again before every frame. An error then lasts for one frame, 22 ms at most | The guard then knows what it told the chip, not what the chip holds. The other way is not to send with this chip at all |
| 3 | **One image, or a second one that may send?** | A second one. The image that only listens stays the default, and still refuses "send" altogether | Two images to build and to tell apart. The page and the log say which it is |
| 4 | **Build before the listening test is done?** | Yes, S2 and S3 too, tested on the computer only. Nothing that sends is flashed before the listening test and S4. First it was: S2 and S3 once the V4's figures are in | If the V4 cannot answer in about 1 ms, the answer needs another design, and the limit for a busy channel may have to move |

Unchanged: nothing that sends on channel 26 near a live network without the owner's approval and a verdict, the limits on time on air, and no answer to a frame that is not for us.

## Sources

As in [`sx1262.md`](sx1262.md), "Sources". Read again on 2026-12-31: the datasheet, revision 1.2, and Meshtastic's `variant.h` and `LoRaFEMInterface.cpp`, branch `master`.
