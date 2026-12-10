---
name: subagent-model-choice
description: Use Haiku 5.5 for mechanical/search subagents; main session is Opus 5.5 medium
metadata:
  node_type: memory
  type: feedback
  originSessionId: d5b79b35-7520-4435-a01c-9119693c1548
  modified: 2026-11-07T01:20:20.065Z
---

The main session runs Opus 5.5 at medium effort. For mechanical subagent work (searches, rg/grep sweeps, file inventories, bulk renames, rote conversions), spawn agents with `model: "haiku"`. Keep Opus for reasoning-heavy work (matching, debugging, architecture).

**Why:** the user asked for it on 2026-11-06, to save cost and time on rote work.

**How to apply:** set `model: "haiku"` on Agent calls whose brief is search, listing or mechanical editing. Leave it unset for debugging, design and decomp matching. See also [[local-build-setup]].
