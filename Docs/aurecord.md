# aurecord - a plug-in played and filmed without a DAW

`tools/do-aurecord` builds `build/aurecord`, a macOS command line tool. It loads an installed Audio Unit, plays it from a score as
fast as it will render, writes the sound to a 48 kHz stereo WAV and, if asked, pictures of the plug-in's own window with every
control where the score has put it. For demos, for listening to a change, and for comparing two builds.

    build/aurecord A101 list                                    # every parameter: id|title|range|now|choices
    build/aurecord A101 riff.txt riff.wav 8                     # eight seconds of sound
    build/aurecord --frames riff.bgra --fps 30 --click .322,.125 A101 riff.txt riff.wav 8

The options are printed by `build/aurecord` alone. `--click` is for choosing a tab.

## The score
One event to a line, times in seconds, `#` for a comment.

| Line | Meaning |
|---|---|
| `b <bpm>` | The tempo the plug-in is told, 120 unless given. The transport always plays |
| `n <on> <off> <note> <velocity>` | A note |
| `p <time>\|<parameter>\|<value>` | Set a parameter, by its title or as `#id`, in the range `list` shows |
| `r <from> <to>\|<parameter>\|<value> <value>` | Move a parameter from one value to the other |
| `m <from> <to> <controller> <value> <value>` | Move a MIDI controller, 0 to 127 |
| `w <from> <to> <bend> <bend>` | Move the pitch wheel, -1 to 1 |

Notes are placed to the sample; everything else once a block, and a block is one picture (`--fps`).

## The pictures
Raw BGRA, one after another, the size printed when the first is taken. To a video, with the sound:

    ffmpeg -f rawvideo -pix_fmt bgra -s 1940x1064 -r 30 -i riff.bgra -i riff.wav -pix_fmt yuv420p riff.mp4

- They are large: 8 MB a picture for that window. Keep to the seconds wanted with `--span`.
- The terminal needs the Screen Recording permission.
- **A window that others cover stops drawing**, so its controls stand still in the film. When filming two at once, keep them apart
  with `--at`.

## Starting clean
A plug-in opens as it would in a DAW, on the presets and settings of the Mac it runs on. For its Init sound instead, give it an
empty home folder: `HOME=/some/empty/folder CFFIXED_USER_HOME=/some/empty/folder build/aurecord ...`
