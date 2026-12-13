from pathlib import Path
from collections import Counter,defaultdict
import sys
def canon(path,native):
    rate=480 if "--ma3" in sys.argv else 441
    time=0
    d=defaultdict(list)
    for l in Path(path).read_text().splitlines():
        words=l.split()
        if not native:
            time=int(words.pop(0))
        op,j=map(int,words[:2])
        vals=words[2:]
        if native:
            if op==0:time+=j;continue
            if op==1:
                op={255:9,0:0,1:1}[int(vals[0])]
                vals=[]
            if op==5:
                if vals[2]!='65536':d[j].append(((time*10+rate//2)//rate,7,vals[2]))
                vals=vals[:2]
        if op==7 and vals==['65536']:continue
        d[j].append(((time*10+rate//2)//rate if native else time,op,*vals))
    return d
a=canon(sys.argv[1],False)
b=canon(sys.argv[2],True)
for j in a:

    if a[j]!=b[j]:
        diff=(Counter(a[j])-Counter(b[j]),Counter(b[j])-Counter(a[j]))
        print(j,len(a[j]),len(b[j]),'missing/extra',*[sum(e.values()) for e in diff])
        for x in diff:print(str(list(x)[:3])[:220])
print('checked',sum(map(len,a.values())))
assert a==b
