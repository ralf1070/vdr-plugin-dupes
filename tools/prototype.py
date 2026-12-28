#!/usr/bin/env python3
"""Prototype: find duplicates of one VDR recording.

Usage: dupes.py DATA_DIR PATTERN [-n N]

DATA_DIR holds info.tgz, infovdr.tgz and index-sizes.bin (see
fetch in the session). PATTERN is a regular expression matched
against the recording's path; every match is a query.
"""

import argparse
import math
import re
import tarfile
import unicodedata
from collections import Counter, defaultdict
from pathlib import Path

TOP_TERMS = 12          # rarest terms of a query used to find candidates
MAX_DF_SHARE = 0.03     # terms in more recordings than this are ignored
MIN_TOKEN_LEN = 3
LABEL_MAX_DF = 300      # title/short text words in more recordings are metadata
NAME_MAX_COUNT = 5      # a name (title and short text) of more recordings names no episode

STOPWORDS = set("""
aber alle allem allen aller alles als also am an ander andere anderen auch auf aus
bei beim bin bis bist da damit dann das dass dem den denn der des dessen die dies
diese diesem diesen dieser dieses doch dort du durch ein eine einem einen einer eines
er es etwas euer für gegen hat hatte hatten hier hin hinter ich ihm ihn ihr ihre ihren
im in ins ist jedoch jetzt kann kein keine können man mehr mein mit muss nach nicht
nichts noch nun nur ob oder ohne sehr sein seine seinem seinen seiner sich sie sind so
soll sowie über um und uns unter vom von vor war waren was weg weil wenn wer wie wieder
will wir wird wurde wurden zu zum zur zwei drei neue neuen neuer neues sein ihr
schnitte folge staffel teil
""".split())


ARTICLES = set("der die das den dem des ein eine einer eines einem einen und the and".split())


def labelTokens(text):
    """Words of a title: only articles are left out, 'neues' or 'zwei' count."""
    return {t for t in re.findall(r"[^\W_]+", normalize(text))
            if len(t) >= MIN_TOKEN_LEN and t not in ARTICLES and not t.isdigit()}


EPISODE = re.compile(r"\(\s*S(\d{1,2})\s*/\s*E(\d{1,3})\s*\)|\bS(\d{1,2})\s*E(\d{1,3})\b", re.I)


def episode(text):
    """Season and episode ('(S01/E09)', 'S01E09') and the text without them."""
    match = EPISODE.search(text)
    if not match:
        return None, text
    season, number = (match.group(1), match.group(2)) if match.group(1) else (match.group(3), match.group(4))
    return (int(season), int(number)), text[:match.start()] + " " + text[match.end():]


ROMAN = {"ii": 2, "iii": 3, "iv": 4, "v": 5, "vi": 6, "vii": 7, "viii": 8, "ix": 9, "x": 10, "xi": 11}


def sequelNumber(title):
    """The number of a sequel in a title ('Ice Age 4', 'Superman II'), else None."""
    title = re.sub(r"\(\d+(?:/\d+)?\)", " ", title)       # parts are handled apart
    for token in re.findall(r"[^\W_]+", normalize(title)):
        if token.isdigit() and len(token) <= 2 and token not in ("0", "1"):
            return int(token)
        if token in ROMAN:
            return ROMAN[token]
    return None


def normalize(text):
    text = unicodedata.normalize("NFKC", text).lower()
    return text.replace("ß", "ss")


def tokens(text):
    for token in re.findall(r"[^\W_]+", normalize(text)):
        if len(token) >= MIN_TOKEN_LEN and token not in STOPWORDS and not token.isdigit():
            yield token


def decodeName(component):
    """VDR file names: '_' for blanks, '#XX' for special characters."""
    raw = component.encode("utf-8", "surrogateescape")
    raw = re.sub(rb"#([0-9A-Fa-f]{2})", lambda m: bytes([int(m.group(1), 16)]), raw)
    return raw.decode("utf-8", "replace").replace("_", " ")


class Recording:
    def __init__(self, path, info):
        self.path = path                          # ./Folder/Name/date.rec
        parts = path.strip("./").split("/")
        self.folder = "/".join(decodeName(p) for p in parts[:-2])
        self.name = decodeName(parts[-2])
        self.edited = self.name.startswith("%")
        self.date = parts[-1][:16]
        self.title = self.short = self.desc = self.channel = ""
        self.fps = 25.0
        self.errors = None
        self.hd = None
        self.frames = None
        self.marks = None
        for line in info.splitlines():
            tag, _, value = line.partition(" ")
            if tag == "T":
                self.title = value
            elif tag == "S":
                self.short = value
            elif tag == "D":
                self.desc = re.sub(r"\|Schnitte: .*$", "", value).replace("|", " ")
            elif tag == "C":
                self.channel = value.partition(" ")[2]
            elif tag == "F":
                fields = value.split()
                self.fps = float(fields[0])
                if len(fields) >= 3:
                    self.hd = int(fields[2]) >= 720
            elif tag == "O":
                self.errors = int(value.split()[0])
            elif tag == "X" and self.hd is None:
                # stream content 1/5 = video; component types for HD
                fields = value.split()
                if len(fields) >= 2 and fields[0] in ("1", "5"):
                    ctype = int(fields[1], 16)
                    self.hd = ctype >= 0x09 if fields[0] == "1" else ctype >= 0x0B
        self.episode, self.title = episode(self.title)
        if not self.episode:
            self.episode, self.short = episode(self.short)
        self.titleTokens = set(tokens(self.title))
        self.shortTokens = set(tokens(self.short))
        self.labelTokens = labelTokens(self.title) | labelTokens(self.short)
        years = re.findall(r"(?<![\d.])(?:19|20)\d\d\b", self.short)
        self.year = int(years[0]) if years else None
        match = re.search(r"\((\d+)(?:/\d+)?\)|\bTeil (\d+)\b", self.short + " " + self.title)
        self.part = int(match.group(1) or match.group(2)) if match else None
        self.sequel = sequelNumber(self.title)
        self.terms = Counter()
        for weight, text in ((3, self.title), (2, self.short), (1, self.desc)):
            for token in tokens(text):
                self.terms[token] += weight

    def length(self):
        if self.frames is None:
            return None
        return self.frames / self.fps / 60

    def cutLength(self):
        """Length of what is kept: the recording itself if edited, else per marks."""
        if self.edited:
            return self.length()
        if not self.marks or len(self.marks) < 2:
            return None
        return sum(end - begin for begin, end in zip(self.marks[::2], self.marks[1::2])) / 60

    def label(self):
        length = self.length()
        cut = self.cutLength()
        return "{:>4} min {:>5}  {:>5}  {:<2}  {}  {}/{}".format(
            "?" if length is None else round(length),
            "" if cut is None or self.edited else "({})".format(round(cut)),
            "?" if self.errors is None else self.errors,
            "?" if self.hd is None else ("HD" if self.hd else "SD"),
            self.date[:10], self.folder, self.name)


def parseMarks(text):
    """Seconds of each mark ('h:mm:ss.ff comment'), sorted."""
    seconds = []
    for line in text.splitlines():
        match = re.match(r"(\d+):(\d\d):(\d\d)", line)
        if match:
            h, m, s = map(int, match.groups())
            seconds.append(h * 3600 + m * 60 + s)
    return sorted(seconds)


def load(dataDir):
    recordings = []
    marks = {}
    for archive in ("info.tgz", "infovdr.tgz"):
        with tarfile.open(dataDir / archive, encoding="utf-8", errors="surrogateescape") as tar:
            for member in tar:
                path, _, name = member.name.rpartition("/")
                if name in ("info", "info.vdr"):
                    info = tar.extractfile(member).read().decode("utf-8", "replace")
                    recordings.append(Recording(path, info))
                elif name == "marks":
                    marks[path] = parseMarks(tar.extractfile(member).read().decode("utf-8", "replace"))
    byPath = {r.path: r for r in recordings}
    for path, m in marks.items():
        if path in byPath:
            byPath[path].marks = m
    for entry in (dataDir / "index-sizes.bin").read_bytes().split(b"\0"):
        if entry:
            size, _, path = entry.partition(b"\t")
            recording = byPath.get(path.decode("utf-8", "surrogateescape"))
            if recording:
                recording.frames = int(size) // 8
    return recordings


class Index:
    def __init__(self, recordings):
        self.recordings = recordings
        self.df = Counter()
        for r in recordings:
            self.df.update(r.terms.keys())
        n = len(recordings)
        self.maxDf = max(2, int(n * MAX_DF_SHARE))
        self.idf = {t: math.log(n / d) for t, d in self.df.items()}
        self.labelDf = Counter()
        self.nameCount = Counter()
        for r in recordings:
            self.labelDf.update(r.labelTokens)
            self.nameCount[frozenset(r.labelTokens)] += 1
        self.folderDf = defaultdict(Counter)
        self.folderSize = Counter()
        self.seriesCache = {}
        self.model = None
        for r in recordings:
            self.folderDf[r.folder].update(r.terms.keys())
            self.folderSize[r.folder] += 1
        self.postings = defaultdict(list)
        self.vectors = []
        for i, r in enumerate(recordings):
            vector = {t: c * self.idf[t] for t, c in r.terms.items() if self.df[t] <= self.maxDf}
            norm = math.sqrt(sum(v * v for v in vector.values())) or 1.0
            self.vectors.append({t: v / norm for t, v in vector.items()})
            for t in vector:
                self.postings[t].append(i)

    def significant(self, i, k=TOP_TERMS):
        return sorted(self.vectors[i], key=self.vectors[i].get, reverse=True)[:k]

    def candidates(self, i, n):
        shared = Counter()
        for t in self.significant(i):
            for j in self.postings[t]:
                if j != i:
                    shared[j] += 1
        scored = []
        for j in shared:
            f = self.features(i, j)
            score = self.model.probability(f) if self.model else handScore(f)
            scored.append((score, f["cosine"], f["title"], f["short"], j))
        scored.sort(key=lambda s: s[0], reverse=True)
        return scored[:n]

    def features(self, i, j):
        """What is known about a pair; how it adds up is handScore() or a model."""
        a, b = self.recordings[i], self.recordings[j]
        common = self.seriesTerms(a.folder) | self.seriesTerms(b.folder)
        cosine = self.cosine(self.vectors[i], self.vectors[j], common)
        labelA, labelB = self.label(a, common), self.label(b, common)
        short = self.labelJaccard(labelA, labelB) if labelA and labelB else None
        label = short
        nameA, nameB = self.titleLabel(a, common), self.titleLabel(b, common)
        contained = False
        if nameA and nameB:
            name = self.labelJaccard(nameA, nameB)
            contained = nameA <= nameB or nameB <= nameA
            if contained:
                name = max(name, 0.8)   # with or without a subtitle
            short = max(short or 0.0, name)
        return {
            "cosine": cosine,
            "short": short,
            "label": label,
            "contained": contained,
            "title": jaccard(a.titleTokens, b.titleTokens),
            "titles": bool(a.titleTokens and b.titleTokens),
            "sequel": a.sequel != b.sequel,
            "part": otherPart(a, b),
            "noDesc": bool(a.desc) != bool(b.desc),
            "nameUnique": self.nameCount[frozenset(a.labelTokens)] <= NAME_MAX_COUNT
                          and self.nameCount[frozenset(b.labelTokens)] <= NAME_MAX_COUNT,
            "yearDiff": bool(a.year and b.year and abs(a.year - b.year) > 1),
            "yearKnown": bool(a.year and b.year),
        }

    def seriesTerms(self, folder):
        """Terms in many recordings of a folder: the characters and places of a series."""
        if folder not in self.seriesCache:
            size = self.folderSize[folder]
            limit = max(2, size * 0.15)
            self.seriesCache[folder] = frozenset(
                t for t, d in self.folderDf[folder].items() if d > limit) if size >= 5 else frozenset()
        return self.seriesCache[folder]

    def label(self, recording, common):
        """Words naming the episode or film; words in the title or short text
        of many recordings (series, genre, country) are left out."""
        return {t for t in recording.labelTokens
                if self.labelDf[t] <= LABEL_MAX_DF and t not in common}

    def titleLabel(self, recording, common):
        """The words of the title alone: the name of a film (for a series
        they are the series' terms and drop out)."""
        return {t for t in labelTokens(recording.title)
                if self.labelDf[t] <= LABEL_MAX_DF and t not in common}

    def specific(self, terms, common):
        return {t for t in terms if self.df[t] <= self.maxDf and t not in common}

    @staticmethod
    def cosine(a, b, ignore):
        dot = sum(v * b[t] for t, v in a.items() if t in b and t not in ignore)
        normA = math.sqrt(sum(v * v for t, v in a.items() if t not in ignore))
        normB = math.sqrt(sum(v * v for t, v in b.items() if t not in ignore))
        return dot / (normA * normB) if normA and normB else 0.0

    def labelJaccard(self, a, b):
        n = len(self.recordings)
        weight = lambda terms: sum(math.log(n / self.labelDf[t]) for t in terms)
        union = weight(a | b)
        return weight(a & b) / union if union else 0.0

    def weightedJaccard(self, a, b):
        weight = lambda terms: sum(self.idf.get(t, 0.0) for t in terms)
        union = weight(a | b)
        return weight(a & b) / union if union else 0.0


def otherPart(a, b):
    """Another part or episode: '(2)' and '(3)', 'S01/E09' and 'S01/E10'. A
    series numbered '(9)' in one recording and 'S01/E09' in another is
    compared by the episode alone."""
    if a.episode and b.episode:
        return a.episode != b.episode
    numberA = a.episode[1] if a.episode else a.part
    numberB = b.episode[1] if b.episode else b.part
    return bool(numberA and numberB and numberA != numberB)


def handScore(f):
    cosine, short = f["cosine"], f["short"]
    score = cosine
    if f["noDesc"] and f["nameUnique"]:
        # only one has a description, so the names are all there is to
        # compare; not a title merely contained in the other, as old
        # recordings may have their description in the title. If both have
        # none, or the name is shared by many recordings, the cosine of
        # titles and short texts stays: different episodes of the same name
        # (old children's programmes) would otherwise be duplicates
        label = f["label"] or 0.0
        score = label * (0.3 + 0.7 * label)
    elif short is not None:
        score = (0.75 * cosine + 0.25 * short) * (0.3 + 0.7 * short)
    if f["titles"] and f["title"] < 0.2 and cosine < 0.5:
        score *= 0.6
    if f["sequel"]:
        score *= 0.35
    if f["part"]:
        score *= 0.35
    if f["yearDiff"] and cosine < 0.7:
        score *= 0.3
    return score


def jaccard(a, b):
    return len(a & b) / len(a | b) if a and b else 0.0


def printGroups(recordings, index, pattern, threshold):
    parent = {}

    def find(i):
        while parent.setdefault(i, i) != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    inFolder = [i for i, r in enumerate(recordings) if pattern.search(r.folder)]
    for i in inFolder:
        find(i)
        for score, _, _, _, j in index.candidates(i, 20):
            if score >= threshold:
                parent[find(j)] = find(i)
    groups = defaultdict(list)
    for i in parent:
        groups[find(i)].append(i)
    groups = [g for g in groups.values() if len(g) > 1]
    groups.sort(key=lambda g: max(recordings[i].date for i in g), reverse=True)
    members = sum(len(g) for g in groups)
    print("{} recordings in the folders, {} groups with {} recordings".format(len(inFolder), len(groups), members))
    for g in groups:
        g.sort(key=lambda i: recordings[i].date)
        first = recordings[g[0]]
        print()
        print("-- " + (first.short or first.title)[:70])
        for i in g:
            print("   " + recordings[i].label())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("dataDir", type=Path)
    parser.add_argument("pattern")
    parser.add_argument("-n", type=int, default=8)
    parser.add_argument("--groups", action="store_true",
                        help="group the duplicates of every recording in folders matching PATTERN")
    parser.add_argument("--threshold", type=float, default=0.35)
    args = parser.parse_args()
    recordings = load(args.dataDir)
    index = Index(recordings)
    print("{} recordings, {} terms, df limit {}".format(len(recordings), len(index.df), index.maxDf))
    pattern = re.compile(args.pattern, re.IGNORECASE)
    if args.groups:
        printGroups(recordings, index, pattern, args.threshold)
        return
    for i, r in enumerate(recordings):
        if not pattern.search(r.folder + "/" + r.name):
            continue
        print()
        print("== " + r.label())
        print("   " + (r.short or "") + " | " + ", ".join(index.significant(i, 8)))
        for score, cosine, title, short, j in index.candidates(i, args.n):
            print("   {:.2f} (cos {:.2f} title {:.2f} short {})  {}".format(
                score, cosine, title, "-" if short is None else "{:.2f}".format(short),
                recordings[j].label()))
            if recordings[j].short:
                print("        " + recordings[j].short)


if __name__ == "__main__":
    main()
