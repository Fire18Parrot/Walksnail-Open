import re,sys
src=open(sys.argv[2] if len(sys.argv)>2 else 'main.c').read()
rows=re.findall(r'^\s*\{("[^}]*")\},',src,re.M)
tbl=[re.findall(r'"([^"]*)"',r) for r in rows if r.count('"')>=14]
words=[int(x,16) for x in sys.argv[1].split()[1::2]]
for pad,funcs in enumerate(tbl[:140]):
    w=words[pad//3]; f=(w>>(pad%3*10))&7
    name=funcs[f] if f<len(funcs) else '?'
    alt=[x for x in funcs if x.startswith(('MON_OUT','BB_','TRACE','ATE','TEST'))]
    if alt or 'BB' in name: print(f"pad {pad:3d} func{f} = {name or '<none>'}   (options: {', '.join(funcs[:7])})")
print(len(tbl),'pads in table')
