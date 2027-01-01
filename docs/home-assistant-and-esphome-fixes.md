# What to fix in Home Assistant and ESPHome

Gaps found while showing tado heating and hot water in Home Assistant, through Matter ([`matter.md`](matter.md)) and through ESPHome ([`esphome.md`](esphome.md)). **Nothing here is submitted.** The owner decides what to raise, and submits it.

Read on 1 January 2027 in the development versions, [Home Assistant](https://github.com/home-assistant/core) `99652864` and [ESPHome](https://github.com/esphome/esphome) `654fc29e` **[D]**. Nobody has searched for existing issues or pull requests. None of it depends on the draft of Matter 1.7 ([`matter.md`](matter.md), "The water heater").

## In short

| # | Where | What is wrong | Size | Suggestion |
| :--- | :--- | :--- | :--- | :--- |
| 1 | Home Assistant, Matter | A water heater with no water temperature is left out | One line and a test | **Do first** |
| 2 | Home Assistant, Matter | A water heater's own modes, such as Schedule, cannot be seen or picked | One entry and a test | **Do second** |
| 3 | Home Assistant, ESPHome | A water heater's on/off state is ignored | About 4 lines and a test | Worth doing |
| 4 | ESPHome | Its emulated Ethernet does not compile for an ESP32-S3 | A few lines | Worth doing, only helps testing |
| 5 | Home Assistant, Matter | "Eco" is used for plain "on" | Small code, changes behaviour | Ask first |
| 6 | Home Assistant, all water heaters | Nothing says whether it is heating now | Large | Ask first |
| 7 | ESPHome and Home Assistant | A water heater cannot have modes of its own | Medium, in both | Ask first |
| 8 | ESPHome and Home Assistant | A sub-device cannot give its own maker, model or version | Medium, in both | Ask first |

**None of these stops our ESPHome work.** Numbers 1 and 2 matter most, as without the first our Matter hot water cannot be turned on or off in Home Assistant.

## Small fixes

### 1. Matter: show a water heater that has no water temperature

- **Now:** Home Assistant skips the water heater if any required value is empty. With a relay, nothing measures the water, so ours is empty.
- **Why it looks like an oversight:** Matter allows an empty temperature, and Home Assistant accepts one from a Matter thermostat.
- **Fix:** in `homeassistant/components/matter/water_heater.py`, in the entry of `DISCOVERY_SCHEMAS`:

  ```python
  allow_none_value=True,
  ```

- **Check in review:** this also lets the other required values be empty, such as the target and its limits. The thermostat entry does the same.
- **Test to add:** a water heater whose `LocalTemperature` is null still appears, with no current temperature.
- **Tried:** yes, with our water heater. It appeared, with off, eco and high demand **[V host]**.

### 2. Matter: show the water heater's own list of modes

- **Now:** a Matter water heater can list its modes. Ours has Off, Manual and Schedule. Home Assistant does not show the list, so "Schedule" cannot be picked.
- **Why it looks unfinished:** the name "Water heater mode" is in `strings.json`, and `select.py` names the type. Only the entry that creates the dropdown is missing. Ovens, dishwashers and car chargers have one.
- **Fix:** in `homeassistant/components/matter/select.py`, beside `MatterEnergyEvseMode`:

  ```python
  MatterDiscoverySchema(
      platform=Platform.SELECT,
      entity_description=MatterSelectEntityDescription(
          key="MatterWaterHeaterMode",
          translation_key="water_heater_mode",
      ),
      entity_class=MatterModeSelectEntity,
      required_attributes=(
          clusters.WaterHeaterMode.Attributes.CurrentMode,
          clusters.WaterHeaterMode.Attributes.SupportedModes,
      ),
      # don't discover this entry if the supported modes list is empty
      secondary_value_is_not=[],
  ),
  ```

- **Test to add:** the dropdown has the device's modes, shows the current one, and picking one sends `ChangeToMode`.
- **Tried:** no.

### 3. ESPHome integration: use the on/off state of a water heater

- **Now:** an ESPHome water heater can report on or off, apart from its mode. ESPHome's own documentation sets it from a relay. Home Assistant offers the on and off actions, but never reads the state. A heater with on/off and no modes always shows "off".
- **Fix:** in `homeassistant/components/esphome/water_heater.py`, at the start of `current_operation`:

  ```python
  if not self._static_info.supported_modes and (
      self._static_info.supported_features & WaterHeaterFeature.SUPPORTS_ON_OFF
  ):
      return STATE_ON if self._state.state & WaterHeaterStateFlag.ON else STATE_OFF
  ```

  It needs `STATE_OFF` and `STATE_ON` from `homeassistant.const`.
- **Precedent:** the Midea integration shows on/off in the same way.
- **What it does not solve:** a heater with modes and on/off still shows only its mode. Say so in the pull request.
- **Check:** water heaters have no translation for "on", so it may show in lowercase.
- **Test to add:** in `tests/components/esphome/test_water_heater.py`, a heater with no modes shows on and off. One with modes is unchanged.
- **Tried:** on the class alone **[V host]**, not in a running Home Assistant.
- **We no longer need it:** the water heater proposed for ESPHome has modes. It helps other people's heaters.

### 4. ESPHome: emulated Ethernet on an ESP32-S3

- **Now:** `ethernet: type: OPENETH`, for Espressif's emulator, does not compile for an ESP32-S3.
- **Cause:** `ethernet_component.h` always uses `emac_rmii_clock_mode_t` and `EMAC_CLK_EXT_IN` when the Ethernet is not SPI. An ESP32-S3 has no built-in Ethernet, so neither exists there.
- **Fix:** leave out `clk_mode_` and `set_clk_mode()` unless `CONFIG_ETH_USE_ESP32_EMAC` is set, as the same file already does for another declaration.
- **Tried:** no. Our trial gets round it with two build flags. The fault was seen in 2026.12.3 **[V host]**, and the same lines are still in the development version **[D]**.

## Ask first

These change what people see or need an agreed design. Open a discussion before writing code.

### 5. Matter: what "Eco" should mean

- **Now:** Home Assistant shows off, high demand for a boost, and "Eco" for everything else.
- **Problem:** the developer documentation describes Eco as an "energy efficient mode". Plain "on" is not that.
- **Proposal:** where a device lists its modes, use them:

  | The device's mode | Shown as |
  | :--- | :--- |
  | Off | Off |
  | Manual | Performance |
  | Schedule (Matter calls it Timed) | Eco |
  | Boost active | High demand |

- **For us:** Matter and ESPHome would then use the same words.
- **Against:** it changes other makes' water heaters, so automations that use Eco could break. Neither word is an exact match, and number 2 already makes the modes available.

### 6. Water heaters: say what it is doing now

- **Now:** a thermostat has `hvac_action`, such as heating or idle. A water heater has only its mode. In Eco it counts as on, also while the schedule has it off.
- **Proposal:** a similar optional attribute for water heaters.
- **Against:** it touches the base entity, the frontend, voice and documentation, so it needs an architecture discussion.
- **Until then:** a "Hot water demand" sensor is proposed beside ours.

### 7. ESPHome: custom modes for water heaters

- **Now:** the list is fixed: off, eco, electric, performance, high demand, heat pump and gas. ESPHome thermostats can already have presets with any name.
- **Proposal:** the same for water heaters, so that "Schedule" can be called that. Home Assistant's documentation allows modes of an integration's own.
- **Needs:** a change to ESPHome's protocol, its client library `aioesphomeapi`, and Home Assistant.

### 8. ESPHome: details of a sub-device

- **Now:** a sub-device has a name, an area and how it relates to its parent. Home Assistant gives it the maker and model of the main board, or for a child device none of its own. A tado valve cannot show that it is a tado VA02, or its firmware version.
- **Proposal:** optional maker, model, serial number and version for each sub-device.
- **Needs:** the same three projects as number 7.
- **Until then:** sensors can show the version and serial number.

## Not worth raising

- **Matter's turn-on action picks Eco.** It follows from number 5.
- **Home Assistant needs an option for test certificates to pair our bridge.** That is deliberate, and their project is already considering a question for each device.

## Before it is submitted

Both are projects of the Open Home Foundation. Its AI policy (`AI_POLICY.md` in Home Assistant's repository) allows AI as a tool, with conditions:

- **A person submits it,** and understands every line. They close work that an agent submits by itself.
- **It is described in that person's own words,** using their template.
- **That person answers the maintainers.** AI is not to write those answers.

Use one pull request for each number, and search for an existing issue first. ESPHome also has notes for work done with AI, in its `AGENTS.md`.
