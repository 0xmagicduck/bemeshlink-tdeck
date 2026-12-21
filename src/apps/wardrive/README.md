# Wardrive

Maps who hears the T-Deck while you drive or walk, for the coverage model of bemeshlink.app. The device does
what bemeshlink.app's browser client does (`meshinsight/web/js/65-wardrive-live.js` in the server repo),
plus MeshMapper-style node discovery, on its own radio and GPS.

## How a session works

* **Ping**: a flood message `bm <8 hex>` on the hashtag channel `#brumesh-wardrive` (key = first 16 bytes of
  sha256 of the name, no channel slot used). The message carries no position. The device keeps the encrypted
  payload and listens 8 s: every received frame whose payload is identical is an echo. The first hop of its
  path is the repeater that heard us; its SNR is kept only when the echo came straight from it (one hop).
* **Discovery** (on by default): right after, a zero-hop `NODE_DISCOVER_REQ` (repeaters, full keys) and 7 s
  of listening. Each `NODE_DISCOVER_RESP` with our tag gives the repeater's key, the SNR here, the SNR it
  heard us at, and the RSSI.
* **Passive hearings**: frames heard in passing (the last hop of a flood, or a repeater's own advert) are
  kept per repeater (best SNR) and flushed every minute or 100 m as RX items. Frames at -30 dBm or louder
  are ignored (a repeater in the car).
* **Schedule** (`wd::decide`): first ping as soon as the GPS has a fix (HDOP <= 5 and a known time), then
  every `distance` metres (100/150/250/500, default 150), or after `delay` seconds (1/2/5 min, default 2,
  "Jamais" to turn off) if you moved at least 30 m; never less than 30 s apart. A manual ping needs 15 s.
  Nothing goes out within the privacy radius (200/500/1000 m) of the home point saved in the settings.
* **Already measured** ("Éviter les zones déjà mesurées", on by default): an automatic ping due within
  `distance / 2` of a ping this session already sent is skipped (`wd::Covered`, the session's ping positions,
  2000 at most, rebuilt from the trail after a reboot). The scheduler then measures from there, and the timed
  wait starts over; manual pings always go. The live view says "Zone déjà mesurée".
* **Sound** ("Son à chaque ping", on by default): when a ping ends, one rising note per repeater that heard
  it (up to 4), or a single low note when nobody did (`sound::ping_tone`), at the night-mode volume.
* The session survives leaving the screen (`bg_loop`) and a reboot (`wd_run` in settings). The status bar
  shows `WD <pings>` or `WD sans GPS`.
* **Repeaters** (live view, tower button or `R`): every repeater heard this session, most pings first, with
  its best SNR here, the best SNR it heard us at (discovery answers), the last time and the farthest ping it
  heard when its contact has a position (tap: the map there). `Space` or `P` pings from the live view.
* **Summary**: when the session stops, and from the live card afterwards: duration, distance, pings, share
  heard, repeaters, the best one, the upload state, and a QR code to https://bemeshlink.app/#wardrive (also
  in the settings, "Voir la carte sur le téléphone").

## Upload

`POST {api_base}/api/v1/wardrive`, header `X-API-Key: brumesh` (the public key), body
`{"data":[item, ...]}` with at most 50 items: MeshMapper's Custom API format, validated by
`meshinsight/wardrive.py: normalise`. Items:

```json
{"type":"TX","lat":50.846712,"lon":4.352977,"timestamp":1797600001,"altitude":61,"altitude_ref":"msl",
 "contact":"A0A1A2A3","power":"0.158w","radio_freq":"869.618","client":"bemeshlink-tdeck",
 "heard_repeats":"28(7.25),72(null)"}
{"type":"DISC", ...same head..., "repeater_id":"28","public_key":"28333e…","local_snr":6.50,"remote_snr":5.25,"local_rssi":-91}
{"type":"DISC", ...same head..., "repeater_id":null}          // a discovery nobody answered
{"type":"RX",   ...same head..., "heard_repeats":"28(4.75)"}
```

`contact` is the first 4 bytes of our public key; `power` comes from the TX power in dBm; the ping's TX and
DISC items share its time and place, which is how the server groups one discovery (`wardrive.probes`).

Queue: segment files `/wardrive/qNNNNN.jsonl` on SPIFFS, one JSON item per line, at most 50 items or 12 KB
each (one request each). Head and tail indexes live in settings (`wd_qh`, `wd_qt`). A segment is deleted only
after a 2xx answer (or a 400/413/422, which retrying would never fix); 429, 5xx, 401 and no connection keep
it and retry after 15 s, doubling up to 10 min. While driving, the open segment is sent once it holds 10 items
or is a minute old. With "Envoi automatique" off, "Envoyer maintenant" in the settings sends by hand.
At most 24 segments (~290 KB, ~1200 items); RX items stop at two thirds. A torn last line (power cut
mid-write) is skipped when the batch is built.

## Trail file for the map app

`/wardrive/trail.csv`, rewritten at the start of each session, one row per ping (at most 2000, ~110 KB):

```
ts,lat,lon,heard_count,best_snr,speed_kmh,sats
1797600001,50.846712,4.352977,2,7.25,32.4,9
1797600061,50.850091,4.358331,0,,31.0,8
```

* `ts`: UTC epoch seconds of the ping; `lat`, `lon`: degrees, 6 decimals.
* `heard_count`: distinct repeaters that heard the ping (echo or discovery answer); 0 = nobody.
* `best_snr`: best SNR in dB measured here (direct echo or discovery answer); empty when none was measured.
* `speed_kmh`, `sats`: GPS speed (from position deltas between fixes 2 s apart; 0 unless the 15 m odometer
  stepped in the last 20 s, as jitter alone reads a few km/h) and satellites in use at the ping. Columns may be added at the end: a reader
  takes the first five by position.

Append-only during a session; a reader should ignore a last line without a newline.

## Storage budget (SPIFFS)

Queue <= 290 KB, trail <= 110 KB, `/wardrive/session.bin` (counters and per-repeater aggregates, 36 bytes +
48 per repeater, 64 repeaters at most, ~3.1 KB; the previous 0.6 KB layout still loads): about 400 KB at most.
Settings (NVS): `wd_dist`, `wd_every`, `wd_priv`, `wd_disc`, `wd_skip`, `wd_snd`, `wd_auto`, `wd_home`,
`wd_hlat`, `wd_hlon`, `wd_run`, `wd_qh`, `wd_qt`, `wd_up` (items uploaded, all sessions).

## Files

* `wd_core.*`: packet parsing, discovery frames, item encoder, scheduler and covered places, odometer (host tests:
  `tests/test_wardrive_encoder.cpp`, `tests/test_wardrive_scheduler.cpp`).
* `wd_session.*`: the session, queue, upload and trail (no LVGL).
* `wardrive_mesh.h` + `_device.cpp` / `_sim.cpp`: sending pings and discoveries, the GPS fix. The simulator
  twin drives north-east from the Grand-Place at 9 m/s with three repeaters answering; `BML_WD` flags.
* `wardrive.cpp`: the screen (live, results, repeaters, summary, settings, map QR). `scenes.sh`: simulator
  screenshots.
