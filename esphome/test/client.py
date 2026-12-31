"""Home Assistant's own ESPHome client (aioesphomeapi) against the trial in the emulator (run.sh).

client.py first <api port> <page port> <key>    thermostat, commands, config page, and until it is saved
client.py second <api port> <page port> <key>   after a restart: what was kept
"""

import asyncio
import json
import math
import sys
import urllib.request

from aioesphomeapi import APIClient, ClimateMode, ClimateState

SAVED_S = 100  # the framework saves after a minute


def page(port: int, path: str) -> tuple[int, bytes, str]:
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    with opener.open(f"http://127.0.0.1:{port}{path}", timeout=20) as answer:
        return answer.status, answer.read(), answer.headers.get("Content-Type", "")


async def main() -> None:
    run, api_port, page_port = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    lines: list[str] = []
    states: list[ClimateState] = []
    changed = asyncio.Event()

    async def until(what: str, is_so, seconds: float = 20) -> None:
        async def wait() -> None:
            while not is_so():
                changed.clear()
                await changed.wait()

        try:
            await asyncio.wait_for(wait(), seconds)
        except TimeoutError:
            last = states[-1] if states else None
            print("\n".join(lines[-40:]))
            raise SystemExit(f"FAILED: {what}; the last state is {last}") from None
        print(f"ok: {what}")

    def on_state(state) -> None:
        if isinstance(state, ClimateState):
            states.append(state)
            changed.set()

    def on_log(message) -> None:
        lines.append(message.message.decode(errors="replace"))
        changed.set()

    def shows(mode: ClimateMode, target: float):
        return lambda: (
            bool(states)
            and states[-1].mode == mode
            and math.isclose(states[-1].target_temperature, target, abs_tol=0.01)
        )

    def logged(text: str, since: int = 0) -> bool:
        return any(text in line for line in lines[since:])

    client = APIClient("127.0.0.1", api_port, None, noise_psk=sys.argv[4])
    await client.connect(login=True)
    client.subscribe_logs(on_log, log_level=5)
    info = await client.device_info()
    print(f"ok: {info.name}, ESPHome {info.esphome_version}, {info.model}")
    entities, _ = await client.list_entities_services()
    zone = next(entity for entity in entities if entity.name == "Lounge")
    assert set(zone.supported_modes) == {ClimateMode.OFF, ClimateMode.HEAT, ClimateMode.AUTO}
    client.subscribe_states(on_state)
    client.subscribe_home_assistant_states_and_services(
        on_state=lambda *_: None, on_service_call=lambda *_: None, on_state_sub=lambda *_: None
    )

    if run == "second":
        # The valve starts again with 20 C, so 18 C is from the schedule in the flash. run.sh checks
        # the log for what else was kept.
        await until("the zone follows the schedule that was kept", shows(ClimateMode.AUTO, 18.0), 60)
    else:
        await until(
            "the valve's temperature arrives",
            lambda: bool(states) and math.isclose(states[-1].current_temperature, 21.53, abs_tol=0.01),
            40,
        )
        # The bridge asks the valve for its zone's state 20 s after the start, and then writes.
        await until("the zone follows its schedule", shows(ClimateMode.AUTO, 18.0), 60)
        for what, command, mode, target in (
            ("a target", {"target_temperature": 20.5}, ClimateMode.HEAT, 20.5),
            ("auto", {"mode": ClimateMode.AUTO}, ClimateMode.AUTO, 18.0),
        ):
            since = len(lines)
            client.climate_command(zone.key, **command)
            await until(f"{what} is taken", shows(mode, target))
            await until(f"{what} is sent to the valve", lambda n=since: logged("the zone's owner", n))
        since = len(lines)
        client.climate_command(zone.key, mode=ClimateMode.OFF)
        await until("off is taken", lambda: states[-1].mode == ClimateMode.OFF)
        client.climate_command(zone.key, mode=ClimateMode.AUTO)
        await until("auto after off is taken", shows(ClimateMode.AUTO, 18.0))

    loop = asyncio.get_running_loop()
    for path in ("/", "/api/status"):
        code, body, kind = await loop.run_in_executor(None, page, page_port, path)
        assert code == 200 and body, path
        print(f"ok: the config page's {path}: {len(body)} bytes, {kind}")
        if path != "/":
            print(json.dumps(json.loads(body))[:600])
    if run == "first":
        await until("it is saved", lambda: logged("bridge: record seq", since), SAVED_S)
    for line in lines:
        if "WARN" in line or "[W]" in line or "[E]" in line or "Longest" in line or "took a long" in line:
            print("log:", line)
    await client.disconnect()


asyncio.run(main())
