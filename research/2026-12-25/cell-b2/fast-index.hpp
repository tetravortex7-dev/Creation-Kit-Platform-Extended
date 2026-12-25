#pragma once
#include "shadow.hpp"
#include <unordered_set>

namespace perf {
using usage::Addr;
using U64=std::uint64_t;
using usage::Node;
using usage::Data;
using usage::Path;
struct Counters {
 U64 calls{},cold{},warm{},hits{},misses{},redirects{},append{},empty{},invalidations{},clears{},reads{},scans{},nodes{},read_fail{},mismatch{},cap{},exception{},special{},unknown{};
};
struct Limits {std::size_t heads=3,keys=65536,nodes=16384;U64 reads=4000000;};
struct Entry {Addr node{},prev{},data{},next{};std::uint32_t count{};};
inline bool same_node(const Node&a,const Node&b)noexcept{return a.data==b.data&&a.next==b.next;}
inline bool same_entry(const Entry&a,const Entry&b)noexcept{return a.node==b.node&&a.prev==b.prev&&a.data==b.data&&a.next==b.next&&a.count==b.count;}
struct Ticket {Addr head{},key{},arg{};Entry entry{};bool valid{},hit{},warm{};};
template<class Reader>
class Index {
 struct List {
  std::unordered_map<Addr,Entry> first;
  Addr tail{},tail_prev{};
  Node anchor{},tail_node{};
  Data tail_data{};
 };
 Reader& reader_;Limits limits_;
 std::unordered_map<Addr,List> lists_;
 std::size_t keys_{};
 bool failed_{};
 bool clear_fail(U64 Counters::* m)noexcept{++(metrics.*m);stop();return false;}
 template<class T>bool fetch(Addr p,T& x)noexcept{
  if(!p||p>std::numeric_limits<Addr>::max()-sizeof(T))return clear_fail(&Counters::read_fail);
  if(metrics.reads>=limits_.reads)return clear_fail(&Counters::cap);
  ++metrics.reads;
  if(!reader_(p,&x,sizeof x))return clear_fail(&Counters::read_fail);
  return true;
 }
 bool build(Addr h){
  if(lists_.size()>=limits_.heads)return clear_fail(&Counters::cap);
  List l{};std::unordered_set<Addr> seen;Addr prev=0;std::size_t count=0;
  ++metrics.scans;
  for(Addr a=h;a;){
   if(++count>limits_.nodes||!seen.insert(a).second)return clear_fail(&Counters::cap);
   Node n{};Data d{};
   if(!fetch(a,n))return false;
   ++metrics.nodes;
   if(a==h)l.anchor=n;
   if(n.data){
    if(!fetch(n.data,d))return false;
    if(d.key&&!d.optional&&!l.first.contains(d.key)){
     if(keys_+l.first.size()>=limits_.keys)return clear_fail(&Counters::cap);
     l.first.try_emplace(d.key,Entry{a,prev,n.data,n.next,d.count});
    }
   }
   l.tail=a;l.tail_prev=prev;l.tail_node=n;l.tail_data=d;prev=a;a=n.next;
  }
  if(!l.tail)return clear_fail(&Counters::mismatch);
  auto size=l.first.size();
  if(!lists_.try_emplace(h,std::move(l)).second)return clear_fail(&Counters::mismatch);
  keys_+=size;return true;
 }
 bool anchor_ok(Addr h,const List& l)noexcept{
  Node n{};if(!fetch(h,n))return false;
  if(!same_node(n,l.anchor))return clear_fail(&Counters::mismatch);
  return true;
 }
 bool live(Addr h,Addr k,const Entry& e,std::uint32_t expected)noexcept{
  Node n{},p{};Data d{};
  if(!e.node||!e.data||!fetch(e.node,n))return false;
  if(n.data!=e.data||n.next!=e.next)return clear_fail(&Counters::mismatch);
  if(e.prev){
   if(!fetch(e.prev,p))return false;
   if(p.next!=e.node)return clear_fail(&Counters::mismatch);
  }else if(e.node!=h)return clear_fail(&Counters::mismatch);
  if(!fetch(e.data,d))return false;
  if(d.key!=k||d.optional||d.count!=expected)return clear_fail(&Counters::mismatch);
  return true;
 }
 bool appended(Addr h,Addr k,List& l)noexcept{
  try{
   Node prev{},n{};Data d{};
   const Addr old_tail=l.tail;
   const Node old=l.tail_node;
   if(!fetch(old_tail,prev))return false;
   Addr inserted=old_tail,previous=l.tail_prev;
   if(old.data){
    Data old_data{};if(!fetch(old.data,old_data))return false;
    if(old_data.key!=l.tail_data.key||old_data.optional!=l.tail_data.optional||old_data.count!=l.tail_data.count)return clear_fail(&Counters::mismatch);
    if(prev.data!=old.data||!prev.next||prev.next==old_tail)return clear_fail(&Counters::mismatch);
    inserted=prev.next;previous=old_tail;
    if(!fetch(inserted,n))return false;
    if(!old_data.optional){auto i=l.first.find(old_data.key);if(i!=l.first.end()&&i->second.node==old_tail)i->second.next=inserted;}
   }else{
    if(old.next||prev.next)return clear_fail(&Counters::mismatch);
    n=prev;
   }
   if(n.next||!n.data)return clear_fail(&Counters::mismatch);
   if(!fetch(n.data,d))return false;
   if(d.key!=k||d.optional||d.count!=1)return clear_fail(&Counters::mismatch);
   if(keys_>=limits_.keys)return clear_fail(&Counters::cap);
   if(!l.first.try_emplace(k,Entry{inserted,previous,n.data,n.next,1}).second)return clear_fail(&Counters::mismatch);
   ++keys_;
   if(old_tail==h)l.anchor=prev;
   l.tail=inserted;l.tail_prev=previous;l.tail_node=n;l.tail_data=d;
   ++metrics.append;if(!old.data)++metrics.empty;
   if(!anchor_ok(h,l))return false;
   return true;
  }catch(...){return clear_fail(&Counters::exception);}
 }
public:
 Counters metrics{};
 explicit Index(Reader& r,Limits l={}):reader_(r),limits_(l){}
 bool failed()const noexcept{return failed_;}
 void clear()noexcept{lists_.clear();keys_=0;++metrics.clears;}
 void stop()noexcept{failed_=true;clear();}
 std::size_t heads()const noexcept{return lists_.size();}
 std::size_t keys()const noexcept{return keys_;}
 void invalidate(Addr h)noexcept{
  ++metrics.invalidations;auto i=lists_.find(h);
  if(i!=lists_.end()){keys_-=i->second.first.size();lists_.erase(i);}
 }
 Path classify(Addr opt)noexcept{
  if(failed_)return Path::Unknown;
  if(!opt)return Path::Ordinary;
  if(opt>std::numeric_limits<Addr>::max()-0x18){++metrics.unknown;stop();return Path::Unknown;}
  std::uint32_t f{};Addr e{};
  if(!fetch(opt+0x10,f))return Path::Unknown;
  if(f&0x4000)return Path::Ordinary;
  if(!fetch(opt+0x18,e))return Path::Unknown;
  if(!e)return Path::Ordinary;
  for(unsigned i=0;i<32;++i){
   if(!e||e>std::numeric_limits<Addr>::max()-0x18||!fetch(e+8,f)){++metrics.unknown;stop();return Path::Unknown;}
   if(!(f&0x4000u)){
    std::uint8_t c{};if(!fetch(e+0x18,c))return Path::Unknown;
    if(c){++metrics.special;return Path::Special;}return Path::Ordinary;
   }
   Addr next{};if(!fetch(e+0x10,next)||next==e){++metrics.unknown;stop();return Path::Unknown;}e=next;
  }
  ++metrics.unknown;stop();return Path::Unknown;
 }
 Ticket before(Addr h,Addr key,Path p)noexcept{
  Ticket t{h,key,h};++metrics.calls;
  if(failed_)return t;
  if(p!=Path::Ordinary||!h||!key){invalidate(h);if(p==Path::Unknown)stop();return t;}
  try{
   auto i=lists_.find(h);
   t.warm=i!=lists_.end();
   if(!t.warm){
    ++metrics.cold;if(!build(h))return t;i=lists_.find(h);
   }else ++metrics.warm;
   if(i==lists_.end()){clear_fail(&Counters::mismatch);return t;}
   auto& l=i->second;
   if(!anchor_ok(h,l))return t;
   auto e=l.first.find(key);
   if(e!=l.first.end()){
    t.hit=true;t.entry=e->second;
    if(!live(h,key,t.entry,t.entry.count))return t;
    ++metrics.hits;
    if(t.warm)t.arg=t.entry.node;
   }else{
    ++metrics.misses;Node tail{};
    if(!fetch(l.tail,tail))return t;
    if(!same_node(tail,l.tail_node)||tail.next){clear_fail(&Counters::mismatch);return t;}
   }
   t.valid=true;return t;
  }catch(...){clear_fail(&Counters::exception);return t;}
 }
 bool after(const Ticket& t,Addr actual_arg)noexcept{
  if(!t.valid||failed_)return false;
  if(actual_arg!=t.head&&actual_arg!=t.arg)return clear_fail(&Counters::mismatch);
  if(!t.hit&&actual_arg!=t.head)return clear_fail(&Counters::mismatch);
  auto i=lists_.find(t.head);
  if(i==lists_.end())return clear_fail(&Counters::mismatch);
  auto& l=i->second;
  if(t.hit){
   auto j=l.first.find(t.key);
   if(j==l.first.end()||!same_entry(j->second,t.entry))return clear_fail(&Counters::mismatch);
   if(!anchor_ok(t.head,l)||!live(t.head,t.key,t.entry,std::uint32_t(t.entry.count+1u)))return false;
   ++j->second.count;if(t.entry.node==l.tail)++l.tail_data.count;
   if(actual_arg!=t.head)++metrics.redirects;
   return true;
  }
  return appended(t.head,t.key,l);
 }
};
}

