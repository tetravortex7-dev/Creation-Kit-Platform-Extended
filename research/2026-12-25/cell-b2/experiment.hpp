#pragma once
#include "shadow.hpp"
#include <array>
#include <cstring>
#include <unordered_set>
#include <cstdio>
#include <string>
#include <tuple>

namespace experiment {
using usage::Addr;
using U64=std::uint64_t;
struct Form {
 Addr vtable{};
 std::uint32_t flags{},id{},exact{};
 std::uint8_t type{};
 Addr entry{};
};
struct Observed {Form owner{},key{},ref{};bool valid{};};
struct Owner {
 Addr address{};
 Form form{};
 U64 calls{},records{},native{},record_native{},sequence=14695981039346656037ull;
 U64 verified{},redirected{},ordinary{},special{},unknown{},misses{},mismatches{},unstable{},sampled{},sample_verified{},index_verified{},wrapper_ticks{};
};
struct Plan {
 std::uint32_t id{};
 unsigned type{};
 std::uint32_t exact{};
 U64 records{},sequence{};
};
enum class Kind : unsigned {Any=1,Owner=2,Cell=4,Reference=8};
enum class Failure : unsigned {None, BadForm, OwnerLimit, OwnerAlias, BadLookup, RowLimit, Read, Cycle, BadRow, Sink, SelectedMismatch, Sequence, Budget, Poison, UnexpectedType};
struct Stats {
 U64 candidates{},record_candidates{},outside_records{},reads{},owners{},rows{},failed{},sequence=14695981039346656037ull,unresolved{},pointer_changes{},id_conflicts{};
 U64 temporary_owner{},temporary_arg{};
 U64 snapshot_ticks{},candidate_ticks{},record_ticks{},overhead_ticks{},proof_ticks{},redirect_ticks{};
 Failure failure=Failure::None;
};
struct Limits {
 std::size_t owners=250000,rows=2000000,list=16384,forms=2000000,plan=8;
};
inline U64 hash_word(U64 h,U64 word)noexcept{
 for(unsigned i=0;i<8;++i){h^=(word>>(8*i))&255u;h*=1099511628211ull;}
 return h;
}
inline U64 hash_form(U64 h,const Form& f)noexcept{
 h=hash_word(h,f.id);h=hash_word(h,f.type);h=hash_word(h,f.exact);return h;
}
inline bool same_form(const Form& a,const Form& b)noexcept{return a.id==b.id&&a.type==b.type&&a.exact==b.exact&&a.vtable==b.vtable;}
inline bool same_plan(const Plan&a,const Owner& b)noexcept{return a.id==b.form.id&&a.type==b.form.type&&a.exact==b.form.exact&&a.records==b.records&&a.sequence==b.sequence;}
template<class Reader>
class Census {
 Reader& reader_;
 Limits lim_;
 Addr image_start_{},image_end_{},rdata_start_{},rdata_end_{};
 struct VInfo {unsigned mask{};std::uint32_t exact{};};
 std::unordered_map<Addr,VInfo> vtables_;
 std::unordered_map<std::uint32_t,Owner> entries_;
 std::unordered_map<std::uint32_t,Addr> forms_;
 template<class T>bool fetch(Addr a,T& out)noexcept{
  if(!a||a>std::numeric_limits<Addr>::max()-sizeof(T)){fail(Failure::Read);return false;}
  ++stats.reads;
  if(!reader_(a,&out,sizeof out)){fail(Failure::Read);return false;}
  return true;
 }
 bool in_rdata(Addr a,std::size_t n)const noexcept{return a>=rdata_start_&&a<rdata_end_&&n<=rdata_end_-a;}
 bool in_image(Addr a,std::size_t n)const noexcept{return a>=image_start_&&a<image_end_&&n<=image_end_-a;}
 bool offset(std::uint32_t r,std::size_t n,Addr& p)const noexcept{
  if(!r||r>image_end_-image_start_||n>image_end_-image_start_-r)return false;
  p=image_start_+r;return true;
 }
 VInfo rtti(Addr v)noexcept{
  if(!image_start_)return {v?31u:0u,0};
  try{
   auto q=vtables_.find(v);if(q!=vtables_.end())return q->second;
   if(v<8||!in_rdata(v-8,16))return {};
   Addr col{};
   std::array<std::uint32_t,6> a{};
   if(!fetch(v-8,col)||!in_rdata(col,sizeof a)||!fetch(col,a)||a[0]!=1||a[1]!=0||a[2]!=0||a[5]!=col-image_start_)return {};
   Addr h{};std::array<std::uint32_t,4> ch{};
   if(!offset(a[4],sizeof ch,h)||!in_rdata(h,sizeof ch)||!fetch(h,ch)||!ch[2]||ch[2]>256)return {};
   Addr arr{};
   if(!offset(ch[3],std::size_t(ch[2])*4,arr)||!in_rdata(arr,std::size_t(ch[2])*4))return {};
   unsigned mask=0;
   for(std::uint32_t i=0;i<ch[2];++i){
    std::uint32_t br{};Addr b{};std::array<std::uint32_t,6> bc{};
    if(!fetch(arr+i*4,br)||!offset(br,sizeof bc,b)||!in_rdata(b,sizeof bc)||!fetch(b,bc))return {};
    Addr td{};
    if(!offset(bc[0],16,td)||!in_image(td,16))return {};
    if(bc[0]==0x3c80350&&bc[2]==0x30&&bc[3]==0xffffffffu&&bc[4]==0)mask|=16;
    if(bc[2]!=0||bc[3]!=0xffffffffu||bc[4]!=0)continue;
    if(bc[0]==0x3c7c938)mask|=1;
    if(bc[0]==0x3c802f8)mask|=2;
    if(bc[0]==0x3c89560)mask|=4;
    if(bc[0]==0x3c7e5b0)mask|=8;
   }
   if(vtables_.size()>=4096)return {};
   Addr td{};if(!offset(a[3],16,td)||!in_image(td,16))return {};
   const VInfo vi{mask,a[3]};vtables_.try_emplace(v,vi);return vi;
  }catch(...){return {};}
 }
public:
 Stats stats{};
 explicit Census(Reader& r,Limits l={},Addr begin=0,Addr end=0,Addr rd_begin=0,Addr rd_end=0):reader_(r),lim_(l),image_start_(begin),image_end_(end),rdata_start_(rd_begin),rdata_end_(rd_end){}
 void fail(Failure f)noexcept{if(stats.failure==Failure::None)stats.failure=f;++stats.failed;}
 bool good()const noexcept{return stats.failure==Failure::None;}
 std::size_t size()const noexcept{return entries_.size();}
 const auto& entries()const noexcept{return entries_;}
 bool read_form(Addr p,Form& f,Kind kind=Kind::Any,bool allow_zero=false)noexcept {
  f={};
  if(!p||p>std::numeric_limits<Addr>::max()-0x28||p%8){fail(Failure::BadForm);return false;}
  std::array<unsigned char,0x28> x{};
  if(!fetch(p,x))return false;
  std::memcpy(&f.vtable,x.data(),sizeof(Addr));
  std::memcpy(&f.flags,x.data()+0x10,4);
  std::memcpy(&f.id,x.data()+0x14,4);
  f.type=x[0x26];std::memcpy(&f.entry,x.data()+0x18,sizeof(Addr));
  if((!f.id&&!allow_zero)||!f.type){fail(Failure::BadForm);return false;}
  const auto vi=rtti(f.vtable);f.exact=vi.exact;
  if(!(vi.mask&1)||!(vi.mask&unsigned(kind))||(kind==Kind::Owner&&(vi.mask&18)!=18)){fail(Failure::UnexpectedType);return false;}
  return true;
 }
 Owner* register_owner(Addr h)noexcept{
  if(!good()||h<0x30)return nullptr;
  Form f{};if(!read_form(h-0x30,f,Kind::Owner))return nullptr;
  try{auto i=entries_.find(f.id);if(i==entries_.end()){if(entries_.size()>=lim_.owners){fail(Failure::OwnerLimit);return nullptr;}i=entries_.try_emplace(f.id,Owner{h-0x30,f}).first;stats.owners=entries_.size();}
   else if(!same_form(i->second.form,f)||i->second.address!=h-0x30){++stats.id_conflicts;fail(Failure::OwnerAlias);return nullptr;}
   return &i->second;
  }catch(...){fail(Failure::OwnerLimit);return nullptr;}
 }
 Owner* observe(Addr h,Addr k,Addr opt,U64 record,Observed* observed=nullptr)noexcept{
  if(observed)*observed={};
  ++stats.candidates;
  if(record)++stats.record_candidates;else ++stats.outside_records;
  if(!good())return nullptr;
  Form f{},key{},ref{};
  if(h<0x30||!read_form(h-0x30,f,Kind::Owner,true)){fail(Failure::BadForm);return nullptr;}
  if(!f.id){++stats.temporary_owner;++stats.unresolved;return nullptr;}
  if(!read_form(k,key,Kind::Cell,true))return nullptr;
  if(opt&&!read_form(opt,ref,Kind::Reference,true))return nullptr;
  if(observed)*observed=Observed{f,key,ref,true};
  try{
   auto i=entries_.find(f.id);
   if(i==entries_.end()){
    if(entries_.size()>=lim_.owners){fail(Failure::OwnerLimit);return nullptr;}
    i=entries_.try_emplace(f.id,Owner{h-0x30,f}).first;
    stats.owners=entries_.size();
   }else if(!same_form(i->second.form,f)||i->second.address!=h-0x30){
    ++stats.id_conflicts;fail(Failure::OwnerAlias);return nullptr;
   }
   auto& owner=i->second;++owner.calls;
   if(!key.id||(opt&&!ref.id)){++owner.unstable;++stats.temporary_arg;}
   if(record){
    ++owner.records;
    auto& a=owner.sequence;a=hash_word(a,record);a=hash_form(a,key);a=hash_form(a,ref);a=hash_word(a,ref.flags&0x4000u);
   }
   auto& a=stats.sequence;a=hash_word(a,record);a=hash_form(a,f);a=hash_form(a,key);a=hash_form(a,ref);a=hash_word(a,ref.flags&0x4000u);
   return &owner;
  }catch(...){fail(Failure::OwnerLimit);return nullptr;}
 }
 void timing(Owner* o,bool record,U64 ticks)noexcept{
  stats.candidate_ticks+=ticks;if(record)stats.record_ticks+=ticks;
  if(o){o->native+=ticks;if(record)o->record_native+=ticks;}
 }
 std::vector<Plan> plan()const {
  std::vector<const Owner*> hot;
  for(const auto& [id,o]:entries_)if(o.records>=32&&o.record_native&&!o.unstable)hot.push_back(&o);
  std::sort(hot.begin(),hot.end(),[](auto a,auto b){if(a->record_native!=b->record_native)return a->record_native>b->record_native;return a->form.id<b->form.id;});
  if(hot.size()>lim_.plan)hot.resize(lim_.plan);
  std::vector<Plan> out;out.reserve(hot.size());
  for(auto* e:hot)out.push_back({e->form.id,e->form.type,e->form.exact,e->records,e->sequence});
  return out;
 }
 const Owner* find(std::uint32_t id)const noexcept{auto i=entries_.find(id);return i==entries_.end()?nullptr:&i->second;}
 template<class Lookup>bool checked_id(Addr addr,Lookup& lookup,Form& f,Kind kind)noexcept{
  f={};if(!addr)return true;
  if(!read_form(addr,f,kind))return false;
  try{
   auto i=forms_.find(f.id);
   if(i!=forms_.end()){
    if(i->second!=addr){fail(Failure::OwnerAlias);return false;}
    return true;
   }
   if(forms_.size()>=lim_.forms){fail(Failure::RowLimit);return false;}
   Addr actual=lookup(f.id);
   if(actual!=addr){++stats.unresolved;fail(Failure::BadLookup);return false;}
   forms_.try_emplace(f.id,addr);return true;
  }catch(...){fail(Failure::RowLimit);return false;}
 }
 template<class Lookup,class Sink>bool snapshot(Lookup lookup,Sink sink)noexcept{
  if(!good()||entries_.empty()||stats.temporary_owner){if(good())fail(Failure::BadLookup);return false;}
  try{
   std::vector<std::uint32_t> ids;ids.reserve(entries_.size());
   for(auto& [id,o]:entries_)ids.push_back(id);
   std::sort(ids.begin(),ids.end());
   forms_.clear();
   for(auto id:ids){
    const auto& owner=entries_.at(id);Addr p=lookup(id);
    if(!p){++stats.unresolved;fail(Failure::BadLookup);return false;}
    if(p!=owner.address){++stats.pointer_changes;fail(Failure::OwnerAlias);return false;}
    Form f{};
    if(!read_form(p,f,Kind::Owner)||!same_form(owner.form,f)){fail(Failure::BadLookup);return false;}
    if(p>std::numeric_limits<Addr>::max()-0x30){fail(Failure::Read);return false;}
    if(!sink('O',f.id,unsigned(f.type),f.exact,U64(0),unsigned(0),std::uint32_t(0),unsigned(0),std::uint32_t(0),std::uint32_t(0),unsigned(0),std::uint32_t(0),std::uint32_t(0))){fail(Failure::Sink);return false;}
    Addr a=p+0x30;
    std::unordered_set<Addr> seen;
    for(U64 idx=0;a;++idx){
     if(idx>=lim_.list||stats.rows>=lim_.rows){fail(Failure::RowLimit);return false;}
     if(!seen.insert(a).second){fail(Failure::Cycle);return false;}
     usage::Node n{};usage::Data d{};Form k{},o{};
     if(!fetch(a,n))return false;
     if(n.data){
      if(!fetch(n.data,d))return false;
      if(!checked_id(d.key,lookup,k,Kind::Cell)||!checked_id(d.optional,lookup,o,Kind::Reference))return false;
     }
     if(!sink('R',f.id,unsigned(f.type),f.exact,idx,unsigned(n.data!=0),k.id,unsigned(k.type),k.exact,o.id,unsigned(o.type),o.exact,d.count)){fail(Failure::Sink);return false;}
     ++stats.rows;a=n.next;
    }
   }
   return true;
  }catch(...){fail(Failure::RowLimit);return false;}
 }
};
inline Addr first_node(const usage::Scan& s)noexcept{
 if(!s.match)return 0;
 for(const auto& r:s.rows)if(r.n.data==s.match)return r.node;
 return 0;
}
inline bool eligible(const usage::Ticket& t)noexcept{
 return t.valid&&t.warm&&t.before.match&&first_node(t.before)!=0;
}
}


