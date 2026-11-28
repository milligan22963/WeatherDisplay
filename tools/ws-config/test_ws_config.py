"""End-to-end tests of ws-config's location lookup, driven through a pseudo-terminal (the menu only
appears at a terminal). A stand-in `curl` serves the saved responses from test/fixtures, so nothing
here touches the network or reveals a real IP address. Needs the tool built (`make debug`/`make tool`).
Run with `make test-tools`."""
import glob
import json
import os
import pathlib
import pty
import re
import select
import stat
import subprocess
import tempfile
import time
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
FIX = REPO / "test" / "fixtures"


def find_tool():
    for pattern in ("build/*/debug/staging/bin/ws-config", "build/*/release/staging/bin/ws-config"):
        found = sorted(glob.glob(str(REPO / pattern)))
        if found:
            return found[0]
    return None


TOOL = find_tool()
COMMON = ["--ssid", "home", "--password", "correct horse", "--imperial", "--no-nws-alerts"]


def write_stub_curl(directory, log):
    script = f"""#!/bin/sh
for a; do url="$a"; done
echo "$url" >> "{log}"
case "$url" in
  *"name=Springfield&"*) cat "{FIX}/geocode_springfield.json" ;;
  *"name=Exampleville&"*) printf '%s' '{{"results":[{{"name":"Exampleville","admin2":"Sangamon","admin1":"Illinois","country_code":"US","latitude":39.80,"longitude":-89.64}}]}}' ;;
  *"name=zzzz"*)         cat "{FIX}/geocode_none.json" ;;  # also what the hostile-text test searches for
  *ipwho.is*)            [ -n "$FAIL_IPWHO" ] && exit 22; cat "{FIX}/ip_ipwho.json" ;;
  *ipinfo.io*)           cat "{FIX}/ip_ipinfo.json" ;;
  *)                     exit 22 ;;
esac
"""
    path = pathlib.Path(directory) / "curl"
    path.write_text(script)
    path.chmod(path.stat().st_mode | stat.S_IXUSR)


class Session:
    """The tool running on a pty, so isatty() is true and the prompts behave as for a person."""

    def __init__(self, args, path_dirs, env_extra=None):
        self.master, slave = pty.openpty()
        env = {"PATH": os.pathsep.join(path_dirs), "TERM": "dumb"}
        env.update(env_extra or {})
        self.proc = subprocess.Popen([TOOL] + args, stdin=slave, stdout=slave, stderr=slave, env=env,
                                     close_fds=True, start_new_session=True)
        os.close(slave)
        self.buf = ""
        self.all = ""

    def _read(self, timeout):
        ready, _, _ = select.select([self.master], [], [], timeout)
        if not ready:
            return True
        try:
            data = os.read(self.master, 4096)
        except OSError:
            return False
        if not data:
            return False
        chunk = data.decode(errors="replace")
        self.buf += chunk
        self.all += chunk
        return True

    def expect(self, text, timeout=15):
        end = time.time() + timeout
        while text not in self.buf:
            if time.time() > end or not self._read(0.2):
                if text not in self.buf:
                    raise AssertionError(f"waiting for {text!r}; saw:\n{self.all[-800:]}")
        self.buf = self.buf[self.buf.index(text) + len(text):]

    def send(self, line):
        os.write(self.master, (line + "\n").encode())

    def finish(self, timeout=15):
        end = time.time() + timeout
        while self.proc.poll() is None and time.time() < end:
            self._read(0.1)
        while self._read(0.05) and select.select([self.master], [], [], 0)[0]:
            pass
        rc = self.proc.wait(timeout=5)
        os.close(self.master)
        return rc


@unittest.skipUnless(TOOL, "build ws-config first (make debug)")
class LocationLookup(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = pathlib.Path(self.tmp.name)
        self.log = self.root / "curl.log"
        self.stub = self.root / "stub"
        self.stub.mkdir()
        write_stub_curl(self.stub, self.log)
        self.out = self.root / "card"
        self.out.mkdir()
        self.args = COMMON + ["--out", str(self.out)]

    def session(self, extra=(), path=None, env=None):
        return Session(self.args + list(extra), path or [str(self.stub), "/usr/bin", "/bin"], env)

    def config(self):
        return json.loads((self.out / "weather.json").read_text())

    def requests(self):
        return self.log.read_text().splitlines() if self.log.exists() else []

    def manual_numbers(self, s, lat, lon):
        s.expect("Choice [1]: ")
        s.send("3")
        s.expect("Latitude")
        s.send(str(lat))
        s.expect("Longitude")
        s.send(str(lon))

    def test_single_match_is_the_default(self):
        s = self.session()
        s.expect("Choice [1]: ")
        s.send("1")
        s.expect("Town name or ZIP code")
        s.send("Exampleville")
        s.expect("Number of your place")
        s.send("")  # a single result is pre-selected
        s.expect("Place name shown on screen")
        s.send("")  # and its name is the default label
        s.expect("Add another place")
        s.send("")  # no
        self.assertEqual(s.finish(), 0)
        cfg = self.config()
        self.assertAlmostEqual(cfg["location"]["lat"], 39.80, places=2)
        self.assertAlmostEqual(cfg["location"]["lon"], -89.64, places=2)
        self.assertEqual(cfg["location"]["name"], "Exampleville")
        self.assertTrue(any("name=Exampleville" in r for r in self.requests()))

    def test_several_matches_show_the_county_and_the_choice_is_honoured(self):
        s = self.session()
        s.expect("Choice [1]: ")
        s.send("1")
        s.expect("Town name or ZIP code")
        s.send("Springfield")
        s.expect("Number of your place")
        listing = s.all
        self.assertIn("Springfield (Greene), Missouri, US", listing)  # the county tells the Springfields apart
        number = re.search(r"\[(\d+)\] Springfield \(Sangamon\), Illinois, US", listing).group(1)
        s.send(number)
        s.expect("Place name shown on screen")
        s.send("")
        s.expect("Add another place")
        s.send("")  # no
        self.assertEqual(s.finish(), 0)
        self.assertAlmostEqual(self.config()["location"]["lat"], 39.80, places=2)

    def test_no_match_goes_back_to_the_menu(self):
        s = self.session()
        s.expect("Choice [1]: ")
        s.send("1")
        s.expect("Town name or ZIP code")
        s.send("zzzz")
        s.expect("no match")
        self.manual_numbers(s, 10, 20)
        s.expect("Place name shown on screen")
        s.send("")
        s.expect("Add another place")
        s.send("")  # no
        self.assertEqual(s.finish(), 0)
        self.assertEqual(self.config()["location"]["lat"], 10)

    def test_ip_guess_needs_consent_and_asks_nothing_without_it(self):
        s = self.session()
        s.expect("Choice [1]: ")
        s.send("2")
        s.expect("will see your public IP address")  # says who learns what, before asking anything
        s.expect("Continue? (y/n) [n]: ")
        s.send("")  # the default is no
        self.manual_numbers(s, 10, 20)
        s.expect("Place name shown on screen")
        s.send("")
        s.expect("Add another place")
        s.send("")  # no
        self.assertEqual(s.finish(), 0)
        self.assertFalse(any("ipwho" in r or "ipinfo" in r for r in self.requests()), self.requests())

    def test_ip_guess_is_shown_and_applied_only_when_confirmed(self):
        s = self.session()
        s.expect("Choice [1]: ")
        s.send("2")
        s.expect("Continue? (y/n) [n]: ")
        s.send("y")
        s.expect("appears to be near: San Jose, California, US")
        s.expect("Use this location?")
        s.send("y")
        s.expect("Place name shown on screen")
        s.send("")
        s.expect("Add another place")
        s.send("")  # no
        self.assertEqual(s.finish(), 0)
        cfg = self.config()
        self.assertAlmostEqual(cfg["location"]["lat"], 37.339, places=2)
        self.assertEqual(cfg["location"]["name"], "San Jose")

    def test_a_rejected_guess_is_not_applied(self):
        s = self.session()
        s.expect("Choice [1]: ")
        s.send("2")
        s.expect("Continue? (y/n) [n]: ")
        s.send("y")
        s.expect("Use this location?")
        s.send("n")  # "that's my provider, not my town"
        self.manual_numbers(s, 41.5, -73.5)
        s.expect("Place name shown on screen")
        s.send("Home")
        s.expect("Add another place")
        s.send("")  # no
        self.assertEqual(s.finish(), 0)
        cfg = self.config()
        self.assertEqual(cfg["location"]["lat"], 41.5)
        self.assertEqual(cfg["location"]["name"], "Home")

    def test_second_service_used_when_the_first_fails(self):
        s = self.session(env={"FAIL_IPWHO": "1"})
        s.expect("Choice [1]: ")
        s.send("2")
        s.expect("Continue? (y/n) [n]: ")
        s.send("y")
        s.expect("appears to be near: Mountain View, California, US")
        s.expect("Use this location?")
        s.send("y")
        s.expect("Place name shown on screen")
        s.send("")
        s.expect("Add another place")
        s.send("")  # no
        self.assertEqual(s.finish(), 0)
        self.assertTrue(any("ipinfo.io" in r for r in self.requests()))

    def test_missing_curl_is_explained_and_manual_entry_still_works(self):
        empty = self.root / "empty"
        empty.mkdir()
        s = self.session(path=[str(empty)])
        s.expect("Choice [1]: ")
        s.send("1")
        s.expect("Town name or ZIP code")
        s.send("Springfield")
        s.expect("curl is not installed")
        self.manual_numbers(s, 10, 20)
        s.expect("Place name shown on screen")
        s.send("")
        s.expect("Add another place")
        s.send("")  # no
        self.assertEqual(s.finish(), 0)

    def test_typed_text_cannot_change_the_request(self):
        s = self.session()
        s.expect("Choice [1]: ")
        s.send("1")
        s.expect("Town name or ZIP code")
        s.send("zzzz&count=100;touch /tmp/pwned")
        s.expect("no match")
        self.manual_numbers(s, 10, 20)
        s.expect("Place name shown on screen")
        s.send("")
        s.expect("Add another place")
        s.send("")  # no
        self.assertEqual(s.finish(), 0)
        sent = [r for r in self.requests() if "geocoding" in r]
        self.assertTrue(sent and "%26count%3D100%3Btouch%20%2Ftmp%2Fpwned" in sent[0], sent)
        self.assertFalse(pathlib.Path("/tmp/pwned").exists())

    def test_more_places_are_found_the_same_way_and_named(self):
        s = self.session()
        s.expect("Choice [1]: ")
        s.send("1")
        s.expect("Town name or ZIP code")
        s.send("Exampleville")
        s.expect("Number of your place")
        s.send("")
        s.expect("Place name shown on screen")
        s.send("Home")
        s.expect("Add another place")
        s.send("y")
        s.expect("Choice [1]: ")  # the same menu again
        s.send("3")
        s.expect("Latitude")
        s.send("35.68")
        s.expect("Longitude")
        s.send("139.69")
        s.expect("Name shown on screen")
        s.send("Tokyo")
        s.expect("Add one more")
        s.send("")
        self.assertEqual(s.finish(), 0)
        cfg = self.config()
        self.assertEqual(cfg["location"]["name"], "Home")
        self.assertEqual(cfg["more_locations"], [{"name": "Tokyo", "lat": 35.68, "lon": 139.69}])

    def test_also_flag_adds_places_and_skips_the_question(self):
        s = self.session(["--lat", "1", "--lon", "2", "--place", "X", "--also", "Tokyo,35.68,139.69",
                          "--also", "Paris, France,48.86,2.35"])
        self.assertEqual(s.finish(), 0)
        self.assertNotIn("Add another place", s.all)
        names = [m["name"] for m in self.config()["more_locations"]]
        self.assertEqual(names, ["Tokyo", "Paris, France"])  # a comma in the name is fine

    def test_bad_also_is_refused(self):
        for bad in ("Tokyo", "Tokyo,35.68", "Tokyo,abc,1", ",1,2", "Tokyo,95,10"):
            r = subprocess.run([TOOL] + self.args + ["--lat", "1", "--lon", "2", "--also", bad],
                               input="", capture_output=True, text=True, env={"PATH": str(self.stub)})
            self.assertNotEqual(r.returncode, 0, bad)
            self.assertFalse((self.out / "weather.json").exists(), bad)

    def test_flags_skip_the_menu(self):
        s = self.session(["--lat", "1", "--lon", "2", "--place", "X"])
        s.expect("Add another place")
        s.send("")
        self.assertEqual(s.finish(), 0)
        self.assertNotIn("How should we find your location", s.all)
        self.assertEqual(self.config()["location"]["lat"], 1)

    def test_piped_input_keeps_the_old_prompts(self):
        # Not a terminal: no menu, the numbers are read straight from the input, as scripts expect.
        r = subprocess.run([TOOL] + self.args, input="10\n20\n\n", capture_output=True, text=True,
                           env={"PATH": str(self.stub)})
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertNotIn("How should we find your location", r.stdout)
        self.assertEqual(self.config()["location"]["lon"], 20)
        self.assertEqual(self.requests(), [])


if __name__ == "__main__":
    unittest.main()
