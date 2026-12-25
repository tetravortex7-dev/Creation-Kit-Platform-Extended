#pragma once
#include "shadow.hpp"
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <array>
#include <algorithm>
namespace lean {
using usage::Addr;using usage::Node;using usage::Data;using U32=std::uint32_t;using U64=std::uint64_t;
struct Identity {U32 id{},exact{},type{};bool ready()const noexcept{return id&&exact&&type;}bool empty()const noexcept{return !id&&!exact&&!type;}bool operator==(const Identity&)const=default;};
struct IdentityHash {std::size_t operator()(const Identity& x)const noexcept{return std::size_t(x.id)*0x9e3779b1u^(std::size_t(x.exact)<<1)^(std::size_t(x.type)*0x85ebca6bu);}};
struct OwnerPlan {U32 ctor_event,threshold_event,id,exact,type,hits,misses,hits128,misses128,rows;};
struct EventPlan {U32 event,owner,rows,key_id,key_exact,key_type,ref_id,ref_exact,ref_type;bool operator==(const EventPlan&)const=default;};
struct GuardState {Addr manager{},zero{},pools{};bool ready()const noexcept{return manager&&zero&&pools;}bool operator==(const GuardState&)const=default;};
enum class Failure:unsigned {None,Plan,Order,Lifetime,Identity,Series,Read,Alias,Shape,Count,Guard,Mutation,Poison,Final,Exception};
struct Stats {U64 cells{},series{},revisits{},ctors{},builds{},build_reads{},reads{},hits{},misses{},hits128{},misses128{},redirects{},verified{},tail_checks{},mutations{},deferred{},native_only{},digest=14695981039346656037ull;Failure failure=Failure::None;};
struct Ticket {U32 owner{},rows{},count{},series{};Addr head{},key{};bool valid{},hit{},fast{};EventPlan event{};};
inline U64 digest_event(U64 h,const OwnerPlan& p,const EventPlan& e)noexcept{
 for(U64 v:{U64(e.event),U64(p.ctor_event),U64(p.id),U64(p.exact),U64(p.type),U64(e.rows),U64(e.key_id),U64(e.key_exact),U64(e.key_type),U64(e.ref_id),U64(e.ref_exact),U64(e.ref_type)})for(unsigned i=0;i<8;++i){h^=(v>>(8*i))&255u;h*=1099511628211ull;}
 return h;
}
template<class Reader>class Stream {
 struct State {Addr head{},last_key{},tail{},tail_data{},previous{},previous_data{};Node anchor{};U32 rows{},count{},last_series{},hits{},misses{},hits128{},misses128{};bool admitted{},threshold_seen{};};
 Reader& r_;std::span<const OwnerPlan> owners_;std::span<const EventPlan> events_;U64 expected_digest_;
 std::vector<State> states_;std::unordered_map<Addr,U32> heads_;
 std::unordered_map<Addr,Identity> seen_;std::unordered_map<Identity,Addr,IdentityHash> ids_;
 std::unordered_set<Addr> owned_;
 Addr current_key_{};Identity current_id_{};U32 series_{};bool novel_{},closed_{},in_flight_{};std::size_t ctor_next_{},next_{};
 static constexpr std::size_t max_cells=8192,max_owned=320000,max_owners=504,max_events=89181;
 bool fail(Failure f)noexcept{if(!failed())stats.failure=f;return false;}
 template<class T>bool fetch(Addr a,T& x)noexcept{if(!a||a%8||a>std::numeric_limits<Addr>::max()-sizeof(T)||stats.reads>=4000000)return fail(Failure::Read);++stats.reads;return r_(a,&x,sizeof x)||fail(Failure::Read);}
 bool match(const Data& d,Addr key,U32 count)noexcept{return d.key==key&&!d.optional&&d.count==count;}
 bool anchor(const State& s)noexcept{Node h{};return (fetch(s.head,h)&&h.data==s.anchor.data&&h.next==s.anchor.next)||fail(Failure::Shape);}
 bool pred(const State& s)noexcept{Node p{};return (s.previous&&fetch(s.previous,p)&&p.data==s.previous_data&&p.next==s.tail)||fail(Failure::Shape);}
 bool live(const State& s)noexcept{Node n{};Data d{};return (s.admitted&&s.rows>=128&&owned_.contains(s.tail)&&owned_.contains(s.tail_data)&&anchor(s)&&pred(s)&&fetch(s.tail,n)&&n.data==s.tail_data&&!n.next&&fetch(n.data,d)&&match(d,s.last_key,s.count))||fail(Failure::Shape);}
 bool own(Addr n,Addr d){if(!n||!d||n==d||owned_.size()>max_owned-2||owned_.contains(n)||owned_.contains(d))return fail(Failure::Alias);return (owned_.insert(n).second&&owned_.insert(d).second)||fail(Failure::Alias);}
 bool build(State& s,U32 event,const OwnerPlan& p,Addr key,bool hit){
  if(s.admitted||s.rows!=128||!s.threshold_seen||event<p.threshold_event||hit||!s.last_key||!s.count)return fail(Failure::Plan);
  const U64 start=stats.reads;std::array<Addr,128> keys{};Addr a=s.head,prev=0,prevdata=0;bool found=false;
  for(U32 i=0;i<128;++i){Node n{};Data d{};if(!fetch(a,n)||!fetch(n.data,d)||!d.key||d.optional||!d.count||!seen_.contains(d.key)||!seen_.at(d.key).ready()||!own(a,n.data))return fail(Failure::Shape);
   keys[i]=d.key;if(d.key==key){if(found||!hit||i!=127)return fail(Failure::Alias);found=true;}
   if(!i)s.anchor=n;
   if(i==127){if(n.next||!match(d,s.last_key,s.count))return fail(Failure::Shape);s.tail=a;s.tail_data=n.data;s.previous=prev;s.previous_data=prevdata;}
   prev=a;prevdata=n.data;a=n.next;
  }
  std::sort(keys.begin(),keys.end());if(std::adjacent_find(keys.begin(),keys.end())!=keys.end()||a||found!=hit)return fail(Failure::Alias);
  s.admitted=true;++stats.builds;stats.build_reads+=stats.reads-start;return true;
 }
 bool append(State& s,Addr key){Node n{},added{};Data d{},ad{};if(!anchor(s)||!pred(s)||!fetch(s.tail,n)||n.data!=s.tail_data||!n.next||!fetch(n.data,d)||!match(d,s.last_key,s.count)||!fetch(n.next,added)||added.next||!fetch(added.data,ad)||!match(ad,key,1)||!own(n.next,added.data))return fail(Failure::Shape);
  s.previous=s.tail;s.previous_data=s.tail_data;s.tail=n.next;s.tail_data=added.data;return true;}
public:
 Stats stats{};
 explicit Stream(Reader& r,std::span<const OwnerPlan> owners,std::span<const EventPlan> events,U64 digest):r_(r),owners_(owners),events_(events),expected_digest_(digest),states_(owners.size()){
  if(owners.empty()||owners.size()>max_owners||events.empty()||events.size()>max_events){fail(Failure::Plan);return;}
  std::array<U32,max_owners> counts{};U32 prev=0;U64 dg=14695981039346656037ull;
  for(std::size_t i=0;i<owners.size();++i){auto p=owners[i];if(!p.ctor_event||p.ctor_event<=prev||p.threshold_event<=p.ctor_event||!p.id||!p.exact||!p.type||p.rows!=p.misses||p.rows<128||p.hits128>p.hits||p.misses128>p.misses){fail(Failure::Plan);return;}prev=p.ctor_event;for(std::size_t j=0;j<i;++j)if(owners[j].id==p.id){fail(Failure::Plan);return;}}
  prev=0;for(auto e:events){if(e.event<=prev||e.owner>=owners.size()||e.rows<128||e.event<owners[e.owner].threshold_event||!Identity{e.key_id,e.key_exact,e.key_type}.ready()||(!Identity{e.ref_id,e.ref_exact,e.ref_type}.ready()&&!Identity{e.ref_id,e.ref_exact,e.ref_type}.empty())){fail(Failure::Plan);return;}++counts[e.owner];prev=e.event;dg=digest_event(dg,owners[e.owner],e);}
  for(std::size_t i=0;i<owners.size();++i)if(counts[i]!=owners[i].misses128){fail(Failure::Plan);return;}
  if(dg!=digest){fail(Failure::Plan);return;}heads_.reserve(owners.size());seen_.reserve(max_cells);ids_.reserve(max_cells);owned_.reserve(max_owned);
 }
 bool failed()const noexcept{return stats.failure!=Failure::None;}bool closed()const noexcept{return closed_;}void stop(Failure f)noexcept{fail(f);}
 bool tracked(Addr h)const noexcept{return !closed_&&!failed()&&heads_.contains(h);}
 bool due(U32 event)const noexcept{return !closed_&&!failed()&&next_<events_.size()&&events_[next_].event==event;}
 Identity current_identity()const noexcept{return current_id_;}
 void barrier()noexcept{current_key_=0;current_id_={};novel_=false;}
 template<class IdentityRead>void cell(Addr key,IdentityRead read)noexcept{
  if(failed()||closed_)return;
  if(key&&key==current_key_)return;
  barrier();current_key_=key;if(!key){stop(Failure::Series);return;}
  ++series_;++stats.series;
  try{if(seen_.contains(key)){++stats.revisits;stop(Failure::Series);return;}if(seen_.size()>=max_cells){stop(Failure::Plan);return;}Identity id{};if(!read(key,id)||!id.ready()){stop(Failure::Identity);return;}auto [i,fresh]=ids_.emplace(id,key);if(!fresh&&i->second!=key){stop(Failure::Alias);return;}if(!seen_.emplace(key,id).second){stop(Failure::Alias);return;}current_id_=id;novel_=true;++stats.cells;}catch(...){stop(Failure::Exception);}
 }
 void mutation(Addr h,Addr key=0,Addr source=0)noexcept{
  if(closed_||failed())return;
  barrier();try{if(key&&!seen_.contains(key)){if(seen_.size()>=max_cells){stop(Failure::Plan);return;}seen_.emplace(key,Identity{});}}catch(...){stop(Failure::Exception);return;}
  if(heads_.contains(h)||(source&&heads_.contains(source))){++stats.mutations;stop(Failure::Mutation);}
 }
 void ctor(U32 event,Addr h,bool known)noexcept{
  if(failed()||closed_)return;
  if(heads_.contains(h)){stop(Failure::Lifetime);return;}
  if(ctor_next_==owners_.size())return;
  if(event>owners_[ctor_next_].ctor_event){stop(Failure::Order);return;}
  if(event!=owners_[ctor_next_].ctor_event)return;
  try{Node n{};if(!known||!fetch(h,n)||n.data||n.next||!heads_.emplace(h,U32(ctor_next_)).second){stop(Failure::Lifetime);return;}states_[ctor_next_].head=h;++ctor_next_;++stats.ctors;}catch(...){stop(Failure::Exception);}
 }
 Ticket predict(U32 event,U32 epoch,Addr h,Addr key,Identity owner,Identity key_now,Identity ref,bool classified,bool ordinary)noexcept{
  Ticket t{};if(closed_||failed())return t;
  if(next_<events_.size()&&event>events_[next_].event){stop(Failure::Order);return t;}
  const bool planned=due(event);const auto at=heads_.find(h);if(at==heads_.end()){if(planned)stop(Failure::Order);return t;}
  try{auto i=at->second;auto& s=states_[i];const auto& p=owners_[i];
   if(epoch!=1||!novel_||key!=current_key_||key_now!=current_id_||owner!=Identity{p.id,p.exact,p.type}||(classified&&(!ordinary||(!ref.ready()&&!ref.empty())))||(planned&&!classified)){stop(Failure::Identity);return t;}
   const bool hit=s.last_series==series_;
   if(hit&&(!s.rows||s.last_key!=key||!s.count||s.count==std::numeric_limits<U32>::max())){stop(Failure::Count);return t;}
   if(!hit&&s.rows>=p.rows){stop(Failure::Count);return t;}
   if(s.rows>=128&&!s.threshold_seen){if(s.rows!=128||event!=p.threshold_event){stop(Failure::Plan);return t;}s.threshold_seen=true;}
   if(s.rows<128&&event>=p.threshold_event){stop(Failure::Plan);return t;}
   const bool fast=!hit&&s.rows>=128;
   EventPlan actual{event,i,s.rows,key_now.id,key_now.exact,key_now.type,ref.id,ref.exact,ref.type};
   if(fast!=planned||(planned&&(!classified||!ordinary||actual!=events_[next_]))){stop(Failure::Order);return t;}
   if(fast&&!s.admitted){if(!build(s,event,p,key,hit))return t;}
   return {i,s.rows,s.count,series_,h,key,true,hit,fast,actual};
  }catch(...){stop(Failure::Exception);return {};}
 }
 Ticket original(U32 event,U32 epoch,Addr h,Addr key,Identity owner,Identity key_now)noexcept{return predict(event,epoch,h,key,owner,key_now,{},false,false);}
 Ticket before(U32 event,U32 epoch,Addr h,Addr key,Identity owner,Identity key_now,Identity ref,bool ordinary)noexcept{return predict(event,epoch,h,key,owner,key_now,ref,true,ordinary);}
 Addr tail(const Ticket& t)noexcept{if(failed()||!t.valid||!t.fast||t.owner>=states_.size())return 0;const auto& s=states_[t.owner];++stats.tail_checks;return s.head==t.head&&s.rows==t.rows&&s.count==t.count&&s.last_key!=t.key&&live(s)?s.tail:0;}
 bool start(const Ticket& t)noexcept{
  if(failed()||in_flight_||!t.valid||!t.fast||!due(t.event.event)||t.event!=events_[next_])return fail(Failure::Order);
  in_flight_=true;++next_;++stats.redirects;stats.digest=digest_event(stats.digest,owners_[t.owner],t.event);return true;
 }
 bool after(const Ticket& t)noexcept{
  if(!t.valid||failed()||t.owner>=states_.size())return false;
  auto& s=states_[t.owner];if(s.head!=t.head||s.rows!=t.rows||s.count!=t.count||t.series!=series_)return fail(Failure::Shape);
  try{
   if(!t.fast)++stats.deferred;
   if(t.hit){++s.count;++s.hits;++stats.hits;if(t.rows>=128){++s.hits128;++stats.hits128;}}
   else{if(t.fast&&(!in_flight_||!append(s,t.key)))return fail(Failure::Shape);++s.rows;s.count=1;s.last_key=t.key;s.last_series=t.series;++s.misses;++stats.misses;if(t.rows>=128){++s.misses128;++stats.misses128;}}
   return true;
  }catch(...){return fail(Failure::Exception);}
 }
 bool finish(const Ticket& t,bool post_ok)noexcept{if(!t.fast||!in_flight_||!next_||t.event!=events_[next_-1])return fail(Failure::Order);in_flight_=false;if(!post_ok||failed())return fail(Failure::Guard);++stats.verified;return true;}
 bool end_record()noexcept{
  if(closed_){return fail(Failure::Order);}closed_=true;barrier();
  if(failed()||in_flight_||next_!=events_.size()||ctor_next_!=owners_.size()||stats.redirects!=events_.size()||stats.verified!=events_.size()||stats.digest!=expected_digest_)return fail(Failure::Final);
  U64 deferred=0,builds=0;
  for(std::size_t i=0;i<owners_.size();++i){const auto& p=owners_[i];const auto& s=states_[i];if(!s.threshold_seen||s.rows!=p.rows||s.hits!=p.hits||s.misses!=p.misses||s.hits128!=p.hits128||s.misses128!=p.misses128)return fail(Failure::Final);
   deferred+=U64(p.hits)+p.misses-p.misses128;
   if(p.misses128){++builds;if(!live(s))return fail(Failure::Final);}else{++stats.native_only;if(s.admitted)return fail(Failure::Final);}
  }
  if(stats.builds!=builds||stats.deferred!=deferred)return fail(Failure::Final);
  return true;
 }
};
}