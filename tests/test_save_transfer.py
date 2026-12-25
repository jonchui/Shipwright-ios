"""Tests for scripts/save-transfer.py: save summary, progress %, history, latest and sync.

Run: python3 -m unittest tests/test_save_transfer.py -v
"""

import datetime
import importlib.util
import io
import json
import os
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path

SCRIPT = Path(__file__).resolve().parent.parent / "scripts" / "save-transfer.py"
spec = importlib.util.spec_from_file_location("save_transfer", SCRIPT)
save_transfer = importlib.util.module_from_spec(spec)
spec.loader.exec_module(save_transfer)


def make_save(
    scene=81,
    day_time=0x8000,
    total_days=1,
    health_capacity=48,
    rupees=0,
    deaths=0,
    link_age=0,
    quest_items=0,
    gs_tokens=0,
    items=None,
    game_complete=False,
    build="Dewey Charlie (9.3.2)",
):
    """A minimal save file in the shape the game writes."""
    if items is None:
        items = [0xFF] * 24
    return json.dumps(
        {
            "fileType": 0,
            "version": 1,
            "sections": {
                "base": {
                    "version": 1,
                    "data": {
                        "savedSceneNum": scene,
                        "dayTime": day_time,
                        "totalDays": total_days,
                        "healthCapacity": health_capacity,
                        "rupees": rupees,
                        "deaths": deaths,
                        "linkAge": link_age,
                        "inventory": {"questItems": quest_items, "gsTokens": gs_tokens, "items": items},
                    },
                },
                "sohStats": {
                    "version": 1,
                    "data": {"buildVersion": build, "gameComplete": game_complete},
                },
            },
        }
    ).encode()


def quest_bits(*bits):
    value = 0
    for bit in bits:
        value |= 1 << bit
    return value


class SceneNameTest(unittest.TestCase):
    def test_known_scenes_use_engine_numbering(self):
        # Numbers are the scene numbers (play->sceneNum, what GuideState.c reads, and
        # SaveContext.savedSceneNum); names are the engine's own sceneNames table.
        self.assertEqual(save_transfer.scene_name(0), "Inside the Deku Tree")
        self.assertEqual(save_transfer.scene_name(1), "Dodongo's Cavern")
        self.assertEqual(save_transfer.scene_name(0x34), "Link's House")
        self.assertEqual(save_transfer.scene_name(0x51), "Hyrule Field")
        self.assertEqual(save_transfer.scene_name(0x55), "Kokiri Forest")
        self.assertEqual(save_transfer.scene_name(0x64), "Ganon's Castle Exterior")
        self.assertEqual(save_transfer.scene_name(109), "Treasure Chest Room")

    def test_unknown_scene_is_unknown(self):
        self.assertEqual(save_transfer.scene_name(500), "Unknown")
        self.assertEqual(save_transfer.scene_name(-1), "Unknown")


class GameClockTest(unittest.TestCase):
    def test_noon_is_0x8000(self):
        # totalDays counts nights elapsed; the displayed day is totalDays + 1.
        self.assertEqual(save_transfer.game_clock(0x8000, 13), "Day 14, 12:00")

    def test_midnight_is_zero(self):
        self.assertEqual(save_transfer.game_clock(0, 0), "Day 1, 00:00")

    def test_evening(self):
        # 56054 ticks * 1440 / 65536 = 1231 minutes = 20:31
        self.assertEqual(save_transfer.game_clock(56054, 13), "Day 14, 20:31")

    def test_end_of_day_clamps_to_2359(self):
        self.assertEqual(save_transfer.game_clock(0xFFFF, 2), "Day 3, 23:59")


class ProgressTest(unittest.TestCase):
    def test_fresh_save_is_three_hearts_worth(self):
        # 3/20 hearts is 270 of 10800 points: (270 + 54) // 108 = 3
        info = save_transfer.describe_save("file1.sav", make_save())
        self.assertEqual(info["percentFinished"], 3)
        self.assertEqual(info["progress"]["hearts"], {"earned": 3, "total": 20})
        self.assertEqual(info["progress"]["stonesAndMedallions"], {"earned": 0, "total": 9})
        self.assertEqual(info["progress"]["songs"], {"earned": 0, "total": 12})
        self.assertEqual(info["progress"]["goldSkulltulas"], {"earned": 0, "total": 100})
        self.assertEqual(info["progress"]["inventory"], {"earned": 0, "total": 24})
        self.assertEqual(info["progress"]["gameComplete"], {"earned": 0, "total": 1})

    def test_full_save_is_100(self):
        all_quest = quest_bits(*range(0x00, 0x15))  # medallions, songs, stones
        data = make_save(
            health_capacity=20 * 16,
            quest_items=all_quest,
            gs_tokens=100,
            items=[0x00] * 24,
            game_complete=True,
        )
        self.assertEqual(save_transfer.describe_save("file1.sav", data)["percentFinished"], 100)

    def test_half_of_four_categories_is_33(self):
        data = make_save(
            health_capacity=10 * 16,
            quest_items=quest_bits(0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B),  # 6 songs
            gs_tokens=50,
            items=[0x01] * 12 + [0xFF] * 12,
        )
        info = save_transfer.describe_save("file1.sav", data)
        self.assertEqual(info["percentFinished"], 33)

    def test_collectibles_are_capped(self):
        data = make_save(
            health_capacity=30 * 16,
            gs_tokens=150,
            items=[0x00] * 24,
            game_complete=True,
        )
        progress = save_transfer.describe_save("file1.sav", data)["progress"]
        self.assertEqual(progress["hearts"], {"earned": 20, "total": 20})
        self.assertEqual(progress["goldSkulltulas"], {"earned": 100, "total": 100})

    def test_medallions_and_stones_share_one_category(self):
        # 6 medallions (bits 0-5) + 3 stones (bits 0x12-0x14) = 9 of 9.
        data = make_save(quest_items=quest_bits(0, 1, 2, 3, 4, 5, 0x12, 0x13))
        progress = save_transfer.describe_save("file1.sav", data)["progress"]
        self.assertEqual(progress["stonesAndMedallions"], {"earned": 8, "total": 9})

    def test_unrelated_quest_bits_are_ignored(self):
        # Bit 0x15 (Stone of Agony), 0x16 (Gerudo Card), 0x17 (Skull Token),
        # 0x18 (Heart Piece) do not count as stones, songs or medallions.
        data = make_save(quest_items=quest_bits(0x15, 0x16, 0x17, 0x18))
        info = save_transfer.describe_save("file1.sav", data)
        self.assertEqual(info["progress"]["stonesAndMedallions"]["earned"], 0)
        self.assertEqual(info["progress"]["songs"]["earned"], 0)


class DescribeSaveTest(unittest.TestCase):
    def test_fields(self):
        data = make_save(
            scene=0x51,
            day_time=0x8000,
            total_days=13,
            health_capacity=4 * 16,
            rupees=99,
            deaths=2,
            link_age=1,
            quest_items=quest_bits(0x06, 0x0C, 0x0D, 0x12),  # Minuet, Lullaby, Epona, Kokiri Emerald
            gs_tokens=4,
            items=[0x00, 0x01, 0xFF, 0x06, 0x07] + [0xFF] * 19,
            build="Dewey Charlie (9.3.2)",
        )
        info = save_transfer.describe_save("file1.sav", data)
        self.assertEqual(info["slot"], "file1.sav")
        self.assertEqual(info["hearts"], 4)
        self.assertEqual(info["rupees"], 99)
        self.assertEqual(info["age"], "adult")
        self.assertEqual(info["deaths"], 2)
        self.assertEqual(info["buildVersion"], "Dewey Charlie (9.3.2)")
        self.assertEqual(info["scene"], 0x51)
        self.assertEqual(info["sceneName"], "Hyrule Field")
        self.assertEqual(info["day"], 14)
        self.assertEqual(info["time"], "12:00")
        self.assertEqual(info["progress"]["songs"], {"earned": 3, "total": 12})
        self.assertEqual(info["progress"]["inventory"], {"earned": 4, "total": 24})
        self.assertEqual(info["progress"]["stonesAndMedallions"], {"earned": 1, "total": 9})
        self.assertEqual(info["percentFinished"], 13)

    def test_settings_and_unreadable_return_none(self):
        self.assertIsNone(save_transfer.describe_save("global.sav", b"{}"))
        self.assertIsNone(save_transfer.describe_save("file1.sav", b"not json"))

    def test_summary_line_names_location_and_percent(self):
        data = make_save(scene=0x51, health_capacity=4 * 16)
        line = save_transfer.summarize("file1.sav", data)
        self.assertIn("4 hearts", line)
        self.assertIn("Hyrule Field", line)
        self.assertIn("Day 2, 12:00", line)
        self.assertIn("%", line)
        self.assertIn("Dewey Charlie (9.3.2)", line)


class MacGameProcessTest(unittest.TestCase):
    def test_mac_app_process_counts(self):
        self.assertTrue(save_transfer.is_mac_game_process(
            "/Users/jonchui/Applications/Ship of Harkinian.app/Contents/MacOS/soh"))

    def test_simulator_game_process_does_not_count(self):
        # QA 2026-12-24: pgrep -x soh also matched the visionOS simulator's game,
        # so restores to mac were refused while only the simulator game ran.
        self.assertFalse(save_transfer.is_mac_game_process(
            "/Users/jonchui/Library/Developer/CoreSimulator/Devices/401A4041-6375-4451-BBA2-17050AF59571"
            "/data/Containers/Bundle/Application/EEA9293E/soh.app/soh"))
        self.assertFalse(save_transfer.is_mac_game_process(
            "/private/var/run/com.apple.security.cryptexd/mnt/com.apple.XROS.SimulatorRuntime"
            "/Library/Developer/CoreSimulator/Profiles/Runtimes/xrOS 27.2.simruntime/soh"))


class MissingAppTest(unittest.TestCase):
    def test_missing_simulator_app_reads_as_unavailable(self):
        target = save_transfer.simulator_target("ghost", "Ghost app", "00000000-0000-0000-0000-000000000000",
                                                "com.example.ghost")
        self.assertIsInstance(target, save_transfer.MissingApp)
        with self.assertRaises(save_transfer.SaveError):
            target.read_all()
        self.assertFalse(target.is_running())

    def test_history_skips_unavailable_targets(self):
        targets = {"ghost": save_transfer.MissingApp("ghost", "Ghost app", "not installed")}
        original_backup_root = save_transfer.BACKUP_ROOT
        with tempfile.TemporaryDirectory() as scratch:
            save_transfer.BACKUP_ROOT = Path(scratch)
            try:
                self.assertEqual(save_transfer.collect_history(targets), [])
            finally:
                save_transfer.BACKUP_ROOT = original_backup_root


class FakeTarget(save_transfer.LocalFolder):
    """A Save folder in a temp directory; can pretend the game is running."""

    def __init__(self, name, save_dir, running=False):
        super().__init__(name, f"{name} app", save_dir)
        self.running = running

    def is_running(self):
        return self.running


class WorkspaceTest(unittest.TestCase):
    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory()
        root = Path(self.scratch.name)
        self.backups = root / "OcarinaSaves"
        self.backups.mkdir()
        self.original_backup_root = save_transfer.BACKUP_ROOT
        save_transfer.BACKUP_ROOT = self.backups
        self.mac_dir = root / "mac" / "Save"
        self.iphone_dir = root / "iphone" / "Save"
        self.mac_dir.mkdir(parents=True)
        self.iphone_dir.mkdir(parents=True)
        self.targets = {
            "mac": FakeTarget("mac", self.mac_dir),
            "iphone": FakeTarget("iphone", self.iphone_dir),
        }

    def tearDown(self):
        save_transfer.BACKUP_ROOT = self.original_backup_root
        self.scratch.cleanup()

    def write_save(self, folder, name, data, when):
        path = folder / name
        path.write_bytes(data)
        stamp = when.timestamp()
        os.utime(path, (stamp, stamp))
        return path

    def test_latest_picks_newest_by_save_time(self):
        old = datetime.datetime(2026, 12, 22, 10, 0)
        new = datetime.datetime(2026, 12, 23, 18, 30)
        self.write_save(self.mac_dir, "file1.sav", make_save(scene=0x51, rupees=1), old)
        self.write_save(self.mac_dir, "file2.sav", make_save(scene=0x55, rupees=2), new)
        newest = save_transfer.newest_slot(self.targets["mac"].read_all())
        self.assertEqual(newest.name, "file2.sav")
        self.assertEqual(save_transfer.describe_save(newest.name, newest.data)["sceneName"], "Kokiri Forest")

    def test_sync_copies_newest_slot_and_backs_up_destination(self):
        old = datetime.datetime(2026, 12, 22, 10, 0)
        new = datetime.datetime(2026, 12, 23, 18, 30)
        self.write_save(self.iphone_dir, "file1.sav", make_save(scene=0x51, rupees=11), old)
        newest_data = make_save(scene=0x51, rupees=99)
        self.write_save(self.iphone_dir, "file3.sav", newest_data, new)
        self.write_save(self.mac_dir, "file1.sav", make_save(scene=0, rupees=1), old)

        args = type("Args", (), {"source": "iphone", "destination": "mac", "with_settings": False})()
        with redirect_stdout(io.StringIO()) as out:
            save_transfer.command_sync(args, targets=self.targets)

        self.assertEqual((self.mac_dir / "file3.sav").read_bytes(), newest_data)
        self.assertIn("file3.sav", out.getvalue())
        auto_backups = list((self.backups / "auto").glob("mac-*"))
        self.assertEqual(len(auto_backups), 1)
        self.assertEqual((auto_backups[0] / "file1.sav").read_bytes(), make_save(scene=0, rupees=1))
        about = (auto_backups[0] / "about.txt").read_text()
        self.assertIn("target: mac", about)

    def test_sync_refuses_while_destination_game_runs(self):
        self.write_save(self.iphone_dir, "file1.sav", make_save(), datetime.datetime(2026, 12, 23, 18, 0))
        self.write_save(self.mac_dir, "file1.sav", make_save(), datetime.datetime(2026, 12, 22, 18, 0))
        self.targets["mac"].running = True
        args = type("Args", (), {"source": "iphone", "destination": "mac", "with_settings": False})()
        with self.assertRaises(save_transfer.SaveError):
            save_transfer.command_sync(args, targets=self.targets)
        self.assertFalse(list((self.backups / "auto").glob("*")) if (self.backups / "auto").exists() else [])

    def test_sync_same_target_is_an_error(self):
        args = type("Args", (), {"source": "mac", "destination": "mac", "with_settings": False})()
        with self.assertRaises(save_transfer.SaveError):
            save_transfer.command_sync(args, targets=self.targets)

    def test_history_merges_targets_and_backups_newest_first(self):
        self.write_save(self.mac_dir, "file1.sav", make_save(scene=0x51, rupees=5), datetime.datetime(2026, 12, 23, 9, 0))
        self.write_save(self.iphone_dir, "file1.sav", make_save(scene=0x55, rupees=6), datetime.datetime(2026, 12, 23, 12, 0))

        auto = self.backups / "auto" / "mac-20261222-200000"
        auto.mkdir(parents=True)
        (auto / "file1.sav").write_bytes(make_save(scene=0, rupees=7))
        (auto / "about.txt").write_text(
            "from: Ship of Harkinian on this Mac\ntarget: mac\nwhen: 2026-12-22 20:00:00\n"
        )
        named = self.backups / "before-ganon"
        named.mkdir()
        (named / "file2.sav").write_bytes(make_save(scene=0x0A, rupees=8))
        (named / "about.txt").write_text(
            "from: Ocarina Diorama on Vision Pro\ntarget: diorama\nwhen: 2026-12-21 15:30:00\n"
        )

        rows = save_transfer.collect_history(self.targets)
        stamps = [row["timestamp"] for row in rows]
        self.assertEqual(stamps, sorted(stamps, reverse=True))
        self.assertEqual(len(rows), 4)

        newest = rows[0]
        self.assertEqual(newest["kind"], "save")
        self.assertEqual(newest["target"], "iphone")
        self.assertEqual(newest["save"]["sceneName"], "Kokiri Forest")
        self.assertEqual(newest["save"]["hearts"], 3)
        self.assertIn("percentFinished", newest["save"])
        self.assertEqual(newest["save"]["buildVersion"], "Dewey Charlie (9.3.2)")

        backup_rows = [row for row in rows if row["kind"] == "backup"]
        self.assertEqual({row["backup"] for row in backup_rows}, {"auto/mac-20261222-200000", "before-ganon"})
        by_backup = {row["backup"]: row for row in backup_rows}
        self.assertEqual(by_backup["auto/mac-20261222-200000"]["target"], "mac")
        self.assertEqual(by_backup["auto/mac-20261222-200000"]["timestamp"], "2026-12-22T20:00:00")
        self.assertEqual(by_backup["before-ganon"]["target"], "diorama")
        self.assertEqual(by_backup["before-ganon"]["save"]["sceneName"], "Ganon's Tower")

    def test_history_skips_settings_file(self):
        self.write_save(self.mac_dir, "global.sav", b"{}", datetime.datetime(2026, 12, 23, 9, 0))
        rows = save_transfer.collect_history(self.targets)
        self.assertEqual(rows, [])

    def test_history_json_has_canonical_field_names(self):
        self.write_save(self.mac_dir, "file1.sav", make_save(scene=0x51), datetime.datetime(2026, 12, 23, 9, 0))
        rows = save_transfer.collect_history(self.targets)
        text = json.dumps(save_transfer.history_to_json(rows))
        payload = json.loads(text)
        self.assertEqual(
            sorted(payload[0].keys()),
            ["backup", "kind", "save", "target", "timestamp"],
        )
        self.assertEqual(
            sorted(payload[0]["save"].keys()),
            sorted(
                [
                    "slot", "hearts", "rupees", "age", "deaths", "buildVersion",
                    "scene", "sceneName", "day", "time", "percentFinished", "progress",
                ]
            ),
        )


if __name__ == "__main__":
    unittest.main()
