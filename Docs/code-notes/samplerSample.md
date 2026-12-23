# samplerSample.c

Shared by AllAlike's sample players since 2026-12-23; the plug-in keeps the files, the parameters and the panel.

## 1. Formats
WAV: format 1 (PCM: 8-bit unsigned, 16/24/32 signed), 3 (float 32/64), and 0xFFFE (extensible), whose real
format is the first two bytes of its sub-format GUID. AIFF: big-endian PCM. AIFC: NONE, `sowt` (little-endian PCM),
`fl32`/`FL32`, `fl64`/`FL64`. Anything compressed is refused with its name. Checked 2026-11-09 against 402 samples
from commercial drum libraries (16/24-bit, float, mono/stereo, 32-48 kHz, big-endian AIFF): each played back sample-exact.
Ableton's factory-pack `.aif` files are deliberately unreadable (macOS's `afinfo` cannot open them either).

## 2. Size
The whole file is read into memory first, then converted to float; files over 1 GB are refused.

## 3. AIFF sample rate
An 80-bit IEEE extended: sign and 15-bit exponent, then a 64-bit mantissa with an explicit integer bit.

## 4. Truncated files
A chunk claiming more bytes than the file holds is read to the end of the file, so a file cut short still plays.

## 5. Channels
Files of more than two channels play their first two.

## 6. Zero crossings
`sampler_zero_crossing` works on any two buffers, so Snap can look in a stretched copy too (samplerVoice §9).
For Snap: from the Start (or End) frame outward, the first place either side where left + right changes sign; of the two
frames there, the one nearer zero. A frame that is exactly 0 is taken as it is. With none in reach, the frame itself.

## 7. Normalise
A sample's peak (the largest value in either channel) is measured as it loads. Normalise (0-100%) applies that share,
in dB, of the gain that brings the peak to full scale: 100% puts the peak at 0 dBFS, and the dial cannot go past it,
so the sample is never pushed over full scale by it. A sample already at full scale gets nothing. It multiplies
Volume's gain.

## 8. A sample made, not read
`sampler_sample_adopt()` makes a mono sample of rendered frames: a drum or tone the plug-in made itself. It gets a serial
like a loaded sample, so the resampled-copy cache (samplerCache) treats it as a new sample whenever it is made again.

## 9. Takes
A sample the plug-in made can hold others of the same sound: struck at another velocity, or struck again. The plug-in's
worker adds each with `sampler_sample_give_take()` while the sample is playing, the audio thread reads the places as
they fill, and all of them are freed with the sample they belong to, so one retire list serves both
(`sampler_voices_use_other_than()` counts a take as its sample). A take has no resampled copies: they would push the
samples' own out of the cache, so off its own pitch it is read live, and it is not stretched.
