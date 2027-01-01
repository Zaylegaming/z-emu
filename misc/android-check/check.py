#!/usr/bin/env python3
# Copyright 2027 Z Emu contributors
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""Installs the Android app on the running emulator, goes through its first start like a person,
opens the programs of misc/test-programs, and keeps pictures and logs.

With the address of the service of online-server/ in Z_EMU_ONLINE_SERVICE, it also plays with
somebody else. NETWORK_PLAYER is then the program that misc/network-player.sh builds.

Usage: check.py <apk> <abi> <output folder>
"""

import os
import re
import struct
import subprocess
import sys
import time
import zlib
import xml.etree.ElementTree as ET
from pathlib import Path

APP = "org.z_emu.zemu"
# The names of the folders below put them first in the picker, whose end is not always listed.
GAMES = ["lenny.3dsx", "gbatest.gba", "dstest.nds", "keyboard.3dsx"]
SERVICE = os.environ.get("Z_EMU_ONLINE_SERVICE")

apk, abi, out = sys.argv[1], sys.argv[2], Path(sys.argv[3])
out.mkdir(parents=True, exist_ok=True)
programs = Path(__file__).resolve().parent.parent / "test-programs"
failures = []
pictures = 0


def adb(*args, timeout=90, check=True, binary=False):
    r = subprocess.run(["adb", *args], capture_output=True, timeout=timeout)
    if check and r.returncode:
        raise RuntimeError(f"adb {args}: {r.stdout.decode()} {r.stderr.decode()}")
    return r.stdout if binary else r.stdout.decode(errors="replace")


def shell(command, **kw):
    return adb("shell", command, **kw)


def say(text):
    print(f"[{time.strftime('%H:%M:%S')}] {text}", flush=True)


def picture(name):
    """Keeps a picture, and returns how many different colours it has."""
    global pictures
    pictures += 1
    png = adb("exec-out", "screencap", "-p", binary=True)
    (out / f"{pictures:02d}-{name}.png").write_bytes(png)
    return colours(png)


def colours(png):
    pos, data, width, channels = 8, b"", 0, 4
    while pos < len(png):
        size, kind = struct.unpack_from(">I4s", png, pos)
        if kind == b"IHDR":
            width, _, _, colour = struct.unpack_from(">IIBB", png, pos + 8)
            channels = {2: 3, 6: 4}[colour]
        elif kind == b"IDAT":
            data += png[pos + 8 : pos + 8 + size]
        pos += 12 + size
    # The bytes are filtered, so this is only an estimate, but a flat picture gives very few.
    raw = zlib.decompress(data)
    return len({raw[i : i + channels] for i in range(1, len(raw) - channels, channels * 7)})


def nodes():
    """The elements on the screen: text, resource name, and centre."""
    for _ in range(4):
        shell("rm -f /data/local/tmp/ui.xml", check=False)
        try:
            # It must end in the phone too: two of them cannot run at the same time.
            shell("timeout 25 uiautomator dump /data/local/tmp/ui.xml", check=False, timeout=40)
            root = ET.fromstring(shell("cat /data/local/tmp/ui.xml"))
        except (RuntimeError, ET.ParseError, subprocess.TimeoutExpired):
            time.sleep(1)
            continue
        found = []
        for n in root.iter("node"):
            x1, y1, x2, y2 = map(int, re.findall(r"-?\d+", n.get("bounds")))
            text = n.get("text") or n.get("content-desc") or ""
            found.append((text, n.get("resource-id", ""), ((x1 + x2) // 2, (y1 + y2) // 2)))
        return found
    return []


def find(wanted, timeout=60):
    """Waits for an element with this text, or this resource name if it begins with "id/"."""
    end = time.time() + timeout
    while True:
        for text, name, centre in nodes():
            # The system writes the text of some buttons in capitals.
            if name.endswith(wanted) if wanted.startswith("id/") else text.lower() == wanted.lower():
                return centre
        if time.time() > end:
            return None
        time.sleep(1)


def tap(wanted, timeout=60, optional=False):
    centre = find(wanted, timeout)
    if centre:
        say(f"tap {wanted}")
        shell(f"input tap {centre[0]} {centre[1]}")
        time.sleep(1.5)
        return True
    if optional:
        return False
    picture("missing")
    raise RuntimeError(f"'{wanted}' is not on the screen: {[n[0] or n[1] for n in nodes()]}")


def process():
    return shell(f"pidof {APP}", check=False).strip()


def choose_folder(name, inside=False):
    """Uses the folder picker of Android. It opens in the last folder that was used."""
    time.sleep(5)
    device = shell("getprop ro.product.model").strip()
    if inside:
        tap(device)  # The storage of the phone, in the path at the top.
    elif not find(name, 60):
        tap("Show roots")
        tap(device)
    tap(name)
    tap("Use this folder")
    tap("Allow")
    time.sleep(2)


def first_start():
    shell(f"am start -W -n {APP}/org.citra.citra_emu.ui.main.MainActivity")
    time.sleep(6)
    picture("first-start")
    tap("Get started")
    time.sleep(1)
    picture("permissions")
    tap("Next")
    time.sleep(1)
    picture("folders")
    tap("Select User Folder")
    choose_folder("AAA-Data")
    tap("OK")
    time.sleep(4)
    tap("Applications")
    choose_folder("AAA-Games", inside=True)
    picture("folders-done")
    tap("Next")
    tap("Continue")
    time.sleep(5)
    picture("library")


def settings():
    """Changes settings of the app, which reads the file when it starts."""
    change = {"performance_overlay_enable": 1, "performance_overlay_show_speed": 1}
    if abi == "arm64-v8a":
        # The translator does not know SEVL, an instruction that the fast processor of the 3DS uses.
        change["use_cpu_jit"] = 0
    if SERVICE:
        # This is the address of the computer for the emulated phone.
        change["web_api_url"] = SERVICE.replace("127.0.0.1", "10.0.2.2")
    shell(f"am force-stop {APP}")
    for name, value in change.items():
        shell(f"sed -i 's|^{name} *=.*|{name} = {value}|' /sdcard/AAA-Data/config/config.ini")
    shell(f"am start -W -n {APP}/org.citra.citra_emu.ui.main.MainActivity")
    time.sleep(6)


def texts():
    return [n[0] for n in nodes() if n[0]]


def play(number, game):
    """Opens the game at this place in the list, and leaves it with the menu."""
    say(f"game {game}")
    cards = [n for n in nodes() if n[1].endswith("id/card_game")]
    x, y = cards[number][2]
    before = process()
    shell(f"input tap {x} {y}")
    time.sleep(25)
    count = picture(game)
    say(f"{game}: {[t for t in texts() if '%' in t or 'FPS' in t]}")
    # Android may start the app again when it stops, so look for the same process.
    running = process() == before
    say(f"{game}: {count} colours, {'running' if running else 'STOPPED'}")
    if not running:
        failures.append(f"{game}: the app stopped")
        shell(f"am start -W -n {APP}/org.citra.citra_emu.ui.main.MainActivity")
        time.sleep(6)
        return
    if count < 8:
        failures.append(f"{game}: the picture is empty")
    shell("input keyevent BACK")
    time.sleep(3)
    picture(f"{game}-menu")
    for _ in range(4):
        if tap("Close Game", 4, optional=True):
            break
        shell("input swipe 100 700 100 250 300")
    else:
        failures.append(f"{game}: no menu")
    tap("OK", 5, optional=True) or tap("Yes", 3, optional=True)
    time.sleep(4)
    if not find("id/card_game", 10):
        picture(f"{game}-after")
        failures.append(f"{game}: did not come back to the list")
        shell(f"am force-stop {APP}")
        shell(f"am start -W -n {APP}/org.citra.citra_emu.ui.main.MainActivity")
        time.sleep(6)


def network_player(*args):
    """Starts a player without a screen on the computer."""
    log = open(out / f"network-player-{args[0]}.txt", "w+")
    return subprocess.Popen([os.environ["NETWORK_PLAYER"], *args], stdout=log), log.name


def wait_for_line(path, pattern, timeout=30):
    for _ in range(timeout * 2):
        if match := re.search(pattern, Path(path).read_text(), re.M):
            return match
        time.sleep(0.5)
    raise RuntimeError(f"no '{pattern}' in {path}: {Path(path).read_text()}")


def expect(text, name):
    found = find(text, 40)
    picture(name)
    say(f"{name}: {texts()}")
    if not found:
        raise RuntimeError(f"{name}: no '{text}' on the screen")


def multiplayer():
    """Joins the room of somebody else, then invites them."""
    friend, log = network_player("host", "Camille", "400")
    try:
        code = wait_for_line(log, r"^code: (\w{6})$")[1]
        tap("Options")
        tap("Multiplayer")
        picture("multiplayer")
        tap("Join with a Code")
        tap("id/code")
        shell("input text AAAAAA")
        picture("join-wrong-code")
        tap("Join")
        time.sleep(4)
        picture("join-refused")
        shell("input keyevent KEYCODE_MOVE_END")
        shell("input keyevent " + " ".join(["KEYCODE_DEL"] * 6))
        shell(f"input text {code}")
        tap("Join")
        expect("Camille", "joined")
        wait_for_line(log, r"^players: Camille, .+$")
        tap("Exit Room")
        wait_for_line(log, r"^players: Camille, .+\n(.*\n)*players: Camille$")
    finally:
        friend.kill()

    tap("Multiplayer")
    tap("Invite Friends")
    if not find("id/text_code", 40):
        picture("no-invitation")
        raise RuntimeError("no invitation")
    code = next(n[0] for n in nodes() if n[1].endswith("id/text_code"))
    friend, log = network_player("join", "Camille", "60", code)
    try:
        wait_for_line(log, r"^players: .+, Camille$")
        expect("Camille", "invited")
        tap("Exit Room")
        wait_for_line(log, r"^the room is closed$")
    finally:
        friend.kill()
    say("multiplayer works")


def main():
    if shell("getprop ro.boot.qemu").strip() != "1":
        raise RuntimeError("This empties the storage of the phone: only for an emulator")
    say(shell("getprop ro.build.version.release; getprop ro.product.cpu.abilist").replace("\n", " "))
    adb("uninstall", APP, check=False)
    adb("install", "--abi", abi, "-g", apk, timeout=300)
    shell(f"appops set {APP} MANAGE_EXTERNAL_STORAGE allow")
    # The tool that lists the screen stops on a picker with many folders.
    shell("rm -rf /sdcard/*", check=False)
    shell("mkdir -p /sdcard/AAA-Data /sdcard/AAA-Games")
    for game in GAMES:
        adb("push", str(programs / game), "/sdcard/AAA-Games/")
    shell("settings put system accelerometer_rotation 0")
    # Without a graphics card, each point of the screen costs a lot.
    shell("wm size 540x1200; wm density 210")
    shell("svc power stayon true", check=False)
    # Android explains the full screen the first time, over the game.
    shell("settings put secure immersive_mode_confirmations confirmed")
    for animation in ("window_animation", "transition_animation", "animator_duration"):
        shell(f"settings put global {animation}_scale 0")
    first_start()
    settings()
    found = texts()
    say(f"list: {found}")
    cards = [n for n in nodes() if n[1].endswith("id/text_game_title")]
    if len(cards) != len(GAMES):
        failures.append(f"{len(cards)} games in the list instead of {len(GAMES)}")
    for number, card in enumerate(cards):
        play(number, re.sub(r"\W+", "-", card[0]))
    if SERVICE:
        multiplayer()


# It is written all the time, because the emulator can stop too.
log = subprocess.Popen(["adb", "logcat"], stdout=open(out / "logcat.txt", "wb"))
try:
    main()
except Exception as error:  # Keep the logs in every case.
    failures.append(str(error))
    try:
        picture("error")
    except Exception as second:
        print(second)
finally:
    log.terminate()
    (out / "crash.txt").write_text(adb("logcat", "-b", "crash", "-d", check=False))
    adb("pull", "/sdcard/AAA-Data/log", str(out / "log"), check=False)
    adb("pull", "/sdcard/AAA-Data/config", str(out / "config"), check=False)

crash = (out / "crash.txt").read_text()
if APP in crash:
    failures.append("there are crash reports")
    print(crash[:6000])
for failure in failures:
    say(f"FAILED {failure}")
say("FAILED" if failures else "All good")
sys.exit(bool(failures))
