"""A new Home Assistant and the trial in the emulator, on a network link of their own.

home_assistant.py <flash image> <folder> [--key <the api's key>] [--by-address] [--stay <seconds>]

It needs root for the link, qemu-system-xtensa in the PATH, and Home Assistant with the requirements
of its esphome integration in the Python that runs it. The bridge has to be found by Home Assistant
itself, unless --by-address says to give its address. With a key, a wrong one is tried first.
"""

import argparse
import asyncio
import base64
import contextlib
import fcntl
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
from pathlib import Path

import aiohttp

LINK, OURS, BRIDGE, PORT = "tado-trial", "10.71.0.1", "10.71.0.2", 18123
URL = f"http://{OURS}:{PORT}"
CLIMATE = "climate.tado_trial_lounge"


def link(up: bool) -> None:
    tap = os.open("/dev/net/tun", os.O_RDWR)
    fcntl.ioctl(tap, 0x400454CA, struct.pack("16sH22x", LINK.encode(), 0x1002))  # TUNSETIFF: a tap
    fcntl.ioctl(tap, 0x400454CB, int(up))  # TUNSETPERSIST: it goes with its last user, or stays
    if up:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            for request, address in ((0x8916, OURS), (0x891C, "255.255.255.0")):
                packed = struct.pack("16sH2x4s8x", LINK.encode(), 2, socket.inet_aton(address))
                fcntl.ioctl(s, request, packed)
            fcntl.ioctl(s, 0x8914, struct.pack("16sH22x", LINK.encode(), 0x1043))  # up, multicast
    os.close(tap)


class Home:
    """Home Assistant's own interface, as its pages use it."""

    def __init__(self, session: aiohttp.ClientSession) -> None:
        self.session, self.headers, self.number = session, {}, 0

    async def rest(self, method: str, path: str, **data):
        async with self.session.request(method, URL + path, headers=self.headers, **data) as r:
            assert r.status < 300, f"{path}: {r.status} {await r.text()}"
            return await r.json()

    async def start(self) -> dict:
        async with asyncio.timeout(60):
            while True:
                with contextlib.suppress(aiohttp.ClientError):
                    async with self.session.get(URL + "/api/onboarding") as r:
                        if r.status == 200:
                            break
                await asyncio.sleep(0.3)
        user = {"name": "Trial", "username": "trial", "password": "trial", "language": "en"}
        code = await self.rest(
            "POST", "/api/onboarding/users", json={"client_id": URL + "/", **user}
        )
        form = {
            "client_id": URL + "/",
            "grant_type": "authorization_code",
            "code": code["auth_code"],
        }
        token = await self.rest("POST", "/auth/token", data=form)
        self.headers = {"Authorization": f"Bearer {token['access_token']}"}
        self.socket = await self.session.ws_connect(URL + "/api/websocket")
        await self.socket.receive_json()
        await self.socket.send_json({"type": "auth", "access_token": token["access_token"]})
        assert (await self.socket.receive_json())["type"] == "auth_ok"
        return token

    async def ask(self, kind: str, **data):
        self.number += 1
        await self.socket.send_json({"id": self.number, "type": kind, **data})
        answer = await self.socket.receive_json()
        assert answer["success"], answer
        return answer["result"]

    async def flow(self, flow_id: str | None, data: dict) -> dict:
        path = "/api/config/config_entries/flow" + (f"/{flow_id}" if flow_id else "")
        return await self.rest("POST", path, json=data)

    async def act(self, service: str, **data) -> None:
        await self.rest("POST", f"/api/services/climate/{service}", json={"entity_id": CLIMATE, **data})

    async def until(self, what: str, is_so, seconds: float = 30) -> None:
        state = None
        try:
            async with asyncio.timeout(seconds):
                while True:
                    states = await self.rest("GET", "/api/states")
                    state = next((s for s in states if s["entity_id"] == CLIMATE), None)
                    if state is not None and is_so(state["state"], state["attributes"]):
                        break
                    await asyncio.sleep(0.2)
        except TimeoutError:
            raise SystemExit(f"FAILED: {what}; the thermostat is {state}") from None
        print(f"ok: {what}", flush=True)


async def pair(home: Home, key: str | None, by_address: bool) -> None:
    if by_address:
        flow = await home.flow(None, {"handler": "esphome"})
        flow = await home.flow(flow["flow_id"], {"host": BRIDGE, "port": 6053})
    else:
        async with asyncio.timeout(60):
            while not (found := await home.ask("config_entries/flow/progress")):
                await asyncio.sleep(0.3)
        assert [f["handler"] for f in found] == ["esphome"], found
        print(f"ok: found by itself, as {found[0]['context']['title_placeholders']}", flush=True)
        flow = await home.flow(found[0]["flow_id"], {})
    if key:
        assert flow.get("step_id") == "encryption_key", flow
        wrong = base64.b64encode(bytes(32)).decode()
        flow = await home.flow(flow["flow_id"], {"noise_psk": wrong})
        assert flow["errors"] == {"base": "invalid_psk"}, flow
        print("ok: a wrong key is refused", flush=True)
        flow = await home.flow(flow["flow_id"], {"noise_psk": key})
    # Last it offers a name and an area.
    while flow["type"] == "form" and not flow.get("errors"):
        flow = await home.flow(flow["flow_id"], {})
    assert flow["type"] == "create_entry", flow
    print("ok: the bridge is added", flush=True)


async def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("flash", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--key")
    p.add_argument("--by-address", action="store_true")
    p.add_argument("--stay", type=float, default=0)
    a = p.parse_args()
    lock = Path(f"/tmp/{LINK}.lock").open("w")  # held until the program ends
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    config = a.out / "ha"
    shutil.rmtree(config, ignore_errors=True)
    (config / ".storage").mkdir(parents=True)
    (config / "configuration.yaml").write_text(
        f"http:\n  server_port: {PORT}\nfrontend:\nconfig:\nzeroconf:\nlogger:\n  default: info\n"
    )
    # Its own choice would be the computer's way to the internet.
    (config / ".storage/core.network").write_text(
        json.dumps(
            {"version": 1, "key": "core.network", "data": {"configured_adapters": [LINK]}}
        )
    )

    def bridge(log: str) -> subprocess.Popen:
        with (a.out / log).open("wb") as f:
            return subprocess.Popen(
                ["qemu-system-xtensa", "-nographic", "-machine", "esp32s3", "-no-reboot"]
                + ["-drive", f"file={a.flash},if=mtd,format=raw"]
                + ["-nic", f"tap,model=open_eth,ifname={LINK},script=no,downscript=no"],
                stdin=subprocess.DEVNULL, stdout=f, stderr=f,
            )

    link(True)
    started = []
    try:
        with (a.out / "ha.log").open("wb") as f:
            hass = [sys.executable, "-m", "homeassistant", "-c", str(config)]
            started.append(subprocess.Popen(hass, stdout=f, stderr=f))
        started.append(bridge("bridge_first.log"))
        async with aiohttp.ClientSession() as session:
            home = Home(session)
            token = await home.start()
            (a.out / "token.json").write_text(json.dumps(token))  # of this throw-away home
            await pair(home, a.key, a.by_address)
            at = lambda mode, target: lambda s, v: s == mode and v.get("temperature") == target
            # The bridge asks the valve for its zone's state 20 s after the start, and then writes.
            await home.until("the thermostat follows its schedule", at("auto", 18.0), 60)
            await home.until("it has the valve's temperature", lambda s, v: v["current_temperature"] == 21.5)
            await home.act("set_temperature", temperature=20.5)
            await home.until("a target is taken", at("heat", 20.5))
            await home.act("set_hvac_mode", hvac_mode="off")
            await home.until("off is taken", lambda s, v: s == "off")
            await home.act("set_hvac_mode", hvac_mode="auto")
            await home.until("auto is taken", at("auto", 18.0))
            if a.stay:
                print("ready", flush=True)
                await asyncio.sleep(a.stay)
            started[1].kill()
            started[1].wait()
            # Home Assistant only learns of it from the answers that no longer come.
            await home.until("a bridge with no power is unavailable", lambda s, v: s == "unavailable", 150)
            started[1] = bridge("bridge_second.log")
            await home.until("it is back by itself after a restart", at("auto", 18.0), 90)
    finally:
        for process in started:
            process.terminate()
        for process in started:
            process.wait()
        link(False)


asyncio.run(main())
