/*
 * menu.h: The menus of the plugin
 *
 * See the README file for copyright information and how to reach the author.
 */

#ifndef __DUPES_MENU_H
#define __DUPES_MENU_H

#include <vdr/osdbase.h>
#include <string>

class cMenuDupesFolder : public cOsdMenu {
private:
  std::string folder;
  int indexState;
  void Set(void);
public:
  cMenuDupesFolder(const std::string &Folder);
  cMenuDupesFolder *OpenFolder(const std::string &Folder);
       ///< Opens the given Folder as a sub-menu and returns it.
  void OpenList(const std::string &FileName);
       ///< Opens the list of duplicates of the recording with the given FileName
       ///< as a sub-menu.
  virtual eOSState ProcessKey(eKeys Key) override;
  };

class cMenuDupesList : public cOsdMenu {
private:
  std::string fileName;
  int indexState;
  void Set(void);
public:
  cMenuDupesList(const std::string &FileName);
  virtual eOSState ProcessKey(eKeys Key) override;
  };

class cMenuDupesInfo : public cOsdMenu {
private:
  std::string fileName;
public:
  cMenuDupesInfo(const std::string &FileName);
  virtual void Display(void) override;
  virtual eOSState ProcessKey(eKeys Key) override;
  };

cOsdMenu *DupesMainMenu(void);
     ///< Returns the menu to open from the main menu: the top level folder, or
     ///< the list that was open when a recording was played from it.
void DupesStartStatus(void);
void DupesStopStatus(void);
     ///< Start and stop watching the replay of recordings played from a list.
bool DupesReturnPending(void);
     ///< Returns true once after a recording played from a list has ended and
     ///< nothing else is being replayed, so that the list shall be opened again.

#endif //__DUPES_MENU_H
