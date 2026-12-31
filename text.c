/*
 * text.c: Words of titles and descriptions
 *
 * See the README file for copyright information and how to reach the author.
 */

#include "text.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <set>

static const char *StopWords[] = {
  "aber", "alle", "allem", "allen", "aller", "alles", "als", "also", "am", "an", "ander", "andere",
  "anderen", "auch", "auf", "aus", "bei", "beim", "bin", "bis", "bist", "da", "damit", "dann", "das",
  "dass", "dem", "den", "denn", "der", "des", "dessen", "die", "dies", "diese", "diesem", "diesen",
  "dieser", "dieses", "doch", "dort", "du", "durch", "ein", "eine", "einem", "einen", "einer", "eines",
  "er", "es", "etwas", "euer", "für", "gegen", "hat", "hatte", "hatten", "hier", "hin", "hinter", "ich",
  "ihm", "ihn", "ihr", "ihre", "ihren", "im", "in", "ins", "ist", "jedoch", "jetzt", "kann", "kein",
  "keine", "können", "man", "mehr", "mein", "mit", "muss", "nach", "nicht", "nichts", "noch", "nun",
  "nur", "ob", "oder", "ohne", "sehr", "sein", "seine", "seinem", "seinen", "seiner", "sich", "sie",
  "sind", "so", "soll", "sowie", "über", "um", "und", "uns", "unter", "vom", "von", "vor", "war",
  "waren", "was", "weg", "weil", "wenn", "wer", "wie", "wieder", "will", "wir", "wird", "wurde",
  "wurden", "zu", "zum", "zur", "zwei", "drei", "neue", "neuen", "neuer", "neues", "schnitte",
  "folge", "staffel", "teil",
  NULL
  };

static const char *Articles[] = {
  "der", "die", "das", "den", "dem", "des", "ein", "eine", "einer", "eines", "einem", "einen", "und",
  "the", "and",
  NULL
  };

static std::set<std::string> MakeSet(const char **Words)
{
  std::set<std::string> Set;
  for (int i = 0; Words[i]; i++)
      Set.insert(Words[i]);
  return Set;
}

static const std::set<std::string> StopWordSet = MakeSet(StopWords);
static const std::set<std::string> ArticleSet = MakeSet(Articles);

#define INVALIDCHAR 0xFFFD

static int DecodeUtf8(const unsigned char *&s)
{
  int c = *s++;
  int n = 0;
  if (c < 0x80)
     return c;
  if ((c & 0xE0) == 0xC0) {
     c &= 0x1F;
     n = 1;
     }
  else if ((c & 0xF0) == 0xE0) {
     c &= 0x0F;
     n = 2;
     }
  else if ((c & 0xF8) == 0xF0) {
     c &= 0x07;
     n = 3;
     }
  else
     return INVALIDCHAR;
  for (int i = 0; i < n; i++) {
      if ((*s & 0xC0) != 0x80)
         return INVALIDCHAR;
      c = (c << 6) | (*s++ & 0x3F);
      }
  return c;
}

static void EncodeUtf8(int c, std::string &s)
{
  if (c < 0x80)
     s += char(c);
  else if (c < 0x800) {
     s += char(0xC0 | (c >> 6));
     s += char(0x80 | (c & 0x3F));
     }
  else if (c < 0x10000) {
     s += char(0xE0 | (c >> 12));
     s += char(0x80 | ((c >> 6) & 0x3F));
     s += char(0x80 | (c & 0x3F));
     }
  else {
     s += char(0xF0 | (c >> 18));
     s += char(0x80 | ((c >> 12) & 0x3F));
     s += char(0x80 | ((c >> 6) & 0x3F));
     s += char(0x80 | (c & 0x3F));
     }
}

static int LowerChar(int c)
{
  if (c >= 'A' && c <= 'Z')
     return c + 0x20;
  if (c >= 0xC0 && c <= 0xDE && c != 0xD7)
     return c + 0x20;
  if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177))
     return c | 1;
  if (((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) && (c & 1))
     return c + 1;
  if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2)
     return c + 0x20;
  if (c >= 0x410 && c <= 0x42F)
     return c + 0x20;
  if (c >= 0x400 && c <= 0x40F)
     return c + 0x50;
  return c;
}

static int ComposeChar(int Base, int Mark)
{
  static const int Diaeresis[]  = { 0xE4, 0xEB, 0xEF, 0xF6, 0xFC, 0xFF };
  static const int Acute[]      = { 0xE1, 0xE9, 0xED, 0xF3, 0xFA, 0xFD };
  static const int Grave[]      = { 0xE0, 0xE8, 0xEC, 0xF2, 0xF9 };
  static const int Circumflex[] = { 0xE2, 0xEA, 0xEE, 0xF4, 0xFB };
  static const int Tilde[]      = { 0xE3, 0xF1, 0xF5 };
  static const int Cedilla[]    = { 0xE7 };
  static const struct { int mark; const char *bases; const int *composed; } Table[] = {
    { 0x0308, "aeiouy", Diaeresis },
    { 0x0301, "aeiouy", Acute },
    { 0x0300, "aeiou",  Grave },
    { 0x0302, "aeiou",  Circumflex },
    { 0x0303, "ano",    Tilde },
    { 0x0327, "c",      Cedilla },
    };
  if (Base <= 0 || Base >= 0x80)
     return 0;
  for (unsigned int i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
      if (Table[i].mark == Mark) {
         if (const char *p = strchr(Table[i].bases, Base))
            return Table[i].composed[p - Table[i].bases];
         }
      }
  return 0;
}

static bool IsWordChar(int c)
{
  if (c < 0x80)
     return isalnum(c);
  if (c <= 0xBF)
     return c == 0xAA || c == 0xB5 || c == 0xBA;
  if (c == 0xD7 || c == 0xF7)
     return false;
  if ((c >= 0x2000 && c <= 0x2BFF) || (c >= 0x2E00 && c <= 0x2E7F) || (c >= 0x3000 && c <= 0x303F))
     return false;
  if ((c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || c == INVALIDCHAR)
     return false;
  return true;
}

std::string NormalizeText(const char *s)
{
  std::string Result;
  if (!s)
     return Result;
  int Last = 0;            // the last character appended, for composing
  size_t LastPos = 0;      // where it starts in Result
  const unsigned char *p = (const unsigned char *)s;
  while (*p) {
        int c = DecodeUtf8(p);
        if (c >= 0x300 && c <= 0x36F) {
           if (int Composed = ComposeChar(Last, c)) {
              Result.erase(LastPos);
              EncodeUtf8(Composed, Result);
              Last = Composed;
              }
           continue;
           }
        c = LowerChar(c);
        LastPos = Result.size();
        if (c == 0xDF || c == 0x1E9E) {
           Result += "ss";
           Last = 's';
           LastPos = Result.size() - 1;
           continue;
           }
        EncodeUtf8(c, Result);
        Last = c;
        }
  return Result;
}

void SplitWords(const char *s, std::vector<std::string> &Words)
{
  std::string Text = NormalizeText(s);
  const unsigned char *p = (const unsigned char *)Text.c_str();
  const unsigned char *Start = NULL;
  for (;;) {
      const unsigned char *Here = p;
      int c = *p ? DecodeUtf8(p) : 0;
      if (c && IsWordChar(c) && c != '_') {
         if (!Start)
            Start = Here;
         }
      else {
         if (Start) {
            Words.push_back(std::string((const char *)Start, Here - Start));
            Start = NULL;
            }
         if (!c)
            break;
         }
      }
}

static int Utf8Length(const std::string &s)
{
  int n = 0;
  for (size_t i = 0; i < s.size(); i++) {
      if ((s[i] & 0xC0) != 0x80)
         n++;
      }
  return n;
}

static bool IsNumber(const std::string &s)
{
  if (s.empty())
     return false;
  for (size_t i = 0; i < s.size(); i++) {
      if (s[i] < '0' || s[i] > '9')
         return false;
      }
  return true;
}

static const char *NumberWords[] = {
  "zwei", "drei", "vier", "fünf", "sechs", "sieben", "acht", "neun", "zehn", "elf", "zwölf",
  NULL
  };
#define FIRSTNUMBERWORD 2 // the number NumberWords[0] stands for

static int SpelledNumber(const std::string &Word)
{
  for (int i = 0; NumberWords[i]; i++) {
      if (Word == NumberWords[i])
         return i + FIRSTNUMBERWORD;
      }
  return 0;
}

static std::string LabelForm(const std::string &Word)
{
  if (IsNumber(Word) && Word[0] != '0') {
     int n = atoi(Word.c_str()) - FIRSTNUMBERWORD;
     if (n >= 0 && n < int(sizeof(NumberWords) / sizeof(NumberWords[0])) - 1)
        return NumberWords[n];
     }
  return Word;
}

void SplitLabelWords(const char *s, std::vector<std::string> &Words)
{
  std::string Text;
  for (const char *p = s ? s : ""; *p; p++) {
      if (*p == '(') {
         const char *q = p + 1;
         while (*q && (isdigit((unsigned char)*q) || strchr(" -/", *q)))
               q++;
         if (*q == ')' && q > p + 1) {
            Text += ' ';
            p = q;
            continue;
            }
         }
      Text += *p;
      }
  size_t First = Words.size();
  SplitWords(Text.c_str(), Words);
  for (size_t i = First; i + 1 < Words.size(); i++)
      Words[i] = LabelForm(Words[i]);
}

bool IsWord(const std::string &Word)
{
  return Utf8Length(Word) >= MINWORDLENGTH && !IsNumber(Word) && StopWordSet.find(Word) == StopWordSet.end();
}

bool IsLabelWord(const std::string &Word)
{
  return Utf8Length(Word) >= MINWORDLENGTH && !IsNumber(Word) && ArticleSet.find(Word) == ArticleSet.end();
}

static int RomanNumber(const std::string &Word)
{
  static const char *Numerals[] = { "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix", "x", "xi", NULL };
  for (int i = 0; Numerals[i]; i++) {
      if (Word == Numerals[i])
         return i + 2;
      }
  return 0;
}

// Matches "(" digits [ "/" digits ] ")" at s and returns the first number,
// or -1 (with End set behind the closing parenthesis):
static int ParenthesizedNumber(const char *s, const char **End)
{
  if (*s != '(' || !isdigit(s[1]))
     return -1;
  const char *p = s + 1;
  int n = strtol(p, (char **)&p, 10);
  if (*p == '/' && isdigit(p[1])) {
     p++;
     while (isdigit(*p))
           p++;
     }
  if (*p != ')')
     return -1;
  *End = p + 1;
  return n;
}

int SequelNumber(const char *Title)
{
  if (!Title)
     return 0;
  std::string Text;
  for (const char *p = Title; *p; ) {
      const char *End;
      if (ParenthesizedNumber(p, &End) >= 0) {
         Text += ' ';
         p = End;
         }
      else
         Text += *p++;
      }
  std::vector<std::string> Words;
  SplitWords(Text.c_str(), Words);
  for (size_t i = 0; i < Words.size(); i++) {
      const std::string &w = Words[i];
      if (IsNumber(w) && w.size() <= 2 && w != "0" && w != "1")
         return atoi(w.c_str());
      if (int n = SpelledNumber(w))
         return n;
      if (int n = RomanNumber(w))
         return n;
      }
  return 0;
}

static bool IsWordByte(const char *p)
{
  const unsigned char *s = (const unsigned char *)p;
  if (!*s)
     return false;
  return IsWordChar(DecodeUtf8(s)) || *p == '_';
}

int PartNumber(const char *s)
{
  if (!s)
     return 0;
  for (const char *p = s; *p; p++) {
      const char *End;
      int n = ParenthesizedNumber(p, &End);
      if (n >= 0)
         return n;
      if (strncmp(p, "Teil ", 5) == 0 && isdigit(p[5]) && (p == s || !IsWordByte(p - 1))) {
         const char *q = p + 5;
         n = strtol(q, (char **)&q, 10);
         if (!IsWordByte(q))
            return n;
         }
      }
  return 0;
}

static size_t SkipBlanks(const std::string &s, size_t p)
{
  while (p < s.size() && isspace((unsigned char)s[p]))
        p++;
  return p;
}

static size_t Digits(const std::string &s, size_t p, size_t Max, int &Number)
{
  size_t q = p;
  while (q < s.size() && isdigit((unsigned char)s[q]) && q - p < Max)
        q++;
  if (q == p || (q < s.size() && isdigit((unsigned char)s[q])))
     return std::string::npos;
  Number = atoi(s.substr(p, q - p).c_str());
  return q;
}

bool Episode(std::string &Text, int &Season, int &Number)
{
  for (size_t i = 0; i < Text.size(); i++) {
      bool Parenthesized = Text[i] == '(';
      size_t p = i;
      if (Parenthesized)
         p = SkipBlanks(Text, p + 1);
      else if (i > 0 && (isalnum((unsigned char)Text[i - 1]) || Text[i - 1] == '_' || (unsigned char)Text[i - 1] >= 0x80))
         continue;
      if (p >= Text.size() || toupper((unsigned char)Text[p]) != 'S')
         continue;
      int s, e;
      if ((p = Digits(Text, p + 1, 2, s)) == std::string::npos)
         continue;
      p = SkipBlanks(Text, p);
      if (Parenthesized) {
         if (p >= Text.size() || Text[p] != '/')
            continue;
         p = SkipBlanks(Text, p + 1);
         }
      if (p >= Text.size() || toupper((unsigned char)Text[p]) != 'E')
         continue;
      if ((p = Digits(Text, p + 1, 3, e)) == std::string::npos)
         continue;
      if (Parenthesized) {
         p = SkipBlanks(Text, p);
         if (p >= Text.size() || Text[p] != ')')
            continue;
         p++;
         }
      else if (p < Text.size() && IsWordByte(Text.c_str() + p))
         continue;
      Season = s;
      Number = e;
      Text.replace(i, p - i, " ");
      return true;
      }
  return false;
}

int ProductionYear(const char *ShortText)
{
  if (!ShortText)
     return 0;
  for (const char *p = ShortText; *p; p++) {
      if ((strncmp(p, "19", 2) == 0 || strncmp(p, "20", 2) == 0) && isdigit(p[2]) && isdigit(p[3])) {
         if (p > ShortText && (isdigit(p[-1]) || p[-1] == '.'))
            continue;
         if (IsWordByte(p + 4))
            continue;
         return atoi(std::string(p, 4).c_str());
         }
      }
  return 0;
}
