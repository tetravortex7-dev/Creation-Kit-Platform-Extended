#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
namespace guardobs {
using U32=std::uint32_t;
struct Event {U32 event,gen,key,opt,rows,key_id,key_exact,key_type,opt_id,opt_exact,opt_type;bool operator==(const Event&)const=default;};
struct Transform {std::size_t offset,length;std::array<unsigned char,5> stock;const char* label;};
struct ByteMismatch {std::size_t offset{};unsigned char raw{},observed{};};
struct Comparison {
 bool plan_ok=true,raw_exact=true,known_only=true,all_documented=false;
 U32 raw_groups{},stock_groups{},unexpected_groups{};
 std::size_t unexpected_total{},saved{};
 std::array<ByteMismatch,32> unexpected{};
 void bad(std::size_t i,unsigned char raw,unsigned char seen)noexcept{
  ++unexpected_total;if(saved<unexpected.size())unexpected[saved++]={i,raw,seen};
  known_only=false;
 }
};
template<std::size_t N>Comparison exact(const unsigned char(&raw)[N],const std::array<unsigned char,N>& actual)noexcept{
 Comparison r{};
 for(std::size_t i=0;i<N;++i)if(raw[i]!=actual[i]){r.raw_exact=false;r.bad(i,raw[i],actual[i]);}
 return r;
}
template<std::size_t N,std::size_t K>Comparison known(const unsigned char(&raw)[N],const std::array<unsigned char,N>& actual,const Transform(&groups)[K])noexcept{
 static_assert(K>0&&K<32);
 Comparison r{};std::array<bool,N> covered{};
 for(std::size_t k=0;k<K;++k){
  const auto& g=groups[k];
  if(!g.length||g.length>g.stock.size()||g.offset>N||g.length>N-g.offset){r.plan_ok=false;r.known_only=false;return r;}
  bool before=true,stock=true,no_overlap=true,different=false;
  for(std::size_t j=0;j<g.length;++j){
   const auto i=g.offset+j;no_overlap=no_overlap&&!covered[i];covered[i]=true;
   before=before&&raw[i]==actual[i];stock=stock&&g.stock[j]==actual[i];different=different||raw[i]!=g.stock[j];
  }
  if(!no_overlap||!different){r.plan_ok=false;r.known_only=false;return r;}
  if(before)r.raw_groups|=U32(1)<<k;
  else if(stock){r.stock_groups|=U32(1)<<k;r.raw_exact=false;}
  else{
   r.unexpected_groups|=U32(1)<<k;r.raw_exact=false;r.known_only=false;
   for(std::size_t j=0;j<g.length;++j){const auto i=g.offset+j;if(raw[i]!=actual[i])r.bad(i,raw[i],actual[i]);}
  }
 }
 for(std::size_t i=0;i<N;++i)if(!covered[i]&&raw[i]!=actual[i]){r.raw_exact=false;r.bad(i,raw[i],actual[i]);}
 r.all_documented=r.known_only&&r.stock_groups==((U32(1)<<K)-1);
 return r;
}
}
