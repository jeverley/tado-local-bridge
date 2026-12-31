"""For test_emulator.sh: asks the emulated board for an identity, as the config page does
(docs/config-page.md). emulator_identity.py PORT [both|wifi|none]: then for a factory reset that keeps that"""
import http.client
import json
import sys
import time


def ask(method, path, key, body=None):
    for tries in range(20):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=60)
        try:
            c.request(method, "/api/" + path, body, {"X-Config-Key": key})
            r = c.getresponse()
            return r.status, r.read().decode().strip()
        except OSError:
            if tries == 19:
                raise
            time.sleep(0.2)
        finally:
            c.close()


port = int(sys.argv[1])
print("locked:", *ask("POST", "v1/identity", "0" * 32))
key = json.loads(ask("POST", "unlock", "none")[1])["key"]
for _ in range(100):  # the made-up button (main/config_button.c)
    if json.loads(ask("GET", "unlock", key)[1])["state"] == "unlocked":
        break
    time.sleep(0.2)
home = json.loads(ask("GET", "v1/bridge", key)[1])
print("bridge:", home.get("serial"), home.get("identity"))
code, text = ask("POST", "v1/identity", key)
print("asked:", code, text)
if code == 204:
    print("again:", *ask("POST", "v1/identity", key))
if len(sys.argv) > 2:
    keep = json.dumps({"keep_wifi": sys.argv[2] != "none", "keep_identity": sys.argv[2] == "both"})
    print("reset:", *ask("POST", "v1/reset", key, keep))
