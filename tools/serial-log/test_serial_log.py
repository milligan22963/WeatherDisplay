"""The logger against a pseudo-terminal standing in for the board; "unplugging" closes it. No hardware."""

import os
import pty
import subprocess
import sys
import tempfile
import time
import unittest

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "serial_log.py")


class Board:
    """A fake adapter reachable through a fixed name, like /dev/weatherscreen."""

    def __init__(self, link):
        self.link = link
        self.master = self.slave = None

    def plug(self):
        self.master, self.slave = pty.openpty()
        os.symlink(os.ttyname(self.slave), self.link)

    def unplug(self):
        os.unlink(self.link)
        os.close(self.master)
        os.close(self.slave)
        self.master = self.slave = None

    def say(self, text):
        os.write(self.master, text.encode())


class SerialLog(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.log = os.path.join(self.dir.name, "log")
        self.board = Board(os.path.join(self.dir.name, "port"))
        self.proc = None

    def tearDown(self):
        if self.proc:
            self.proc.kill()
            self.proc.wait()
        if self.board.master is not None:
            self.board.unplug()
        self.dir.cleanup()

    def start(self, silence=0):
        self.proc = subprocess.Popen(
            [sys.executable, SCRIPT, "--port", self.board.link, "--log", self.log, "--silence", str(silence)],
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)

    def text(self):
        try:
            with open(self.log, "rb") as f:
                return f.read().decode(errors="replace")
        except OSError:
            return ""

    def wait_for(self, what, count=1, seconds=5):
        end = time.time() + seconds
        while time.time() < end:
            if self.text().count(what) >= count:
                return
            time.sleep(0.05)
        self.fail(f"never saw {what!r} x{count} in:\n{self.text()}")

    def test_reconnects_by_itself_after_an_unplug(self):
        self.board.plug()
        self.start()
        self.wait_for("connected to")
        self.board.say("[    1.0] first\r\n")
        self.wait_for("first")
        self.board.unplug()
        self.wait_for("disconnected:")
        self.wait_for("waiting for")
        self.board.plug()
        self.wait_for("=== ", count=4)  # connected, disconnected, waiting, connected again
        self.wait_for("connected to", count=2)
        self.board.say("[  900.0] second\r\n")
        self.wait_for("second")

    def test_waits_for_a_port_that_is_not_there_yet(self):
        self.start()
        self.wait_for("waiting for")
        self.board.plug()
        self.wait_for("connected to")

    def test_marks_a_board_restart_but_not_small_disorder(self):
        self.board.plug()
        self.start()
        self.wait_for("connected to")
        self.board.say("[  500.0] a\r\n[  499.0] b from another task\r\n")
        self.wait_for("another task")
        self.assertNotIn("restarted", self.text())
        self.board.say("[    0.3] reset reason: power-on\r\n")
        self.wait_for("the board restarted")

    def test_a_line_split_across_reads_is_still_read_whole(self):
        self.board.plug()
        self.start()
        self.wait_for("connected to")
        self.board.say("[  500.0] a\r\n[    ")
        self.wait_for("[    ")
        self.board.say("0.3] reset reason\r\n")
        self.wait_for("the board restarted")

    def test_silence_reopens_the_port(self):
        self.board.plug()
        self.start(silence=1)
        self.wait_for("nothing heard", seconds=6)
        self.wait_for("connected to", count=2)


if __name__ == "__main__":
    unittest.main()
