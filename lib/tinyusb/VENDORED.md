# Vendored copy of TinyUSB
- Upstream: https://github.com/hathach/tinyusb
- Forked at commit: cf4e77aaa (master snapshot, fetched 2026-12)
- Local modifications:
  - src/class/audio/audio_host.c - clamp full-speed isochronous bInterval
    to 1 ms (Shure MV6/MV88 advertise HS-style bInterval=4 while streaming
    every 1 ms frame).
- Do not update from upstream without re-applying/reviewing that patch.
