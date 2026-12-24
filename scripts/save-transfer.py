#!/usr/bin/env python3
"""Move Ocarina of Time saves between the Mac, the simulator, the Vision Pro and the iPhone.

Every app keeps the same files in its Documents/Save folder: file1.sav, file2.sav,
file3.sav (one per save slot) and global.sav (settings). This tool reads and writes that
folder for each app, so a save made in one opens in another.

    scripts/save-transfer.py list
    scripts/save-transfer.py copy diorama mac
    scripts/save-transfer.py backup vision
    scripts/save-transfer.py backups
    scripts/save-transfer.py restore vision-20261223-183000 sim

Close the game in the destination app first: a running game can write its old save over
the new one when it saves or quits. The tool backs up the destination before it writes.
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
SIMULATOR_BUNDLE = "com.harbourmasters.soh"
VISION_PRO_UDID = "00008112-001A644021C1A01E"
IPHONE_UDID = "00008150-00061CE914D0C01C"
OCARINA_BUNDLE = "io.wonderandwander.ocarina"
DIORAMA_BUNDLE = "io.wonderandwander.ocarina.diorama"

SLOT_NAME = re.compile(r"^file\d+\.sav$")
SAVE_NAME = re.compile(r"^(?:file\d+|global)\.sav$")
SETTINGS_NAME = "global.sav"
DEVLECTL_TIMEOUT = "90"


class SaveError(Exception):
    """A problem the user can act on (device offline, game running, no saves)."""


@dataclass
class Entry:
    """One save file in a target's Save folder."""
    name: str
    size: str
    modified: str
    data: bytes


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


def summarize(name, data):
    """One line describing a save slot: hearts, rupees, age, deaths and game version."""
    if name == SETTINGS_NAME:
        return "settings"
    try:
        base = json.loads(data)["sections"]["base"]["data"]
    except (ValueError, KeyError, TypeError):
        return "unreadable"
    hearts = base.get("healthCapacity", 0) // 16
    age = "adult" if base.get("linkAge", 0) == 1 else "child"
    try:
        build = json.loads(data)["sections"]["sohStats"]["data"]["buildVersion"]
    except (KeyError, TypeError):
        build = "?"
    return f"{hearts} hearts · {base.get('rupees', 0)} rupees · {age} · {base.get('deaths', 0)} deaths · {build}"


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
                modified = datetime.datetime.fromtimestamp(path.stat().st_mtime).strftime("%b %d %H:%M")
                entries.append(Entry(path.name, human_size(path.stat().st_size), modified, path.read_bytes()))
        return entries

    def write(self, name, data):
        self.save_dir.mkdir(parents=True, exist_ok=True)
        (self.save_dir / name).write_bytes(data)


class MacApp(LocalFolder):
    """Ship of Harkinian.app on this Mac: its saves live under Application Support."""

    def is_running(self):
        result = subprocess.run(["pgrep", "-x", "soh"], capture_output=True, text=True)
        return result.returncode == 0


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

    def read_all(self):
        """Copies the device's Documents/Save into a temp folder and reads it there."""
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
                    entries.append(Entry(path.name, human_size(path.stat().st_size), "(on device)", path.read_bytes()))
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
        "sim": SimulatorApp("sim", "Ship of Harkinian in the iPhone Air simulator",
                            SIMULATOR_UDID, SIMULATOR_BUNDLE),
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


def write_backup(name, entries, label):
    """Writes entries to BACKUP_ROOT/name, with a small about.txt."""
    folder = BACKUP_ROOT / name
    if folder.exists():
        raise SaveError(f"backup '{name}' already exists in {BACKUP_ROOT}")
    folder.mkdir(parents=True)
    for entry in entries:
        (folder / entry.name).write_bytes(entry.data)
    lines = [f"from: {label}", f"when: {datetime.datetime.now():%Y-%m-%d %H:%M}"]
    lines += [f"{entry.name}: {entry.size} · {summarize(entry.name, entry.data)}" for entry in entries]
    (folder / "about.txt").write_text("\n".join(lines) + "\n")
    return folder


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
        write_backup(backup_name, existing, destination.label)
    for entry in to_write:
        destination.write(entry.name, entry.data)
    return backup_name


def command_list(args):
    targets = build_targets()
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
    folder = write_backup(name, entries, target.label)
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
        about = folder / "about.txt"
        when = about.read_text().splitlines()[1] if about.is_file() else ""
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

    commands.add_parser("list", help="show every app's save slots").set_defaults(run=command_list)

    copy = commands.add_parser("copy", help="copy save slots from one app to another")
    copy.add_argument("source")
    copy.add_argument("destination")
    copy.add_argument("--with-settings", action="store_true", help="also copy global.sav (settings)")
    copy.set_defaults(run=command_copy)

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
