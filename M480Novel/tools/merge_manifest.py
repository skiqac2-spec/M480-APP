#!/usr/bin/env python3
"""M480Novel/files_fragment.in 을 downloads/files.in 의 @M480Novel 묶음으로 넣기 (있으면 교체, 없으면 맨 앞)"""
import os
here = os.path.dirname(os.path.abspath(__file__))
fin = os.path.join(here, "..", "..", "downloads", "files.in")
frag = open(os.path.join(here, "..", "files_fragment.in"), encoding="utf-8").read().rstrip("\n").split("\n")
lines = open(fin, encoding="utf-8").read().rstrip("\n").split("\n")
out, skip, done = [], False, False
for l in lines:
    if l.startswith("@"):
        skip = l.split("\t")[0] == "@M480Novel"
        if skip and not done: out += frag; done = True
        if skip: continue
    elif skip:
        continue
    out.append(l)
if not done:
    i = next((k for k, l in enumerate(out) if l.startswith("@")), len(out))
    out[i:i] = frag
open(fin, "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")
print("files.in merged")
