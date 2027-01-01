# ESPHome

**A trial, 2026-12-31: the bridge framework runs as an ESPHome component, with a pretend valve and no radio.** It was run in Espressif's emulator alone **[V host]**. No tado device can use it, and it is no way yet to run a home.

Marks as in the other notes: **[D]** read in a source, **[V host]** run on a computer, **[I]** our own inference. ESPHome's files are named as in its package 2026.12.3, Home Assistant's as in 2026.12.4.

## In short

- **It works as far as the trial goes:** it builds on ESP-IDF 6.1.1, a real Home Assistant finds the bridge by itself and has a zone as a thermostat, over an encrypted connection, and our storage and config page run beside ESPHome's parts.
- **What it would give:** tado in an owner's own ESPHome YAML, with ESPHome looking after Wi-Fi, updates, the log and the connection to Home Assistant.
- **What it would not:** the IB01, as ESPHome does not run on it, and apps other than through Home Assistant.
- **Matter stays the main way (recommended, not decided).** Certification is no strong reason against it: Home Assistant needs its option for test certificates only while pairing ([`matter.md`](matter.md), "Home Assistant's option for test certificates").

```mermaid
flowchart LR
  HA["Home Assistant"] <-->|"ESPHome's own protocol"| E
  subgraph board["ESP32-S3"]
    E["ESPHome<br/>network, updates, log, time"] <--> T["esphome/components/tado<br/>glue"]
    T <--> F["bridge/<br/>unchanged"]
    B["esphome/idf/tado_board<br/>shared board files"] --> F
  end
  P["Config page"] <--> B
```

## Where it is

| Folder | What |
| :--- | :--- |
| `esphome/components/tado/` | The ESPHome component: YAML settings, the loop, the thermostat, and the parts of the board interface that ESPHome does itself (`board.cpp`) |
| `esphome/idf/tado_board/` | An ESP-IDF component of files that the ESP32-S3's own firmware has too: storage, the page's socket, the pretend valve |
| `esphome/test/` | The trial's YAML, and `run.sh`, which builds it and runs it |

**One repository is enough.** ESPHome clones all of it, and takes a folder in it as the source of components (`esphome/components/external_components/__init__.py`, `_process_git_config()`) **[D]**. The component gives `bridge/` to the build by its path. The trial used a local folder, not a clone. ESPHome fetches no submodules for such a source **[D]**, so Semtech's SX1262 driver would be missing.

## What was run

Two scripts in `esphome/test/` build the image and start it twice on one flash **[V host]**. `run.sh` has `aioesphomeapi`, the client that Home Assistant uses. `home_assistant.sh` has a new Home Assistant 2026.12.4, on a network link of their own:

| Question | Result |
| :--- | :--- |
| Does it build on ESP-IDF 6.1.1? | Yes, and on 5.5.7, which our own firmware uses. `bridge/` is unchanged. Only our SHA-256 call needed another way, as mbedTLS 4 has no public `mbedtls_sha256()` (`boards/esp32s3/main/model.c`) |
| Is a zone a thermostat? | Yes: the valve's temperature, and off, heat and auto. Auto is the zone's schedule. A new target, off and auto each reach the valve |
| Does Home Assistant find it by itself? | Yes, from what the bridge announces (mDNS). It then asks for the key |
| Is the connection encrypted? | Yes. A wrong key is refused, and the right one is taken after it. Each run makes a key up |
| Does Home Assistant's own thermostat work? | Yes: its card shows the temperature and target, and a new target, off and auto are taken |
| And when the bridge loses power? | The thermostat becomes unavailable, and is back with its schedule once the bridge is |
| Does our storage work beside ESPHome's? | Yes: the zone, a schedule and a value are there after a restart. The component asks for its partition, and ESPHome makes the table. ESPHome's own settings were not tried beside it |
| Does the config page? | It is served on its own port, and its status is read. It was not unlocked |
| How much does it take? | 493 KB of a place of 3,648 KB for the image, and 69 KB of fixed memory of 334 KB, with encryption and mDNS (60 KB and 2 KB of it). That is without Wi-Fi or a radio |

The longest write to the flash held up the loop for 8 ms. An emulated flash is no measure for a real one.

**The framework's clock is set from ESPHome's**, here from Home Assistant.

## What was not tried

- **Wi-Fi, updates over the network, and any real board.**

## The home in Home Assistant

**Planned, not built.** The trial has one thermostat, on the bridge itself. Agreed (jeverley, 2026-12-31): the hot water is a water heater, "Measured by" can be changed, and each zone has its own presets. What is marked "proposed" is not agreed.

```mermaid
flowchart TD
  B["tado bridge, the hub"]
  B -->|child| L["Living room<br/>thermostat, Measured by"]
  B -->|child| W["Hot water<br/>water heater"]
  B -->|via| T["TRV left<br/>temperature, humidity, battery"]
  B -->|via| S["Wall thermostat<br/>temperature, humidity, battery"]
```

- **Two relations.** ESPHome has `child` for a logical part, "for example one zone of a multi-zone controller", and `via` for a separate device that is reached through the board (`esphome/core/device.h`) **[D]**. So a zone and the hot water are `child`, and each tado device is `via`.
- **One level only.** Each hangs on the bridge, and Home Assistant refuses a child of a child (`homeassistant/helpers/device_registry.py`) **[D]**. A device's zone shows by the area that both suggest.
- **Every `via` device shows the bridge's maker and model** (`homeassistant/components/esphome/manager.py`) **[D]**, so its name has to say what it is.
- **Beside Matter 1.7** ([`matter.md`](matter.md), "Sensors of a zone"): the same zones and devices, but no link from a thermostat to its sensors.

### Measured by

A list on each zone, with the zone's devices that measure. **What a change costs:** every device of the zone gets new documents, and each valve homes its motor, which takes battery and makes noise ([`coordinator.md`](coordinator.md), "Telling them"). Until they have read them, the old device goes on measuring. So it is a setting, and nothing to change by the time of day.

| Point | Proposed |
| :--- | :--- |
| Where it shows | With the device's settings (`entity_category: config`), and not among the daily controls |
| What it offers | The zone's devices that can measure, by the names they have in the YAML. Also with one device, as the list cannot come and go |
| What it shows | The device that is chosen, at once. Nothing if none is known |
| Whether it has taken effect | A second entity, "Settings pending", is on until all have read the change (`bridge_device_is_due()`) |
| The same choice again | Changes nothing. The framework does so already, but for a zone that a server set up |
| A choice that is refused | The list goes back to the device that measures, and the log says why |
| The chosen device falls silent | Nothing changes by itself, as on the config page. If it leaves the zone the bridge chooses |
| A device moves to another zone | On the config page. Home Assistant reads the list only when it connects **[D]**, so until then it can offer one that has left, which is refused |
| Many changes in a row | Open, see below |

**Open:** whether the bridge limits how often it can be changed. An automation that changes it every few minutes would wear the valves. The config page and the API have no limit either.

### Hot water

ESPHome's list of modes for it is fixed and has no "Schedule" (`esphome/components/water_heater/`) **[D]**. Proposed on 2027-01-01, not built:

| In Home Assistant | The hot water |
| :--- | :--- |
| "Eco" | Follows the schedule |
| "Performance" | On by hand, until the schedule's next change |
| "Off" | Off by hand, until then |
| "High demand" | On for an hour. Then off if it was off by hand, else back to the schedule, as over Matter |
| A sensor beside it, "Hot water demand" | Whether the bridge asks for hot water now. Whether the tank takes any, only its own thermostat knows |
| Target | Over OpenTherm it can be set. With a relay it is fixed at 55 °C, which nothing measures |

- **Why "Eco" for the schedule:** other integrations of Home Assistant do so, such as Hive and Compit **[D]**. None of the fixed names means a schedule.
- **Why the sensor:** Home Assistant counts a water heater as on in every mode but "off", so in "Eco" it is on all day. It has no attribute for what the heater does now **[D]**.
- **"Eco" means something else over Matter.** There Home Assistant uses it for plain "on". An automation that picks it would do another thing after a change from one to the other.

What could be better in Home Assistant and ESPHome: [`home-assistant-and-esphome-fixes.md`](home-assistant-and-esphome-fixes.md).

### Home and away for each zone

**It needs the framework first,** which has no away. It is agreed there, for each zone, for after a run on a real bridge ([`integration-api.md`](integration-api.md), "Home and away"). Then a zone has the presets "Home" and "Away". A zone with no schedule cannot be away. ESPHome's water heater has an away mode of its own, for the hot water **[D]**. Until then the thermostats have no presets, as one that does nothing would mislead.

## What is missing

- **The radio.** It needs a task of its own on the second core, outside ESPHome's loop. Whether it answers devices in time beside ESPHome only a real board can show. The radio code uses mbedTLS 3's AES and SHA-256, whose names version 4 no longer offers. Small headers in this board's folder can lead them to the chip's own AES and to PSA's hash, so that `radio/` stays as it is for the IB01 **[I]**, not built yet.
- **`BRIDGE_SEND` is 1** in this image alone (`esphome/idf/tado_board/project_include.cmake`), as there is only the pretend valve. It has to become a choice that is off by default before a radio is added.
- **The config page's button.** Without it the page stays locked, so zones and schedules cannot be changed there. It should be a real button on the board, as it proves that somebody is there.
- **Zones are listed in the YAML** by their number, and a new one needs a new image. A zone that does not exist yet shows as off, with no temperature.
- **Hot water, "Measured by", and the two kinds of sub-device** ("The home in Home Assistant").
- **Sensors for each device, away, and changes with a duration.**
- **Schedules in Home Assistant.** ESPHome's protocol has none, so they stay on the config page.
- **A factory reset** of what the framework keeps, and the page's updates. ESPHome does the updates.

## What to know about ESPHome

- **We follow its latest stable release** (jeverley, 2026-12-31), which is 2026.12.3. `min_version` in `trial.yaml` names the one that was run. ESPHome has a release every month, so somebody has to run the trial again with each **[I]**.
- **The libraries below us are its own,** with nothing from our `vendor/` in the image **[V host]**: ESP-IDF 6.1.1, and that one's mbedTLS 4.1.1, lwIP and FreeRTOS. Our own firmware keeps its own versions.
- **Its radio components do not fit.** `cc1101` and `sx126x` read a frame in ESPHome's main loop (`esphome/components/cc1101/cc1101.cpp`, `CC1101Component::loop()`) **[D]**, and a device wants its answer within about 1 ms ([`esp32-radio.md`](boards/esp32s3/esp32-radio.md)). So our driver has to stay, and pins and SPI would be set in our own YAML section **[I]**.
- **It moves to a new ESP-IDF on its own schedule.** It recommends 6.1.1, and our own firmware is on 5.5.7 (`esphome/components/esp32/__init__.py`) **[D]**.
- **Licence:** its C++ is GPLv3 and its Python MIT (its `LICENSE`) **[D]**. Our files stay MIT, and none of its code is in this repository. An image that we hand out would have to follow the GPL **[I]**.
- **Encryption and mDNS are downloads** from Espressif's component registry, so a build needs `components.espressif.com` and `components-file.espressif.com`.
- **For the emulator** the trial's YAML works around two things: ESPHome's emulated Ethernet does not compile for an ESP32-S3, and the log over USB hangs there.
- **The build flags of `trial.yaml` are for the emulator.** Do not copy them for a real board.

## To run it

Needs the latest stable `esphome`, at least 2026.12.3, Espressif's `qemu-system-xtensa` 9.2.2 and `libslirp0`. It takes about two minutes once the tools are there. CI does not run it.

`home_assistant.sh` also needs root for its network link, and Python 3.14 with `homeassistant` and what its `esphome` integration and that one's dependencies ask for (`requirements` in each `manifest.json`).

```sh
esphome/test/run.sh
HA_PYTHON=<that python> esphome/test/home_assistant.sh
```

## Next, if it goes on

1. The radio with a CC1101, first to listen only. That is work on real hardware, and follows [`hardware-plan.md`](hardware-plan.md).
2. Then decide whether the ESP32-S3 keeps a firmware of its own. Two for good would be double work.
