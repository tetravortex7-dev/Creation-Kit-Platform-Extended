#include "allocator-signatures.hpp"
#include "guard-transforms.hpp"
#include "test-raw-add.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <iostream>
#include <cstdlib>
void check(bool ok,const char* label){if(!ok){std::cerr<<"FAIL "<<label<<"\n";std::exit(1);}}
using Bytes=std::array<unsigned char,std::size(pilot_signature::nativeAddExact)>;
bool guard_exact(const Bytes& b){return std::memcmp(b.data(),pilot_signature::nativeAddExact,b.size())==0;}
int main(){
 static_assert(std::size(RawAddFixture)==411&&std::size(pilot_signature::nativeAddExact)==411&&std::size(StockTransforms)==8);
 Bytes raw{};std::copy(std::begin(RawAddFixture),std::end(RawAddFixture),raw.begin());
 Bytes full=raw;
 for(const auto& g:StockTransforms){
  check(g.offset+g.length<=full.size()&&g.length<=g.stock.size(),"documented offsets bounded");
  std::copy_n(g.stock.begin(),g.length,full.begin()+g.offset);
 }
 check(guard_exact(full)&&!guard_exact(raw),"exact observed full stock accepted, original raw rejected");
 unsigned changed=0;
 for(std::size_t i=0;i<raw.size();++i)changed+=raw[i]!=full[i];
 check(changed==28,"only exact 28 changed bytes");
 for(unsigned mask=0;mask<256;++mask){
  auto m=raw;
  for(unsigned i=0;i<8;++i)if(mask&(1u<<i)){
   const auto& g=StockTransforms[i];std::copy_n(g.stock.begin(),g.length,m.begin()+g.offset);
  }
  check(guard_exact(m)==(mask==255),"every partial/mixed transform rejected");
 }
 unsigned long long mutations=0;
 for(std::size_t i=0;i<full.size();++i){
  auto b=full;
  for(unsigned v=0;v<256;++v)if(v!=full[i]){
   b[i]=static_cast<unsigned char>(v);check(!guard_exact(b),"every changed byte at every offset rejected");++mutations;
  }
 }
 check(mutations==411ULL*255,"all one-byte alternatives tested");
 for(std::size_t o:{std::size_t(218),std::size_t(350)}){
  std::int32_t rel{};check(full[o]==0xe8,"exact direct native allocator call");
  std::memcpy(&rel,full.data()+o+1,4);
  check(static_cast<std::int64_t>(0x7098f0+o+5)+rel==0x1ffc100,"direct allocation lands at same approved native allocator entry");
 }
 std::cout<<"PASS exact 411-byte observed stock Add signature: 255 partial/raw masks rejected, "<<mutations<<" single-byte alternatives rejected, both native direct allocation targets unchanged semantically.\n";
}
