/*
 * text.h: Words of titles and descriptions
 *
 * See the README file for copyright information and how to reach the author.
 */

#ifndef __DUPES_TEXT_H
#define __DUPES_TEXT_H

#include <string>
#include <vector>

#define MINWORDLENGTH  3 // characters

std::string NormalizeText(const char *s);
     ///< Returns s in lower case, with the combining marks of common accented
     ///< letters composed and 'ß' as "ss".
void SplitWords(const char *s, std::vector<std::string> &Words);
     ///< Appends the words of s to Words, normalized, in the order they occur.
     ///< A word is a sequence of letters and digits; punctuation and symbols
     ///< separate words.
bool IsWord(const std::string &Word);
     ///< Returns true if Word is long enough, is not a number and not a stop word.
     ///< These are the words that make up the text of a recording.
bool IsLabelWord(const std::string &Word);
     ///< Returns true if Word is long enough, is not a number and not an article.
     ///< These are the words that name a film or an episode, where words like
     ///< "new" or "two" count.
void SplitLabelWords(const char *s, std::vector<std::string> &Words);
     ///< Like SplitWords(), but the numbers 2 to 12 become German words ("Die Tür
     ///< mit den 7 Schlössern": "sieben"), so that they count as label words
     ///< the same as spelled out. Not in parentheses ("(4)", "(5-8)") and not at
     ///< the end ("Meglos 2", "Babylon 5"): there they number parts and sequels.
int SequelNumber(const char *Title);
     ///< Returns the number of a sequel in Title ("Ice Age 4", "Superman II",
     ///< "Die sieben Samurai"), or 0 if there is none. Parts in parentheses
     ///< ("(2)") are not sequels.
int PartNumber(const char *s);
     ///< Returns the number of a part in s ("(2)", "(2/3)", "Teil 2"), or 0.
bool Episode(std::string &Text, int &Season, int &Number);
     ///< Looks for season and episode in Text ("(S01/E09)", "S01E09"). If there
     ///< are, stores them in Season and Number, replaces them in Text with a
     ///< blank and returns true.
int ProductionYear(const char *ShortText);
     ///< Returns the first year in ShortText that is not part of a date
     ///< ("Mystery, USA 1997 (WH vom 05.10.2026)" gives 1997), or 0.

#endif //__DUPES_TEXT_H
