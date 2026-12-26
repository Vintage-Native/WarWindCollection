# War Wind II netplay compatibility

The target is a LAN match between the native port and the original
`WARWIND2.EXE` 2.0.0.4. The first milestone is an original client hosting and
the port joining over DirectPlay TCP/IP with Classic gameplay rules. Hosting
from the port follows once that direction works.

As of 2026-12-08, two copies of War Wind II Classic can play over the
collection's UDP transport. DirectPlay compatibility with the original game
remains unimplemented. See [Port implementation](#port-implementation)
and [Port-to-port test results](#port-to-port-test-results-2026-12-08).

For the original game, *verified* identifies instructions observed in
`WARWIND2.EXE`. The tables distinguish those findings from hypotheses and
open questions. The port's test results apply only to the sessions listed.

## Live reference session

No session between two original clients has been recorded. The
`checks/ww2/qemu_probe.py` harness runs game routines with stubbed Win32
imports. Testing DirectPlay itself requires the Windows runtime and
a second client on the LAN.

1. Two Windows machines or VMs on one bridged LAN segment. Windows 95/98 needs
   DirectX 6 or later. Windows 10/11 needs the optional "DirectPlay" legacy
   component. Install War Wind II 2.0.0.4 with identical data on both.
2. Record the DirectPlay version on each machine. The transport ports and
   packet format for an original session remain unknown.
3. Record the time of each step in the session.
   1. Host: open multiplayer, which starts the "DreamForge Wizard" property
      sheet. Choose the TCP/IP provider, then *Host* (radio 0x3ec). Leave the
      password empty, enter a game name and a player name.
   2. Joiner: same wizard, choose *Join* (radio 0x3ed). Wait for the session
      list (EnumSessions repeats every second), then pick the session and
      enter a player name.
   3. Both are in the lobby. The host picks a map and seats, and the joiner
      types one chat line.
   4. The host starts. Record the start handshake and the loading barrier.
   5. In the match, each side gives one move order. Record the frame, the
      unit, and the target cell as seen on both screens.
   6. The joiner quits from the game menu. Repeat the session with the host
      quitting to observe host migration.
4. Keep raw `.pcapng` files outside the repository, or under an ignored path.
   Commit only decoded notes.

## Layer map

The table separates calls into the Windows service provider from the
session and message routines in `WARWIND2.EXE`.

| Layer | Original location | What it owns |
|---|---|---|
| Transport | `DPLAYX.dll` TCP/IP service provider | Sockets, enumeration broadcast, guaranteed and datagram delivery |
| DirectPlay session | `0x441000`–`0x443e30` (`IDirectPlay2A` at `0x8d1d24`) | Provider choice, create or join, player creation, roster, receive pump, raw send |
| War Wind II envelope | `0x441550`–`0x4418ce`, `0x443c10`–`0x443d95` | Sequence numbers, resend requests, heartbeat, in-order delivery |
| Lobby messages | Handler `0x462a70`; senders `0x4639a0`, `0x463b40`, `0x463d60`, `0x464450`, `0x464520` | Map and seat setup, chat, launch |
| Start synchronization | Init `0x43ad50`; retransmit `0x43bae0`; handler `0x43af00` | Slot table, shared seed, options, go |
| Lockstep orders | `0x43a640`, `0x43a760`, `0x43a950`, `0x43aa00`, `0x43ab20`, `0x43ac10`; frame `0x46fc10` | Order queues, turn packets, readiness gate, stall drop, desync token |

Regenerate the evidence with
`objdump -d --x86-asm-syntax=intel gamedata/ww2/WARWIND2.EXE` (the addresses are
virtual addresses; the IAT is at `0x8f5000`+). Keep the listing out of Git.

## DirectPlay session layer

| Confidence | Finding | Evidence |
|---|---|---|
| Verified | Imports: `DPLAYX.dll` ordinals 2, 1, 4 at IAT `0x8f5408`, `0x8f540c`, `0x8f5410`. Thunks are `0x4a7942`, `0x4a7936`, and `0x4a793c`. | Import descriptor. |
| Inferred | Ordinals 1, 2, and 4 are `DirectPlayCreate`, `DirectPlayEnumerateA`, and `DirectPlayLobbyCreateA`. | The standard `dplayx` export table, and the argument counts at the call sites `0x441ff7`, `0x443853`, `0x443571`, and `0x4438d2`. |
| Verified | Interface: `DirectPlayCreate(sp, &0x8d1d20, NULL)`, then `QueryInterface({9D460580-A822-11CF-960C-0080C7534E82})`, which is `IID_IDirectPlay2A`, into `0x8d1d24`. | `0x441fef`–`0x442044`; GUID at `0x4b2048`. |
| Verified | **Application GUID `{08A7F360-7055-11D0-826E-0040900030C5}`** at `0x4b2198`. It is copied into `guidApplication` for host `Open`, join `Open`, and `EnumSessions`. The global pointer `0x8d1db0` refers to it. | `0x44272c`–`0x442757`, `0x442b66`, `0x4429e1`, `0x442e17`. |
| Verified | Pseudo-provider `{3E7C8540-1F7F-11D0-826E-0040900030C5}` at `0x4b21a8` is appended to the provider list under resource string `0x2da`. Choosing it skips DirectPlay, sets `0x8d1da4`, and builds a one-player roster with DPID `0x29a`. | `0x443840`, `0x441fc0`, `0x443250`. The meaning (an offline or test mode) is inferred. |
| Verified | Wizard: `PropertySheetA` "DreamForge Wizard" with six pages: `0x441b30` intro, `0x441c50` provider, `0x442190` host/join plus password, `0x442620` host game name, `0x442910` session list, and `0x442ea0` player name. Choices persist under the registry values `NetSetup Provider`, `NetSetup QCreate`, `NetSetup Password`, `NetSetup Game Name`, `NetSetup Player Name`, and `NetSetup MaxBuffer`. | `0x4435e0`–`0x4437a3`; strings at `0x4c2d3c`–`0x4c2da8`. |
| Verified | **Host session**: `DPSESSIONDESC2` with `dwSize` 0x50, **`dwFlags` 0x44** (`DPSESSION_MIGRATEHOST` and `DPSESSION_KEEPALIVE`), `dwMaxPlayers` 0, session name up to 31 chars, and `lpszPassword` set to the wizard password string (up to 15 chars, possibly empty). It is opened with `DPOPEN_CREATE` (2). | `0x4426a2`–`0x44277b`. |
| Verified | Lobby-launched start: `GetConnectionSettings`, then `dwFlags` is forced to 0x44 and `dwMaxPlayers` to 8, followed by `SetConnectionSettings` and `Connect`. | `0x4438c0`–`0x4439ae`. |
| Verified | **Discovery**: a worker thread `0x442df0` calls `EnumSessions(desc{guidApplication, password}, timeout 0, cb 0x441950, listbox, DPENUMSESSIONS_AVAILABLE=1)` every 1000 ms. The callback lists sessions by name and keeps `guidInstance`. | `0x442df0`–`0x442e62`, `0x441950`. |
| Verified | **Join**: `Open(desc{dwFlags 0x44, guidInstance, guidApplication, password}, DPOPEN_JOIN=1)`. Error `0x887700fa` maps to message `0x2e0`. Other errors log `0x2e5`. | `0x44299c`–`0x442aa9`. |
| Verified | **Player creation**: `CreatePlayer(&0x8d1db4, DPNAME{0x10, 0, short=player name (0x34-byte buffer), long="H" if hosting else "P"}, event 0x8d1dac, data NULL, 0, flags 0)`, retried ten times at 25 ms on `0x88770028` and `0x8877003c`. **No player data blob.** The lobby path instead uses `GetPlayerCaps` and `DPCAPS_ISHOST`, then `SetPlayerName`. | `0x442fa3`–`0x443022`; `0x4439ce`–`0x443a95`. |
| Verified | **Host identity** is carried in the DirectPlay long name. The roster marks the first player whose long name starts with `H` as host (`0x8d1db8`), and `0x8d1da0` is set when the local player is that host. On `DPSYS_HOST` (0x101) the new host renames itself to long name `H` with `DPSET_GUARANTEED`. | `0x443226`–`0x443237`, `0x4433a6`–`0x4433be`, `0x4414dd`–`0x44150c`. |
| Verified | **Roster** `0x8d1da0` (0x249 bytes). It holds the count byte `0x8d1dc0`, then 8 records of 0x45 bytes at `0x8d1dc1`: +0 DPID, +4 next expected sequence, +8 short name (0x34 bytes), +0x3c player flags, +0x40 out-of-order queue. `EnumPlayers` runs with flags 8 (local) **then** 0x10 (remote), so **every client lists itself first.** Sequence state survives a refresh. A host change during a match posts window message 0x1606. | `0x443250`–`0x4433df`, `0x443180`. |
| Verified | **Receive pump**: `WaitForSingleObject(event)`, then up to 1024 × `Receive(&from, &to, DPRECEIVE_ALL, buf, &size)`. The buffer grows on `DPERR_BUFFERTOOSMALL`. Application messages are dispatched synchronously with `SendMessageA(hwnd, 0x1600, from, msg+4)`. | `0x441220`–`0x4412f8`, `0x4416f0`. |
| Verified | System messages: 3 creates a player or group (0x1601 or 0x1603), 5 destroys one (0x1602 or 0x1604), 0x31 session lost (0x1605), 0x101 host (rename), and 0x103 a name change (roster refresh). Anything else logs "Unhandled system network message %d". | `0x441370`–`0x441516`. |
| Verified | **Send**: `Send(local, to, dwFlags 0, buf, len)`, so every game message is **non-guaranteed**. It tries three times, sleeping 25 ms on `0x8877010e` or `0x88770096`, and logs `0x887700e6`. `to` 0 is all players. | `0x441850`–`0x4418ca`. |
| Unknown | How the TCP/IP provider frames and delivers non-guaranteed messages. | The call to `Send` establishes the flags only. |
| Verified | Message size limit = min(`DPCAPS.dwMaxBufferSize`, registry `NetSetup MaxBuffer`, default 0x1000). | `0x4420d0`–`0x442131`. |
| Verified | Shutdown: `DestroyPlayer(local)` when the roster is not empty, then `Close` and `Release` of both interfaces. | `0x443450`–`0x4434ab`, `0x4434b0`. |
| Unknown | The DirectPlay protocol version used by an original host. | Needs a live reference session. |

## War Wind II envelope

Every application message is the DirectPlay payload:

| Offset | Size | Field |
|---|---|---|
| 0 | u32 LE | Sequence number. 0 means unsequenced. |
| 4 | u8 | Message type |
| 5 | n | Type-specific payload |

| Confidence | Finding | Evidence |
|---|---|---|
| Verified | One sender-wide counter `0x8d1dbc` starts at 1 and increments for every sequenced message, **whatever the destination**. A 200-entry ring at `0x4db6b0` keeps `{seq, capacity, buffer}` for resends. Entry 200 is the scratch entry for unsequenced sends. | `0x443619`, `0x443c10`–`0x443c96`, `0x443cb0`–`0x443d53`. |
| Verified | Receiver, per sender (`0x441550`): if the sender is not in the roster, drop it when its DPID is in the match-start list `0x4c2c48`, otherwise deliver. Sequence 0 is delivered. The first sequenced message sets the expected value. A match is delivered, the expected value increments, and buffered successors drain. A gap sends type 0x14 `{u32 expected}` and buffers future messages. Old messages are dropped. | `0x44157c`–`0x4416c4`; list filled at `0x43ae3e`. |
| Verified | Envelope control types: 0x13 app terminate (message box, network shutdown, `WM_CLOSE`). 0x14 resend request: the requester gets the stored bytes unchanged, or 0x15 `{u32 seq}` if the entry is gone. 0x16 heartbeat `{u32 last sent seq}`, sent unsequenced: the receiver requests a resend when the payload ≥ its expected value. | `0x4416f0`–`0x4417e9`, `0x4417f0`–`0x441848`, `0x443c30`–`0x443c4c`. |
| Inferred | Because the counter is shared across destinations, a message sent to one player creates a gap for the others. They then request it and receive a copy of a message that was not addressed to them. All game senders found use destination 0 except 0x38 and 0x2d. | Send sites listed below. |

## Game message types

Payload offsets count from envelope offset 5.

| Type | Direction | Payload | Handler / sender | Confidence |
|---|---|---|---|---|
| 0x10 | Host → all | None when the lobby's Play! sends it; the start state 0 retransmission carries the slot table (0x70 bytes, ignored by the match handler) | Lobby exit: the client takes the scenario basename, sets its local side and team, replies 0x45, and ends the lobby dialog with code 8 (`0x462aaf`). The start state 0 retransmits it (`0x43bc7f`). | Verified |
| 0x11 | ? → client | Slot table | Same tail as 0x37 (`0x462cda`). No sender found. | Verified handler, unknown sender |
| 0x12 | All → all | **Turn**: `u32 tick, u8 count, count × {u32 tick, u16 entity, u16 msg, u16 a, u16 b}` | Sender `0x43a950`, handler `0x43afc1` | Verified |
| 0x13–0x16 | Envelope | See above | `0x4416f0` | Verified |
| 0x20, 0x34 | Host → all | Lobby block, 0x3dc bytes from `0x7434b0`: room for 8 seat records of 0x33 bytes at `0x7434f0` (the game uses the first 4; field list in "Lobby block and match start"), title at +0x1d8 (`0x743688`), scenario path at +0x2d8 (`0x743788`) | `0x462c15`; sender `0x463b72` | Verified (corrected 2026-12-08 from seat base `0x743511`) |
| 0x23 | Any → all | Chat text, NUL-terminated | `0x463960` shows it beside the sender's seat; sender `0x463b16` | Verified |
| 0x27 | Host → all | Options, 0x34 bytes from `0x4bbd50`. The client applies +0x14 speed, +0x18 `0x4bbd68`, +0x2c alternate resources, +0x30 friendly fire, then calls `0x419b10`. | `0x43b035` | Verified |
| 0x28, 0x29 | Any → all | Save or load path (0x104 bytes) | Networked save `0x43b0d8` (WARSAV kind 2), load `0x43b1d4` | Verified |
| 0x2c, 0x2f | — | None | End or exit screens (`0x43b240`, `0x43b2eb`) | Verified handler, meaning inferred |
| 0x2d | Any → one | `u8 n, text` | In-game notice `0x479190`; senders `0x4796d0` (sequenced), `0x47973f` (unsequenced) | Inferred meaning |
| 0x2e | Host → all | `u32` seed `0x4c5e80` (host `rand()`) | `0x43b289` | Verified |
| 0x30, 0x31 | Leaver → all | `u16 side` (0x30 non-host, 0x31 host) | `0x43b359`, `0x43b3b4` → `0x4659e0`; sender `0x419883` | Verified |
| 0x32 | All → all | `u8 side`, every 250 ms until loaded | Host tallies at `0x43b3fb` | Verified |
| 0x37 | Host → all | Slot table 0x70 bytes | `0x462ca8`; sender `0x4639cf` | Verified |
| 0x38 | Host → one | None | Client `EndDialog(2)` (`0x462d11`); senders `0x464450`, `0x464520` | Verified; "remove from lobby" inferred |
| 0x39 | Any → all | None | Clears `0x4c6040` | Verified |
| 0x40–0x44 | Host ↔ all | Start handshake, below | `0x43b48c`–`0x43b8d0` | Verified |
| 0x45 | Client → all | None | `0x43b8d1` (only in state 0) | Verified; possibly dead for a host already in state 1 |
| 0x46 | Client → all | `u8 side` | `0x462d2c` | Verified |
| 0x47, 0x48 | Host → all | None | Set or clear `0x4c5b88` before each 0x34 or 0x37 | Verified |
| 0x50 | Host → all | None | Everyone loaded: `0x43b9e9` | Verified |

### Slot table `0x8ea660` (8 × 14 bytes, game uses the first 4)

| Offset | Field | Evidence |
|---|---|---|
| +0 | u8 control kind. The host builds it at lobby close: 8 is the host's own seat, 0x10 a remote human, 1 a computer, 2 closed (also for an invalid open seat, 0xfe). Bits 0x18 mean human. | `0x464b28`–`0x464b98`, `0x43b374` |
| +1 | u32 DPID used in the match (−1 when not human). `0x43bab0` maps a sender DPID to a slot by scanning only the first 4 records. | `0x464b50`, `0x43bab0` |
| +5 | u32 last turn tick received from that slot | `0x43aa00` |
| +9 | u8 race chosen in the lobby race combo (corrected from "team", then "faction choice", on 2026-12-08: teams live in lobby seat +0x32). Values 0–3, at most two seats per race, otherwise 4. | `0x463760`–`0x4637cc` |
| +10 | u32 lobby participant: DPID, 0xfd Computer, 0xfe Open, 0xff Closed (corrected 2026-12-08 from the lobby's seat combo item data) | `0x464b32`, `0x43ab8f`, lobby `0x463b90` |

The local side is `0x4b7a70 = slot index + 1`, and the local order slot is
`0x4db680 = slot index`. Both are set from the record whose +1 DPID is the
client's own (`0x43b4d0`, `0x43b896`, `0x43bdfb`). In the 0x10 lobby-exit
handler, a record with +0 == 8 also matches. That path needs a live check.

### Start handshake (state `0x4c2728`)

`0x43ad50` resets the turn state. On a host with other players, it sets state 1
and the seed `0x4c5e80 = rand()`. The window procedure `0x43bae0` resends the
current state's message every 1000 ms on message 0x1401 (`0x43bc21`: when
now > last + 100, last = now + 1000; state 0 resends 0x10, 1 → 0x40, 2 → 0x41,
3 → 0x2e, 4 → 0x42, 5 → 0x27, 6 → 0x43, 7 → 0x44). Every handshake send goes
through `0x462a30`, which follows the sequenced message with a 0x16 heartbeat
to the same destination. A host alone (roster count 1) skips straight to
state 0xa with its flags set.

| State | Host sends | Client reply | Client state after |
|---|---|---|---|
| 1 | 0x40 slot table (client copies it and sets its side) | 0x41 | 2 |
| 3 | 0x2e seed | 0x42 | 4 |
| 5 | 0x27 options | 0x43 | 6 |
| 7 | 0x44 go | (starts with `0x479790`) | 0xa |

The host advances once the per-seat acknowledgement flags `0x4c2740`–`0x4c274c`
are all set. A seat counts as acknowledged when the sender's DPID matches +1,
when the seat is local, or when +10 is 0xff or 0xfd. Then the live frame holds
at a loading barrier. Each client sends 0x32 with its side every 250 ms. When
sides 1–4 are flagged (`0x4c2730`–`0x4c273c`), the host sends 0x50 and the
match runs (`0x46fc26`–`0x46fc7e`, `0x43b3fb`, `0x43b9e9`).

Absent sides (verified 2026-12-08): `0x477431`, at the end of the map load,
clears the four loaded flags and then sets them for the local side and for
every seat whose +10 is 0xff or 0xfd, before sending its own 0x32. With a
roster of one it sets `0x4c2780` directly. The stall drop `0x43ac10` also
marks a dropped seat as loaded while `0x4c2780` is clear, and sends 0x50
when `0x4c2730`–`0x4c2740` are all set. That range includes ack flag 0
(`0x4c2740`), a quirk the port keeps.

### Lockstep

| Confidence | Finding | Evidence |
|---|---|---|
| Verified | A local order with immediate flag 0 (`0x4c2754` = 0 in network play) goes to `0x43a640(local slot, 0x8ea6e0 + 2, entity, msg, a, b)`. It enters that slot's queue and the outgoing record array `0x8ea6e5` (count byte `0x8ea6e4`). The pool `0x4d7078` holds 1280 × 12 bytes, with heads `0x4d4048` and tails `0x4d4020` for 8 slots and next links `0x4dac80`. | `0x43c060`–`0x43c095`, `0x43a640`–`0x43a6ff`, `0x43aac0` |
| Verified | Turn send `0x43a950`, once per frame: tick += 2, then the own slot is marked, the packet `{tick (T+2), count, records}` is sent as type 0x12 to all, the tick is set to T+1, and the count is cleared. The count is a **u8**. | `0x43a950`–`0x43a9ea` |
| Verified | Receipt of 0x12 `0x43afc1` (skipped once the local player is out, `0x4c6180`): slot = `0x43bab0(from)`. Every record is enqueued, then `0x43aa00(slot, packet tick, 0)` accepts the tick only when it is last + 1 and otherwise sends a heartbeat. **A DPID that is not in the table gives slot −1, which is not checked.** `0x43a640` then writes the queue arrays at index −1. | `0x43afc1`–`0x43b022`, `0x43aa00`–`0x43aaae` |
| Verified | Readiness gate `0x43ab20`: run a frame only when the minimum last tick over active seats (`0x8ea6d4`; seats with +10 of 0xff, 0xfe, or 0xfd excluded) is ≥ the current tick `0x8ea6e0`. | `0x43ab20`, `0x43aa5e`–`0x43aaae` |
| Verified | Gated frame (`0x46fcf2`–`0x46fd94`): **`srand(0x8ea6e0 + 0x4c5e80)`** (`0x4a7960` is the CRT `srand`), then dispatch `0x43a760`, then an optional 0xa3 order, then a **0xf7 order for entity 0 with a = word `0x4c6110`, b = word `0x4c6114`**, and finally the simulation `0x46ccd0`. | Listed addresses |
| Verified | Dispatch `0x43a760` walks slots 0–3 in order. (Corrected 2026-12-08: a seat with +10 of 0xff, 0xfe, or 0xfd skips only the late-order warning; its orders still run. Computer seats' orders, sent by the host, depend on this.) Within a slot it follows queue order and runs records whose tick ≤ the current tick. An older nonzero tick logs "Something weird with the ToDo list…" but still runs. Message 0xf7 compares a and b with the local words and reports error `0x8000047f` on mismatch. Anything else goes to `0x43c030(1, entity, msg, a, b)`. | `0x43a760`–`0x43a8db` |
| Verified | No static writer of `0x4c6110` or `0x4c6114` was found. Their `.data` initial values are 1 and 0. `0x43a3e0` rewrites queued 0xf7 records after a network state load. | Absolute and indexed searches; `0x43a3e0` |
| Unknown | What the 0xf7 words hold at runtime, and therefore what the desync check catches. | Needs a runtime read. |
| Verified | Frame pacing (`0x46fc10`): the gated simulation runs at most once per pass, and a turn is sent when now ≥ the next frame time and the frame has been simulated. Next frame = now + 0x3e ms. When the gate fails at frame time, the stall counter c (`0x4c5e84`) drives: c ≥ 0x20 shows notice `0x8001025f` and calls `0x43ac10(c / 0x50)` when c % 0x50 == 0; 8 ≤ c < 0x20 calls `0x43ac10(0)`; then c++. A simulated frame resets c to 0. | `0x46fc10`–`0x46ff60` |
| Verified | Stall handling `0x43ac10(arg)`: for each active seat at the minimum tick, limit = 40 when the minimum is 0, else 10. When limit == arg and the local client hosts, that seat is dropped: notice `0x8000042d`, the loaded-flag update above, `0x43ab50` (`DestroyPlayer` for a non-local seat, roster refresh, +10 = 0xff, player flags \|4 &~1, minimum recomputed), and `0x4c5e84` = 1. Otherwise the seat gets a heartbeat. With 62 ms frames, arg 10 is reached after about 50 s of stall and arg 40 after about 200 s. | `0x43ac10`–`0x43ad1a`, `0x43ab50` |
| Verified | Player left `0x4659e0(side, quit)`. For the local side it sets `0x4c6180`. For a human side it calls `0x43ab50(side−1)`. When quit is set, the host becomes the DPID at **roster** index p−1, where p is the first side with flag 1. Because each roster lists the local player first, this index can name a different machine on each client. | `0x4659e0`–`0x465af5` |

## Audit of the port

This table describes the port as audited on 2026-12-07, before the netplay
implementation. The new session (`source/ww2/core/netplay/`) replaces these paths
for match play: slots come from the sender DPID, the 0x12 header matches the
original, the gate and per-frame reseed follow `0x43ab20` and `0x46fc10`, and
0xf7 is emitted and checked. The older `enable_multiplayer`,
`receive_turn_packet` and `step_lockstep_frame` helpers (`world.hpp:1336`–`1339`)
remain unused.

| Question | Original | Port | Assessment |
|---|---|---|---|
| Slot range | Queue arrays hold 8 slots, but dispatch, the gate, the minimum, and the DPID-to-slot lookup use only slots 0–3. The slot table has 8 records, the roster 8. | `enqueue` accepts 0–7 and `take_due_orders` drains 0–3 (`source/ww2/core/world.cpp:47`, `:65`). | Matches the original. Keep both ranges. |
| Slot identity | Derived from the sender DPID through slot table +1. Slot = side − 1. | `receive_turn_packet` trusts a slot byte inside the packet (`source/ww2/core/cheats.cpp:232`). | Mismatch. An original client sends no slot byte. |
| Turn packet | Type 0x12 inside the sequenced envelope: `u32 tick, u8 count, 12-byte records`. | `WW2N`, u8 slot, u32 tick, u32 checksum, u16 count, then the same 12-byte records (`cheats.cpp:146`). | The record layout matches. The header must change for compatibility, and `WW2N` stays port-only. |
| Lookahead | tick + 2 for local orders, and the packet tick is T+2. | `post` schedules at tick + 2 (`source/ww2/core/post.cpp:13`). | Matches for orders. The packet tick semantics differ. |
| Readiness | Minimum last tick ≥ current. Per-slot ticks must advance by exactly 1. | `LockstepSession::is_ready` needs a record for exactly this tick from every active slot (`source/ww2/core/world.hpp:439`). | Different rule. It cannot consume original packets as they are. |
| Desync check | The per-frame 0xf7 order compares two words. There is no world hash on the wire. | `world_checksum` is an FNV-1a hash over raw entity bytes, occupants, and the RNG seed (`cheats.cpp:187`). The port does not special-case 0xf7. | The raw entity bytes include per-perspective selection bits (`+0x56` bits 1 and 4 via `deselect`/`select_add`, `source/ww2/core/orders.cpp:115`, `:144`; `post.cpp:120`). Two correct clients would therefore report a desync. Keep the hash for port-to-port debugging over simulation fields only. Emit and check 0xf7 like the original. |
| RNG | `srand(tick + shared seed)` before every gated frame. The seed comes from the host through 0x2e. | `enable_multiplayer` seeds `CRand` once (`cheats.cpp:203`). `warsav.cpp:560` already models `seed + tick` on load. | Mismatch. Reseed every frame. |
| Late orders | Warn and still execute. | Execute without a warning. | Behavior matches. The diagnostic is missing. |
| Drop and host migration | `0x43ab50` and `0x4659e0` as above. | `drop_network_slot` and `player_defeat` (`post.cpp:258`–`295`) mirror the flag updates, the minimum-tick recompute, and the roster-index host quirk. | Matches the game state. The network side effects (`DestroyPlayer`, roster refresh) are absent, as expected without a transport. |
| Global names | Roster at `0x8d1dc1` has a 0x45-byte stride with 8 entries, local first. Seat ticks at `0x8ea665` have a 14-byte stride. | `network_player_ids_8d1dc1` and `network_slot_ticks_8ea665` are contiguous `std::array<…,4>` (`world.hpp:631`–`633`). | Acceptable as a model. A wire codec must use the real layouts. |
| Entry points | Driven every frame from `0x46fc10`. | `enable_multiplayer`, `flush_outgoing_turn`, `receive_turn_packet`, and `step_lockstep_frame` have no callers. No check exercises them. | Confirmed. `checks/ww2/` only covers the single-player value of `0x4c2754`. |
| Enhanced orders | — | `source/ww2/core/enhanced/enhanced_orders.hpp:79` and `:299` call `place_cargo` and `pick_up_item` directly, bypassing `post`. | Keep Enhanced out of mixed play. Classic only. |

## Lobby block and match start (verified 2026-12-08)

| Confidence | Finding | Evidence |
|---|---|---|
| Verified | Lobby LVL loader `0x464180`: the basename after the last `\` goes to `0x743788`; the 0x100 bytes at file offset 0x4a go to `0x743688`; the low bytes of the next two dwords go to `0x7434b0` and `0x7434b1`. Framed stance, production and type arrays fill seats +0x31, +0x30 and +0x21 for 4 seats. Seat names are "Player %d", seat +0x22 = 0, and slot +10 = 0xff for the 4 slots. It then calls `0x464cf0(1)` (leaders), `0x465290` (clears entities), and, unless the file is a saved game, the team presets `0x464fd0`. | `0x464180`–`0x464530` |
| Verified | Team presets `0x464fd0`, seat +0x32 for seats 0–3: CHAOSBLD 1,2,1,2; KINGMNTN 1,2,2,2; ANCHLAKE 1,1,2,2; 3RIVTEAM 1,2,2,1; MINLET 1,1,2,2; ROUNDUP 1,1,2,2; INLT3ON1 1,1,1,2; 1OFEACH 1,2,2,1; BORDWAR 1,1,2,2; BORDOUT 1,1,2,0; any other map 0,0,0,0. The name is upper-cased by subtracting 0x20 from bytes ≥ `a` (signed compare). | `0x464fd0` |
| Verified | Alliance masks `0x464e20`: seat i has bit j when i == j, or when team j == team i and team i ≠ 0. | `0x464e20` |
| Inferred | Seat type +0x21: bit 0 = human allowed, bit 1 = computer allowed. INLT3ON1 seat 3 has type 2 (computer only). | Map data |
| Verified | Slot table build `0x464b28` (8 records, by participant +10): 0xfd → player −1, kind 1; 0xfe (Open, nobody joined) → message `0x80000427` ("Invalid OPEN player slot detected, slot %d will be closed"), then treated as closed; 0xff (Closed) → player −1, kind 2; otherwise player = participant, kind 8 if it is the local DPID (local side = i + 1), else 0x10. | `0x464b28`–`0x464b98` |
| Verified | Match start order: `0x476041` seeds and calls `0x479790` (seat copy and `0x474ea0(0)`), then `0x476261` loads the map through `0x485d60`, whose `0x484cc0` reloads all 12 player records (`0x8ee7c0`). The `0x479790` writes are therefore superseded. After the load: `0x464cf0(1)`; the local side and `0x4b7a78` from the slot table; `0x47bb70(0..11)`; `0x47bbc0(0, 1, 1, 0)`; `0x474ea0(1)` (it ignores its argument); and for sides 1–4 with flag 2 and no leader, message `0x80000435`. `0x4773d8` then sets every seat's faction to the local seat's faction and, if it is nonzero, sets P(local)+0x32e \|= 8. | `0x476041`–`0x4773e0` |
| Verified | State that legitimately differs between machines: entity +0x56 bit 31 (this machine issues orders for the entity: its own side, plus computer sides on the host through `0x8d1da0`; standing orders and the AI only post orders for such entities, so computer players run on the host and their orders travel in its 0x12 turns), entity +0x52 (sprite, re-picked by `create_unit` when the owner has player flag 8), and player +0x32e bits 0x20 and 0x08. | `0x474f31`, `0x477417`, create_unit |
| Verified | After the local player is defeated (`0x4c6180`), received 0x12 turns are ignored (`0x43afc1`), so the defeated machine's world diverges from the others. The port keeps this. | `0x43afc1` |

## Port implementation

| Part | Location | Notes |
|---|---|---|
| Envelope, codecs, transport interface | `source/ww2/core/netplay/protocol.*` | `Messenger` mirrors `0x443c10`, `0x443d60`, `0x441550`, `0x4417f0`: shared counter from 1, 200-entry history plus scratch entry, per-sender expected value and buffer, 0x14/0x15/0x16. No send when the roster count is 1. |
| Lobby block, presets, slot table | `source/ww2/core/netplay/lobby.*` | `load_lobby_block` (`0x464180`), `apply_team_presets`, `compute_alliance_masks`, `build_slot_table` (`0x464b28`). `assign_lobby_seats` remains only for the headless `--net-frames` path; on screen the ported lobby assigns seats. |
| Lobby dialog 607 | `source/ww2/core/netplay/lobby_dialog.*`, `dialog.*` | Port of `0x463b90`: map list, Show Me filters, seats, alliances, races, chat, Play!. `source/ww2/sdl3/dialog_view.*` draws the templates. |
| Setup wizard 500–505 | `source/ww2/core/netplay/wizard.*` | Property-sheet model and the six page procedures, below. |
| Multiplayer screen | `source/ww2/sdl3/netplay_ui.*` | Main-menu action 0 opens it. Wizard frame, message boxes, lobby, then `start_netplay`. |
| Session | `source/ww2/core/netplay/session.*` | Handshake states 0–0xa, loading barrier, gate, accept, dispatch, turn send, stall and drop, the 0xf7 check against `.data` values 1 and 0. |
| Post-load setup | `source/ww2/core/netplay/match_start.cpp` | `MovementWorld::start_network_match`, the post-load order listed above. |
| Loopback hub | `source/ww2/core/netplay/loopback.*` | In-process transport with seeded loss and one-poll delay, for `--net-selftest`. |
| UDP transport | `source/ww2/sdl3/net_udp.*` | Port-only, POSIX sockets. Datagrams `"W2NP" u8 kind`: JOIN 1, WELCOME 2, ROSTER 3, DATA 4 (`u32 to, u32 from`, payload), PING 5, BYE 6, and for the wizard ENUM 7, SESSION 8 (`u32 instance, u8 password required, name`), OPEN 9 (`u32 instance, password`), OPENED 10 (`u32 instance, u8 status`). Session port 47700; enumeration goes to the broadcast address and 127.0.0.1. The host relays traffic. Keepalive every 1 s, timeout 10 s; JOIN repeats every 250 ms. DPIDs start at 0x29b. |
| Command line and engine hooks | `source/ww2/sdl3/netplay_cli.*`, `main.cpp`, `hud_and_menus.cpp` | `--net-host`, `--net-join`, `--net-frames` (headless), `--net-selftest`. In a graphical match the main loop calls `netplay_idle`, which runs `0x46fc10` instead of the timed single-player step. Classic only; `--enhanced` is rejected. |

Port policies, not original behavior:

- The host resends the lobby block (0x34) and slot table (0x37) every 1000 ms
  while in the lobby. Without it, a lost first sequenced message is never
  recovered, because the receiver adopts the first sequence number it sees
  (`0x441550`). In the original the lobby dialog keeps sending traffic.
- `sync_hash` hashes the world for comparing machines and skips the
  per-machine fields listed above. It is not on the wire.

## Multiplayer UI port (2026-12-08)

Main-menu action 0 plays click sound `0x800203e2`, stops the music and opens
the wizard. The pages and their decoded jump tables (verified from the
disassembly):

| Dialog | Procedure | Behavior |
|---|---|---|
| 500 | `0x441b30` | INIT translates `#N` texts. SETACTIVE posts NEXT. |
| 501 provider | `0x441c50` | INIT lists providers with item data. SETACTIVE selects the registry value `NetSetup Provider`. Double-click presses NEXT. WIZNEXT: no selection → box(2, 0x2e3); item data 0 → box(2, 0x2e2); otherwise `0x441fc0`. No QUERYCANCEL handler. |
| — | `0x441fc0` | Shuts down (`0x4434b0`). The pseudo GUID selects Single Player. DirectPlayCreate failure → box(2, 0x2e1); QueryInterface failure → box(2, 0x2ff); GetCaps failure (`0x4420d0`) releases silently. |
| 502 create/connect | `0x442190` | Skipped for Single Player (host = 1). Password limited to 16, kept in `NetSetup Password`. Radios 0x3ec/0x3ed with hint 0x2de/0x2df. |
| 503 game name | `0x442620` | Host only. Name limit 0x20. Empty → box(0, 0x2dc). Open(CREATE, 0x44) failure → box(1, 0x2e4) and press BACK. |
| 504 session list | `0x442910` | Client only. Enumeration thread: EnumSessions, then Sleep(1000). Callback `0x441950` adds new names with FINDSTRINGEXACT and selects item 0. WIZNEXT: Open(JOIN); UNAVAILABLE `0x887700fa` → box(0, 0x2e0), else box(1, 0x2e5). |
| 505 player name | `0x442ea0` | Name limit 0x14. Empty → box(0, 0x2dc). CreatePlayer with long name "H" (host) or "P", retried 10 times with Sleep(25) on `0x88770028` and `0x8877003c`; failure → box(2, 0x2e6) and press CANCEL. |

QUERYCANCEL on 502–505 runs `0x441ae0`. `#N` translation `0x4418e0` reads
the control text (10 chars) and replaces it with RES.000 string `0x2cc + N`.

Message box `0x4486a0` (level, caption, suffix, buttons, ends the game on):
0 "Informational message", none, OK, never; 1 "Warning message",
"Continue game?", Yes/No, No; 2 "An ERROR has occurred", "Abort game?",
Yes/No, Yes; 3 "A TERMINAL ERROR has occurred", "The game will be
terminated.", OK, always. Ending runs `0x4434b0` and exits.

Port-specific or inferred:

- The DirectPlay calls map to `net::SessionService` over the port's UDP
  kinds 7–10. The provider list shows one entry, "LAN (UDP) Connection".
- The `NetSetup *` registry values are stored in the preferences file.
- Wizard bitmap colors (verified code path, inferred GDI matching):
  `0x443ad0` builds a 236-entry logical palette from `0x8cd4a8` (entries
  10–245 of the game palette at `0x8cd480`), selects and realizes it on the
  main window's DC, and calls CreateDIBitmap with `DIB_RGB_COLORS`. The port
  maps each WIZ1 color to the nearest of those entries in the main-menu
  palette (least squared RGB distance).
- Message box `0x4486a0` (wrapper `0x448680`): a level outside 0–3 becomes
  3. The final text is also written with fprintf to the CRT stream at
  `0x4d11f0`, followed by "\n"; the port writes it to stderr. Around
  MessageBoxA the game leaves DirectDraw exclusive mode and afterwards sends
  the current screen WM_ACTIVATEAPP(0) to restore lost surfaces; the port
  has no counterpart.
- Inferred, not compared with the original on screen: the property-sheet
  frame and button positions, the message-box layout and icons, and
  cursors. DWL_MSGRESULT is reset to 0 before each notification, as Wine's
  DefDlgProc does.
- PSM_PRESSBUTTON is queued rather than sent synchronously; the outcome is
  the same in every path found.
- The dialogs use the game font. It is wider than MS Sans Serif, so long
  texts are clipped and some labels wrap.

## Port-to-port test results (2026-12-08)

| Check | Result |
|---|---|
| `--net-selftest`, MELEE.LVL with computer seats, 3% loss, 10% delay, 240 frames | Hashes equal on every frame; each side's scripted leader move arrives on both machines |
| `--net-selftest`, 3RIVERS.LVL, 15% loss, 30% delay, 160 frames | Same |
| `scripts/ww2/netplay-loopback.sh BORDWAR.LVL 300` (two processes, UDP localhost) | PASS, both report hash `4ceb90a4` |
| `scripts/ww2/netplay-loopback.sh MELEE.LVL 200 --net-computers` | PASS, hash `3acd60ad` |
| Two graphical instances (dummy video driver), BORDWAR.LVL | Both finish the handshake, load as sides 1 and 2, and run lockstep frames |
| `--net-selftest` wizard part (UDP port 47791) | Single Player, empty-name info box, wrong password (0x2e0 box), Back, then host and join through all pages, the lobby and the handshake: sides 1 and 2 |
| After the UI port: `netplay-loopback.sh BORDWAR.LVL 300`, `MELEE.LVL 300 --net-computers` | PASS, hashes `73bb4ffb` and `d4914b65` |
| Two windowed instances driven by hand from the main menu | Host creates "LAN Test"; the guest lists and joins it; map choice, seats and chat reach the guest; Play! starts both on different sides |
| Earlier sweep of all 31 network maps, 600 frames, 3% loss | 30 stay in sync. INLT3ON1 diverges only after a player is defeated, which is expected |

None of these compare against original instances.

## Proposed compatibility check

The first test would use an original 2.0.0.4 host and a minimal client
that joins the lobby, exchanges a chat line and leaves before gameplay.
This is a proposed test. The current UDP implementation only connects
copies of the port.

The following observations would establish whether the lobby exchange works.

1. The probe lists the host's session under the game name entered in the
   wizard, with application GUID `{08A7F360-7055-11D0-826E-0040900030C5}` and
   flags including 0x44.
2. After the join, the host's lobby shows the probe's player name and no error
   dialog appears.
3. The probe decodes the host's lobby traffic: 0x47/0x48, then a 0x34 block
   whose path at +0x2d8 names the map selected on the host, and a 0x37 slot
   table. After the host seats the probe, +10 of that seat equals the probe's
   DPID.
4. The probe's chat line appears beside its seat on the host (this proves that
   sequence numbering starts at 1 and that the envelope is accepted).
5. For 60 s, the probe's expected sequence tracks the host's 0x16 heartbeat
   values and no 0x14 resend loop occurs.
6. The probe leaves. The host lobby removes the player without an error dialog.

Also add a byte-level unit test of the envelope and the 0x12/0x34/0x37 codecs,
using fixtures built from the offsets above. Once the probe passes, add a
start-handshake step: reply 0x41/0x42/0x43, apply the seed and options, and
check that the original host reaches state 0xa.

## Still needs a live test

- Everything in the transport row: ports, UDP versus TCP for non-guaranteed
  sends, the DirectPlay protocol version, and keep-alive timing.
- Whether an empty password string makes the session password-protected.
- The exact lobby sequence (when 0x10, 0x45, 0x46, and 0x47/0x48 occur), the
  rest of the 0x34 block, and the meaning of slot +0 == 8 on clients.
- The runtime values of the 0xf7 words `0x4c6110` and `0x4c6114`.
- One move order from each side: the 0x12 records on the wire and the frame
  on which each screen shows the move.
- Disconnect: 0x30 or 0x31, `DPSYS_DESTROYPLAYERORGROUP`, and host migration
  with the roster-index quirk.

Of these, only the War Wind II routines (envelope, slot lookup, dispatch, gate)
could be checked sooner under the QEMU harness, by calling them directly with
stubbed DirectPlay imports.
