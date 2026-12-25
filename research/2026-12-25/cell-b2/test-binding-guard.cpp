#include "binding-guard.hpp"
#include <iostream>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
using lean::Addr;using lean::Binding;using lean::GuardState;
void check(bool ok,const char* label){if(!ok){std::cerr<<"FAIL "<<label<<"\n";std::exit(1);}}
constexpr Binding b{0x100000000ull,0x200000000ull,0x300000000ull};constexpr Addr manager=0x400000000ull,zero=0x500000000ull,pools=0x600000000ull;
struct Reader {struct Value{Addr v{};std::size_t bytes{};};std::unordered_map<Addr,Value> m;unsigned reads{};
 template<class T>void put(Addr a,T v){m[a]={Addr(v),sizeof(T)};}
 bool operator()(Addr a,void* out,std::size_t n)noexcept{++reads;auto i=m.find(a);if(i==m.end()||i->second.bytes!=n)return false;std::memcpy(out,&i->second.v,n);return true;}
};
Reader valid(){Reader r;r.put(b.fall+0xea3b8,b.common+0x50ed0);r.put(b.common+0x1e6fe0,b.common+0x1983b8);r.put(b.common+0x1983b8,b.common+0x50bd0);r.put(b.base+0x3d27c3c,std::uint32_t(2));r.put(b.common+0x1ecf98,manager);r.put(manager+8,zero);r.put(manager+0x2f60,pools);return r;}
int main(){auto r=valid();auto g=lean::dynamic_values(r,b,true);check(g==GuardState{manager,zero,pools}&&r.reads==7,"all seven live values exact");
 r=valid();check(!lean::dynamic_values(r,b,false).ready()&&r.reads==0,"unverified cached lease fail closed");r=valid();check(!lean::dynamic_values(r,{},true).ready()&&r.reads==0,"invalid boundary binding");
 const Addr addr[]={b.fall+0xea3b8,b.common+0x1e6fe0,b.common+0x1983b8,b.base+0x3d27c3c,b.common+0x1ecf98,manager+8,manager+0x2f60};
 for(auto a:addr){r=valid();r.m.at(a).v=0;check(!lean::dynamic_values(r,b,true).ready(),"zero or wrong live pointer/state rejects");r=valid();r.m.erase(a);check(!lean::dynamic_values(r,b,true).ready(),"failed current read rejects");}
 r=valid();r.m.at(b.common+0x1ecf98).v=manager+1;check(!lean::dynamic_values(r,b,true).ready(),"misaligned manager");r=valid();r.m.at(manager+0x2f60).v=pools+16;auto changed=lean::dynamic_values(r,b,true);check(changed.ready()&&changed!=g,"live manager readiness pointer change must fail pre/post equality");
 std::cout<<"PASS cached boundary predicate: 7 exact live checked values, invalid lease/binding, each value mismatch/unreadable, manager alignment, pre/post readiness identity.\n";}