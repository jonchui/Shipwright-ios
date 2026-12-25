#!/usr/bin/env python3
"""Move Ocarina of Time saves between the Mac, the simulator, the Vision Pro and the iPhone.

Every app keeps the same files in its Documents/Save folder: file1.sav, file2.sav,
file3.sav (one per save slot) and global.sav (settings). This tool reads and writes that
folder for each app, so a save made in one opens in another.

    scripts/save-transfer.py list
    scripts/save-transfer.py copy diorama mac
    scripts/save-transfer.py latest diorama
    scripts/save-transfer.py sync diorama mac
    scripts/save-transfer.py history
    scripts/save-transfer.py backup vision
    scripts/save-transfer.py backups
    scripts/save-transfer.py restore vision-20261223-183000 sim

Close the game in the destination app first: a running game can write its old save over
the new one when it saves or quits. The tool backs up the destination before it writes.

`list`, `latest`, `history` and `sync` take `--json` and print the same fields the guide
panel reads on the device (see docs/save-transfer.md): hearts, rupees, age, deaths,
buildVersion, scene, sceneName, day, time, percentFinished and progress.
"""

import argparse
import datetime
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

HOME = Path.home()
BACKUP_ROOT = Path(os.environ.get("OCARINA_SAVES_DIR", HOME / "OcarinaSaves"))

MAC_SAVE_DIR = HOME / "Library/Application Support/com.shipofharkinian.soh/Save"
SIMULATOR_UDID = "ED0D3B2B-52BB-46C1-A976-086380626B76"
VISION_SIMULATOR_UDID = "401A4041-6375-4451-BBA2-17050AF59571"
SIMULATOR_BUNDLE = "com.harbourmasters.soh"
VISION_PRO_UDID = "00008112-001A644021C1A01E"
IPHONE_UDID = "00008150-00061CE914D0C01C"
OCARINA_BUNDLE = "io.wonderandwander.ocarina"
DIORAMA_BUNDLE = "io.wonderandwander.ocarina.diorama"

SLOT_NAME = re.compile(r"^file\d+\.sav$")
SAVE_NAME = re.compile(r"^(?:file\d+|global)\.sav$")
SETTINGS_NAME = "global.sav"
DEVLECTL_TIMEOUT = "90"

# Scene names by scene number, copied from the engine's own table (sceneNames in
# vendor/Shipwright/soh/soh/util.cpp, read by SohUtils::GetSceneName). The index is
# play->sceneNum (what GuideState.c reads) and SaveContext.savedSceneNum in the save.
SCENE_NAMES = {
    0x00: "Inside the Deku Tree",
    0x01: "Dodongo's Cavern",
    0x02: "Inside Jabu-Jabu's Belly",
    0x03: "Forest Temple",
    0x04: "Fire Temple",
    0x05: "Water Temple",
    0x06: "Spirit Temple",
    0x07: "Shadow Temple",
    0x08: "Bottom of the Well",
    0x09: "Ice Cavern",
    0x0A: "Ganon's Tower",
    0x0B: "Gerudo Training Ground",
    0x0C: "Thieves' Hideout",
    0x0D: "Inside Ganon's Castle",
    0x0E: "Ganon's Tower (Collapsing)",
    0x0F: "Inside Ganon's Castle (Collapsing)",
    0x10: "Treasure Box Shop",
    0x11: "Gohma's Lair",
    0x12: "King Dodongo's Lair",
    0x13: "Barinade's Lair",
    0x14: "Phantom Ganon's Lair",
    0x15: "Volvagia's Lair",
    0x16: "Morpha's Lair",
    0x17: "Twinrova's Lair",
    0x18: "Bongo Bongo's Lair",
    0x19: "Ganondorf's Lair",
    0x1A: "Tower Collapse Exterior",
    0x1B: "Market Entrance (Child - Day)",
    0x1C: "Market Entrance (Child - Night)",
    0x1D: "Market Entrance (Ruins)",
    0x1E: "Back Alley (Child - Day)",
    0x1F: "Back Alley (Child - Night)",
    0x20: "Market (Child - Day)",
    0x21: "Market (Child - Night)",
    0x22: "Market (Ruins)",
    0x23: "Temple of Time Exterior (Child - Day)",
    0x24: "Temple of Time Exterior (Child - Night)",
    0x25: "Temple of Time Exterior (Ruins)",
    0x26: "Know-It-All Brothers' House",
    0x27: "House of Twins",
    0x28: "Mido's House",
    0x29: "Saria's House",
    0x2A: "Carpenter Boss's House",
    0x2B: "Back Alley House (Man in Green)",
    0x2C: "Bazaar",
    0x2D: "Kokiri Shop",
    0x2E: "Goron Shop",
    0x2F: "Zora Shop",
    0x30: "Kakariko Potion Shop",
    0x31: "Market Potion Shop",
    0x32: "Bombchu Shop",
    0x33: "Happy Mask Shop",
    0x34: "Link's House",
    0x35: "Back Alley House (Dog Lady)",
    0x36: "Stable",
    0x37: "Impa's House",
    0x38: "Lakeside Laboratory",
    0x39: "Carpenters' Tent",
    0x3A: "Gravekeeper's Hut",
    0x3B: "Great Fairy's Fountain (Upgrades)",
    0x3C: "Fairy's Fountain",
    0x3D: "Great Fairy's Fountain (Spells)",
    0x3E: "Grottos",
    0x3F: "Grave (Redead)",
    0x40: "Grave (Fairy's Fountain)",
    0x41: "Royal Family's Tomb",
    0x42: "Shooting Gallery",
    0x43: "Temple of Time",
    0x44: "Chamber of the Sages",
    0x45: "Castle Hedge Maze (Day)",
    0x46: "Castle Hedge Maze (Night)",
    0x47: "Cutscene Map",
    0x48: "Dampe's Grave & Windmill",
    0x49: "Fishing Pond",
    0x4A: "Castle Courtyard",
    0x4B: "Bombchu Bowling Alley",
    0x4C: "Ranch House & Silo",
    0x4D: "Guard House",
    0x4E: "Granny's Potion Shop",
    0x4F: "Ganon's Tower Collapse & Arena",
    0x50: "House of Skulltula",
    0x51: "Hyrule Field",
    0x52: "Kakariko Village",
    0x53: "Graveyard",
    0x54: "Zora's River",
    0x55: "Kokiri Forest",
    0x56: "Sacred Forest Meadow",
    0x57: "Lake Hylia",
    0x58: "Zora's Domain",
    0x59: "Zora's Fountain",
    0x5A: "Gerudo Valley",
    0x5B: "Lost Woods",
    0x5C: "Desert Colossus",
    0x5D: "Gerudo's Fortress",
    0x5E: "Haunted Wasteland",
    0x5F: "Hyrule Castle",
    0x60: "Death Mountain Trail",
    0x61: "Death Mountain Crater",
    0x62: "Goron City",
    0x63: "Lon Lon Ranch",
    0x64: "Ganon's Castle Exterior",
    0x65: "Jungle Gym",
    0x66: "Ganondorf Test Room",
    0x67: "Depth Test",
    0x68: "Stalfos Mini-Boss Room",
    0x69: "Stalfos Boss Room",
    0x6A: "Sutaru",
    0x6B: "Castle Hedge Maze (Early)",
    0x6C: "Sasa Test",
    0x6D: "Treasure Chest Room",
}

# Progress scoring. Each of the six parts is worth the same 1800 points of 10800:
# stones and medallions 200 each (9), songs 150 each (12), heart containers 90 each
# (20), gold skulltulas 18 each (100), inventory slots 75 each (24), and beating
# Ganon 1800. percentFinished = (points + 54) // 108 (round half up).
MEDALLION_BITS = range(0x00, 0x06)  # 6 medallions
SONG_BITS = range(0x06, 0x12)  # 12 songs
STONE_BITS = range(0x12, 0x15)  # 3 spiritual stones
MAX_HEARTS = 20
MAX_GOLD_SKULLTULAS = 100
INVENTORY_SLOTS = 24
EMPTY_ITEM = 0xFF
PROGRESS_WEIGHTS = {
    "stonesAndMedallions": 200,
    "songs": 150,
    "hearts": 90,
    "goldSkulltulas": 18,
    "inventory": 75,
    "gameComplete": 1800,
}
PERCENT_POINT_DIVISOR = 108  # 10800 points / 100 percent

DEVLECTL_DATE = re.compile(r"(\d+/\d+/\d+,\s*\d+:\d+\s*(?:[AP]M)?)\s*$")


class SaveError(Exception):
    """A problem the user can act on (device offline, game running, no saves)."""


@dataclass
class Entry:
    """One save file in a target's Save folder."""
    name: str
    size: str
    modified: str
    data: bytes
    saved_at: datetime.datetime = None


def run_tool(args, what):
    """Runs a command, returning stdout; raises SaveError with its stderr on failure."""
    result = subprocess.run(args, capture_output=True, text=True)
    if result.returncode != 0:
        detail = (result.stderr or result.stdout).strip().splitlines()
        raise SaveError(f"{what} failed: {detail[-1] if detail else 'no output'}")
    return result.stdout


def human_size(count):
    if count >= 1024 * 1024:
        return f"{count / (1024 * 1024):.1f} MB"
    if count >= 1024:
        return f"{count / 1024:.0f} KB"
    return f"{count} bytes"


def scene_name(scene):
    """Human name for a scene number (play->sceneNum / savedSceneNum), from the engine's table."""
    return SCENE_NAMES.get(scene, "Unknown")


def game_clock(day_time, total_days):
    """In-game day and time. The engine maps dayTime 0..0xFFFF onto 24 hours
    (dayTime * 1440 / 65536 minutes), so 0x8000 is noon. totalDays counts nights
    elapsed, so the displayed day is totalDays + 1 (the guide panel's rule)."""
    minutes = max(0, min(day_time, 0xFFFF)) * 1440 // 65536
    hours, minutes = divmod(minutes, 60)
    return f"Day {total_days + 1}, {hours:02d}:{minutes:02d}"


def count_bits(value, bits):
    """How many of the given bit positions are set in value."""
    return sum(1 for bit in bits if value & (1 << bit))


def progress_breakdown(base, stats):
    """Earned and total for each progress category (see PROGRESS_WEIGHTS)."""
    inventory = base.get("inventory") or {}
    quest_items = inventory.get("questItems", 0)
    items = inventory.get("items") or []
    return {
        "stonesAndMedallions": {
            "earned": count_bits(quest_items, MEDALLION_BITS) + count_bits(quest_items, STONE_BITS),
            "total": len(MEDALLION_BITS) + len(STONE_BITS),
        },
        "songs": {"earned": count_bits(quest_items, SONG_BITS), "total": len(SONG_BITS)},
        "hearts": {
            "earned": min(base.get("healthCapacity", 0) // 16, MAX_HEARTS),
            "total": MAX_HEARTS,
        },
        "goldSkulltulas": {
            "earned": min(inventory.get("gsTokens", 0), MAX_GOLD_SKULLTULAS),
            "total": MAX_GOLD_SKULLTULAS,
        },
        "inventory": {
            "earned": sum(1 for item in items[:INVENTORY_SLOTS] if item != EMPTY_ITEM),
            "total": INVENTORY_SLOTS,
        },
        "gameComplete": {"earned": 1 if stats.get("gameComplete") else 0, "total": 1},
    }


def percent_finished(progress):
    """0..100, rounded half up, from the six equal-weight progress categories."""
    points = sum(PROGRESS_WEIGHTS[part] * part_progress["earned"] for part, part_progress in progress.items())
    return (points + PERCENT_POINT_DIVISOR // 2) // PERCENT_POINT_DIVISOR


def describe_save(name, data):
    """Parsed facts about one save slot, or None for settings or an unreadable file.

    These are the fields the guide panel reads on the device too; keep the names
    and the percent_finished formula in step with the Swift side.
    """
    if name == SETTINGS_NAME:
        return None
    try:
        parsed = json.loads(data)
        base = parsed["sections"]["base"]["data"]
    except (ValueError, KeyError, TypeError):
        return None
    try:
        stats = parsed["sections"]["sohStats"]["data"]
    except (KeyError, TypeError):
        stats = {}
    progress = progress_breakdown(base, stats)
    scene = base.get("savedSceneNum", -1)
    total_days = base.get("totalDays", 0)
    clock = game_clock(base.get("dayTime", 0), total_days)
    _, time_text = clock.split(", ")
    return {
        "slot": name,
        "hearts": base.get("healthCapacity", 0) // 16,
        "rupees": base.get("rupees", 0),
        "age": "adult" if base.get("linkAge", 0) == 1 else "child",
        "deaths": base.get("deaths", 0),
        "buildVersion": stats.get("buildVersion", "?"),
        "scene": scene,
        "sceneName": scene_name(scene),
        "day": total_days + 1,
        "time": time_text,
        "percentFinished": percent_finished(progress),
        "progress": progress,
    }


def summarize(name, data):
    """One line describing a save slot: hearts, rupees, age, location, time, progress % and game version."""
    if name == SETTINGS_NAME:
        return "settings"
    info = describe_save(name, data)
    if info is None:
        return "unreadable"
    return (
        f"{info['hearts']} hearts · {info['rupees']} rupees · {info['age']} · {info['deaths']} deaths"
        f" · {info['sceneName']} · Day {info['day']}, {info['time']} · {info['percentFinished']}%"
        f" · {info['buildVersion']}"
    )


class LocalFolder:
    """A Save folder on this Mac: the Mac app or a simulator app container."""

    def __init__(self, name, label, save_dir):
        self.name = name
        self.label = label
        self.save_dir = save_dir

    def is_running(self):
        return False

    def read_all(self):
        if not self.save_dir.is_dir():
            return []
        entries = []
        for path in sorted(self.save_dir.iterdir()):
            if SAVE_NAME.match(path.name):
                saved_at = datetime.datetime.fromtimestamp(path.stat().st_mtime)
                modified = saved_at.strftime("%b %d %H:%M")
                entries.append(Entry(path.name, human_size(path.stat().st_size), modified,
                                     path.read_bytes(), saved_at))
        return entries

    def write(self, name, data):
        self.save_dir.mkdir(parents=True, exist_ok=True)
        (self.save_dir / name).write_bytes(data)


def is_mac_game_process(command_line):
    """True for this Mac's Ship of Harkinian game, not a simulator's copy of it.

    `pgrep -x soh` also finds the game running inside the iPhone and visionOS
    simulators; those processes live under CoreSimulator and must not count as the
    Mac app running.
    """
    return "CoreSimulator" not in command_line


class MacApp(LocalFolder):
    """Ship of Harkinian.app on this Mac: its saves live under Application Support."""

    def is_running(self):
        result = subprocess.run(["pgrep", "-x", "soh"], capture_output=True, text=True)
        for pid in result.stdout.split():
            command = subprocess.run(["ps", "-o", "command=", "-p", pid],
                                     capture_output=True, text=True).stdout
            if command.strip() and is_mac_game_process(command):
                return True
        return False


class SimulatorApp(LocalFolder):
    """An app in an iPhone simulator; its Save folder sits in the app's data container."""

    def __init__(self, name, label, udid, bundle_id):
        save_dir = find_simulator_save_dir(udid, bundle_id)
        super().__init__(name, label, save_dir)
        self.udid = udid
        self.bundle_id = bundle_id

    def is_running(self):
        booted = subprocess.run(["xcrun", "simctl", "list", "devices", "booted"],
                                capture_output=True, text=True).stdout
        if self.udid not in booted:
            return False
        listed = subprocess.run(["xcrun", "simctl", "spawn", self.udid, "launchctl", "list"],
                                capture_output=True, text=True).stdout
        return self.bundle_id in listed


class MissingApp:
    """A simulator target whose app is not installed right now: reads fail with the reason."""

    def __init__(self, name, label, reason):
        self.name = name
        self.label = label
        self.reason = reason

    def is_running(self):
        return False

    def read_all(self):
        raise SaveError(self.reason)

    def write(self, name, data):
        raise SaveError(self.reason)


def simulator_target(name, label, udid, bundle_id):
    """A SimulatorApp, or a MissingApp when the app is not installed in that simulator."""
    try:
        return SimulatorApp(name, label, udid, bundle_id)
    except SaveError as error:
        return MissingApp(name, label, str(error))


def find_simulator_save_dir(udid, bundle_id):
    """Finds the newest app data container of bundle_id on the simulator device."""
    containers = (HOME / "Library/Developer/CoreSimulator/Devices" / udid
                  / "data/Containers/Data/Application")
    candidates = []
    if containers.is_dir():
        for app in containers.iterdir():
            metadata = app / ".com.apple.mobile_container_manager.metadata.plist"
            try:
                info = plistlib.loads(metadata.read_bytes())
            except (OSError, plistlib.InvalidFileException):
                continue
            documents = app / "Documents"
            if info.get("MCMMetadataIdentifier") == bundle_id and documents.is_dir():
                candidates.append(documents / "Save")
    if not candidates:
        raise SaveError(f"no {bundle_id} app found in the simulator {udid[:8]}")
    return max(candidates, key=lambda path: path.stat().st_mtime)


class DeviceApp:
    """An app on a paired iPhone or Vision Pro, reached with xcrun devicectl."""

    def __init__(self, name, label, udid, bundle_id):
        self.name = name
        self.label = label
        self.udid = udid
        self.bundle_id = bundle_id

    def is_running(self):
        return False  # devicectl cannot tell; the caller is reminded to close the game.

    def device_args(self):
        return ["--device", self.udid, "--timeout", DEVLECTL_TIMEOUT, "--domain-type", "appDataContainer",
                "--domain-identifier", self.bundle_id]

    def remote_mtimes(self):
        """Save times of the files in Documents/Save, from devicectl's listing (empty if it fails)."""
        try:
            listing = run_tool(["xcrun", "devicectl", "device", "info", "files", *self.device_args(),
                                "--subdirectory", "Documents/Save"], f"listing saves on {self.label}")
        except SaveError:
            return {}
        mtimes = {}
        for line in listing.splitlines():
            parts = line.split()
            if not parts or not SAVE_NAME.match(parts[0]):
                continue
            match = DEVLECTL_DATE.search(line)
            if not match:
                continue
            for pattern in ("%m/%d/%y, %I:%M %p", "%m/%d/%y, %H:%M", "%Y-%m-%d, %H:%M"):
                try:
                    text = re.sub(r"\s+", " ", match.group(1))
                    mtimes[parts[0]] = datetime.datetime.strptime(text, pattern)
                    break
                except ValueError:
                    continue
        return mtimes

    def read_all(self):
        """Copies the device's Documents/Save into a temp folder and reads it there."""
        mtimes = self.remote_mtimes()
        with tempfile.TemporaryDirectory() as scratch:
            destination = Path(scratch) / "Save"
            try:
                run_tool(["xcrun", "devicectl", "device", "copy", "from", *self.device_args(),
                          "--source", "Documents/Save", "--destination", str(destination)],
                         f"reading saves from {self.label}")
            except SaveError as error:
                raise SaveError(f"{self.label} is not reachable (is the device near the Mac?): {error}")
            entries = []
            for path in sorted(destination.iterdir()):
                if SAVE_NAME.match(path.name):
                    saved_at = mtimes.get(path.name)
                    modified = saved_at.strftime("%b %d %H:%M") if saved_at else "(on device)"
                    entries.append(Entry(path.name, human_size(path.stat().st_size), modified,
                                         path.read_bytes(), saved_at))
            return entries

    def write(self, name, data):
        with tempfile.TemporaryDirectory() as scratch:
            local = Path(scratch) / name
            local.write_bytes(data)
            run_tool(["xcrun", "devicectl", "device", "copy", "to", *self.device_args(),
                      "--source", str(local), "--destination", f"Documents/Save/{name}"],
                     f"writing {name} to {self.label}")


def build_targets():
    return {
        "mac": MacApp("mac", "Ship of Harkinian on this Mac", MAC_SAVE_DIR),
        "sim": simulator_target("sim", "Ship of Harkinian in the iPhone Air simulator",
                                SIMULATOR_UDID, SIMULATOR_BUNDLE),
        "vsim": simulator_target("vsim", "Ocarina Diorama in the visionOS simulator",
                                 VISION_SIMULATOR_UDID, SIMULATOR_BUNDLE),
        "vision": DeviceApp("vision", "Ship of Harkinian on Vision Pro", VISION_PRO_UDID, OCARINA_BUNDLE),
        "diorama": DeviceApp("diorama", "Ocarina Diorama on Vision Pro", VISION_PRO_UDID, DIORAMA_BUNDLE),
        "iphone": DeviceApp("iphone", "Ship of Harkinian on the iPhone 17 Pro", IPHONE_UDID, OCARINA_BUNDLE),
    }


def target_names():
    return ", ".join(build_targets())


def get_target(name):
    try:
        return build_targets()[name]
    except KeyError:
        raise SaveError(f"unknown target '{name}' (choose from: {target_names()})")


def slots_only(entries, with_settings):
    return [entry for entry in entries if with_settings or SLOT_NAME.match(entry.name)]


def timestamp():
    return datetime.datetime.now().strftime("%Y%m%d-%H%M%S")


def write_backup(name, entries, label, target_name=None):
    """Writes entries to BACKUP_ROOT/name, with a small about.txt."""
    folder = BACKUP_ROOT / name
    if folder.exists():
        raise SaveError(f"backup '{name}' already exists in {BACKUP_ROOT}")
    folder.mkdir(parents=True)
    for entry in entries:
        (folder / entry.name).write_bytes(entry.data)
    lines = [f"from: {label}"]
    if target_name:
        lines.append(f"target: {target_name}")
    lines.append(f"when: {datetime.datetime.now():%Y-%m-%d %H:%M:%S}")
    lines += [f"{entry.name}: {entry.size} · {summarize(entry.name, entry.data)}" for entry in entries]
    (folder / "about.txt").write_text("\n".join(lines) + "\n")
    return folder


def read_about(folder):
    """The key: value lines of a backup's about.txt (from, target, when)."""
    about = folder / "about.txt"
    info = {}
    if not about.is_file():
        return info
    for line in about.read_text().splitlines():
        key, separator, value = line.partition(":")
        if separator and key.strip() in ("from", "target", "when"):
            info[key.strip()] = value.strip()
    return info


def parse_when(text):
    """Parses the 'when' value of about.txt (seconds are optional, older backups lack them)."""
    if not text:
        return None
    for pattern in ("%Y-%m-%d %H:%M:%S", "%Y-%m-%d %H:%M"):
        try:
            return datetime.datetime.strptime(text, pattern)
        except ValueError:
            continue
    return None


def backup_time(folder, about):
    """When a backup was taken: about.txt, else the -YYYYMMDD-HHMMSS in its name, else its mtime."""
    when = parse_when(about.get("when"))
    if when:
        return when
    match = re.search(r"(\d{8})-(\d{6})$", folder.name)
    if match:
        try:
            return datetime.datetime.strptime(match.group(1) + match.group(2), "%Y%m%d%H%M%S")
        except ValueError:
            pass
    return datetime.datetime.fromtimestamp(folder.stat().st_mtime)


def backup_target_name(folder, about, targets):
    """Which target a backup came from: about.txt's target, else its 'from' label, else its name."""
    if about.get("target"):
        return about["target"]
    labels = {target.label: name for name, target in (targets or {}).items()}
    if about.get("from") in labels:
        return labels[about["from"]]
    match = re.match(r"([a-z]+)-\d{8}-\d{6}$", folder.name)
    if match and (targets is None or match.group(1) in targets):
        return match.group(1)
    return None


def read_backup(name):
    """Reads a backup by name (from BACKUP_ROOT) or by folder path."""
    folder = BACKUP_ROOT / name
    if not folder.is_dir():
        folder = Path(name)
    if not folder.is_dir():
        raise SaveError(f"no backup '{name}' in {BACKUP_ROOT} (run: save-transfer.py backups)")
    entries = []
    for path in sorted(folder.iterdir()):
        if SAVE_NAME.match(path.name):
            entries.append(Entry(path.name, human_size(path.stat().st_size), "(backup)", path.read_bytes()))
    if not entries:
        raise SaveError(f"backup '{name}' has no save files")
    return entries


def check_destination_writable(target):
    if target.is_running():
        raise SaveError(f"the game is running in {target.label}. Close it, then run this again.")


def copy_entries(entries, destination, with_settings):
    """Copies entries into destination, backing up what is there first. Returns the backup name."""
    check_destination_writable(destination)
    to_write = slots_only(entries, with_settings)
    if not to_write:
        raise SaveError("there are no save slots to copy")
    existing = destination.read_all()
    backup_name = None
    if existing:
        backup_name = f"auto/{destination.name}-{timestamp()}"
        write_backup(backup_name, existing, destination.label, destination.name)
    for entry in to_write:
        destination.write(entry.name, entry.data)
    return backup_name


def command_list(args):
    targets = build_targets()
    if getattr(args, "json", False):
        rows = []
        for name, target in targets.items():
            try:
                entries = target.read_all()
            except SaveError:
                continue
            for entry in entries:
                info = describe_save(entry.name, entry.data)
                if info is not None:
                    rows.append({"target": name, "timestamp": iso_time(entry.saved_at), "save": info})
        print(json.dumps(rows, indent=2))
        return
    print(f"{'target':<8} {'slot':<11} {'size':<8} {'modified':<16} save")
    for name, target in targets.items():
        try:
            entries = target.read_all()
        except SaveError as error:
            print(f"{name:<8} (not reachable: {error})")
            continue
        if not entries:
            print(f"{name:<8} {'-':<11} {'-':<8} {'-':<16} no saves yet")
            continue
        for entry in entries:
            print(f"{name:<8} {entry.name:<11} {entry.size:<8} {entry.modified:<16} {summarize(entry.name, entry.data)}")


def iso_time(when):
    """A datetime as 'YYYY-MM-DDTHH:MM:SS', or None."""
    return when.strftime("%Y-%m-%dT%H:%M:%S") if when else None


def newest_slot(entries):
    """The save slot saved most recently (slots without a known time sort last)."""
    slots = [entry for entry in entries if SLOT_NAME.match(entry.name)]
    if not slots:
        raise SaveError("there are no save slots")
    return max(slots, key=lambda entry: entry.saved_at or datetime.datetime.min)


def collect_history(targets):
    """Every save on every target and every backup under BACKUP_ROOT, newest first.

    Each row: timestamp (ISO or None), kind ("save" or "backup"), target name or
    None, backup folder name (None for live saves) and the save's describe_save dict.
    """
    rows = []
    for name, target in targets.items():
        try:
            entries = target.read_all()
        except SaveError:
            continue
        for entry in entries:
            info = describe_save(entry.name, entry.data)
            if info is None:
                continue
            rows.append({"timestamp": iso_time(entry.saved_at), "kind": "save", "target": name,
                         "backup": None, "save": info})
    if BACKUP_ROOT.is_dir():
        folders = sorted(path for path in BACKUP_ROOT.rglob("*")
                         if path.is_dir() and any(path.glob("*.sav")))
        for folder in folders:
            about = read_about(folder)
            when = iso_time(backup_time(folder, about))
            target_name = backup_target_name(folder, about, targets)
            relative = folder.relative_to(BACKUP_ROOT).as_posix()
            for path in sorted(folder.glob("*.sav")):
                info = describe_save(path.name, path.read_bytes())
                if info is None:
                    continue
                rows.append({"timestamp": when, "kind": "backup", "target": target_name,
                             "backup": relative, "save": info})
    rows.sort(key=lambda row: row["timestamp"] or "", reverse=True)
    return rows


def history_to_json(rows):
    """The rows as JSON-ready dicts (the field names the guide panel also uses)."""
    return rows


def format_history_row(row):
    save = row["save"]
    when = (row["timestamp"] or "unknown").replace("T", " ")[:16]
    source = row["backup"] or row["target"] or "?"
    target = row["target"] or "?"
    return (f"{when:<16} {row['kind']:<6} {target:<8} {source:<32} {save['slot']:<11}"
            f" {save['hearts']} hearts · {save['sceneName']} · {save['percentFinished']}%"
            f" · {save['buildVersion']}")


def command_history(args):
    rows = collect_history(build_targets())
    if getattr(args, "json", False):
        print(json.dumps(history_to_json(rows), indent=2))
        return
    if not rows:
        print("no saves or backups found")
        return
    print(f"{'when':<16} {'kind':<6} {'target':<8} {'source':<32} {'slot':<11} save")
    for row in rows:
        print(format_history_row(row))


def get_target_from(targets, name):
    try:
        return targets[name]
    except KeyError:
        raise SaveError(f"unknown target '{name}' (choose from: {', '.join(targets)})")


def command_latest(args):
    targets = build_targets()
    target = get_target_from(targets, args.target)
    newest = newest_slot(target.read_all())
    info = describe_save(newest.name, newest.data)
    if getattr(args, "json", False):
        print(json.dumps({"target": target.name, "timestamp": iso_time(newest.saved_at), "save": info}, indent=2))
        return
    print(f"{target.label} — newest save ({newest.modified}):")
    print(f"  {newest.name:<11} {summarize(newest.name, newest.data)}")


def command_sync_with_targets(args, targets):
    source = get_target_from(targets, args.source)
    destination = get_target_from(targets, args.destination)
    if source.name == destination.name:
        raise SaveError("source and destination are the same")
    newest = newest_slot(source.read_all())
    backup_name = copy_entries([newest], destination, getattr(args, "with_settings", False))
    print(f"synced {newest.name} from {source.label} to {destination.label}: {summarize(newest.name, newest.data)}")
    if backup_name:
        print(f"destination's previous saves are in {BACKUP_ROOT / backup_name}")


def command_sync(args, targets=None):
    command_sync_with_targets(args, targets or build_targets())


def command_copy(args):
    source = get_target(args.source)
    destination = get_target(args.destination)
    if source.name == destination.name:
        raise SaveError("source and destination are the same")
    entries = source.read_all()
    backup_name = copy_entries(entries, destination, args.with_settings)
    names = ", ".join(entry.name for entry in slots_only(entries, args.with_settings))
    print(f"copied {names} from {source.label} to {destination.label}")
    if backup_name:
        print(f"destination's previous saves are in {BACKUP_ROOT / backup_name}")


def command_backup(args):
    target = get_target(args.target)
    entries = target.read_all()
    if not entries:
        raise SaveError(f"{target.label} has no saves yet")
    name = args.name or f"{target.name}-{timestamp()}"
    folder = write_backup(name, entries, target.label, target.name)
    print(f"backed up {len(entries)} files from {target.label} to {folder}")
    for entry in entries:
        print(f"  {entry.name:<11} {entry.size:<8} {summarize(entry.name, entry.data)}")


def command_backups(args):
    if not BACKUP_ROOT.is_dir():
        print(f"no backups yet in {BACKUP_ROOT}")
        return
    folders = sorted(path for path in BACKUP_ROOT.rglob("*") if path.is_dir() and any(path.glob("*.sav")))
    if not folders:
        print(f"no backups yet in {BACKUP_ROOT}")
        return
    for folder in folders:
        relative = folder.relative_to(BACKUP_ROOT)
        about = read_about(folder)
        when = backup_time(folder, about).strftime("%Y-%m-%d %H:%M")
        saves = ", ".join(sorted(path.name for path in folder.glob("*.sav")))
        print(f"{str(relative):<32} {when:<22} {saves}")


def command_restore(args):
    destination = get_target(args.target)
    entries = read_backup(args.backup)
    backup_name = copy_entries(entries, destination, args.with_settings)
    names = ", ".join(entry.name for entry in slots_only(entries, args.with_settings))
    print(f"restored {names} from backup '{args.backup}' to {destination.label}")
    if backup_name:
        print(f"destination's previous saves are in {BACKUP_ROOT / backup_name}")


def main():
    parser = argparse.ArgumentParser(
        description="Move Ocarina of Time saves between the Mac, simulator, Vision Pro and iPhone.",
        epilog=f"targets: {target_names()}")
    commands = parser.add_subparsers(dest="command", required=True)

    listing = commands.add_parser("list", help="show every app's save slots")
    listing.add_argument("--json", action="store_true", help="print the save fields as JSON")
    listing.set_defaults(run=command_list)

    copy = commands.add_parser("copy", help="copy save slots from one app to another")
    copy.add_argument("source")
    copy.add_argument("destination")
    copy.add_argument("--with-settings", action="store_true", help="also copy global.sav (settings)")
    copy.set_defaults(run=command_copy)

    latest = commands.add_parser("latest", help="show an app's newest save slot")
    latest.add_argument("target")
    latest.add_argument("--json", action="store_true", help="print the save fields as JSON")
    latest.set_defaults(run=command_latest)

    sync = commands.add_parser("sync", help="copy an app's newest save slot to another app")
    sync.add_argument("source")
    sync.add_argument("destination")
    sync.add_argument("--with-settings", action="store_true", help="also copy global.sav (settings)")
    sync.set_defaults(run=command_sync)

    history = commands.add_parser("history", help="every save and backup, newest first")
    history.add_argument("--json", action="store_true", help="print the rows as JSON")
    history.set_defaults(run=command_history)

    backup = commands.add_parser("backup", help="save an app's saves into a named backup")
    backup.add_argument("target")
    backup.add_argument("name", nargs="?", help="backup name (default: <target>-<date-time>)")
    backup.set_defaults(run=command_backup)

    commands.add_parser("backups", help="list backups").set_defaults(run=command_backups)

    restore = commands.add_parser("restore", help="copy a backup into an app")
    restore.add_argument("backup", help="backup name or folder")
    restore.add_argument("target")
    restore.add_argument("--with-settings", action="store_true", help="also restore global.sav (settings)")
    restore.set_defaults(run=command_restore)

    args = parser.parse_args()
    try:
        args.run(args)
    except SaveError as error:
        print(f"error: {error}", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
