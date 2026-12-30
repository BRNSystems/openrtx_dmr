<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Games

Menu > Games (`CONFIG_GAMES`, default UI with a 160x128 screen): eight small
games, all of them also between two radios over the air (user, 2026-12-30).
Rules and drawings are our own, from common knowledge of the games. The
state is on the heap while the screen is open.

## Keys

2/8/4/6 or the arrows and the knob are the directions, 5 or Enter acts. Esc
pauses; in the pause Enter goes on and Esc leaves. The PTT does nothing on
this screen.

| Game | Keys | Core |
|---|---|---|
| Breakout | left/right held; 5: serve | `game_breakout.h` |
| Pong | up/down held; to 9 points | `game_pong.h` |
| Blocks | left/right, 2 or 5: turn, 8: faster, 0: drop | `game_blocks.h` |
| Snake | directions | `game_snake.h` |
| 2048 | directions | `game_2048.h` |
| Mines | directions, 5: open, 0 or `*`: flag | `game_mines.h` |
| Chess | directions, 5: pick and put; Esc puts back | `chess.h` |
| Four in a row | left/right, 5 or 8: drop | `game_four.h` |

A game is played alone at three levels; chess and four in a row are then
against the computer, or by two players at one radio. Chess has castling, en
passant, stalemate and the draws; a pawn always becomes a queen. The computer
thinks in a thread of its own at a low priority (`game_player.h`), so the
radio goes on receiving. Games that move wait in standby and under the help.

## Between two radios

Both radios are on the same channel, in APRS, M17 or DMR mode, with a callsign
(APRS, M17) or a DMR ID. One chooses the game, then "With a radio (TX)"; the
other "Join a radio game", and Enter when the invitation shows.

Nothing is sent unless the setting `ui.games_radio` (Games > Radio games) is
on; it is off by default, because acknowledgements and repetitions go out
without a key press. `txDisable` and receive-only channels always win. A
packet waits until the channel is quiet; "Channel busy" shows after 2 s.
Leaving the screen tells the other radio and ends all transmissions.

- Chess, four in a row: each move is a message. Colours are drawn by lot.
- Pong: each radio runs its own half. A message goes out only when the ball
  is hit or missed; the ball waits at the far side until the other's arrives.
- The others are races: both get the same seed at the level Normal, and the
  scores are compared at the end. Mines cleared count 10000 less a second
  each, otherwise the open cells.

### Packets (`core/game_session.h`)

Seven bytes of header (version, type and side, game number, sequence number,
acknowledgement), then up to 16 bytes. The host invites every 10 s, 12 times
at most. One message at a time is under way; it is repeated after 5 to 8 s
until acknowledged, 8 times at most, then the game ends with "No answer".
A game's answer carries the acknowledgement if it comes within 400 ms.

### Carriers (`core/game_link.h`)

| Mode | Packet |
|---|---|
| APRS | AX.25 UI frame to `GAMES`, or to the other callsign; the information field is `{{G` and the packet (user-defined data, APRS101 chapter 18) |
| M17 | text message `~G` and the packet in base64, to `ALL` or the callsign |
| DMR | UDP datagram, port 50710, by [IP over DMR](ip-over-dmr.md): the invitation to the channel's contact, then private |

The contents are not encrypted and the station is identified in every packet
by the mode itself.

## Limits

- Not tried between two radios on the air: only by tests with two simulated
  radios, and by playing sent audio back into the emulator (APRS, M17). The
  DMR carrier has been tested only up to the frames handed to the modem.
- The timing assumes answers within a few seconds; a repeater with a long
  hang time makes it slower, since the channel must be quiet.
