from pathlib import Path
import re,struct,mmap,hashlib,json,collections
p=Path(__file__).resolve().parent
base=p.parent/'usage-miss-pilot-t128-batched'
raw=p.parent/'usage-ordered-trace-capacity'/'qa-capacity-20261225'/'raw-evidence'/'CKPE-Usage-OrderedTrace.bin'
def sha(f):return hashlib.sha256(f.read_bytes()).hexdigest().upper()
assert sha(base/'pilot-plan.hpp')=='6F88B967F9A75F9CBFB74E6B6CD34E433BCF23CDD27DFD84B13FB813C2C602A9'
assert sha(base/'cohort.hpp')=='1992FA1B88BA8C71AA3B8620A59C61F40DB7B36587D1E4712D2AB0F0C24B8AB3'
assert sha(raw)=='BC8B82E83B1AE1CDEA50FCFCE7F1192D8F6658FC3389EE2D152A5D2555E39ECC'
def rows(s):return [tuple(map(int,v.split(','))) for v in re.findall(r'\{([0-9,]+)\}',s)]
cohort={v[1]:v for v in rows((base/'cohort.hpp').read_text())}
old=rows((base/'pilot-plan.hpp').read_text().split('PilotEvents[]=')[1])
H=struct.Struct('<8s14I7Q');E=struct.Struct('<QIIIHH');D=struct.Struct('<IIII')
ctors={};st={g:set() for g in cohort};allhits=collections.Counter();allmiss=collections.Counter();h128=collections.Counter();m128=collections.Counter();threshold={};stoprows={};actual=[];pre=0;outside=0;first=False;closed=False
with raw.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as b:
 h=H.unpack_from(b);n,o,k,c=h[5:9];assert (n,o,k,c)==(1293607,39063,1260563,194);ko=H.size+n*E.size+o*D.size
 for i in range(n):
  ticks,g,key,opt,flags,ep=E.unpack_from(b,H.size+i*E.size);op=flags&255;ix=i+1
  if op==3 and ep==1:first=True
  if op==4 and ep==1:closed=True;stoprows={g:len(v) for g,v in st.items()}
  if g not in cohort:continue
  if op==10:assert g not in ctors;ctors[g]=ix;continue
  assert op==5 and g in ctors and (flags>>8)&3==1 and flags&(1<<11) and key
  if not first:pre+=1
  if closed:outside+=1;continue
  assert ep==1;v=st[g];hit=key in v;size=len(v);(allhits if hit else allmiss)[g]+=1
  if size>=128:
   threshold.setdefault(g,ix);(h128 if hit else m128)[g]+=1
   if not hit:
    kd=D.unpack_from(b,ko+(key-1)*D.size);od=D.unpack_from(b,ko+(opt-1)*D.size) if opt else (0,0,0,0)
    assert kd[3]==0x10002 and (not opt or od[3]==0x20002)
    actual.append((ix,g,key,opt,size,*kd[:3],*od[:3]))
  if not hit:v.add(key)
assert actual==old and len(actual)==89181 and pre==0 and outside==686 and len(ctors)==len(threshold)==len(stoprows)==504
assert sum(allhits.values())==328250 and sum(allmiss.values())==153693 and sum(h128.values())==157250 and sum(m128.values())==89181
assert all(threshold[g]==cohort[g][0] and h128[g]==cohort[g][7] and m128[g]==cohort[g][8] for g in cohort)
order=sorted(cohort,key=ctors.__getitem__);pos={g:i for i,g in enumerate(order)}
owners=[(ctors[g],threshold[g],cohort[g][2],cohort[g][3],cohort[g][4],allhits[g],allmiss[g],h128[g],m128[g],stoprows[g]) for g in order]
events=[(ev[0],pos[ev[1]],ev[4],*ev[5:]) for ev in actual]
h=14695981039346656037
for e in events:
 owner=owners[e[1]]
 for w in (e[0],owner[0],owner[2],owner[3],owner[4],*e[2:]):
  for byte in w.to_bytes(8,'little'):h=((h^byte)*1099511628211)&0xffffffffffffffff
lines=['#pragma once','#include "stream.hpp"','inline constexpr lean::OwnerPlan Owners[]={']+[' {'+','.join(map(str,v))+'},' for v in owners]+['};','inline constexpr lean::EventPlan Events[]={']+[' {'+','.join(map(str,v))+'},' for v in events]+['};',f'inline constexpr std::uint64_t ExpectedDigest=0x{h:016x}ULL;']
(p/'lean-plan.hpp').write_text('\n'.join(lines)+'\n',encoding='ascii',newline='')
result={'owners':len(owners),'exact_misses':len(events),'old_all_fields_equal':True,'new_live_semantic_digest':format(h,'016x'),'record_adds':sum(allhits.values())+sum(allmiss.values()),'record_rows':sum(stoprows.values()),'outside_native_only':outside,'plan_sha256':sha(p/'lean-plan.hpp')}
(p/'lean-plan-manifest.json').write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8',newline='');print(json.dumps(result))