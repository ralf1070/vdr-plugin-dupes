/*
 * dupes.c: A plugin for the Video Disk Recorder
 *
 * See the README file for copyright information and how to reach the author.
 */

#include <vdr/plugin.h>
#include <vdr/remote.h>
#include <vdr/videodir.h>
#include "decisions.h"
#include "genindex.h"
#include "index.h"
#include "menu.h"
#include "setup.h"

static const char *VERSION        = "0.8.3";
static const char *DESCRIPTION    = trNOOP("Find duplicates of recordings");
static const char *MAINMENUENTRY  = trNOOP("Duplicates");

class cPluginDupes : public cPlugin {
private:
  cString RecordingFileName(const char *Arg);
  cString ListCandidates(const char *Option, int &ReplyCode);
  cString Replace(const char *Option, int &ReplyCode);
  cString GenerateIndex(const char *Option, int &ReplyCode);
  cString Decide(const char *Option, int &ReplyCode);
  cString ListDecisions(int &ReplyCode);
public:
  cPluginDupes(void);
  virtual ~cPluginDupes() override;
  virtual const char *Version(void) override { return VERSION; }
  virtual const char *Description(void) override { return tr(DESCRIPTION); }
  virtual bool Start(void) override;
  virtual void Stop(void) override;
  virtual void MainThreadHook(void) override;
  virtual const char *MainMenuEntry(void) override { return DupesSetup.MainMenuEntry() ? tr(MAINMENUENTRY) : NULL; }
  virtual cOsdObject *MainMenuAction(void) override { return DupesMainMenu(); }
  virtual cMenuSetupPage *SetupMenu(void) override { return new cMenuSetupDupes; }
  virtual bool SetupParse(const char *Name, const char *Value) override { return DupesSetup.Parse(Name, Value); }
  virtual bool Service(const char *Id, void *Data = NULL) override;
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
  DupesDecisions.Load(ConfigDirectory(Name()));
  DupesIndexer.Start();
  DupesStartStatus();
  return true;
}

void cPluginDupes::Stop(void)
{
  DupesStopStatus();
  DupesIndexGenerator.Stop();
  DupesIndexer.Stop();
}

// the service of VDR's "Recording info" menu, see VDR's PLUGINS.html (needs a patched VDR):
struct RecordingInfoKey_v1_0 {
  const cRecording *recording;
  eKeys key;
  const char *text;
  cOsdMenu *menu;
  };

bool cPluginDupes::Service(const char *Id, void *Data)
{
  if (strcmp(Id, "RecordingInfoKey-v1.0::Button") == 0) {
     if (!Data)
        return true;
     RecordingInfoKey_v1_0 *Key = (RecordingInfoKey_v1_0 *)Data;
     if (!DupesSetup.infoKey || Key->key != kRed + DupesSetup.infoKey - 1)
        return false;
     std::shared_ptr<cDupesIndex> Index = DupesIndexer.Index();
     int i = Index ? Index->Find(Key->recording->FileName()) : -1;
     if (i < 0 || Index->CandidateCount(i) == 0)
        return false;
     static cString Text;
     int Count = Index->CandidateCount(i);
     Text = Count > 0 ? cString::sprintf("%s (%d)", tr("Duplicates"), Count) : cString::sprintf("%s (…)", tr("Duplicates"));
     Key->text = Text;
     return true;
     }
  if (strcmp(Id, "RecordingInfoKey-v1.0::Action") == 0) {
     if (!Data)
        return true;
     RecordingInfoKey_v1_0 *Key = (RecordingInfoKey_v1_0 *)Data;
     Key->menu = new cMenuDupesList(Key->recording->FileName(), dloRecordingInfo);
     return true;
     }
  return false;
}

void cPluginDupes::MainThreadHook(void)
{
  if (DupesReturnPending())
     cRemote::CallPlugin("dupes");
}

cString cPluginDupes::RecordingFileName(const char *Arg)
{
  if (isnumber(Arg)) {
     LOCK_RECORDINGS_READ;
     if (const cRecording *Recording = Recordings->GetById(atoi(Arg)))
        return Recording->FileName();
     return NULL;
     }
  if (*Arg)
     return *Arg == '/' ? cString(Arg) : AddDirectory(cVideoDirectory::Name(), Arg);
  return NULL;
}

cString cPluginDupes::Replace(const char *Option, int &ReplyCode)
{
  char *Buffer = strdup(Option ? Option : "");
  char *Arg = skipspace(Buffer);
  char *Duplicate = strchr(Arg, ' ');
  if (Duplicate)
     *Duplicate++ = 0;
  cString FileName = RecordingFileName(Arg);
  cString DuplicateFileName = RecordingFileName(Duplicate ? skipspace(stripspace(Duplicate)) : "");
  free(Buffer);
  if (!*FileName || !*DuplicateFileName) {
     ReplyCode = 501;
     return "Missing or unknown recording";
     }
  std::string NewFileName;
  if (const char *Error = DupesReplace(*FileName, *DuplicateFileName, NewFileName, false)) {
     ReplyCode = 554;
     return Error;
     }
  return cString::sprintf("Replaced by %s", *DupesRelativePath(NewFileName));
}

cString cPluginDupes::GenerateIndex(const char *Option, int &ReplyCode)
{
  char *Buffer = strdup(Option ? Option : "");
  char *Arg = stripspace(skipspace(Buffer));
  if (!*Arg) {
     free(Buffer);
     cString Status = DupesIndexGenerator.Status();
     return isempty(Status) ? cString("No index file is being regenerated") : Status;
     }
  cString FileName = RecordingFileName(Arg);
  free(Buffer);
  if (!*FileName) {
     ReplyCode = 501;
     return "Recording not found";
     }
  if (const char *Error = DupesIndexGenerator.Add(FileName)) {
     ReplyCode = 554;
     return Error;
     }
  return "Regenerating index file";
}

cString cPluginDupes::Decide(const char *Option, int &ReplyCode)
{
  if (const char *Error = DupesTakeDecision(Option ? Option : "")) {
     ReplyCode = 554;
     return Error;
     }
  return "Decision saved";
}

cString cPluginDupes::ListDecisions(int &ReplyCode)
{
  cString List = DupesDecisions.List();
  if (isempty(List)) {
     ReplyCode = 901;
     return "No decisions";
     }
  return List;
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
  cString FileName = RecordingFileName(Arg);
  free(Buffer);
  if (!*FileName) {
     ReplyCode = 501;
     return "Recording not found";
     }
  std::shared_ptr<cDupesIndex> Index = DupesIndexer.Index();
  if (!Index) {
     ReplyCode = 451;
     return "Index not ready yet";
     }
  int i = Index->Find(FileName);
  if (i < 0) {
     ReplyCode = 550;
     return cString::sprintf("Recording \"%s\" not in the index", *FileName);
     }
  std::vector<cDupesCandidate> Candidates;
  Index->Candidates(i, Max, Candidates);
  cString Reply = "";
  for (size_t c = 0; c < Candidates.size(); c++) {
      const cDupesCandidate &Candidate = Candidates[c];
      cString Label = Candidate.features.label >= 0 ? cString::sprintf("%.3f", Candidate.features.label) : cString("-");
      Reply = cString::sprintf("%s%s%.3f %.3f %s %s", *Reply, c ? "\n" : "", Candidate.score, Candidate.features.cosine, *Label, *DupesRelativePath(Index->Entry(Candidate.index).fileName));
      }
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
    "REPLACE <recording> <duplicate>\n"
    "    Replace the recording <duplicate> by <recording>: move <recording> to\n"
    "    the folder and name of <duplicate>, then delete <duplicate>. Neither\n"
    "    may be in use. Both are given as with DUPES.",
    "GENINDEX [ <recording> ]\n"
    "    Generate a new index file for the given recording (as with DUPES), in\n"
    "    the background, one recording after the other; this also counts its\n"
    "    errors anew. The recording must be a TS recording and not in use.\n"
    "    Without <recording>, show the recording being processed and those\n"
    "    waiting.",
    "DECIDE <decision>\n"
    "    Store a decision whether two recordings are duplicates, as sent by a\n"
    "    client that has this VDR as its default host. <decision> is a line as\n"
    "    in DECISIONS; '-' instead of 'y' or 'n', without the features, removes\n"
    "    the decision.",
    "DECISIONS\n"
    "    List the decisions whether two recordings are duplicates, one line\n"
    "    each, its fields separated by tabs: 'y' or 'n', the time, the keys of\n"
    "    the two recordings (the name of the directory and the title), the\n"
    "    version of the features and the features of the pair. Reply code 901\n"
    "    if there are none.",
    "STAT\n"
    "    Show the size of the index and how long it took to build.",
    "BENCH [ <max> ]\n"
    "    Compute the candidates of the first <max> recordings (default 1000)\n"
    "    and show how long that took.",
    NULL
    };
  return HelpPages;
}

cString cPluginDupes::SVDRPCommand(const char *Command, const char *Option, int &ReplyCode)
{
  if (strcasecmp(Command, "DUPES") == 0)
     return ListCandidates(Option, ReplyCode);
  if (strcasecmp(Command, "REPLACE") == 0)
     return Replace(Option, ReplyCode);
  if (strcasecmp(Command, "GENINDEX") == 0)
     return GenerateIndex(Option, ReplyCode);
  if (strcasecmp(Command, "DECIDE") == 0)
     return Decide(Option, ReplyCode);
  if (strcasecmp(Command, "DECISIONS") == 0)
     return ListDecisions(ReplyCode);
  if (strcasecmp(Command, "BENCH") == 0 || strcasecmp(Command, "STAT") == 0) {
     std::shared_ptr<cDupesIndex> Index = DupesIndexer.Index();
     if (!Index) {
        ReplyCode = 451;
        return "Index not ready yet";
        }
     if (strcasecmp(Command, "STAT") == 0)
        return cString::sprintf("%d recordings, %d words, built in %d ms", Index->Count(), Index->Words(), DupesIndexer.BuildTime());
     int Recordings, Pairs, Ms;
     Index->Benchmark(Option && *Option ? atoi(Option) : 1000, Recordings, Pairs, Ms);
     return cString::sprintf("%d recordings, %d pairs, %d ms", Recordings, Pairs, Ms);
     }
  return NULL;
}

VDRPLUGINCREATOR(cPluginDupes); // Don't touch this!
