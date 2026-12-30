# omareader

An offline ebook reader that reads books aloud and shows where the reader is,
word by word, on the page or one word at a time.

## Reading

**Screen reading**:
Reading aloud the text visible in a part of the screen, over a **Frozen
picture** of it. It follows prose; it doesn't announce focus, controls or
notifications as an accessibility screen reader does.
_Avoid_: Screen reader (for the feature), OCR mode

**Frozen picture**:
The one capture of the chosen region that is both recognised and shown while
it is read, so words and highlight can't drift apart.
_Avoid_: Screenshot, overlay, snapshot

**Whole page**:
All of what scrolls in a chosen region, taken by scrolling it and joining the
pictures into one tall **Frozen picture**. One page or document tab at a time.
Its title and text are read, not the menus and panels around them.
_Avoid_: Scrolling screenshot, long capture

**RSVP**:
Rapid serial visual presentation: a way of reading where the page is replaced
by one **Flash** at a time, always in the same place, paced by the voice or by
a words-per-minute rate.
_Avoid_: Speed reading, flash reading, word by word

**Flash**:
The word, or short group of words, that **RSVP** shows at one moment.
_Avoid_: Chunk, frame

**Recognition point**:
The letter of a **Flash** pinned to the same spot on screen and tinted, about
a third of the way in, so the eye never has to move between flashes.
_Avoid_: ORP, pivot, focus letter
