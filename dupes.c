/*
 * dupes.c: A plugin for the Video Disk Recorder
 *
 * See the README file for copyright information and how to reach the author.
 */

#include <vdr/plugin.h>
#include <vdr/videodir.h>
#include "index.h"

static const char *VERSION        = "0.0.1";
static const char *DESCRIPTION    = trNOOP("Find duplicates of recordings");

class cPluginDupes : public cPlugin {
private:
  cString RelativePath(const std::string &FileName);
  cString ListCandidates(const char *Option, int &ReplyCode);
public:
  cPluginDupes(void);
  virtual ~cPluginDupes() override;
  virtual const char *Version(void) override { return VERSION; }
  virtual const char *Description(void) override { return tr(DESCRIPTION); }
  virtual bool Start(void) override;
  virtual void Stop(void) override;
  virtual const char **SVDRPHelpPages(void) override;
  virtual cString SVDRPCommand(const char *Command, const char *Option, int &ReplyCode) override;
  };

cPluginDupes::cPluginDupes(void)
{
}

cPluginDupes::~cPluginDupes()
{
}

bool cPluginDupes::Start(void)
{
  DupesIndexer.Start();
  return true;
}

void cPluginDupes::Stop(void)
{
  DupesIndexer.Stop();
}

cString cPluginDupes::RelativePath(const std::string &FileName)
{
  const char *VideoDirectory = cVideoDirectory::Name();
  int l = strlen(VideoDirectory);
  if (strncmp(FileName.c_str(), VideoDirectory, l) == 0 && FileName[l] == '/')
     return FileName.c_str() + l + 1;
  return FileName.c_str();
}

cString cPluginDupes::ListCandidates(const char *Option, int &ReplyCode)
{
  char *Buffer = strdup(Option ? Option : "");
  char *Arg = skipspace(Buffer);
  int Max = 8;
  if (char *p = strrchr(Arg, ' ')) {
     if (isnumber(skipspace(p))) {
        Max = atoi(skipspace(p));
        *p = 0;
        }
     }
  stripspace(Arg);
  cString FileName;
  if (isnumber(Arg)) {
     LOCK_RECORDINGS_READ;
     if (const cRecording *Recording = Recordings->GetById(atoi(Arg)))
        FileName = Recording->FileName();
     }
  else if (*Arg)
     FileName = *Arg == '/' ? cString(Arg) : AddDirectory(cVideoDirectory::Name(), Arg);
  free(Buffer);
  if (!*FileName) {
     ReplyCode = 501;
     return "Recording not found";
     }
  cDupesIndex *Index = DupesIndexer.Lock();
  if (!Index) {
     ReplyCode = 451;
     return "Index not ready yet";
     }
  int i = Index->Find(FileName);
  if (i < 0) {
     DupesIndexer.Unlock();
     ReplyCode = 550;
     return cString::sprintf("Recording \"%s\" not in the index", *FileName);
     }
  std::vector<cDupesCandidate> Candidates;
  Index->Candidates(i, Max, Candidates);
  cString Reply = "";
  for (size_t c = 0; c < Candidates.size(); c++) {
      const cDupesCandidate &Candidate = Candidates[c];
      cString Label = Candidate.features.label >= 0 ? cString::sprintf("%.3f", Candidate.features.label) : cString("-");
      Reply = cString::sprintf("%s%s%.3f %.3f %s %s", *Reply, c ? "\n" : "", Candidate.score, Candidate.features.cosine, *Label, *RelativePath(Index->Entry(Candidate.index).fileName));
      }
  DupesIndexer.Unlock();
  return *Reply ? Reply : cString("No candidates");
}

const char **cPluginDupes::SVDRPHelpPages(void)
{
  static const char *HelpPages[] = {
    "DUPES <recording> [ <max> ]\n"
    "    List the candidates for duplicates of the given recording, best first,\n"
    "    at most <max> (default 8). The recording is given by its number as in\n"
    "    LSTR or by its path in the video directory. Each line has the score,\n"
    "    the cosine of the descriptions, the similarity of the names ('-' if\n"
    "    one has none) and the path of the candidate.",
    "STAT\n"
    "    Show the size of the index and how long it took to build.",
    NULL
    };
  return HelpPages;
}

cString cPluginDupes::SVDRPCommand(const char *Command, const char *Option, int &ReplyCode)
{
  if (strcasecmp(Command, "DUPES") == 0)
     return ListCandidates(Option, ReplyCode);
  if (strcasecmp(Command, "STAT") == 0) {
     cDupesIndex *Index = DupesIndexer.Lock();
     if (!Index) {
        ReplyCode = 451;
        return "Index not ready yet";
        }
     cString Reply = cString::sprintf("%d recordings, %d words, built in %d ms", Index->Count(), Index->Words(), DupesIndexer.BuildTime());
     DupesIndexer.Unlock();
     return Reply;
     }
  return NULL;
}

VDRPLUGINCREATOR(cPluginDupes); // Don't touch this!
