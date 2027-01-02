/*
 * index.h: The index of all recordings and the comparison of two of them
 *
 * See the README file for copyright information and how to reach the author.
 */

#ifndef __DUPES_INDEX_H
#define __DUPES_INDEX_H

#include <vdr/recording.h>
#include <vdr/thread.h>
#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#define SCORETHRESHOLD  0.30 // candidates below this are not listed
#define FEATURESVERSION 1    // stored with each decision; raise when the meaning of a feature changes

cString DupesRelativePath(const std::string &FileName);
       ///< Returns the path of the recording with the given FileName relative to
       ///< the video directory, or FileName if it isn't in there.

size_t DescriptionLength(const std::string &Description);
       ///< Returns the length of Description without the list of cuts
       ///< ("Schnitte: ...") some descriptions end with.

class cDupesEntry {
public:
  std::string fileName;    // full path of the recording's directory
  std::string key;         // the name of the recording's directory and its title, see Key()
  std::string folder;      // as in cRecording::Folder()
  std::string name;        // as in cRecording::BaseName()
  std::string channel;
  time_t start;
  bool pes;                // a PES recording (affects reading the marks)
  std::string title;
  std::string shortText;
  std::string description; // only until the index is built
  bool edited;
  double framesPerSecond;
  int frames;              // -1 if unknown
  int errors;              // -1 if unknown
  int hd;                  // 1 HD, 0 SD, -1 unknown
  int year;                // production year, 0 if unknown
  int part;                // "(2)", "Teil 2"; 0 if none
  int season;              // "(S01/E09)": 1; 0 if none
  int episode;             // "(S01/E09)": 9; 0 if none
  int sequel;              // "Ice Age 4"; 0 if none
  bool hasDescription;
  int nameCount;           // the number of recordings with the same label words
  std::vector<std::pair<int, float> > terms;    // weighted word counts, in the order the words first occur
  std::vector<int> titleWords;                  // sorted
  std::vector<int> labelWords;                  // sorted; the words naming the film or episode
  std::vector<int> titleLabelWords;             // sorted; the same from the title alone
  std::vector<std::pair<int, float> > vector;   // TF-IDF, sorted by word
  std::vector<std::pair<int, float> > ranked;   // the same, by weight (descending, stable)
  cDupesEntry(void) { start = 0; pes = edited = hasDescription = false; framesPerSecond = 0; frames = errors = hd = -1; year = part = season = episode = sequel = nameCount = 0; }
  int Minutes(void) const { return Minutes(frames); }
       ///< Returns the length in minutes, or -1 if unknown.
  int Minutes(int Frames) const;
       ///< Returns the length in minutes of the given number of frames of this
       ///< recording, or -1 if unknown.
  int NetMinutes(void) const;
       ///< Returns the length of what is kept in minutes: the length of an edited
       ///< recording, or the sum of the parts between its editing marks.
       ///< Returns -1 if there are no marks. Reads the marks, so use it only for
       ///< recordings that are shown.
  };

class cDupesFeatures {
public:
  double cosine;           // of the descriptions, without the words of the series
  double label;            // similarity of the names, -1 if one of them has none
  double labelOnly;        // the same without the subtitle rule below, -1 if one of them has none
  bool contained;          // one title is the other plus a subtitle
  bool oneDescription;     // only one of them has a description
  bool namesUnique;        // neither name is shared by more than NAMEMAXCOUNT recordings
  double title;            // Jaccard index of the title words
  bool titles;             // both have title words
  bool sequel;             // the sequel numbers differ
  bool part;               // the part or episode numbers differ
  bool yearDiff;           // the production years differ by more than one
  bool yearKnown;          // both have a production year
  double HandScore(void) const;
       ///< Returns the score of the hand-tuned formula, between 0 and 1.
  cString ToString(void) const;
       ///< Returns the features as "name=value", separated by blanks.
  };

class cDupesCandidate {
public:
  int index;
  double score;
  cDupesFeatures features;
  };

class cDupesIndex {
private:
  std::vector<cDupesEntry> entries;
  std::unordered_map<std::string, int> wordIds;
  std::vector<std::string> words;
  std::vector<int> df;                          // how many recordings have the word in their text
  std::vector<int> labelDf;                     // ... in their title or short text
  std::vector<std::vector<int> > postings;
  std::unordered_map<std::string, std::vector<int> > folders;
  std::unordered_map<std::string, std::vector<int> > seriesWords;
  std::unordered_map<std::string, int> byFileName;
  std::unique_ptr<std::atomic<int>[]> counts;   // see CandidateCount()
  std::unique_ptr<std::atomic<float>[]> bests;  // see BestScore()
  int maxDf;
  int WordId(const std::string &Word);
  void BuildSeriesWords(void);
  const std::vector<int> &SeriesWords(const std::string &Folder) const;
  void Label(const std::vector<int> &Words, const std::vector<int> &Common, std::vector<int> &Label) const;
  double LabelJaccard(const std::vector<int> &a, const std::vector<int> &b) const;
public:
  cDupesIndex(void);
  void Add(const cRecording *Recording);
       ///< Adds the given Recording. Must be called with the recordings locked;
       ///< copies what it needs.
  void Build(void);
       ///< Builds the index after all recordings have been added. Takes a while,
       ///< and doesn't need any lock.
  int Count(void) const { return entries.size(); }
  void Summarize(int Index) const;
       ///< Counts the candidates of the recording at Index that reach SCORETHRESHOLD
       ///< and haven't been decided to be no duplicates. May run while other
       ///< threads use the index.
  void SummarizeKeys(const std::string &KeyA, const std::string &KeyB) const;
       ///< Counts the candidates of the recordings with the given keys again.
  void TakeSummaries(const cDupesIndex &Index, std::vector<int> &New);
       ///< Takes the counts of the recordings that are also in the given Index, so
       ///< that they are shown until they are counted again, and stores the
       ///< others in New.
  int CandidateCount(int Index) const { return counts[Index]; }
       ///< Returns how many candidates of the recording at Index reach
       ///< SCORETHRESHOLD, or -1 if they haven't been counted yet.
  double BestScore(int Index) const { return bests[Index]; }
       ///< Returns the best score of a candidate of the recording at Index.
  void Folder(const std::string &Folder, std::vector<std::pair<std::string, int> > &SubFolders, std::vector<int> &Recordings) const;
       ///< Stores the sub-folders of Folder ("" for the top level) with the number
       ///< of recordings below each, sorted by name, and the recordings directly in
       ///< Folder, sorted by name and start time.
  void Benchmark(int Max, int &Recordings, int &Pairs, int &Ms) const;
       ///< Computes the candidates of the first Max recordings and reports how
       ///< many pairs that took and how long.
  int Words(void) const { return words.size(); }
  const cDupesEntry &Entry(int Index) const { return entries[Index]; }
  int Find(const char *FileName) const;
       ///< Returns the index of the recording with the given FileName, or -1.
  cDupesFeatures Features(int a, int b) const;
       ///< Returns what is known about the recordings a and b as a pair.
  void Candidates(int Index, int Max, std::vector<cDupesCandidate> &Candidates) const;
       ///< Stores the Max best candidates for duplicates of the recording at
       ///< Index in Candidates, best first.
  void Significant(int Index, int Max, std::vector<std::string> &Words) const;
       ///< Stores the Max most significant words of the recording at Index.
  };

class cDupesIndexer : public cThread {
private:
  cMutex mutex;            // only for swapping the index
  cCondWait wait;
  std::shared_ptr<cDupesIndex> index;
  std::atomic<int> buildTime; // ms
  std::atomic<int> state;  // changes whenever the index or its counts change
protected:
  virtual void Action(void) override;
public:
  cDupesIndexer(void);
  virtual ~cDupesIndexer() override;
  void Stop(void);
  std::shared_ptr<cDupesIndex> Index(void);
       ///< Returns the current index, or an empty pointer if there is none yet.
       ///< The index doesn't change while it is held; a newer one may replace it
       ///< as the current index in the meantime.
  int BuildTime(void) const { return buildTime; }
  int State(void) const { return state; }
       ///< Returns a number that changes whenever the index or the counts of its
       ///< candidates change, so that menus know when to refresh.
  void Changed(void) { state++; }
       ///< Tells the menus to refresh.
  };

extern cDupesIndexer DupesIndexer;

#endif //__DUPES_INDEX_H
