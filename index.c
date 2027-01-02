/*
 * index.c: The index of all recordings and the comparison of two of them
 *
 * See the README file for copyright information and how to reach the author.
 */

#include "index.h"
#include "decisions.h"
#include "text.h"
#include <vdr/config.h>
#include <algorithm>
#include <map>
#include <math.h>
#include <set>
#include <vdr/videodir.h>

#define SIGNIFICANTWORDS   12    // the rarest words of a recording used to find candidates
#define MAXDFSHARE         0.03  // words in more recordings than this share are ignored
#define LABELMAXDF         300   // title/short text words in more recordings are metadata
#define NAMEMAXCOUNT       5     // a name (title and short text) of more recordings names no episode
#define SERIESMINSIZE      5     // folders with fewer recordings have no series words
#define SERIESSHARE        0.15  // words in more than this share of a folder belong to the series
#define QUIETTIME          3000  // ms without changes to the recordings' texts before the index is rebuilt
#define DETAILSTIME        60000 // ms until the index is rebuilt when only lengths or resolutions have changed
#define FETCHRETRY         60000 // ms until the decisions are fetched again after a failure

cDupesIndexer DupesIndexer;

cString DupesRelativePath(const std::string &FileName)
{
  const char *VideoDirectory = cVideoDirectory::Name();
  int l = strlen(VideoDirectory);
  if (strncmp(FileName.c_str(), VideoDirectory, l) == 0 && FileName[l] == '/')
     return FileName.c_str() + l + 1;
  return FileName.c_str();
}

size_t DescriptionLength(const std::string &Description)
{
  size_t p = Description.find("\nSchnitte: ");
  return p == std::string::npos ? Description.size() : p;
}

// --- cDupesEntry -----------------------------------------------------------

int cDupesEntry::Minutes(int Frames) const
{
  if (Frames <= 0 || framesPerSecond <= 0)
     return -1;
  return int(round(Frames / framesPerSecond / 60));
}

int cDupesEntry::NetMinutes(void) const
{
  if (edited)
     return Minutes();
  cMarks Marks;
  if (!Marks.Load(fileName.c_str(), framesPerSecond > 0 ? framesPerSecond : DEFAULTFRAMESPERSECOND, pes) || Marks.Count() < 2)
     return -1;
  std::vector<int> Positions;
  for (const cMark *m = Marks.First(); m; m = Marks.Next(m))
      Positions.push_back(m->Position());
  std::sort(Positions.begin(), Positions.end());
  int Frames = 0;
  for (size_t i = 0; i + 1 < Positions.size(); i += 2)
      Frames += Positions[i + 1] - Positions[i];
  return int(round(Frames / (framesPerSecond > 0 ? framesPerSecond : DEFAULTFRAMESPERSECOND) / 60));
}

// --- cDupesFeatures --------------------------------------------------------

double cDupesFeatures::HandScore(void) const
{
  double Score = cosine;
  if (oneDescription && namesUnique) {
     // the names are all there is to compare (see SCORING.md)
     double Label = std::max(labelOnly, 0.0);
     Score = Label * (0.3 + 0.7 * Label);
     }
  else if (label >= 0)
     Score = (0.75 * cosine + 0.25 * label) * (0.3 + 0.7 * label);
  if (titles && title < 0.2 && cosine < 0.5)
     Score *= 0.6;
  if (sequel)
     Score *= 0.35;
  if (part)
     Score *= 0.35;
  if (yearDiff && cosine < 0.7)
     Score *= 0.3;
  return Score;
}

cString cDupesFeatures::ToString(void) const
{
  return cString::sprintf("cosine=%s label=%s labelOnly=%s contained=%d oneDescription=%d namesUnique=%d title=%s titles=%d sequel=%d part=%d yearDiff=%d yearKnown=%d",
    *dtoa(cosine, "%.4f"), *dtoa(label, "%.4f"), *dtoa(labelOnly, "%.4f"), contained, oneDescription, namesUnique, *dtoa(title, "%.4f"), titles, sequel, part, yearDiff, yearKnown);
}

// --- cDupesIndex -----------------------------------------------------------

cDupesIndex::cDupesIndex(void)
{
  maxDf = 0;
}

int cDupesIndex::WordId(const std::string &Word)
{
  std::unordered_map<std::string, int>::iterator it = wordIds.find(Word);
  if (it != wordIds.end())
     return it->second;
  int Id = words.size();
  wordIds[Word] = Id;
  words.push_back(Word);
  return Id;
}

void cDupesIndex::Add(const cRecording *Recording)
{
  cDupesEntry e;
  e.fileName = Recording->FileName();
  e.folder = *Recording->Folder();
  e.name = Recording->BaseName();
  e.start = Recording->Start();
  e.pes = Recording->IsPesRecording();
  e.edited = Recording->IsEdited();
  e.frames = Recording->NumFrames();
  if (const cRecordingInfo *Info = Recording->Info()) {
     e.title = Info->Title() ? Info->Title() : "";
     e.shortText = Info->ShortText() ? Info->ShortText() : "";
     e.description = Info->Description() ? Info->Description() : "";
     e.channel = Info->ChannelName() ? Info->ChannelName() : "";
     e.framesPerSecond = Info->FramesPerSecond();
     e.errors = Info->Errors();
     if (Info->FrameHeight())
        e.hd = Info->FrameHeight() >= 720;
     else if (const cComponents *Components = Info->Components()) {
        for (int i = 0; i < Components->NumComponents(); i++) {
            const tComponent *c = Components->Component(i);
            if (c->stream == 1 || c->stream == 5) {
               e.hd = c->stream == 1 ? c->type >= 0x09 : c->type >= 0x0B;
               break;
               }
            }
        }
     }
  // The name of the directory stays the same when the recording is renamed,
  // moved or cut; with old PES recordings it holds priority and lifetime
  // instead of the channel, so the title tells them apart:
  const char *Slash = strrchr(e.fileName.c_str(), '/');
  e.key = std::string(Slash ? Slash + 1 : e.fileName.c_str()) + " " + e.title;
  for (size_t i = 0; i < e.key.size(); i++) {
      if (e.key[i] == '\t' || e.key[i] == '\n' || e.key[i] == '\r')
         e.key[i] = ' ';
      }
  entries.push_back(e);
}

static void SortedUnique(std::vector<int> &v)
{
  std::sort(v.begin(), v.end());
  v.erase(std::unique(v.begin(), v.end()), v.end());
}

void cDupesIndex::Build(void)
{
  // the words of each recording:
  for (size_t i = 0; i < entries.size(); i++) {
      cDupesEntry &e = entries[i];
      e.description.erase(DescriptionLength(e.description));
      e.hasDescription = !e.description.empty();
      if (!Episode(e.title, e.season, e.episode))
         Episode(e.shortText, e.season, e.episode);
      e.year = ProductionYear(e.shortText.c_str());
      e.part = PartNumber((e.shortText + " " + e.title).c_str());
      e.sequel = SequelNumber(e.title.c_str());
      std::unordered_map<int, size_t> Position;
      const struct { const std::string *text; int weight; } Texts[] = {
        { &e.title, 3 },
        { &e.shortText, 2 },
        { &e.description, 1 },
        };
      for (int t = 0; t < 3; t++) {
          if (t <= 1) {
             std::vector<std::string> Labels;
             SplitLabelWords(Texts[t].text->c_str(), Labels);
             for (size_t l = 0; l < Labels.size(); l++) {
                 if (!IsLabelWord(Labels[l]))
                    continue;
                 if (t == 0)
                    e.titleLabelWords.push_back(WordId(Labels[l]));
                 e.labelWords.push_back(WordId(Labels[l]));
                 }
             }
          std::vector<std::string> Words;
          SplitWords(Texts[t].text->c_str(), Words);
          for (size_t w = 0; w < Words.size(); w++) {
              const std::string &Word = Words[w];
              if (!IsWord(Word))
                 continue;
              int Id = WordId(Word);
              if (t == 0)
                 e.titleWords.push_back(Id);
              std::unordered_map<int, size_t>::iterator it = Position.find(Id);
              if (it == Position.end()) {
                 Position[Id] = e.terms.size();
                 e.terms.push_back(std::make_pair(Id, float(Texts[t].weight)));
                 }
              else
                 e.terms[it->second].second += Texts[t].weight;
              }
          }
      SortedUnique(e.titleWords);
      SortedUnique(e.labelWords);
      SortedUnique(e.titleLabelWords);
      std::string().swap(e.description);
      }
  // how common each word is:
  df.assign(words.size(), 0);
  labelDf.assign(words.size(), 0);
  std::map<std::vector<int>, int> NameCount;
  for (size_t i = 0; i < entries.size(); i++) {
      const cDupesEntry &e = entries[i];
      for (size_t t = 0; t < e.terms.size(); t++)
          df[e.terms[t].first]++;
      for (size_t t = 0; t < e.labelWords.size(); t++)
          labelDf[e.labelWords[t]]++;
      NameCount[e.labelWords]++;
      }
  for (size_t i = 0; i < entries.size(); i++)
      entries[i].nameCount = NameCount[entries[i].labelWords];
  int n = entries.size();
  maxDf = std::max(2, int(n * MAXDFSHARE));
  // the weighted words of each recording:
  postings.assign(words.size(), std::vector<int>());
  for (size_t i = 0; i < entries.size(); i++) {
      cDupesEntry &e = entries[i];
      double Norm = 0;
      for (size_t t = 0; t < e.terms.size(); t++) {
          int Id = e.terms[t].first;
          if (df[Id] <= maxDf) {
             double v = e.terms[t].second * log(double(n) / df[Id]);
             e.ranked.push_back(std::make_pair(Id, v));
             Norm += v * v;
             }
          }
      Norm = Norm > 0 ? sqrt(Norm) : 1.0;
      for (size_t t = 0; t < e.ranked.size(); t++) {
          e.ranked[t].second /= Norm;
          postings[e.ranked[t].first].push_back(i);
          }
      e.vector = e.ranked;
      std::sort(e.vector.begin(), e.vector.end());
      std::stable_sort(e.ranked.begin(), e.ranked.end(), [](const std::pair<int, float> &a, const std::pair<int, float> &b) { return a.second > b.second; });
      folders[e.folder].push_back(i);
      byFileName[e.fileName] = i;
      }
  BuildSeriesWords();
  counts.reset(new std::atomic<int>[n]);
  bests.reset(new std::atomic<float>[n]);
  for (int i = 0; i < n; i++) {
      counts[i] = -1;
      bests[i] = 0;
      }
}

void cDupesIndex::TakeSummaries(const cDupesIndex &Index, std::vector<int> &New)
{
  for (size_t i = 0; i < entries.size(); i++) {
      int Old = Index.Find(entries[i].fileName.c_str());
      if (Old >= 0) {
         counts[i] = Index.CandidateCount(Old);
         bests[i] = Index.BestScore(Old);
         }
      else
         New.push_back(i);
      }
}

int cDupesIndex::Find(const char *FileName) const
{
  std::unordered_map<std::string, int>::const_iterator it = byFileName.find(FileName);
  return it != byFileName.end() ? it->second : -1;
}

void cDupesIndex::BuildSeriesWords(void)
{
  for (std::unordered_map<std::string, std::vector<int> >::const_iterator f = folders.begin(); f != folders.end(); f++) {
      const std::vector<int> &Members = f->second;
      if (Members.size() < SERIESMINSIZE)
         continue;
      std::unordered_map<int, int> Count;
      for (size_t m = 0; m < Members.size(); m++) {
          const cDupesEntry &e = entries[Members[m]];
          std::set<int> Ids; // label words count too: "fünf" from "Babylon 5" is no term
          for (size_t t = 0; t < e.terms.size(); t++)
              Ids.insert(e.terms[t].first);
          Ids.insert(e.labelWords.begin(), e.labelWords.end());
          for (std::set<int>::const_iterator i = Ids.begin(); i != Ids.end(); i++)
              Count[*i]++;
          }
      std::vector<int> &Words = seriesWords[f->first];
      double Limit = std::max(2.0, Members.size() * SERIESSHARE);
      for (std::unordered_map<int, int>::iterator c = Count.begin(); c != Count.end(); c++) {
          if (c->second > Limit)
             Words.push_back(c->first);
          }
      std::sort(Words.begin(), Words.end());
      }
}

const std::vector<int> &cDupesIndex::SeriesWords(const std::string &Folder) const
{
  static const std::vector<int> None;
  std::unordered_map<std::string, std::vector<int> >::const_iterator it = seriesWords.find(Folder);
  return it != seriesWords.end() ? it->second : None;
}

static bool Contains(const std::vector<int> &Sorted, int Id)
{
  return std::binary_search(Sorted.begin(), Sorted.end(), Id);
}

static double Cosine(const std::vector<std::pair<int, float> > &a, const std::vector<std::pair<int, float> > &b, const std::vector<int> &Ignore)
{
  double Dot = 0, NormA = 0, NormB = 0;
  size_t j = 0;
  for (size_t i = 0; i < a.size(); i++) {
      if (Contains(Ignore, a[i].first))
         continue;
      NormA += double(a[i].second) * a[i].second;
      while (j < b.size() && b[j].first < a[i].first)
            j++;
      if (j < b.size() && b[j].first == a[i].first)
         Dot += double(a[i].second) * b[j].second;
      }
  for (size_t i = 0; i < b.size(); i++) {
      if (!Contains(Ignore, b[i].first))
         NormB += double(b[i].second) * b[i].second;
      }
  return NormA > 0 && NormB > 0 ? Dot / (sqrt(NormA) * sqrt(NormB)) : 0.0;
}

static double Jaccard(const std::vector<int> &a, const std::vector<int> &b)
{
  if (a.empty() || b.empty())
     return 0.0;
  std::vector<int> Common;
  std::set_intersection(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(Common));
  return double(Common.size()) / (a.size() + b.size() - Common.size());
}

void cDupesIndex::Label(const std::vector<int> &Words, const std::vector<int> &Common, std::vector<int> &Label) const
{
  for (size_t i = 0; i < Words.size(); i++) {
      if (labelDf[Words[i]] <= LABELMAXDF && !Contains(Common, Words[i]))
         Label.push_back(Words[i]);
      }
}

double cDupesIndex::LabelJaccard(const std::vector<int> &a, const std::vector<int> &b) const
{
  double n = entries.size();
  double Shared = 0, All = 0;
  std::vector<int> Union;
  std::set_union(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(Union));
  for (size_t i = 0; i < Union.size(); i++) {
      double w = log(n / labelDf[Union[i]]);
      All += w;
      if (Contains(a, Union[i]) && Contains(b, Union[i]))
         Shared += w;
      }
  return All > 0 ? Shared / All : 0.0;
}

cDupesFeatures cDupesIndex::Features(int a, int b) const
{
  const cDupesEntry &A = entries[a];
  const cDupesEntry &B = entries[b];
  std::vector<int> Common;
  const std::vector<int> &SeriesA = SeriesWords(A.folder);
  const std::vector<int> &SeriesB = SeriesWords(B.folder);
  std::set_union(SeriesA.begin(), SeriesA.end(), SeriesB.begin(), SeriesB.end(), std::back_inserter(Common));
  cDupesFeatures f;
  f.cosine = Cosine(A.vector, B.vector, Common);
  std::vector<int> LabelA, LabelB;
  Label(A.labelWords, Common, LabelA);
  Label(B.labelWords, Common, LabelB);
  f.label = !LabelA.empty() && !LabelB.empty() ? LabelJaccard(LabelA, LabelB) : -1;
  f.labelOnly = f.label;
  std::vector<int> NameA, NameB;
  Label(A.titleLabelWords, Common, NameA);
  Label(B.titleLabelWords, Common, NameB);
  f.contained = false;
  if (!NameA.empty() && !NameB.empty()) {
     double Name = LabelJaccard(NameA, NameB);
     f.contained = std::includes(NameA.begin(), NameA.end(), NameB.begin(), NameB.end()) || std::includes(NameB.begin(), NameB.end(), NameA.begin(), NameA.end());
     if (f.contained)
        Name = std::max(Name, 0.8); // with or without a subtitle
     f.label = std::max(std::max(f.label, 0.0), Name);
     }
  f.title = Jaccard(A.titleWords, B.titleWords);
  f.titles = !A.titleWords.empty() && !B.titleWords.empty();
  f.sequel = A.sequel != B.sequel;
  if (A.episode && B.episode)
     f.part = A.season != B.season || A.episode != B.episode;
  else {
     // a series numbered "(9)" in one and "(S01/E09)" in the other:
     int PartA = A.episode ? A.episode : A.part;
     int PartB = B.episode ? B.episode : B.part;
     f.part = PartA && PartB && PartA != PartB;
     }
  f.oneDescription = A.hasDescription != B.hasDescription;
  f.namesUnique = A.nameCount <= NAMEMAXCOUNT && B.nameCount <= NAMEMAXCOUNT;
  f.yearKnown = A.year && B.year;
  f.yearDiff = f.yearKnown && abs(A.year - B.year) > 1;
  return f;
}

void cDupesIndex::Candidates(int Index, int Max, std::vector<cDupesCandidate> &Candidates) const
{
  Candidates.clear();
  const cDupesEntry &e = entries[Index];
  std::vector<int> Shared;
  std::set<int> Seen;
  for (size_t t = 0; t < e.ranked.size() && t < SIGNIFICANTWORDS; t++) {
      const std::vector<int> &Posting = postings[e.ranked[t].first];
      for (size_t p = 0; p < Posting.size(); p++) {
          if (Posting[p] != Index && Seen.insert(Posting[p]).second)
             Shared.push_back(Posting[p]);
          }
      }
  for (size_t i = 0; i < Shared.size(); i++) {
      cDupesCandidate c;
      c.index = Shared[i];
      c.features = Features(Index, Shared[i]);
      c.score = c.features.HandScore();
      Candidates.push_back(c);
      }
  std::stable_sort(Candidates.begin(), Candidates.end(), [](const cDupesCandidate &a, const cDupesCandidate &b) { return a.score > b.score; });
  if (int(Candidates.size()) > Max)
     Candidates.resize(Max);
}

void cDupesIndex::Summarize(int Index) const
{
  std::vector<cDupesCandidate> List;
  Candidates(Index, entries.size(), List);
  int n = 0;
  double Best = 0;
  for (size_t c = 0; c < List.size() && List[c].score >= SCORETHRESHOLD; c++) {
      if (DupesDecisions.Get(entries[Index].key, entries[List[c].index].key) == ddDistinct)
         continue;
      if (n++ == 0)
         Best = List[c].score;
      }
  bests[Index] = Best;
  counts[Index] = n;
}

void cDupesIndex::SummarizeKeys(const std::string &KeyA, const std::string &KeyB) const
{
  for (size_t i = 0; i < entries.size(); i++) {
      if (entries[i].key == KeyA || entries[i].key == KeyB)
         Summarize(i);
      }
}

void cDupesIndex::Folder(const std::string &Folder, std::vector<std::pair<std::string, int> > &SubFolders, std::vector<int> &Recordings) const
{
  std::string Prefix = Folder.empty() ? "" : Folder + FOLDERDELIMCHAR;
  std::map<std::string, int> Count;
  for (size_t i = 0; i < entries.size(); i++) {
      const cDupesEntry &e = entries[i];
      if (e.folder == Folder)
         Recordings.push_back(i);
      else if (e.folder.compare(0, Prefix.size(), Prefix) == 0) {
         std::string Rest = e.folder.substr(Prefix.size());
         Count[Rest.substr(0, Rest.find(FOLDERDELIMCHAR))]++;
         }
      }
  for (std::map<std::string, int>::iterator c = Count.begin(); c != Count.end(); c++)
      SubFolders.push_back(*c);
  std::sort(SubFolders.begin(), SubFolders.end(), [](const std::pair<std::string, int> &a, const std::pair<std::string, int> &b) { return strcoll(a.first.c_str(), b.first.c_str()) < 0; });
  std::sort(Recordings.begin(), Recordings.end(), [this](int a, int b) {
    int c = strcoll(entries[a].name.c_str(), entries[b].name.c_str());
    return c ? c < 0 : entries[a].start < entries[b].start;
    });
}

void cDupesIndex::Benchmark(int Max, int &Recordings, int &Pairs, int &Ms) const
{
  cTimeMs Time;
  Recordings = std::min(Max, Count());
  Pairs = 0;
  std::vector<cDupesCandidate> List;
  for (int i = 0; i < Recordings; i++) {
      Candidates(i, 1000000, List);
      Pairs += List.size();
      }
  Ms = Time.Elapsed();
}

void cDupesIndex::Significant(int Index, int Max, std::vector<std::string> &Words) const
{
  const cDupesEntry &e = entries[Index];
  for (size_t t = 0; t < e.ranked.size() && int(t) < Max; t++)
      Words.push_back(words[e.ranked[t].first]);
}

// --- cDupesSignature -------------------------------------------------------

enum eDupesChange { dcNone, dcDetails, dcErrors, dcTexts };

class cDupesSignature {
private:
  uint64_t texts;          // of the file names and texts, which the candidates depend on
  uint64_t errors;         // of the error counts, which are only shown
  uint64_t details;        // of the lengths and resolutions, which are only shown
public:
  cDupesSignature(void) { texts = errors = details = 0; }
  cDupesSignature(const cRecordings *Recordings);
       ///< Must be called with the recordings locked.
  eDupesChange Compare(const cDupesSignature &Signature) const;
  };

static uint64_t Mix(uint64_t Hash, uint8_t Byte)
{
  return (Hash ^ Byte) * 1099511628211ULL; // FNV-1a, 64 bit
}

static uint64_t MixNumber(uint64_t Hash, int64_t Number)
{
  for (int i = 0; i < 8; i++)
      Hash = Mix(Hash, uint8_t(Number >> (8 * i)));
  return Hash;
}

static uint64_t MixText(uint64_t Hash, const char *Text)
{
  for (; Text && *Text; Text++)
      Hash = Mix(Hash, uint8_t(*Text));
  return Mix(Hash, uint8_t(0));
}

cDupesSignature::cDupesSignature(const cRecordings *Recordings)
{
  texts = errors = details = 0;
  for (const cRecording *Recording = Recordings->First(); Recording; Recording = Recordings->Next(Recording)) {
      uint64_t t = MixText(14695981039346656037ULL, Recording->FileName());
      uint64_t e = t;
      uint64_t d = MixNumber(t, Recording->NumFrames());
      if (const cRecordingInfo *Info = Recording->Info()) {
         t = MixText(MixText(MixText(t, Info->Title()), Info->ShortText()), Info->Description());
         e = MixNumber(e, Info->Errors());
         d = MixNumber(MixNumber(d, Info->FrameHeight()), int64_t(Info->FramesPerSecond() * 1000));
         }
      // sums, so that the order of the list doesn't matter:
      texts += t;
      errors += e;
      details += d;
      }
}

eDupesChange cDupesSignature::Compare(const cDupesSignature &Signature) const
{
  if (texts != Signature.texts)
     return dcTexts;
  if (errors != Signature.errors)
     return dcErrors;
  if (details != Signature.details)
     return dcDetails;
  return dcNone;
}

// --- cDupesIndexer ---------------------------------------------------------

cDupesIndexer::cDupesIndexer(void)
:cThread("dupes indexer", true)
{
  buildTime = 0;
  state = 0;
}

cDupesIndexer::~cDupesIndexer()
{
  Stop();
}

void cDupesIndexer::Stop(void)
{
  Cancel(-1);
  wait.Signal();
  Cancel(5);
}

std::shared_ptr<cDupesIndex> cDupesIndexer::Index(void)
{
  cMutexLock MutexLock(&mutex);
  return index;
}

void cDupesIndexer::Action(void)
{
  cStateKey StateKey;
  cDupesSignature Seen;    // of the recordings when they were last looked at
  cTimeMs Quiet;
  cTimeMs FetchRetry;
  bool Pending = false;    // the index needs to be rebuilt...
  bool Soon = false;       // ...QUIETTIME after the last change, not DETAILSTIME
  bool Recount = true;     // the counts of all recordings are outdated
  bool Fetched = false;
  auto Changed = [&](int Timeout) {
    eDupesChange Change = dcNone;
    if (const cRecordings *Recordings = cRecordings::GetRecordingsRead(StateKey, Timeout)) {
       cDupesSignature Signature(Recordings);
       StateKey.Remove();
       Change = Signature.Compare(Seen);
       Seen = Signature;
       }
    if (Change == dcTexts) {
       if (!Soon)
          dsyslog("dupes: the file names or texts of the recordings have changed");
       Recount = Soon = true;
       Quiet.Set(QUIETTIME);
       }
    else if (Change == dcErrors && !Soon) {
       dsyslog("dupes: the error counts of the recordings have changed");
       Soon = true;
       Quiet.Set(QUIETTIME);
       }
    else if (Change == dcDetails && !Pending)
       Quiet.Set(DETAILSTIME);
    if (Change != dcNone)
       Pending = true;
    return Change;
    };
  while (Running()) {
        Changed(100);
        if (!Fetched && !Pending && *Setup.SVDRPDefaultHost && FetchRetry.TimedOut()) {
           int DecisionsState = DupesDecisions.State();
           Fetched = DupesDecisions.Fetch(Setup.SVDRPDefaultHost);
           FetchRetry.Set(FETCHRETRY);
           if (DupesDecisions.State() != DecisionsState) {
              Pending = Soon = Recount = true;
              Quiet.Set(0);
              }
           }
        if (Pending && Quiet.TimedOut()) {
           Pending = Soon = false;
           if (*Setup.SVDRPDefaultHost) {
              int DecisionsState = DupesDecisions.State();
              Fetched = DupesDecisions.Fetch(Setup.SVDRPDefaultHost);
              FetchRetry.Set(FETCHRETRY);
              if (DupesDecisions.State() != DecisionsState)
                 Recount = true;
              }
           cTimeMs Time;
           std::shared_ptr<cDupesIndex> NewIndex(new cDupesIndex);
           {
             LOCK_RECORDINGS_READ;
             Seen = cDupesSignature(Recordings);
             for (const cRecording *Recording = Recordings->First(); Recording; Recording = Recordings->Next(Recording))
                 NewIndex->Add(Recording);
           }
           NewIndex->Build();
           std::vector<int> New;
           if (std::shared_ptr<cDupesIndex> OldIndex = Index())
              NewIndex->TakeSummaries(*OldIndex, New);
           {
             cMutexLock MutexLock(&mutex);
             index = NewIndex;
           }
           buildTime = Time.Elapsed();
           state++;
           isyslog("dupes: indexed %d recordings with %d words in %d ms", NewIndex->Count(), NewIndex->Words(), int(buildTime));
           // count the candidates of new recordings and of their candidates first:
           Time.Set();
           int n = NewIndex->Count();
           std::vector<bool> Counted(n, false);
           std::vector<cDupesCandidate> List;
           for (size_t k = 0; k < New.size() && Running(); k++) {
               NewIndex->Summarize(New[k]);
               Counted[New[k]] = true;
               NewIndex->Candidates(New[k], n, List);
               for (size_t c = 0; c < List.size() && List[c].score >= SCORETHRESHOLD; c++) {
                   if (!Counted[List[c].index]) {
                      NewIndex->Summarize(List[c].index);
                      Counted[List[c].index] = true;
                      }
                   }
               }
           if (!New.empty()) {
              state++;
              isyslog("dupes: counted the candidates of %d new recordings in %d ms", int(New.size()), int(Time.Elapsed()));
              }
           // then those of the others, unless the texts change again:
           Time.Set();
           int Summarized = 0;
           int i = 0;
           for (; i < n && Running(); i++) {
               if (Counted[i] || !Recount && NewIndex->CandidateCount(i) >= 0)
                  continue;
               NewIndex->Summarize(i);
               if (++Summarized % 500 == 0 && Changed(10) == dcTexts)
                  break;
               }
           if (i == n)
              Recount = false;
           if (Summarized) {
              state++;
              isyslog("dupes: counted the candidates of %d of %d recordings in %d ms", Summarized, n, int(Time.Elapsed()));
              }
           }
        wait.Wait(1000);
        }
}
