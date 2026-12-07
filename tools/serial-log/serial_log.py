#!/usr/bin/env python3
"""Show the board's serial log, save it, and carry on across USB dropouts and board restarts.

Why not `pio device monitor`: when the port drops, its reader thread wakes the keyboard thread with the TIOCSTI
ioctl, which current kernels refuse (dev.tty.legacy_tiocsti = 0), so it sits dead until a key is pressed. This
has one thread and no such trick. Standard library only, Linux.

It reconnects when the port errors, hangs up, disappears or is replaced (a replugged USB-serial chip), and also
reopens it after --silence seconds without a byte, in case the link is wedged without saying so (the firmware
prints at least every five minutes). Lines it adds itself start with "===". Keys you type are sent to the board
('h' asks for a heap probe). Ctrl+C quits.
"""

import argparse
import os
import re
import select
import sys
import termios
import time
import tty

UPTIME = re.compile(rb"^\[ *(\d+\.\d)\]")
BAUD = {9600: termios.B9600, 115200: termios.B115200, 230400: termios.B230400, 460800: termios.B460800}


class Log:
    """Writes to the screen and the file, and notices when the board's uptime stamp goes backwards."""

    def __init__(self, path):
        self.file = open(path, "ab", buffering=0) if path else None
        self.line = b""
        self.at_line_start = True
        self.uptime = None

    def _out(self, data):
        sys.stdout.buffer.write(data)
        sys.stdout.buffer.flush()
        if self.file:
            self.file.write(data)
        self.at_line_start = data.endswith(b"\n")

    def note(self, text):
        lead = b"" if self.at_line_start else b"\n"
        self._out(lead + f"=== {time.strftime('%Y-%m-%d %H:%M:%S')} {text}\n".encode())

    def board(self, data):
        for piece in data.splitlines(keepends=True):
            self.line += piece
            complete = self.line.endswith(b"\n")
            self._out(piece)
            if not complete:
                continue
            m = UPTIME.match(self.line)
            if m:
                now = float(m.group(1))
                # A few lines are stamped by different tasks, so allow a little disorder.
                if self.uptime is not None and now < self.uptime - 5:
                    self.note(f"the board restarted (its uptime went from {self.uptime:.0f} s to {now:.0f} s)")
                self.uptime = now
            self.line = b""


def open_port(path, baud):
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        attrs = termios.tcgetattr(fd)
        iflag, oflag, cflag, lflag, _, _, cc = attrs
        iflag = oflag = lflag = 0
        # No HUPCL: closing the port must not drop DTR, which can reset an ESP32.
        cflag = termios.CS8 | termios.CREAD | termios.CLOCAL
        cc[termios.VMIN] = 0
        cc[termios.VTIME] = 0
        termios.tcsetattr(fd, termios.TCSANOW, [iflag, oflag, cflag, lflag, BAUD[baud], BAUD[baud], cc])
    except Exception:
        os.close(fd)
        raise
    return fd


def identity(path):
    """What the path points at now; a replugged adapter gives a different one even under the same name."""
    try:
        st = os.stat(path)
    except OSError:
        return None
    return (st.st_rdev, st.st_ino)


def pump(fd, path, log, keys, silence):
    """Copies until the link is lost; returns why."""
    opened_as = identity(path)
    heard = time.monotonic()
    while True:
        watch = [fd] + ([keys] if keys is not None else [])
        ready, _, _ = select.select(watch, [], [], 0.5)
        if fd in ready:
            data = os.read(fd, 4096)  # raises OSError when the device is gone
            if not data:
                return "the port hung up"
            log.board(data)
            heard = time.monotonic()
        if keys is not None and keys in ready:
            typed = os.read(keys, 64)
            if typed:
                os.write(fd, typed)
        if identity(path) != opened_as:
            return "the port went away or was replaced"
        if silence and time.monotonic() - heard > silence:
            return f"nothing heard for {silence:.0f} s, reopening"


def run(path, baud, log, keys, silence):
    waiting = False
    while True:
        try:
            fd = open_port(path, baud)
        except (OSError, termios.error) as e:
            if not waiting:
                log.note(f"waiting for {path} ({getattr(e, 'strerror', None) or e})")
                waiting = True
            time.sleep(0.5)
            continue
        waiting = False
        log.note(f"connected to {path} (quiet for up to 5 minutes is normal; type h for a heap report)")
        try:
            why = pump(fd, path, log, keys, silence)
        except (OSError, termios.error) as e:
            why = getattr(e, "strerror", None) or str(e)
        finally:
            try:
                os.close(fd)
            except OSError:
                pass
        log.note(f"disconnected: {why}")
        time.sleep(0.5)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=115200, choices=sorted(BAUD))
    ap.add_argument("--log", help="also append everything to this file")
    ap.add_argument("--silence", type=float, default=420, help="reopen after this many quiet seconds; 0 never")
    args = ap.parse_args()

    keys = sys.stdin.fileno() if sys.stdin.isatty() else None
    saved = termios.tcgetattr(keys) if keys is not None else None
    try:
        if keys is not None:
            tty.setcbreak(keys)  # keys go to the board as typed; Ctrl+C still interrupts
        run(args.port, args.baud, Log(args.log), keys, args.silence)
    except KeyboardInterrupt:
        print()
    finally:
        if saved is not None:
            termios.tcsetattr(keys, termios.TCSADRAIN, saved)


if __name__ == "__main__":
    main()
