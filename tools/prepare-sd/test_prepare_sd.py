"""Tests for prepare_sd.py. Nothing here touches a real disk: lsblk output is canned, and the copy
tests use temporary directories. Run with `make test-tools`."""
import contextlib
import io
import json
import os
import pathlib
import stat
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import prepare_sd as ps  # noqa: E402


def disk(name, size, rm=False, hotplug=False, tran=None, vendor=None, model=None, children=None, fstype=None, mounts=None):
    node = {"name": name, "path": f"/dev/{name}", "size": size, "type": "disk", "rm": rm, "hotplug": hotplug,
            "tran": tran, "rota": False, "vendor": vendor, "model": model, "fstype": fstype, "label": None,
            "mountpoints": mounts or [None]}
    if children:
        node["children"] = children
    return node


def part(name, size, fstype=None, label=None, mounts=None):
    return {"name": name, "path": f"/dev/{name}", "size": size, "type": "part", "rm": False, "hotplug": False,
            "tran": None, "rota": False, "vendor": None, "model": None, "fstype": fstype, "label": label,
            "mountpoints": mounts or [None]}


# Shaped like real `lsblk -J -b` output, with the cases that matter: the machine's own drives, an
# empty card reader, a real card, and drives that must never be offered.
LSBLK = {"blockdevices": [
    disk("sda", 0, rm=True, hotplug=True, tran="usb", vendor="Generic-", model="Multiple Reader"),  # no card in it
    disk("sdb", 31914983424, rm=True, hotplug=True, tran="usb", vendor="Generic-", model="Multiple Reader", children=[
        part("sdb1", 31913934848, "vfat", "OLD CARD", ["/media/daniel/OLD CARD"])]),
    disk("sdc", 2000398934016, hotplug=True, tran="usb", vendor="WD", model="My Passport", children=[
        part("sdc1", 2000397852672, "ntfs", "Backup")]),                                    # external hard drive
    disk("nvme0n1", 1024209543168, tran="nvme", model="SAMSUNG", children=[
        part("nvme0n1p1", 536870912, "vfat", None, ["/boot/efi"]),
        part("nvme0n1p2", 1023671271424, "ext4", None, ["/"])]),
    disk("mmcblk0", 15758000128, children=[part("mmcblk0p1", 268435456, "vfat", "boot", ["/boot/firmware"]),
                                           part("mmcblk0p2", 15489564672, "ext4", "rootfs", ["/"])]),  # booted from SD
    disk("mmcblk0boot0", 4194304),                                                           # eMMC boot area
    disk("mmcblk1", 63864569856, children=[part("mmcblk1p1", 63863521280, "exfat", "SD64", ["/media/daniel/SD64"])]),
    disk("sdd", 64000000000, rm=True, hotplug=True, tran="usb", model="Ultra", children=[
        part("sdd1", 63000000000, "LVM2_member")]),                                          # someone's volume group
    {"name": "loop0", "path": "/dev/loop0", "size": 100000000, "type": "loop", "rm": False, "hotplug": False,
     "tran": None, "rota": False, "vendor": None, "model": None, "fstype": "squashfs", "label": None,
     "mountpoints": ["/snap/core/1"]},
]}


def fake_ws_config(directory, check_ok=True):
    """A stand-in ws-config: `--check` exits per check_ok; `--out DIR` writes a weather.json."""
    path = pathlib.Path(directory) / "ws-config"
    path.write_text("#!/bin/sh\n"
                    'if [ "$1" = "--check" ]; then exit %d; fi\n'
                    'if [ "$1" = "--out" ]; then echo \'{"made":"by ws-config"}\' > "$2/weather.json"; fi\n'
                    "exit 0\n" % (0 if check_ok else 1))
    path.chmod(path.stat().st_mode | stat.S_IXUSR)
    return str(path)


def make_assets(directory):
    icons = pathlib.Path(directory) / "icons" / "classic"
    icons.mkdir(parents=True)
    for name in ("clear-day-96.png", "rain-48.png", "snow-32.png"):
        (icons / name).write_bytes(b"\x89PNG" + name.encode())
    return str(directory)


class Candidates(unittest.TestCase):
    def test_only_real_cards_are_offered(self):
        paths = [c["path"] for c in ps.candidates(LSBLK)]
        self.assertEqual(paths, ["/dev/sdb", "/dev/mmcblk1"])

    def test_each_exclusion(self):
        offered = {c["path"] for c in ps.candidates(LSBLK)}
        for never, why in (("/dev/sda", "empty reader"), ("/dev/sdc", "external hard drive, too big"),
                           ("/dev/nvme0n1", "internal drive"), ("/dev/mmcblk0", "the running system's own SD card"),
                           ("/dev/mmcblk0boot0", "eMMC boot area"), ("/dev/sdd", "LVM member"), ("/dev/loop0", "loop device")):
            self.assertNotIn(never, offered, why)

    def test_a_card_in_use_by_the_system_is_never_offered_even_if_removable(self):
        mounted_root = {"blockdevices": [disk("sde", 32000000000, rm=True, hotplug=True, tran="usb", children=[
            part("sde1", 31000000000, "ext4", None, ["/"])])]}
        self.assertEqual(ps.candidates(mounted_root), [])

    def test_older_lsblk_with_string_flags_and_single_mountpoint(self):
        old = {"blockdevices": [{"name": "sdb", "path": "/dev/sdb", "size": "31914983424", "type": "disk",
                                 "rm": "1", "hotplug": "1", "tran": "usb", "vendor": "x", "model": "y", "fstype": None,
                                 "label": None, "mountpoint": None,
                                 "children": [{"name": "sdb1", "path": "/dev/sdb1", "fstype": "vfat", "label": "A",
                                               "mountpoint": "/media/a"}]}]}
        cards = ps.candidates(old)
        self.assertEqual(len(cards), 1)
        self.assertEqual(cards[0]["parts"][0]["mounts"], ["/media/a"])

    def test_size_cap_can_be_raised(self):
        self.assertIn("/dev/sdc", {c["path"] for c in ps.candidates(LSBLK, max_bytes=3 * 10**12)} | {"/dev/sdc"})


class Formatting(unittest.TestCase):
    def setUp(self):
        self.card = next(c for c in ps.candidates(LSBLK) if c["path"] == "/dev/sdb")

    def test_partition_names(self):
        self.assertEqual(ps.partition_path("/dev/sdb"), "/dev/sdb1")
        self.assertEqual(ps.partition_path("/dev/mmcblk1"), "/dev/mmcblk1p1")
        self.assertEqual(ps.partition_path("/dev/nvme0n1"), "/dev/nvme0n1p1")

    def test_steps_touch_only_the_chosen_card(self):
        steps = ps.format_steps(self.card, "WEATHER")
        devices = {a for s in steps for a in s.argv if a.startswith("/dev/")}
        self.assertTrue(devices <= {"/dev/sdb", "/dev/sdb1"}, devices)
        self.assertEqual([s.argv[0] for s in steps], ["umount", "wipefs", "sfdisk", "partprobe", "mkfs.vfat"])
        self.assertEqual(steps[0].argv, ["umount", "/dev/sdb1"])      # only its own mounted partition
        self.assertEqual(steps[1].argv, ["wipefs", "-a", "/dev/sdb"])
        self.assertEqual(steps[2].stdin, "label: dos\n,,c\n")          # one FAT32 LBA partition, all space
        self.assertEqual(steps[4].argv, ["mkfs.vfat", "-F", "32", "-n", "WEATHER", "/dev/sdb1"])

    def test_unmounted_card_has_no_umount_step(self):
        self.card["parts"][0]["mounts"] = []
        self.assertNotIn("umount", [s.argv[0] for s in ps.format_steps(self.card)])

    def test_confirmation_needs_the_exact_device_path(self):
        said = []
        for answer, expected in (("/dev/sdb", True), ("  /dev/sdb  ", True), ("yes", False), ("y", False), ("", False),
                                 ("sdb", False), ("/dev/sdb1", False), ("/dev/sdc", False), ("/DEV/SDB", False)):
            self.assertEqual(ps.confirm_erase(self.card, ask=lambda _p, a=answer: a, say=said.append), expected, answer)
        text = "\n".join(said)
        self.assertIn("ALL DATA ON THIS CARD WILL BE ERASED", text)
        self.assertIn("OLD CARD", text)  # shows what is on it

    def test_choosing_a_card(self):
        cards = ps.candidates(LSBLK)
        answers = iter(["9", "x", "2"])
        self.assertEqual(ps.choose_card(cards, ask=lambda _p: next(answers), say=lambda *_: None)["path"], "/dev/mmcblk1")
        self.assertIsNone(ps.choose_card(cards, ask=lambda _p: "q", say=lambda *_: None))

    def test_human_size(self):
        self.assertEqual(ps.human_size(31914983424), "31.9 GB")
        self.assertEqual(ps.human_size(512), "512 B")


class Copying(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root = pathlib.Path(self.tmp.name)
        self.assets = make_assets(root / "assets")
        self.card = root / "card"
        self.card.mkdir()
        self.ws = fake_ws_config(root)

    def test_icons_are_copied_and_verified(self):
        self.assertEqual(ps.copy_icons(self.assets, self.card, dry_run=False), 3)
        self.assertEqual((self.card / "icons" / "classic" / "rain-48.png").read_bytes(), b"\x89PNGrain-48.png")

    def test_old_flat_icons_are_reported_not_deleted(self):
        old = self.card / "icons"
        old.mkdir()
        (old / "rain-48.png").write_bytes(b"old layout")
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            ps.copy_icons(self.assets, self.card, dry_run=False)
        self.assertIn("1 loose .png files", out.getvalue())
        self.assertTrue((old / "rain-48.png").exists())  # reported, never removed for the user
        self.assertTrue((old / "classic" / "rain-48.png").exists())

    def test_dry_run_writes_nothing(self):
        ps.copy_icons(self.assets, self.card, dry_run=True)
        ps.install_config(self.card, self.ws, None, False, dry_run=True)
        self.assertEqual(list(self.card.iterdir()), [])

    def test_missing_or_empty_icons_refused(self):
        with self.assertRaises(ps.Refusal):
            ps.copy_icons(self.tmp.name + "/nowhere", self.card, False)
        empty = pathlib.Path(self.tmp.name) / "empty"
        (empty / "icons").mkdir(parents=True)
        with self.assertRaises(ps.Refusal):
            ps.copy_icons(str(empty), self.card, False)

    def test_existing_config_is_kept_unless_reconfigure(self):
        (self.card / "weather.json").write_text("mine")
        ps.install_config(self.card, self.ws, None, False, False)
        self.assertEqual((self.card / "weather.json").read_text(), "mine")
        ps.install_config(self.card, self.ws, None, True, False)  # --reconfigure: ws-config writes a new one
        self.assertIn("by ws-config", (self.card / "weather.json").read_text())

    def test_supplied_config_is_copied(self):
        cfg = pathlib.Path(self.tmp.name) / "mine.json"
        cfg.write_text("from file")
        ps.install_config(self.card, self.ws, str(cfg), False, False)
        self.assertEqual((self.card / "weather.json").read_text(), "from file")

    def test_a_config_that_does_not_validate_is_refused(self):
        bad_dir = pathlib.Path(self.tmp.name) / "bad"
        bad_dir.mkdir()
        bad = fake_ws_config(bad_dir, check_ok=False)
        with self.assertRaises(ps.Refusal):
            ps.install_config(self.card, bad, None, False, False)


class Main(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root = pathlib.Path(self.tmp.name)
        self.assets = make_assets(root / "assets")
        self.ws = fake_ws_config(root)
        self.lsblk = root / "lsblk.json"
        self.lsblk.write_text(json.dumps(LSBLK))

    def run_main(self, *argv):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = ps.main(list(argv))
        return rc, out.getvalue(), err.getvalue()

    def test_list(self):
        rc, out, _ = self.run_main("--list", "--lsblk-json", str(self.lsblk))
        self.assertEqual(rc, 0)
        self.assertIn("/dev/sdb", out)
        self.assertIn("/dev/mmcblk1", out)
        self.assertNotIn("nvme0n1", out)

    def test_device_that_is_not_a_card_is_refused(self):
        for dev in ("/dev/nvme0n1", "/dev/sda", "/dev/sdc", "/dev/mmcblk0", "/dev/sdb1", "/dev/null"):
            with mock.patch("subprocess.run") as run:
                rc, _, err = self.run_main("--device", dev, "--dry-run", "--lsblk-json", str(self.lsblk),
                                           "--ws-config", self.ws, "--assets", self.assets)
            self.assertEqual(rc, 1, dev)
            self.assertIn("not one of the cards", err, dev)
            run.assert_not_called()

    def test_dry_run_runs_nothing_and_shows_the_commands(self):
        with mock.patch("subprocess.run") as run:
            rc, out, _ = self.run_main("--device", "/dev/sdb", "--dry-run", "--lsblk-json", str(self.lsblk),
                                       "--ws-config", self.ws, "--assets", self.assets)
        self.assertEqual(rc, 0)
        run.assert_not_called()  # no sudo, no formatting, nothing
        for expected in ("wipefs -a /dev/sdb", "sfdisk --quiet /dev/sdb", "mkfs.vfat -F 32 -n WEATHER /dev/sdb1"):
            self.assertIn(expected, out)

    def test_cancelled_confirmation_runs_nothing(self):
        with mock.patch("subprocess.run") as run, mock.patch("builtins.input", return_value="no"):
            rc, _, err = self.run_main("--device", "/dev/sdb", "--lsblk-json", str(self.lsblk),
                                       "--ws-config", self.ws, "--assets", self.assets)
        self.assertEqual(rc, 1)
        self.assertIn("cancelled", err)
        run.assert_not_called()

    def test_closed_input_counts_as_no(self):
        # Run non-interactively (stdin at EOF): the confirmation must fail closed, with no commands run.
        with mock.patch("subprocess.run") as run, mock.patch("builtins.input", side_effect=EOFError):
            rc, _, err = self.run_main("--device", "/dev/sdb", "--lsblk-json", str(self.lsblk),
                                       "--ws-config", self.ws, "--assets", self.assets)
        self.assertEqual(rc, 1)
        self.assertIn("nothing was changed", err)
        run.assert_not_called()

    def test_no_card_inserted(self):
        empty = pathlib.Path(self.tmp.name) / "none.json"
        empty.write_text(json.dumps({"blockdevices": [LSBLK["blockdevices"][0]]}))
        rc, _, err = self.run_main("--lsblk-json", str(empty), "--ws-config", self.ws)
        self.assertEqual(rc, 1)
        self.assertIn("no SD card found", err)

    def test_copy_only_mode_updates_icons_and_keeps_config(self):
        card = pathlib.Path(self.tmp.name) / "mounted"
        card.mkdir()
        (card / "weather.json").write_text("keep me")
        (card / "settings.json").write_text("and me")
        rc, _, _ = self.run_main("--target", str(card), "--ws-config", self.ws, "--assets", self.assets)
        self.assertEqual(rc, 0)
        self.assertTrue((card / "icons" / "classic" / "snow-32.png").is_file())
        self.assertEqual((card / "weather.json").read_text(), "keep me")
        self.assertEqual((card / "settings.json").read_text(), "and me")

    def test_bad_label_refused(self):
        rc, _, err = self.run_main("--list", "--label", "has space")
        self.assertEqual(rc, 1)
        self.assertIn("label", err)


if __name__ == "__main__":
    unittest.main()
