# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
import re,os,sys,json
S="/private/tmp/claude-501/s/170785272190/scratchpad"
def strlits(body):
    return set(m.encode().decode("unicode_escape",errors="ignore") if False else m for m in re.findall(r'"((?:[^"\\\n]|\\.)*)"',body))
def unesc(s):
    return s.replace("\\n","\n").replace("\\t","\t").replace('\\"','"').replace("\\\\","\\")
repo={}
for tree in ["protoHack/src/root"]:
    for fn in sorted(os.listdir(f"{S}/{tree}")):
        if not fn.endswith(".c"): continue
        txt=open(f"{S}/{tree}/{fn}",errors="replace").read()
        # split on col-0 function headers
        parts=re.split(r"\n(?=[A-Za-z_][\w \*]*\b(\w+)\s*\([^;{]*\)\s*(?:\n[^\n;{]*;)*\s*\n?\{)",txt)
        for m in re.finditer(r"(?m)^(?:[A-Za-z_][\w \*]*?)\b(\w+)\s*\(([^;{)]*)\)[^;{]*\n\{",txt):
            name=m.group(1); st=m.end()
            en=txt.find("\n}\n",st)
            body=txt[st:en if en>0 else st]
            repo[f"{fn}:{name}"]=set(unesc(s) for s in re.findall(r'"((?:[^"\\\n]|\\.)*)"',body) if len(unesc(s).strip())>=4)
exe={};cur=None
for l in open(f"{S}/out/functions2.txt"):
    m=re.match(r"== (\S+) size=(\d+)",l)
    if m: cur=m[1]; exe[cur]=dict(size=int(m[2]),strs=set())
    elif cur and l.startswith('   "'): exe[cur]["strs"].add(unesc(l.strip()[1:-1]))
res=[]
for e,d in exe.items():
    if not d["strs"]: continue
    best=[]
    for r,s in repo.items():
        if not s: continue
        # exact string, or exe string is a tail-suffix of a repo string
        hit=sum(1 for x in d["strs"] if any(x==y or (len(x)>=6 and y.endswith(x)) for y in s))
        if hit: best.append((hit,r,len(s)))
    best.sort(reverse=True)
    res.append((e,d["size"],len(d["strs"]),best[:2]))
json.dump(res,open(f"{S}/out/match.json","w"),indent=1)
matched=[r for r in res if r[3]]
print("exe functions with strings:",len(res)," with repo match:",len(matched))
for e,sz,n,b in res:
    print(f"{e:8} sz={sz:5} strs={n:2}  ", " | ".join(f"{h}/{n} {r} ({t})" for h,r,t in b) if b else "** NO MATCH **")
