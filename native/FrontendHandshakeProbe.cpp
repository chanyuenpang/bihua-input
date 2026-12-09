#define UNICODE
#define _UNICODE
#include <windows.h>
#include <msctf.h>
#include <richedit.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <iostream>
using Microsoft::WRL::ComPtr;
static const CLSID service={0xe7917d61,0x9cf4,0x5902,{0xb4,0x72,0xcc,0x3a,0x5c,0xcc,0x78,0x4d}};
static const GUID profile={0xe1358019,0xe9eb,0x5647,{0xb6,0x39,0x13,0x75,0x24,0x7a,0xe4,0x2a}};
int wmain(int argc,wchar_t** argv){
  if(argc!=2)return 2;
  CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
  ComPtr<ITfThreadMgr> manager;ComPtr<ITfInputProcessorProfileMgr> profiles;
  auto hr=CoCreateInstance(CLSID_TF_ThreadMgr,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&manager));
  TfClientId id=0;if(SUCCEEDED(hr))hr=manager->Activate(&id);
  if(SUCCEEDED(hr))hr=CoCreateInstance(CLSID_TF_InputProcessorProfiles,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&profiles));
  LoadLibraryW(L"msftedit.dll");
  HWND host=CreateWindowExW(0,L"STATIC",L"Bihua private handshake context",WS_POPUP,0,0,100,100,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
  HWND field=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|WS_VISIBLE|ES_MULTILINE,0,0,100,100,host,nullptr,GetModuleHandleW(nullptr),nullptr);
  SendMessageW(field,EM_SETEDITSTYLE,SES_USECTF,SES_USECTF);SetFocus(field);
  auto contextUntil=GetTickCount64()+2000;
  bool contextReady=false;
  do {MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}ComPtr<ITfDocumentMgr> doc;ComPtr<ITfContext> context;contextReady=manager&&SUCCEEDED(manager->GetFocus(&doc))&&doc&&SUCCEEDED(doc->GetTop(&context))&&context;if(!contextReady){SetFocus(nullptr);SetFocus(field);Sleep(10);}}while(!contextReady&&GetTickCount64()<contextUntil);
  const HRESULT initializationHr=hr;
  if(SUCCEEDED(hr))hr=profiles->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR,0x0804,service,profile,nullptr,TF_IPPMF_FORPROCESS|TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
  ComPtr<ITfCompartmentMgr> compartments;ComPtr<ITfCompartment> open;
  if(manager&&SUCCEEDED(manager.As(&compartments))&&SUCCEEDED(compartments->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE,&open))){VARIANT value{};value.vt=VT_I4;value.lVal=1;open->SetValue(id,&value);}
  auto tipWindow=[]()->HWND{
    HWND window=nullptr;
    while((window=FindWindowExW(HWND_MESSAGE,window,L"BihuaMouseTargetV1",nullptr))){
      DWORD pid=0;auto thread=GetWindowThreadProcessId(window,&pid);
      if(pid!=GetCurrentProcessId()||thread!=GetCurrentThreadId())continue;
      wchar_t path[32768]{};GetModuleFileNameW(reinterpret_cast<HMODULE>(GetClassLongPtrW(window,GCLP_HMODULE)),path,32768);
      if(std::wstring(path).find(L"0.5.16")!=std::wstring::npos)return window;
    }
    return nullptr;
  };
  ComPtr<ITfKeystrokeMgr> keys;HRESULT keyHr=manager?manager.As(&keys):E_FAIL;
  BOOL eaten=FALSE;
  // Profile activation and TSF sink installation complete through the STA queue.
  // Refocus the owned RichEdit after activation; never instantiate a second TIP.
  SetFocus(nullptr);SetFocus(field);
  const HRESULT firstActivationHr=hr;unsigned activationAttempts=1;
  ULONGLONG nextProbe=0,nextActivation=GetTickCount64()+250;
  auto pump=[&](){
    MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
    if(SUCCEEDED(initializationHr)&&profiles&&hr!=S_OK&&GetTickCount64()>=nextActivation){
      ++activationAttempts;
      nextActivation=GetTickCount64()+250;
      hr=profiles->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR,0x0804,service,profile,nullptr,TF_IPPMF_FORPROCESS|TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
      SetFocus(nullptr);SetFocus(field);
    }
    if(keys&&GetTickCount64()>=nextProbe){
      nextProbe=GetTickCount64()+250;
      keyHr=keys->TestKeyDown(VK_F23,1|(0x6d<<16),&eaten);
      keyHr=keys->TestKeyUp(VK_F23,static_cast<LPARAM>(0xc06d0001u),&eaten);
    }
  };
  auto until=GetTickCount64()+3500;
  do{pump();Sleep(5);}while(GetTickCount64()<until);
  HMODULE library=nullptr;
  if(auto window=tipWindow())library=reinterpret_cast<HMODULE>(GetClassLongPtrW(window,GCLP_HMODULE));
  wchar_t module[32768]{};
  if(library)GetModuleFileNameW(library,module,32768);
  char utf8[131072]{};WideCharToMultiByte(CP_UTF8,0,module,-1,utf8,sizeof(utf8),nullptr,nullptr);
  std::string escaped;for(char c:std::string(utf8)){if(c=='\\'||c=='"')escaped+='\\';escaped+=c;}
  bool pass=hr==S_OK&&library&&std::wstring(module).find(L"0.5.16")!=std::wstring::npos;
  {std::ofstream output{std::filesystem::path(argv[1])};output<<"{\"result\":\""<<(pass?"PASS":"FAIL")<<"\",\"bits\":"<<sizeof(void*)*8<<",\"context_ready\":"<<(contextReady?"true":"false")<<",\"key_hresult\":"<<keyHr<<",\"first_activation_hresult\":"<<firstActivationHr<<",\"activation_attempts\":"<<activationAttempts<<",\"hresult\":"<<hr<<",\"module\":\""<<escaped<<"\"}";}
  // Keep this real TSF session alive for the installer's bounded QUERY audit.
  until=GetTickCount64()+8000;
  while(pass&&GetTickCount64()<until){pump();Sleep(10);}
  keys.Reset();DestroyWindow(host);if(manager)manager->Deactivate();profiles.Reset();manager.Reset();CoUninitialize();return pass?0:1;
}
