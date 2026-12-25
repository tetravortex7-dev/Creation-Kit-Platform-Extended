#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <cstdio>
#include <cwchar>
#include "known-object-list.hpp"

enum class RuntimeCase { Valid, Bstr, Variant, UnsignedLong, Rank2, Short, LongArray, LowerBound, Empty, Null, Failure };
class FakeFragment final : public IRawElementProviderSimple, public IRawElementProviderFragment {
 ULONG refs=1;
 RuntimeCase mode;
 SAFEARRAY* validId;
public:
 FakeFragment(RuntimeCase c,SAFEARRAY* v):mode(c),validId(v){}
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID i,void** out) override {
  if(!out)return E_POINTER;*out=nullptr;
  if(IsEqualIID(i,__uuidof(IUnknown))||IsEqualIID(i,__uuidof(IRawElementProviderSimple)))
   *out=static_cast<IRawElementProviderSimple*>(this);
  else if(IsEqualIID(i,__uuidof(IRawElementProviderFragment)))
   *out=static_cast<IRawElementProviderFragment*>(this);
  else return E_NOINTERFACE;
  AddRef();return S_OK;
 }
 ULONG STDMETHODCALLTYPE AddRef() override{return ++refs;}
 ULONG STDMETHODCALLTYPE Release() override{return --refs;}
 ULONG references() const{return refs;}
 HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions*)override{return E_NOTIMPL;}
 HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID,IUnknown**)override{return E_NOTIMPL;}
 HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID,VARIANT*)override{return E_NOTIMPL;}
 HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple**)override{return E_NOTIMPL;}
 HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection,IRawElementProviderFragment**)override{return E_NOTIMPL;}
 HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect*)override{return E_NOTIMPL;}
 HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY**)override{return E_NOTIMPL;}
 HRESULT STDMETHODCALLTYPE SetFocus()override{return E_NOTIMPL;}
 HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot**)override{return E_NOTIMPL;}
 HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out)override{
  if(!out)return E_POINTER;*out=nullptr;
  switch(mode){
   case RuntimeCase::Valid:return SafeArrayCopy(validId,out);
   case RuntimeCase::Bstr:*out=SafeArrayCreateVector(VT_BSTR,0,5);break;
   case RuntimeCase::Variant:*out=SafeArrayCreateVector(VT_VARIANT,0,5);break;
   case RuntimeCase::UnsignedLong:*out=SafeArrayCreateVector(VT_UI4,0,5);break;
   case RuntimeCase::Rank2:{SAFEARRAYBOUND b[2]{{5,0},{1,0}};*out=SafeArrayCreate(VT_I4,2,b);break;}
   case RuntimeCase::Short:*out=SafeArrayCreateVector(VT_I4,0,4);break;
   case RuntimeCase::LongArray:*out=SafeArrayCreateVector(VT_I4,0,6);break;
   case RuntimeCase::LowerBound:*out=SafeArrayCreateVector(VT_I4,1,5);break;
   case RuntimeCase::Empty:*out=SafeArrayCreateVector(VT_I4,0,0);break;
   case RuntimeCase::Null:return S_OK;
   case RuntimeCase::Failure:*out=SafeArrayCreateVector(VT_I4,0,5);return E_FAIL;
  }
  return *out?S_OK:E_OUTOFMEMORY;
 }
};

int wmain(){
 if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
 INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_LISTVIEW_CLASSES};if(!InitCommonControlsEx(&ic))return 3;
 WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"CKPE_P1_Unit_Fixture";
 if(!RegisterClassW(&wc))return 4;
 HWND parent=CreateWindowExW(WS_EX_NOACTIVATE,wc.lpszClassName,L"Fixture",WS_OVERLAPPEDWINDOW,0,0,700,500,nullptr,nullptr,wc.hInstance,nullptr);
 HWND list=parent?CreateWindowExW(0,WC_LISTVIEWW,L"",WS_CHILD|LVS_REPORT,0,0,700,400,parent,(HMENU)(INT_PTR)1041,wc.hInstance,nullptr):nullptr;
 if(!list)return 5;
 wchar_t column[]=L"Name";LVCOLUMNW col{};col.mask=LVCF_TEXT|LVCF_WIDTH;col.pszText=column;col.cx=100;if(ListView_InsertColumn(list,0,&col)!=0)return 6;
 if(!ck_uia::AttachKnownObjectList(parent,list))return 7;
 for(int i=0;i<2;i++){wchar_t text[20]{};swprintf(text,20,L"Record_%d",i);LVITEMW item{};item.mask=LVIF_TEXT|LVIF_PARAM;item.iItem=i;item.pszText=text;item.lParam=i+1;if(ListView_InsertItem(list,&item)!=i)return 8;}
 auto* provider=static_cast<ck_uia::Provider*>(GetPropW(list,L"CKPE_UIA_Experimental_937"));if(!provider)return 9;
 VARIANT empty{};VariantInit(&empty);IRawElementProviderSimple* row=nullptr;
 if(FAILED(provider->FindItemByProperty(nullptr,0,empty,&row))||!row)return 10;
 IRawElementProviderFragment* fragment=nullptr;if(FAILED(row->QueryInterface(__uuidof(IRawElementProviderFragment),(void**)&fragment))||!fragment)return 11;
 SAFEARRAY* id=nullptr;if(FAILED(fragment->GetRuntimeId(&id))||!id)return 12;fragment->Release();
 struct Case{RuntimeCase mode;const char* name;}cases[]={
  {RuntimeCase::Bstr,"VT_BSTR"},{RuntimeCase::Variant,"VT_VARIANT"},{RuntimeCase::UnsignedLong,"VT_UI4"},{RuntimeCase::Rank2,"rank2"},{RuntimeCase::Short,"short4"},{RuntimeCase::LongArray,"long6"},
  {RuntimeCase::LowerBound,"lower1"},{RuntimeCase::Empty,"empty"},{RuntimeCase::Null,"null"},{RuntimeCase::Failure,"HRESULT_failure"}
 };
 int failures=0;
 for(const auto& c:cases){
  FakeFragment f(c.mode,id);IRawElementProviderSimple* out=row;
  auto hr=provider->FindItemByProperty(&f,0,empty,&out);
  bool ok=hr==E_INVALIDARG&&!out&&f.references()==1;
  std::printf("invalid_runtime_id %s rejected=%d hr=0x%08lx\n",c.name,ok,(unsigned long)hr);
  if(!ok){++failures;if(out&&out!=row)out->Release();}
 }
 FakeFragment good(RuntimeCase::Valid,id);IRawElementProviderSimple* next=nullptr;
 auto hr=provider->FindItemByProperty(&good,0,empty,&next);VARIANT name{};VariantInit(&name);
 bool valid=SUCCEEDED(hr)&&next&&SUCCEEDED(next->GetPropertyValue(UIA_NamePropertyId,&name))&&name.vt==VT_BSTR&&name.bstrVal&&!wcscmp(name.bstrVal,L"Record_1")&&good.references()==1;
 std::printf("valid_runtime_id accepted_next_record1=%d\n",valid);if(!valid)++failures;VariantClear(&name);if(next)next->Release();
 VARIANT selector{};VariantInit(&selector);selector.vt=VT_I4;selector.lVal=123;IRawElementProviderSimple* out=row;
 bool badSelector=provider->FindItemByProperty(nullptr,UIA_NamePropertyId,selector,&out)==E_INVALIDARG&&!out;
 std::printf("invalid_selector_variant rejected=%d\n",badSelector);if(!badSelector){++failures;if(out&&out!=row)out->Release();}
 SafeArrayDestroy(id);row->Release();DestroyWindow(parent);CoUninitialize();std::printf("P1 total_failures=%d\n",failures);return failures?13:0;
}