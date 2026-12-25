#pragma once
#include "stream.hpp"
namespace lean {
struct Binding {Addr base{},fall{},common{};bool ready()const noexcept{return base&&fall&&common;}bool operator==(const Binding&)const=default;};
template<class Reader>GuardState dynamic_values(Reader& reader,const Binding& b,bool valid_lease)noexcept{
 if(!valid_lease||!b.ready())return {};
 const auto base=b.base,fall=b.fall,common=b.common;
 if(base>std::numeric_limits<Addr>::max()-0x3d27c40u||fall>std::numeric_limits<Addr>::max()-0xea3c0u||common>std::numeric_limits<Addr>::max()-0x1ecfa0u)return {};
 Addr iat{},vt{},fn{},manager{},zero{},pools{};std::uint32_t native_state{};
 if(!reader(fall+0xea3b8,&iat,sizeof iat)||iat!=common+0x50ed0||
    !reader(common+0x1e6fe0,&vt,sizeof vt)||vt!=common+0x1983b8||
    !reader(vt,&fn,sizeof fn)||fn!=common+0x50bd0||
    !reader(base+0x3d27c3c,&native_state,sizeof native_state)||native_state!=2||
    !reader(common+0x1ecf98,&manager,sizeof manager)||!manager||manager%16||manager>std::numeric_limits<Addr>::max()-0x2f68u||
    !reader(manager+8,&zero,sizeof zero)||!reader(manager+0x2f60,&pools,sizeof pools)||!zero||!pools)return {};
 return {manager,zero,pools};
}
}