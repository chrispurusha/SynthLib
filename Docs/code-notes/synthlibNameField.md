# synthlibNameField.c

A sound's name, shown on a button in a plug-in panel and edited in place. Every product with a named sound uses it
(five copies of the same code before 2026-12-15).

## §1 One field per panel
The product keeps a `tSynthLibNameField`, sets the instrument's name length, whether its names are capitals, and the
commit callback, and passes the current name each time it draws or a press starts an edit. The field keeps only the
edit in progress; the name itself stays the product's, which is what its saved sounds and SysEx carry.

## §2 Pressing
A press on the field starts an edit from the current name. A press anywhere else while editing keeps the edit (as
Return does) and then goes on to do whatever it would have done. A product can start an edit from its menu too, for
a host where the panel is hard to reach.

## §3 Keys
Return keeps the edit, Escape drops it; arrows, Home, End, Backspace and Delete edit; printable ASCII is typed in,
in capitals when the instrument's names are, up to the name length. Any other editing key is still taken by the field
while it edits, so it does not reach the host.

## §4 Width
As wide as the sizing text the product passes, or as the name itself when that is wider (2026-12-17): an instrument
with long names sizes the box for its usual ones, and the longest still stay inside it.
