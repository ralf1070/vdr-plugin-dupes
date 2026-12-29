/*
 * decisions.h: The user's decisions whether two recordings are duplicates
 *
 * See the README file for copyright information and how to reach the author.
 */

#ifndef __DUPES_DECISIONS_H
#define __DUPES_DECISIONS_H

#include <vdr/thread.h>
#include <vdr/tools.h>
#include <map>
#include <string>
#include <utility>

class cDupesIndex;

enum eDupesDecision { ddUndecided, ddDuplicate, ddDistinct };

class cDupesDecisions {
private:
  cMutex mutex;
  std::string fileName;
  std::map<std::pair<std::string, std::string>, std::string> lines; // by the keys of the pair, sorted
  int state;
  const char *Save(void);
public:
  cDupesDecisions(void);
  void Load(const char *Directory);
       ///< Loads the decisions from their file in the given Directory, which
       ///< keeps them from now on unless they are kept by the default SVDRP host.
  bool Fetch(const char *ServerName);
       ///< Replaces the decisions known here by those kept by the given server.
       ///< Returns false if it can't be reached.
  const char *Set(const char *Line, bool Keep, std::pair<std::string, std::string> *Keys = NULL);
       ///< Sets the decision in the given Line ("<y|n|->\t<time>\t<key>\t<key>",
       ///< followed by "\t<features version>\t<features>" for y and n). If Keep
       ///< is true, the decision is written to the file. Stores the keys of the
       ///< pair, sorted, in Keys. Returns NULL on success, otherwise an error
       ///< message (to be translated with tr()).
  eDupesDecision Get(const std::string &KeyA, const std::string &KeyB);
  cString List(void);
       ///< Returns the decisions, one line each, as they are in the file.
  int State(void);
       ///< Returns a number that changes whenever the decisions change.
  };

extern cDupesDecisions DupesDecisions;

const char *DupesTakeDecision(const char *Line);
     ///< Sets the decision in the given Line (as with cDupesDecisions::Set()) and
     ///< writes it to the file. Returns NULL on success, otherwise an error
     ///< message (to be translated with tr()).

bool DupesDecide(const cDupesIndex &Index, int a, int b, eDupesDecision Decision, cString &Message);
     ///< Stores the Decision on the recordings a and b of Index: with the default
     ///< SVDRP host if one is set, else here. Stores a message to show in Message
     ///< and returns false if that fails.

#endif //__DUPES_DECISIONS_H
