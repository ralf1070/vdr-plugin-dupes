# dupes — notes for Claude

A VDR plugin that lists the probable duplicates of one recording, rates the
versions and lets the user delete or replace them. Written for a client on a
Raspberry Pi, with the recordings on a server and shared via NFS.

## Files

| File | What |
|---|---|
| `dupes.c` | plugin class, SVDRP (`DUPES`, `REPLACE`, `GENINDEX`, `DECIDE`, `DECISIONS`, `STAT`, `BENCH`), `MainThreadHook()`, `Service()` for VDR's recording info |
| `setup.c/.h` | `cDupesSetup` (`InfoKey`, `MainMenu`), its setup page |
| `index.c/.h` | `cDupesIndex` (entries, words, features, score), `cDupesIndexer` (thread) |
| `decisions.c/.h` | `cDupesDecisions` (the user's decisions, file `decisions.conf`), `DupesDecide()` sends them to the default SVDRP host |
| `genindex.c/.h` | `cDupesIndexGenerator` (thread, queue): new index files with `GenerateIndex()`; `DupesRequestIndex()` asks the default SVDRP host |
| `text.c/.h` | normalization, words, part/sequel numbers, production year |
| `menu.c/.h` | folder menu, list of duplicates, info, delete/replace, return after replay |
| `tools/prototype.py` | the Python prototype the comparison was developed with — the reference |
| `tools/*` | data, rig and test scripts (see *Testing*) |

## How it works

- **Index**: `cDupesIndexer` rebuilds it when the file names or texts of
  the recordings have changed and then stayed the same for 3 s, 3 s after
  error counts have changed (red in the info, `GENINDEX`; no recount, and
  a count of all candidates that is running goes on first),
  and at most once a minute when only lengths or resolutions have
  changed. Whether something changed is told by `cDupesSignature`, sums of
  hashes over all recordings: VDR changes the state of the recordings list
  for marks, resume and every recording a scan of the video directory
  reads again (on the Pi over NFS about 50 s each), so the state alone
  kept the index from being built for minutes. Changed errors or details
  don't postpone a rebuild that has already been asked for. Changes of
  texts and errors are logged at debug level. `Add()` copies the texts under `LOCK_RECORDINGS_READ`;
  `Build()` runs without any lock. TF-IDF over title (x3), short text (x2),
  description (x1); words in more than 3 % of all recordings are ignored;
  words in more than 15 % of a folder's recordings (folders with >= 5) are
  the series' words and don't count when comparing.
- **Candidates**: the 12 rarest words of a recording; every recording that
  has one of them is compared. **Features** (`cDupesFeatures`): cosine,
  label (name of film/episode, words in title/short text of <= 300
  recordings, IDF-weighted Jaccard), title contained in the other (subtitle),
  title Jaccard, sequel number, part number, production year. `HandScore()`
  combines them — the numbers there are hand-tuned against real data; keep
  features and combination apart, the combination is meant to be learned.
- **Counts** for the folder view and the key in VDR's recording info:
  computed in the indexer thread after each build, taken over from the
  previous index meanwhile. Recordings that are new to the index and
  their candidates come first (milliseconds), then all others (Pi: ~66 s
  for ~14 000 recordings) if texts or decisions have changed, else only
  those not counted yet. A change of texts breaks off that pass.
- **Threads**: the index never changes once built (`Candidates()` and
  `Features()` are `const`; series words are precomputed). It is handed out
  as `std::shared_ptr` (`DupesIndexer.Index()`); the mutex only guards the
  pointer swap. Counts are atomics. Never hold a lock while computing in
  the low-priority thread — that blocked the OSD once (priority inversion).
- **Menus**: list rows carry the file name; `Gone` remembers recordings
  deleted or moved by the plugin until the index catches up; folders that
  become empty close themselves; the cursor keeps its position when its
  item vanishes. After a replay started from a list ends, `cStatus::Replaying`
  + `MainThreadHook()` + `cRemote::CallPlugin("dupes")` reopen that list.
- **Keys in the list** follow VDR's Recordings menu: Red play, Yellow
  delete, Blue replace (only if both are edited versions), Ok info. Green
  decides on the candidate under the cursor: undecided → duplicate → no
  duplicate → undecided. In the info, Blue opens VDR's own menu
  "Edit recording" (`cMenuRecordingEdit`, exported by `2.8.4-rm9`), Red
  has a new index file generated, which also counts the errors anew.
- **From VDR's own recording info**: a color key (setup `InfoKey`, 0 none,
  1 red … 4 blue, default 3 yellow, which VDR leaves free there) opens the
  list of the recording, labelled "Duplicates (n)". VDR asks plugins for
  its color keys through the service `RecordingInfoKey-v1.0` (`::Button`
  for the text, `::Action` when pressed; VDR's `PLUGINS.html`), added by
  the vdr branch `feature/recording-info-keys` (`2.8.4-rm11`). dupes
  defines its own copy of the data structure, as services do, so it
  compiles without that patch; the key is then never offered. Without
  candidates dupes doesn't take the key, so VDR's own action stays. After
  a replay started from such a list, the list opens again on its own
  (`dloReplay`); leaving it returns `osRecordings` after
  `cMenuRecordings::SetRecording()`, so VDR opens its recordings menu at
  that recording. A list from the plugin's folders reopens inside them.
  If the recording has left the folder it was opened in (`ListOpenedAt`;
  Replace, or a new name from the info), `ReturnTo()` picks the recording
  of that folder VDR's menu shows after it: the order from VDR
  (`GetRecordingsSortMode()`, `cRecording::Compare()`, the old place as
  a `cRecording` of its file name), the arrangement of
  `cMenuRecordings::Set()` mirrored (a subfolder once, at its first
  recording; runs of recordings reversed when sorted by time descending).
  Only a recording will do: VDR opens a subfolder the menu is positioned
  at. Reason (2027-01-02): the menu opened in the new folder.
- **New index files** belong to the VDR that owns the recordings: with a
  default SVDRP host set, Red sends `PLUG dupes GENINDEX <path relative to
  the video directory>` there, else it queues the recording here. So dupes
  runs on the server too. Replies are trNOOP texts the client translates.
  The generator thread works one recording after the other and finishes the
  current one when VDR stops: an index file cut short would be taken for the
  whole recording. `GenerateIndex()` leaked its generator up to `2.8.4-rm9`
  (fixed in `-rm10`, `feature/genindex-leak`).
- **Lengths in a list** don't come from the index: `cMenuDupesList::Set()`
  reads each row's length from its index file (`cIndexFile::GetLength()`).
  A row is live while it is in use, still written (`.timer`, also by a
  different VDR) or its index file changed less than `LIVETIME` (70 s)
  ago; while a row is live, `ProcessKey()` reads the lengths every second
  and redraws the list if one changed. Reason (2027-01-02): after a cut on
  the server the client's list showed a length slightly short of the
  final one. The index waits a minute for a change of lengths alone, and
  VDR keeps the length of a finished recording it has read once
  (`cRecording::NumFrames()`), while the Pi's NFS client shows the size of
  a growing file up to 3 s old (measured; `acregmax` 60 s, hence 70 s).
  A scan of the video directory doesn't read it again for known
  recordings. `dupes: final length of …` (debug log) marks the last
  reading of a row. A refresh (`Set(true)`) keeps the net lengths from
  the last full `Set()`: `NetMinutes()` reads the marks, and VDR logs
  every reading (0.8.5 did so every second during a cut).
- **Best version** (`cDupesRow::Compare()`): HD, then with description, then
  errors per hour, net length, newer. A missing description is marked in
  the quality column: U+E01D of VDRSymbols (`20100612-rm2`) if the font of
  the skin has it (asked via fontconfig), else ☒. Replace copies the
  description (and short text, if missing) of the deleted recording to the
  kept one if that has none; a list of cuts ("Schnitte: ...") stays.
- **Decisions** are per pair, keyed by the name of each recording's `.rec`
  directory plus its title (`cDupesEntry::key`): it stays when a recording
  is renamed, moved or cut, so a decision holds for the edited version too.
  PES recordings lose it when priority or lifetime change (VDR renames
  their directory). Like new index files, they belong to the VDR that owns
  the recordings: with a default SVDRP host, Green sends `PLUG dupes DECIDE
  <line>` there and only caches the decision here; clients fetch all of them
  (`DECISIONS`) before each index build, and every 60 s until that works.
  The file `decisions.conf` in the plugin's config directory has one line
  per pair: `y`/`n`, time, both keys (sorted), `FEATURESVERSION`, the
  features as `name=value` — the data for learning the weights. Undecided
  removes the line. "No" hides the candidate in lists and counts; a line at
  the end of the list shows them again; a candidate set to "no" stays
  visible until the list is closed. Replace stores "yes". No inference over
  third recordings: a decision holds for its pair only.

## Conventions

- Code style of Klaus Schmidinger (indentation, braces, naming, `NULL`,
  `override`, `///<` docs below declarations). Exception on purpose: STL
  containers inside the index.
- Comments only for a non-obvious contract or a lasting "why"; never narrate
  a change.
- Every `tr()` string must be in `po/de_DE.po` (UTF-8): `tr()` in a plugin
  has no fallback to VDR's own translations. Take the wording from VDR's
  `po/de_DE.po` where VDR has the same text.
- SVDRP: success uses the default reply code 900; errors use the codes of
  `svdrp.c` (451, 501, 550, 554).
- Commits: English, `Area: what`, body describes behaviour. Branch `main`.
- Edit files with the Edit tool, not with sed/python replacements.

## Pitfalls found so far

- Menus also contain plain `cOsdItem`s ("Index not ready yet", the spacer
  line): always `dynamic_cast<cDupesItem *>`. A C-style cast crashed VDR
  (2026-12-27).
- VDR 2.8: `cControl::Control(cMutexLock &)`; `cMenuRecording` is not
  exported (`cMenuRecordingEdit` only from `2.8.4-rm9` on),
  `TimerStillRecording()` is static — the plugin refuses to touch recordings
  that are in use instead.
- Stopping a replay (`cControl::Shutdown()`) only from the main thread;
  SVDRP runs in its own thread, so `REPLACE` refuses replayed recordings.
- `cRecording::IsInUse()` of a patched VDR (`2.8.4-rm5`+) also reports cuts
  on the server (`ruRemote` with `ruSrc`/`ruDst`).
- Recording paths: `FileName()` is the full path; `Name()`/`Folder()` use
  `~` (`FOLDERDELIMCHAR`); `ChangeName()` takes the `Name()` form.
- `cFont::FontName()` of a FreeType font is the font's file name, not its
  family name (`cFont::CreateFont()` passes the file).
- Some recording names are not valid UTF-8; macOS can't unpack them.
- `osUser1` … `osUser4` are taken by VDR (`osUserRecRenamed`,
  `osUserRecMoved`, … in `menu.h`) and pass through the list from
  sub-menus: 0.6.0 used `osUser1` for the line of hidden candidates, so a
  rename from the list's info showed them instead. Recognize own lines by
  their item, not by a state.
- The text a service hands to VDR must outlive the call (`static`):
  `cMenuRecording` copies it only after `Service()` has returned.

## Testing

No OSD in the rig; menus are driven with `svdrpsend HITK`, the plugin opened
with a key macro (`User1 @dupes` in `keymacros.conf`).

1. **Image** `vdrcuttest`: put a VDR source tree (`git archive` of the vdr
   repo's current tag, at least `2.8.4-rm11`) into `tools/rig/src`, then
   `docker build -t vdrcuttest tools/rig`. `dummydev` is an output device
   that swallows everything.
2. **Data**: `tools/fetch-data.sh HOST /srv/vdr/video DATADIR` (read only;
   keep DATADIR outside the repo — it is a private recordings list), then
   `tools/make-volume.sh DATADIR` builds the volume `dupesvideo`.
3. **Comparison with the prototype**: list paths (relative to the video
   directory) in a file; `python3 -I tools/emit.py DATADIR PATHS > py.txt`;
   run `tools/rig.sh` in the container (mounts: `dupesvideo:/video`, repo at
   `/p`, the paths at `/paths.txt`) `> plugin.txt`;
   `tools/compare.py py.txt plugin.txt`. Last result: 423 of 434 identical,
   the others differ only below a score of 0.15.
4. **Scripts** (run in the container like `rig.sh`): `bench.sh` (timing),
   `menutest.sh` (folders, list, info, play, return), `returntest.sh`
   (list reopens after replay), `replacetest.sh` (replace on a copy of the
   volume — never on the volume itself; also checks that Replace stores
   "yes"), `crash.sh` (under gdb with `catch throw`; installs gdb).
   `decisiontest.sh` runs on the host: a server and a client in two
   containers (`decisionvdr.sh`), Green on the client, hidden candidates,
   a decision made on the server, the file after a restart. The plugin's
   menu opens a moment after the key macro; keys sent before are lost.
   `infokeytest.sh` (needs an image with `2.8.4-rm11`): the key in VDR's
   recording info for each setting of `InfoKey`. VDR's recordings menu
   opens in the folder it was left in, so the test starts vdr anew for
   each case. `newtest.sh`: a scan that finds nothing new builds no
   index, a new edited version is counted within seconds while another
   recording grows (`.timer`), a changed error count (`O` in `info`)
   rebuilds the index within seconds, and with `MainMenu = 0` the key
   macro still opens the plugin. The rig's scan takes only about 2 s, so it
   can't show whether a long scan (Pi: ~50 s) holds up the index.
   `lengthtest.sh`: a recording grows for 20 s while its list is open; the
   list reads its length a last time 70 s after the last change, with the
   final value, and it reads the marks only when it is built anew.
   `movereturntest.sh [name]`: a list from the info, a replay, Replace
   moves the recording to another folder; Back must lead to the
   recording VDR's own menu shows after it (measured there with
   Down/Up first). With VDR's defaults, as on a client; `name` sorts the
   folder by name first.
5. **Analysis** of the scoring: `evaluate.py`, `gray.py`, `neu.py`;
   `learn.py` learns the weights of the features (automatic labels from the
   archive structure proved too noisy — it needs decisions of the user).

Timings on a Raspberry Pi 4: index 2.1 s, counts 66 s, a list in well under a
second.

## Open

- Learning the weights from the decisions (from about 200 on, see
  `SCORING.md`).
- Entry from VDR's "Edit recording" menu: needs a patch on the VDR core.
- Error counts of old recordings (VDR 2.4.6 didn't count them): Red in the
  info does it for one recording; still open is doing it for all recordings
  of a list from the list.
