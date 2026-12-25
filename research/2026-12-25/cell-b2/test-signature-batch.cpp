#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdlib>
#include <cstdio>
#include <array>
#include <utility>
#include "signature-batch.hpp"
#include "allocator-signatures.hpp"
using namespace pilot_signature;
using signature_batch::Addr;
void check(bool v,const char* what){if(!v){std::fprintf(stderr,"FAIL %s\n",what);std::exit(1);}}
struct Reader {
 unsigned calls{};std::size_t last{};bool fail{};
 bool operator()(Addr a,void* b,std::size_t n)noexcept{
  ++calls;last=n;if(fail)return false;
  SIZE_T got=0;return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(a),b,n,&got)&&got==n;
 }
};
bool run(Reader& r,unsigned char* c,std::size_t page=4096){
 auto a=reinterpret_cast<Addr>(c);
 return signature_batch::common_exact(r,a,commonCtorExact,a+896,commonSingletonExact,a+128,commonMemAllocExact,page);
}
void fill(unsigned char* c){
 std::memcpy(c,commonCtorExact,sizeof commonCtorExact);std::memcpy(c+896,commonSingletonExact,sizeof commonSingletonExact);
 std::memcpy(c+128,commonMemAllocExact,sizeof commonMemAllocExact);
}
int main(){
 SYSTEM_INFO info{};GetSystemInfo(&info);check(info.dwPageSize==4096,"expected page size");
 auto* base=static_cast<unsigned char*>(VirtualAlloc(nullptr,3*4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));check(base!=nullptr,"own test allocation");
 auto* c=base+0xb50;fill(c);
 Reader r{};check(run(r,c)&&r.calls==1&&r.last==904,"exact 904 byte batch");
 r={};check(run(r,c,8192)&&r.calls==3,"non-pinned page separate exact reads");
 const std::array<std::pair<unsigned,std::size_t>,3> spans{{{0,sizeof commonCtorExact},{896,sizeof commonSingletonExact},{128,sizeof commonMemAllocExact}}};
 unsigned mismatches=0;
 for(auto [offset,n]:spans)for(std::size_t i=0;i<n;++i){
  c[offset+i]^=1;r={};check(!run(r,c)&&r.calls==1,"every required byte enforced");
  r={};check(!run(r,c,8192)&&r.calls>=1&&r.calls<=3,"separate mismatch agrees");c[offset+i]^=1;++mismatches;
 }
 c[119]^=1;c[773]^=1;r={};check(run(r,c)&&r.calls==1,"uncompared gaps not interpreted");
 r={};r.fail=true;check(!run(r,c)&&r.calls==1,"failed batch not retried");
 DWORD saved=0,discard=0;check(VirtualProtect(base,4096,PAGE_NOACCESS,&saved)!=0,"own noaccess");
 r={};check(!run(r,c)&&r.calls==1,"inaccessible batch rejected, no fallback");check(VirtualProtect(base,4096,saved,&discard)!=0,"own restore");
 auto* crossing=base+4096-120;fill(crossing);r={};check(run(r,crossing)&&r.calls==3,"cross-page only separate reads");
 check(VirtualProtect(base+4096,4096,PAGE_NOACCESS,&saved)!=0,"own adjacent noaccess");
 r={};check(!run(r,crossing)&&r.calls==2,"separate first readable then inaccessible rejected");
 check(VirtualProtect(base+4096,4096,saved,&discard)!=0,"own adjacent restored");
 crossing=base+4096-60;fill(crossing);check(VirtualProtect(base+4096,4096,PAGE_NOACCESS,&saved)!=0,"own partial noaccess");
 r={};check(!run(r,crossing)&&r.calls==1,"partial checked read fails closed");check(VirtualProtect(base+4096,4096,saved,&discard)!=0,"own partial restore");
 check(VirtualFree(base,0,MEM_RELEASE)!=0,"own test release");
 std::printf("PASS exact common batch: %u byte mismatches + equal separate path, gaps, inaccessible/partial, no retry, cross-page fallback\n",mismatches);
}