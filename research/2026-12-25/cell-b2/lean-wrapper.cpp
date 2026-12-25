#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cstdint>
#include <cstddef>
#include <type_traits>
#include <optional>
#include "experiment.hpp"
#include "fast-index.hpp"
#include "lean-plan.hpp"
#include "binding-guard.hpp"
#include "allocator-signatures.hpp"
#include "signature-batch.hpp"
static_assert(std::size(Owners)==504&&std::size(Events)==89181);
#include <algorithm>
#include <vector>

namespace {
using usage::Addr;
using U64=std::uint64_t;
using Load=bool(*)(void*,bool);
using Add=void(*)(void*,void*,void*);
using Clear=void(*)(void*);
using Copy=void(*)(void*,void*);
using Records=bool(*)(void*,void*,bool);
using Lookup=void*(*)(std::uint32_t);
using Ctor=void*(*)(void*);
using Dtor=void(*)(void*);
using Detour=Addr(*)(Addr,Addr);
struct VersionData {
 std::uint32_t DataVersion,PluginVersion;
 char Name[256],Author[256];
 std::uint8_t Game;
 U64 CommLibVersionRequired,CompatibleVersions[16];
 std::uint32_t Flags;
 std::uint8_t Reserved[512];
};
struct Interface {
 U64 CKPEVersion,CKPECommonVersion,CKPEGameLibraryVersion,RuntimeVersion;
 void* (*QueryInterface)(std::uint32_t);
 std::uint32_t (*GetPluginHandle)();
};
static_assert(sizeof(VersionData)==1184 && offsetof(VersionData,Game)==520 && offsetof(VersionData,CompatibleVersions)==536);
static_assert(sizeof(Interface)==48 && sizeof(void*)==8);
constexpr U64 pack(unsigned a,unsigned b,unsigned c,unsigned d){return (U64(a)<<48)|(U64(b)<<32)|(U64(c)<<16)|d;}
bool version(const Interface* x) noexcept {
 return x&&x->RuntimeVersion==pack(1,11,246,0)&&x->CKPEGameLibraryVersion==pack(0,6,783,0)&&x->CKPEVersion==pack(0,6,267,0)&&x->CKPECommonVersion==pack(0,6,1183,0);
}
struct Reader {
 bool operator()(Addr a,void* out,std::size_t n) noexcept {
  SIZE_T got=0;
  return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(a),out,n,&got)&&got==n;
 }
};
using Shadow=usage::Shadow<Reader>;
struct ErrorState {
 DWORD last=GetLastError();int crt=errno;
 void restore() const noexcept {errno=crt;SetLastError(last);}
};
struct ExitError {
 ErrorState state{};bool armed=false;
 void capture()noexcept {state=ErrorState{};armed=true;}
 ~ExitError()noexcept{if(armed)state.restore();}
};
Reader reader;
Load origLoad{};
Records origRecords{};
Lookup lookupForm{};
Add origAdd{},origRemove{};
Clear origClear{};
Copy origCopy{};
Ctor origCtor{};Dtor origDtor{};
std::atomic<bool> enabled{},poison{},pilot_load_used{};
bool pilot_opt_in{};
DWORD static_page_size{};
std::atomic<unsigned> phase{};
std::atomic<DWORD> owner{};
std::atomic<U64> foreign{},reentrant{};
std::vector<experiment::Plan> selected;
Addr image_base{},image_end{},rdata_begin{},rdata_end{};
using Binding=lean::Binding;
struct ModuleLease {
 HMODULE fall{},common{};
 bool matches(const Binding& b)const noexcept{return b.ready()&&fall&&common&&reinterpret_cast<Addr>(fall)==b.fall&&reinterpret_cast<Addr>(common)==b.common;}
 bool acquire(const Binding& b)noexcept{
  if(fall||common)return matches(b);
  if(!b.ready())return false;
  HMODULE f{},c{};
  if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,reinterpret_cast<LPCWSTR>(b.fall+0x3ce70),&f))return false;
  if(reinterpret_cast<Addr>(f)!=b.fall){FreeLibrary(f);return false;}
  if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,reinterpret_cast<LPCWSTR>(b.common+0x50ed0),&c)){FreeLibrary(f);return false;}
  if(reinterpret_cast<Addr>(c)!=b.common){FreeLibrary(c);FreeLibrary(f);return false;}
  fall=f;common=c;return true;
 }
 bool release()noexcept{bool ok=true;if(common){ok=FreeLibrary(common)!=0&&ok;common=nullptr;}if(fall){ok=FreeLibrary(fall)!=0&&ok;fall=nullptr;}return ok;}
 ~ModuleLease()noexcept{release();}
};
struct Session {
 experiment::Census<Reader> census;
 Shadow proof;
 perf::Index<Reader> fast;
 std::unordered_map<Addr,experiment::Owner*> registry;
 std::optional<lean::Stream<Reader>> stream;
 Binding binding{};ModuleLease lease;bool phase_valid=true,stream_final=false,lease_acquired=false,lease_released=false;
 U64 phase_checks{},phase_fails{},phase_ticks{},seal_ticks{};
 U64 candidates{},record_candidates{},outside_candidates{},events{},record_runs{};
 Addr record_last{};std::size_t schedule_next{};
 U64 schedule_bad{},schedule_timed{},schedule_ticks{},bad_timing{},pilot_pre_ticks{},pilot_post_ticks{},guard_calls{};
 U64 non_due_seen{},non_due_sampled{},non_due_pre_ticks{},non_due_post_ticks{};
 U64 ctors{},dtors{},samples{},sample_verified{},proof_ticks{};
 U64 record_number{},record_calls{},record_ticks{},record_fail{},other_adds{},removes{},clears{},copies{},selected_calls{},redirected{};
 explicit Session():census(reader,{},image_base,image_end,rdata_begin,rdata_end),proof(reader,usage::Limits{16,262144,16384,4000000,0,1,1,0}),fast(reader){registry.reserve(30000);if(pilot_opt_in)stream.emplace(reader,Owners,Events,ExpectedDigest);}
};
Session* current{};
thread_local unsigned depth{},recordsDepth{};
thread_local Addr copyHead{},lifeHead{};
wchar_t logPath[MAX_PATH]{},snapshotPath[MAX_PATH]{},tempPath[MAX_PATH]{},baselinePath[MAX_PATH]{},planPath[MAX_PATH]{},verifyPath[MAX_PATH]{},aPath[MAX_PATH]{};
U64 freq=0;
U64 now() noexcept {LARGE_INTEGER q{};return QueryPerformanceCounter(&q)&&q.QuadPart>0?U64(q.QuadPart):0;}
U64 delta(U64 a,U64 b) noexcept {return b>=a?b-a:0;}
double ms(U64 t)noexcept{return freq?1000.*double(t)/double(freq):0.;}
void log(const char* line) noexcept {
 if(!logPath[0])return;
 HANDLE h=CreateFileW(logPath,FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(h==INVALID_HANDLE_VALUE)return;
 DWORD w=0;WriteFile(h,line,DWORD(std::strlen(line)),&w,nullptr);CloseHandle(h);
}
bool exists(const wchar_t* p)noexcept{DWORD a=GetFileAttributesW(p);return a!=INVALID_FILE_ATTRIBUTES&&!(a&FILE_ATTRIBUTE_DIRECTORY);}
bool compare_files(const wchar_t* a,const wchar_t* b)noexcept{
 FILE* x=_wfopen(a,L"rb"),*y=_wfopen(b,L"rb");
 if(!x||!y){if(x)std::fclose(x);if(y)std::fclose(y);return false;}
 std::array<unsigned char,32768> p{},q{};bool same=true;
 for(;;){
  auto m=std::fread(p.data(),1,p.size(),x),n=std::fread(q.data(),1,q.size(),y);
  if(m!=n||std::memcmp(p.data(),q.data(),m)){same=false;break;}
  if(m<p.size()){same=!std::ferror(x)&&!std::ferror(y)&&std::feof(x)&&std::feof(y);break;}
 }
 std::fclose(x);std::fclose(y);return same;
}
bool read_plan()noexcept{
 FILE* f=_wfopen(planPath,L"rb");if(!f)return false;
 char line[256]{};
 std::vector<experiment::Plan> p;
 bool ok=std::fgets(line,sizeof line,f)&&std::strcmp(line,"usage-v3-plan-1\n")==0;
 try{
  while(ok&&std::fgets(line,sizeof line,f)){
   unsigned id=0,ty=0,ex=0;unsigned long long c=0,h=0;char junk=0;
   if(std::sscanf(line,"%x %u %x %llu %llx %c",&id,&ty,&ex,&c,&h,&junk)!=5||!id||!ty||ty>255||!ex||!c||p.size()>=8||
      std::any_of(p.begin(),p.end(),[&](auto x){return x.id==id;})){ok=false;break;}
   p.push_back({id,ty,ex,c,h});
  }
 }catch(...){ok=false;}
 ok=ok&&!std::ferror(f)&&!p.empty();std::fclose(f);
 constexpr experiment::Plan expected[]={{0x133850,36,0x3c9dbf8,5697,0x1b9093cf17f5ae9aull},{0x13384f,36,0x3c9dbf8,3543,0x579860aaa316d945ull},{0x13385c,36,0x3c9dbf8,2846,0x9e115c1adee58099ull}};
 if(ok){ok=p.size()==std::size(expected);for(std::size_t i=0;ok&&i<p.size();++i){auto a=p[i],b=expected[i];ok=a.id==b.id&&a.type==b.type&&a.exact==b.exact&&a.records==b.records&&a.sequence==b.sequence;}}
 if(ok)selected=std::move(p);
 return ok;
}
bool snapshot(Session& s)noexcept{
 if(!lookupForm)return false;
 FILE* f=_wfopen(tempPath,L"wb");if(!f)return false;
 bool a=std::fputs("kind\towner_id\towner_type\towner_rtti\tordinal\thas_data\tcell_id\tcell_type\tcell_rtti\tref_id\tref_type\tref_rtti\tcount\n",f)>=0;
 if(a)a=s.census.snapshot([](std::uint32_t id){return reinterpret_cast<Addr>(lookupForm(id));},
  [&](char kind,std::uint32_t id,unsigned ty,std::uint32_t exact,U64 idx,unsigned has,std::uint32_t key,unsigned kt,std::uint32_t kx,std::uint32_t ref,unsigned rt,std::uint32_t rx,std::uint32_t count){
   return std::fprintf(f,"%c\t%08x\t%u\t%08x\t%llu\t%u\t%08x\t%u\t%08x\t%08x\t%u\t%08x\t%u\n",kind,id,ty,exact,(unsigned long long)idx,has,key,kt,kx,ref,rt,rx,count)>0;
  });
 if(a&&poison.load(std::memory_order_acquire))a=false;
 if(a)a=std::fprintf(f,"complete\t%llu\t%llu\n",(unsigned long long)s.census.stats.owners,(unsigned long long)s.census.stats.rows)>0;
 if(std::fclose(f)!=0)a=false;
 return a&&MoveFileExW(tempPath,snapshotPath,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
const experiment::Plan* plan_for(const experiment::Owner* o)noexcept{
 if(!o)return nullptr;
 for(const auto& p:selected)if(p.id==o->form.id)return &p;
 return nullptr;
}
Session* get_session()noexcept {
 if(!enabled.load(std::memory_order_acquire))return nullptr;
 auto p=phase.load(std::memory_order_acquire);
 if(p==0||p==3)return nullptr;
 if(p==4){foreign.fetch_add(1,std::memory_order_acq_rel);poison.store(true,std::memory_order_release);return nullptr;}
 if(p==1||owner.load(std::memory_order_acquire)!=GetCurrentThreadId()){
  foreign.fetch_add(1,std::memory_order_acq_rel);poison.store(true,std::memory_order_release);return nullptr;
 }
 return current;
}
struct Depth{Depth()noexcept{++depth;}~Depth()noexcept{--depth;}};
struct RecordDepth{RecordDepth()noexcept{++recordsDepth;}~RecordDepth()noexcept{--recordsDepth;}};
struct CopyScope{
 Addr previous=copyHead;
 explicit CopyScope(Addr h)noexcept{copyHead=h;}
 ~CopyScope()noexcept{copyHead=previous;}
};
void mark_reentry()noexcept{reentrant.fetch_add(1,std::memory_order_relaxed);poison.store(true,std::memory_order_release);}
void disable(Session& s,experiment::Failure why)noexcept{
 s.census.fail(why);s.proof.stop();s.fast.stop();if(s.stream)s.stream->stop(lean::Failure::Poison);
}
lean::Identity ident(const experiment::Form& f)noexcept{return {f.id,f.exact,f.type};}
Binding static_boundary()noexcept;
lean::GuardState dynamic_guard(const Binding&,const ModuleLease&)noexcept;
void boundary(Session& s)noexcept{
 const U64 q=now();const auto b=static_boundary();++s.phase_checks;
 if(!b.ready()||(s.binding.ready()&&(b!=s.binding||!s.lease.matches(b)))){++s.phase_fails;s.phase_valid=false;if(s.stream)s.stream->stop(lean::Failure::Guard);}
 else if(!s.binding.ready()){if(s.phase_valid&&s.lease.acquire(b)){s.binding=b;s.lease_acquired=true;}else{++s.phase_fails;s.phase_valid=false;if(s.stream)s.stream->stop(lean::Failure::Guard);}}
 const auto z=now();if(!q||z<q)++s.bad_timing;else s.phase_ticks+=delta(q,z);
}
void mark_event(Session& s)noexcept{if(++s.events>1293607){++s.schedule_bad;if(s.stream)s.stream->stop(lean::Failure::Order);}}
void invalidate(Session& s,Addr h,Addr key=0,Addr source=0)noexcept{
 s.proof.invalidate(h);s.fast.invalidate(h);s.registry.erase(h);
 if(source)s.registry.erase(source);
 if(s.stream)s.stream->mutation(h,key,source);
}
experiment::Owner* registered(Session& s,Addr h)noexcept{
 if(!s.census.good())return nullptr;
 try{auto q=s.registry.find(h);if(q!=s.registry.end())return q->second;
  auto* x=s.census.register_owner(h);if(!x||s.registry.size()>=65536){disable(s,experiment::Failure::BadForm);return nullptr;}
  s.registry.emplace(h,x);return x;
 }catch(...){disable(s,experiment::Failure::OwnerLimit);return nullptr;}
}
bool ordinary(Addr opt,const experiment::Form& ref)noexcept{
 if(!opt)return true;
 if(!ref.id||!ref.exact||!ref.type)return false;
 Addr entry=ref.entry;if((ref.flags&0x4000u)||!entry)return true;
 for(unsigned i=0;i<32;++i){if(!entry||entry>std::numeric_limits<Addr>::max()-0x18)return false;std::uint32_t f{};
  if(!reader(entry+8,&f,sizeof f))return false;
  if(!(f&0x4000u)){std::uint8_t c{};return reader(entry+0x18,&c,sizeof c)&&!c;}
  Addr next{};if(!reader(entry+0x10,&next,sizeof next)||next==entry)return false;entry=next;
 }
 return false;
}
void add_common(void* h,void* key,void* opt,bool candidate){
 ExitError exit{};ErrorState entry{};Session* s=get_session();
 if(s&&depth){mark_reentry();s=nullptr;}
 if(!s){entry.restore();origAdd(h,key,opt);return;}
 Depth guard{};const Addr hd=reinterpret_cast<Addr>(h),k=reinterpret_cast<Addr>(key),o=reinterpret_cast<Addr>(opt);
 const bool in_records=recordsDepth==1;
 const auto ep=in_records?std::uint32_t(s->record_number):0u;const auto ordinal=std::uint32_t(s->events+1);
 experiment::Owner* info=nullptr;
 if(candidate){++s->candidates;if(in_records)++s->record_candidates;else ++s->outside_candidates;info=registered(*s,hd);
  if(ep==1&&s->record_last!=k){++s->record_runs;s->record_last=k;}}
 else{++s->other_adds;invalidate(*s,hd,k);}
 if(poison.load(std::memory_order_acquire)){s->proof.stop();s->fast.stop();if(s->stream)s->stream->stop(lean::Failure::Poison);}
 const auto* p=in_records?plan_for(info):nullptr;
 usage::Ticket sample{};bool selected_here=false,sampled=false;

 if(p){selected_here=true;++s->selected_calls;experiment::Observed observed{};
  info=s->census.observe(hd,k,o,s->record_number,&observed);
  if(!info||!observed.valid||info->form.type!=p->type||info->form.exact!=p->exact||info->unstable||info->records>p->records||s->record_number>3||s->fast.failed()||s->proof.stopped()||!s->census.good()){
   if(info){++info->unknown;}disable(*s,experiment::Failure::SelectedMismatch);
  }else{const auto path=s->fast.classify(o);
   if(path==usage::Path::Special){++info->special;invalidate(*s,hd,k);}
   else if(path!=usage::Path::Ordinary){++info->unknown;disable(*s,experiment::Failure::SelectedMismatch);}
   else{++info->ordinary;if(info->records==1||info->records%64==0||info->records==p->records){sampled=true;++s->samples;++info->sampled;U64 q=now();s->proof.clear_scope_cache();sample=s->proof.before(hd,k,o,true);
    if(!sample.valid){++info->mismatches;disable(*s,experiment::Failure::SelectedMismatch);}s->proof_ticks+=delta(q,now());}}
  }
 }
 if(s->schedule_next<std::size(Events)&&ordinal>Events[s->schedule_next].event){++s->schedule_bad;if(s->stream)s->stream->stop(lean::Failure::Order);}
 const bool due=s->schedule_next<std::size(Events)&&ordinal==Events[s->schedule_next].event;
 if(due){auto& want=Owners[Events[s->schedule_next].owner];if(!candidate||ep!=1||!info||ident(info->form)!=lean::Identity{want.id,want.exact,want.type}){++s->schedule_bad;if(s->stream)s->stream->stop(lean::Failure::Order);}}
 lean::Ticket ticket{};lean::GuardState before{};Addr actual=hd;
 const bool non_due_active=s->stream&&!s->stream->closed()&&candidate&&!due;
 const bool sample_non_due=non_due_active&&((++s->non_due_seen-1)%256==0);
 const U64 pre_start=(due&&s->stream)||sample_non_due?now():0;
 if(s->stream&&!s->stream->closed()&&candidate){
  auto& stream=*s->stream;
  if(!s->phase_valid||!s->census.good()||poison.load(std::memory_order_acquire))stream.stop(lean::Failure::Poison);
  stream.cell(k,[&](Addr x,lean::Identity& id)noexcept{experiment::Form f{};if(!s->census.read_form(x,f,experiment::Kind::Cell))return false;id=ident(f);return id.ready();});
  if(stream.tracked(hd)||stream.due(ordinal)){
   const auto oi=info?ident(info->form):lean::Identity{};const auto ki=stream.current_identity();
   if(!due)ticket=stream.original(ordinal,ep,hd,k,oi,ki);
   else{experiment::Form f{},ref{},cell{};
    const bool ok=info&&(!o||s->census.read_form(o,ref,experiment::Kind::Reference))&&hd>=0x30&&s->census.read_form(hd-0x30,f,experiment::Kind::Owner)&&s->census.read_form(k,cell,experiment::Kind::Cell)&&experiment::same_form(info->form,f);
    ticket=stream.before(ordinal,ep,hd,k,ok?ident(f):lean::Identity{},ok?ident(cell):lean::Identity{},ident(ref),ok&&ordinary(o,ref));
   }
   if(ticket.fast){
    if(sampled&&(!sample.valid||sample.before.match||sample.before.rows.size()!=ticket.rows)){stream.stop(lean::Failure::Shape);}
    else if(!poison.load(std::memory_order_acquire)&&s->phase_valid&&s->census.good()){
     ++s->guard_calls;before=dynamic_guard(s->binding,s->lease);
     if(!before.ready())stream.stop(lean::Failure::Guard);
     else{const auto tail=stream.tail(ticket);
      if(!tail||tail==hd||(sampled&&sample.before.tail!=tail))stream.stop(lean::Failure::Shape);
      else if(!poison.load(std::memory_order_acquire)&&s->phase_valid&&s->census.good()&&stream.start(ticket))actual=tail;
      else stream.stop(lean::Failure::Poison);
     }
    }else stream.stop(lean::Failure::Poison);
   }
  }
 }
 if((due&&s->stream)||sample_non_due){const auto end=now();if(sample_non_due)++s->non_due_sampled;if(!pre_start||end<pre_start)++s->bad_timing;else if(sample_non_due)s->non_due_pre_ticks+=delta(pre_start,end);else s->pilot_pre_ticks+=delta(pre_start,end);}
 const U64 t1=due?now():0;entry.restore();origAdd(reinterpret_cast<void*>(actual),key,opt);exit.capture();const U64 t2=due?now():0;
 if(due){++s->schedule_next;++s->schedule_timed;if(!t1||t2<t1)++s->bad_timing;else s->schedule_ticks+=delta(t1,t2);}
 const U64 post_start=(actual!=hd||sample_non_due)?now():0;
 if(s->stream&&ticket.valid){auto& stream=*s->stream;
  if(poison.load(std::memory_order_acquire)||!s->phase_valid||!s->census.good())stream.stop(lean::Failure::Poison);
  const bool model_ok=stream.after(ticket);
  if(actual!=hd){++s->redirected;if(info)++info->redirected;
   lean::GuardState after{};if(model_ok&&!stream.failed()&&!poison.load(std::memory_order_acquire)){++s->guard_calls;after=dynamic_guard(s->binding,s->lease);}
   stream.finish(ticket,model_ok&&after.ready()&&after==before&&!poison.load(std::memory_order_acquire)&&s->phase_valid&&s->census.good());
  }
 }
 if(actual!=hd||sample_non_due){const auto end=now();if(!post_start||end<post_start)++s->bad_timing;else if(sample_non_due)s->non_due_post_ticks+=delta(post_start,end);else s->pilot_post_ticks+=delta(post_start,end);}
 if(selected_here&&info){
  if(poison.load(std::memory_order_acquire)){++info->mismatches;disable(*s,experiment::Failure::Poison);}
  else if(sampled&&sample.valid&&!s->proof.stopped()){auto completed=s->proof.metrics.completed;U64 q=now();s->proof.after(sample);s->proof_ticks+=delta(q,now());
   if(s->proof.metrics.completed==completed+1){++s->sample_verified;++info->sample_verified;}
   else{++info->mismatches;disable(*s,experiment::Failure::SelectedMismatch);}}

 }
 mark_event(*s);
}
void add_target(void* h,void* k,void* o){add_common(h,k,o,true);}
void add_other(void* h,void* k,void* o){add_common(h,k,o,false);}
void remove_hook(void* h,void* k,void* o){
 ExitError exit{};ErrorState entry{};auto* s=get_session();if(s){++s->removes;if(depth)mark_reentry();invalidate(*s,reinterpret_cast<Addr>(h),reinterpret_cast<Addr>(k));}
 Depth guard{};entry.restore();origRemove(h,k,o);exit.capture();if(s)mark_event(*s);
}
void clear_hook(void* h){
 ExitError exit{};ErrorState entry{};auto* s=get_session();
 if(s){++s->clears;if(depth&&copyHead!=reinterpret_cast<Addr>(h)&&lifeHead!=reinterpret_cast<Addr>(h))mark_reentry();invalidate(*s,reinterpret_cast<Addr>(h));}
 Depth guard{};entry.restore();origClear(h);exit.capture();if(s)mark_event(*s);
}
void copy_hook(void* h,void* src){
 ExitError exit{};ErrorState entry{};auto* s=get_session();if(s){++s->copies;if(depth)mark_reentry();invalidate(*s,reinterpret_cast<Addr>(h),0,reinterpret_cast<Addr>(src));}
 CopyScope scope(reinterpret_cast<Addr>(h));Depth guard{};entry.restore();origCopy(h,src);exit.capture();if(s)mark_event(*s);
}
struct LifeScope{Addr previous=lifeHead;explicit LifeScope(Addr h)noexcept{lifeHead=h;}~LifeScope()noexcept{lifeHead=previous;}};
void* ctor_hook(void* h){
 ExitError exit{};ErrorState entry{};auto* s=get_session();if(s){++s->ctors;if(depth)mark_reentry();s->proof.invalidate(reinterpret_cast<Addr>(h));s->fast.invalidate(reinterpret_cast<Addr>(h));s->registry.erase(reinterpret_cast<Addr>(h));}
 Depth guard{};entry.restore();void* result=origCtor(h);exit.capture();if(s){mark_event(*s);if(s->stream)s->stream->ctor(std::uint32_t(s->events),reinterpret_cast<Addr>(h),result==h);}
 return result;
}
void dtor_hook(void* h){
 ExitError exit{};ErrorState entry{};auto* s=get_session();if(s){++s->dtors;if(depth)mark_reentry();invalidate(*s,reinterpret_cast<Addr>(h));}
 LifeScope scope(reinterpret_cast<Addr>(h));Depth guard{};entry.restore();origDtor(h);exit.capture();if(s)mark_event(*s);
}
bool records_hook(void* h,void* file,bool flag){
 ExitError exit{};ErrorState entry{};auto* s=get_session();if(s&&recordsDepth){mark_reentry();s=nullptr;}
 if(!s){entry.restore();return origRecords(h,file,flag);}
 RecordDepth guard{};++s->record_number;++s->record_calls;s->proof.clear_scope_cache();s->fast.clear();if(s->stream)s->stream->barrier();if(s->record_number==1)s->record_last=0;mark_event(*s);boundary(*s);
 U64 t=now();entry.restore();bool ok=origRecords(h,file,flag);exit.capture();const U64 end=now();s->record_ticks+=delta(t,end);if(!ok)++s->record_fail;
 if(!t||end<t||!ok||poison.load()){if(s->stream)s->stream->stop(lean::Failure::Poison);s->phase_valid=false;}
 mark_event(*s);if(s->record_number==1&&s->stream){const U64 q=now();s->stream_final=s->stream->end_record();s->seal_ticks+=delta(q,now());}boundary(*s);s->proof.clear_scope_cache();s->fast.clear();return ok;
}
struct Scope {explicit Scope(Session& s)noexcept{owner.store(GetCurrentThreadId(),std::memory_order_release);current=&s;}~Scope()noexcept{current=nullptr;owner.store(0,std::memory_order_release);phase.store(0,std::memory_order_release);}};
void publish_scope(U64 foreign0,U64 reentrant0)noexcept{phase.store(2,std::memory_order_release);if(foreign.load(std::memory_order_acquire)!=foreign0||reentrant.load(std::memory_order_acquire)!=reentrant0)poison.store(true,std::memory_order_release);}
void report(Session& s,U64 elapsed,U64 scope_elapsed,bool ok,U64 f0,U64 r0)noexcept{
 bool proof_ok=true;char out[1800]{};
 for(const auto& p:selected){auto* x=s.census.find(p.id);const bool check=x&&experiment::same_plan(p,*x)&&x->records==x->ordinary&&!x->special&&!x->unknown&&!x->mismatches&&x->sampled==x->sample_verified&&!x->index_verified&&x->redirected==[&](){if(!s.stream)return U64(0);for(const auto& op:Owners)if(op.id==p.id)return U64(op.misses128);return U64(0);}();
  proof_ok=proof_ok&&check;if(x){std::snprintf(out,sizeof out,"selected_v4 owner=%08x records=%llu expected=%llu sequence=%016llx expected_sequence=%016llx ordinary=%llu sampled=%llu sample_verified=%llu mismatches=%llu ok=%u\n",x->form.id,(unsigned long long)x->records,(unsigned long long)p.records,(unsigned long long)x->sequence,(unsigned long long)p.sequence,(unsigned long long)x->ordinary,(unsigned long long)x->sampled,(unsigned long long)x->sample_verified,(unsigned long long)x->mismatches,unsigned(check));log(out);}}
 const auto& v=s.proof.metrics;const auto& m=s.census.stats;
 proof_ok=proof_ok&&s.samples==194&&s.sample_verified==194&&v.completed==194&&!v.mismatch&&!v.post_mismatch&&!v.read_fail&&!v.budget_fail&&!v.exceptions&&!s.proof.fatal()&&!s.fast.failed();
 const U64 q=now();const bool snap=ok&&s.census.good()&&snapshot(s);const U64 snapshot_ticks=delta(q,now());const bool same=snap&&compare_files(snapshotPath,baselinePath)&&compare_files(snapshotPath,aPath);
 const bool counts=s.candidates==1254497&&s.record_candidates==1219593&&s.outside_candidates==34904&&s.events==1293607&&s.record_calls==3&&!s.record_fail&&s.record_runs==6026&&s.other_adds==1&&s.removes==1&&s.clears==37&&!s.copies&&s.ctors==39026&&s.dtors==37&&m.owners==23469&&m.rows==422436&&!m.temporary_owner&&!m.unresolved&&!m.pointer_changes&&!m.id_conflicts&&s.schedule_next==std::size(Events)&&s.schedule_timed==std::size(Events)&&!s.schedule_bad;
 const bool stream_ok=s.stream? s.stream_final&&!s.stream->failed()&&s.stream->stats.redirects==89181&&s.stream->stats.verified==89181&&s.stream->stats.digest==ExpectedDigest&&s.stream->stats.cells==6026&&s.stream->stats.ctors==504&&s.stream->stats.builds==501&&s.stream->stats.build_reads==128256&&s.stream->stats.reads==1022574&&s.stream->stats.deferred==392762&&s.stream->stats.native_only==3&&s.non_due_seen==1130409&&s.non_due_sampled==4416&&s.stream->stats.hits==328250&&s.stream->stats.misses==153693&&s.stream->stats.hits128==157250&&s.stream->stats.misses128==89181&&s.redirected==89181&&s.guard_calls==178362&&s.stream->stats.tail_checks==89181:!s.redirected&&!s.guard_calls&&!s.non_due_seen&&!s.non_due_sampled;
 phase.store(3,std::memory_order_release);const bool clean=foreign.load(std::memory_order_acquire)==f0&&reentrant.load(std::memory_order_acquire)==r0&&!poison.load(std::memory_order_acquire);
 const bool pass=ok&&snap&&same&&counts&&proof_ok&&stream_ok&&clean&&s.phase_valid&&s.phase_checks==8&&!s.phase_fails&&!s.bad_timing&&s.lease_acquired&&s.lease_released;
 std::snprintf(out,sizeof out,"lean_result mode=%s candidate_checks=%u load_ok=%u final_canonical=%u equal_v3_a=%u sample_oracle=%u counts_exact=%u phase_valid=%u phase_checks=%llu phase_fails=%llu lease_acquired=%u lease_released=%u foreign=%llu reentrant=%llu elapsed_ms=%.3f scope_elapsed_ms=%.3f record_ms=%.3f final_snapshot_ms=%.3f phase_guard_ms=%.3f record_seal_ms=%.3f owners=%llu rows=%llu candidates=%llu record_candidates=%llu events=%llu record_runs=%llu sample_verified=%llu schedule_timed=%llu schedule_bad=%llu schedule_native_ms=%.3f schedule_identity_verified=%u redirects=%llu dynamic_guard_calls=%llu pilot_due_pre_ms=%.3f pilot_redirect_post_ms=%.3f non_due_seen=%llu non_due_sampled=%llu non_due_pre_sample_ms=%.3f non_due_post_sample_ms=%.3f bad_timing=%llu raw_trace=0 full_event_proof=0\n",s.stream?"B-fast":"A-original",unsigned(pass),unsigned(ok),unsigned(snap),unsigned(same),unsigned(proof_ok),unsigned(counts),unsigned(s.phase_valid),(unsigned long long)s.phase_checks,(unsigned long long)s.phase_fails,unsigned(s.lease_acquired),unsigned(s.lease_released),(unsigned long long)(foreign.load()-f0),(unsigned long long)(reentrant.load()-r0),ms(elapsed),ms(scope_elapsed),ms(s.record_ticks),ms(snapshot_ticks),ms(s.phase_ticks),ms(s.seal_ticks),(unsigned long long)m.owners,(unsigned long long)m.rows,(unsigned long long)s.candidates,(unsigned long long)s.record_candidates,(unsigned long long)s.events,(unsigned long long)s.record_runs,(unsigned long long)s.sample_verified,(unsigned long long)s.schedule_timed,(unsigned long long)s.schedule_bad,ms(s.schedule_ticks),unsigned(s.stream&&stream_ok),(unsigned long long)s.redirected,(unsigned long long)s.guard_calls,ms(s.pilot_pre_ticks),ms(s.pilot_post_ticks),(unsigned long long)s.non_due_seen,(unsigned long long)s.non_due_sampled,ms(s.non_due_pre_ticks),ms(s.non_due_post_ticks),(unsigned long long)s.bad_timing);log(out);
 if(s.stream){auto& x=s.stream->stats;std::snprintf(out,sizeof out,"lean_stream cells=%llu series=%llu revisits=%llu ctors=%llu builds=%llu build_reads=%llu structural_reads=%llu hits=%llu misses=%llu hits128=%llu misses128=%llu expected=89181 redirects=%llu verified=%llu tail_checks=%llu mutations=%llu deferred_originals=%llu native_only_owners=%llu failure=%u semantic_digest=%016llx final_record=%u\n",(unsigned long long)x.cells,(unsigned long long)x.series,(unsigned long long)x.revisits,(unsigned long long)x.ctors,(unsigned long long)x.builds,(unsigned long long)x.build_reads,(unsigned long long)x.reads,(unsigned long long)x.hits,(unsigned long long)x.misses,(unsigned long long)x.hits128,(unsigned long long)x.misses128,(unsigned long long)x.redirects,(unsigned long long)x.verified,(unsigned long long)x.tail_checks,(unsigned long long)x.mutations,(unsigned long long)x.deferred,(unsigned long long)x.native_only,unsigned(x.failure),(unsigned long long)x.digest,unsigned(s.stream_final));log(out);}
}
bool load_hook(void* h,bool f){
 ExitError exit{};ErrorState entry{};if(!enabled.load(std::memory_order_acquire)){entry.restore();return origLoad(h,f);}
 const U64 f0=foreign.load(std::memory_order_acquire),r0=reentrant.load(std::memory_order_acquire);unsigned idle=0;
 if(!phase.compare_exchange_strong(idle,1,std::memory_order_acq_rel)){mark_reentry();entry.restore();return origLoad(h,f);}
 if(pilot_load_used.exchange(true,std::memory_order_acq_rel)){phase.store(0,std::memory_order_release);entry.restore();return origLoad(h,f);}
 const U64 scope_start=now();poison.store(false,std::memory_order_release);std::optional<Session> prepared;try{prepared.emplace();}catch(...){}
 if(!prepared){phase.store(0,std::memory_order_release);entry.restore();return origLoad(h,f);}
 auto& s=*prepared;Scope scope(s);publish_scope(f0,r0);mark_event(s);boundary(s);
 U64 start=now();entry.restore();bool ok=origLoad(h,f);exit.capture();U64 end=now();
 if(!start||end<start||!ok||poison.load()){s.phase_valid=false;if(s.stream)s.stream->stop(lean::Failure::Poison);}
 mark_event(s);boundary(s);s.lease_released=s.lease.release()&&s.lease_acquired;if(!s.lease_released){++s.phase_fails;s.phase_valid=false;if(s.stream)s.stream->stop(lean::Failure::Guard);}const U64 scope_end=now();if(!scope_start||scope_end<scope_start)++s.bad_timing;phase.store(4,std::memory_order_release);report(s,delta(start,end),delta(scope_start,scope_end),ok,f0,r0);return ok;
}
bool image_bounds(Addr base)noexcept{
 IMAGE_DOS_HEADER dos{};if(!reader(base,&dos,sizeof dos)||dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<=0||dos.e_lfanew>0x10000)return false;
 Addr nt=base+unsigned(dos.e_lfanew);
 IMAGE_NT_HEADERS64 h{};if(!reader(nt,&h,sizeof h)||h.Signature!=IMAGE_NT_SIGNATURE||h.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||h.FileHeader.NumberOfSections>96||!h.OptionalHeader.SizeOfImage)return false;
 if(base>std::numeric_limits<Addr>::max()-h.OptionalHeader.SizeOfImage)return false;
 image_base=base;image_end=base+h.OptionalHeader.SizeOfImage;
 Addr sec=nt+sizeof(DWORD)+sizeof(IMAGE_FILE_HEADER)+h.FileHeader.SizeOfOptionalHeader;
 for(unsigned i=0;i<h.FileHeader.NumberOfSections;++i){
  IMAGE_SECTION_HEADER z{};if(!reader(sec+i*sizeof z,&z,sizeof z))return false;
  if(!std::memcmp(z.Name,".rdata",6)){
   auto vs=z.Misc.VirtualSize;
   if(z.VirtualAddress>=h.OptionalHeader.SizeOfImage||vs>h.OptionalHeader.SizeOfImage-z.VirtualAddress)return false;
   rdata_begin=base+z.VirtualAddress;rdata_end=rdata_begin+vs;return rdata_begin<rdata_end;
  }
 }
 return false;
}
template<class Range,class Apply>bool install_all(const Range& sites,Apply apply)noexcept{
 for(const auto& s:sites)if(!apply(s))return false;
 enabled.store(true,std::memory_order_release);
 return true;
}
struct Site {Addr address;Addr thunk;Addr native;Addr replacement;};
Addr resolve(Addr a)noexcept{
 for(unsigned i=0;i<4;++i){
  unsigned char b[6]{};
  if(!reader(a,b,sizeof b))return 0;
  std::int32_t d{};
  if(b[0]==0xe9){std::memcpy(&d,b+1,4);a=a+5+static_cast<std::intptr_t>(d);continue;}
  if(b[0]==0xff&&b[1]==0x25){std::memcpy(&d,b+2,4);Addr loc=a+6+static_cast<std::intptr_t>(d);if(!reader(loc,&a,sizeof a))return 0;continue;}
  return a;
 }
 return 0;
}
Addr call_target(Addr a)noexcept{
 unsigned char b[5]{};
 if(!reader(a,b,sizeof b)||b[0]!=0xe8)return 0;
 std::int32_t d{};std::memcpy(&d,b+1,4);
 return a+5+static_cast<std::intptr_t>(d);
}
bool executable(Addr a)noexcept {
 MEMORY_BASIC_INFORMATION m{};
 if(!VirtualQuery(reinterpret_cast<void*>(a),&m,sizeof m)||m.State!=MEM_COMMIT||(m.Protect&PAGE_GUARD))return false;
 auto p=m.Protect&0xff;
 return p==PAGE_EXECUTE||p==PAGE_EXECUTE_READ||p==PAGE_EXECUTE_READWRITE||p==PAGE_EXECUTE_WRITECOPY;
}
bool validate(Addr base,const Site& s) noexcept {
 Addr a=base+s.address,t=base+s.thunk,n=base+s.native;
 return executable(a)&&executable(t)&&executable(n)&&call_target(a)==t&&resolve(t)==n&&resolve(n)==n;
}
template<std::size_t N>bool prefix(Addr a,const unsigned char(&sig)[N])noexcept {
 unsigned char b[N]{};return reader(a,b,N)&&std::memcmp(b,sig,N)==0;
}
Binding allocator_bindings()noexcept{
 const Addr base=image_base;const auto fmod=GetModuleHandleW(L"CKPE.Fallout4.dll"),cmod=GetModuleHandleW(L"CKPE.Common.dll");
 const Addr fall=reinterpret_cast<Addr>(fmod),common=reinterpret_cast<Addr>(cmod);
 if(!base||!fall||!common||image_end-base<=0x3d27c40u||fall>std::numeric_limits<Addr>::max()-0xea3c0u||common>std::numeric_limits<Addr>::max()-0x1ecfa0u)return {};
 if(resolve(base+0x4978d)!=fall+0x3ce70||!executable(fall+0x3ce70))return {};
 const auto get=GetProcAddress(cmod,"?GetSingleton@MemoryManager@Common@CKPE@@SAPEAV123@XZ");
 const auto alloc=GetProcAddress(cmod,"?MemAlloc@MemoryManager@Common@CKPE@@UEAAPEAX_K0_N1@Z");
 if(reinterpret_cast<Addr>(get)!=common+0x50ed0||reinterpret_cast<Addr>(alloc)!=common+0x50bd0)return {};
 return {base,fall,common};
}
Binding static_boundary()noexcept{
 const auto b=allocator_bindings();if(!b.ready())return {};const auto base=b.base,fall=b.fall,common=b.common;
 using namespace pilot_signature;
 if(!prefix(base+0x7098f0,nativeAddExact)||!prefix(base+0x4978d,nativeAllocateThunk)||!prefix(fall+0x3ce70,allocatorWrapperExact)||
    !signature_batch::common_exact(reader,common+0x50b50,commonCtorExact,common+0x50ed0,commonSingletonExact,common+0x50bd0,commonMemAllocExact,static_page_size)||!prefix(common+0xcedd0,commonPoolPrefix))return {};
 return b;
}
lean::GuardState dynamic_guard(const Binding& expected,const ModuleLease& lease)noexcept{
 return lean::dynamic_values(reader,expected,expected.base==image_base&&lease.matches(expected));
}
#include "native-prefixes.hpp"
}
extern "C" {
__declspec(dllexport) VersionData CKPEPlugin_Version{1,10,"CKPE lean CELL B2 pilot","Local research",2,0,{pack(1,11,246,0)},0,{}};
__declspec(dllexport) bool CKPEPlugin_HasDependencies() noexcept{return false;}
__declspec(dllexport) std::uint32_t CKPEPlugin_GetDependCount() noexcept{return 0;}
__declspec(dllexport) const char* CKPEPlugin_GetDependAt(std::uint32_t) noexcept{return nullptr;}
__declspec(dllexport) bool CKPEPlugin_Load(const Interface* api) noexcept{
 if(!version(api))return false;
 HMODULE self=nullptr;
 if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&CKPEPlugin_Load),&self))return false;
 wchar_t path[MAX_PATH]{},a[MAX_PATH]{},b[MAX_PATH]{},enablePath[MAX_PATH]{},fastPath[MAX_PATH]{},previousTrace[MAX_PATH]{},previousShadow[MAX_PATH]{},previousPilot[MAX_PATH]{},previousFast[MAX_PATH]{},previousGuard[MAX_PATH]{},previousBatch[MAX_PATH]{},previousBatchFast[MAX_PATH]{},previousLean[MAX_PATH]{},previousLeanFast[MAX_PATH]{};
 DWORD len=GetModuleFileNameW(self,path,MAX_PATH);if(!len||len>=MAX_PATH)return false;
 auto end=wcsrchr(path,L'\\');if(!end)return false;end[1]=0;
 if(swprintf(enablePath,MAX_PATH,L"%lsckpe-usage-streaming-lean-b2.enable",path)<0||
    swprintf(fastPath,MAX_PATH,L"%lsckpe-usage-streaming-lean-b2-fast.enable",path)<0||
    swprintf(previousLean,MAX_PATH,L"%lsckpe-usage-streaming-lean.enable",path)<0||
    swprintf(previousLeanFast,MAX_PATH,L"%lsckpe-usage-streaming-lean-fast.enable",path)<0||
    swprintf(previousBatch,MAX_PATH,L"%lsckpe-usage-miss-t128-batch.enable",path)<0||
    swprintf(previousBatchFast,MAX_PATH,L"%lsckpe-usage-miss-t128-batch-fast.enable",path)<0||
    swprintf(previousPilot,MAX_PATH,L"%lsckpe-usage-miss-pilot.enable",path)<0||
    swprintf(previousFast,MAX_PATH,L"%lsckpe-usage-miss-pilot-fast.enable",path)<0||
    swprintf(previousGuard,MAX_PATH,L"%lsckpe-usage-guard-report.enable",path)<0||
    swprintf(previousShadow,MAX_PATH,L"%lsckpe-usage-miss-shadow.enable",path)<0||
    swprintf(previousTrace,MAX_PATH,L"%lsckpe-usage-trace.enable",path)<0||
    swprintf(a,MAX_PATH,L"%lsckpe-usage-v4-a.enable",path)<0||swprintf(b,MAX_PATH,L"%lsckpe-usage-v4-b.enable",path)<0||
    swprintf(logPath,MAX_PATH,L"%lsCKPE-Usage-StreamingLeanB2.log",path)<0)return false;
 if(!exists(enablePath))return true;
 if(exists(a)||exists(b)||exists(previousTrace)||exists(previousShadow)||exists(previousPilot)||exists(previousFast)||exists(previousGuard)||exists(previousBatch)||exists(previousBatchFast)||exists(previousLean)||exists(previousLeanFast)){log("Refused: previous diagnostic markers present.\n");return true;}
 pilot_opt_in=exists(fastPath);
 SYSTEM_INFO memory_info{};GetSystemInfo(&memory_info);static_page_size=memory_info.dwPageSize;
 if(swprintf(snapshotPath,MAX_PATH,L"%lsCKPE-Usage-StreamingLeanB2.tsv",path)<0||
    swprintf(tempPath,MAX_PATH,L"%ls.tmp",snapshotPath)<0||
    swprintf(baselinePath,MAX_PATH,L"%lsCKPE-Usage-v3-baseline.tsv",path)<0||
    swprintf(planPath,MAX_PATH,L"%lsCKPE-Usage-v3-plan.tsv",path)<0||
    swprintf(verifyPath,MAX_PATH,L"%lsCKPE-Usage-v3-verify.tsv",path)<0||
    swprintf(aPath,MAX_PATH,L"%lsCKPE-Usage-v4-a.tsv",path)<0)return false;
 if(exists(snapshotPath)||exists(tempPath)){
  log("Refused: trace artifacts already exist.\n");return true;
 }
 if(!exists(baselinePath)||!exists(verifyPath)||!compare_files(baselinePath,verifyPath)||!read_plan()||
    !exists(aPath)||!compare_files(aPath,baselinePath)){
  log("Refused: exact v3 Top3 verification/canonical evidence or A snapshot missing.\n");return true;
 }
 Addr base=reinterpret_cast<Addr>(GetModuleHandleW(nullptr));HMODULE pe=GetModuleHandleW(L"CKPE.dll");
 if(!base||!pe||!image_bounds(base))return false;
 auto p=GetProcAddress(pe,"?DetourCall@Detours@CKPE@@SA_K_K0@Z");Detour detour{};
 static_assert(sizeof p==sizeof detour);std::memcpy(&detour,&p,sizeof p);
 LARGE_INTEGER q{};if(!detour||!QueryPerformanceFrequency(&q)||q.QuadPart<=0)return false;
 freq=U64(q.QuadPart);
 const Site sites[]={
  {0x6e11e1,0x5b208,0x709590,reinterpret_cast<Addr>(&ctor_hook)},
  {0xc58ea8,0x5b208,0x709590,reinterpret_cast<Addr>(&ctor_hook)},
  {0xc5c3c8,0x5b208,0x709590,reinterpret_cast<Addr>(&ctor_hook)},
  {0x6e1843,0x86ba1,0x7095b0,reinterpret_cast<Addr>(&dtor_hook)},
  {0xc58f74,0x86ba1,0x7095b0,reinterpret_cast<Addr>(&dtor_hook)},
  {0xc5c4a4,0x86ba1,0x7095b0,reinterpret_cast<Addr>(&dtor_hook)},
  {0xc5ecfa,0x86ba1,0x7095b0,reinterpret_cast<Addr>(&dtor_hook)},
  {0xc5ed7a,0x86ba1,0x7095b0,reinterpret_cast<Addr>(&dtor_hook)},
  {0x864346,0x30b5c,0x868710,reinterpret_cast<Addr>(&records_hook)},
  {0x864388,0x30b5c,0x868710,reinterpret_cast<Addr>(&records_hook)},
  {0x492fca,0x3a30f,0x863a80,reinterpret_cast<Addr>(&load_hook)},
  {0x6a3a08,0x3a30f,0x863a80,reinterpret_cast<Addr>(&load_hook)},
  {0x70a10a,0x5a40c,0x7098f0,reinterpret_cast<Addr>(&add_other)},
  {0x70a1b7,0x5a40c,0x7098f0,reinterpret_cast<Addr>(&add_other)},
  {0x86a3c8,0x5a40c,0x7098f0,reinterpret_cast<Addr>(&add_other)},
  {0x8c53df,0x5a40c,0x7098f0,reinterpret_cast<Addr>(&add_other)},
  {0xd62b27,0x5a40c,0x7098f0,reinterpret_cast<Addr>(&add_target)},
  {0x6263f0,0x719f9,0x709aa0,reinterpret_cast<Addr>(&remove_hook)},
  {0x626681,0x719f9,0x709aa0,reinterpret_cast<Addr>(&remove_hook)},
  {0x709feb,0x719f9,0x709aa0,reinterpret_cast<Addr>(&remove_hook)},
  {0x70a096,0x719f9,0x709aa0,reinterpret_cast<Addr>(&remove_hook)},
  {0x86a3b1,0x719f9,0x709aa0,reinterpret_cast<Addr>(&remove_hook)},
  {0x8c53a9,0x719f9,0x709aa0,reinterpret_cast<Addr>(&remove_hook)},
  {0xd23c63,0x719f9,0x709aa0,reinterpret_cast<Addr>(&remove_hook)},
  {0x7095b9,0x5b221,0x709c40,reinterpret_cast<Addr>(&clear_hook)},
  {0x7095ed,0x5b221,0x709c40,reinterpret_cast<Addr>(&clear_hook)},
  {0x6e1210,0xd9f4,0x7095e0,reinterpret_cast<Addr>(&copy_hook)}
 };
 if(!prefix(base+0x709590,ctorSig)||!prefix(base+0x7095b0,dtorSig)||!prefix(base+0x868710,recordsSig)||!prefix(base+0x8c31f0,lookupSig)||resolve(base+0x8250b)!=base+0x8c31f0||!prefix(base+0x863a80,loadSig)||!prefix(base+0x7098f0,addSig)||!prefix(base+0x709aa0,removeSig)||!prefix(base+0x709c40,clearSig)||!prefix(base+0x7095e0,copySig)){
  log("Refused: native signature mismatch; no hooks.\n");return true;
 }
 for(const auto& s:sites)if(!validate(base,s)){
  log("Refused: callsite mismatch; no hooks.\n");return true;
 }
 if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&CKPEPlugin_Load),&self))return false;
 origCtor=reinterpret_cast<Ctor>(base+0x709590);origDtor=reinterpret_cast<Dtor>(base+0x7095b0);
 origRecords=reinterpret_cast<Records>(base+0x868710);lookupForm=reinterpret_cast<Lookup>(base+0x8c31f0);
 origLoad=reinterpret_cast<Load>(base+0x863a80);origAdd=reinterpret_cast<Add>(base+0x7098f0);origRemove=reinterpret_cast<Add>(base+0x709aa0);origClear=reinterpret_cast<Clear>(base+0x709c40);origCopy=reinterpret_cast<Copy>(base+0x7095e0);
 if(!install_all(sites,[&](const Site& s)noexcept{
  auto result=detour(base+s.address,s.replacement);
  auto target=call_target(base+s.address);
  auto actual=resolve(target),expected=resolve(s.replacement);
  return result&&actual&&expected&&actual==expected;
 })){
  log("Incomplete callsite set; installed valid wrappers remain native pass-through. Restart to undo.\n");
  return true;
 }
 log(pilot_opt_in?"Armed: one-load lean CELL B2 fast, 89181 exact cap, phase-boundary cached binding and deferred original validation.\n":"Armed: one-load lean B2 A original head only, same 27 sites; no streaming predictor or fast redirects.\n");
 return true;
}
}



