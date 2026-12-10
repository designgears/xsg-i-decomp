---
name: reporter-data-first
description: "Exhaust a bug reporter's video/log/saves before asking them anything"
metadata:
  node_type: memory
  type: feedback
  originSessionId: b5bae6d5-581d-409e-a5e2-7cd152b2abdd
  modified: 2026-11-26T01:43:53.267Z
---

Don't ask an issue reporter for more info (timestamps, saves) while their attached data hasn't been fully mined. The user said "stop pestering him when you have the data you need".

**Why:** On issue #3 I asked for timestamps, but the answer was already in the attachments. The xsg.log had `post effect not replayable … holding the last frame` at the exact vsync. The overlay in the video shows the VSYNCS counter, so video time maps to log lines.

**How to apply:**
- Download the video with yt-dlp.
- Find the moments that change with per-frame diff scans of the UI regions (ffmpeg rawvideo piped into Python).
- Map the video time to a vsync using the overlay.
- Grep the log at that vsync for `[native]`/`[fx]` warnings.
- Ask the reporter only after all of that comes up empty.
