#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <cstdio>
#include <cstdint>
#include <string>
#include "known-object-list.hpp"
static constexpr wchar_t marker[]=L"CKPE_UIA_Experimental_937";
static constexpr UINT Fill=WM_APP+100,Recreate=WM_APP+101,TestDelete=WM_APP+91;
static HWND target=nullptr;
static bool functional=false,stopRequested=false,recreated=false;
static LARGE_INTEGER freq{};
static long long tick(){LARGE_INTEGER x{};QueryPerformanceCounter(&x);return x.QuadPart;}
static double ms(long long a,long long b){return double(b-a)*1000./freq.QuadPart;}
static HWND makeList(HWND p,int id,bool virt=false){
 auto w=CreateWindowExW(0,WC_LISTVIEWW,L"FixtureList",WS_CHILD|WS_VISIBLE|WS_BORDER|LVS_REPORT|LVS_SHOWSELALWAYS|(virt?LVS_OWNERDATA:0),0,0,800,480,p,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
 if(!w)return nullptr;
 ListView_SetExtendedListViewStyle(w,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
 for(int c=0;c<8;c++){auto name=L"Column "+std::to_wstring(c+1);LVCOLUMNW col{};col.mask=LVCF_TEXT|LVCF_WIDTH;col.pszText=name.data();col.cx=98;if(ListView_InsertColumn(w,c,&col)!=c)return nullptr;}
 return w;
}
static bool populate(HWND w,int n){
 for(int i=0;i<n;i++){std::wstring label=L"Record_"+std::to_wstring(i);LVITEMW item{};item.mask=LVIF_TEXT|LVIF_PARAM;item.iItem=i;item.pszText=label.data();item.lParam=i+1;
  if(ListView_InsertItem(w,&item)!=i)return false;
  for(int c=1;c<8;c++){auto value=L"Field_"+std::to_wstring(c)+L"_"+std::to_wstring(i);ListView_SetItemText(w,i,c,value.data());}
 }
 return true;
}
static bool intact(HWND w,int n){
 if(ListView_GetItemCount(w)!=n)return false;
 for(int i=0;i<n;i++){LVITEMW x{};x.mask=LVIF_PARAM;x.iItem=i;if(!ListView_GetItem(w,&x)||x.lParam!=i+1)return false;}
 return true;
}
static void emitReady(const char* label,HWND h,HWND list,int n){
 std::printf("%s pid=%lu hwnd=%llu list=%llu rows=%d\n",label,GetCurrentProcessId(),(unsigned long long)(uintptr_t)h,(unsigned long long)(uintptr_t)list,n);std::fflush(stdout);
}
static LRESULT CALLBACK wnd(HWND h,UINT m,WPARAM w,LPARAM l){
 if(m==WM_CLOSE||(m==WM_TIMER&&w==40)){stopRequested=true;PostQuitMessage(0);return 0;}
 if(!functional)return DefWindowProcW(h,m,w,l);
 if(m==Fill&&target&&ListView_GetItemCount(target)==0){
  auto t=tick();bool ok=populate(target,1000)&&intact(target,1000)&&GetPropW(target,marker);
  std::printf("filled ok=%d populate_ms=%.3f\n",ok,ms(t,tick()));std::fflush(stdout);
  if(ok)emitReady("FILLED",h,target,1000);else {stopRequested=true;PostQuitMessage(1);}
  return ok?1:0;
 }
 if(m==TestDelete&&target)return ListView_DeleteItem(target,0);
 if(m==Recreate&&target&&!recreated){
  auto* old=static_cast<ck_uia::Provider*>(GetPropW(target,marker));if(!old)return 0;
  old->AddRef();DestroyWindow(target);target=nullptr;
  VARIANT v{};VariantInit(&v);const auto stale=old->GetPropertyValue(UIA_NamePropertyId,&v)==UIA_E_ELEMENTNOTAVAILABLE;VariantClear(&v);old->Release();
  auto replacement=makeList(h,1041);
  bool attached=replacement&&ck_uia::AttachKnownObjectList(h,replacement);
  bool ok=attached&&stale&&populate(replacement,1000)&&intact(replacement,1000);
  target=replacement;recreated=ok;
  std::printf("recreate ok=%d old_provider_stale=%d new_provider_attached=%d\n",ok,stale,attached);std::fflush(stdout);
  if(ok)emitReady("RECREATED",h,target,1000);else {stopRequested=true;PostQuitMessage(1);}
  return ok?1:0;
 }
 return DefWindowProcW(h,m,w,l);
}
int wmain(int argc,wchar_t**argv){
 if(argc!=2)return 2;
 std::wstring mode=argv[1];functional=mode==L"functional";
 bool mta=mode==L"mta",early=mode==L"perf-early";
 if(!functional&&!mta&&!early&&mode!=L"perf-base")return 3;
 if(FAILED(CoInitializeEx(nullptr,mta?COINIT_MULTITHREADED:COINIT_APARTMENTTHREADED))||!QueryPerformanceFrequency(&freq))return 4;
 INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_LISTVIEW_CLASSES};if(!InitCommonControlsEx(&ic))return 5;
 WNDCLASSW wc{};wc.lpfnWndProc=wnd;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"CKPE_Known_List_Fixture";
 if(!RegisterClassW(&wc))return 6;
 auto t=tick();
 HWND h=CreateWindowExW(WS_EX_NOACTIVATE,wc.lpszClassName,L"Localized known ObjectWindow fixture",WS_OVERLAPPEDWINDOW,30,80,820,530,nullptr,nullptr,wc.hInstance,nullptr);
 if(!h)return 7;
 target=makeList(h,1041);if(!target)return 8;
 double creation=ms(t,tick());t=tick();
 auto attached=(functional||early||mta)&&ck_uia::AttachKnownObjectList(h,target);
 double attachMs=ms(t,tick());
 if(mta){
  bool fallback=!attached&&!GetPropW(target,marker)&&populate(target,100)&&intact(target,100);
  std::printf("MTA fallback=%d rows=100\n",fallback);DestroyWindow(h);CoUninitialize();return fallback?0:9;
 }
 if(!functional){
  t=tick();bool ok=populate(target,10000)&&intact(target,10000);double totalCheck=ms(t,tick());
  std::wprintf(L"PERF mode=%ls create_ms=%.3f attach_ms=%.3f fill_plus_native_integrity_ms=%.3f attached=%d all_10000_lparam=%d\n",mode.c_str(),creation,attachMs,totalCheck,attached,ok);
  DestroyWindow(h);CoUninitialize();return ok&&(attached==early)?0:10;
 }
 auto first=GetPropW(target,marker);
 bool idempotent=ck_uia::AttachKnownObjectList(h,target)&&first==GetPropW(target,marker);
 HWND bad=makeList(h,101),virt=makeList(h,1041,true);
 bool wrongID=bad&&!ck_uia::AttachKnownObjectList(h,bad)&&!GetPropW(bad,marker);
 bool ownerData=virt&&!ck_uia::AttachKnownObjectList(h,virt)&&!GetPropW(virt,marker);
 bool wrongParent=!ck_uia::AttachKnownObjectList(bad,target);
 if(bad)DestroyWindow(bad);if(virt)DestroyWindow(virt);
 std::printf("EMPTY attach=%d attach_ms=%.3f count=%d idempotent=%d wrong_id_rejected=%d owner_data_rejected=%d wrong_parent_rejected=%d\n",attached,attachMs,ListView_GetItemCount(target),idempotent,wrongID,ownerData,wrongParent);std::fflush(stdout);
 if(!attached||!idempotent||!wrongID||!ownerData||!wrongParent||ListView_GetItemCount(target)!=0)return 11;
 ShowWindow(h,SW_SHOWNOACTIVATE);UpdateWindow(h);
 emitReady("EMPTY_READY",h,target,0);
 SetTimer(h,40,35000,nullptr);
 MSG msg{};while(!stopRequested){auto r=GetMessageW(&msg,nullptr,0,0);if(r<=0)break;TranslateMessage(&msg);DispatchMessageW(&msg);}
 KillTimer(h,40);
 bool ok=recreated&&target&&intact(target,1000);
 std::printf("final recreated=%d integrity=%d\n",recreated,ok);DestroyWindow(h);CoUninitialize();return ok?0:12;
}