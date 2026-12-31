# Why the scoring is the way it is

Every rule of the comparison was added for a concrete case in a real archive.
Many of those recordings will be deleted while the disk is cleaned up — this
file keeps the cases, so that a rule can still be judged once its example is
gone. Code: `cDupesIndex::Features()` and `HandScore()` in `index.c`, the
reference is `features()` and `handScore()` in `tools/prototype.py`.

Data of the measurements: `info`, `marks` and index sizes of the 13 854
recordings of that archive, 2026-12-27 (`tools/fetch-data.sh`).

## What is compared

**Only the texts VDR has anyway** (title, short text, description of
`cRecordingInfo`) — no database of its own. Names of files and folders are
not used: the archive is sorted by hand, new recordings land in folders made
by epgsearch's directory patterns, so the same film has different paths.

**TF-IDF over title ×3, short text ×2, description ×1.** The description
carries most of the information; title and short text are short but decide
between episodes, so they weigh more per word.

**Words in more than 3 % of all recordings are ignored** (`MAXDFSHARE`), and
stop words. They connect everything with everything; IDF alone weighs them
down too little.

**Candidates: the 12 rarest words of a recording** (`SIGNIFICANTWORDS`). Only
recordings sharing one of them are compared. A duplicate shares its rare
words (names, places), so nothing real is lost, and the Pi stays fast
(a list in well under a second).

## The features

**Series words.** Words in more than 15 % of a folder's recordings
(`SERIESSHARE`; folders with at least 5, `SERIESMINSIZE`) don't count when
comparing. Case: the investigators of a
Tatort series (Borowski, Schimanski …) and the characters of Akte X are in
every description of their folder and made different episodes of the same
series look alike.

**The label: words of title and short text that name the episode or film.**
Words in the title or short text of more than 300 recordings
(`LABELMAXDF`) are metadata, not names. Case: Tatort's short text is mostly
"Fernsehfilm Deutschland 2010"; with those words, all Tatort episodes looked
alike and chains of similar recordings connected 675 of them into one group.
Other metadata seen: genre and country ("Mystery, USA 1997"), "Altersfreigabe:
ab 12", "(WH vom …)". The label is compared as an IDF-weighted Jaccard index.

**Title contained in the other title counts as the same name (at least
0.8).** Case: films with and without subtitle, whose descriptions come from
different EPG sources: "Heartbreakers" / "Heartbreakers – Achtung: Scharfe
Kurven!", "Big Fish" / "Big Fish – Der Zauber …", "Identität" / "Identität –
Identity". Before this rule, 25 films in `Neu` with the same title in
`Filme` were not found; after it, 2 ("Hannibal" — whether it is the same film
is open).

**Sequel number in the title.** A different number ("Ice Age" / "Ice Age 4",
"Superman" / "Superman II", "Toy Story 2", "Scary Movie 5", "Starship
Troopers 3", "Kokowääh 2") means another film. Numbers in parentheses are
left to the part number.

**Numbers 2–12 the same as spelled out** ("7" / "sieben"): a spelled
number is a sequel number like the digit, and a digit inside a title or
short text is a name word like the spelled number — not in parentheses
("(4)", "(5-8)") and not at the end ("Meglos 2", "Babylon 5"), where it
numbers a part or sequel. Case (2026-12-31): "Die Tür mit den 7
Schlössern" was not found for "Die Tür mit den sieben Schlössern" — the 7
was read as a sequel number (× 0.35) and "sieben" was a name word the
other lacked. Tried and dropped: leaving spelled numbers out of the words
(like digits) lost "Sieben" / "Sieben" (the only name word) and listed
episodes that differ only by it ("Tag vier" / "Tag fünf"); turning every
digit into a name word lost the cut "Meglos" against "Meglos 2", and "vier"
became so common (from "(4)") that it was dropped as a name word.

**Series words include the name words.** A word in more than a share of a
folder's recordings is the series' name and left out of the comparison;
until 2026-12-31 only the words of the texts counted, not the name words
of title and short text ("zwei" is a stop word, so "Ein Fall für zwei"
kept it as a name word in every episode). Over the whole archive
(2026-12-31, together with the numbers above): 564 pairs fewer, almost all
different episodes of one series (401 in "Hör mal, wer da hämmert!", 106
in "Ein Fall für zwei", 18 in "Mission Erde"); 3 added, episodes of the
same name in different series at 0.31–0.35.

**Part number** "(1)", "(2)", "Teil 3": a different one means another part.
Case: Akte X "Redux (1)" / "Redux (2)".

**Season and episode** "(S01/E09)", "S01E09" in the title (else the short
text) are taken out of the text and compared like a part number; against a
recording with only "(9)", the episode number alone is compared. Case
(2026-12-28): new Poirot recordings are titled "Agatha Christies Poirot
(S01/E09)", the archived ones "Agatha Christies Poirot (9)". As words, "s01"
and "e09" were rare and therefore heavy: they lowered the similarity of the
same episode ("Die Abenteuer des Kreuzkönigs", 15 %) and raised that of
another episode of the same season ("(S01/E10) Der Traum", 40 %).

**Production year from the short text**, the first year that is not part of a
date — the short text often ends with "(WH vom 12.03.2021)", which was first
read as the year. Counts only if the descriptions differ (cosine below 0.7):
Tatort "Zabou" is a real duplicate with 1987 in one EPG and 1990 in the
other.

## The combination (`HandScore()`)

`(0.75 × cosine + 0.25 × label) × (0.3 + 0.7 × label)`, then penalties.

**The label alone is not enough.** Measured on Akte X and Tatort: pairs from
the same series have a cosine of mostly 1.00, pairs from different series
with the same episode title a median of 0.14. A matching episode title must
therefore be backed by the description; the factor `0.3 + 0.7 × label`
keeps a pair with a different episode title low even if the descriptions
share words.

**Title hardly shared and description not alike (title Jaccard < 0.2,
cosine < 0.5): × 0.6.** Episodes with the same name in different series
("Verrat", "Virus", "Hundstage" in Akte X and Tatort). They are still
listed, but below the real duplicates; the folder shows the series.

**Sequel, part: × 0.35 each; year: × 0.3.** With × 0.3 a pair that is
otherwise the same landed exactly on the threshold (0.30), and rounding
decided whether it was listed — "Harry Potter und die Heiligtümer des Todes
1" / "2", the parts (1)–(4) of a Doctor Who story, about 190 pairs. It was
decided (2026-12-28) to rather have a few extra pairs in the list, to be
marked as no duplicates later, than to miss one: × 0.35 lists them reliably.
Over the whole archive this added 36 pairs and removed none; among them real
ones that had failed on rounding (the cut "Meglos" and "Der Wächter von
Traken" against their single parts), the rest parts of two-parters
("Die Pfeiler der Macht (1)" / "(2)", "Unterleuten (1)"–"(3)").

**Only one of the two has a description: the names alone decide**,
`label × (0.3 + 0.7 × label)`, without the subtitle rule. Case (2026-12-28):
the new Poirot recordings have no description at all (69 of 13 606
recordings have none); the formula above, three quarters description, can't
reach more than 0.25 then, even for the same episode title. The subtitle rule
is left out because old recordings (children's programmes from 2005, PES)
have their whole description in the title, and "Der Sturm" was "contained"
in such a title — 4 172 wrong pairs in a first attempt.

**…unless the name is shared by more than 5 recordings** (`NAMEMAXCOUNT`,
counted over the set of label words): then it names no episode, and the
formula above stays. Case: 187 daily episodes of "Bravo Bernd – Der etwas
andere Sandmann" (2004/05), 108 of them with a description; by name alone,
164 pairs of different episodes looked like duplicates. If both have no
description, the formula above stays as well, for the same reason.

Measured over the whole archive (all recordings, pairs at or above the
threshold, old against new prototype): 8 pairs added (Kreuzkönig and "Der
Traum" to their archived versions, Harry Potter on the threshold), 30 removed
(other Poirot episodes; episodes of the same name from other series without
description: "Kopf über Wasser" / Shaun das Schaf "Meisterschaf: Schwimmen",
"Paycheck – Die Abrechnung" / Tatort "Die Abrechnung", Game of Thrones
"Jenseits der Mauer" / Polizeiruf "Jenseits").

The numbers were tuned by hand on these cases. Result: real duplicates of
the test cases (Das Leben des Brian, Troja, Tatort "Côte d'Azur", "Dein
Verlust", "Zabou", Akte X "Redux (1)", "Zwei Väter", "Das Nest") scored
0.82–1.00, the best wrong candidate 0.02–0.28. Over all pairs of Akte X and
Tatort: 934 within the same series above the threshold, 16 from other series
(all same episode title).

**Threshold 0.30** (`SCORETHRESHOLD`). The scores are bimodal (14 812 pairs
below 0.1, 845 above 0.9); the threshold lies in the valley between.

## Why the weights are not learned (yet)

Learning them from the archive's structure failed: pairs labelled "duplicate"
by the structure were wrong in 16 of 16 samples — Star Wars "The Clone Wars"
read as an episode name, different "Sendung mit der Maus" episodes with the
same name, "Das Ende der Zukunft 1" / "2" (part number without parentheses),
"Herr der Fliegen (1)" / "(2)" (part number only in the folder), metadata as
names ("Nachrichten für Kinder", "Drama-Serie, USA 2016"). Sure non-duplicates
can be taken from the structure, sure duplicates cannot. Positive examples
must come from the user's decisions (Green and Replace, stored since 0.6.0 in
`decisions.conf` with the features of the pair): from about 200 decisions on,
weights learned from them replace the formula if they predict the decisions
better in a cross-validation. Decisions exist only for candidates above
`SCORETHRESHOLD`, so learned weights may reorder and hide candidates, but not
decide which pairs become candidates.

## Known gaps

- Part numbers without parentheses ("Das Ende der Zukunft 1") and double
  episodes ("05x15, 16") are not recognized.
- Different episodes with the same name and no description that tells them
  apart (Sendung mit der Maus) look like duplicates.
