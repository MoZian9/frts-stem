# What the match number can and cannot tell you

The matching section shows a number between 0 and 100 for a vocal and a melody.
It is a measure of pitch content: both files are cut into frames, each frame
becomes a profile of the twelve pitch classes, and the profiles are compared
frame by frame after shifting one side by the interval. The number is the best
score over the interval range, and the window shows which interval produced it.

It is deliberately **not** a key comparison, and it carries **no colour bands and
no verdict word**. This page is why.

## The set

Seven pairs, each built so the answer was known before the number was measured.
Files are synthesised so that the harmonic relationship is exact: same
progression, chosen key, chosen mode, chosen timbre and tempo.

| pair | what it is | expected | measured |
|---|---|---|---|
| same key, two performances | one progression, different instrument and tempo | fits | 67.7 |
| different keys, two performances | the same song moved five semitones, different instrument and tempo | fits | 67.1 at +5 |
| relative major and minor | A minor frame against a C major frame | fits | 68.9 |
| a fourth or a fifth | A minor frame against an E minor frame | fits | 60.9 |
| same tonic clash | nahawand against hijaz on A, each with a drone | does not fit | 70.6 |
| unrelated | two distant progressions, different tempos | does not fit | 58.2 |
| same frame, different melody | block chords against a melody with passing tones over them | fits | 97.1 |

## What it means

The number separates material that shares harmony from material that shares
none: the pairs that fit sit between 60.9 and 97.1, and the unrelated pair sits
at 58.2. That is real and it is why the number is shown.

It fails the case that matters. Two modes on one tonic scored 70.6, above every
genuine fit in the set except the one built on the identical chord frame. At
frame level those two modes share the tonic, the fifth and most of the scale,
and a drone makes the tonic the loudest thing in both files. A green bar at 70
would have told the user that a clashing pair fits.

## The variant that was tried and rejected

Before the colour was removed, a second version was measured: drop each file's
constant component across time so a drone or pedal cannot dominate, and skip
frames where either file is silent. It made the separation worse, not better:
everything collapsed to about 54 and the clashing pair still scored highest.
This is not a tuning problem, it is the measure. Pitch content alone cannot
tell hijaz from nahawand when both sit on the same tonic.

## If you want to try again

The obvious next step is to compare the melody line alone rather than the mix,
because the difference between those two modes lives in the second and third
degrees, not in the tonic. That needs a melody extraction stage before the
comparison, and it has not been measured yet. Measure it against this same table
before showing a word or a colour to anyone.

## Rules this page exists to protect

- No colour band and no «مطابق» unless a set like this separates the pairs it
  should. A green bar that means "fits" when it does not costs more trust than a
  bare number ever could.
- Every judgement in this table comes from how the pair was built, not from
  listening. It tests agreement with a known relationship; it is not a
  substitute for an ear.
