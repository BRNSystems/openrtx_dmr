<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Copies of a page

Pager networks send a page several times, some seconds to minutes apart, so
that a pager out of reach once still gets it. The list and the inbox showed
each of them.

## Setting
`pocsag_copies`, Settings > POCSAG > Merge copies: Off, 30 s, 2 min
(default), 5 min, 15 min. The time runs from the last copy heard.

## What is a copy
Same RIC, function and kind (POCSAG or FLEX), and the text:

- of the same length, or the shorter one was cut by a codeword that could not
  be read;
- equal, or, where the decoder corrected a bit in either of them, different in
  at most one of 8 characters: three wrong bits and more can be "corrected" to
  something else.

Two texts without a single corrected bit that differ are two pages: the
difference may be a telephone number.

## Which one is kept
The longer text, of equally long ones that with fewer corrected bits. Its text
replaces the one in the list, which keeps the place and the time of the first
copy. Characters are not mixed between copies.

| Copy | List | Inbox, alert, scripts | `pages.csv` |
|---|---|---|---|
| first | new entry | yes | a line |
| with a better text | text replaced, counted | yes, once more | one more line |
| not better | counted | no | no |

The list shows the count as `x3`, the web page too. Ten pages are remembered,
those of the list.
