import re,sys,collections
t=open(sys.argv[1],errors='replace').read(); t=t[t.index('Linker script and memory map'):]
A=collections.Counter();O=collections.Counter();sec=None
for l in t.split('\n'):
    m=re.match(r'^(\.\S+)',l)
    if m: sec=m[1]
    if not sec or not re.match(r'\.(flash\.(text|rodata|appdesc)|iram0\.text|dram0\.data|eh_frame|flash\.rodata\S*)',sec): continue
    m=re.search(r'0x[0-9a-f]+\s+0x([0-9a-f]+)\s+(\S.*)$',l)
    if not m or not re.search(r'\.(o|obj|a\(.*\))$',m[2]): continue
    f=m[2]; n=int(m[1],16); a=re.search(r'([^/]+)\.a[(:]',f); a=a[1] if a else 'app:'+f.split('/')[-1]
    A[a]+=n
print(sum(A.values()))
for k,v in A.most_common(34): print(v,k)
