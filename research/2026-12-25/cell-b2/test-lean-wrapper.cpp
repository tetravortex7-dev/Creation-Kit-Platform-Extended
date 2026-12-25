#include "lean-wrapper.cpp"
#include <iostream>
#include <cstdlib>
#include <thread>
#include <random>

namespace {
constexpr DWORD in_error=0x1234,out_error=0x5678;
constexpr int in_errno=11,out_errno=22;
void check(bool x,const char* label){if(!x){std::cerr<<"FAIL "<<label<<"\n";std::exit(1);}}
void in(){SetLastError(in_error);errno=in_errno;}
void out(){SetLastError(out_error);errno=out_errno;}
void check_in(){check(GetLastError()==in_error&&errno==in_errno,"incoming native errors");}
void check_out(){check(GetLastError()==out_error&&errno==out_errno,"outgoing native errors");}
Addr addr(const auto& o){return reinterpret_cast<Addr>(&o);}
struct alignas(8) NativeForm {std::array<unsigned char,0x30> bytes{};usage::Node list{};};
static_assert(offsetof(NativeForm,list)==0x30);
void init(NativeForm& x,std::uint32_t id,unsigned ty,std::uint32_t flags=0){
 x={};Addr v=0x12345678;
 std::memcpy(x.bytes.data(),&v,8);std::memcpy(x.bytes.data()+0x10,&flags,4);
 std::memcpy(x.bytes.data()+0x14,&id,4);x.bytes[0x26]=static_cast<unsigned char>(ty);
}
struct NativeList {
 usage::Node head{};
 std::array<usage::Node,128> nodes{};
 std::array<usage::Data,128> data{};
 std::size_t used_nodes{},used_data{};
 void reset(){head={};nodes={};data={};used_nodes=used_data=0;}
 void add(Addr h,Addr k){
  auto* cur=reinterpret_cast<usage::Node*>(h);
  while(cur){
   if(cur->data){
    auto* d=reinterpret_cast<usage::Data*>(cur->data);
    if(d->key==k&&!d->optional){++d->count;return;}
   }
   if(!cur->next)break;
   cur=reinterpret_cast<usage::Node*>(cur->next);
  }
  check(cur&&used_data<data.size(),"native mock data bound");
  auto& d=data[used_data++];d={k,0,1,0};
  if(!cur->data)cur->data=addr(d);
  else{
   check(used_nodes<nodes.size(),"native mock node bound");
   auto& n=nodes[used_nodes++];n={addr(d),0};cur->next=addr(n);
  }
 }
 std::vector<std::pair<Addr,std::uint32_t>> rows()const{
  std::vector<std::pair<Addr,std::uint32_t>> r;
  for(auto* n=&head;n;n=reinterpret_cast<const usage::Node*>(n->next)){
   if(n->data){auto* d=reinterpret_cast<const usage::Data*>(n->data);r.emplace_back(d->key,d->count);}
  }
  return r;
 }
};
void index_tests(){
 NativeList native{},oracle{};
 perf::Index<Reader> idx(reader);
 std::mt19937 rng(1234);U64 redirects=0;
 for(unsigned i=0;i<5000;++i){
  if(i%97==0){idx.invalidate(addr(native.head));native.reset();oracle.reset();}
  if(i%301==0)idx.clear();
  Addr k=0x10000+8*(rng()%31);
  auto t=idx.before(addr(native.head),k,usage::Path::Ordinary);check(t.valid,"valid indexed ticket");
  check(t.hit||t.arg==addr(native.head),"miss always native head");
  if(t.arg!=addr(native.head))++redirects;
  native.add(t.arg,k);oracle.add(addr(oracle.head),k);
  check(idx.after(t,t.arg)&&native.rows()==oracle.rows(),"indexed native differential state");
 }
 check(redirects>1000&&idx.metrics.append&&idx.metrics.empty&&idx.metrics.invalidations,"hit/miss/empty/clear/evict coverage");
 idx.clear();check(!idx.heads()&&!idx.keys()&&!idx.failed(),"bounded memory cleared");
 NativeList d;d.add(addr(d.head),0x1000);d.add(addr(d.head),0x2000);
 perf::Index<Reader> duplicate(reader);
 auto t=duplicate.before(addr(d.head),0x2000,usage::Path::Ordinary);d.add(t.arg,0x2000);check(duplicate.after(t,t.arg),"cold hit");
 d.data[1].count+=5;
 t=duplicate.before(addr(d.head),0x2000,usage::Path::Ordinary);
 check(!t.valid&&t.arg==addr(d.head)&&duplicate.failed()&&duplicate.metrics.mismatch,"unseen count mutation fail closed");
 perf::Index<Reader> bad(reader);NativeList blank{};
 auto q=bad.before(addr(blank.head),0x333,usage::Path::Ordinary);
 check(q.valid&&!q.hit&&q.arg==addr(blank.head),"cold miss remains head");
 check(!bad.after(q,q.arg)&&bad.failed(),"missing native append rejects");
 perf::Index<Reader> stale(reader);NativeList a{};
 a.add(addr(a.head),0x111);a.add(addr(a.head),0x222);
 auto u=stale.before(addr(a.head),0x222,usage::Path::Ordinary);a.add(u.arg,0x222);check(stale.after(u,u.arg),"primed tail");
 a.head.next=0;
 u=stale.before(addr(a.head),0x222,usage::Path::Ordinary);
 check(!u.valid&&u.arg==addr(a.head)&&stale.failed(),"detached node not redirected");
 NativeList dup{};dup.add(addr(dup.head),0x111);dup.add(addr(dup.head),0x222);dup.data[1].key=0x111;
 perf::Index<Reader> first(reader);
 auto z=first.before(addr(dup.head),0x111,usage::Path::Ordinary);dup.add(z.arg,0x111);check(first.after(z,z.arg),"duplicate cold first");
 z=first.before(addr(dup.head),0x111,usage::Path::Ordinary);
 check(z.arg==addr(dup.head)&&z.entry.data==addr(dup.data[0]),"first eligible duplicate");
 dup.add(z.arg,0x111);check(first.after(z,z.arg)&&dup.data[1].count==1,"duplicate untouched");
 NativeForm ref{};init(ref,0x300,64,0x4000);check(first.classify(addr(ref))==usage::Path::Ordinary,"flag ordinary");
 init(ref,0x300,64);check(first.classify(addr(ref))==usage::Path::Ordinary,"null entry ordinary");
 std::array<unsigned char,0x20> entry{};entry[0x18]='x';Addr ep=addr(entry);std::memcpy(ref.bytes.data()+0x18,&ep,8);
 check(first.classify(addr(ref))==usage::Path::Special,"special ref");
 auto s=first.before(addr(dup.head),0x111,usage::Path::Special);check(!s.valid&&s.arg==addr(dup.head)&&!first.heads(),"special invalidates");
 perf::Index<Reader> cap(reader,perf::Limits{3,1,16384,4000000});auto e=cap.before(addr(dup.head),0x333,usage::Path::Ordinary);
 check(e.valid,"cap initial unique duplicate");dup.add(e.arg,0x333);check(!cap.after(e,e.arg)&&cap.failed(),"key cap fail closed");
 perf::Index<Reader> rb(reader,perf::Limits{3,8,16,1});auto r=rb.before(addr(dup.head),0x222,usage::Path::Ordinary);check(!r.valid&&rb.failed()&&rb.metrics.cap,"read cap");
 std::cout<<"PASS v4 5000 native-model differential calls; redirects="<<redirects<<"; miss/append/empty/tail updates, duplicate, invisible mutation, special, cap, detached node.\n";
}
NativeForm a{},file{},k1{},k2{},k3{},ref{};
std::array<usage::Node,128> nodes{};
std::array<usage::Data,128> data{};
unsigned add_calls{},record_calls{},load_calls{},redirects{},ctors{},dtors{},clear_calls{},removes{},copies{},nn{},nd{};
bool recursive{},foreign_test{};
thread_local bool nested{};
void setup(){
 pilot_load_used.store(false);pilot_opt_in=false;
 init(a,0x100,36);init(file,0x101,36);init(k1,0x200,63);init(k2,0x201,63);init(k3,0x202,63);init(ref,0x300,64,0x4000);
 add_calls=record_calls=load_calls=redirects=ctors=dtors=clear_calls=removes=copies=nn=nd=0;nodes={};data={};
}
void raw_add(void* h,void* k){
 auto* n=static_cast<usage::Node*>(h);auto key=reinterpret_cast<Addr>(k);
 for(;;){
  if(n->data){auto* d=reinterpret_cast<usage::Data*>(n->data);if(d->key==key&&!d->optional){++d->count;return;}}
  if(!n->next)break;
  n=reinterpret_cast<usage::Node*>(n->next);
 }
 check(nd<data.size()&&nn<nodes.size(),"raw add bound");
 auto& d=data[nd++];d={key,0,1,0};
 if(!n->data)n->data=addr(d);else{auto& nnod=nodes[nn++];nnod={addr(d),0};n->next=addr(nnod);}
}
void* fake_lookup(std::uint32_t id){
 for(auto* f:{&a,&file,&k1,&k2,&k3,&ref}){std::uint32_t q{};std::memcpy(&q,f->bytes.data()+0x14,4);if(q==id)return f;}return nullptr;
}
void fake_add(void* h,void* k,void* o){
 check_in();++add_calls;check(o==&ref&&(k==&k1||k==&k2||k==&k3),"exact native key/ref");
 check(h==&a.list,"all trace native calls use original head");
 raw_add(h,k);
 if(recursive&&!nested){nested=true;in();add_target(&a.list,&k2,&ref);check_out();nested=false;}
 out();
}
void fake_remove(void* h,void* k,void* o){
 check_in();check(h==&a.list&&o==&ref,"remove exact args");++removes;
 for(auto* n=&a.list;n;n=reinterpret_cast<usage::Node*>(n->next))if(n->data){
  auto* d=reinterpret_cast<usage::Data*>(n->data);if(d->key==reinterpret_cast<Addr>(k)){check(d->count>1,"remove decrement");--d->count;break;}
 }
 out();
}
void fake_clear(void* h){check_in();check(h==&a.list,"clear exact args");++clear_calls;a.list={};out();}
void* fake_ctor(void* h){check_in();check(h==&a.list,"ctor exact args");++ctors;a.list={};out();return h;}
void fake_copy(void* h,void* src){check_in();check(h==&a.list&&src==&a.list,"copy exact args");++copies;in();clear_hook(h);check_out();out();}
void fake_dtor(void* h){check_in();check(h==&a.list,"dtor exact args");++dtors;in();clear_hook(h);check_out();out();}
void add(void* k){in();add_target(&a.list,k,&ref);check_out();}
bool fake_records(void* h,void* f,bool flag){
 check_in();check(h==&a&&f==&file&&flag,"records exact args");++record_calls;
 check(recordsDepth==1&&current->record_number==record_calls,"record scope active");
  check(!current->phase_valid&&current->phase_fails>=2&&!current->lease_acquired&&!current->stream,"mock static boundary mismatch preserves native A and no stream");
 if(foreign_test){std::thread t([]{add(&k2);});t.join();add(&k2);check(poison.load()&&current->fast.failed(),"foreign disables fast");}
 else if(recursive){add(&k2);check(poison.load()&&current->fast.failed(),"reentry disables fast");}
 else{
  add(&k2);add(&k2);in();add_other(&a.list,&k2,&ref);check_out();check(!current->fast.heads(),"other add invalidates before next candidate");add(&k2);add(&k3);add(&k3);
  in();remove_hook(&a.list,&k3,&ref);check_out();add(&k3);
  in();copy_hook(&a.list,&a.list);check_out();check(!current->fast.heads()&&!poison.load(),"copy clear invalidates without poison");add(&k1);add(&k2);
  in();check(ctor_hook(&a.list)==&a.list,"ctor return preserved");check_out();
  add(&k1);add(&k2);add(&k2);
  in();dtor_hook(&a.list);check_out();
  check(!a.list.data&&!poison.load(),"expected destructor clear does not poison");
  auto* z=current->census.find(0x100);check(z&&z->records==11&&z->ordinary==11&&z->sample_verified==2&&z->sampled==2&&!z->mismatches,"selected scope and full sampled verification");
  check(!z->index_verified&&!z->redirected&&!redirects,"trace native unchanged");
  check(current->samples==2&&current->sample_verified==2&&current->events>11&&!current->stream,"lean A preserves old samples/lifetime counters, no streaming allocation");
 }
 out();return true;
}
bool fake_load(void* h,bool flag){
 check_in();check(h==&a&&flag,"load exact args");++load_calls;
 if(!enabled.load()){add(&k1);out();return false;}
 if(!foreign_test&&!recursive){add(&k1);check(!redirects,"outside record native unchanged");}
 in();check(records_hook(&a,&file,true),"records return");check_out();
 out();return true;
}
}
int main(){
 index_tests();setup();origLoad=fake_load;origRecords=fake_records;origAdd=fake_add;origRemove=fake_remove;origClear=fake_clear;origCopy=fake_copy;origCtor=fake_ctor;origDtor=fake_dtor;lookupForm=fake_lookup;
 LARGE_INTEGER q{};check(QueryPerformanceFrequency(&q)!=0,"QPC");freq=U64(q.QuadPart);
 wchar_t invalid[]=L"?:\\__invalid_v4_test";std::wmemcpy(logPath,invalid,std::size(invalid));std::wmemcpy(tempPath,invalid,std::size(invalid));
 selected={{0x100,36,0,11,0}};const int sites[]={1,2,3};enabled=false;unsigned attempts=0;
 check(!install_all(sites,[&](int a){++attempts;return a!=2;})&&!enabled&&attempts==2,"partial hooks disabled");
 in();check(!load_hook(&a,true),"disabled load return");check_out();check(add_calls==1&&load_calls==1,"disabled native exactly once");
 {
  setup();enabled=true;in();check(load_hook(&a,true),"trace A load return");check_out();
  check(add_calls==13&&load_calls==1&&record_calls==1&&removes==1&&ctors==1&&dtors==1&&copies==1&&clear_calls==2,"all native calls exactly once");
  check(phase.load()==0&&!current&&!owner.load(),"scope closed");
  check(pilot_load_used.load(),"one observation load consumed");
  origLoad=[](void* h,bool flag)noexcept{
   check_in();check(h==&a&&flag&&!current&&!owner.load()&&!phase.load(),"second load native-only");++load_calls;add(&k1);out();return true;
  };
  in();check(load_hook(&a,true),"second observation load passes through");check_out();
  check(add_calls==14&&load_calls==2&&record_calls==1&&!current,"second load exactly once without new diagnostic scope");origLoad=fake_load;
 }
 setup();foreign_test=true;in();check(load_hook(&a,true),"foreign load");check_out();check(add_calls==2&&!redirects&&poison.load(),"foreign fallback exactly once");foreign_test=false;
 setup();recursive=true;in();check(load_hook(&a,true),"recursive load");check_out();check(add_calls==2&&!redirects&&poison.load(),"recursive fallback exactly once");recursive=false;
 std::cout<<"PASS lean A wrappers, identical scoped sample schedule, ctor/dtor/remove/copy/other Add invalidation, original native args/return/error, partial/foreign/reentry fail closed, one load.\n";
}

