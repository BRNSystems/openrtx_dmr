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
| Snake | directions | `game_snake.h`, by radio `game_duel.h` |
| 2048 | directions | `game_2048.h` |
| Mines | directions, 5: open, 0 or `*`: flag | `game_mines.h` |
| Chess | directions, 5: pick and put; Esc puts back | `chess.h` |
| Four in a row | left/right, 5 or 8: drop | `game_four.h` |

A game is played alone at three levels; chess and four in a row are then
against the computer, or by two players at one radio. Chess has castling, en
passant, stalemate and the draws; a pawn always becomes a queen. The computer
thinks in a thread of its own at a low priority (`game_player.h`), so the
radio goes on receiving. Games that move wait in standby and under the help.

## Gameplay

Easy, Normal and Hard change only what each game says below. There are no
saved high scores.

- **Breakout**: the paddle sends the ball into a wall of 5 rows of 10 bricks.
  5 serves. A brick gives 5 points in the top row down to 1 in the bottom
  one. The further from the middle of the paddle the ball lands, the flatter
  it leaves. Three balls; a cleared wall is replaced by a new one, a little
  faster. Level: speed of the ball.
- **Pong**: the player is on the left. The ball gets faster with each hit, and
  the place on the paddle sets its angle. Who misses gives a point; 9 points
  win. Level: how fast the computer's paddle follows.
- **Blocks**: pieces of four cells fall into a field of 10 by 18. A full row
  vanishes. Points: 1 a piece, and 10, 40, 90 or 160 for one to four rows at
  once. Faster after every 10 rows; the next piece is shown at the side. Ends
  when a new piece has no room. Level: Normal starts 3, Hard 6 speeds up.
- **Snake**: each red cell eaten is a point and makes the snake longer; faster
  every 10 points. The edge or the own body ends it. Level: speed.
- **2048**: all numbers slide one way; two equal ones become their sum, which
  is added to the score, and a new 2 (one time in ten a 4) appears. Ends when
  nothing can slide. It has no levels: the three are the same.
- **Mines**: 12 by 8 cells. An open cell shows how many of its neighbours are
  mines; cells without any open their surroundings. The first cell and those
  around it are always free. Won when all cells but the mines are open. Level:
  10, 15 or 20 mines.
- **Chess**: the usual rules. 5 picks a piece (cyan), 5 on another square
  moves it; a move that is not allowed does nothing and drops the piece. The
  last move is green and written at the top. A draw is also given for the
  same position three times, 50 moves each without a capture or a pawn move,
  and too few pieces. Level: the computer looks 1, 2 or 3 half-moves ahead,
  and on through captures.
- **Four in a row**: stones fall to the bottom of 7 columns of 6; four in a
  line, also a slanted one, win. Yellow begins. Level: how far the computer
  looks ahead.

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
- Snake: two snakes on one field after the same food, in rounds
  (`core/game_duel.h`). See below.
- Blocks: each has a field of its own; the rows one clears come up from below
  on the other's. See below.
- Breakout, 2048 and Mines are races: both get the same seed at the level Normal, and the
  scores are compared at the end. Mines cleared count 10000 less a second
  each, otherwise the open cells.

### Snake with a radio (user, 2026-12-30)

The own snake is green with a yellow head, the other one magenta with a white
head. They start at opposite sides. A round:

1. "Steer": the player steers the next 8 cells, 225 ms each. They show in
   dark green; both snakes still stand. Without a key it goes straight on.
2. "Wait": the radios exchange the ways, one after the other. The other's way
   is not shown before the own one is fixed.
3. "Run": both snakes run the 8 cells at the same time, 100 ms each.

A snake dies at the edge, on itself and on the other snake; the one left wins.
If both die at the same cell (head on, too) the one that ate more wins, else it
is a draw. Only one food lies there; who reaches it first grows and gets the
point. Both radios work out each round from the same rules, seed and ways, so
they never disagree. The rounds are there because a packet takes about a
second: steering against a snake seen that late would give two different games.

### Blocks with a radio (user, 2026-12-30)

As many rows as one clears come up from below on the other's field, grey and
with one free column. They wait for the piece that falls there to land; a red
bar at the left shows how many are coming. They can be cleared like others, and
then go back. Rows cleared while a message is under way are sent together
with the next. Who has no room left loses; if both were full before they
heard of each other, the points decide. Esc does not stop this game, since the
other's goes on.

### An example

Radio A and radio B are on the same channel, both with Radio games on.

1. A: Games > Chess > With a radio. A sends "chess, seed 0x5A17.." to all
   and shows "Calling others here, 1 of 12".
2. B: Games > Join a radio game. B only listens, then shows "Chess from A".
3. B: Enter. B answers "I join game n" to A alone. A acknowledges it; from now
   on both ignore other stations, and a third radio is not let in.
4. Both start from the same seed, which also says who is white. White moves;
   the radio sends "move 1, e2 to e4". B checks it by the rules, plays it,
   beeps and shows "You".
5. If B did not hear it, A sends it again until B's answer or
   acknowledgement arrives. A repeated move has the same number and is
   played once.

The radios never send their whole board: both compute it from the moves. A
move that does not fit ends the game with "Not understood". In Pong the
flight of the ball is computed on both sides, and the ball rests at the far
edge while the other radio's packet is awaited, so the pace of the channel
costs time but no points. In a race each plays alone, sees nothing of the
other until both have finished, then both scores. In Mines the field depends
a little on the first cell opened.

### Packets (`core/game_session.h`)

Seven bytes of header (version 2, type and side, game number, sequence number,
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
