/*
 * menu.c: The menus of the plugin
 *
 * See the README file for copyright information and how to reach the author.
 */

#include "menu.h"
#include "index.h"
#include <vdr/menu.h>
#include <vdr/recording.h>
#include <vdr/status.h>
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
public:
  cDupesItem(const char *Text, const std::string &Folder, const std::string &FileName);
  const std::string &Folder(void) const { return folder; }
  const std::string &FileName(void) const { return fileName; }
  };

cDupesItem::cDupesItem(const char *Text, const std::string &Folder, const std::string &FileName)
:cOsdItem(Text)
,folder(Folder)
,fileName(FileName)
{
}

// --- cMenuDupesFolder ------------------------------------------------------

cMenuDupesFolder::cMenuDupesFolder(const std::string &Folder)
:cOsdMenu(tr("Duplicates"), 10, 9)
,folder(Folder)
{
  indexState = -1;
  SetMenuCategory(mcRecording);
  if (!folder.empty())
     SetTitle(cString::sprintf("%s - %s", tr("Duplicates"), FolderPath(folder).c_str()));
  Set();
}

void cMenuDupesFolder::Set(void)
{
  std::string Selected;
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
  for (size_t i = 0; i < SubFolders.size(); i++) {
      std::string Path = folder.empty() ? SubFolders[i].first : folder + FOLDERDELIMCHAR + SubFolders[i].first;
      Add(new cDupesItem(cString::sprintf("\t%d\t%s", SubFolders[i].second, SubFolders[i].first.c_str()), Path, ""), Path == Selected);
      }
  for (size_t i = 0; i < Recordings.size(); i++) {
      const cDupesEntry &e = Index->Entry(Recordings[i]);
      int Count = Index->CandidateCount(Recordings[i]);
      cString Summary = "";
      if (Count < 0)
         Summary = "…";
      else if (Count > 0)
         Summary = cString::sprintf("%d× %s", Count, *FormatScore(Index->BestScore(Recordings[i])));
      Add(new cDupesItem(cString::sprintf("%s\t%s\t%s", *Summary, *FormatDate(e.start), e.name.c_str()), "", e.fileName), e.fileName == Selected);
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
  if (!HasSubMenu() && DupesIndexer.State() != indexState) {
     Set();
     Display();
     }
  return state;
}

// --- cMenuDupesList --------------------------------------------------------

class cDupesRow {
public:
  const cDupesEntry *entry;
  double score;            // -1 for the recording the list is about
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
  indexState = -1;
  SetMenuCategory(mcRecording);
  SetHelp(tr("Button$Play"));
  Set();
}

void cMenuDupesList::Set(void)
{
  std::string Selected;
  if (cDupesItem *Item = dynamic_cast<cDupesItem *>(Get(Current())))
     Selected = Item->FileName();
  Clear();
  indexState = DupesIndexer.State();
  std::shared_ptr<cDupesIndex> Index = DupesIndexer.Index();
  if (!Index) {
     Add(new cOsdItem(tr("Index not ready yet"), osUnknown, false));
     return;
     }
  int i = Index->Find(fileName.c_str());
  if (i < 0) {
     Add(new cOsdItem(tr("Recording not found"), osUnknown, false));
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
      Row.score = Candidates[c].score;
      Rows.push_back(Row);
      }
  size_t Best = 0;
  for (size_t r = 0; r < Rows.size(); r++) {
      Rows[r].minutes = Rows[r].entry->Minutes();
      Rows[r].netMinutes = Rows[r].entry->NetMinutes();
      if (r && Rows[r].Compare(Rows[Best]) > 0)
         Best = r;
      }
  for (size_t r = 0; r < Rows.size(); r++) {
      const cDupesRow &Row = Rows[r];
      const cDupesEntry &e = *Row.entry;
      cString Score = Row.score < 0 ? cString("»") : FormatScore(Row.score);
      cString Length = Row.minutes < 0 ? cString("?") : cString::sprintf("%d'", Row.minutes);
      cString Net = e.edited || Row.netMinutes < 0 ? cString("") : cString::sprintf("(%d')", Row.netMinutes);
      double Errors = Row.ErrorsPerHour();
      cString Quality = cString::sprintf("%s %s", e.hd < 0 ? "?" : e.hd ? "HD" : "SD", Errors < 0 ? "?" : *cString::sprintf("%d/h", int(Errors + 0.5)));
      std::string Path = e.folder.empty() ? e.name : FolderPath(e.folder) + "/" + e.name;
      cString Text = cString::sprintf("%s%s\t%s\t%s\t%s\t%s\t%s", r == Best && Rows.size() > 1 ? "*" : "", *Score, *Length, *Net, *Quality, *FormatDate(e.start), Path.c_str());
      Add(new cDupesItem(Text, "", e.fileName), e.fileName == Selected);
      if (r == 0)
         Add(new cOsdItem("", osUnknown, false)); // sets the recording apart from its candidates
      }
  dsyslog("dupes: list of %s with %d candidates", fileName.c_str(), int(Rows.size()) - 1);
  if (Rows.size() == 1)
     Add(new cOsdItem(tr("No duplicates found"), osUnknown, false));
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
       default: break;
       }
     }
  else if (state == osBack)
     LastList.clear();
  if (!HasSubMenu() && DupesIndexer.State() != indexState) {
     Set();
     Display();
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
