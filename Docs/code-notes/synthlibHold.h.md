# synthlibHold.h

## 1. A button in a press handler, on the release (2026-12-20)

A sequencer tab's presses are one handler each. A button branch calls `slhold_act` with its rectangle: on the
press it records the rectangle and the press point, holds the button (`buttonPress.h`) and does nothing; on the
release over the same rectangle the plug-in runs the handler again at the press point with `acting` set, and the
branch then acts. The press point, not the centre, because some buttons have halves (shuffle's down and up).
