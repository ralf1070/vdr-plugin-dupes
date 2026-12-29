/*
 * setup.h: The setup of the plugin
 *
 * See the README file for copyright information and how to reach the author.
 */

#ifndef __DUPES_SETUP_H
#define __DUPES_SETUP_H

#include <vdr/menuitems.h>

class cDupesSetup {
public:
  int infoKey;             // the color key in VDR's recording info that opens the list: 0 none, 1 red ... 4 blue
  int mainMenu;            // the plugin's entry in VDR's main menu is shown even with an infoKey
  cDupesSetup(void);
  bool Parse(const char *Name, const char *Value);
  bool MainMenuEntry(void) const { return mainMenu || !infoKey; }
  };

extern cDupesSetup DupesSetup;

class cMenuSetupDupes : public cMenuSetupPage {
private:
  cDupesSetup data;
  const char *keys[5];
  void Set(void);
protected:
  virtual void Store(void) override;
public:
  cMenuSetupDupes(void);
  virtual eOSState ProcessKey(eKeys Key) override;
  };

#endif //__DUPES_SETUP_H
