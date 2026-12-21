Show nearby road closures and major incidents (a rock slide closing a highway, a truck stuck at an overpass), limited to the area around home so a distant city's traffic never appears.

Status: **gathering data.** `make feed-sample` records the feed (see "Learning from the feed"); nothing is built until the closure rule has been tuned against real examples. No deadline.

## Why

The I-64 rock slide on Afton Mountain (2026-12-15, about mile marker 101, both directions closed for days) is the motivating case: a screen at home saying "I-64 closed" would have let someone avoid the area and hours of traffic.

## Configuration

Off by default, like `nws_alerts`. A `road_alerts` object:

| key | meaning |
| --- | --- |
| `enabled` | default `false` |
| `radius_miles` | distance from `location`; farther incidents are dropped. Default 50 (rural); lower it in a city |
| `routes` | roads you care about, e.g. `["I-64", "I-66"]`. Empty means every road inside the radius |
| `ignore_routes` | roads to never show, e.g. `["I-95"]` (always something happening there). Wins over `routes` |
| `source` | which state adapter; only `"vdot"` for now, so the config is not Virginia-shaped |

Routes must be normalised before comparing: the feed writes `I-64W`, `I-95S`, `US-340N`, `Rt. 644N (Stafford County)`, with a direction suffix and sometimes a county. Reduce both sides to type and number (`I-64`).

Home only, like the NWS alerts.

## What counts

Closures and major blockages. Congestion, minor crashes, shoulder closures and planned roadwork are ignored.

- **There is no "closed" field**, so closure is read from `message_511`. "The right shoulder is closed" is everywhere and must not count; "All west lanes are closed" must. Starting rule: the text says all lanes (or all lanes of a direction) are closed, or the road is closed. Tune it on the samples.
- **`Bridge/Tunnel Stoppage` counts.** It matters on the coast; the Hampton Roads Bridge-Tunnel stoppage reads "All east lanes are closed".
- **`Congestion/Delay` also appears as high impact**, so filter by type before looking at the text.
- **A long-term closure moves layers.** On 2026-12-21 the Afton closure was gone from `hpIncidents`; it sat in `acon` (work zones) as `maintenance activities. All west lanes are closed. Follow posted detour.`, with `type` null and `priority` `major`. A parser that keys on `type` (`Rockslide`) would have missed the incident this feature exists for, so `acon` is needed and the rule has to work on message text.

## Data source

Road data is per state, so the source is a small adapter. First one: the layers behind Virginia's [511 map](https://511.vdot.virginia.gov/), under `https://511.vdot.virginia.gov/services/511/map/layers/map/`:

| layer | holds | size on 2026-12-21 |
| --- | --- | --- |
| `hpIncidents` | high-impact incidents, statewide | 1.5 KB (5 KB on 12-17) |
| `weatherClosures` | roads closed by weather | empty (0.5 KB on 12-17) |
| `incidents` | minor incidents | 5 KB |
| `acon` | work zones and long-term closures | 158 KB |

GeoJSON, no token. Each feature has `id` (stable), `geometry` (a Point), and `properties`: `route`, `type`, `priority`, `message_511` (plain English, including which lanes), `location`, `mrm` (mile marker), `icon`. In `acon`, `type` is null.

This endpoint is undocumented: it serves the 511 website and could change without notice.

- [ ] ask VDOT, or check its terms, whether a small public project may use it
- [ ] fallback if not: [SmarterRoads](https://smarterroads.vdot.virginia.gov/), VDOT's data portal, which needs a token per user

The device downloads the whole statewide layer and filters by radius itself, so home coordinates never leave it.

## Learning from the feed

`make feed-sample` (`tools/feed-sample/`) polls the four layers every 5 minutes and appends only what appeared, changed or left to `build/feed-samples/YYYY-MM-DD.jsonl` (gitignored). The goal is a few weeks of real closure messages, including a storm, to build the rule and the fixtures from. Failed fetches go to `errors.log` there. The first closures to look for: the Afton slide's whole life across layers, and anything that reads "closed" without `all`.

## Firmware constraints

- TLS: the host chains to Amazon Root CA 1 (checked 2026-12-21), not the ISRG root the firmware pins, so a second root is needed (about 1.2 KB of PEM).
- No PSRAM: stream through an ArduinoJson filter, as the NWS alerts do, and keep a small fixed number of matches. `acon` is 158 KB and the feed grows in a bad storm, so test with a much larger response than a quiet day's.
- Fetch after the forecast's TLS client is gone (see "Parse after the TLS client is gone" in CLAUDE.md).
- A refresh already freezes the UI for 7-10 s. Measure what this adds. Poll no faster than every 5 minutes.

## Display

- An amber bar, for example `I-64 CLOSED: rock slide, 8 mi`, with `+1` when there are more.
- **One bar, ranked across sources.** NWS warning (red), NWS watch (amber), then road closures. The bar shows the top item and `+N` counts everything hidden, from any source: a hail warning with two road closures reads `SEVERE THUNDERSTORM WARNING +2`. This is how NWS alerts already work (`pickBanner`).
- **Among road closures:** routes on the `routes` list first, then nearest. The order is stable so the bar does not flicker between polls.
- **One closure, one entry:** both directions of the same road at the same mile marker are one closure, not `+1`.
- **See all of them:** tapping the bar opens a list of everything active, NWS and road. Decided 2026-12-21: the bar is for a glance, and reading the details means standing at the screen anyway. It also fixes today's NWS `+1`, which cannot be expanded, so it can be built before road alerts.
- No beep, and it doesn't wake the screen at night.
- It clears when the incident leaves the feed, and goes away if the data is stale (no good fetch for about three polls).

## Done when

- `core/` has the parser and the radius, route and severity filters, with host tests against a real saved response (no personal location in the fixture), including a large one
- a test shows an incident just outside the radius is dropped, and that `ignore_routes` beats `routes`
- the closure rule is tested on real messages: "all lanes closed" counts, "right shoulder closed" does not
- it is off by default, and `ws-config`, `weather.example.json` and `docs/configuration.md` cover the new keys
- heap figures before and after a fetch are recorded
- CLAUDE.md ("Weather and alerts"), the README and `THIRD_PARTY_NOTICES.md` (the data source and its terms) are updated; the README says it works in Virginia only
