/*
 * index.h: The index of all recordings and the comparison of two of them
 *
 * See the README file for copyright information and how to reach the author.
 */

#ifndef __DUPES_INDEX_H
#define __DUPES_INDEX_H

#include <vdr/recording.h>
#include <vdr/thread.h>
#include <string>
#include <unordered_map>
#include <vector>

#define SCORETHRESHOLD  0.30 // candidates below this are not listed

class cDupesEntry {
public:
  std::string fileName;    // full path of the recording's directory
  std::string folder;      // as in cRecording::Folder()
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
  int sequel;              // "Ice Age 4"; 0 if none
  std::vector<std::pair<int, float> > terms;    // weighted word counts, in the order the words first occur
  std::vector<int> titleWords;                  // sorted
  std::vector<int> labelWords;                  // sorted; the words naming the film or episode
  std::vector<int> titleLabelWords;             // sorted; the same from the title alone
  std::vector<std::pair<int, float> > vector;   // TF-IDF, sorted by word
  std::vector<std::pair<int, float> > ranked;   // the same, by weight (descending, stable)
  cDupesEntry(void) { edited = false; framesPerSecond = 0; frames = errors = hd = -1; year = part = sequel = 0; }
  };

class cDupesFeatures {
public:
  double cosine;           // of the descriptions, without the words of the series
  double label;            // similarity of the names, -1 if one of them has none
  bool contained;          // one title is the other plus a subtitle
  double title;            // Jaccard index of the title words
  bool titles;             // both have title words
  bool sequel;             // the sequel numbers differ
  bool part;               // the part numbers differ
  bool yearDiff;           // the production years differ by more than one
  bool yearKnown;          // both have a production year
  double HandScore(void) const;
       ///< Returns the score of the hand-tuned formula, between 0 and 1.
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
  int maxDf;
  int WordId(const std::string &Word);
  const std::vector<int> &SeriesWords(const std::string &Folder);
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
  int Words(void) const { return words.size(); }
  const cDupesEntry &Entry(int Index) const { return entries[Index]; }
  int Find(const char *FileName) const;
       ///< Returns the index of the recording with the given FileName, or -1.
  cDupesFeatures Features(int a, int b);
       ///< Returns what is known about the recordings a and b as a pair.
  void Candidates(int Index, int Max, std::vector<cDupesCandidate> &Candidates);
       ///< Stores the Max best candidates for duplicates of the recording at
       ///< Index in Candidates, best first.
  void Significant(int Index, int Max, std::vector<std::string> &Words) const;
       ///< Stores the Max most significant words of the recording at Index.
  };

class cDupesIndexer : public cThread {
private:
  cMutex mutex;
  cCondWait wait;
  cDupesIndex *index;
  int buildTime;           // ms
protected:
  virtual void Action(void) override;
public:
  cDupesIndexer(void);
  virtual ~cDupesIndexer() override;
  void Stop(void);
  cDupesIndex *Lock(void);
       ///< Locks the current index and returns it, or NULL if there is none yet.
       ///< Every call that returns an index must be followed by Unlock().
  void Unlock(void);
  int BuildTime(void) const { return buildTime; }
  };

extern cDupesIndexer DupesIndexer;

#endif //__DUPES_INDEX_H
