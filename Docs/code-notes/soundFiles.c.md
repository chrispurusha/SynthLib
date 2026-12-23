# soundFiles.c / .h

Reading an instrument's sounds out of the files people keep them in, and writing files safely. Every AllAlike instrument had its own
copy of this until 2026-12-23. It knows SysEx and Standard MIDI Files; what a message means is the caller's.

## 1. Messages
`sound_file_read()` hands the caller each whole message, F0 to F7, in file order. The caller's `add` recognises its instrument's
sound, copies it in and answers the new count; it may also find several sounds in one message. `longest` is the longest message the
instrument sends: a longer run is not one of its sounds and is passed over. Bytes outside messages are skipped.

## 2. A .mid
Every track's SysEx events, in file order. An F7 event continues the message before it, as some librarians split long dumps.

## 3. Other formats
`other` is offered the whole file first and answers -1 when it is not its format, and the file is then read for messages.

## 4. Whole or not at all
`sound_file_replace()` writes beside the file and renames over it, so a full disk or a crash leaves the old one. For a file the
program depends on; `sound_file_write()` is for one the user asked for by name.
