# synthlibPresets.c

## 1. One list of presets (2026-12-20)

A list is 128 slots, as program changes number them. The factory's presets fill the first slots, in the plug-in's own order, gaps closed; the user's stored presets go over any slot, factory or empty, and live in
one text file in `~/Library/Application Support/<product>/` (`$XDG_CONFIG_HOME` or `~/.config` elsewhere) that every
copy of the plug-in in every host shares. Only the user's slots are in the file, so a factory preset the user has not
stored over follows the build, and removing a stored one brings the factory's back.

A plug-in names in its `tSlpDesc` the parameters a preset holds, in its own order; anything else (Headroom, the
outputs, the sequencer's Sync, a performance control such as Hold) is left as it is when a preset loads. A
parameter a preset does not mention loads at its default. A drum machine has two lists, kits and patterns; a
pattern's own data (`extraSize` bytes) is read and written by the plug-in's three `extra` calls.

## 2. The text

```
slot 12
name = My Kit
BD Tune = 140
SD Tone = 96
word 0 1 4 80
```

`Title = value` is the parameter's plain value, as its dial shows it, so the file can be read and edited by hand.
The factory's text, compiled in, writes `Title @ step` instead, the step of a listed or stepped parameter (value /
range for a continuous one). Lines neither form takes are the plug-in's own
(a pattern's).

## 3. Threads

The bank sits behind a mutex. One writer thread serves every list (up to 32, since 2026-12-22; it was one each, up to 4): it writes a list's file 250 ms after a store (to a `.tmp`, then
renamed), and reads it again when another process has written it. The editor takes the lock and waits; the audio
thread only tries it (`slp_get(..., wait false)`), and a busy lock leaves a program change for the next block.

## 4. Program changes

A plug-in's hidden Program parameter (`SYNTHLIB_PARAM_PROGRAM`) is what a host's MIDI program change moves. It
recalls only when its value changes: hosts re-send every parameter freely, and a re-sent Program would otherwise
load a preset over a project as it opens. The recall, on the audio thread, sets each parameter that differs and
tells the host of it, as an edit would. A program change loads a kit, never a pattern.

## 5. Opening on the first preset (2026-12-20)

A new instance opens on each list's first factory preset (the owner), not on the parameters' own defaults:
`slp_opening` reads slot 1's factory text - never the user's store over it - into the defaults of a copy of the
plug-in's parameter table, which the plug-in hands the wrapper, and the preset's own data (a pattern) into the
instance's. The list's own table keeps the original defaults, because a preset fills only the values its text names
and clears the rest to them. The instance's slot starts at 1. When a host restores a saved state, it is looked up again (§6).

A list with no factory presets (the public plug-ins) opens on the user's own slot 1 instead, when the file has one
(owner, 2026-12-21): read straight from the file, as the bank is not open yet at load. `slp_opening` answers whether
there was a first preset, so the plug-in sets its slot to 1 only then.

## 6. A restored state's preset (2026-12-25)

A saved state may be anything, so until this date a plug-in's slot went back to none when one was restored, and the preset
bar showed no name although the sound was that preset's, untouched. `slp_find` looks for the slot whose values, and data of
its own, are the ones the state brought. The slot shown before is tried first, as two may hold the same. Nothing is saved for
it: a preset changed since then is rightly not found.

## 7. Finding a title (2026-12-31)
Lines name their parameter by title. A list hashes its titles when it is joined, and a line is looked up there; a title not found is then sought one by one, as
before. With 31 banks and thousands of parameters, opening the first instance went from 3.5 s to 0.12 s. `slp_opening()` runs before there is a list and does without.
