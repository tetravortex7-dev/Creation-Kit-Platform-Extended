#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>
#include <unordered_map>
#include <utility>
#include <limits>
#include <algorithm>
#include <array>
#include <memory>

namespace usage {
using Addr = std::uintptr_t;
struct Node { Addr data{}, next{}; };
struct Data { Addr key{}, optional{}; std::uint32_t count{}, unused{}; };
static_assert(sizeof(Node)==16 && sizeof(Data)==24 && offsetof(Data,count)==16);
enum class Path { Ordinary, Special, Unknown };
enum class Cap { Heads, Keys, Nodes, Reads, Strata };
struct Metrics {
 std::uint64_t adds{},candidate{},null_key{},null_head{},optional{},generic_optional{},special{},unknown{},invalidations{},foreign{},reentrant{},cold{},warm{},hits{},misses{},mismatch{},post_mismatch{},read_fail{},budget_fail{},exceptions{},nodes_scanned{},native_visits{},candidate_visits{},completed{},reads{},add_ticks{},shadow_ticks{};
 std::uint64_t skipped_admission{},admitted_sample{},admitted_hot{},admitted_slow{},evictions{},evicted_keys{},stats_collisions{},cap_heads{},cap_keys{},cap_nodes{},cap_reads{},cap_strata{},native_visits_all{},native_model_calls{},max_native_ticks{},candidate_native_ticks{},removes{},clears{},copies{},other_adds{};
};
struct Limits {
 std::size_t heads=2048, keys=65536, nodes=16384;
 std::uint64_t reads=2000000, stratum_calls=0, admission_stride=1, hot_count=16, slow_ticks=0;
};
struct Row { Addr node{}; Node n{}; Data d{}; };
struct Scan { std::vector<Row> rows; Addr tail{},match{}; std::uint32_t match_count{}; std::size_t examined{}; };
struct Ticket { Addr head{},key{}; Scan before; bool valid=false,warm=false; };
struct Stratum {
 std::uint64_t index{};
 Metrics begin{},end{};
 std::size_t max_nodes{},peak_heads{},peak_keys{};
 std::uint64_t max_native_ticks{};
 bool stopped{},fatal{};
};

template<class Reader>
class Shadow {
 static constexpr std::size_t hot_slots=4096, max_strata=128;
 struct List { std::unordered_map<Addr,Addr> first; Addr tail{};std::uint64_t last{}; };
 struct Hot {Addr head{};std::uint64_t count{},max_ticks{};};
 std::unordered_map<Addr,List> lists_;
 std::unique_ptr<std::array<Hot,hot_slots>> hot_;
 std::unique_ptr<std::array<Stratum,max_strata>> history_;
 std::size_t keys_=0,history_size_=0;
 Limits limits_;
 Reader& reader_;
 Metrics epoch_begin_{};
 std::uint64_t epoch_=0,epoch_max_ticks_=0;
 std::size_t max_nodes_=0,peak_heads_=0,peak_keys_=0;
 bool stopped_=false,fatal_=false,history_full_=false;
 static std::uint64_t mix(std::uint64_t x) noexcept {
  x^=x>>30;x*=0xbf58476d1ce4e5b9ull;x^=x>>27;x*=0x94d049bb133111ebull;x^=x>>31;return x;
 }
 void clear_cache() noexcept {lists_.clear();keys_=0;}
 void suspend_epoch() noexcept {stopped_=true;clear_cache();}
 void peaks()noexcept{
  peak_heads_=std::max(peak_heads_,lists_.size());
  peak_keys_=std::max(peak_keys_,keys_);
 }
 Stratum snapshot()const noexcept{return {epoch_,epoch_begin_,metrics,max_nodes_,peak_heads_,peak_keys_,epoch_max_ticks_,stopped_,fatal_};}
 bool cap(Cap reason)noexcept{
  ++metrics.budget_fail;
  switch(reason){
   case Cap::Heads:++metrics.cap_heads;break;
   case Cap::Keys:++metrics.cap_keys;break;
   case Cap::Nodes:++metrics.cap_nodes;break;
   case Cap::Reads:++metrics.cap_reads;break;
   case Cap::Strata:++metrics.cap_strata;break;
  }
  suspend_epoch();
  return false;
 }
 bool read_failure()noexcept{++metrics.read_fail;stop();return false;}
 void rotate_if_needed()noexcept{
  if(!limits_.stratum_calls||!metrics.candidate||metrics.candidate%limits_.stratum_calls||history_full_)return;
  if(history_size_>=max_strata){
   history_full_=true;cap(Cap::Strata);stop();return;
  }
  (*history_)[history_size_++]=snapshot();
  ++epoch_;
  clear_cache();hot_->fill({});
  epoch_begin_=metrics;epoch_max_ticks_=0;max_nodes_=peak_heads_=peak_keys_=0;
  stopped_=fatal_;
 }
 Hot* hot_entry(Addr h,bool create)noexcept{
  if(!h)return nullptr;
  auto& e=(*hot_)[mix(h>>3)&(hot_slots-1)];
  if(e.head!=h){
   if(!create)return nullptr;
   if(e.head)++metrics.stats_collisions;
   e={h,0,0};
  }
  return &e;
 }
 bool sample_head(Addr h)const noexcept{
  return limits_.admission_stride!=0 && (limits_.admission_stride==1 || mix((h>>3)^mix(epoch_+0x4f46c4d6ull))%limits_.admission_stride==0);
 }
 bool evict(Addr excluded)noexcept{
  auto victim=lists_.end();
  for(auto i=lists_.begin();i!=lists_.end();++i)
   if(i->first!=excluded&&(victim==lists_.end()||i->second.last<victim->second.last))victim=i;
  if(victim==lists_.end())return false;
  auto n=victim->second.first.size();
  ++metrics.evictions;metrics.evicted_keys+=n;keys_-=n;lists_.erase(victim);
  return true;
 }
 bool make_room(std::size_t heads,std::size_t keys,Addr excluded=0)noexcept{
  if(heads>limits_.heads)return cap(Cap::Heads);
  if(keys>limits_.keys)return cap(Cap::Keys);
  while(lists_.size()>limits_.heads-heads||keys_>limits_.keys-keys){
   if(!evict(excluded))return cap(lists_.size()>limits_.heads-heads?Cap::Heads:Cap::Keys);
  }
  return true;
 }
 template<class T> bool fetch(Addr a,T& out) noexcept {
  if(!a || a>std::numeric_limits<Addr>::max()-sizeof(T))return read_failure();
  if(metrics.reads-epoch_begin_.reads>=limits_.reads)return cap(Cap::Reads);
  ++metrics.reads;
  if(!reader_(a,&out,sizeof out))return read_failure();
  return true;
 }
 bool scan(Addr h,Addr key,Scan& s) {
  for(Addr a=h;a;) {
   if(s.rows.size()>=limits_.nodes)return cap(Cap::Nodes);
   Row r{};r.node=a;
   if(!fetch(a,r.n))return false;
   if(r.n.data && !fetch(r.n.data,r.d))return false;
   s.rows.push_back(r);++metrics.nodes_scanned;
   max_nodes_=std::max(max_nodes_,s.rows.size());
   if(!s.match) {
    ++s.examined;
    if(r.n.data && r.d.key==key && !r.d.optional){
     s.match=r.n.data;s.match_count=r.d.count;
    }
   }
   s.tail=a;
   a=r.n.next;
  }
  return !s.rows.empty();
 }
 bool build(Addr h,const Scan& s) {
  List l{};l.tail=s.tail;l.last=metrics.candidate;
  for(const auto& r:s.rows){
   if(r.n.data && !r.d.optional) {
    if(l.first.find(r.d.key)==l.first.end()){
     if(l.first.size()>=limits_.keys)return cap(Cap::Keys);
     l.first.try_emplace(r.d.key,r.n.data);
    }
   }
  }
  if(!make_room(1,l.first.size()))return false;
  keys_+=l.first.size();lists_.try_emplace(h,std::move(l));peaks();
  return true;
 }
 static bool same_row(const Row&a,const Row&b,bool ignore_count=false) noexcept {
  return a.node==b.node && a.n.data==b.n.data && a.n.next==b.n.next &&
   (!a.n.data || (a.d.key==b.d.key && a.d.optional==b.d.optional &&
   (ignore_count || a.d.count==b.d.count)));
 }
 bool post_ok(const Ticket&t,const Scan& after) const noexcept {
  auto& before=t.before;
  if(before.rows.empty()||after.rows.empty())return false;
  if(before.match){
   if(after.rows.size()!=before.rows.size()||after.match!=before.match||
      after.match_count!=std::uint32_t(before.match_count+1u)||after.tail!=before.tail)return false;
   for(std::size_t i=0;i<before.rows.size();++i)
    if(!same_row(before.rows[i],after.rows[i],before.rows[i].n.data==before.match))return false;
   return true;
  }
  if(!after.match||after.match_count!=1)return false;
  const auto& old_tail=before.rows.back();
  const bool empty_tail=!old_tail.n.data;
  const auto old_size=before.rows.size();
  if(after.rows.size()!=old_size+(empty_tail?0u:1u))return false;
  for(std::size_t i=0;i+1<old_size;++i)
   if(!same_row(before.rows[i],after.rows[i]))return false;
  const auto& current_old_tail=after.rows[old_size-1];
  const auto& inserted=after.rows.back();
  if(inserted.n.data!=after.match || inserted.d.key!=t.key || inserted.d.optional || inserted.n.next)return false;
  if(empty_tail)return current_old_tail.node==old_tail.node;
  return current_old_tail.node==old_tail.node &&
   current_old_tail.n.data==old_tail.n.data && current_old_tail.d.key==old_tail.d.key &&
   current_old_tail.d.optional==old_tail.d.optional && current_old_tail.d.count==old_tail.d.count &&
   current_old_tail.n.next==inserted.node;
 }
public:
 Metrics metrics{};
 explicit Shadow(Reader& r, Limits limits={}) : hot_(std::make_unique<std::array<Hot,hot_slots>>()),history_(std::make_unique<std::array<Stratum,max_strata>>()),limits_(limits),reader_(r) {}
 void clear_scope_cache() noexcept {clear_cache();hot_->fill({});}
 bool stopped() const noexcept {return stopped_;}
 bool fatal()const noexcept{return fatal_;}
 std::size_t tracked_heads()const noexcept{return lists_.size();}
 std::size_t tracked_keys()const noexcept{return keys_;}
 std::uint64_t epoch()const noexcept{return epoch_;}
 std::size_t strata_count()const noexcept{return history_size_+(metrics.candidate>epoch_begin_.candidate?1u:0u);}
 template<class F>void for_strata(F f)const{
  for(std::size_t i=0;i<history_size_;++i)f((*history_)[i]);
  if(metrics.candidate>epoch_begin_.candidate)f(snapshot());
 }
 void stop() noexcept {if(fatal_)return;fatal_=true;suspend_epoch();hot_->fill({});}
 void reset() noexcept {clear_cache();hot_->fill({});stopped_=fatal_=history_full_=false;metrics={};epoch_begin_={};history_size_=0;epoch_=epoch_max_ticks_=0;max_nodes_=peak_heads_=peak_keys_=0;}
 void invalidate(Addr h) noexcept {
  ++metrics.invalidations;
  auto i=lists_.find(h);
  if(i!=lists_.end()){keys_-=i->second.first.size();lists_.erase(i);}
  if(auto* e=hot_entry(h,false))*e={};
 }
 void record_native_time(Addr h,std::uint64_t ticks,bool candidate)noexcept{
  if(!candidate)return;
  metrics.candidate_native_ticks+=ticks;
  metrics.max_native_ticks=std::max(metrics.max_native_ticks,ticks);epoch_max_ticks_=std::max(epoch_max_ticks_,ticks);
  if(!stopped_)if(auto* e=hot_entry(h,false))e->max_ticks=std::max(e->max_ticks,ticks);
 }
 Path classify(Addr opt) noexcept {
  if(!opt)return Path::Ordinary;
  if(opt>std::numeric_limits<Addr>::max()-0x18)return Path::Unknown;
  std::uint32_t flags=0;Addr entry=0;
  if(!fetch(opt+0x10,flags))return Path::Unknown;
  if(flags&0x4000u)return Path::Ordinary;
  if(!fetch(opt+0x18,entry))return Path::Unknown;
  if(!entry)return Path::Ordinary;
  for(unsigned i=0;i<32;++i){
   if(!entry||entry>std::numeric_limits<Addr>::max()-0x18||!fetch(entry+8,flags))return Path::Unknown;
   if(!(flags&0x4000u)){
    std::uint8_t c{};
    return fetch(entry+0x18,c)?(c?Path::Special:Path::Ordinary):Path::Unknown;
   }
   Addr next{};
   if(!fetch(entry+0x10,next)||next==entry)return Path::Unknown;
   entry=next;
  }
  return Path::Unknown;
 }
 Ticket before(Addr head,Addr key,Addr opt,bool candidate) noexcept {
  Ticket t{};t.head=head;t.key=key;
  if(candidate)rotate_if_needed();
  ++metrics.adds;
  if(opt)++metrics.optional;
  if(!candidate){++metrics.other_adds;invalidate(head);return t;}
  ++metrics.candidate;
  if(!head){++metrics.null_head;return t;}
  if(!key){++metrics.null_key;return t;}
  if(stopped_)return t;
  auto i=lists_.find(head);
  t.warm=i!=lists_.end();
  auto* h=hot_entry(head,true);
  ++h->count;
  bool sampled=sample_head(head);
  bool hot=limits_.hot_count&&h->count>=limits_.hot_count;
  bool slow=limits_.slow_ticks&&h->max_ticks>=limits_.slow_ticks;
  if(!t.warm&&!sampled&&!hot&&!slow){++metrics.skipped_admission;return t;}
  const auto path=classify(opt);
  if(path!=Path::Ordinary){
   if(path==Path::Special)++metrics.special;else ++metrics.unknown;
   invalidate(head);return t;
  }
  if(opt)++metrics.generic_optional;
  try{
   Addr predicted=0,pred_tail=0;
   if(t.warm){
    ++metrics.warm;
    auto k=i->second.first.find(key);
    if(k!=i->second.first.end())predicted=k->second;
    pred_tail=i->second.tail;i->second.last=metrics.candidate;
   }else{
    ++metrics.cold;
    if(slow)++metrics.admitted_slow;else if(hot)++metrics.admitted_hot;else ++metrics.admitted_sample;
   }
   if(!scan(head,key,t.before))return t;
   if(t.warm && (predicted!=t.before.match||pred_tail!=t.before.tail)){
    ++metrics.mismatch;stop();return t;
   }
   if(!t.warm&&!build(head,t.before))return t;
   t.valid=true;
   return t;
  }catch(...){++metrics.exceptions;stop();return t;}
 }
 void after(Ticket& t) noexcept {
  if(!t.valid||stopped_)return;
  try{
   Scan now;
   if(!scan(t.head,t.key,now))return;
   if(!post_ok(t,now)){++metrics.post_mismatch;stop();return;}
   auto i=lists_.find(t.head);
   if(i==lists_.end()){++metrics.post_mismatch;stop();return;}
   if(!t.before.match){
    if(!make_room(0,1,t.head))return;
    i=lists_.find(t.head);
    auto [it,inserted]=i->second.first.try_emplace(t.key,now.match);
    if(!inserted && it->second!=now.match){++metrics.post_mismatch;stop();return;}
    if(inserted)++keys_;
   }
   i->second.tail=now.tail;i->second.last=metrics.candidate;peaks();
   ++metrics.completed;
   if(t.before.match)++metrics.hits;else ++metrics.misses;
   const auto visits=t.before.examined+(t.before.match?0:t.before.rows.size()-1);
   metrics.native_visits_all+=visits;++metrics.native_model_calls;
   if(t.warm){metrics.native_visits+=visits;metrics.candidate_visits+=1;}
  }catch(...){++metrics.exceptions;stop();}
 }
};
}


