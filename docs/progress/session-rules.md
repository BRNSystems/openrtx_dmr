<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Working Rules for a New Session

What the user decided about how the MD-UV390 work is done. It was kept in the
memory of the sessions on one PC; this is the copy that travels with the
repository. Start with "Resume here" in
[MDUV380_PROGRESS.md](../../MDUV380_PROGRESS.md), then the task list in
[MDUV380_PLAN.md](../../MDUV380_PLAN.md). `AGENTS.md` holds the code rules.

## Limits

- **Clean room:** never copy, port or paraphrase code of the reference
  projects. Write a spec in `docs/specs/` first. Values (registers, timings)
  may be looked up, with the source cited. See [references.md](../references.md).
- **Libraries:** ask before importing one, with its licence. Approved so far:
  littlefs, mbelib-neo and OP25's D-STAR part.
- **Transmitting:** without asking only on 433.05-434.79 MHz, at the lowest
  power that the SDR hears, in short overs. The user also allowed the tests
  of the digital modes at 169.4375 MHz, 1 mW, after listening. Anything else
  needs approval. Never override `txDisable`.
- **Flashing:** allowed without asking, only the image of this radio, the
  Plus 10 W with the M17 modification (`openrtx_mduv3x0p_mod`). Report what
  was flashed.
- **Pushing:** only when the user asks, to both remotes, never with force.
  Others push to `mduv3x0p` too: fetch first, and merge with `--no-ff` if it
  diverged.
- **Not public:** the history holds files that must not be distributed. Keep
  the repositories private until
  [MDUV380_LICENSING.md](../../MDUV380_LICENSING.md) is dealt with. The user
  wants a public one later: `scripts/public_history.sh` makes the copy for it.
- Session transcripts, codeplugs and settings read from the radio stay out of
  git. So do addresses of the user's network.

## Way of working

- Work on through the plan without stopping for questions. An open choice of
  behaviour becomes a setting, with a sensible default. What is blocked is
  noted with what it waits for, and the next item is taken.
- One branch per feature, merged onto `mduv3x0p` with `--no-ff` once all
  targets build and the tests pass. Commits are split by layer. No PRs.
- One background agent at most, unless the user asks for more. Worktrees only
  for agents that work in parallel; remove them and their build directories
  after the merge.
- After each merge update `MDUV380_PLAN.md`, `MDUV380_PROGRESS.md` and
  `MDUV380_REPORT.md`. Checks for the radio go into `MDUV380_TESTS.md`.
- New settings go at the end of `settings_t`, new strings at the end of every
  language table. Every feature is reachable over the host link.
- Large data (voice prompts, tables) is an optional file on the volume of the
  radio, not part of the firmware. Access to files from a PC is MTP.
- The features of plan items 10c and 10d are approved, off by default.
  Encryption needs a switch in the radio's settings.
- The user has no DMR ID yet: use the test ID 2319999.
- Helpers are committed in `scripts/`, never left in a temporary directory.
- The user gets a short report after each finished step, by Telegram where
  that plugin is set up.
- The last step of the plan is to bring every document up to date.

## Building

Only in the devcontainer image, never with the meson of the host:

```bash
scripts/devcontainer.sh scripts/build_all.sh "$PWD" check
```

It builds all targets, runs the tests and prints `ALL OK`. A check needs
several GB of disk: look at `df -h .` first.

## Still to ask the user

1. Volume: is it loud right after silence, then quieter when turned up from
   the minimum? Then `HR_Cx000::setDacGain` encodes negative gains wrongly.
2. Are other message screens cluttered too (list of modes after New Message,
   rows of the inbox)?
