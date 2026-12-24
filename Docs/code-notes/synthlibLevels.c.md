# synthlibLevels.c

## 1. What it taps (2026-12-20)

What leaves the plug-in by its main output, last: after the Headroom, the drum machines' Volume and any fade. A
drum machine's own outputs (GLOBAL's OUTPUTS) are not metered; the owner asked for the main output's meter first.
The audio thread writes the output into a SynthLib tap (`synthlibTap.c`) and raises `clipped` when a sample on
either side reaches full scale (|x| >= 1), as OneShot does.

## 2. The oscilloscope's note

A synth passes every note on and off; the scope then holds one cycle of the lowest note held still
(`meterView.c.md` §3). The drum machines pass none, and the scope searches for a cycle freely.

## 3. The drawing

From a panel's drawBefore hook, after the title: the CLIP lamp 12 units after the product's name, lit for 1.5 s
after the audio thread last saw full scale; and the AllAlikes' levels (`synthlib_levels_draw()`: the scope, then
the left and right meters), 102 by 32 units at the canvas's right margin. Same sizes, colours and hold as
OneShot's, so every plug-in that uses it looks alike.

## 4. Checked

In a test host that plays a note every half second: every panel draws the lamp and the levels, a synth's saw
holds still, a drum's kick swings. None of the plug-ins first using it reaches full scale at its own extremes, so the lamp was checked once with a
test threshold of 0.3, built, seen lit, and put back to full scale.

## 5. A voice's own output (2026-12-20)

`sllv_pair_draw()` draws a left and right meter from a SynthLib tap, centred in the area given, with the same
reading and fall as the main ones. A drum machine keeps a tap per voice, written with that voice's own
output pair after the Headroom (only when the host gives the plug-in that output), and draw each pair under the
voice's MAIN/OWN button on GLOBAL through SynthLib's `drawBeside` hook (`synthlibPanelUi.md` §17). A voice on MAIN
sends nothing to its own output, so its meters stay dark.

## 6. Two taps (2026-12-24)
`sllv_draw_taps()` is the same lamp, scope and meters for a plug-in that taps its voices before its effects as well: the scope and
first meter show the voices, the pair the output. With one tap given twice there is no first meter. The seven Alikes with a
real instrument each had a copy. In a plug-in's effect variant (`synthlib_panel_ui_is_effect()`) neither draws: the engine they show is not
playing.
It returns where the title and lamp end, for a preset bar that must start after them.
