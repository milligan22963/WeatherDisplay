#!/usr/bin/env python3
"""Prepare an SD card for the WeatherScreen display (Linux).

  prepare_sd.py --list                 show the cards it would offer, change nothing
  prepare_sd.py --dry-run              walk through everything, print the commands, run none
  prepare_sd.py                        pick a card, ERASE it (after you type its device path),
                                       format it FAT32, copy the icons and create weather.json
  prepare_sd.py --target /media/me/WEATHER
                                       no formatting: copy the icons into an already-mounted card
                                       (updates icons without touching the rest; keeps weather.json)

Formatting needs root for sfdisk, mkfs and mount; the script calls sudo for those and for nothing
else. Python standard library only.

What goes on the card: icons/ (the weather icons, see assets/) and weather.json, made by
ws-config (build it with `make tool`). The device adds touchcal.bin and settings.json itself.
"""
import argparse
import glob
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import time

REPO = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_LABEL = "WEATHER"
MAX_CARD_BYTES = 256 * 10**9    # bigger than any SD card; refuses external hard drives
LSBLK_COLUMNS = "NAME,PATH,SIZE,TYPE,RM,HOTPLUG,TRAN,ROTA,VENDOR,MODEL,FSTYPE,LABEL"

# Anything holding one of these is somebody's running system, never an SD card to wipe.
SYSTEM_MOUNTS = ("/", "/home", "/usr", "/var", "/etc", "/opt", "/boot", "/boot/efi", "[SWAP]")
SYSTEM_FSTYPES = ("swap", "LVM2_member", "linux_raid_member", "crypto_LUKS", "zfs_member")


class Refusal(Exception):
    """A reason to stop, shown to the user without a stack trace."""


# ── Finding cards ───────────────────────────────────────────────────────────────────────────

def run_lsblk():
    """lsblk's JSON, with mount points under either column name (util-linux 2.37 renamed it)."""
    for mount_column in ("MOUNTPOINTS", "MOUNTPOINT"):
        try:
            out = subprocess.run(["lsblk", "-J", "-b", "-o", LSBLK_COLUMNS + "," + mount_column],
                                 capture_output=True, text=True, check=True).stdout
            return json.loads(out)
        except (subprocess.CalledProcessError, FileNotFoundError):
            continue
    raise Refusal("lsblk failed; is util-linux installed?")


def _true(value):
    return value in (True, 1, "1", "true")


def _mounts(node):
    found = node.get("mountpoints") or [node.get("mountpoint")]
    return [m for m in found if m]


def _walk(node):
    yield node
    for child in node.get("children") or []:
        yield from _walk(child)


def _is_system(disk):
    for node in _walk(disk):
        if node.get("fstype") in SYSTEM_FSTYPES:
            return True
        for m in _mounts(node):
            if m in SYSTEM_MOUNTS or m.startswith("/boot/"):
                return True
    return False


def _removable(disk):
    name = disk.get("name", "")
    if "boot" in name or "rpmb" in name:  # eMMC boot areas
        return False
    return _true(disk.get("rm")) or _true(disk.get("hotplug")) or name.startswith("mmcblk")


def candidates(data, max_bytes=MAX_CARD_BYTES):
    """The disks that could plausibly be an SD card: removable, a sane size, not in use by the
    running system. A card reader with no card in it reports size 0 and is skipped."""
    cards = []
    for disk in data.get("blockdevices", []):
        size = int(disk.get("size") or 0)
        if disk.get("type") != "disk" or size <= 0 or size > max_bytes:
            continue
        if not _removable(disk) or _is_system(disk):
            continue
        cards.append({
            "path": disk["path"],
            "name": disk["name"],
            "size": size,
            "desc": " ".join(filter(None, [(disk.get("vendor") or "").strip(), (disk.get("model") or "").strip()])) or "unknown",
            "parts": [{"path": p["path"], "fstype": p.get("fstype") or "", "label": p.get("label") or "",
                       "mounts": _mounts(p)} for p in (disk.get("children") or [])],
        })
    return cards


def human_size(n):
    for unit in ("B", "KB", "MB", "GB", "TB"):
        if n < 1000 or unit == "TB":
            return f"{n:.0f} {unit}" if unit == "B" else f"{n:.1f} {unit}"
        n /= 1000


def describe(card, indent="  "):
    lines = [f"{indent}{card['path']}  {card['desc']}  {human_size(card['size'])}"]
    for p in card["parts"]:
        extra = f"  \"{p['label']}\"" if p["label"] else ""
        where = f"  mounted at {', '.join(p['mounts'])}" if p["mounts"] else ""
        lines.append(f"{indent}    {p['path']}  {p['fstype'] or 'unknown fs'}{extra}{where}")
    if not card["parts"]:
        lines.append(f"{indent}    (no partitions)")
    return "\n".join(lines)


# ── Formatting ──────────────────────────────────────────────────────────────────────────────

class Step:
    def __init__(self, desc, argv, stdin=None):
        self.desc, self.argv, self.stdin = desc, argv, stdin


def partition_path(device):
    """/dev/sdb -> /dev/sdb1, but /dev/mmcblk0 -> /dev/mmcblk0p1 (names ending in a digit)."""
    return device + ("p1" if device[-1].isdigit() else "1")


def format_steps(card, label=DEFAULT_LABEL):
    """Everything that is run as root to turn the card into one empty FAT32 partition. This is the
    only place a device path is turned into a command."""
    dev = card["path"]
    steps = [Step(f"unmount {p['path']}", ["umount", p["path"]]) for p in card["parts"] if p["mounts"]]
    steps += [
        Step("remove the old partition table and signatures", ["wipefs", "-a", dev]),
        # One partition, type 0x0c (FAT32 LBA), using the whole card.
        Step("create a single FAT32 partition", ["sfdisk", "--quiet", dev], stdin="label: dos\n,,c\n"),
        Step("tell the kernel about the new partition", ["partprobe", dev]),
        Step(f"format it FAT32 as {label}", ["mkfs.vfat", "-F", "32", "-n", label, partition_path(dev)]),
    ]
    return steps


def confirm_erase(card, ask=None, say=print):
    """Show what will be destroyed; proceed only if the exact device path is typed back."""
    ask = ask or input
    say("")
    say("  !! ALL DATA ON THIS CARD WILL BE ERASED, AND THIS CANNOT BE UNDONE !!")
    say(describe(card))
    say("")
    say("  Check that this is your SD card and not another drive.")
    typed = ask(f"  To continue, type the device path exactly ({card['path']}); anything else cancels: ")
    return typed.strip() == card["path"]


def choose_card(cards, ask=None, say=print):
    ask = ask or input
    say("SD cards found:\n")
    for i, card in enumerate(cards, 1):
        say(f"  [{i}]")
        say(describe(card, indent="      "))
        say("")
    while True:
        answer = ask("Number of the card to prepare (q to quit): ").strip().lower()
        if answer in ("q", "quit", ""):
            return None
        if answer.isdigit() and 1 <= int(answer) <= len(cards):
            return cards[int(answer) - 1]
        say("  not one of the numbers above")


def sudo(argv):
    return argv if os.geteuid() == 0 else ["sudo"] + argv


def run_step(step, dry_run):
    shown = " ".join(sudo(step.argv))
    print(f"  + {shown}" + ("   <- 'label: dos / ,,c' on stdin" if step.stdin else ""))
    if dry_run:
        return
    subprocess.run(sudo(step.argv), input=step.stdin, text=True, check=True)


def wait_for(path, seconds=15):
    deadline = time.time() + seconds
    while time.time() < deadline:
        if os.path.exists(path):
            return
        subprocess.run(["udevadm", "settle"], check=False)
        time.sleep(0.3)
    raise Refusal(f"{path} did not appear after partitioning")


# ── Copying files ───────────────────────────────────────────────────────────────────────────

def find_ws_config(explicit=None):
    if explicit:
        if os.access(explicit, os.X_OK):
            return explicit
        raise Refusal(f"{explicit} is not an executable ws-config")
    on_path = shutil.which("ws-config")
    if on_path:
        return on_path
    built = sorted(glob.glob(str(REPO / "build" / "*" / "release" / "staging" / "bin" / "ws-config")))
    if built:
        return built[0]
    raise Refusal("ws-config not found. Build it with `make tool`, or pass --ws-config PATH.")


def copy_icons(assets, target, dry_run):
    src = pathlib.Path(assets) / "icons"
    if not src.is_dir():
        raise Refusal(f"{src} does not exist")
    files = sorted(p for p in src.rglob("*") if p.is_file())
    if not files:
        raise Refusal(f"{src} has no icon files")
    print(f"  copying {len(files)} icon files to {target}/icons")
    if dry_run:
        return len(files)
    shutil.copytree(src, pathlib.Path(target) / "icons", dirs_exist_ok=True)
    # Cards made before icon sets existed have the icons loose in icons/. The firmware ignores
    # them now. They are the user's files on the user's card, so say so rather than delete them.
    old = sorted((pathlib.Path(target) / "icons").glob("*.png"))
    if old:
        print(f"  note: icons/ also holds {len(old)} loose .png files from the old layout. The display no "
              f"longer uses them; delete them if you like (rm {target}/icons/*.png).")
    # Check what landed, not what we asked for: a flaky card fails here, not at the kitchen.
    for p in files:
        dest = pathlib.Path(target) / "icons" / p.relative_to(src)
        if not dest.is_file() or dest.stat().st_size != p.stat().st_size:
            raise Refusal(f"{dest} did not copy correctly; the card may be failing")
    return len(files)


def install_config(target, ws_config, config_file, reconfigure, dry_run):
    dest = pathlib.Path(target) / "weather.json"
    if dest.exists() and not reconfigure:
        print(f"  keeping the existing {dest.name} (use --reconfigure to replace it)")
    elif config_file:
        print(f"  copying {config_file} to {dest.name}")
        if not dry_run:
            shutil.copyfile(config_file, dest)
    else:
        print("  creating weather.json with ws-config (WiFi, location, ...):\n")
        if not dry_run:
            subprocess.run([ws_config, "--out", str(target)], check=True)
    if not dry_run:
        if subprocess.run([ws_config, "--check", str(dest)]).returncode != 0:
            raise Refusal("the weather.json on the card does not validate")


# ── The two modes ───────────────────────────────────────────────────────────────────────────

def mount_ids():
    return os.environ.get("SUDO_UID", os.getuid()), os.environ.get("SUDO_GID", os.getgid())


def format_and_copy(card, args, ws_config):
    steps = format_steps(card, args.label)
    print("\nSteps:")
    for s in steps:
        print(f"  - {s.desc}")
    print()
    if args.dry_run:
        print("(dry run: you would be asked to type the device path before anything runs)\n")
    elif not confirm_erase(card):
        raise Refusal("cancelled; nothing was changed")

    for s in steps:
        run_step(s, args.dry_run)
    part = partition_path(card["path"])
    mnt = None if args.dry_run else tempfile.mkdtemp(prefix="weatherscreen-sd-")
    try:
        if not args.dry_run:
            wait_for(part)
            uid, gid = mount_ids()
            subprocess.run(sudo(["mount", "-o", f"uid={uid},gid={gid},umask=022", part, mnt]), check=True)
        target = mnt or f"<{part} mounted>"
        copy_icons(args.assets, target, args.dry_run)
        install_config(target, ws_config, args.config, True, args.dry_run)
        if not args.dry_run:
            subprocess.run(["sync"], check=True)
    finally:
        if mnt:
            subprocess.run(["sync"], check=False)
            subprocess.run(sudo(["umount", mnt]), check=False)
            try:
                os.rmdir(mnt)
            except OSError:
                pass


def copy_only(args, ws_config):
    target = pathlib.Path(args.target)
    if not target.is_dir():
        raise Refusal(f"{target} is not a directory; mount the card first")
    print(f"Copying onto {target} without formatting.")
    copy_icons(args.assets, target, args.dry_run)
    install_config(target, ws_config, args.config, args.reconfigure, args.dry_run)
    if not args.dry_run:
        subprocess.run(["sync"], check=True)


def check_tools():
    missing = [t for t in ("sfdisk", "wipefs", "mkfs.vfat", "partprobe", "mount", "umount", "lsblk") if not shutil.which(t)]
    if missing:
        raise Refusal("missing tools: " + ", ".join(missing) + "  (try: sudo apt install util-linux dosfstools parted)")


def main(argv=None):
    ap = argparse.ArgumentParser(description="Prepare an SD card for the WeatherScreen display.",
                                 formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__)
    ap.add_argument("--list", action="store_true", help="show the cards that would be offered and exit")
    ap.add_argument("--dry-run", action="store_true", help="print what would be done and run nothing")
    ap.add_argument("--device", help="the card to use, e.g. /dev/sdb (must be one that --list shows)")
    ap.add_argument("--target", help="copy only, into this mounted directory; no formatting")
    ap.add_argument("--reconfigure", action="store_true", help="with --target: replace an existing weather.json")
    ap.add_argument("--config", help="use this weather.json instead of running ws-config")
    ap.add_argument("--ws-config", dest="ws_config", help="path to the ws-config tool")
    ap.add_argument("--assets", default=str(REPO / "assets"), help="folder containing icons/ (default: the repo's)")
    ap.add_argument("--label", default=DEFAULT_LABEL, help=f"volume label (default {DEFAULT_LABEL})")
    ap.add_argument("--lsblk-json", help=argparse.SUPPRESS)  # canned lsblk output, for the tests
    ap.add_argument("--max-gb", type=int, default=MAX_CARD_BYTES // 10**9, help="ignore bigger disks (default 256)")
    args = ap.parse_args(argv)

    try:
        if len(args.label) > 11 or not args.label.replace("_", "").isalnum():
            raise Refusal("--label must be 1-11 letters, digits or underscores")
        if args.target:
            return copy_only(args, find_ws_config(args.ws_config)) or 0

        data = json.load(open(args.lsblk_json)) if args.lsblk_json else run_lsblk()
        cards = candidates(data, args.max_gb * 10**9)
        if args.list:
            print(("SD cards found:\n\n" + "\n\n".join(describe(c) for c in cards)) if cards else "No SD cards found.")
            return 0
        if not cards:
            raise Refusal("no SD card found. Insert one (a card reader with no card shows nothing) "
                          "and try again, or run with --list.")
        check_tools()
        ws_config = find_ws_config(args.ws_config)

        if args.device:
            card = next((c for c in cards if c["path"] == args.device), None)
            if not card:
                raise Refusal(f"{args.device} is not one of the cards this tool will touch "
                              "(removable, under the size limit, not in use by this system). See --list.")
        else:
            card = choose_card(cards)
            if not card:
                raise Refusal("nothing chosen; nothing was changed")
        format_and_copy(card, args, ws_config)
        print("\nDone. The card is unmounted and safe to remove." if not args.dry_run else "\nDry run finished; nothing was changed.")
        return 0
    except Refusal as e:
        print(f"\n{e}", file=sys.stderr)
        return 1
    except subprocess.CalledProcessError as e:
        print(f"\ncommand failed: {' '.join(map(str, e.cmd))}", file=sys.stderr)
        return 1
    except EOFError:
        # No terminal to answer on (piped or closed input). An unanswered question is a "no".
        print("\nno answer available (input closed); nothing was changed", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\ninterrupted", file=sys.stderr)
        return 130


if __name__ == "__main__":
    sys.exit(main())
