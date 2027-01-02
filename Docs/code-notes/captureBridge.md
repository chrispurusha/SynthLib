# captureBridge

## 1. what it is

An audio device on its own clock, played into a host on another: a ring, a resampler and a drift loop between them, and the arithmetic that says how late the
result is. It was GenBridge's engine until 2026-12-28, and most of these notes were written there, so they speak of its panel, its worker and its Measure.
What stayed there is what only it has: MIDI out, Measure, saved settings and the panel.

It has no thread of its own. The owner gives it a worker's time when `wake` asks, and is the only one to open or close it, one call at a time.

## 2. file scope

---- THE PUBLISHED SNAPSHOT --------------------------------------------------------------

hostRate, nominalRatio, setpointFrames and deviceLatency are plain fields, written by the
worker under configLock while it swaps a device. Several readers need them and CANNOT take
that lock: process() must never block, and the panel publisher is called from paths that
already hold it. Reading the raw fields from there is a data race, and not a harmless one -
nominalRatio is a divisor, so observing the 0 it briefly holds mid-swap yields inf or NaN.

Making `running` atomic fixed the FLAG and not the state it gates, which is the more dangerous
shape: the obvious warning sign disappears while the composite read stays broken. So the
derived values get published as atomics, once, by the thread that changed them - and every
lock-free reader uses these and never the fields behind them.
THE HOST RATE, READABLE WITHOUT THE LOCK. snapHostRate is the config snapshot's copy and is 0
until a capture device opens, but events are forwarded whether one is open or not - the DAW
still plays the hardware. Written in setupProcessing() and read by forward_events(), which
runs before the trylock.

## 3. file scope

Frames handed over so far inside the current callback, and how many of them came BEFORE the
current call. The second is the one the latency arithmetic wants, and it has to be counted
rather than inferred from the model: the model legitimately runs ahead of the clock across
callbacks as well as within them, so model-minus-clock grows without bound and is not this.
AUDIO THREAD ONLY.

## 4. what a late callback does not mean (`frames_ahead()`, `burstAhead`)

FIXED 2026-12-22. A host that is held up for one callback hands over the late one and the next almost
together. Counted as frames in one burst (§20) that reads as a callback twice the size, so the buffer was
retuned UP: 5 to 20 ms of silence, and a latency change, which makes the host redo its delay compensation.
Found from "changing the tempo wildly makes GenBridge glitch": a host busy with a tempo change is late.

THE RING NEVER NEEDED IT. It went on filling while the host was late, so what the buffer has to cover is not
how many frames arrive together but how far they run AHEAD OF THE HOST'S OWN PACE. `paceAhead` is that: the
frames handed over, less the time passed. On time, 256 a callback peaks at 256; four blocks of 128 back to
back peak at 512; a late callback starts below 0 and it and the next still peak at 256. A burst now counts as
the smaller of its frames and that peak.

The pace may wander by GB_PACE_FOLLOW, 0.4% of the time passed, in either direction: enough for two clocks
that disagree, and to forget frames a host dropped within a second or so. It is a constant rate on purpose -
forgiving a share of the lateness grew the figure a little with every late call, a glitch each time.

Checked with this file run against a simulated host and device, 40 ppm apart, 20 s each: steady blocks,
blocks split at random, callbacks late by 0.3 to 2.5 blocks, late and split together, and four small blocks a
callback under a heavy load. Every one now has the one retune of the first two seconds and no underrun; a
host that really does go from 256 to 512 is still followed, once.

EVERY RESTART OF THE BUFFER IS LOGGED, by the worker, with the underruns, the setpoint and the host's sizes
("buffer started again").

## 5. file scope

REPORTED 2026-10-04 (CT): a new instrument on the Analog Keys at 32 frames showed the device at 512 until the
Buffer was re-selected (64, then 32) by hand. The Analog Keys takes ALMOST TEN SECONDS to report a new
buffer size (CT), and device_set_buffer_frames() waits 120 ms - so the open gave up, built its ring for 512,
and the device changed under it some seconds later.

So the worker WAITS - asking again would only restart a ten-second change. When the size is one the device
supports (§29) and no other GenBridge here holds the device (§30), it looks at the device's buffer every
GB_FRAMES_POLL_MS (1 s) for up to GB_FRAMES_WAIT_MS (15 s) without touching it, and the moment the device
reports the size asked for it reconfigures once - the same device, so the close leaves the buffer alone (§25)
and the ring and reported latency are rebuilt for the real size. If the wait runs out it leaves the device
as it is (CT: "we might just need to wait"). Logged: "watching ...", "device took N frames after T s",
"device stayed at N frames - leaving it".

## 6. file scope

CT, 2026-10-09: two GenBridges on the Helix would not go to 16 ("shared - device at 512"). Two faults
together. The shared-device guard asked CoreAudio whether the device was running for anyone else, and
CoreAudio cannot tell a sibling GenBridge from Live, so whichever opened second never set the buffer.
And each instance remembered what the device had before IT changed it and handed that back when it
closed, while the other was still running on the device - "restored device settings: 1024 frames"
mid-session, the next instance then pinned to it.

Now one record per device, shared by every bridge in the process: who holds it, whether something
OUTSIDE GenBridge was running it at the first open (`foreign` - only that stops us setting it, which keeps
the QU-24-as-Live's-own-interface protection of 2026-09-02), and what it had before the first of us
changed it. The last setting wins: an instance that changes the rate or buffer tells the others, which
take it as their own (wantedFrames/wantedRate, so the panel's Buffer follows through gbFrames/gbRate)
and reopen on it - one reopen each, since the device is already at the size by then. The original goes
back only when the last holder closes, and not at all when that close is a reopen of the same device
(§25). A failed open releases its hold at once.

vst3check --shared NAME checks it on a real device (vst3check notes GenBridge's gbBridge.c §49): on the CalDigit dock's input,
512 before; A 64; B joins at 16; A follows and stays at 16; B closes and it stays 16; A closes and 512
comes back.

## 7. the open's slow half runs without configLock (`gb_open_capture_locked()`, `reconfigLock`)

THE SPINNING CURSOR (todo since 2026-09; CT again 2026-10-04: "a spinner with the Analog Keys but not the
Kronos"). The log said why: every reconfigure held configLock for the whole open, and starting the Analog
Keys takes Overbridge ~1.43 s (4-4.8 s with a buffer change) where the Kronos's class driver takes ~70 ms -
and the host's own thread takes that lock for getState(), which Live calls for undo snapshots on ordinary
actions. So Live waited on Overbridge.

Now the open is three parts. UNDER THE LOCK: the device's settings are chosen and recorded (the table
getState() reads), and copied. WITHOUT IT: waiting for idle, rate and buffer, the ring, resampler and drift
loop, starting the device - all from the copy and the bridge's own capture fields, which process() does not
touch while `running` is false (the close just before, under the lock, made it so; process() trylocks and
plays silence either way). UNDER THE LOCK AGAIN, briefly: what is now in force, the measurement for this
pair, the status - and `running`.

Released, configLock no longer stops a second reconfigure starting - the worker's and the host's own at
activation (gb_bridge_set_active()) - or a close landing in the middle of an open, so `reconfigLock`
serialises those: always taken BEFORE configLock, never while holding it. The host waits on reconfigLock
only where it waited before, at activation and teardown; getState(), setState() and the parameter calls
take configLock alone.

The log's "held configLock" figure now subtracts the released span (`openUnlockedMs`), so it is the time the
host could actually have waited. MEASURED: vst3check's Analog Keys reconfigures went from ~1,430 ms held to
under the 20 ms the log reports from; vst3check passes.

## 8. `AUTO_MARGIN`

Headroom above the theoretical floor. The floor already covers the worst phase alignment between
the two callbacks; this covers scheduling jitter - a device callback that runs late - which is
not bounded by anything we control. 25% of a few hundred frames is a millisecond or two, which is
cheap next to an audible dropout. The fixed share of it is in milliseconds since 2027-01-02: §43.

## 9. in `gb_bridge_setup_processing()`

A DIFFERENT DECLARED MAXIMUM INVALIDATES THE OBSERVATION, and nothing else does. What was
learned about one host block size says nothing about another, so this is the one place that
forgets it - see gb_close_capture_locked(), which used to.
NOT ON THE FIRST CALL, which would throw away a callback size just restored from the project -
setState() and setupProcessing() arrive in whichever order the host likes, and this used to
clear a good value simply for being the first to see a block size at all. A LATER change of
declared size is a genuine reconfiguration and does discard it.

## 10. `publish_snapshot()`

WHAT THE PLUG-IN ITSELF ADDS, with no hardware correction in it. Split out of
gb_report_latency(self) because the measurement has to subtract our share from the onset it sees,
and subtracting the REPORTED figure meant subtracting the previous measurement along with it:
every re-measure came back short by whatever correction was already in force, so the value
walked towards zero the more times it was run. Only ever grows out of the ring and the
converters, so it is the honest thing to net off.
Call with configLock HELD, after any change to the four fields below. One place, so a new
writer cannot forget half of them.

## 11. in `capture_bridge_snapshot_latency()`

THE SETPOINT, NOT THE MEASUREMENT - reverted 2026-09-08, and the reason is worth keeping.

Reporting a smoothed measurement removed a 4-9 ms over-compensation and created something
far worse: the figure MOVES, every move past the deadband tells the host its latency
changed, and a host answers that by reactivating the plug-in. Reactivation closes and
reopens the device, which perturbs the ring, which moves the figure again. Ableton sat in
that loop - reconfigure every 1.5 seconds, each holding configLock for 1460 ms, the
device flapping between 64 and its restored 512 - which is both the beachball and the
"I set 64 and get 512" in one.

A latency a host is told must be STABLE. pipelineAvg is still measured and still published
as "actual" beside this, so the gap that started this can be seen and dealt with by
shrinking it rather than by chasing it.

## 12. `capture_bridge_latency_measured()`

THE PIPELINE'S ACTUAL DELAY AT THIS INSTANT, and it takes TWO numbers, not one.

Occupancy on its own is not an age. The device writes a whole buffer at a time, so the fill
jumps up by deviceFrames at each capture callback and falls as the host drains it - while the
audio already in the ring is getting older at exactly the same rate. The two move in
ANTI-PHASE and their sum is constant; take the fill alone and what is left is a sawtooth of a
full device buffer. At 512 frames that is 10.7 ms, which is precisely the range a repeated
measurement was wandering over.

So: how long ago the newest frame arrived, plus how many sit in front of it. deviceLatency
has the device's buffer inside it (device_latency_frames() sums bufferFrames + latency +
safety offset + stream latency), and that buffer term is what "how long ago" now measures
directly - counting it twice would put a whole buffer back on.

The setpoint, NOT this, is what the host is told: the loop holds the AVERAGE fill there by
design, and a latency that moved with every block would have the host redo its delay
compensation continuously. This is for the measurement, which needs the instant it happened.

## 13. in `capture_bridge_latency_measured()`

NO CALLBACK-LEAD TERM HERE, and it was tried. The frames already handed over inside a
callback look like they belong - the fill at the fourth of four calls is 384 frames below
the fill at the first - but the ROUND TRIP this figure is subtracted from is invariant to
which call detects the onset, and adding the term destroys that.

The reason is worth writing down. If the onset sits at position p in the ring, the call
that reads it finds it at cross = p - (frames already read), and that call's fill is
lower by exactly the same amount. The two cancel: whichever call detects it, the answer
is the same. Adding the lead uncancels them, and a measurement that had settled to 0.2 ms
across runs went back to a 7.3 ms spread - the very lottery it was meant to remove.

The lead DOES belong in the delay from capture to where the host finally places the
audio, which is a different quantity - see the note on gb_internal_latency_frames(self) and
findings 2026-09-08 (5).
HOW LONG AGO THE LAST CAPTURE CALLBACK LANDED - CLAMPED, and it needs to be.

Before the first callback the timestamp is 0, and the gap from 0 is the machine's entire
uptime; after the device stops delivering it grows without limit. Either way the figure
stops meaning "how far into the current device period we are" and starts poisoning the
reported latency - it put 151 ms on the panel and failed two checks that had passed for
weeks. In normal running this term never exceeds one device period, so anything past a
few of them is not a measurement, it is a device that has gone quiet.

## 14. `block_host_time()`

WHERE THIS BLOCK BEGINS IN WALL TIME - AND IT IS NOT "NOW".

A host is entitled to hand over several blocks per audio callback, and the one this is built
against does: Ableton declares 512 and calls with 128, which is FOUR process() calls computed
back to back inside one 512-frame cycle, microseconds apart. Reading the clock at the top of
each and calling it the block's start time gives all four nearly the same answer - so blocks
two, three and four are stamped up to 384 frames early, and worse, their events INTERLEAVE
with the previous block's: a note at offset 0 of the second call is truly 128 frames after a
note at offset 127 of the first, but comes out stamped 127 frames BEFORE it. CoreMIDI
delivers in timestamp order, so that is a note-off overtaking its note-on. It sounds exactly
as bad as it reads.

THE FRAMES THEMSELVES CARRY THE PACING. A block starts where the frames already handed over
run out, so the model is one addition: carry the end of the last block forward and use it,
unless real time has already passed it - which is what a new device cycle looks like, and
what a late callback looks like too. Nothing has to classify cycles or measure a buffer.

MidiSyncTool reached the same place from the other end (its findings, 2026-09-02: Live splits
a buffer at a loop wrap into 500 frames and then 12). Its version has to identify the cycle
because it needs the cycle's own length for its telemetry; this one does not.

THE CAP IS FOR A HOST THAT RUNS FASTER THAN REALTIME. An offline bounce hands over blocks as
fast as it can compute them, and an unbounded model would schedule MIDI further and further
into the future. A quarter of a second is far longer than any single device cycle and far
shorter than a bounce takes to run away.

## 15. in `block_host_time()`

THE RAW CLOCK IS KEPT AS WELL AS THE MODEL, and the two are not interchangeable. Outgoing
MIDI is stamped on the MODEL, because that is where a note belongs musically. Anything
measured about the audio COMING BACK has to use the raw one, because the ring holds what
physically arrived by this instant - and for the second, third and fourth call of a
callback the model is up to a whole cycle ahead of it. See gb_run_measurement(self).

## 16. in `block_host_time()`

THE CYCLE BOUNDARY, decided here because both users need the same answer: this is where
the model is allowed to carry forward, and it is what sizes the ring in gb_observe_burst(self).

Two calls belong to one callback if the second arrives before half of the first could
have been played. Back to back they are microseconds apart; a real boundary is a whole
block. Three orders of magnitude between the regimes, so the threshold is not delicate.

## 17. in `block_host_time()`

MONOTONIC, AND THAT IS THE WHOLE POINT OF IT.

The model may never hand back a time earlier than the end of the block before it. Letting
it re-anchor to the clock at every callback boundary looks right - the clock is the truth,
after all - and it inverts the event stream: audio callbacks jitter by a few hundred
microseconds, so a callback arriving EARLY gets a first stamp before the previous
callback's last one. CoreMIDI delivers in timestamp order, so a note-off can be handed
over ahead of the note-on it belongs to. Notes stick on, and the next ones are lost
behind them - which from the keyboard looks like the plug-in has stopped passing MIDI
through altogether, while a quantised clip, whose events are sparse and far apart, plays
perfectly.

So: carry forward, always, and let the ceiling below be the only thing that pulls it back.
A block boundary that jitters early simply waits; the grid does not move.

## 18. in `block_host_time()`

A HARD CEILING ON TOP OF THE RULE, because the rule is a heuristic and this is not.

Within a callback the model is legitimately ahead of the clock, and by definition never
by more than one callback's worth of frames. If it ever is, the boundary test has missed
one - a host rendering faster than realtime hands over call after call with no gap
between them, and every one of them reads as a continuation. The model then walks into
the future without limit, and MIDI stamped from it is not late, it is GONE: CoreMIDI
holds each packet until a time that may be minutes away. Nothing sounds, and the symptom
is "the plug-in stopped passing notes through" with everything else working perfectly.

Two callbacks of slack, so ordinary jitter never touches it, and falling back to the
clock when it trips. The cost of the ceiling being wrong is one callback of MIDI timing;
the cost of no ceiling is silence.

It is also what makes the monotonic rule above safe. Never going backwards on its own
would let one fast burst push the grid permanently into the future; never going forwards
too far on its own inverts the stream. Together they say: follow the frames, and if that
has drifted implausibly far from the clock, admit it and start again.
GENEROUS, DELIBERATELY. The ceiling is a last resort against a runaway, not a tuning
knob, and tripping it IS a backwards step - the one thing the rule above exists to
prevent. Set it at twice the measured callback it came out at 256 frames while the host
was handing over bursts of 512, so it tripped on every burst and inverted the stream it
was supposed to protect.

A host taking more than eight of its own declared blocks in one callback is pathological,
and the measured burst is not always available - observedMaxFrames is only collected
while a device is running, and MIDI flows whether one is or not.

## 19. in `block_host_time()`

AND IT HAS TO COME BACK, WITHOUT EVER GOING BACKWARDS.

The model advances by the host's NOMINAL frame count while the clock advances at the
device's real rate, and no two crystals agree - so a model that only ever carries forward
creeps ahead by a few parts per million for as long as the session lasts. Left alone it
walks into the ceiling, and the ceiling resets to the clock, which is the one backwards
step this whole arrangement exists to avoid.

So when it is further ahead than a callback can account for, each block advances by a
shade LESS than its own length. Two per cent of a block is 53 microseconds at 128 frames
- inaudible on any single block, and it closes a whole callback of excess inside half a
second. The advance stays positive, so the stream stays monotonic while it converges.

## 20. `capture_bridge_observe_burst()`

WHAT THE HOST TAKES PER CALLBACK, NOT PER CALL - and getting this wrong was a glitch you could
hear.

The ring has to cover the largest single demand made on it, and that demand is a whole audio
callback. Ableton declares 512, calls with 128, and takes all four back to back. The retune
read "the largest block actually seen" as 128 and shrank the setpoint to suit, so the ring
held 400 frames against a callback that drained 512 of them. Every cycle ran it dry: 45
underruns and 44 resyncs in two seconds on a KRONOS at a 64 frame device buffer, one audible
click each. It survived a 512 frame device buffer only because the setpoint then came out at
960 by accident, which is more than one callback - which is why this never showed up until
someone ran a small buffer.

The DECLARED maximum was right all along. What is measured here is not a correction to it so
much as a confirmation, and on a host that genuinely uses less than it declares - one block
per callback, smaller than declared - it still reclaims the difference.

CALLED BEFORE ANY EARLY RETURN, unlike gb_observe_block(self). Sitting inside that one, it saw
nothing at all while the ring was resyncing - which is exactly when the numbers are needed,
and is why the first attempt at this fix changed nothing.

The boundary itself is decided in gb_block_host_time(self); this only adds up what fell inside one.

## 21. in `capture_bridge_observe_burst()`

CLAMPED TO ONE CALLBACK. burstFrames only resets when a cycle boundary is detected, so a
boundary that is missed accumulates without limit - and this figure feeds the reported
latency. Nothing can legitimately have handed over more than a callback's worth before
the current call, by definition of what a callback is.

## 22. in `capture_bridge_observe_burst()`

A CEILING, because a detection that misfires would otherwise stick for the session.
Nothing legitimately takes more than a few of its declared blocks per callback, and
sizing a ring for a figure this side of that costs a few milliseconds where trusting
a runaway one costs seconds.

## 23. in `observe_block()`

A RING TOO SMALL IS FIXED AT ONCE, AND NOT ONLY DOWNWARDS.

The retune below exists to RECLAIM frames once the host has been watched, and it is
deliberately slow and one-way about it. This is the opposite case and it cannot wait: a
ring sized for less than one callback is drained dry every cycle, which is an audible
click each time - and there was no path to it except gb_revert_retune(self), which only fires
AFTER an underrun has already been heard.

It reaches here because neither number available at the first open is right. CT's Live
DECLARES 256 and hands over 512 in one callback; the declaration under-states, and the
observation is still partial during a project load - which is the least undisturbed
moment there is and the one where a busy CPU splits a burst in two. Both said 256, the
ring came up at 560, and only switching the buffer away and back settled it at 880.

So: whenever the burst actually seen needs more ring than is in force, ask for it. Once
per increase, since observedMaxFrames only ever grows.

## 24. `capture_callback()`

MONO IS WIDENED HERE, on the way into the ring, rather than on the way out.

The ring, the resampler and the drift loop are all stereo, and keeping them that way means
one code path downstream instead of a channel count threaded through every one of them. The
cost is resampling a duplicated channel, which is a few hundred thousand multiplies a second
- nothing beside the clarity of not having a mono variant of the whole chain.

## 25. in `gb_close_capture_locked()`

NOT WHEN WE ARE ABOUT TO REOPEN THE SAME DEVICE. gb_reconfigure(self) closes and reopens, and
handing the buffer back to what it was in between means every reconfigure drives the
device 64 -> 512 -> 64 for no one's benefit. On a USB interface each of those costs over
a second inside CoreAudio, and between the two the device really IS at 512 - which is what
gets read off the panel and reported as "I set 64 and I keep getting 512".

The RECORD is kept, so the eventual real close still hands the device back as it was
found. Only the pointless middle of a reopen is skipped.

A close for a reopening that then never comes (the owner paused, and was turned off meanwhile) would have left the
device at our size for good. `keptDevice` remembers it, and the next close with no `keepSettingsFor` hands it back.

## 26. in `gb_open_capture_locked()`

LEAVE A DEVICE SOMEBODY ELSE IS DRIVING ALONE.

Rate and buffer size are global to the device, so setting either reaches into every other
client of it - the host included. The default has always been to touch neither, but that
protection ended the moment a size was picked in the panel, and the case where it matters
most is the easiest to walk into: a mixer serving as the host's OWN output and as this
plug-in's capture source. There the device's buffer frame size IS the host's block size,
so imposing one is the plug-in setting its own process() call rate on hardware it does not
own - and the smaller the size, the harder every subsequent device change becomes.

Probed BEFORE device_open() below, so what it reports is other clients and never our own
stream. Reported rather than silently obeyed: the panel setting is still whatever the user
chose, and the log says why the device did not take it.
OUR OWN GHOST FIRST. CoreAudio tears an IOProc down asynchronously, so a device we closed
moments ago can still report that it is running - and the probe below reads that as
"another client has it" and declines to touch the buffer.

That is the whole of CT's "I'm attempting to set 64 and getting 512" on project load. The
sequence is: the device opens before the saved buffer size is known, so it comes up at
whatever it was - 512; the restored state then arrives and asks for 64; gb_reconfigure(self)
closes the stream and immediately probes; the probe sees the stream it just closed; the
set is skipped; and 512 stands for the session. Setting 64 by hand later works because by
then the ghost is long gone - which is exactly why retrying "fixed" it, and why the
device is plainly not really shared.

Bounded, so a device that is genuinely being driven by someone else still reaches the
shared path below after a fifth of a second rather than being waited on for ever.
120 ms, not longer, and the reason is the lock this runs under - see the todo about
gb_reconfigure(self)'s scope. Every millisecond spent here is a millisecond the host's main
thread can be blocked in getState().

## 27. in `gb_open_capture_locked()`

The result MATTERS now that it is confirmed rather than assumed - see the note on
device_set_buffer_frames(). A false here is a device that had the size asked of it,
took the call and never changed, which is what "something else already has it open"
looks like from this side.

## 28. in `gb_open_capture_locked()`

SAID OUT LOUD WHEN IT IS NOT WHAT WAS ASKED FOR. Everything downstream uses the real
size - the ring's floor and the device latency both - so the arithmetic was never wrong;
what was missing was anyone being told, and a device silently running eight times the
requested buffer is most of a plug-in's reported latency.

## 29. in `gb_open_capture_locked()`

TWO QUITE DIFFERENT CAUSES, and the range tells them apart. If the size asked for is
inside what the device says it supports, the driver took the call and ignored it -
which is what a device ALREADY OPEN by something else does, because the buffer belongs
to whoever opened it first. If it is outside, the driver simply cannot do it.

## 30. in `gb_open_capture_locked()`

AND IF THE OTHER HOLDER IS ONE OF US, SAY SO BY NAME. A host loads every plug-in
into one process, so the status block this instance publishes into is the same array
every other GenBridge in the session publishes into - which makes "something else has
it open" answerable rather than a shrug. Two instances pointed at one device is an
ordinary thing to end up with, and the second one silently inherits the first one's
buffer.

## 31. in `gb_open_capture_locked()`

THE DECLARATION IS THE FLOOR, AND THE OBSERVATION ONLY EVER RAISES IT HERE.

This used to trust the observation outright, which is wrong at the FIRST open: the burst
measurement needs a whole undisturbed callback to be right, and a project load is the
least undisturbed moment there is. A busy load separates back-to-back calls by more than
half a block, the boundary test reads that as two cycles, and the burst comes out half
what it really is.

Measured by CT: an Analog Rytm at a 64 frame device buffer came up with setpoint 560,
which is 1.25 * (256 + 64 + 128) - a 256 frame callback. Switching the buffer to 128 and
back settled it at 880, which is the same arithmetic on the true 512. Only the first
value was ever wrong, and it was wrong in the direction that underruns.

maxSamplesPerBlock is a contract and is safe to size for; the retune still reclaims the
difference once it has watched for a couple of seconds and can be believed.
ONCE THE OBSERVATION HAS SETTLED, it is the better number and is used as it stands - that
is the whole point of the retune, and a reopen must not throw the reclaimed frames away.
While it is still WATCHING, it is a partial count and only ever raises the declaration.

## 32. in `gb_open_capture_locked()`

THE FLOOR IS ADVICE, NOT A LIMIT — for a setting the user typed. Auto still takes it, and
still adds the margin; an explicit target is now honoured as given, however low.

It is advice because the floor is deliberately conservative and cannot be otherwise: it
covers the WORST phase alignment between two unrelated clocks and the LARGEST block the
host says it may ever ask for, neither of which is what a given session actually does. A
number that pessimistic is worth showing and wrong to impose — clamping silently replaced
what the user asked for with a figure they could not see, which reads as the control not
working.

Safe to allow because the failure is bounded and visible. ring_read() hands the device
silence on an underrun and does NOT advance the read cursor, so the loop still sees the
true depth and pulls to refill; nothing is corrupted and nothing runs away. The panel
already shows fill/setpoint, underruns and resyncs, so too tight a setting reports itself
in the one place the user is looking while they choose it.

## 33. in `gb_open_capture_locked()`

COUNTERS BELONG TO THIS OPEN, NOT TO THE INSTANCE. A buffer or rate change tears the
device down and rebuilds it, and the rebuild resyncs by design - so carrying the old
totals over reports a fault that was actually a setting being changed. Worse, it makes a
latency measurement refuse itself, because it checks those same counters to decide
whether the capture was clean.

## 34. in `gb_open_capture_locked()`

THE OBSERVATION SURVIVES A REOPEN, and this is what stops the retune eating itself.

Telling the host its latency changed makes it deactivate and reactivate the plug-in, which
reopens the device. Resetting the observation there meant: open wide, watch two seconds,
retune, tell the host, get reactivated, open wide again - for ever, with the device torn
down and rebuilt every few seconds and the audio in pieces throughout.

The real block size is a property of the HOST, not of the device, so once known it stays
known and the correct setpoint is used from the first frame. Nothing then changes after
activation, so nothing asks the host to restart anything.

## 35. in `gb_open_capture_locked()`

NOT ARMED FOR A MANUAL SETPOINT. Retuning exists to claw back latency the host's declared
block size overstates, and it does that by REPLACING the setpoint. Against a figure the
user typed that is not a saving, it is the plug-in overruling them a couple of seconds
after they set it — the same silent overrule the clamp above used to do, arriving late.

## 36. in `gb_close_capture_locked()`

HAND THE DEVICE BACK AS WE FOUND IT.

Rate and buffer size are global to the device and nothing put them back, so a device this
plug-in had merely PASSED THROUGH was left reconfigured for everything else on the machine
- including, when it is the host's own device, the host. Switching away from it therefore
did not release it in any meaningful sense.

AFTER device_close(), so our own stream is already gone and the device is not being
reconfigured underneath a running IOProc of ours. The rate is set without waiting for
confirmation: we are on our way out, nothing here depends on it having landed, and the
wait costs up to 800 ms of the caller's time - which on this path is a device change the
user is waiting on.
The snapshot describes a device that is now gone. Cleared here so nothing reports the
latency of a bridge that is no longer running.

## 37. in `gb_close_capture_locked()`

observedMaxFrames DELIBERATELY SURVIVES A CLOSE. The largest block the host has actually
asked for is a property of the HOST, not of the device being closed - so a device change,
or the reactivation that telling the host about a latency change itself provokes, must not
throw the observation away. Resetting it here is what made a reopen go straight back to
the conservative setpoint and re-learn from scratch, which vst3check catches as "a reopen
keeps the tuned setpoint". It is cleared in setupProcessing() instead, and only when the
host declares a different maximum.

## 38. in `gb_bridge_render()`

TRYLOCK, NEVER LOCK, and since 2027-01-02 on a lock of its own (§40). The worker holds this while it tears down and rebuilds the ring,
the resampler and the device - during which none of them may be touched. Blocking here
would stall the host's audio thread on a CoreAudio device open, which is exactly the
kind of thing that makes a DAW drop out. Failing to acquire it means a device change is
in flight, and a block of silence is the right answer.

## 39. Playing out (2027-01-02)

`settings.plays` turns the bridge round: the host's sound goes to the device, on the device's own clock and at its own
rate. The same ring, drift loop and resampler, with the two threads' parts exchanged. The host's block writes the ring
(`capture_bridge_play()`) and the device's callback reads it through the resampler (`play_callback()`), so the drift loop
runs on the device's thread and a start fades in over 128 frames.

- The ring holds the host's frames; the setpoint, the floor and every latency figure stay in the device's, so one set of
  formulas serves both directions.
- `capture_bridge_play()` answers false when nothing took the block. The plug-in then hands the host its own sound, so a
  track never goes silent because a card was unplugged or is still opening.
- A ring that refuses a block means the host runs faster than the device can play (an export the host did not announce)
  or the device has stopped. The sound goes to the host from then on, until a second of it takes at least 0.9 s.
- A device can take a second or more to start. Until its first callback nothing is put in the ring, the host gets
  silence and no fault is counted; after `PLAY_START_SECONDS` without one, the host gets its sound back.
- One channel is the average of the two sides.

## 40. `renderLock` (2027-01-02)

The audio thread used to try `configLock`, which a host's save holds while it writes the state. A save at the wrong
moment cost a block of sound. `renderLock` is held only around the exchange of the ring, the resampler and the stream,
always inside `configLock`, and is the only one the audio thread tries.

## 41. Late host calls (2027-01-02)

A busy host calls late and then catches up. The ring is then briefly low for a reason that has nothing to do with the
two clocks. The loop and the resync test now allow for how far a call is behind the steadiest grid seen
(`observe_lateness()`); the grid itself may only move later by `STEADY_FOLLOW`, 200 parts per million, more than two
clocks ever differ.

## 42. A larger burst is believed the second time (2027-01-02)

Two calls close together look like a host that hands over two blocks per callback. One catching-up call was enough to
retune the buffer, which is a short silence and a new latency. A size has to come twice within four callbacks now.

## 43. The margin is in milliseconds (2027-01-02)

The floor had `2 * RESAMPLER_TAPS` in it, 128 frames: 2.7 ms at 48 kHz and half that at 96 kHz, for no reason tied to
what it guards against, which is a late callback. It is 1.5 ms capturing and 2.5 ms playing out. Measured by simulating
a busy host and a jittery device over the sizes from 32 to 512: with §41 and §42 in place the worst case at 48 kHz keeps
29 frames spare on the shorter buffer, where the old code ran 5 short on the longer one. At 96 kHz one extreme case
(512 against 32) still runs short, by less than before.

## 44. A rate that is still moving (2027-01-02)

A device whose rate is handed back does not change at once; the built-in speakers take several hundred milliseconds. A
reopen in that time read the old rate, believed it, and then had the rate move underneath it: an endless run of short
gaps. The release remembers what it asked for, and the next open waits for it, a second at most and without
`configLock`. `capture_bridge_rate_moved()` covers the same thing done by another program: asked by the worker when the
buffer has started again, and not more than once in five seconds.
