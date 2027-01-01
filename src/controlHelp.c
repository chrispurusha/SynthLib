/*
 * SynthLib - what a control does, by its name and the section it stands in: the words of its tooltip.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/controlHelp.c.md - "// notes §k" refers there.

#include "controlHelp.h"

#include <ctype.h>
#include <string.h>

#define COUNT(a)    (sizeof(a) / sizeof((a)[0]))

// *INDENT-OFF*
// notes §2: among rows for a section the first that fits is used;
// a NULL help stops the search
static const tSynthLibHelp kHelp[] = {
    {"* TO *|* INTO *", "*", "How far this one is moved by what the section is named after. At zero it is left alone."},
    {"*BY", "*", "How far this moves it. At zero it leaves it alone."},
    {"WHEEL*|*BY WHEEL|*BY AFTERTOUCH|*BY PRESSURE|*BY VELOCITY|AFTERTOUCH*|VELOCITY|VELOCITY:*|KEYBOARD:*|PRESSURE*", "*", "How far this moves the setting it is named after. At zero it leaves it alone."},
    {"PLUG-IN|OUTPUT|QUALITY", "Anti-alias", "Rounds off the sharpest edges so that high notes do not fold back as harsh, out-of-tune tones. Off is how the hardware behaves."},
    {"PLUG-IN|OUTPUT", "Headroom", "Lowers the whole output by this much, so that loud chords stay clear of clipping."},
    {"PLUG-IN|OUTPUT|EVERYONE", "Tails", "On lets the last note and its echoes ring on with the old sound when another is loaded. Off cuts them short."},
    {"PLUG-IN|OUTPUT|PLAY*|KEYBOARD", "Voices|Polyphony", "The most notes that can sound at once. Fewer uses less of the computer; more keeps long notes from being cut off."},
    {"PLUG-IN|PERFORMANCE|TUNING|MASTER", "Tune|Master Tune|Fine Tune", "Tunes the whole instrument up or down a little, to match others."},
    {"PLUG-IN", "Osc Reset", "Starts the oscillators at the same point for each note, so every attack is alike. Off lets them run free, as in an analogue synth."},
    {"PLUG-IN", "Same Note", "What happens when a note is played again while it still sounds: use its voice again, or take another."},
    {"PLUG-IN", "Maths", "Floating point is faster; fixed point follows the rounding of the hardware."},
    {"PLUG-IN", "Aftertouch", "Whether pressure on the keys reaches the sound."},
    {"PLUG-IN", "Oversample", "Works at a higher rate inside, for cleaner highs. Uses more of the computer."},
    {"PLUG-IN", "Keep Wheel", "Keeps the mod wheel where it was saved. Off starts it at rest when the project opens."},
    {"HARDWARE", "Link", "Joins this panel to the real instrument: turning a control here turns it there."},
    {"HARDWARE", "Engine", "Whether the plug-in makes its own sound while it is linked to the instrument."},
    {"HARDWARE", "Notes", "Sends the notes you play on to the instrument."},
    {"HARDWARE", "Channel", "The MIDI channel the instrument listens on."},
    {"HARDWARE", "CC In", "Lets the instrument's own knobs turn the controls here."},
    {"HARDWARE", "Device*", "The instrument's SysEx device number, as set in its own menu."},
    {"SUB*|*OSC*|*VCO*|STD*|*OSC / *|*CARRIER*|*MODULATOR*", "Octave|Oct|Range|Footage|Feet", "Moves it up or down by whole octaves."},
    {"*OSC*|*VCO*|STD*|*SUB*|*CARRIER*|*MODULATOR*|*PITCH*", "Semi|Semitone|Semitones|Coarse|Crs|Semi Tone", "Tunes it up or down by semitones."},
    {"*OSC*|*VCO*|STD*|*SUB*|*CARRIER*|*MODULATOR*|*PITCH*|*DRAWBAR*", "Fine|Fine Tune|Cents", "Tunes it by fractions of a semitone. A little away from another oscillator makes the two beat slowly."},
    {"*UNISON*|VOICE*", "Detune|Spread|Det", "How far apart the stacked voices are tuned. More is wider and thicker."},
    {"*OSC*|*VCO*|STD*|*SUB*", "Detune|Det", "Tunes it slightly away from the others, so they beat against one another and sound fuller."},
    {"*SWEEP*|BODY", "Width", NULL},
    {"*OSC*|*VCO*|STD*|*SUB*", "Width|PW|Pulse Width|PWidth|P.Width|Pulse W*", "How long the pulse stays up in each cycle. Half is hollow and square; towards either end is thin and nasal."},
    {"*OSC*|*VCO*|STD*|*SUB*", "PWM Speed|PWM Rate", "How fast the pulse width moves."},
    {"*OSC*|*VCO*|STD*|*SUB*", "PWM Src|PWM Source", "What moves the pulse width."},
    {"*OSC*|*VCO*|STD*|*SUB*", "PWM*|PW Mod*|PW Int", "How far the pulse width is moved by its modulator, for a slowly shifting, chorus-like tone."},
    {"*SWEEP*", "Shape", NULL},
    {"*OSC*|*VCO*|STD*|*CARRIER*", "Wave|Waveform|Shape|Wave Form", "The waveform it plays: its basic tone before the filter."},
    {"SUB*", "Wave|Waveform|Shape", "The waveform of the sub oscillator, which plays below the main one."},
    {"*OSC*|*VCO*", "Keytrk|Keytrack|Key Track|Kbd|KBT|KB Track", "On follows the keyboard. Off plays one pitch whichever key is held."},
    {"*OSC*|*VCO*", "Sync|Hard Sync|Osc Sync", "Restarts this oscillator with each cycle of another. Changing its pitch then changes the tone instead, hard and bright."},
    {"*OSC*|*VCO*", "FM|FM Amount|FM Amt|FM Depth|FM Int", "How far another oscillator bends this one's pitch at audio speed. A little adds edge; a lot turns to bells and noise."},
    {"*OSC*|*VCO*|MIX*|LEVELS", "Ring|Ring Mod|RingMod|Ring Level", "The level of two oscillators multiplied together: metallic, with pitches neither one plays."},
    {"*OSC*|MIX*", "Level|Volume|Vol", "How loud it is in the mix. Loud oscillators also push the filter harder."},
    {"*VPM CARRIER*|*CARRIER*", "Level", "How loud the carrier is: the oscillator you hear."},
    {"*MODULATOR*", "Level", "How hard the modulator bends the carrier. More is brighter and richer."},
    {"*NOISE*", "Level|Volume|Vol", "How much noise is mixed in."},
    {"*NOISE*", "Color|Colour|Tone", "The tone of the noise, from dull to bright."},
    {"MIX*|LEVELS|WAVE MIX", "Osc #|Osc#|VCO #|Oscillator #|O#", "How loud this oscillator is in the mix."},
    {"MIX*|LEVELS|*OSC*", "Noise|Noise Level|Noise Lvl", "How much noise is mixed in, for breath, wind and drums."},
    {"MIX*|LEVELS|*OSC*", "Sub|Sub Osc|Sub Level", "How much of the sub oscillator, which plays below, is mixed in."},
    {"MIX*|LEVELS", "Ext|External|Ext In|Audio In", "How much of the sound coming in from outside is mixed in."},
    {"*OSC*|MIX*", "Balance|Osc Mix|Oscmix|Osc Bal|Mix", "The balance between the two oscillators."},
    {"*UNISON*|*MIX*|*VOICE*", "Unison", "Plays several slightly detuned copies of each note, for a wider, thicker sound."},
    {"*OSC*|VOICE*|PLUG-IN|*UNISON*", "Phase", "Where in its cycle the waveform starts."},
    {"*OSC*|WAVES", "Table|Wavetable|Wave Table", "The set of waves it plays from."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*LFO*", "Cutoff", NULL},
    {"*HP*|*HIGH*PASS*|HPF", "Cutoff|Freq|Frequency", "Everything below this is turned down. Raise it to thin the sound."},
    {NULL, "Cutoff|Cutoff Freq*|Cut Off|CutOff", "Where the filter starts to cut. Lower is darker, higher is brighter."},
    {"*FILTER*|*VCF*", "Freq|Frequency|Freq #|Cutoff #|Frequency #", "Where the filter starts to cut. Lower is darker, higher is brighter."},
    {NULL, "Resonance|Reso|Res|Emphasis|Peak Res|Resonance #|Reso #", "Stresses the frequencies around the cutoff. High settings whistle as the cutoff moves."},
    {"*filter*env*|*env*filter*|*filter*eg*|*fenv*|vcf env*|vcf: env*", "Type|Mode", NULL},
    {"*FILTER*|*VCF*", "Type|Mode|Filter Type", "What the filter keeps: low-pass the lows, high-pass the highs, band-pass the middle."},
    {"*FILTER*|*VCF*", "Slope|Poles|Pole|dB/Oct", "How steeply the filter cuts beyond the cutoff. Steeper sounds rounder and darker."},
    {"*FILTER*|*VCF*", "Drive|Overdrive|Dist|Saturation", "Pushes the sound harder into the filter, for warmth and then distortion."},
    {"*FILTER*|*VCF*|*OVERDRIVE*", "Keytrack|Key Track|Keytrk|Kbd|KB Track|KBT|Key|Kybd|Key Follow|Kbd Track|Track", "How far the cutoff follows the keyboard, so high notes stay as bright as low ones."},
    {"*FILTER*|*VCF*", "Env|Env Amt|Env Amount|EG|EG Amt|EG Int|Env Mod|Env Int|Env #|Envelope|Env Depth|EG Amount|Contour", "How far the envelope moves the cutoff for each note. Below zero moves it down."},
    {"*FILTER*|*VCF*", "LFO|LFO Int|LFO Amt|LFO Amount|LFO #|LFO Depth|LFO # Int", "How far the LFO moves the cutoff up and down."},
    {"*FILTER*|*VCF*", "Velocity|Vel|Velo|Vel Int|Vel Amt|Key Vel", "How much harder playing opens the filter."},
    {"*FILTER*|*VCF*", "Trim|Input|In Level|Input Level", "The level going into the filter. More drives it harder."},
    {"*FILTER*", "Morph", "Moves between the filter's shapes without a step."},
    {"*FILTER*", "Spread|Separation|Offset", "How far apart the two filters' cutoffs stand."},
    {"*FILTER*", "Routing|Link|Config*|Parallel", "How the two filters are connected: one after the other, or side by side."},
    {"*filter*env*|*env*filter*|*filter*eg*|*fenv*|vcf env*|vcf: env*", "Attack|A|Att|Atk|Attack Time", "How long the filter takes to open when a note starts."},
    {"*filter*env*|*env*filter*|*filter*eg*|*fenv*|vcf env*|vcf: env*", "Decay|D|Dec|Decay Time|Decay #", "How long the filter takes to close from its peak to the sustain level."},
    {"*filter*env*|*env*filter*|*filter*eg*|*fenv*|vcf env*|vcf: env*", "Sustain|S|Sus|Sustain Level", "How far open the filter stays while the note is held."},
    {"*filter*env*|*env*filter*|*filter*eg*|*fenv*|vcf env*|vcf: env*", "Release|R|Rel|Release Time", "How long the filter takes to settle after the key is let go."},
    {"*filter*env*|*env*filter*|*filter*eg*|*fenv*|vcf env*|vcf: env*", "Amount|Amt|Depth|Env Amount|EG Int|Int|Intensity", "How far this envelope moves the cutoff. Below zero moves it down."},
    {"*filter*env*|*env*filter*|*filter*eg*|*fenv*|vcf env*|vcf: env*", "Velocity|Vel|Vel Int", "How much harder playing deepens the filter's movement."},
    {"*amp*env*|*env*amp*|*amp*eg*|*volume env*|*vca*|amp|amplifier|volume", "Attack|A|Att|Atk|Attack Time", "How long a note takes to reach full level. Short is sharp, long fades in."},
    {"*amp*env*|*env*amp*|*amp*eg*|*volume env*|*vca*|amp|amplifier|volume", "Decay|D|Dec|Decay Time|Decay #", "How long a note takes to fall from its peak to the sustain level."},
    {"*amp*env*|*env*amp*|*amp*eg*|*volume env*|*vca*|amp|amplifier|volume", "Sustain|S|Sus|Sustain Level", "The level a note holds while the key is down."},
    {"*amp*env*|*env*amp*|*amp*eg*|*volume env*|*vca*|amp|amplifier|volume", "Release|R|Rel|Release Time", "How long a note takes to fade after the key is let go."},
    {"*amp*env*|*env*amp*|*amp*eg*|*volume env*|*vca*|amp|amplifier|volume", "Velocity|Vel|Vel Int|Velo|Key Vel", "How much louder harder playing is. At zero every note is equally loud."},
    {"*COMPRESS*|*LIMIT*|*DUCK*|*GATE*", "Attack|Att|Atk", "How quickly it acts once the sound passes the threshold."},
    {"*COMPRESS*|*LIMIT*|*DUCK*|*GATE*", "Release|Rel", "How quickly it lets go once the sound falls back."},
    {"*COMPRESS*|*LIMIT*|*DUCK*|*GATE*", "Threshold|Thresh|Thrs|Sens|Sensitivity", "The level at which it starts to act."},
    {"*COMPRESS*", "Ratio|Rat", "How firmly levels over the threshold are held back."},
    {"*COMPRESS*", "Makeup|Make Up|Gain|Output|Out Level", "Brings the level back up after compression."},
    {NULL, "Attack|Att|Atk|Attack Time", "How long it takes to rise once triggered."},
    {NULL, "Decay|Dec|Decay Time", "How long it takes to fall from its peak."},
    {NULL, "Sustain|Sus|Sustain Level", "The level held while the key is down."},
    {NULL, "Release|Rel|Release Time", "How long it takes to die away after the key is let go."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Hold", "How long it stays at its peak before it starts to fall."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*|*LFO*", "Delay|Del", "The wait after a note starts before it begins."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Start|Start Lvl|S.Level", "The level it starts from."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Break|Brk Lvl|Break Lvl|B.Level", "The level it falls to after the attack, before the slope to sustain."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Slope|Slope Time", "How long it takes from the break level to the sustain level."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "End|R.Level|Rel Lvl", "The level it ends at after the key is let go."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Att Lvl|Attack Lvl|A.Level|Peak", "The level reached at the end of the attack."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Loop", "Starts again from the attack when it reaches the end, for a repeating movement."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Repeats|Repeat", "How many times it runs for each note."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Trigger|Trig|Retrig|Legato|Trig Mode", "Whether each new key restarts it, or only one played after all keys are up."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Exp Att|Exp Attack", "Bends the attack, so that it starts slowly and ends fast."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Invert", "Turns the envelope upside down."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Key|Keytrack|Kbd|Key Track", "Makes it run faster on high notes, as plucked and struck instruments do."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "BPM Sync|Sync|Tempo Sync", "Counts its times in beats, following the tempo."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Quantise|Quantize", "Moves in steps instead of smoothly."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Velocity|Vel|Velo|Vel Int", "How much harder playing makes it reach further."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Dest|Destination|To", "What this envelope moves."},
    {"*ENV*|EG*|*EG|*EG #|* EG *|*ENVELOPE*", "Amount|Amt|Depth|Int|Intensity", "How far this envelope moves what it is sent to. Below zero moves it the other way."},
    {"*LFO*", "Synced Rate|Sync Rate|Divisor|Division|Clock Rate", "The length of one cycle in beats, while it follows the tempo."},
    {"*LFO*", "Rate|Speed|Freq|Frequency|Spd|Freq. Rate", "How fast this LFO goes round."},
    {"*LFO*", "Shape|Wave|Waveform|Type", "The path it takes: smooth, a ramp, a jump between two levels, or random."},
    {"*LFO*", "Amount|Amt|Depth|Int|Intensity|Dep", "How far this LFO moves what it is sent to."},
    {"*LFO*", "Dest|Destination|To", "What this LFO moves."},
    {"*LFO*", "Sync|Clock|Tempo|BPM Sync|Clock Sync|LFO Sync|Tempo Sync|MIDI Sync", "Keeps it in step with the tempo."},
    {"*LFO*", "Key Sync|Keysync|Key Trig|Trigger|Retrig|KBS|Trig|Key", "Starts it again with each note. Off lets it run on regardless."},
    {"*LFO*", "Phase|Start|Start Phase", "Where in its cycle it starts."},
    {"*LFO*", "Fade|Fade In|Attack", "How long it takes to reach full depth after a note starts."},
    {"*LFO*", "Mono|Common|Global", "One LFO for every voice, so they all move together. Off gives each voice its own."},
    {"*LFO*", "Offset", "Moves its middle up or down, so it sways to one side."},
    {"*LFO*", "Invert", "Turns it upside down."},
    {"*LFO*", "Mode", "How it runs: freely, once for each note, or in time with the tempo."},
    {"*LFO*", "Keytrack|Keytrk|Kbd|Key Track", "Makes it run faster on higher notes."},
    {"*LFO*", "Smooth|Slew|Lag|Soften", "Rounds off its corners and jumps."},
    {"*LFO*", "Symmetry|Contour|Skew|Width", "Leans the shape to one side: a triangle towards a saw, a square towards a pulse."},
    {"*LFO*", "Times", "How many cycles it lasts."},
    {"*LFO*", "Base|Note", "The note value one cycle is counted in."},
    {"*VIBRATO*", "Rate|Speed", "How fast the pitch wavers."},
    {"*VIBRATO*", "Amount|Depth|Amt|Int|Intensity", "How far the pitch wavers."},
    {"*VIBRATO*", "Source|Src", "What brings the vibrato in."},
    {"*GLIDE*|*PORTA*", "Rate|Time|Speed|Glide|Portamento|Amount", "How long one note takes to slide to the next."},
    {"*GLIDE*|*PORTA*", "Mode|Type", "How notes slide into one another: not at all, always, or only when played overlapping."},
    {"*GLIDE*|*PORTA*|*BEND*", "Fingered|Legato|Auto", "Slides only between notes that overlap."},
    {"*GLIDE*|*PORTA*", "Curve", "Whether the slide is even, or quick at first and slow at the end."},
    {NULL, "Glide|Portamento|Porta|Glide Time|Portamento Time|Porta Time", "How long one note takes to slide to the next."},
    {NULL, "Glide Mode|Porta Mode|Portamento Mode", "How notes slide into one another: always, or only when played overlapping."},
    {"VOICE*|COMMON|PLAY*|KEYS|KEYBOARD|*MODE*", "Priority|Note Priority", "Which note sounds when more are held than can play: the last, the lowest or the highest."},
    {"VOICE*|COMMON|PLAY*|KEYS|KEYBOARD|VOICING", "Mode|Play Mode|Key Mode|Voice Mode|Poly*|Keyboard Mode|Assign*", "How notes are played: several at once, one at a time, or one at a time without restarting when they overlap."},
    {"VOICE*|COMMON|PLAY*|KEYS|*UNISON*|PLUG-IN", "Unison|Unison Voices|Voices|Stack", "How many voices each note uses. More is thicker, and leaves fewer notes."},
    {"*UNISON*", "Width|Stereo|Pan|Pan Spread|Stereo Spread", "How far the stacked voices spread between left and right."},
    {"VOICE*|COMMON|PLAY*|KEYS|*UNISON*", "Legato|Single Trig*|Trigger|Retrig|Multi Trig", "Whether a note played before the last is let go starts its envelopes again."},
    {"COMMON|PLAY*|KEYS|KEYBOARD|PERFORMANCE", "Hold|Latch|Key Hold", "Keeps notes sounding after the keys are let go."},
    {"*KEYS*|*PLAY*|*PERFORM*|*TRANSPOSE*|TUNING|VOICE", "Transpose|Transp|Octave|Oct Shift", "Moves everything you play up or down."},
    {NULL, "Bend|Bend Range|PB Range|Pitch Bend|PitchBend|Bend Rng|Bend Up|Bend Dn|Bend Down|Wheel Range", "How far the pitch wheel bends, in semitones."},
    {"*ARP*", "On|Arp|Active|Run|Arpeggiator", "Plays the keys you hold one after another, in time with the tempo."},
    {"*ARP*", "Mode|Direction|Dir|Order|Algorithm|Type", "The order the held notes are played in."},
    {"*ARP*", "Range|Octave|Octaves|Oct", "How many octaves the run climbs before it starts again."},
    {"*ARP*", "Rate|Clock|Speed|Resolution|Divisor|Division|Time Base|Tempo", "The length of each step in beats."},
    {"*ARP*", "Gate|Length|Gate Time|Note Length", "How long each note lasts within its step."},
    {"*ARP*", "Pattern|Pattern #|Rhythm", "The rhythm the notes are played in."},
    {"*ARP*", "Latch|Hold", "Keeps the run going after the keys are let go."},
    {"*ARP*", "Key Sync|Keysync|Sync|KBS|Kbd Sync", "Starts the run again when new keys are played."},
    {"*ARP*|*SEQ*|*TIMING*|*RHYTHM*|*PATTERN*|*BEAT*|EVERYONE", "Swing|Shuffle|Groove", "Delays every other step, so straight steps lean towards a shuffle."},
    {"*ARP*", "Velocity|Vel", "How loud its notes are: as played, or all the same."},
    {"*SEQ*", "Run|On|Play", "Starts the sequencer, in time with the tempo."},
    {"*SEQ*|*PATTERN*|*RHYTHM*|*TIMING*", "Length|Steps|Last Step", "How many steps are played before it starts again."},
    {"*SEQ*|*PATTERN*|*TIMING*", "Rate|Scale|Resolution|Clock|Division|Speed", "The length of each step in beats."},
    {"*SEQ*", "Accent", "How much louder accented steps are."},
    {"*SEQ*", "Flam", "How far apart the two strokes of a flam are."},
    {"*SEQ*|TIMING|TB-*", "Transpose", "Moves the pattern up or down by semitones."},
    {"RANDOMIZ*", "*", "How much of this the next throw of the dice may change."},
    {"*delay*|*echo*", "Time|Delay|Delay Time|Length|Time L|Time R|Left|Right|L Time|R Time", "How long before the sound comes back."},
    {"*delay*|*echo*", "Feedback|FB|Fbk|Regen|Repeats|Feedb", "How much of each repeat is fed back for another. Near the top they hardly die away."},
    {"*delay*|*echo*", "Sync|Tempo|Clock|Tempo Sync|BPM Sync|BPM", "Counts the time in beats, following the tempo."},
    {"*delay*|*echo*", "Note|Base|Division|Clocked|Divisor|Synced Time", "The length of each repeat in beats, while it follows the tempo."},
    {"*delay*|*echo*", "Times", "How many of that note value each repeat lasts."},
    {"*delay*|*echo*", "Spread|Width|Stereo|Ping|Ping Pong|Ping-Pong|PingPong", "How far the repeats spread between left and right."},
    {"*delay*|*echo*", "Color|Colour|Tone|Damp|Damping|Hi Damp|High Damp", "How dull each repeat grows."},
    {"*delay*|*echo*", "Low Damp|Lo Damp", "How thin each repeat grows."},
    {"*delay*|*echo*", "Ratio", "The right side's time against the left's."},
    {"*delay*|*echo*", "LFO|Mod|Mod Depth|Depth|Wobble|Wow", "How far the repeats waver in pitch."},
    {"*delay*|*echo*", "Rate|Mod Rate|Speed", "How fast the repeats waver."},
    {"*reverb*", "Time|Decay|Rev Time|Reverb Time|Length", "How long the reverb takes to die away."},
    {"*reverb*", "Size|Room Size", "How large the space is."},
    {"*reverb*", "Pre Delay|Predelay|Pre-delay|Pre Dly|PreDly", "The gap between the sound and its reverb. More keeps the sound clear in front."},
    {"*reverb*", "Damp|Damping|Hi Damp|High Damp|Color|Colour|Tone", "How quickly the highs die away. More is a softer, darker space."},
    {"*reverb*", "Low Damp|Lo Damp", "How quickly the lows die away."},
    {"*reverb*", "Type|Mode|Algorithm", "The kind of space."},
    {"*reverb*", "Diffusion|Diff", "How smoothly the echoes blur together."},
    {"*chorus*|*flang*|*phas*|*ensemble*|*rotary*", "Rate|Speed|Spd|Freq|Frequency", "How fast it sweeps."},
    {"*chorus*|*flang*|*phas*|*ensemble*|*rotary*", "Depth|Dep|Dpth|Amount|Mod Depth|Sweep", "How far it sweeps. More is stronger and less in tune."},
    {"*chorus*|*flang*|*phas*|*ensemble*|*rotary*", "Feedback|FB|Fbk|Reso|Resonance", "How much is fed round again, for a sharper, more ringing tone."},
    {"*chorus*|*flang*|*phas*|*ensemble*|*rotary*", "Delay|Time|Pre Delay|Base", "The delay it sweeps around. Short is hollow, longer is a doubling."},
    {"*chorus*|*flang*|*phas*|*ensemble*|*rotary*", "Phase|Spread|Width|Stereo", "How far the left and right sweeps stand apart. More is wider."},
    {"*chorus*|*flang*|*phas*|*ensemble*|*rotary*", "Stages|Poles|Notches", "How many notches it cuts."},
    {"*chorus*|*flang*|*phas*|*ensemble*|*rotary*", "Type|Mode", "Which kind of sweep is used."},
    {"*DIST*|*DRIVE*|*OVER*|*SATUR*|*AMP*|*FUZZ*", "Drive|Amount|Gain|Dist|Depth|Distortion", "How hard the sound is pushed. More is louder, dirtier and more even."},
    {"*DIST*|*DRIVE*|*OVER*|*SATUR*|*FUZZ*", "Type|Curve|Shape|Mode", "How it distorts: soft and round, or hard and buzzy."},
    {"*DIST*|*DRIVE*|*OVER*|*SATUR*|*FUZZ*", "Tone|Treble|High Cut|Color|Colour|Lp|Low-pass", "How bright the distortion is."},
    {"*DIST*|*DRIVE*|*OVER*|*SATUR*|*FUZZ*", "Output|Level|Volume|Out", "The level coming out, to make up for the loudness drive adds."},
    {"EQ*|*-EQ*|* EQ*|*PEQ*|*EQUAL*", "Low|Bass|Low Gain|LowG|Lo Gain", "Turns the lows up or down."},
    {"EQ*|*-EQ*|* EQ*|*PEQ*|*EQUAL*", "High|Treble|High Gain|Hi G|Hi Gain", "Turns the highs up or down."},
    {"EQ*|*-EQ*|* EQ*|*PEQ*|*EQUAL*", "Mid|Middle|Mid Gain|MidG", "Turns the middle up or down."},
    {"EQ*|*-EQ*|* EQ*|*PEQ*|*EQUAL*", "Low Freq|Lo Freq", "The frequency below which Low acts."},
    {"EQ*|*-EQ*|* EQ*|*PEQ*|*EQUAL*", "High Freq|Hi Freq", "The frequency above which High acts."},
    {"EQ*|*-EQ*|* EQ*|*PEQ*|*EQUAL*", "Mid Freq|Frequency|Freq|Centre|Center", "The middle of the band it turns up or down."},
    {"EQ*|*-EQ*|* EQ*|*PEQ*|*EQUAL*", "Q|Low Q|High Q|Mid Q|Width", "How narrow the band is. Higher touches less either side."},
    {"EQ*|*-EQ*|* EQ*|*PEQ*|*EQUAL*", "Gain", "Turns the band up or down."},
    {"*WAH*|*TALK*", "Top", "The highest the sweep goes."},
    {"*WAH*|*TALK*", "Bottom", "The lowest the sweep goes."},
    {"*WAH*", "Low Freq", "The lowest the sweep goes."},
    {"*WAH*", "High Freq", "The highest the sweep goes."},
    {"*COMB*", "Feedback|FB", "How much is fed round again, for a longer, more pitched ring."},
    {"*RING*", "Freq|Frequency", "The pitch the sound is multiplied by."},
    {"*DECIM*|*LO-FI*|*CRUSH*|*BIT*", "Bits|Bit|Bit Depth|Resolution|BRR", "How finely levels are measured. Fewer bits are grittier and noisier."},
    {"*DECIM*|*LO-FI*|*CRUSH*|*BIT*|FX*", "Rate|Sample Rate|Freq|Sampling|SRR", "How often the sound is sampled. Lower adds dull, metallic tones."},
    {NULL, "Dry / Wet|Dry/Wet|Wet / Dry|Wet/Dry|Dry Wet|D/W", "The balance between the plain sound and the effect."},
    {"*CHOR*|*FLANG*|*PHAS*|*DELAY*|*REVERB*|*DIST*|*FX*|*EFFECT*|*ENSEMBLE*|*ROTARY*|*COMB*|*FILTERBANK*|*LO-FI*|*EQUAL*|*COMPRESS*|*TREM*|*WAH*|*DRIVE*|*VOCODER*|*DECIM*|*TALK*|*EXCIT*|*PAN*", "Mix|Balance|Bal|Amount|Level|Wet|Wet Level|Effect", "How much of the effect is heard against the plain sound."},
    {"*CHOR*|*FLANG*|*PHAS*|*DELAY*|*REVERB*|*DIST*|*FX*|*EFFECT*", "Send|Reverb|Delay|Chorus|Send #|Send Level", "How much of the sound is sent to this effect."},
    {"*CHOR*|*FLANG*|*PHAS*|*DELAY*|*REVERB*|*DIST*|*FX*|*EFFECT*|EQ*|*-EQ*|* EQ*|*PEQ*|*EQUAL*|*COMPRESS*|*DRIVE*", "On|On / Off|Active|Enable|Switch|Bypass|Sw", "Switches the effect in or out."},
    {"*NOISE*", "High-pass|HP|Low Cut|HPF|Lo Cut", "Removes the noise's lows. Higher is thinner."},
    {"*NOISE*", "Low-pass|LP|High Cut|LPF|Hi Cut", "Removes the noise's highs. Lower is softer and darker."},
    {"*CHOR*|*FLANG*|*DELAY*|*REVERB*|*FX*", "High-pass|HP|Low Cut|HPF|Lo Cut", "Removes lows from the effect, to keep it clear of the bass."},
    {"*CHOR*|*FLANG*|*DELAY*|*REVERB*|*FX*", "Low-pass|LP|High Cut|LPF|Hi Cut", "Removes highs from the effect, to make it softer."},
    {"OUTPUT|MASTER|AMP*|VCA|MIX*", "Volume|Level|Vol|Master|Master Volume|Output|Gain", "The loudness of the whole sound."},
    {NULL, "Volume|Master Volume", "How loud it is."},
    {NULL, "Pan|Panning|Panorama", "Places it between left and right."},
    {"PAN|*PAN*", "Spread|Width|Depth|Amount", "How far the sound moves between left and right."},
    {"PAN|*PAN*", "Rate|Speed", "How fast the sound moves between left and right."},
    {"*DRUM*|*HAT*|*TOM*|*CLAP*|*RIM*|*CYMBAL*|*CRASH*|*RIDE*|*CONGA*|*CLAVES*|*COWBELL*|*MARACAS*|*KICK*|*SNARE*", "Tune|Tuning|Pitch", "Tunes the drum up or down."},
    {"*DRUM*|*HAT*|*TOM*|*CLAP*|*RIM*|*CYMBAL*|*CRASH*|*RIDE*|*CONGA*|*CLAVES*|*COWBELL*|*MARACAS*|*KICK*|*SNARE*", "Level|Gain|Volume", "How loud this drum is."},
    {"*DRUM*|*HAT*|*TOM*|*CYMBAL*|*CRASH*|*RIDE*|*KICK*|*SNARE*", "Tone", "How bright this drum is."},
    {"*SNARE*", "Snappy|Snap", "How much of the snare's rattle is heard."},
    {NULL, "* EG Int|EG Int|*EGInt", "How far its envelope moves it. Below zero moves it down."},
    {NULL, "* LFO Int|LFO Int|LFO# Int|LFO # Int", "How far the LFO moves it."},
    {NULL, "*Src|* Source|*M.Src|Source|Src", "Chooses what moves it while you play: an envelope, an LFO, a wheel or the keyboard."},
    {NULL, "*Int|* Intens|*M.Int|* Intensity", "How far the source chosen beside it moves it. Below zero moves it the other way."},
    {"USER SCALE", "*", "Tunes this note of the scale away from the piano's, in every octave."},
    {"*KEY TRACK*|*FILTER*|*AMP*", "Lo Key|Low Key", "Below this key the setting starts to change."},
    {"*KEY TRACK*|*FILTER*|*AMP*", "Hi Key|High Key", "Above this key the setting starts to change."},
    {"*KEY*|*OSC*|*ZONE*", "Low Key|Lo Key", "The lowest key it answers to."},
    {"*KEY*|*OSC*|*ZONE*", "High Key|Hi Key", "The highest key it answers to."},
    {"*SLOT*|*MOD*|*MATRIX*|*ROUTING*|*WHEEL*|*PEDAL*", "Dest|Destination|To|Target", "What is moved."},
    {"*SLOT*|*MOD*|*MATRIX*|*ROUTING*|*WHEEL*|*PEDAL*", "Amount|Amt|Depth|Level", "How far it is moved. Below zero moves it the other way."},
    {"*VELOCITY*|*AMP*|*OUTPUT*|*FILTER*", "Velocity|Vel|Velo|Vel Sens", "How much difference harder playing makes."},
    {"MACRO*|PERFORM*|KNOB*|HANDS", "Knob #|Macro #|#", "Turns everything assigned to it at once."},
    {"*TEMPO*|*CONTROL*|*CLOCK*", "Tempo|BPM", "Used only when nothing else sets the tempo."},
};

static const struct { const char * text; const char * help; } kButtons[] = {
    {"< Prev|Prev|<", "The sound before this one."},
    {"Next >|Next|>", "The sound after this one."},
    {"Load...|Load", "Opens the list of sounds to choose from."},
    {"Store|Store...|Save|Save...", "Keeps the sound as it is now."},
    {"Revert", "Puts the sound back as it was when it was loaded."},
    {"Init", "Starts again from a plain sound."},
    {"Random|Randomize|Randomise", "Makes a new sound by chance."},
    {"Undo", "Takes back the last change."},
    {"Redo", "Makes again the change just taken back."},
    {"CLIP", "Lights when the output is too loud and is being cut off. Turn the Volume down, or raise Headroom."},
};
// *INDENT-ON*

// one pattern, up to '|' or its end: '*' anything, '#' a number
static bool fits(const char * p, const char * text) {
    while ((*p != '\0') && (*p != '|')) {
        if (*p == '*') {
            do {
                if (fits(p + 1, text)) {
                    return true;
                }
            } while (*text++ != '\0');

            return false;
        }

        if (*p == '#') {
            if (!isdigit((unsigned char)*text)) {
                return false;
            }

            while (isdigit((unsigned char)*text)) {
                text++;
            }
        } else {
            if (tolower((unsigned char)*p) != tolower((unsigned char)*text)) {
                return false;
            }
            text++;
        }
        p++;
    }
    return *text == '\0';
}

bool synthlib_help_matches(const char * patterns, const char * text) {
    while (patterns != NULL) {
        if (fits(patterns, text)) {
            return true;
        }
        patterns = strchr(patterns, '|');
        patterns = (patterns != NULL) ? (patterns + 1) : NULL;
    }
    return false;
}

static bool has_letters(const char * text) {
    while ((*text != '\0') && !isalpha((unsigned char)*text)) {
        text++;
    }
    return *text != '\0';
}

// notes §2: a row for its section first, then one for any; the tab's title only where the section has none to go by
static const tSynthLibHelp * find(const tSynthLibHelp * from, size_t count, const char * page, const char * section, const char * label) {
    const char * where = has_letters(section) ? section : page;

    for (int any = 0; any < 2; any++) {
        for (size_t i = 0; i < count; i++) {
            const tSynthLibHelp * h = &from[i];

            if (  ((h->section == NULL) == (any == 1)) && synthlib_help_matches(h->label, label)
               && ((any == 1) || synthlib_help_matches(h->section, where))) {
                return h;
            }
        }
    }

    return NULL;
}

const char * synthlib_help_find(const tSynthLibHelp * own, uint32_t count, const char * page, const char * section, const char * label) {
    const tSynthLibHelp * h = NULL;

    page    = (page != NULL) ? page : "";
    section = (section != NULL) ? section : "";

    if ((label == NULL) || (label[0] == '\0')) {
        return NULL;
    }

    if (own != NULL) {
        h = find(own, count, page, section, label);
    }

    if (h == NULL) {
        h = find(kHelp, COUNT(kHelp), page, section, label);
    }
    return (h != NULL) ? h->help : NULL;
}

const char * synthlib_help_button(const char * text) {
    for (size_t i = 0; (text != NULL) && (i < COUNT(kButtons)); i++) {
        if (synthlib_help_matches(kButtons[i].text, text)) {
            return kButtons[i].help;
        }
    }

    return NULL;
}
