/*
 * genindex.h: New index files for recordings
 *
 * See the README file for copyright information and how to reach the author.
 */

#ifndef __DUPES_GENINDEX_H
#define __DUPES_GENINDEX_H

#include <vdr/thread.h>
#include <vdr/tools.h>
#include <deque>
#include <string>

class cDupesIndexGenerator : public cThread {
private:
  cMutex mutex;
  cCondWait wait;
  std::deque<std::string> queue;
  std::string current;     // the recording whose index file is being generated
protected:
  virtual void Action(void) override;
public:
  cDupesIndexGenerator(void);
  void Stop(void);
       ///< Drops the recordings that are still waiting, and waits until the
       ///< current index file is complete: VDR would take one that has been
       ///< cut short for the whole recording.
  const char *Add(const char *FileName);
       ///< Queues the recording with the given FileName for a new index file.
       ///< Returns NULL, or why it can't (to be translated with tr()).
  cString Status(void);
       ///< Returns the recording whose index file is being generated and those
       ///< waiting, one per line.
  };

extern cDupesIndexGenerator DupesIndexGenerator;

bool DupesRequestIndex(const std::string &FileName, cString &Message);
     ///< Has a new index file generated for the recording with the given
     ///< FileName: by the default SVDRP host if one is set (the VDR that owns
     ///< the recordings), else by this VDR. Message is the translated answer.
     ///< Returns true if the recording has been queued.

#endif //__DUPES_GENINDEX_H
