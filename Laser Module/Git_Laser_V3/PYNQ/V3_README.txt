# AFTER OPTIMIZATION
# Laser_V3 - PYNQ side

Operator console and link tester for the Group 4 laser communication link,
running on a PYNQ-Z2 with libpynq. Four LCD pages walk the user from "no link"
to a live debug screen that shows the payload that came in, whether bytes are
moving, and the measured turnaround.

V3 is a pure optimization pass over V2. **No feature was added, removed or
changed, and the bytes on the wire are byte-for-byte identical to V2.**

Everything in this README is from the PYNQ's point of view.

## Files

| File | What it is |
|---|---|
| `V3_PYNQ.txt` | The working source, **with no comments at all** |
| `V3_PYNQCode_Commented.txt` | The same program, fully commented. Code-identical |
| `V3_HANDOFF_PYNQ.txt` | Full handoff: setup, block-by-block walkthrough, modification guides |
| `../Arduino/V3_Arduino.txt` | The peer sketch (sibling Arduino folder), for reference |
| `../V3_OPTIMIZATION_NOTES.txt` | Why each V3 change was made, and what to verify |

The two code files are verified identical once comments and blank lines are
stripped - they are not two drafts of the same idea, they are one program
printed two ways.

On the board the source lives at
`/home/student/libpynq-5EWC0-2023-v0.2.6/applications/myleds/main.c`.
Build and run with `make` then `./main` from that folder.

## What changed from V2 (read this first)

V2 was correct but waited for information it did not need. The peer sends

```
timestamp , payload , Xcoord , Ycoord
          ^         ^
         c1        c2      <- the payload is COMPLETE here
```

and everything past comma 2 is discarded anyway. V2 nevertheless waited
`GAP_MS` = 60 ms for the line to go idle before it would even parse, which was
~86% of the whole measured round trip.

| | V2 | V3 |
|---|---|---|
| When the reply is sent | after `GAP_MS` of line silence | the instant comma 2 arrives |
| PYNQ turnaround (`Delay:`) | ~60 ms | **~0.3 ms** |
| Delay display | `Delay: 60 ms` | `Delay: 0.312 ms` (microsecond resolution) |
| Payload extraction | `keep_two()` into `canon[160]`, then rescan | one pass, no scratch buffer |
| Page-4 line drawing | 3 near-identical functions | one `draw_field()` |
| Page-2 dot animation | full 240x240 repaint every 400 ms | 24x18 px band |
| Wire protocol | idle-gap framed, no delimiter | **unchanged** |

Two things did **not** change, deliberately:

- **`GAP_MS` is still 60 ms.** It is no longer on the reply path, but it is
  still the message-*boundary* authority: without it `g_line` is never reset
  and the next message is appended to the previous one. See "Known
  limitations".
- **No delimiter byte was introduced.** Early echo makes one unnecessary,
  which matters because a sub-byte idle gap is not observable at 9600 through
  the hardware UART.

## Wiring

| Signal | PYNQ pin | Dir | Peer pin |
|---|---|---|---|
| Serial data in | `AR0` | in | Arduino `D1` (Serial1 TX) |
| Serial data out | `AR1` | out | Arduino `D0` (Serial1 RX) |
| Ground | `GND` | - | Arduino `GND` (mandatory) |

A common ground is required. A 10 kOhm pull-down on `AR0` is recommended so the
pin is defined when the peer is unplugged. Header pins are 3.3 V and **not**
5 V tolerant; the UNO R4 WiFi is 3.3 V, so this pairing is safe.

Both directions are the same peripheral (UART0), so there is no level shifter,
no inverter and no polarity trick anywhere in the link.

## The link (hardware UART both ways, symmetric)

Both directions: **hardware UART0, 9600 baud, 8N1, normal polarity.**

```
idle(1) | start(0) 8 data bits stop(1) | start(0) ... stop(1) | idle(1)
```

Bytes inside one message are contiguous - there is no idle gap between them.

**In (Arduino -> PYNQ)** on `AR0`:

```
timestamp,payload,xcoordinate,ycoordinate
e.g.  1748765334567,ABCDEF01,100,900
```

Everything after the 2nd comma is discarded. The timestamp is parsed off but is
neither displayed nor echoed.

**Out (PYNQ -> Arduino)** on `AR1`:

```
payload
e.g.  ABCDEF01
```

> The baud rate is fixed at 9600 inside the FPGA bitstream. There is no C call
> to change it, which is why grepping libpynq for "baud" finds nothing. The peer
> must match exactly; anything else shows up as unprintable glyphs, instability,
> or a program stuck on "Connecting...".

### Framing: early echo for the reply, idle gap for the boundary

No terminator byte is sent or required. V3 splits what V2 did in one step into
two independent jobs:

1. **Replying** happens as soon as comma 2 lands, inside `pump_rx()`. It does
   not wait for anything.
2. **Closing the message** still happens in `check_gap()` after `GAP_MS` of RX
   silence. This resets `g_line` so the next message starts clean, and is also
   the fallback for a message that never produced a 2nd comma.

Carriage return and newline are tolerated and stripped if the peer ever emits
them. The rule that must hold is unchanged:

```
message_duration  <  GAP_MS  <  inter_message_silence
   (~29-32 ms)    <   60 ms  <      (~460 ms at a 500 ms cadence)
```

`GAP_MS` is deliberately far from both bounds. This is Linux userspace: a
scheduler preemption longer than `GAP_MS` in the middle of a message would
truncate it, and V1's 5 ms threshold did exactly that.

## Page flow

| Page | Shows | Leaves on |
|---|---|---|
| 1 | `Hello Universe.` / `Ready for Connection? (Y)` | **Y** -> page 2 |
| 2 | `Connecting` with animated red dots | first received byte -> page 3 |
| 3 | `Ready for Communication` / `Proceed to Communication? (Y/A)` | **Y** -> page 4, **A** -> page 2 |
| 4 | Communication debug screen | **N** -> page 1 |

Buttons: **Y** = BTN3 (LD3), **A** = BTN1 (LD1), **N** = BTN2 (LD2) and is a
universal EXIT on every page. LEDs blink while an answer is awaited and go solid
while the button is held.

Page 4 layout:

```
Communication                    4   <- green title (left), page no. (top-right)
Received Data:                       <- red, LEFT aligned
Payload: ABCDEF01                    <- updates when the payload changes
Bits: Data Bytes | Idle              <- updates when RX activity changes
Delay: 0.312 ms                      <- updates on every message (us jitter)
EXIT (N)            Laser Submodule  <- bottom row: white | GREEN
```

Every page carries `EXIT (N)` bottom-left in white, `Laser Submodule`
bottom-right in green, and its page number top-right in white.

## How it works, in six lines

1. `main()` is a four-state machine; state changes come only from button presses
   or from the arrival of serial data.
2. The link is declared up the moment `uart_has_data(UART0)` is true - the
   hardware FIFO catches a ~30 ms burst no matter how slowly the loop polls.
3. `pump_rx()` drains the FIFO on every loop pass, counting commas as it goes.
   When comma 2 lands it slices the payload out on the spot and raises
   `g_has_pending` - it never transmits itself, because `send_line()` calls it
   and that would recurse.
4. `check_gap()` closes the message after `GAP_MS` of RX silence, resetting the
   buffer for the next one and covering any message with fewer than 2 commas.
5. The page-4 loop services the link, sends the reply, and only **then** draws.
   `send_line(payload)` clocks the payload back out of `AR1`, calling
   `pump_rx()` between bytes so the RX FIFO is never unattended.
6. The screen's static chrome is drawn once at page entry. Each dynamic line
   clears only its own band and redraws only when its own value changes. Every
   LCD write goes through `safe_draw()`, which clips.

## Key constants

| Constant | Value | Meaning |
|---|---|---|
| `RX_PIN` / `TX_PIN` | `IO_AR0` / `IO_AR1` | data in / data out, both UART0 |
| `GAP_MS` | `60` | RX silence that **closes a message** - the peer must stay quiet longer than this between messages |
| `ACT_MS` | `600` | how long "Bits: Data Bytes" stays latched after the last byte |
| `BLINK_MS` | `600` | LED blink half-period |
| `CLR_UP` / `CLR_DN` | `17` / `1` | clear band around a text line: `y-17 .. y+1` |
| `DISPLAY_W` / `DISPLAY_H` | `240` / `240` | enforced safe drawing area |
| `FONT_W` / `FONT_H` | `8` / `16` | glyph cell, ~30 chars per row |
| `TITLE_Y` | `25` | green page title, and the top-right page number |
| `Y_RX_HDR` | `55` | "Received Data:" |
| `Y_PL` / `Y_BITS` / `Y_DELAY` | `79` / `103` / `127` | header + 24 / +48 / +72 |
| `Y_FOOTER` | `222` | bottom row: EXIT (N), Laser Submodule |
| `CONNECT_LEN` | `10` | length of "Connecting", used to place the dots |
| `DOTS_X` / `DOTS_W` | `85` / `24` | the only part of page 2 that repaints |

Baud is not a constant here - it is 9600, fixed in the bitstream.

## Timing

| Item | Duration |
|---|---|
| inbound message, 28-31 chars @ 9600 8N1 | ~29-32 ms |
| comma 2 arrives at | ~23 ms into the message |
| **PYNQ turnaround, comma 2 -> reply queued** | **~0.3 ms** |
| outbound reply, 8 chars @ 9600 8N1 | ~8.3 ms |
| idle-gap close (`GAP_MS`, boundary only) | 60 ms after the last byte |
| peer round trip (its own measurement) | ~32 ms |
| peer cadence | 500 ms, so ~460 ms of silence |

The displayed delay is no longer dominated by anything: it is the time from
comma 2 being read out of the FIFO to the reply being **queued** into the TX
FIFO. It therefore excludes the ~8.3 ms physical shift-out, while the peer's
figure includes it **and** the peer's own ~32 ms transmit time. Both numbers
are correct and they measure different spans.

## Known limitations

- **`GAP_MS` = 60 ms is still the throughput limit, even though it is no longer
  the latency limit.** The previous message must be gap-closed before the next
  one starts, so messages may arrive at most about every
  `32 ms + 60 ms = ~92 ms`. At the 500 ms peer cadence there is a ~5x margin.
  A peer that streams continuously will never see a message boundary.
- Anything slow added to the page-4 loop (a full-screen repaint, a sleep, a file
  write) can starve `pump_rx()` long enough to merge two messages. This is still
  the single easiest way to break the program - `g_last_rx_us` is stamped at
  **read** time, not arrival time.
- Only the payload is echoed. The peer's expected reply must be the payload
  alone; the V3 Arduino sketch already does this.
- Early echo fires on comma 2 **without validating the rest of the message**. A
  message truncated after the payload still gets echoed. This is intentional -
  the payload was complete - but it means the echo is not evidence that the
  whole message arrived.
- If a message never ends - continuous bytes with no gap - `g_line` saturates at
  159 bytes and resyncs by dropping what it has (`rx_reset()`).
- The "Bits" line is an activity indicator on a 600 ms latch, not a bit-level
  view. At a 500 ms cadence it rarely falls back to "Idle" while the peer runs.
- The Delay line now redraws on **every** message, because the microsecond
  figure jitters. This is harmless: it is drawn after the echo, so it is off the
  critical path, and it is one 240x19 band.

## Common modifications

Full recipes with exact edits are in `V3_HANDOFF_PYNQ.txt` section 8:

- **8.1** echo `timestamp,payload` again instead of the payload alone
- **8.2** 7-bit data bytes (inbound is fixed at 8N1 in the bitstream, so mask
  with `c &= 0x7F`)
- **8.3** cope with an input that has no gap between bytes or between messages
- **8.4** add or move a line on page 4 without re-breaking the clear bands
- **8.5** change `GAP_MS`, and what must change on the peer at the same time
- **8.6** go back to waiting for the gap before replying (undo early echo)
- **8.7** change the Delay line's units or resolution
