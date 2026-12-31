<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# One-time codes

Menu > Tools > More tools > One-time codes (`CONFIG_TOTP`): the six digits that
web services ask for as a second factor, TOTP of RFC 6238 with HMAC-SHA-1,
without a phone.

**The keys lie readable in a file.** Who has the radio, its USB port or a copy
of the flash can read them and make the same codes for ever; the PIN of the radio
does not protect the files. The screen says so each time it is opened, before
anything else. Good for trying it out and for accounts of little worth.

- Keys in `/otp/keys.txt`, one account a line: `name,key[,digits[,period]]`.
  The key in Base32 as the service shows it (spaces and dashes are allowed),
  digits 6 to 8 (6), period 10 to 120 s (30). `#` begins a comment. At most 16
  accounts, names of 19 characters, keys of 64 bytes.
- SHA-256 and SHA-512 accounts and codes by a counter are not supported; few
  services use them.
- A code is shown only for the account chosen with Enter, with the seconds left.
- **Time:** that of the GPS while it has a fix, else the clock of the radio, and
  the screen says which. Services accept about 30 s of error. The time zone
  does not matter.
- The memory with the keys is overwritten when the screen is left.

`core/sha1.h` SHA-1 (FIPS 180-4) and HMAC (RFC 2104), `core/totp.h` the codes
(RFC 4226, RFC 6238), Base32 (RFC 4648) and the file, `ui_totp.c` the screens.
Heap: 1.5 KB while it is open. `tests/unit/totp.cpp` has the vectors of FIPS 180,
RFC 2202, 4226, 4648 and 6238. In the emulator the codes were those of another
program. **Not tested on the radio.**
