/*
 * decisions.c: The user's decisions whether two recordings are duplicates
 *
 * See the README file for copyright information and how to reach the author.
 */

#include "decisions.h"
#include "index.h"
#include <vdr/config.h>
#include <vdr/i18n.h>
#include <vdr/svdrp.h>
#include <errno.h>
#include <time.h>
#include <vector>

#define DECISIONSFILE  "decisions.conf"

cDupesDecisions DupesDecisions;

// A line is "<y|n|->\t<time>\t<key>\t<key>", followed by
// "\t<features version>\t<features>" for y and n.

static bool ParseLine(const char *Line, std::pair<std::string, std::string> &Keys, std::string &Normalized, char &Decision)
{
  std::vector<std::string> Fields;
  for (const char *p = Line; ; ) {
      const char *t = strchr(p, '\t');
      Fields.push_back(t ? std::string(p, t - p) : std::string(p));
      if (!t)
         break;
      p = t + 1;
      }
  if (Fields.size() < 4 || Fields[0].size() != 1 || !strchr("yn-", Fields[0][0]) || Fields[2].empty() || Fields[3].empty())
     return false;
  Decision = Fields[0][0];
  if (Fields.size() != (Decision == '-' ? 4 : 6))
     return false;
  if (Fields[3] < Fields[2])
     Fields[2].swap(Fields[3]);
  Keys = std::make_pair(Fields[2], Fields[3]);
  Normalized = Fields[0];
  for (size_t i = 1; i < Fields.size(); i++)
      Normalized += "\t" + Fields[i];
  return true;
}

// --- cDupesDecisions -------------------------------------------------------

cDupesDecisions::cDupesDecisions(void)
{
  state = 0;
}

void cDupesDecisions::Load(const char *Directory)
{
  cMutexLock MutexLock(&mutex);
  fileName = *AddDirectory(Directory, DECISIONSFILE);
  const char *FileName = fileName.c_str();
  lines.clear();
  if (FILE *f = fopen(FileName, "r")) {
     cReadLine ReadLine;
     char *s;
     int Line = 0;
     while ((s = ReadLine.Read(f)) != NULL) {
           Line++;
           std::pair<std::string, std::string> Keys;
           std::string Normalized;
           char Decision;
           if (ParseLine(s, Keys, Normalized, Decision) && Decision != '-')
              lines[Keys] = Normalized;
           else
              esyslog("dupes: invalid decision in line %d of %s", Line, FileName);
           }
     fclose(f);
     }
  else if (errno != ENOENT)
     LOG_ERROR_STR(FileName);
  state++;
  isyslog("dupes: loaded %d decisions", int(lines.size()));
}

const char *cDupesDecisions::Save(void)
{
  cSafeFile f(fileName.c_str());
  if (!f.Open())
     return trNOOP("Error while saving the decisions!");
  for (std::map<std::pair<std::string, std::string>, std::string>::const_iterator it = lines.begin(); it != lines.end(); it++)
      fprintf(f, "%s\n", it->second.c_str());
  if (!f.Close())
     return trNOOP("Error while saving the decisions!");
  return NULL;
}

bool cDupesDecisions::Fetch(const char *ServerName)
{
  cStringList Response;
  if (!ExecSVDRPCommand(ServerName, "PLUG dupes DECISIONS", &Response) || Response.Size() == 0)
     return false;
  std::map<std::pair<std::string, std::string>, std::string> Lines;
  for (int i = 0; i < Response.Size(); i++) {
      int Code = SVDRPCode(Response[i]);
      if (Code == 901)
         break; // no decisions
      if (Code != 900) {
         esyslog("dupes: can't fetch the decisions from %s: %s", ServerName, Response[i]);
         return false;
         }
      std::pair<std::string, std::string> Keys;
      std::string Normalized;
      char Decision;
      if (ParseLine(SVDRPValue(Response[i]), Keys, Normalized, Decision) && Decision != '-')
         Lines[Keys] = Normalized;
      else
         esyslog("dupes: invalid decision from %s: %s", ServerName, Response[i]);
      }
  cMutexLock MutexLock(&mutex);
  if (Lines != lines) {
     lines.swap(Lines);
     state++;
     isyslog("dupes: fetched %d decisions from %s", int(lines.size()), ServerName);
     }
  return true;
}

const char *cDupesDecisions::Set(const char *Line, bool Keep, std::pair<std::string, std::string> *Keys)
{
  std::pair<std::string, std::string> k;
  std::string Normalized;
  char Decision;
  if (!ParseLine(Line, k, Normalized, Decision))
     return trNOOP("Invalid decision");
  cMutexLock MutexLock(&mutex);
  std::map<std::pair<std::string, std::string>, std::string> Old;
  if (Keep)
     Old = lines;
  if (Decision == '-')
     lines.erase(k);
  else
     lines[k] = Normalized;
  if (Keep) {
     if (const char *Error = Save()) {
        lines.swap(Old);
        return Error;
        }
     isyslog("dupes: decision %s", Normalized.c_str());
     }
  state++;
  if (Keys)
     *Keys = k;
  return NULL;
}

eDupesDecision cDupesDecisions::Get(const std::string &KeyA, const std::string &KeyB)
{
  cMutexLock MutexLock(&mutex);
  if (lines.empty())
     return ddUndecided;
  std::map<std::pair<std::string, std::string>, std::string>::const_iterator it = lines.find(KeyA < KeyB ? std::make_pair(KeyA, KeyB) : std::make_pair(KeyB, KeyA));
  if (it == lines.end())
     return ddUndecided;
  return it->second[0] == 'y' ? ddDuplicate : ddDistinct;
}

cString cDupesDecisions::List(void)
{
  cMutexLock MutexLock(&mutex);
  std::string List;
  for (std::map<std::pair<std::string, std::string>, std::string>::const_iterator it = lines.begin(); it != lines.end(); it++)
      List += (List.empty() ? "" : "\n") + it->second;
  return List.c_str();
}

int cDupesDecisions::State(void)
{
  cMutexLock MutexLock(&mutex);
  return state;
}

// --- deciding --------------------------------------------------------------

static void Recount(const std::pair<std::string, std::string> &Keys)
{
  if (std::shared_ptr<cDupesIndex> Index = DupesIndexer.Index()) {
     Index->SummarizeKeys(Keys.first, Keys.second);
     DupesIndexer.Changed();
     }
}

const char *DupesTakeDecision(const char *Line)
{
  std::pair<std::string, std::string> Keys;
  if (const char *Error = DupesDecisions.Set(Line, true, &Keys))
     return Error;
  Recount(Keys);
  return NULL;
}

bool DupesDecide(const cDupesIndex &Index, int a, int b, eDupesDecision Decision, cString &Message)
{
  const cDupesEntry &A = Index.Entry(a);
  const cDupesEntry &B = Index.Entry(b);
  time_t Now = time(NULL);
  struct tm tm_r;
  char Time[32];
  strftime(Time, sizeof(Time), "%Y-%m-%d %H:%M:%S", localtime_r(&Now, &tm_r));
  cString Line;
  if (Decision == ddUndecided)
     Line = cString::sprintf("-\t%s\t%s\t%s", Time, A.key.c_str(), B.key.c_str());
  else
     Line = cString::sprintf("%c\t%s\t%s\t%s\t%d\t%s", Decision == ddDuplicate ? 'y' : 'n', Time, A.key.c_str(), B.key.c_str(), FEATURESVERSION, *Index.Features(a, b).ToString());
  if (!*Setup.SVDRPDefaultHost) {
     if (const char *Error = DupesTakeDecision(Line)) {
        Message = tr(Error);
        return false;
        }
     return true;
     }
  cStringList Response;
  if (!ExecSVDRPCommand(Setup.SVDRPDefaultHost, cString::sprintf("PLUG dupes DECIDE %s", *Line), &Response) || Response.Size() == 0) {
     Message = cString::sprintf(tr("No connection to %s!"), Setup.SVDRPDefaultHost);
     return false;
     }
  const char *Reply = Response[Response.Size() - 1];
  if (SVDRPCode(Reply) != 900) {
     const char *Value = SVDRPValue(Reply);
     Message = Value ? tr(Value) : Reply;
     return false;
     }
  std::pair<std::string, std::string> Keys;
  DupesDecisions.Set(Line, false, &Keys);
  Recount(Keys);
  return true;
}
