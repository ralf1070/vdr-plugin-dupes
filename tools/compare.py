#!/usr/bin/env python3
"""Compare candidate lists of the prototype (emit.py) and the plugin (rig.sh).

Usage: compare.py PROTOTYPE_OUTPUT PLUGIN_OUTPUT

Candidates with equal scores may come in a different order (the prototype
reads the recordings in archive order, VDR in scan order), so a list counts
as identical if the scores agree and the candidates above the last score
are the same.
"""

import sys


def read(name):
    blocks, current = {}, None
    for line in open(name, encoding="utf-8", errors="surrogateescape"):
        line = line.rstrip("\n")
        if line.startswith("== "):
            current = blocks.setdefault(line[3:], [])
        elif current is not None and line[:1].isdigit() and " " in line:
            score, cosine, label, path = line.split(" ", 3)
            current.append((float(score), float(cosine), label, path))
    return blocks


def main():
    a, b = read(sys.argv[1]), read(sys.argv[2])
    same = diff = 0
    for path in a:
        la, lb = a[path], b.get(path, [])
        ok = len(la) == len(lb) and all(abs(x[0] - y[0]) < 0.002 for x, y in zip(la, lb))
        if ok and la:
            last = la[-1][0]
            ok = {x[3] for x in la if x[0] > last + 0.001} == {x[3] for x in lb if x[0] > last + 0.001}
        if ok:
            same += 1
            continue
        diff += 1
        print("==", path)
        for x, y in zip(la + [None] * 5, lb + [None] * 5):
            if x is None and y is None:
                break
            print("  py ", x and "{:.3f} {:.3f} {} {}".format(x[0], x[1], x[2], x[3][-70:]))
            print("  c++", y and "{:.3f} {:.3f} {} {}".format(y[0], y[1], y[2], y[3][-70:]))
    print("{} identical, {} different (of {})".format(same, diff, len(a)))


if __name__ == "__main__":
    main()
