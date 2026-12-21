import json
import os
import tempfile
import unittest

import feed_sample as fs


class Sample(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.out = self.dir.name
        self.last = {}

    def tearDown(self):
        self.dir.cleanup()

    def lines(self):
        rows = []
        for name in sorted(os.listdir(self.out)):
            if name.endswith(".jsonl"):
                with open(os.path.join(self.out, name)) as f:
                    rows += [json.loads(line) for line in f]
        return rows

    def test_saves_only_when_the_content_changes(self):
        a = {"features": [{"id": "1", "properties": {"message_511": "x"}}]}
        b = {"features": [{"id": "1", "properties": {"message_511": "y"}}]}
        self.assertEqual(fs.sample("hpIncidents", self.out, self.last, lambda l: a, lambda: 1000), "saved")
        self.assertEqual(fs.sample("hpIncidents", self.out, self.last, lambda l: a, lambda: 1300), "same")
        self.assertEqual(fs.sample("hpIncidents", self.out, self.last, lambda l: b, lambda: 1600), "saved")
        self.assertEqual([r["t"] for r in self.lines()], [1000, 1600])

    def test_writes_only_the_incidents_that_changed_or_left(self):
        def feed(*pairs):
            return {"features": [{"id": i, "properties": {"m": m}} for i, m in pairs]}

        fs.sample("acon", self.out, self.last, lambda l: feed(("1", "a"), ("2", "b")), lambda: 1)
        fs.sample("acon", self.out, self.last, lambda l: feed(("1", "a"), ("2", "B"), ("3", "c")), lambda: 2)
        fs.sample("acon", self.out, self.last, lambda l: feed(("3", "c")), lambda: 3)
        rows = self.lines()
        self.assertEqual([[f["id"] for f in r["added"]] for r in rows], [["1", "2"], ["2", "3"], []])
        self.assertEqual([r["removed"] for r in rows], [[], [], ["1", "2"]])

    def test_an_empty_first_poll_is_still_recorded_once(self):
        self.assertEqual(fs.sample("weatherClosures", self.out, self.last, lambda l: {"features": []}), "saved")
        self.assertEqual(fs.sample("weatherClosures", self.out, self.last, lambda l: {"features": []}), "same")

    def test_layers_are_tracked_separately(self):
        a = {"features": []}
        self.assertEqual(fs.sample("hpIncidents", self.out, self.last, lambda l: a), "saved")
        self.assertEqual(fs.sample("weatherClosures", self.out, self.last, lambda l: a), "saved")
        self.assertEqual({r["layer"] for r in self.lines()}, {"hpIncidents", "weatherClosures"})

    def test_a_failed_fetch_is_logged_and_not_saved_and_does_not_forget(self):
        a = {"features": []}
        fs.sample("hpIncidents", self.out, self.last, lambda l: a)

        def broken(layer):
            raise OSError("down")

        self.assertTrue(fs.sample("hpIncidents", self.out, self.last, broken).startswith("error"))
        self.assertEqual(fs.sample("hpIncidents", self.out, self.last, lambda l: a), "same")
        self.assertIn("down", open(os.path.join(self.out, "errors.log")).read())
        self.assertEqual(len(self.lines()), 1)

    def test_a_reply_without_features_is_an_error_not_an_empty_feed(self):
        self.assertTrue(fs.sample("hpIncidents", self.out, self.last, lambda l: {"oops": 1}).startswith("error"))
        self.assertEqual(self.lines(), [])


if __name__ == "__main__":
    unittest.main()
