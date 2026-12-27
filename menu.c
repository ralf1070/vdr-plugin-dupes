/*
 * menu.c: The menus of the plugin
 *
 * See the README file for copyright information and how to reach the author.
 */

#include "menu.h"
#include "index.h"
#include <vdr/menu.h>
#include <vdr/recording.h>
#include <vdr/interface.h>
#include <vdr/status.h>
#include <vdr/videodir.h>
#include <map>
#include <set>
#include <time.h>

#define MAXCANDIDATES  50 // most candidates shown in a list

static std::string LastList;   // the list a recording was played from
static std::string Played;     // the recording played from it
static bool ReturnPending = false;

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

// --- cDupesItem ------------------------------------------------------------

class cDupesItem : public cOsdItem {
private:
  std::string folder;      // for a folder
  std::string fileName;    // for a recording
  std::string path;        // folder and name of the recording, for messages
  bool edited;
  bool top;                // the recording a list is about
  bool busy;               // being recorded, cut, moved or copied
public:
  cDupesItem(const char *Text, const std::string &Folder, const std::string &FileName, const std::string &Path = "", bool Edited = false, bool Top = false, bool Busy = false);
  const std::string &Folder(void) const { return folder; }
  const std::string &FileName(void) const { return fileName; }
  const std::string &Path(void) const { return path; }
  bool Edited(void) const { return edited; }
  bool Top(void) const { return top; }
  bool Busy(void) const { return busy; }
  };

cDupesItem::cDupesItem(const char *Text, const std::string &Folder, const std::string &FileName, const std::string &Path, bool Edited, bool Top, bool Busy)
:cOsdItem(Text)
,folder(Folder)
,fileName(FileName)
,path(Path)
{
  edited = Edited;
  top = Top;
  busy = Busy;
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

const char *DupesReplace(const std::string &FileName, const std::string &Duplicate, std::string &NewFileName, bool MainThread)
{
  NewFileName.clear();
  if (InUse(FileName, MainThread) || InUse(Duplicate, MainThread))
     return trNOOP("Recording is in use!");
  // move the recording to the place and name of the duplicate first, so
  // that nothing is lost if that fails:
  int OldResume = -1, OldFrames = 0, NewResume = -1, NewFrames = 0;
  bool Pes = false;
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
       if (Recording->ChangeName(Other->Name()))
          NewFileName = Recording->FileName();
       }
  }
  if (NewFileName.empty())
     return trNOOP("Error while changing folder/name!");
  isyslog("dupes: moved %s to %s", FileName.c_str(), NewFileName.c_str());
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

class cDupesRow {
public:
  const cDupesEntry *entry;
  double score;            // -1 for the recording the list is about
  bool busy;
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
  double Errors = ErrorsPerHour();
  double RowErrors = Row.ErrorsPerHour();
  if (Errors >= 0 && RowErrors >= 0 && int(Errors) != int(RowErrors))
     return Errors < RowErrors ? 1 : -1;
  if (netMinutes >= 0 && Row.netMinutes >= 0 && netMinutes != Row.netMinutes)
     return netMinutes - Row.netMinutes;
  return entry->start > Row.entry->start ? 1 : entry->start < Row.entry->start ? -1 : 0;
}

cMenuDupesList::cMenuDupesList(const std::string &FileName)
:cOsdMenu(tr("Duplicates"), 6, 5, 6, 9, 9)
,fileName(FileName)
{
  edited = false;
  topBusy = false;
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
  SetHelp(Item ? tr("Button$Play") : NULL, NULL, Item && !Item->Busy() ? tr("Button$Delete") : NULL, Replaceable ? tr("Button$Replace") : NULL);
}

void cMenuDupesList::Set(void)
{
  std::string Selected;
  int OldCurrent = Current();
  if (cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current())))
     Selected = Item->FileName();
  Clear();
  helpCurrent = -2;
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
  Rows.push_back(Row);
  for (size_t c = 0; c < Candidates.size() && Candidates[c].score >= SCORETHRESHOLD; c++) {
      Row.entry = &Index->Entry(Candidates[c].index);
      if (IsGone(Row.entry->fileName))
         continue;
      Row.score = Candidates[c].score;
      Rows.push_back(Row);
      }
  {
    LOCK_RECORDINGS_READ;
    for (size_t r = 0; r < Rows.size(); r++) {
        const cRecording *Recording = Recordings->GetByName(r ? Rows[r].entry->fileName.c_str() : fileName.c_str());
        Rows[r].busy = !Recording || (Recording->IsInUse() & ~ruReplay) != 0;
        }
  }
  size_t Best = 0;
  for (size_t r = 0; r < Rows.size(); r++) {
      Rows[r].minutes = Rows[r].entry->Minutes();
      Rows[r].netMinutes = Rows[r].entry->NetMinutes();
      if (r && Rows[r].Compare(Rows[Best]) > 0)
         Best = r;
      }
  edited = Rows[0].entry->edited;
  topBusy = Rows[0].busy;
  for (size_t r = 0; r < Rows.size(); r++) {
      const cDupesRow &Row = Rows[r];
      const cDupesEntry &e = *Row.entry;
      cString Score = Row.score < 0 ? cString("»") : FormatScore(Row.score);
      cString Length = Row.minutes < 0 ? cString("?") : cString::sprintf("%d'", Row.minutes);
      cString Net = e.edited || Row.netMinutes < 0 ? cString("") : cString::sprintf("(%d')", Row.netMinutes);
      double Errors = Row.ErrorsPerHour();
      cString Quality = Row.busy ? cString(tr("in use")) : cString::sprintf("%s %s", e.hd < 0 ? "?" : e.hd ? "HD" : "SD", Errors < 0 ? "?" : *cString::sprintf("%d/h", int(Errors + 0.5)));
      std::string Path = e.folder.empty() ? e.name : FolderPath(e.folder) + "/" + e.name;
      cString Text = cString::sprintf("%s%s\t%s\t%s\t%s\t%s\t%s", r == Best && Rows.size() > 1 ? "*" : "", *Score, *Length, *Net, *Quality, *FormatDate(e.start), Path.c_str());
      std::string FileName = r ? e.fileName : fileName;
      Add(new cDupesItem(Text, "", FileName, Path, e.edited, r == 0, Row.busy), FileName == Selected);
      if (r == 0)
         Add(new cOsdItem("", osUnknown, false)); // sets the recording apart from its candidates
      }
  dsyslog("dupes: list of %s with %d candidates", fileName.c_str(), int(Rows.size()) - 1);
  if (Rows.size() == 1)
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
  if (Item->Top()) {
     LastList.clear();
     return osBack;
     }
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

eOSState cMenuDupesList::ProcessKey(eKeys Key)
{
  eOSState state = cOsdMenu::ProcessKey(Key);
  if (state == osUnknown) {
     cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current()));
     switch (Key) {
       case kOk:  if (Item)
                     return AddSubMenu(new cMenuDupesInfo(Item->FileName()));
                  break;
       case kRed: if (Item) {
                     dsyslog("dupes: playing %s", Item->FileName().c_str());
                     cReplayControl::SetRecording(Item->FileName().c_str());
                     LastList = fileName;
                     Played = Item->FileName();
                     return osReplay;
                     }
                  break;
       case kYellow: return Delete();
       case kBlue:   return Replace();
       default: break;
       }
     }
  else if (state == osBack)
     LastList.clear();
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
}

void cMenuDupesInfo::Display(void)
{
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
    default: break;
    }
  return cOsdMenu::ProcessKey(Key);
}

// --- DupesMainMenu ---------------------------------------------------------

cOsdMenu *DupesMainMenu(void)
{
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
