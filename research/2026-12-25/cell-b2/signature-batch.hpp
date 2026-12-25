#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
namespace signature_batch {
using Addr=std::uintptr_t;
template<class Reader,std::size_t N>bool exact(Reader& read,Addr a,const unsigned char(&sig)[N])noexcept{
 if(!a||a>std::numeric_limits<Addr>::max()-(N-1))return false;
 unsigned char b[N]{};return read(a,b,N)&&std::memcmp(b,sig,N)==0;
}
template<class Reader,std::size_t C,std::size_t S,std::size_t M>bool common_exact(Reader& read,Addr c,const unsigned char(&ctor)[C],Addr s,const unsigned char(&singleton)[S],Addr m,const unsigned char(&memalloc)[M],std::size_t page)noexcept{
 static_assert(C==119&&S==8&&M==645);
 constexpr std::size_t span=904;
 if(page==4096&&c&&c<=std::numeric_limits<Addr>::max()-(span-1)&&m==c+128&&s==c+896&&c/page==(c+span-1)/page){
  unsigned char b[span]{};
  return read(c,b,span)&&std::memcmp(b,ctor,C)==0&&std::memcmp(b+896,singleton,S)==0&&std::memcmp(b+128,memalloc,M)==0;
 }
 return exact(read,c,ctor)&&exact(read,s,singleton)&&exact(read,m,memalloc);
}
}