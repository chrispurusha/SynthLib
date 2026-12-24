# hardwareStore.c - the sounds an instrument keeps

Added 2026-12-24 for the stand-alone applications' librarian (`synthlibLibrarian`). A plug-in goes on touching only an
instrument's edit buffer; nothing here is called unless the librarian is open.

## 1. Reading
A set of places is read. A place is asked for by itself, or its whole bank at once when all of the bank is wanted and the
instrument has such a request (or has no other). What comes is kept by the place it says it is for, so its order does not
matter, and a sound of several messages counts once all of them are in. A place that does not answer within `reply`
seconds is asked for again, then passed over as silent, which is how several instruments answer for an empty place. A bank
is asked for again only once it has gone quiet, since asking in the middle stops it. All of a bank is waited for,
wanted or not: a write sent while the rest is still coming would meet it. When none of the first eight places
answers, nothing is there and the read fails.

## 2. Writing
Only the messages, `gap` seconds apart, and a pause at the end. If any place in the set may not be written, nothing is sent.
There is no reading of acknowledgements: instruments differ in what they answer and some keep nothing while answering yes
(memory protection), so the one test of a write is to read the places back and compare, which the librarian always does.

## 3. The same sound
Two copies of a sound differ in what is not the sound: the address, the device number, checksums. `strip()` zeroes those and
the rest is compared byte for byte.

## 4. The presets' form
A product whose presets are not the instrument's own messages converts. The other way needs the sound that is in the place
already, since the instrument's message can hold things the product does not model.

## 5. Taking the instrument over
hardwareLink notes §11. The wait before claiming also lets an instance that was listening to the instrument stop first, or
its stopping would end this one's listening.
