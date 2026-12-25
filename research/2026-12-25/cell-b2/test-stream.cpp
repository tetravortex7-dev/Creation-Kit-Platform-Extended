#include "lean-plan.hpp"
#include <iostream>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>
using lean::Addr;using lean::Identity;using lean::GuardState;using lean::U32;using lean::U64;using usage::Node;using usage::Data;
void check(bool good,const char* label){if(!good){std::cerr<<"FAIL "<<label<<"\n";std::exit(1);}}
constexpr Identity owner{10,20,36},ref{100,101,64};constexpr Addr opt=0x300000;constexpr GuardState ready{0x100,0x200,0x300};
constexpr Identity cell_id(U32 n){return {1000+n,222,63};}constexpr Addr cell_addr(U32 n){return 0x800000+Addr(n)*8;}
constexpr lean::OwnerPlan mini_owners[]={{1,130,10,20,36,2,130,2,2,130}};
constexpr lean::EventPlan mini_events[]={{131,0,128,1129,222,63,100,101,64},{133,0,129,1130,222,63,100,101,64}};
U64 digest(){U64 h=14695981039346656037ull;for(auto e:mini_events)h=lean::digest_event(h,mini_owners[e.owner],e);return h;}
struct Native {
 std::unordered_map<Addr,Node> nodes;std::unordered_map<Addr,Data> data;Addr head=0x10000,next=0x10020,last_arg{},last_key{},last_opt{};unsigned calls{};bool omit{},alias{},special{},force_append{};
 Native(){nodes.emplace(head,Node{});}
 Addr alloc(){Addr a=next;next+=32;return a;}
 Addr tail()const {Addr a=head;while(nodes.at(a).next)a=nodes.at(a).next;return a;}
 void add(Addr h,Addr key,Addr o){++calls;last_arg=h;last_key=key;last_opt=o;if(omit)return;if(special||force_append){Addr a=h;while(nodes.at(a).next)a=nodes.at(a).next;auto nd=alloc();data.emplace(nd,Data{special?key+0x400000:key,special?o:0,1,0});if(nodes.at(a).data){auto p=alloc();nodes.emplace(p,Node{nd,0});nodes.at(a).next=p;}else nodes.at(a).data=nd;return;}for(Addr a=h;a;){auto n=nodes.at(a);if(n.data){auto& d=data.at(n.data);if(d.key==key&&!d.optional){++d.count;return;}}if(n.next){a=n.next;continue;}auto nd=alloc();data.emplace(nd,Data{key,0,1,0});if(n.data){auto p=alloc();nodes.emplace(p,Node{nd,0});nodes.at(a).next=p;if(alias)nodes.at(p).data=n.data;}else nodes.at(a).data=nd;return;}std::abort();}
 bool operator()(Addr addr,void* out,std::size_t n)noexcept{if(n==sizeof(Node)){auto i=nodes.find(addr);if(i==nodes.end())return false;std::memcpy(out,&i->second,n);return true;}if(n==sizeof(Data)){auto i=data.find(addr);if(i==data.end())return false;std::memcpy(out,&i->second,n);return true;}return false;}
};
struct Run {
 Native n;lean::Stream<Native> stream{n,mini_owners,mini_events,digest()};unsigned guards{};bool ready_before=true,ready_after=true,wrong_ref=false;
 Run(){stream.ctor(1,n.head,true);}
 void observe(U32 k){stream.cell(cell_addr(k),[&](Addr,Identity& x)noexcept{x=cell_id(k);return true;});}
 void step(U32 e,U32 k,bool expect_fast,bool ordinary=true){observe(k);auto oldtail=n.tail();auto refid=ref;if(wrong_ref)++refid.id;auto t=stream.due(e)?stream.before(e,1,n.head,cell_addr(k),owner,cell_id(k),refid,ordinary):stream.original(e,1,n.head,cell_addr(k),owner,cell_id(k));Addr actual=n.head;
  if(t.fast){++guards;if(!ready_before)stream.stop(lean::Failure::Guard);else{auto a=stream.tail(t);if(!a)stream.stop(lean::Failure::Shape);else if(stream.start(t))actual=a;}}
  auto c=n.calls;n.add(actual,cell_addr(k),opt);check(n.calls==c+1&&n.last_key==cell_addr(k)&&n.last_opt==opt,"one native original call and exact args");check((actual!=n.head)==expect_fast&&(!expect_fast||actual==oldtail),"actual terminal suffix only");
  if(t.valid){const auto ok=stream.after(t);if(actual!=n.head){if(ok&&!stream.failed())++guards;stream.finish(t,ok&&ready_after);}}
 }
 void fill(){for(U32 i=1;i<=128;++i)step(i+1,i,false);}
 void admit(){fill();step(130,128,false);check(stream.stats.builds==0&&!stream.failed(),"threshold native hit deferred, no scan until first due");}
};
void actual_plan(){Native n;lean::Stream<Native> s(n,Owners,Events,ExpectedDigest);check(!s.failed()&&std::size(Owners)==504&&std::size(Events)==89181,"exact actual plan accepted");U64 h=14695981039346656037ull;U32 prev=0;std::array<U32,504> counts{};for(auto e:Events){check(e.event>prev&&e.owner<504&&e.rows>=128,"actual exact order/owner/row bounds");prev=e.event;++counts[e.owner];h=lean::digest_event(h,Owners[e.owner],e);}U64 rows=0,adds=0;unsigned zero=0;for(std::size_t i=0;i<504;++i){auto o=Owners[i];check(counts[i]==o.misses128,"all owner counts");rows+=o.rows;adds+=o.hits+o.misses;zero+=!o.misses128;}check(h==ExpectedDigest&&rows==153693&&adds==481943&&zero==3,"exact actual semantic plan digest/cap");
 std::vector<lean::EventPlan> over(std::begin(Events),std::end(Events));over.push_back(over.back());lean::Stream<Native> bad(n,Owners,over,ExpectedDigest);check(bad.failed(),"exact 89181 max cap");}
void controls(){
 {Run r;r.admit();r.step(131,129,true);r.step(132,129,false);r.step(133,130,true);check(r.stream.end_record()&&!r.stream.failed()&&r.stream.stats.redirects==2&&r.stream.stats.verified==2&&r.guards==4&&r.stream.stats.build_reads==256&&r.stream.stats.builds==1&&r.stream.stats.deferred==130&&r.n.calls==132,"strict build/append, deferred hit, final native count and digest");}
 {Native n;lean::Stream<Native> s(n,mini_owners,mini_events,digest());s.ctor(1,n.head,false);check(s.failed(),"unknown ctor fails");}
 {Run r;r.step(2,1,false);r.step(3,2,false);r.step(4,1,false);check(r.stream.failed()&&r.stream.stats.revisits==1,"lifetime revisit fails");r.step(5,3,false);}
 {Run r;r.observe(1);r.stream.barrier();r.observe(1);check(r.stream.failed(),"barrier never forgets global lifetime key");}
 {Run r;r.observe(1);r.stream.cell(cell_addr(2),[](Addr,Identity& x)noexcept{x=cell_id(1);return true;});check(r.stream.failed()&&r.stream.stats.failure==lean::Failure::Alias,"same semantic identity distinct native pointers fails");}
 {Run r;r.admit();r.step(131,129,false,false);check(r.stream.failed()&&!r.stream.stats.redirects,"planned special/unknown immediately original");}
 {Run r;r.step(2,1,false);r.stream.mutation(r.n.head,cell_addr(1));check(r.stream.failed(),"observed mutation invalidates owner/window");r.step(3,2,false);}
 {Run r;r.fill();r.n.data.at(r.n.nodes.at(r.n.tail()).data).key=cell_addr(1);r.step(130,128,false);r.step(131,129,false);check(r.stream.failed(),"first-due scan duplicate wrong tail fails");}
 {Run r;r.admit();r.n.data.at(r.n.nodes.at(r.n.tail()).data).count+=1;r.step(131,129,false);check(r.stream.failed()&&!r.stream.stats.redirects,"actual deferred count mismatch refuses fast tail");}
 {Run r;r.admit();r.ready_before=false;r.step(131,129,false);check(r.stream.failed()&&!r.stream.stats.redirects,"allocator/phase failure original once");}
 {Run r;r.admit();r.n.omit=true;r.step(131,129,true);check(r.stream.failed()&&r.stream.stats.redirects==1&&!r.stream.stats.verified,"post mismatch no retry");r.n.omit=false;r.step(132,129,false);}
 {Run r;r.admit();r.n.alias=true;r.step(131,129,true);check(r.stream.failed()&&!r.stream.stats.verified,"append node/data alias rejects");}
 {Run r;r.admit();r.ready_after=false;r.step(131,129,true);check(r.stream.failed()&&!r.stream.stats.verified,"post guard mismatch disables");r.step(132,129,false);}
 {Run r;r.admit();r.wrong_ref=true;r.step(131,129,false);check(r.stream.failed()&&!r.stream.stats.redirects,"live exact ref identity mismatch original");}
 {Run r;r.admit();r.step(132,129,false);check(r.stream.failed(),"skipped planned ordinal original");}
 {Run r;r.n.special=true;r.step(2,1,false);r.n.special=false;for(U32 i=2;i<=128;++i)r.step(i+1,i,false);r.step(130,128,false);check(!r.stream.failed()&&r.stream.stats.builds==0,"prethreshold special original-only not classified");r.step(131,129,false);check(r.stream.failed()&&!r.stream.stats.redirects,"prethreshold special optional row rejected by authoritative first-due scan");}
 {Run r;r.admit();r.step(131,129,true);r.n.special=true;r.step(132,129,false);r.n.special=false;check(!r.stream.failed()&&r.stream.stats.redirects==1,"deferred special original hit not redirected");r.step(133,130,false);check(r.stream.failed()&&r.stream.stats.redirects==1&&r.stream.stats.verified==1,"special appended row caught by next actual tail check");}
 {Run r;r.admit();r.step(131,129,true);r.n.force_append=true;r.step(132,129,false);r.n.force_append=false;r.step(133,130,false);check(r.stream.failed()&&r.stream.stats.redirects==1,"unexpected ordinary append caught before next fast miss");}
 {Run r;r.admit();r.step(131,129,true);r.step(132,129,false);r.step(133,130,true);r.n.data.at(r.n.nodes.at(r.n.tail()).data).count+=1;check(!r.stream.end_record()&&r.stream.failed(),"deferred last hit/count mismatch caught at record seal");}
}
int main(){actual_plan();controls();std::cout<<"PASS lean streaming model: exact 89181 plan and semantic digest, first series, lifetime revisit/alias, known empty, first-due authoritative scan, deferred special/unexpected append/count, actual tail, guard/pre/post/order/mutation/special, original native once and no retry.\n";}