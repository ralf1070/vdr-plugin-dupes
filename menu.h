/*
 * menu.h: The menus of the plugin
 *
 * See the README file for copyright information and how to reach the author.
 */

#ifndef __DUPES_MENU_H
#define __DUPES_MENU_H

#include <vdr/osdbase.h>
#include <vdr/thread.h>
#include <vdr/tools.h>
#include <map>
#include <set>
#include <string>

class cMenuDupesFolder : public cOsdMenu {
private:
  std::string folder;
  int indexState;
  int goneState;
  void Set(void);
  void KeepPosition(int OldCurrent);
       ///< If the item that was current before Set() is gone, makes the one at
       ///< its position current.
public:
  cMenuDupesFolder(const std::string &Folder);
  cMenuDupesFolder *OpenFolder(const std::string &Folder);
       ///< Opens the given Folder as a sub-menu and returns it.
  void OpenList(const std::string &FileName);
       ///< Opens the list of duplicates of the recording with the given FileName
       ///< as a sub-menu.
  virtual eOSState ProcessKey(eKeys Key) override;
  };

enum eDupesListOrigin {
  dloDupes,                // opened in the plugin's own folders
  dloRecordingInfo,        // opened from VDR's "Recording info" menu
  dloReplay,               // reopened after a replay of a list opened from VDR's recording info
  };

class cMenuDupesList : public cOsdMenu {
private:
  std::string fileName;
  std::string oldFileName; // where the recording was before it was renamed or replaced another one
  bool edited;             // the recording at the top is an edited version
  bool topBusy;            // ... and is being recorded, cut, moved or copied
  eDupesListOrigin origin;
  bool showDistinct;       // show the candidates decided to be no duplicates
  cOsdItem *distinctLine;  // the line telling how many of them are hidden
  std::set<std::string> revealed; // candidates decided to be no duplicates in this list, which stay visible
  int indexState;
  int handlerState;
  cStateKey recordingsStateKey;
  int helpCurrent;         // the item the help keys were set for
  struct tLive {
    bool pes;
    bool busy;             // in use or still being written
    int frames;            // the length shown
    };
  std::map<std::string, tLive> live; // the recordings in the list whose length may still change
  cTimeMs liveCheck;
  std::map<std::string, int> marksMinutes; // the net lengths from the editing marks, by file name
  void Set(bool Refresh = false);
       ///< Refresh is true when only the lengths have changed.
  bool LengthsChanged(void);
  void KeepPosition(int OldCurrent);
  void SetHelpKeys(void);
  eOSState Leave(void);
       ///< Returns what closes the list and leads back to where it was opened from.
  eOSState Decide(void);
  eOSState Delete(void);
  eOSState Replace(void);
public:
  cMenuDupesList(const std::string &FileName, eDupesListOrigin Origin = dloDupes);
       ///< When a replay started from the list ends, the list opens again. Leaving
       ///< it then returns to where it was opened from: the plugin's folders, or
       ///< VDR's recordings menu at the recording (or, if it has been moved to a
       ///< different folder, at the one following it in the folder it was in).
  virtual eOSState ProcessKey(eKeys Key) override;
  };

class cMenuDupesInfo : public cOsdMenu {
private:
  std::string fileName;
  std::string oldFileName;
  const cRecording *editing; // the recording in VDR's menu "Edit recording"
  eOSState Edit(void);
  void Edited(void);
  eOSState NewIndex(void);
public:
  cMenuDupesInfo(const std::string &FileName);
  const std::string &FileName(void) const { return fileName; }
  const std::string &OldFileName(void) const { return oldFileName; }
       ///< The file name the recording had before it was renamed or moved
       ///< in the menu "Edit recording", or an empty string.
  virtual void Display(void) override;
  virtual eOSState ProcessKey(eKeys Key) override;
       ///< Returns osUserRecRenamed or osUserRecMoved when the recording has
       ///< been renamed or moved; FileName() is then its new file name.
  };

cOsdMenu *DupesMainMenu(void);
     ///< Returns the menu to open from the main menu: the top level folder, or
     ///< the list that was open when a recording was played from it.
void DupesStartStatus(void);
void DupesStopStatus(void);
     ///< Start and stop watching the replay of recordings played from a list.
const char *DupesReplace(const std::string &FileName, const std::string &Duplicate, std::string &NewFileName, bool MainThread);
     ///< Replaces the recording Duplicate by the one with the given FileName: moves
     ///< that to the folder and name of Duplicate and deletes Duplicate. Neither
     ///< may be in use; only when called from the main thread (MainThread), a
     ///< replay of Duplicate is stopped instead. Stores the new file name in
     ///< NewFileName (empty if the move failed). Returns NULL on success,
     ///< otherwise an error message (to be translated with tr()).
bool DupesReturnPending(void);
     ///< Returns true once after a recording played from a list has ended and
     ///< nothing else is being replayed, so that the list shall be opened again.

#endif //__DUPES_MENU_H
