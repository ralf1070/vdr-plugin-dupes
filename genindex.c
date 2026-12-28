/*
 * genindex.c: New index files for recordings
 *
 * See the README file for copyright information and how to reach the author.
 */

#include "genindex.h"
#include "index.h"
#include <vdr/config.h>
#include <vdr/i18n.h>
#include <vdr/recording.h>
#include <vdr/svdrp.h>
#include <algorithm>

cDupesIndexGenerator DupesIndexGenerator;

static const char *CheckRecording(const char *FileName)
{
  LOCK_RECORDINGS_READ;
  const cRecording *Recording = Recordings->GetByName(FileName);
  if (!Recording)
     return trNOOP("Recording not found");
  if (Recording->IsPesRecording())
     return trNOOP("Only TS recordings get a new index file!");
  if (Recording->IsInUse())
     return trNOOP("Recording is in use!");
  return NULL;
}

cDupesIndexGenerator::cDupesIndexGenerator(void)
:cThread("dupes index generator", true)
{
}

void cDupesIndexGenerator::Stop(void)
{
  {
    cMutexLock MutexLock(&mutex);
    queue.clear();
  }
  Cancel(-1);
  wait.Signal();
  while (Active())
        cCondWait::SleepMs(100);
}

const char *cDupesIndexGenerator::Add(const char *FileName)
{
  if (const char *Error = CheckRecording(FileName))
     return Error;
  cMutexLock MutexLock(&mutex);
  if (current == FileName || std::find(queue.begin(), queue.end(), FileName) != queue.end())
     return trNOOP("The index file is already being regenerated");
  queue.push_back(FileName);
  if (!Active())
     Start();
  wait.Signal();
  return NULL;
}

cString cDupesIndexGenerator::Status(void)
{
  cMutexLock MutexLock(&mutex);
  cString Status = current.empty() ? cString("") : cString::sprintf("generating %s", *DupesRelativePath(current));
  for (size_t i = 0; i < queue.size(); i++)
      Status = cString::sprintf("%s%swaiting %s", *Status, *Status ? "\n" : "", *DupesRelativePath(queue[i]));
  return Status;
}

void cDupesIndexGenerator::Action(void)
{
  while (Running()) {
        std::string FileName;
        {
          cMutexLock MutexLock(&mutex);
          if (!queue.empty()) {
             FileName = current = queue.front();
             queue.pop_front();
             }
        }
        if (FileName.empty()) {
           wait.Wait(1000);
           continue;
           }
        if (const char *Error = CheckRecording(FileName.c_str()))
           esyslog("dupes: no new index file for %s: %s", FileName.c_str(), Error);
        else {
           isyslog("dupes: regenerating the index file of %s", FileName.c_str());
           if (GenerateIndex(FileName.c_str())) {
              isyslog("dupes: index file of %s regenerated", FileName.c_str());
              cRecordings::TouchUpdate();
              }
           else
              esyslog("dupes: regenerating the index file of %s failed", FileName.c_str());
           }
        cMutexLock MutexLock(&mutex);
        current.clear();
        }
}

bool DupesRequestIndex(const std::string &FileName, cString &Message)
{
  if (!*Setup.SVDRPDefaultHost) {
     if (const char *Error = DupesIndexGenerator.Add(FileName.c_str())) {
        Message = tr(Error);
        return false;
        }
     Message = tr("Regenerating index file");
     return true;
     }
  cStringList Response;
  cString Command = cString::sprintf("PLUG dupes GENINDEX %s", *DupesRelativePath(FileName));
  if (!ExecSVDRPCommand(Setup.SVDRPDefaultHost, Command, &Response) || Response.Size() == 0) {
     Message = cString::sprintf(tr("No connection to %s!"), Setup.SVDRPDefaultHost);
     return false;
     }
  const char *Reply = Response[Response.Size() - 1];
  const char *Value = SVDRPValue(Reply);
  Message = Value ? tr(Value) : Reply;
  return SVDRPCode(Reply) == 900;
}
