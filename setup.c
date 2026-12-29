/*
 * setup.c: The setup of the plugin
 *
 * See the README file for copyright information and how to reach the author.
 */

#include "setup.h"

cDupesSetup DupesSetup;

// --- cDupesSetup -----------------------------------------------------------

cDupesSetup::cDupesSetup(void)
{
  infoKey = 3; // yellow, which VDR doesn't use there
  mainMenu = 1;
}

bool cDupesSetup::Parse(const char *Name, const char *Value)
{
  if (!strcasecmp(Name, "InfoKey"))
     infoKey = constrain(atoi(Value), 0, 4);
  else if (!strcasecmp(Name, "MainMenu"))
     mainMenu = atoi(Value) != 0;
  else
     return false;
  return true;
}

// --- cMenuSetupDupes -------------------------------------------------------

cMenuSetupDupes::cMenuSetupDupes(void)
{
  data = DupesSetup;
  keys[0] = tr("Key$none");
  keys[1] = tr("Key$Red");
  keys[2] = tr("Key$Green");
  keys[3] = tr("Key$Yellow");
  keys[4] = tr("Key$Blue");
  Set();
}

void cMenuSetupDupes::Set(void)
{
  int Item = Current();
  Clear();
  Add(new cMenuEditStraItem(tr("Key in the recording info"), &data.infoKey, 5, keys));
  if (data.infoKey)
     Add(new cMenuEditBoolItem(tr("Show in main menu"), &data.mainMenu));
  SetCurrent(Get(Item));
  Display();
}

eOSState cMenuSetupDupes::ProcessKey(eKeys Key)
{
  int InfoKey = data.infoKey;
  eOSState state = cMenuSetupPage::ProcessKey(Key);
  if (!InfoKey != !data.infoKey)
     Set();
  return state;
}

void cMenuSetupDupes::Store(void)
{
  DupesSetup = data;
  SetupStore("InfoKey", DupesSetup.infoKey);
  SetupStore("MainMenu", DupesSetup.mainMenu);
}
