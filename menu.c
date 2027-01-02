/*
 * menu.c: The menus of the plugin
 *
 * See the README file for copyright information and how to reach the author.
 */

#include "menu.h"
#include "decisions.h"
#include "genindex.h"
#include "index.h"
#include <vdr/menu.h>
#include <vdr/recording.h>
#include <vdr/skins.h>
#include <vdr/font.h>
#include <vdr/interface.h>
#include <vdr/status.h>
#include <vdr/videodir.h>
#include <fontconfig/fontconfig.h>
#include <algorithm>
#include <map>
#include <set>
#include <sys/stat.h>
#include <time.h>

#define MAXCANDIDATES  50 // most candidates shown in a list
#define LIVETIME       70 // s after the last change of its index file that the length of a recording is read anew
#define LIVEINTERVAL 1000 // ms between the readings of such lengths
#define MINPATHHEAD     5 // characters of a shortened path that stay visible at its start

#define CHARTEXTMISSING 0xE01D // VDRSymbols: a text page, struck through
#define CHARBALLOTBOXX  0x2612 // ☒

static const int ListTabs[] = { 6, 5, 6, 10, 9 }; // the columns of a list before the path

static std::string LastList;   // the list a recording was played from
static bool LastListFromRecordings = false; // ... opened from VDR's recording info
static std::string ListOpenedAt; // the recording whose info the list was opened from
static std::string Played;     // the recording played from it
static bool ReturnPending = false;
static bool Returning = false; // the plugin is called to reopen LastList

// --- cDupesStatus ----------------------------------------------------------

class cDupesStatus : public cStatus {
protected:
  virtual void Replaying(const cControl *Control, const char *Name, const char *FileName, bool On) override;
  };

void cDupesStatus::Replaying(const cControl *Control, const char *Name, const char *FileName, bool On)
{
  if (On)
     ReturnPending = false;
  else if (FileName && !Played.empty() && Played == FileName) {
     ReturnPending = !LastList.empty();
     Played.clear();
     }
}

static cDupesStatus *DupesStatus = NULL;

void DupesStartStatus(void)
{
  if (!DupesStatus)
     DupesStatus = new cDupesStatus;
}

void DupesStopStatus(void)
{
  delete DupesStatus;
  DupesStatus = NULL;
}

bool DupesReturnPending(void)
{
  cMutexLock MutexLock;
  if (ReturnPending && !cControl::Control(MutexLock)) {
     ReturnPending = false;
     Returning = true;
     return true;
     }
  return false;
}

// --- helpers ---------------------------------------------------------------

static cString FormatScore(double Score)
{
  return cString::sprintf("%d%%", int(Score * 100 + 0.5));
}

static cString FormatDate(time_t Time)
{
  struct tm tm_r;
  char Buffer[16];
  strftime(Buffer, sizeof(Buffer), "%d.%m.%y", localtime_r(&Time, &tm_r));
  return Buffer;
}

static std::string FolderPath(const std::string &Folder)
{
  std::string Path = Folder;
  for (size_t i = 0; i < Path.size(); i++) {
      if (Path[i] == FOLDERDELIMCHAR)
         Path[i] = '/';
      }
  return Path;
}

static int FontHasChar(const cFont *Font, uint Char)
{
  // the name of a FreeType font is the name of its file:
  const char *FileName = Font->FontName();
  if (isempty(FileName))
     return -1;
  int Has = -1;
  FcInit();
  FcPattern *Pattern = FcPatternBuild(NULL, FC_FILE, FcTypeString, FileName, (char *)NULL);
  FcObjectSet *Objects = FcObjectSetBuild(FC_CHARSET, (char *)NULL);
  if (FcFontSet *Fonts = FcFontList(NULL, Pattern, Objects)) {
     for (int i = 0; i < Fonts->nfont && Has <= 0; i++) {
         FcCharSet *CharSet = NULL;
         if (FcPatternGetCharSet(Fonts->fonts[i], FC_CHARSET, 0, &CharSet) == FcResultMatch)
            Has = FcCharSetHasChar(CharSet, Char) ? 1 : 0;
         }
     FcFontSetDestroy(Fonts);
     }
  FcObjectSetDestroy(Objects);
  FcPatternDestroy(Pattern);
  return Has;
}

static const char *TextMissingMark(const cFont *Font)
{
  static std::string FontName;
  static const char *Mark = NULL;
  const char *Name = Font->FontName() ? Font->FontName() : "";
  if (!Mark || FontName != Name) {
     FontName = Name;
     if (FontHasChar(Font, CHARTEXTMISSING) > 0)
        Mark = "\uE01D";
     else if (FontHasChar(Font, CHARBALLOTBOXX) != 0)
        Mark = "☒";
     else
        Mark = "-";
     }
  return Mark;
}

// --- cDupesItem ------------------------------------------------------------

class cDupesItem : public cOsdItem {
private:
  std::string folder;      // for a folder
  std::string fileName;    // for a recording
  std::string path;        // folder and name of the recording, the last column of a list
  size_t common;           // the length of the folders at the start of path all items of the list share
  size_t nameStart;        // where the name of the recording starts in path
  bool edited;
  bool top;                // the recording a list is about
  bool busy;               // being recorded, cut, moved or copied
  eDupesDecision decision; // on this recording and the one the list is about
public:
  cDupesItem(const char *Text, const std::string &Folder, const std::string &FileName, const std::string &Path = "", bool Edited = false, bool Top = false, bool Busy = false);
  virtual void SetMenuItem(cSkinDisplayMenu *DisplayMenu, int Index, bool Current, bool Selectable) override;
  const std::string &Folder(void) const { return folder; }
  const std::string &FileName(void) const { return fileName; }
  const std::string &Path(void) const { return path; }
  bool Edited(void) const { return edited; }
  bool Top(void) const { return top; }
  bool Busy(void) const { return busy; }
  eDupesDecision Decision(void) const { return decision; }
  void SetPathParts(size_t Common, size_t NameStart) { common = Common; nameStart = NameStart; }
  void SetDecision(eDupesDecision Decision) { decision = Decision; }
  };

cDupesItem::cDupesItem(const char *Text, const std::string &Folder, const std::string &FileName, const std::string &Path, bool Edited, bool Top, bool Busy)
:cOsdItem(Text)
,folder(Folder)
,fileName(FileName)
,path(Path)
{
  common = 0;
  nameStart = 0;
  edited = Edited;
  top = Top;
  busy = Busy;
  decision = ddUndecided;
}

static std::string ShortenPath(const std::string &FullPath, size_t Common, size_t NameStart, const cFont *Font, int Width)
{
  if (Font->Width(FullPath.c_str()) <= Width)
     return FullPath;
  std::string Path = FullPath.substr(Common);
  if (Font->Width(Path.c_str()) <= Width)
     return Path;
  if (NameStart <= Common)
     return Path; // nothing left but the name
  size_t Name = NameStart - 1 - Common; // the '/' before the name
  size_t Head = Utf8SymChars(Path.c_str(), MINPATHHEAD);
  if (Name <= Head)
     return Path;
  std::string Prefix = Path.substr(0, Head) + "...";
  for (size_t p = Head; p < Name; ) {
      p += Utf8CharLen(Path.c_str() + p);
      std::string s = Prefix + Path.substr(p);
      if (Font->Width(s.c_str()) <= Width)
         return s;
      }
  return Prefix + Path.substr(Name);
}

void cDupesItem::SetMenuItem(cSkinDisplayMenu *DisplayMenu, int Index, bool Current, bool Selectable)
{
  const char *Tab = path.empty() ? NULL : strrchr(Text(), '\t');
  int Width = DisplayMenu->GetTextAreaWidth(); // 0 if the skin doesn't tell
  if (Tab && Width > 0) {
     int Columns = 1; // spacing
     for (size_t i = 0; i < sizeof(ListTabs) / sizeof(ListTabs[0]); i++)
         Columns += ListTabs[i];
     Width -= Columns * cSkinDisplay::AvgCharWidth();
     std::string s = std::string(Text(), Tab + 1 - Text()) + ShortenPath(path, common, nameStart, DisplayMenu->GetTextAreaFont(false), Width);
     DisplayMenu->SetItem(s.c_str(), Index, Current, Selectable);
     }
  else
     cOsdItem::SetMenuItem(DisplayMenu, Index, Current, Selectable);
}

// --- deleting and moving ---------------------------------------------------

static std::set<std::string> Gone; // recordings deleted or moved here, until the index catches up
static int GoneState = 0;           // changes with Gone
static cMutex GoneMutex;

static void SetGone(const std::string &FileName)
{
  cMutexLock MutexLock(&GoneMutex);
  Gone.insert(FileName);
  GoneState++;
}

static bool IsGone(const std::string &FileName)
{
  cMutexLock MutexLock(&GoneMutex);
  return Gone.count(FileName) > 0;
}

static std::set<std::string> GoneRecordings(int &State)
{
  cMutexLock MutexLock(&GoneMutex);
  State = GoneState;
  return Gone;
}

static bool GoneChanged(int State)
{
  cMutexLock MutexLock(&GoneMutex);
  return State != GoneState;
}

static bool InUse(const std::string &FileName, bool ReplayOk = true)
{
  LOCK_RECORDINGS_READ;
  const cRecording *Recording = Recordings->GetByName(FileName.c_str());
  return !Recording || (Recording->IsInUse() & (ReplayOk ? ~ruReplay : ~0)) != 0;
}

static bool DeleteRecording(const std::string &FileName)
{
  // a replay is only stopped when called from the main thread (see InUse()):
  if (cReplayControl::NowReplaying() && strcmp(cReplayControl::NowReplaying(), FileName.c_str()) == 0)
     cControl::Shutdown();
  {
    LOCK_RECORDINGS_WRITE;
    LOCK_DELETEDRECORDINGS_WRITE;
    cRecording *Recording = Recordings->GetByName(FileName.c_str());
    if (Recording) {
       if (!Recording->Delete())
          return false;
       cReplayControl::ClearLastReplayed(FileName.c_str());
       Recordings->Del(Recording, false);
       DeletedRecordings->Add(Recording);
       }
  }
  isyslog("dupes: deleted %s", FileName.c_str());
  SetGone(FileName);
  cVideoDiskUsage::ForceCheck();
  cRecordings::TouchUpdate();
  return true;
}

static bool TakeDescription(cRecording *Recording, const cRecording *Other)
{
  cRecordingInfo *Info = Recording->Info();
  const cRecordingInfo *OtherInfo = Other->Info();
  std::string Description = Info->Description() ? Info->Description() : "";
  std::string OtherDescription = OtherInfo->Description() ? OtherInfo->Description() : "";
  size_t OtherLength = DescriptionLength(OtherDescription);
  if (DescriptionLength(Description) > 0 || OtherLength == 0)
     return false;
  Info->SetDescription((OtherDescription.substr(0, OtherLength) + Description).c_str());
  if (isempty(Info->ShortText()))
     Info->SetShortText(OtherInfo->ShortText());
  return Recording->WriteInfo();
}

const char *DupesReplace(const std::string &FileName, const std::string &Duplicate, std::string &NewFileName, bool MainThread)
{
  NewFileName.clear();
  if (InUse(FileName, MainThread) || InUse(Duplicate, MainThread))
     return trNOOP("Recording is in use!");
  std::shared_ptr<cDupesIndex> Index = DupesIndexer.Index();
  int a = Index ? Index->Find(FileName.c_str()) : -1;
  int b = Index ? Index->Find(Duplicate.c_str()) : -1;
  // move the recording to the place and name of the duplicate first, so
  // that nothing is lost if that fails:
  int OldResume = -1, OldFrames = 0, NewResume = -1, NewFrames = 0;
  bool Pes = false;
  bool Described = false;
  {
    LOCK_RECORDINGS_WRITE;
    cRecording *Recording = Recordings->GetByName(FileName.c_str());
    const cRecording *Other = Recordings->GetByName(Duplicate.c_str());
    if (Recording && Other) {
       OldResume = Other->GetResume();
       OldFrames = Other->NumFrames();
       NewResume = Recording->GetResume();
       NewFrames = Recording->NumFrames();
       Pes = Recording->IsPesRecording();
       if (Recording->ChangeName(Other->Name())) {
          NewFileName = Recording->FileName();
          Described = TakeDescription(Recording, Other);
          }
       }
  }
  if (NewFileName.empty())
     return trNOOP("Error while changing folder/name!");
  isyslog("dupes: moved %s to %s", FileName.c_str(), NewFileName.c_str());
  if (Described)
     isyslog("dupes: description of %s taken from %s", NewFileName.c_str(), Duplicate.c_str());
  cRecordings::TouchUpdate();
  SetGone(FileName);
  // a duplicate that has been watched makes the recording watched, at the
  // same share of its length (cResumeFile::Save() locks the recordings):
  if (OldResume > 0 && NewResume <= 0) {
     int Index = OldFrames > 0 && NewFrames > 0 ? int(int64_t(OldResume) * NewFrames / OldFrames) : OldResume;
     if (NewFrames > 0)
        Index = std::min(Index, NewFrames - 1);
     Index = std::max(Index, 1);
     cResumeFile ResumeFile(NewFileName.c_str(), Pes);
     if (ResumeFile.Save(Index))
        isyslog("dupes: resume of %s set to %d of %d (was %d of %d)", NewFileName.c_str(), Index, NewFrames, OldResume, OldFrames);
     }
  if (!DeleteRecording(Duplicate))
     return trNOOP("Error while deleting recording!");
  if (a < 0 || b < 0) {
     esyslog("dupes: %s or %s not in the index, decision not saved", FileName.c_str(), Duplicate.c_str());
     return trNOOP("Decision not saved!");
     }
  cString Message;
  if (!DupesDecide(*Index, a, b, ddDuplicate, Message)) {
     esyslog("dupes: decision on %s and %s not saved: %s", FileName.c_str(), Duplicate.c_str(), *Message);
     return trNOOP("Decision not saved!");
     }
  return NULL;
}

// --- cMenuDupesFolder ------------------------------------------------------

cMenuDupesFolder::cMenuDupesFolder(const std::string &Folder)
:cOsdMenu(tr("Duplicates"), 10, 9)
,folder(Folder)
{
  indexState = -1;
  goneState = -1;
  SetMenuCategory(mcRecording);
  if (!folder.empty())
     SetTitle(cString::sprintf("%s - %s", tr("Duplicates"), FolderPath(folder).c_str()));
  Set();
}

void cMenuDupesFolder::Set(void)
{
  std::string Selected;
  int OldCurrent = Current();
  if (cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current())))
     Selected = Item->FileName().empty() ? Item->Folder() : Item->FileName();
  Clear();
  indexState = DupesIndexer.State();
  std::shared_ptr<cDupesIndex> Index = DupesIndexer.Index();
  if (!Index) {
     Add(new cOsdItem(tr("Index not ready yet"), osUnknown, false));
     return;
     }
  std::vector<std::pair<std::string, int> > SubFolders;
  std::vector<int> Recordings;
  Index->Folder(folder, SubFolders, Recordings);
  // recordings deleted or moved here don't count:
  std::map<std::string, int> GoneCount;
  std::set<std::string> GoneFileNames = GoneRecordings(goneState);
  std::string Prefix = folder.empty() ? "" : folder + FOLDERDELIMCHAR;
  for (std::set<std::string>::const_iterator g = GoneFileNames.begin(); g != GoneFileNames.end(); g++) {
      int i = Index->Find(g->c_str());
      if (i >= 0) {
         const std::string &Folder = Index->Entry(i).folder;
         if (Folder.size() > Prefix.size() && Folder.compare(0, Prefix.size(), Prefix) == 0) {
            std::string Rest = Folder.substr(Prefix.size());
            GoneCount[Rest.substr(0, Rest.find(FOLDERDELIMCHAR))]++;
            }
         }
      }
  for (size_t i = 0; i < SubFolders.size(); i++) {
      int Count = SubFolders[i].second - GoneCount[SubFolders[i].first];
      if (Count <= 0)
         continue;
      std::string Path = folder.empty() ? SubFolders[i].first : folder + FOLDERDELIMCHAR + SubFolders[i].first;
      Add(new cDupesItem(cString::sprintf("\t%d\t%s", Count, SubFolders[i].first.c_str()), Path, ""), Path == Selected);
      }
  for (size_t i = 0; i < Recordings.size(); i++) {
      const cDupesEntry &e = Index->Entry(Recordings[i]);
      if (IsGone(e.fileName))
         continue;
      int Count = Index->CandidateCount(Recordings[i]);
      cString Summary = "";
      if (Count < 0)
         Summary = "…";
      else if (Count > 0)
         Summary = cString::sprintf("%d× %s", Count, *FormatScore(Index->BestScore(Recordings[i])));
      Add(new cDupesItem(cString::sprintf("%s\t%s\t%s", *Summary, *FormatDate(e.start), e.name.c_str()), "", e.fileName), e.fileName == Selected);
      }
  KeepPosition(OldCurrent);
}

void cMenuDupesFolder::KeepPosition(int OldCurrent)
{
  if (Current() < 0 && OldCurrent >= 0 && Count() > 0)
     SetCurrent(Get(std::min(OldCurrent, Count() - 1)));
}

void cMenuDupesList::KeepPosition(int OldCurrent)
{
  if (Current() >= 0 || OldCurrent < 0)
     return;
  for (int i = std::min(OldCurrent, Count() - 1); i >= 0; i--) {
      if (SelectableItem(i)) {
         SetCurrent(Get(i));
         break;
         }
      }
}

cMenuDupesFolder *cMenuDupesFolder::OpenFolder(const std::string &Folder)
{
  cMenuDupesFolder *Menu = new cMenuDupesFolder(Folder);
  AddSubMenu(Menu);
  return Menu;
}

void cMenuDupesFolder::OpenList(const std::string &FileName)
{
  AddSubMenu(new cMenuDupesList(FileName));
}

eOSState cMenuDupesFolder::ProcessKey(eKeys Key)
{
  bool HadSubMenu = HasSubMenu();
  eOSState state = cOsdMenu::ProcessKey(Key);
  if (state == osUnknown && Key == kOk) {
     if (cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current()))) {
        if (!Item->FileName().empty())
           OpenList(Item->FileName());
        else
           OpenFolder(Item->Folder());
        return osContinue;
        }
     }
  if (!HasSubMenu() && (HadSubMenu || DupesIndexer.State() != indexState || GoneChanged(goneState))) {
     Set();
     if (!folder.empty() && Count() == 0)
        return osBack; // everything in here has been deleted or moved away
     Display();
     }
  return state;
}

// --- cMenuDupesList --------------------------------------------------------

// Returns the length in frames of the recording FileName, as its index file
// has it now. Live tells whether that may still change: the recording is in
// use (Busy), or its index file has changed less than LIVETIME ago. An NFS
// client may show an outdated size of a file for up to 60 seconds, and VDR
// keeps the length of a finished recording it has read once.
static int CurrentFrames(const std::string &FileName, bool Pes, bool Busy, bool &Live)
{
  struct stat st;
  Live = Busy || stat(cIndexFile::IndexFileName(FileName.c_str(), Pes), &st) == 0 && time(NULL) - st.st_mtime < LIVETIME;
  return cIndexFile::GetLength(FileName.c_str(), Pes);
}

class cDupesRow {
public:
  const cDupesEntry *entry;
  std::string fileName;    // as VDR has it now
  double score;            // -1 for the recording the list is about
  bool busy;
  bool live;               // its length may still change
  int frames;
  eDupesDecision decision;
  int minutes;
  int netMinutes;
  double ErrorsPerHour(void) const { return entry->errors >= 0 && minutes > 0 ? entry->errors * 60.0 / minutes : -1; }
  int Compare(const cDupesRow &Row) const;
       ///< Returns a value > 0 if this is the better version, < 0 if Row is,
       ///< and 0 if they can't be told apart.
  };

int cDupesRow::Compare(const cDupesRow &Row) const
{
  if (entry->hd >= 0 && Row.entry->hd >= 0 && entry->hd != Row.entry->hd)
     return entry->hd - Row.entry->hd;
  if (entry->hasDescription != Row.entry->hasDescription)
     return entry->hasDescription ? 1 : -1;
  double Errors = ErrorsPerHour();
  double RowErrors = Row.ErrorsPerHour();
  if (Errors >= 0 && RowErrors >= 0 && int(Errors) != int(RowErrors))
     return Errors < RowErrors ? 1 : -1;
  if (netMinutes >= 0 && Row.netMinutes >= 0 && netMinutes != Row.netMinutes)
     return netMinutes - Row.netMinutes;
  return entry->start > Row.entry->start ? 1 : entry->start < Row.entry->start ? -1 : 0;
}

cMenuDupesList::cMenuDupesList(const std::string &FileName, eDupesListOrigin Origin)
:cOsdMenu(tr("Duplicates"), ListTabs[0], ListTabs[1], ListTabs[2], ListTabs[3], ListTabs[4])
,fileName(FileName)
{
  edited = false;
  topBusy = false;
  origin = Origin;
  if (origin == dloRecordingInfo)
     ListOpenedAt = FileName;
  showDistinct = false;
  distinctLine = NULL;
  indexState = -1;
  helpCurrent = -2;
  handlerState = 0;
  SetMenuCategory(mcRecording);
  Set();
}

void cMenuDupesList::SetHelpKeys(void)
{
  if (helpCurrent == Current())
     return;
  helpCurrent = Current();
  cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current()));
  bool Replaceable = Item && !Item->Top() && Item->Edited() && edited && !Item->Busy() && !topBusy;
  const char *Decide = NULL;
  if (Item && !Item->Top()) {
     switch (Item->Decision()) {
       case ddUndecided: Decide = tr("Button$Duplicate"); break;
       case ddDuplicate: Decide = tr("Button$No duplicate"); break;
       case ddDistinct:  Decide = tr("Button$Undecided"); break;
       }
     }
  SetHelp(Item ? tr("Button$Play") : NULL, Decide, Item && !Item->Busy() ? tr("Button$Delete") : NULL, Replaceable ? tr("Button$Replace") : NULL);
}

void cMenuDupesList::Set(bool Refresh)
{
  std::string Selected;
  int OldCurrent = Current();
  if (cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current())))
     Selected = Item->FileName();
  Clear();
  distinctLine = NULL;
  helpCurrent = -2;
  std::map<std::string, tLive> OldLive;
  OldLive.swap(live);
  std::map<std::string, int> OldMarksMinutes;
  OldMarksMinutes.swap(marksMinutes);
  if (cRecordings::GetRecordingsRead(recordingsStateKey))
     recordingsStateKey.Remove();
  RecordingsHandler.StateChanged(handlerState);
  indexState = DupesIndexer.State();
  std::shared_ptr<cDupesIndex> Index = DupesIndexer.Index();
  if (!Index) {
     Add(new cOsdItem(tr("Index not ready yet"), osUnknown, false));
     SetHelpKeys();
     return;
     }
  int i = Index->Find(fileName.c_str());
  if (i < 0 && !oldFileName.empty())
     i = Index->Find(oldFileName.c_str()); // the index doesn't know the new place yet
  else if (i >= 0)
     oldFileName.clear();
  if (i < 0) {
     Add(new cOsdItem(tr("Recording not found"), osUnknown, false));
     SetHelpKeys();
     return;
     }
  SetTitle(cString::sprintf("%s: %s", tr("Duplicates"), Index->Entry(i).name.c_str()));
  std::vector<cDupesCandidate> Candidates;
  Index->Candidates(i, MAXCANDIDATES, Candidates);
  std::vector<cDupesRow> Rows;
  cDupesRow Row;
  Row.entry = &Index->Entry(i);
  Row.score = -1;
  Row.decision = ddUndecided;
  Rows.push_back(Row);
  int Hidden = 0;
  for (size_t c = 0; c < Candidates.size() && Candidates[c].score >= SCORETHRESHOLD; c++) {
      Row.entry = &Index->Entry(Candidates[c].index);
      if (IsGone(Row.entry->fileName))
         continue;
      Row.score = Candidates[c].score;
      Row.decision = DupesDecisions.Get(Rows[0].entry->key, Row.entry->key);
      if (Row.decision == ddDistinct && !showDistinct && !revealed.count(Row.entry->fileName)) {
         Hidden++;
         continue;
         }
      Rows.push_back(Row);
      }
  for (size_t r = 0; r < Rows.size(); r++)
      Rows[r].fileName = r ? Rows[r].entry->fileName : fileName;
  std::vector<bool> Writing(Rows.size(), false); // also by a different VDR
  {
    LOCK_RECORDINGS_READ;
    for (size_t r = 0; r < Rows.size(); r++) {
        const cRecording *Recording = Recordings->GetByName(Rows[r].fileName.c_str());
        Rows[r].busy = !Recording || (Recording->IsInUse() & ~ruReplay) != 0;
        Writing[r] = Recording && Recording->IsStillRecording();
        }
  }
  size_t Best = 0;
  int Versions = 0; // the rows that may be the best version
  for (size_t r = 0; r < Rows.size(); r++) {
      cDupesRow &Row = Rows[r];
      Row.frames = CurrentFrames(Row.fileName, Row.entry->pes, Row.busy || Writing[r], Row.live);
      if (Row.live) {
         tLive &l = live[Row.fileName];
         l.pes = Row.entry->pes;
         l.busy = Row.busy || Writing[r];
         l.frames = Row.frames;
         }
      else if (OldLive.count(Row.fileName))
         dsyslog("dupes: final length of %s: %d frames", Row.fileName.c_str(), Row.frames);
      Row.minutes = Row.frames >= 0 ? Row.entry->Minutes(Row.frames) : Row.entry->Minutes();
      if (Row.entry->edited)
         Row.netMinutes = Row.minutes;
      else {
         std::map<std::string, int>::const_iterator n = OldMarksMinutes.find(Row.fileName);
         Row.netMinutes = Refresh && n != OldMarksMinutes.end() ? n->second : Row.entry->NetMinutes();
         marksMinutes[Row.fileName] = Row.netMinutes;
         }
      if (Rows[r].decision == ddDistinct)
         continue;
      Versions++;
      if (r && Rows[r].Compare(Rows[Best]) > 0)
         Best = r;
      }
  edited = Rows[0].entry->edited;
  topBusy = Rows[0].busy;
  // Folders are compared as a whole and in VDR's form, with FOLDERDELIMCHAR
  // between them: a folder's own name may contain a '/'.
  std::string Common; // the folders all recordings are in, with a trailing FOLDERDELIMCHAR
  for (size_t r = 0; r < Rows.size(); r++) {
      const cDupesEntry &e = *Rows[r].entry;
      std::string Folder = e.folder.empty() ? "" : e.folder + FOLDERDELIMCHAR;
      if (r == 0)
         Common = Folder;
      while (!Common.empty() && Folder.compare(0, Common.size(), Common) != 0) {
            size_t p = Common.rfind(FOLDERDELIMCHAR, Common.size() - 2);
            Common.erase(p == std::string::npos ? 0 : p + 1);
            }
      }
  const char *TextMissing = TextMissingMark(DisplayMenu()->GetTextAreaFont(false));
  for (size_t r = 0; r < Rows.size(); r++) {
      const cDupesRow &Row = Rows[r];
      const cDupesEntry &e = *Row.entry;
      cString Score = Row.score < 0 ? cString("»") : FormatScore(Row.score);
      if (Row.decision != ddUndecided)
         Score = Row.decision == ddDuplicate ? tr("Decision$yes") : tr("Decision$no");
      cString Length = Row.minutes < 0 ? cString("?") : cString::sprintf("%d'", Row.minutes);
      cString Net = e.edited || Row.netMinutes < 0 ? cString("") : cString::sprintf("(%d')", Row.netMinutes);
      double Errors = Row.ErrorsPerHour();
      cString Quality = Row.busy ? cString(tr("in use")) : cString::sprintf("%s %s", e.hd < 0 ? "?" : e.hd ? "HD" : "SD", Errors < 0 ? "?" : *cString::sprintf("%d/h", int(Errors + 0.5)));
      if (!e.hasDescription)
         Quality = cString::sprintf("%s %s", *Quality, TextMissing);
      std::string Path = e.folder.empty() ? e.name : FolderPath(e.folder) + "/" + e.name;
      cString Text = cString::sprintf("%s%s\t%s\t%s\t%s\t%s\t%s", r == Best && Versions > 1 ? "*" : "", *Score, *Length, *Net, *Quality, *FormatDate(e.start), Path.c_str());
      std::string FileName = r ? e.fileName : fileName;
      cDupesItem *Item = new cDupesItem(Text, "", FileName, Path, e.edited, r == 0, Row.busy);
      Item->SetPathParts(Common.size(), Path.size() - e.name.size());
      Item->SetDecision(Row.decision);
      Add(Item, FileName == Selected);
      if (r == 0)
         Add(new cOsdItem("", osUnknown, false)); // sets the recording apart from its candidates
      }
  if (!Refresh)
     dsyslog("dupes: list of %s with %d candidates, %d hidden", fileName.c_str(), int(Rows.size()) - 1, Hidden);
  liveCheck.Set(LIVEINTERVAL);
  if (Hidden) {
     if (Rows.size() > 1)
        Add(new cOsdItem("", osUnknown, false));
     Add(distinctLine = new cOsdItem(cString::sprintf(tr("%d hidden as no duplicates"), Hidden)));
     }
  else if (Rows.size() == 1)
     Add(new cOsdItem(tr("No duplicates found"), osUnknown, false));
  KeepPosition(OldCurrent);
  SetHelpKeys();
}

eOSState cMenuDupesList::Delete(void)
{
  cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current()));
  if (!Item)
     return osContinue;
  if (InUse(Item->FileName())) {
     Skins.Message(mtError, tr("Recording is in use!"));
     return osContinue;
     }
  if (!Interface->Confirm(tr("Delete recording?")))
     return osContinue;
  if (!DeleteRecording(Item->FileName())) {
     Skins.Message(mtError, tr("Error while deleting recording!"));
     return osContinue;
     }
  if (Item->Top())
     return Leave();
  Set();
  Display();
  return osContinue;
}

eOSState cMenuDupesList::Replace(void)
{
  cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current()));
  if (!Item || Item->Top() || !Item->Edited() || !edited)
     return osContinue;
  if (InUse(fileName) || InUse(Item->FileName())) {
     Skins.Message(mtError, tr("Recording is in use!"));
     return osContinue;
     }
  if (!Interface->Confirm(cString::sprintf(tr("Replace \"%s\"?"), Item->Path().c_str())))
     return osContinue;
  std::string NewFileName;
  if (const char *Error = DupesReplace(fileName, Item->FileName(), NewFileName, true)) {
     Skins.Message(mtError, tr(Error));
     if (NewFileName.empty())
        return osContinue;
     }
  oldFileName = fileName;
  fileName = NewFileName;
  if (!LastList.empty())
     LastList = fileName;
  Set();
  Display();
  return osContinue;
}

// Returns the recording VDR's recordings menu shall open at, so that it shows
// the folder Opened was in: Current if it is in that folder, otherwise the
// recording of the folder itself that follows Opened in the menu (or precedes
// it). Returns Current if there is none: VDR opens a subfolder the menu is
// positioned at.
static std::string ReturnTo(const std::string &Opened, const std::string &Current)
{
  if (!Setup.RecordingDirs || Opened.empty())
     return Current;
  cRecording Old(Opened.c_str());
  if (!Old.Name())
     return Current;
  std::string Folder(*Old.Folder());
  std::string Prefix = Folder.empty() ? "" : Folder + FOLDERDELIMCHAR;
  char *Dir = ExchangeChars(strdup(Folder.c_str()), true);
  GetRecordingsSortMode(Folder.empty() ? cVideoDirectory::Name() : *cString::sprintf("%s/%s/", cVideoDirectory::Name(), Dir));
  free(Dir);
  LOCK_RECORDINGS_READ;
  const cRecording *Recording = Recordings->GetByName(Current.c_str());
  if (Recording && Folder == *Recording->Folder())
     return Current;
  std::vector<const cRecording *> InFolder(1, &Old);
  for (const cRecording *r = Recordings->First(); r; r = Recordings->Next(r)) {
      if (strncmp(r->Name(), Prefix.c_str(), Prefix.size()) == 0 && strcmp(r->FileName(), Old.FileName()) != 0)
         InFolder.push_back(r);
      }
  std::sort(InFolder.begin(), InFolder.end(), [](const cRecording *a, const cRecording *b) { return a->Compare(*b) < 0; });
  // the items as cMenuRecordings::Set() arranges them, a subfolder at its first recording:
  std::vector<std::pair<const cRecording *, bool> > Items; // true for a subfolder
  std::set<std::string> SubFolders;
  bool Descending = Setup.RecSortingDirection == rsdDescending && RecordingsSortMode == rsmTime;
  size_t Last = std::string::npos;
  for (size_t i = 0; i < InFolder.size(); i++) {
      const char *Name = InFolder[i]->Name() + Prefix.size();
      const char *Delim = strchr(Name, FOLDERDELIMCHAR);
      if (Delim && !SubFolders.insert(std::string(Name, Delim)).second)
         continue;
      if (Descending && !Delim && Last != std::string::npos && !Items[Last].second)
         Items.insert(Items.begin() + Last, std::make_pair(InFolder[i], false));
      else {
         Items.push_back(std::make_pair(InFolder[i], Delim != NULL));
         Last = Items.size() - 1;
         }
      }
  size_t At = 0;
  while (At < Items.size() && Items[At].first != &Old)
        At++;
  for (size_t i = At + 1; i < Items.size(); i++) {
      if (!Items[i].second)
         return Items[i].first->FileName();
      }
  for (size_t i = At; i-- > 0; ) {
      if (!Items[i].second)
         return Items[i].first->FileName();
      }
  return Current;
}

eOSState cMenuDupesList::Leave(void)
{
  LastList.clear();
  if (origin != dloReplay)
     return osBack;
  cMenuRecordings::SetRecording(ReturnTo(ListOpenedAt, fileName).c_str());
  return osRecordings;
}

eOSState cMenuDupesList::Decide(void)
{
  cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current()));
  std::shared_ptr<cDupesIndex> Index = DupesIndexer.Index();
  if (!Item || Item->Top() || !Index)
     return osContinue;
  int a = Index->Find(fileName.c_str());
  if (a < 0 && !oldFileName.empty())
     a = Index->Find(oldFileName.c_str());
  int b = Index->Find(Item->FileName().c_str());
  if (a < 0 || b < 0)
     return osContinue;
  eDupesDecision Decision = ddUndecided;
  switch (DupesDecisions.Get(Index->Entry(a).key, Index->Entry(b).key)) {
    case ddUndecided: Decision = ddDuplicate; break;
    case ddDuplicate: Decision = ddDistinct; break;
    case ddDistinct:  Decision = ddUndecided; break;
    }
  cString Message;
  if (!DupesDecide(*Index, a, b, Decision, Message)) {
     Skins.Message(mtError, Message);
     return osContinue;
     }
  if (Decision == ddDistinct)
     revealed.insert(Item->FileName()); // until the list is closed
  Set();
  Display();
  return osContinue;
}

bool cMenuDupesList::LengthsChanged(void)
{
  for (std::map<std::string, tLive>::const_iterator it = live.begin(); it != live.end(); ++it) {
      bool Live;
      if (CurrentFrames(it->first, it->second.pes, it->second.busy, Live) != it->second.frames || !Live)
         return true;
      }
  return false;
}

eOSState cMenuDupesList::ProcessKey(eKeys Key)
{
  eOSState state = cOsdMenu::ProcessKey(Key);
  if (state == osUserRecRenamed || state == osUserRecMoved) {
     if (cMenuDupesInfo *Info = dynamic_cast<cMenuDupesInfo *>(SubMenu())) {
        if (Info->OldFileName() == fileName) {
           oldFileName = fileName;
           fileName = Info->FileName();
           if (!LastList.empty())
              LastList = fileName;
           }
        }
     CloseSubMenu(false);
     Set();
     Display();
     return osContinue;
     }
  if (state == osUnknown) {
     cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current()));
     switch (Key) {
       case kOk:  if (Item)
                     return AddSubMenu(new cMenuDupesInfo(Item->FileName()));
                  if (distinctLine && Get(Current()) == distinctLine) {
                     showDistinct = true;
                     Set();
                     Display();
                     return osContinue;
                     }
                  break;
       case kRed: if (Item) {
                     dsyslog("dupes: playing %s", Item->FileName().c_str());
                     cReplayControl::SetRecording(Item->FileName().c_str());
                     LastList = fileName;
                     LastListFromRecordings = origin != dloDupes;
                     Played = Item->FileName();
                     return osReplay;
                     }
                  break;
       case kGreen:  return Decide();
       case kYellow: return Delete();
       case kBlue:   return Replace();
       default: break;
       }
     }
  else if (state == osBack)
     return Leave();
  if (!HasSubMenu()) {
     bool Changed = DupesIndexer.State() != indexState || RecordingsHandler.StateChanged(handlerState);
     if (cRecordings::GetRecordingsRead(recordingsStateKey)) {
        recordingsStateKey.Remove();
        Changed = true;
        }
     if (Changed) {
        Set();
        Display();
        }
     else if (!live.empty() && liveCheck.TimedOut()) {
        liveCheck.Set(LIVEINTERVAL);
        if (LengthsChanged()) {
           Set(true);
           Display();
           }
        }
     else
        SetHelpKeys();
     }
  return state;
}

// --- cMenuDupesInfo --------------------------------------------------------

cMenuDupesInfo::cMenuDupesInfo(const std::string &FileName)
:cOsdMenu(tr("Recording info"))
,fileName(FileName)
{
  SetMenuCategory(mcRecordingInfo);
  editing = NULL;
  SetHelp(tr("Button$New index"), NULL, NULL, tr("Button$Edit"));
}

eOSState cMenuDupesInfo::NewIndex(void)
{
  if (!Interface->Confirm(tr("Regenerate the index file?")))
     return osContinue;
  cString Message;
  bool Queued = DupesRequestIndex(fileName, Message);
  Skins.Message(Queued ? mtInfo : mtError, Message);
  return osContinue;
}

eOSState cMenuDupesInfo::Edit(void)
{
  LOCK_RECORDINGS_READ;
  editing = Recordings->GetByName(fileName.c_str());
  if (!editing)
     return osContinue;
  return AddSubMenu(new cMenuRecordingEdit(editing));
}

void cMenuDupesInfo::Edited(void)
{
  // cRecording::ChangeName() keeps the object, so it is found by its address:
  LOCK_RECORDINGS_READ;
  for (const cRecording *Recording = Recordings->First(); Recording; Recording = Recordings->Next(Recording)) {
      if (Recording == editing) {
         oldFileName = fileName;
         fileName = Recording->FileName();
         break;
         }
      }
  editing = NULL;
}

void cMenuDupesInfo::Display(void)
{
  if (HasSubMenu()) {
     SubMenu()->Display();
     return;
     }
  cOsdMenu::Display();
  LOCK_RECORDINGS_READ;
  if (const cRecording *Recording = Recordings->GetByName(fileName.c_str())) {
     DisplayMenu()->SetRecording(Recording);
     if (Recording->Info()->Description())
        cStatus::MsgOsdTextItem(Recording->Info()->Description());
     }
}

eOSState cMenuDupesInfo::ProcessKey(eKeys Key)
{
  if (HasSubMenu()) {
     eOSState state = cOsdMenu::ProcessKey(Key);
     if (state == osUserRecRenamed || state == osUserRecMoved)
        Edited();
     return state;
     }
  switch (int(Key)) {
    case kUp|k_Repeat:
    case kUp:
    case kDown|k_Repeat:
    case kDown:
    case kLeft|k_Repeat:
    case kLeft:
    case kRight|k_Repeat:
    case kRight:
                  DisplayMenu()->Scroll(NORMALKEY(Key) == kUp || NORMALKEY(Key) == kLeft, NORMALKEY(Key) == kLeft || NORMALKEY(Key) == kRight);
                  cStatus::MsgOsdTextItem(NULL, NORMALKEY(Key) == kUp || NORMALKEY(Key) == kLeft);
                  return osContinue;
    case kInfo:
    case kOk:     return osBack;
    case kRed:    return NewIndex();
    case kBlue:   return Edit();
    default: break;
    }
  return cOsdMenu::ProcessKey(Key);
}

// --- DupesMainMenu ---------------------------------------------------------

cOsdMenu *DupesMainMenu(void)
{
  bool Return = Returning;
  Returning = false;
  if (LastListFromRecordings && !LastList.empty()) {
     if (Return)
        return new cMenuDupesList(LastList, dloReplay);
     LastList.clear(); // opened from the main menu, so the plugin's folders
     }
  cMenuDupesFolder *Menu = new cMenuDupesFolder("");
  if (LastList.empty())
     return Menu;
  std::string Folder;
  if (std::shared_ptr<cDupesIndex> Index = DupesIndexer.Index()) {
     int i = Index->Find(LastList.c_str());
     if (i >= 0)
        Folder = Index->Entry(i).folder;
     else
        LastList.clear();
     }
  if (LastList.empty())
     return Menu;
  cMenuDupesFolder *m = Menu;
  for (size_t p = 0; !Folder.empty(); p++) {
      p = Folder.find(FOLDERDELIMCHAR, p);
      m = m->OpenFolder(Folder.substr(0, p));
      if (p == std::string::npos)
         break;
      }
  m->OpenList(LastList);
  return Menu;
}
