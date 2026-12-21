#!/usr/bin/env python3
"""Sample VDOT's 511 incident layers and keep only what changes, to learn what real closures look like.

For the road-alerts idea (road-alerts.md): there is no "closed" field, so the rule has to be read from
message_511, and that needs real examples. Every --every seconds this fetches each layer and, when an incident
appeared, changed or left, appends one line to <out>/YYYY-MM-DD.jsonl:
    {"t": <unix>, "layer": "hpIncidents", "added": [feature, ...], "removed": [id, ...]}
(added = new or changed incidents; the first line for a layer is everything then in it)
A fetch that fails is logged to <out>/errors.log and nothing else. Standard library only. Ctrl+C quits.
Nothing personal is sent: the request is a plain GET with a generic User-Agent. The endpoint is
undocumented, so the default of one request per layer every 5 minutes is deliberately gentle.
"""

import argparse
import hashlib
import json
import os
import sys
import time
import urllib.request

BASE = "https://511.vdot.virginia.gov/services/511/map/layers/map/"
LAYERS = ["hpIncidents", "weatherClosures", "incidents", "acon"]  # a closure moves to `acon` (work zones) once it is long-term
AGENT = "WeatherDisplay-feed-sampler/1 (+https://github.com/milligan22963/WeatherDisplay)"


def fetch(layer, timeout=20):
    req = urllib.request.Request(BASE + layer, headers={"User-Agent": AGENT, "Accept": "application/json"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.loads(r.read())


def digest(feature):
    return hashlib.sha1(json.dumps(feature, sort_keys=True).encode()).hexdigest()


def sample(layer, out, last, fetcher=fetch, now=time.time):
    """One poll of one layer. Returns 'saved', 'same' or an error string.

    `last` maps layer -> {feature id: digest}. Only incidents that appeared or changed, and the ids of ones
    that left, are written, so the 158 KB work-zone layer costs a few hundred bytes per poll."""
    try:
        features = fetcher(layer)["features"]
        current = {f["id"]: f for f in features}
    except Exception as e:  # network, HTTP, bad JSON, missing key: all just "try again later"
        with open(os.path.join(out, "errors.log"), "a") as f:
            f.write(f"{time.strftime('%Y-%m-%d %H:%M:%S')} {layer}: {e}\n")
        return f"error: {e}"
    before = last.get(layer, {})
    seen = {i: digest(f) for i, f in current.items()}
    added = [f for i, f in current.items() if before.get(i) != seen[i]]
    removed = [i for i in before if i not in current]
    if layer in last and not added and not removed:
        return "same"
    last[layer] = seen
    t = int(now())
    path = os.path.join(out, time.strftime("%Y-%m-%d", time.localtime(t)) + ".jsonl")
    with open(path, "a") as f:
        f.write(json.dumps({"t": t, "layer": layer, "added": added, "removed": removed}, separators=(",", ":")) + "\n")
    return "saved"


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", default="build/feed-samples")
    ap.add_argument("--every", type=int, default=300, help="seconds between polls (default 300, minimum 60)")
    ap.add_argument("--once", action="store_true", help="poll once and exit")
    args = ap.parse_args()
    if args.every < 60:
        sys.exit("--every below 60 s is not polite to an undocumented endpoint")
    os.makedirs(args.out, exist_ok=True)
    last = {}
    try:
        while True:
            results = {layer: sample(layer, args.out, last) for layer in LAYERS}
            print(time.strftime("%H:%M:%S"), results, flush=True)
            if args.once:
                return
            time.sleep(args.every)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
