# RUNLOG

Language: C. Core idea: send each frame once, plus an XOR parity every couple of
frames so the receiver can rebuild a dropped frame on its own. No resends,
because a resend has to cross the flaky relay twice and never makes the deadline.

Every run is `python3 run.py --profile <p> --delay_ms <d> --duration <n>`.
Overhead = relayed bytes / raw stream (cap 2.0x). A run counts only if miss <= 1%
and overhead <= 2x; among valid runs the lowest delay wins.

Practice profiles: A_mild (2% loss, 10-40ms), B_moderate (5% loss, 20-80ms). I
also made two harder profiles of my own (burst loss, latency spikes) since
grading is on profiles I won't have seen.

## baseline
Ran the naive forwarder they shipped, just to see where I'm starting.
- A, delay 40 -> 4.6% miss, 1.02x. INVALID. Every dropped packet is a glitch.

## first FEC attempt: one parity per 4 frames
- A, 40 -> 3.8%, 1.29x. INVALID
- B, 80 -> 5.1%, 1.29x. INVALID

Hardly better. The problem: a group's parity can't go out until the sender has
seen the last frame of the group, so a rebuilt frame arrives late. Bigger group,
later still. Need a smaller group.

## parity per 2 frames
Swept the delay to find where each profile turns valid (overhead 1.55x throughout):

| profile | delay | miss | result |
|---|---|---|---|
| A | 40 | 2.6% | INVALID |
| A | 45 | 1.0% | VALID |
| A | 50 | 0.7% | VALID |
| B | 85 | 1.8% | INVALID |
| B | 95 | 0.9% | VALID |
| B | 105 | 0.6% | VALID |

So floors are ~45 on A, ~95 on B. That tracks: even a frame that's never lost
needs delay >= the network's transit time, and B's transit goes up to 80ms.

## bursts break it
Made a burst-loss profile (plus a few latency spikes) to stress it.
- no interleave, delays 105 -> 160: stuck around 7% the whole way.

Raising delay didn't move it, so it's structural, not lateness: two losses in a
row kill both frames of a pair and one parity can't cover two holes.

## interleaving the parity
Spread the two frames of a parity group D apart so a back-to-back loss lands in
two different groups.

| D | delay | A | B | burst | spiky |
|---|---|---|---|---|---|
| 1 | 110 | 0.1 | 0.6 | 2.7 (bad) | 1.7 (bad) |
| 2 | 120 | 0.1 | 0.2 | 1.9 | 1.0 (ok) |
| 3 | 130 | 0.2 | 1.7 (bad) | 2.7 | 1.1 |

D=3 was a surprise: too much interleave adds enough recovery lag to break B.
D=2 is the balance. Pushed the burst profile out to 135 and 150 and it stayed
~1.7% flat, so that leftover is bursts of 3 (two holes in one D=2 group). That
needs a 2-parity code, not more delay, so I left it as a known limit.

## final check (default build, K=2 D=2, duration 30)
- A @120 -> 0.07%, 1.55x, VALID
- B @120 -> 0.6% (0.53% on a second seed), 1.55x, VALID
- B @105 came out 2.1% once, so 120 is where the margin actually is.

## decision
Ship K=2, D=2, grade at delay_ms = 120. Valid on both practice profiles with
room to spare and it survives short bursts. It's only using 1.55x of the 2x
budget, so if I had more time the next move is a second parity per group
(RAID-6 style) to handle longer bursts. Ran out of hour before that.
