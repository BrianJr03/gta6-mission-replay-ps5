#!/usr/bin/env python3
"""Sends GTA Replay to a PS5 on your network, starts it and opens its page in your browser.

    python start_replay.py 192.168.1.50         send, start, open the page
    python start_replay.py 192.168.1.50 --log   save its log as replay-log.txt next to this script
    python start_replay.py 192.168.1.50 --story save what the game's story tables have, as story-list.txt

Needs Python 3.8 or newer and nothing else. Keep mission-replay.elf in the same folder as this script.
You need the script only to put it on the PS5 and for the log: from then on, start it in Payload Manager.
The PS5 needs Payload Manager running (port 8084), or an ELF loader that is open to the network (port 9021).
"""
import argparse
import ipaddress
import json
import socket
import sys
import time
import urllib.parse
import urllib.request
import webbrowser
from pathlib import Path

HERE = Path(__file__).resolve().parent
PORT = 9896
DIRECT = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def manager(ip, path, data=None, post=False):
    """One request to Payload Manager; raises OSError when it fails or refuses."""
    request = urllib.request.Request(f"http://{ip}:8084{path}", data=data if data is not None else (b"" if post else None),
                                     method="POST" if post else "GET",
                                     headers={"X-PLDMGR-Request": "1", "Content-Type": "application/octet-stream"})
    with DIRECT.open(request, timeout=30) as answer:
        return answer.read()


def by_manager(ip, elf):
    """"started", "uploaded" when it has to be launched by hand, or None."""
    name = urllib.parse.quote(elf.name)
    try:
        manager(ip, f"/manage:upload?filename={name}&mode=replace", elf.read_bytes(), post=True)
    except OSError:
        return None
    try:
        slot = json.loads(manager(ip, f"/manage:check?filename={name}"))["existing"]["slot"]
        manager(ip, "/loadpayload:" + urllib.parse.quote(slot), post=True)
        return "started"
    except (OSError, ValueError, KeyError, TypeError):
        return "uploaded"


def by_loader(ip, elf):
    try:
        with socket.create_connection((ip, 9021), timeout=5) as s:
            s.settimeout(30)
            s.sendall(elf.read_bytes())
        return "started"
    except OSError:
        return None


def page(ip, path="/state", post=False, wait=8):
    """What GTA Replay answers, or None."""
    request = urllib.request.Request(f"http://{ip}:{PORT}{path}", data=b"" if post else None,
                                     headers={"X-Mission-Replay": "1"})
    try:
        with DIRECT.open(request, timeout=wait) as answer:
            return answer.read()
    except OSError:
        return None


def main():
    ask = argparse.ArgumentParser(description="Start GTA Replay on the PS5, or save its log.")
    ask.add_argument("ip", nargs="?", help="the PS5's address (Settings > Network > View Connection Status)")
    ask.add_argument("--log", action="store_true", help="save the log of the GTA Replay that is running")
    ask.add_argument("--story", action="store_true", help="save the list of everything in the game's story tables")
    ask.add_argument("--no-browser", action="store_true", help="only print the page's address")
    args = ask.parse_args()
    ip = (args.ip or input("PS5 IP address: ")).strip()
    try:
        ipaddress.IPv4Address(ip)
    except ValueError:
        sys.exit(f"{ip} is not an IP address like 192.168.1.50.")

    if args.log:
        log = page(ip, "/log")
        if log is None:
            sys.exit("GTA Replay is not running there. Start it again and then get the log: it is /data/mission-replay/"
                     "replay-before.log on the PS5 then.")
        out = HERE / "replay-log.txt"
        out.write_bytes(log)
        print(f"Saved {out}")
        return

    if args.story:
        story = page(ip, "/story", wait=60)
        if story is None:
            sys.exit("No answer. GTA Replay has to be running, with your save loaded and no replay on.")
        if not story.rstrip().endswith(b"end"):
            sys.exit("Only a part of the list came. Try again.")
        out = HERE / "story-list.txt"
        out.write_bytes(story)
        print(f"Saved {out}")
        return

    elf = HERE / "mission-replay.elf"
    if not elf.is_file():
        sys.exit(f"{elf} is missing. Put it in the same folder as this script.")
    if page(ip) is not None:                 # the page has to be the new one's: end a copy that runs already
        said = json.loads(page(ip, "/stop", post=True) or b"{}")
        if said.get("ok") is False:
            sys.exit(f"GTA Replay is running already. {said.get('text', '')}")
        time.sleep(2)
    state = by_manager(ip, elf) or by_loader(ip, elf)
    if state is None:
        sys.exit(f"Payload Manager did not answer at {ip}:8084. Open it on the PS5, check the address, and run this again.")
    print("Sent and started." if state == "started" else
          "Uploaded to Payload Manager, but it could not be started from here. Launch mission-replay there now.")
    end = time.monotonic() + (30 if state == "started" else 180)
    while page(ip) is None:
        if time.monotonic() > end:
            sys.exit("Its page did not come up. Did a GTA Replay notification show on the PS5?")
        time.sleep(1)
    print("In story mode, L1 + R3 opens the menu in the game.")
    address = f"http://{ip}:{PORT}"
    print(f"Pick your mission at {address} (this computer or your phone).")
    if not args.no_browser:
        webbrowser.open(address)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        sys.exit("\nStopped.")
