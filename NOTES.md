# NOTES

Design: the sender sends every 160-byte frame once, and every 2 frames it also
sends one XOR-parity packet; the receiver throws away duplicates, rebuilds any
single missing frame in a group as parity XOR the other member, and hands each
frame to the player the instant it has it. I don't run my own jitter buffer
because the player already enforces the deadline, so holding frames back would
only make them later. I used FEC instead of asking for resends since a resend
crosses the flaky relay twice and almost never beats the deadline. The two
frames in a parity group are 2 apart (interleaving), so a burst of two
back-to-back losses splits across different groups and each one stays
recoverable. One parity per two frames works out to 1.55x of the raw stream,
under the 2x cap, and a full parity every single frame can't fit under 2x, which
is the whole reason I group instead of just duplicating.

I'd grade it at delay_ms = 120, which is the lowest delay where my harder
profile (B) sits comfortably under 1% (about 0.5-0.6%); going lower isn't worth
it because interleaving adds roughly 40ms of recovery lag on top of B's ~80ms
transit, and an invalid run is worth nothing.

What breaks it: a run of 3+ consecutive losses puts two holes in one group and a
single parity can't fix two, so my burst profile sticks around 1.7-2% no matter
how much delay I add. Big jitter spikes can also push a frame and its parity
past the deadline together. The fix I'd add with more time is a second parity
per group (RAID-6 P+Q) to recover two holes, which still fits in the leftover
budget. Reordering and duplicates are already fine since I index everything by
sequence number and keep the first copy.
