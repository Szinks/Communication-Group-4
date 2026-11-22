# After Optimization
# UNO R4 WiFi <-> PYNQ UART Serial Link (symmetric hardware UART, 96-message sweep)

Round-trip verification and latency test for an Arduino UNO R4 WiFi talking to a
PYNQ board over a single hardware UART in both directions.

V3 is a pure optimization pass over V2. **No feature was added, removed or
changed, and the bytes on the wire are byte-for-byte identical to V2.**

**This README documents the Arduino side only.**

---

## Files

| File | What it is |
|---|---|
| `V3_Arduino.txt` | The working sketch, **with no comments at all** |
| `V3_ArduinoCode_Commented.txt` | The same sketch, fully commented. Code-identical |
| `V3_HANDOFF.txt` | Full handoff: outputs, block-by-block walkthrough, modifications |
| `../PYNQ/V3_PYNQ.txt` | The peer program (sibling PYNQ folder), for reference |
| `../V3_OPTIMIZATION_NOTES.txt` | Why each V3 change was made, and what to verify |

The two code files are verified identical once comments and blank lines are
stripped - one program printed two ways, not two drafts.

---

## What it does

The sketch walks a sequence of **96 distinct messages**. Every cycle, the
Arduino:

1. **Builds** message `i` and the reply it expects for it, from the same index,
   so the two can never drift apart.
2. **Sends** `timestamp,payload,xcoordinate,ycoordinate` out of **D1** using the
   hardware UART. No terminator byte.
3. **Listens** on **D0** (same hardware UART) for the PYNQ to echo back the
   **payload alone**.
4. **Compares** it byte-for-byte with the expected payload.
5. **Measures** the round-trip time in microseconds.
6. **Logs** that measurement to on-chip data flash, so it survives power-off.
7. **Reports**: on a match, lights this message's LED on the 12x8 matrix and
   blinks the onboard L LED. After message 96 the matrix clears and the
   sequence restarts.

The finished matrix pattern is a direct map of which of the 96 messages
round-tripped correctly.

---

## What changed from V2 (read this first)

V2 spent most of each cycle waiting or blocking. V3 removes the waiting without
touching the protocol.

| | V2 | V3 |
|---|---|---|
| L LED blink | `delay(120)` - **blocking** | `millis()` deadline, non-blocking |
| Per-cycle work (`spent`) | ~200 ms | **~35-40 ms** |
| Reply detection | always waited `RX_GAP_MS` = 8 ms | returns at the 8th byte |
| `RX_TIMEOUT_MS` | 1000 ms | **200 ms** |
| Round-trip anchor | end of transmission | **start of transmission** |
| Reported `delay_us` | ~70 000 | **~32 000** |
| Log header writes | every cycle | every 16 records |
| USB debug | 8 `Serial.print()` calls | 1 buffered `println()` |
| `buildMessages()` | 3 `snprintf`, separate `ts[16]` | 1 `snprintf`, no `ts[]` |
| Quiet hold | bare `delay()` | `holdQuiet()`, services LED + console |
| Cadence (`CYCLE_MS`) | 500 ms | **500 ms (unchanged)** |

### The one that needs explaining: the timing anchor

The PYNQ now echoes the payload **the instant it sees the 2nd comma**, which is
~23 ms into our ~32 ms transmission. **The reply therefore arrives before we
finish sending.**

That is completely safe on the wire - `Serial1` is a full-duplex hardware UART,
D1 and D0 are separate pins, and the early bytes simply wait in the receive ring
buffer while `flush()` finishes the transmit side.

What it *did* break was the arithmetic. V2 computed:

```cpp
delayUs = recvUs - sendUs;   // sendUs taken AFTER flush()
```

With an early reply `recvUs < sendUs`, and on `unsigned long` that **underflows
to ~4.29 billion**. V3 keeps two timestamps instead:

- **`txStartUs`** - taken *before* `print()`. Anchors the round trip. Always
  precedes the reply, so it cannot underflow.
- **`txEndUs`** - taken *after* `flush()`. Anchors the quiet hold, so line
  silence is accounted for exactly as in V2.

**Consequence:** `delay_us` now *includes* the ~32 ms needed to clock the
outgoing message out at 9600 baud. It is a true end-to-end figure, and it cannot
go below ~32 ms no matter how fast the PYNQ gets - that floor is the message
length at 9600, not a slow link. The PYNQ's own LCD figure (~0.3 ms) measures
only its internal turnaround. Both are correct; they measure different spans.

---

## Hardware

- **Board:** Arduino UNO R4 WiFi (Renesas RA4M1)
- **Logic level:** 3.3 V on all GPIO. Pins are **not** 5 V tolerant on input.

### Pins

| Pin | Direction | Role |
|-----|-----------|------|
| D1 | output | `Serial1` TX -> PYNQ `AR0` (UART0 RX) |
| D0 | input | `Serial1` RX <- PYNQ `AR1` (UART0 TX) |
| D13 | output | `LED_BUILTIN`, the "L" status LED |
| (matrix) | output | onboard 12x8 LED matrix, 96 LEDs |
| USB-C | - | `Serial` debug to a PC, and the log console |

> **Do not `pinMode()` D0 or D1.** `Serial1.begin()` takes ownership of both and
> muxes them to the UART peripheral.

### Wiring

```
Arduino D1  ----------->  PYNQ AR0   (UART0 RX)
Arduino D0  <-----------  PYNQ AR1   (UART0 TX)
Arduino GND <---------->  PYNQ GND        (mandatory)
```

No level shifter needed - both sides are 3.3 V. **Common ground is mandatory.**

A 10 kOhm pull-down on the PYNQ's `AR0` is recommended per the PYNQ spec so that
pin is defined when the Arduino is unplugged. Nothing is needed on D0: the UART
idles HIGH and an undriven input simply never frames a byte.

### Power (standalone)

The sketch is stored in flash and runs on power alone - no PC needed. There is
no `while (!Serial)` wait. Use **one** of:

- USB-C from a phone charger or power bank (5 V)
- regulated 5 V into the `5V` pin
- 6-24 V into `VIN` (onboard regulator)

Don't feed 5 V into `VIN` (regulator dropout). Don't connect two supplies at
once.

---

## Configuration as coded

| Setting | Value |
|---------|-------|
| `Serial` (USB debug) | `DEBUG_BAUD` = 115200 |
| `Serial1` (D1/D0 link) | `LINK_BAUD` = **9600**, 8N1 (fixed by the PYNQ bitstream) |
| `GAP_MS` | 60 - the PYNQ's real gap threshold; derives `TX_GAP_MS` |
| `TX_GAP_MS` | `GAP_MS + 40` = 100 ms - post-TX silence, **timeout path only** |
| `RX_GAP_MS` | 8 ms - RX silence that ends a reply (**fallback path only** now) |
| `RX_TIMEOUT_MS` | **200 ms** - wait for the reply to *start* |
| `CYCLE_MS` | 500 ms - target cadence per message |
| `NUM_MESSAGES` | 96 |
| `PAYLOAD_LEN` | 8 - also the early-exit length for the reply |
| `L_BLINK_MS` | 120 ms - L on-time per blink (non-blocking) |
| `MISMATCH_BLINK_EVERY` | 4 - on a wrong reply, blink L 1-in-4 cycles |
| `LOG_ENABLED` / `LOG_CAPACITY` | `true` / 200 records |
| `LOG_SYNC_EVERY` | 16 - log header flushes per 16 records |

---

## Protocol

Both directions: **hardware UART, 9600 baud, 8N1, normal polarity.**

```
idle(1) | start(0) 8 data bits LSB-first stop(1) | ... | idle(1)
```

### Framing is an idle gap, not a terminator

Neither side sends `'\n'`. A message is complete once the line has been quiet
long enough:

- **Outgoing:** no terminator is appended. The sketch prints, `flush()`es, then
  stays quiet so the PYNQ sees a clean boundary. The PYNQ needs **more than
  `GAP_MS` = 60 ms** of silence between messages to close one message and start
  the next - this is still mandatory even though it no longer delays the reply.
- **Incoming:** the reply is complete as soon as `PAYLOAD_LEN` = 8 bytes are in.
  `RX_GAP_MS` = 8 ms of silence remains the fallback for a short or garbled
  reply. `'\r'` / `'\n'` are tolerated and discarded.

### Outbound - D1

Format: `timestamp,payload,xcoordinate,ycoordinate` (no terminator)

| Field | Width | Content |
|---|---|---|
| `timestamp` | 13 chars | `"17487653"` + a 5-digit counter, `34567 + i` |
| `payload` | 8 chars | from `"ABCDEF0123456789"`; chars 0 and 1 encode `i`, so all 96 are distinct |
| `xcoordinate` | 3 chars | `100 + i*7` |
| `ycoordinate` | 1-4 chars | `900 - i*11` - **goes negative from message 82** |

First cycle: `1748765334567,ABCDEF01,100,900`

Total 28-31 characters, so ~29-32 ms on the wire. The PYNQ discards everything
after the 2nd comma, so the negative `ycoordinate` is harmless.

### Inbound - D0

Format: `payload` only, 8 characters, ~8.3 ms on the wire.

The PYNQ strips the timestamp and the coordinates and echoes the payload alone.
`buildMessages()` therefore sets `expected` to the payload and nothing else.

---

## Indicators

Only the L LED and the LED matrix are used. There are no TX/RX LEDs: the
silkscreen TX/RX LEDs on the R4 belong to the USB side and cannot be addressed
for `Serial1`.

| Outcome | L LED | Matrix |
|---|---|---|
| Reply matches the payload | one 120 ms blink | **this message's LED lights** |
| Reply received but wrong | one 120 ms blink every 4th cycle | unchanged (stays dark) |
| No reply at all (timeout) | nothing | unchanged (stays dark) |

Matrix fill order: **top-left, left-to-right, top row downward.** Message `i`
lights row `i / 12`, column `i % 12`, so 96 messages fill the whole panel
exactly. After message 96 the matrix clears and the sequence restarts.

The blink is now **non-blocking**: `blinkLStart()` arms a deadline and
`serviceL()` switches the LED off later, called from both the receive wait and
the quiet hold. The LED is lit for exactly `L_BLINK_MS` as before - it simply no
longer stalls the link for 120 ms.

---

## Serial debug and the delay log

Open the Serial Monitor at **115200**. One line per cycle, written as a single
buffered `println()`:

```
i=0 tx=[1748765334567,ABCDEF01,100,900] rx=[ABCDEF01] exp=[ABCDEF01] n=8 matched=1 delay_us=32180
```

| Field | Meaning |
|-------|---------|
| `i` | message index, 0..95 |
| `tx` | what was sent |
| `rx` | what came back (always null-terminated, so a timeout prints `rx=[]`) |
| `exp` | what was expected - the payload alone |
| `n` | characters received; `0` = timeout before any byte, or overflow |
| `matched` | `1` only if length **and** content match exactly |
| `delay_us` | round trip from **TX start** in microseconds; `0` on a timeout |

`Serial` (USB) and `Serial1` (the link) are independent peripherals, so USB
debugging does not disturb the link.

### Console commands

The R4 WiFi has no filesystem and no SD slot, so it cannot write a `.txt` by
itself. Instead each round-trip delay is appended to the on-chip 8 KB data
flash, which survives power-off:

- **`d`** - dump the whole log as CSV, oldest record first
- **`c`** - clear the log

CSV header: `record,msg_index,delay_us,delay_ms,matched`. Paste the output into
a `.txt`/`.csv` and plot it. Set `LOG_ENABLED` to `false` to disable logging
entirely.

The log is a 200-record circular buffer (7 bytes each: index, delay, matched),
occupying `8 + 200*7` = 1408 bytes of the 8 KB data flash. 200 records is about
2.1 full sweeps of the 96-message sequence.

The console is serviced from `holdQuiet()`, i.e. while the line is already idle,
so pressing `d` mid-run no longer costs that cycle's reply.

---

## Code structure

| Function | Inputs | Output | Role |
|----------|--------|--------|------|
| `blinkLStart()` / `serviceL()` | - | - (drives `L_PIN`) | Non-blocking 120 ms pulse. `serviceL()` is called from every waiting loop. |
| `matrixPush()` / `matrixClear()` / `matrixSet(i)` | - / - / index | - | Frame buffer helpers; `matrixSet` maps `i` to row `i/12`, col `i%12`. |
| `logAddr(slot)` | slot | `int` address | One place that knows the record layout. |
| `logSync()` | - | - | Persists `head`+`count`. Called every 16 records, and on dump/clear/wrap. |
| `logBegin()` / `logAppend()` / `logDump()` / `logClear()` | see source | - | Circular delay log in data flash, with a magic-number first-run check. |
| `serviceConsole()` | - | - | Non-blocking USB console: `d` dumps, `c` clears. |
| `holdQuiet(ms)` | milliseconds | - | Holds the line silent while servicing the L LED and the console. |
| `buildMessages(i, out, outLen, exp, expLen)` | index, two buffers + capacities | - (fills both) | Builds the outgoing string **and** the expected reply from the same `i`. |
| `receiveMessage(buf, maxLen, endMicros, wantLen)` | destination, capacity, out-param, expected length | `int` chars written, or `0` on timeout/overflow | Hardware-UART receive. Returns at `wantLen` bytes; idle gap is the fallback. |
| `setup()` | - | - | Starts both serial ports, the matrix and the log. No host wait. |
| `loop()` | - | - | One message per pass: build -> flush stale RX -> send+flush -> receive -> verify+measure -> log -> indicate -> debug -> hold quiet -> advance. |

State that survives between iterations: `msgIndex`, `tickCount` (drives the
1-in-4 mismatch blink), `lOn`/`lOffAtMs` (the L LED deadline), and
`logHead`/`logCount`/`logSinceSync`.

### Why `Serial1.flush()` matters

`print()` is non-blocking and returns while D1 is **still transmitting**.
`flush()` blocks until the final stop bit has physically left D1. Two things
depend on that:

1. The PYNQ's message boundary only closes when the line actually goes quiet, so
   the quiet hold is only meaningful if we know transmission finished.
2. `txEndUs` is taken immediately after `flush()`, so the line-silence
   accounting is anchored to a real physical instant.

Note that `flush()` drains only the **transmit** side. Reception continues in
the background throughout, which is exactly why the PYNQ's early reply is safely
buffered rather than lost.

### Why stale RX is flushed before every send

```cpp
while (Serial1.available()) Serial1.read();
```

A late echo from the previous cycle sitting in the RX FIFO would otherwise be
read as *this* cycle's reply, and because every message has a distinct payload
it would be scored as a mismatch. Draining first makes a stale echo impossible
rather than merely unlikely. It runs **before** `txStartUs`, so it can never
discard the current cycle's reply.

---

## What both ends must agree on

**Outbound (D1 -> PYNQ `AR0`)**
- Baud rate exactly (9600 as coded, fixed in the PYNQ bitstream)
- 8N1, LSB-first, standard non-inverted polarity
- Comma separator, no space
- **At least two commas**, or the PYNQ cannot echo early and falls back to the
  idle gap
- **No terminator byte**; the message is delimited by the silence after it
- Inter-message silence **longer than the PYNQ's `GAP_MS` of 60 ms**

**Inbound (PYNQ `AR1` -> D0)**
- Same 9600 8N1 normal polarity
- Content exactly the payload, with no timestamp and no terminator
- Exactly `PAYLOAD_LEN` = 8 bytes, or the length-based early exit will not fire
  and the reply falls back to the 8 ms gap

**Both** - 3.3 V logic, common ground, crossed wiring.

---

## Behaviour with nothing connected

D0 idles HIGH (the UART idle level), so no byte is ever framed.
`receiveMessage()` waits `RX_TIMEOUT_MS` = 200 ms, returns `0`, `matched` stays
false, nothing blinks and the matrix stays dark. The USB line reads `rx=[] n=0
matched=0 delay_us=0`. **This is correct and expected with no PYNQ attached.**

The cycle is then ~530 ms, essentially the same as a healthy cycle, because
`spent` (~232 ms) is still below `CYCLE_MS` and the normal hold absorbs the
difference. In V2 the same situation produced a ~1 s cycle.

---

## Known issues

1. **No CRC or parity.** Integrity rests entirely on the exact string compare; a
   corrupted reply is indistinguishable from a wrong one.
2. **Data-flash wear.** `logAppend()` writes one 7-byte record per cycle, and
   the header every 16 records. That is a large improvement on V2 (which wrote
   the header every cycle, and whose two header cells set the old ~14 h
   continuous-running figure), but flash is still finite. Set `LOG_ENABLED` to
   `false` for long unattended soaks.
3. **Up to 15 recent log records can be invisible after a power loss**, because
   the header is only synced every `LOG_SYNC_EVERY` records. The records
   themselves are written every cycle; only the head/count pointers lag. Press
   `d` (which syncs first) before pulling power if the tail matters.
4. **No automatic retransmit.** A mismatched or missing reply is reported on the
   matrix, the L LED and USB; the next cycle moves on to the next message.
5. **A mismatch and a timeout are distinguishable on the LED, but only just** -
   1-in-4 blinking versus no blinking at all. Watch the USB line if it matters.
6. **`delay_us` has a ~32 ms floor** that is the outgoing message's own
   transmit time, not link latency. See "the one that needs explaining" above.
7. **`matrixSet()` silently ignores an index >= 96**, so raising
   `NUM_MESSAGES` above 96 gives no matrix feedback for the extra messages.
8. **Payload uniqueness only holds for `i < 256`.** Chars 0 and 1 encode
   `i/16` and `i%16`; above 256 messages the payloads repeat and a stale echo
   becomes undetectable.

---

## Build and upload

1. Open the sketch in the Arduino IDE.
2. Select **Arduino UNO R4 WiFi** as the board and the correct port.
3. Install/verify the `Arduino_LED_Matrix` and `EEPROM` libraries (both ship
   with the R4 core).
4. Upload.
5. Unplug from the PC and power from a charger if you want standalone
   operation - there is no `while (!Serial)` wait, so the sketch runs without a
   host. Press `d` later over USB to retrieve the delay log.

---

## Modification notes

See `V3_HANDOFF.txt` section 7 for full detail on:

- **7.1** expect `timestamp,payload` back again instead of the payload alone
  (must be changed on the PYNQ at the same time - and watch `expected[16]`)
- **7.2** 7-bit data bytes - `Serial1.begin(LINK_BAUD, SERIAL_7N1)` plus a
  matching change on the PYNQ, which cannot actually do it in its bitstream
- **7.3** back-to-back bytes and messages, and why reading B is the one that
  genuinely breaks this protocol
- **7.4** change the number of messages or the matrix fill order
- **7.5** raise the cadence (lower `CYCLE_MS`) and what bounds it
- **7.6** go back to measuring the round trip from the end of transmission
- **7.7** tune or disable the log header sync interval
