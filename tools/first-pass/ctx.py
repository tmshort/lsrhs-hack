# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
import re,sys,collections
txt=open("decomp.c").read()
chunks=re.split(r"/\* ---- (\S+) @ [^ ]+ ---- \*/",txt)
ctx=collections.defaultdict(list)
for i in range(1,len(chunks),2):
    fn=chunks[i].replace("FUN_1000_","f"); 
    for ln in chunks[i+1].split("\n"):
        for m in re.finditer(r"0x(4[0-9a-f]{3}|3[4-9a-f][0-9a-f]{2})\b|DAT_1f84_(4[0-9a-f]{3})",ln):
            a=int(m.group(1) or m.group(2),16)
            s=ln.strip().replace("(undefined2 *)","").replace("*(undefined2 *)","*").replace("*(int *)","*")
            ctx[a].append((fn,s[:110]))
lo,hi=int(sys.argv[1],16),int(sys.argv[2],16)
for a in sorted(ctx):
    if lo<=a<hi:
        seen=set();out=[]
        for fn,s in ctx[a]:
            if s in seen: continue
            seen.add(s); out.append(f"   {fn}: {s}")
            if len(out)>=int(sys.argv[3]): break
        print("%04x (%d refs)"%(a,len(ctx[a]))); print("\n".join(out))
