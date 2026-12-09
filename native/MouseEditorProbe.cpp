#define UNICODE
#define _UNICODE
#include <windows.h>
#include <msctf.h>
#include <richedit.h>
#include <string>
#include <fstream>
#include <filesystem>
#include <wrl/client.h>
#include <shellapi.h>
#pragma comment(lib,"shell32.lib")
using Microsoft::WRL::ComPtr;
static HWND field{},host{};static ComPtr<ITfThreadMgr> manager;static std::filesystem::path report;static HRESULT activate_result=E_PENDING;
static WNDPROC original_field_proc{};
static unsigned returns=0,keypad_returns=0,return_chars=0,return_ups=0;
static bool send_mode=false,last_down_eaten=false,last_up_eaten=false;
static bool self_test=false,symbols_verified=false,capsule_verified=false,idle_hidden=false;
static bool shift_test=false,commit_test=false;
static bool commit_candidate_seen=false;
static unsigned shift_ready_polls=0;
static int self_stage=0,self_result=0;
static LRESULT CALLBACK field_proc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp){
  if(message==WM_KEYDOWN&&wp==VK_RETURN){++returns;if(lp&(1L<<24))++keypad_returns;if(send_mode)return 0;}
  if(message==WM_KEYUP&&wp==VK_RETURN)++return_ups;
  if(message==WM_CHAR&&wp==L'\r'){++return_chars;if(send_mode)return 0;}
  return CallWindowProcW(original_field_proc,hwnd,message,wp,lp);
}
static std::string json_escape(const char* text){
  std::string result;
  for(const unsigned char ch:std::string(text)){
    if(ch=='"'||ch=='\\'){result+='\\';result+=ch;}
    else if(ch=='\r')result+="\\r";
    else if(ch=='\n')result+="\\n";
    else if(ch=='\t')result+="\\t";
    else if(ch>=0x20)result+=ch;
  }
  return result;
}
static const CLSID service={0xe7917d61,0x9cf4,0x5902,{0xb4,0x72,0xcc,0x3a,0x5c,0xcc,0x78,0x4d}};
static const GUID profile={0xe1358019,0xe9eb,0x5647,{0xb6,0x39,0x13,0x75,0x24,0x7a,0xe4,0x2a}};
static HRESULT activate(){ComPtr<ITfInputProcessorProfileMgr> profiles;auto hr=CoCreateInstance(CLSID_TF_InputProcessorProfiles,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&profiles));if(FAILED(hr))return hr;return profiles->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR,0x0804,service,profile,nullptr,TF_IPPMF_FORPROCESS|TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);}
static void snapshot(){
  ComPtr<ITfDocumentMgr> document;ComPtr<ITfContext> context;bool focused=manager&&SUCCEEDED(manager->GetFocus(&document))&&document&&SUCCEEDED(document->GetTop(&context))&&context;
  ComPtr<ITfCompartmentMgr> compartments;ComPtr<ITfCompartment> compartment;VARIANT open{};
  if(manager&&SUCCEEDED(manager.As(&compartments))&&SUCCEEDED(compartments->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE,&compartment)))compartment->GetValue(&open);
  ComPtr<ITfInputProcessorProfileMgr> profiles;TF_INPUTPROCESSORPROFILE active{};bool ours=false;
  if(SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&profiles))))ours=SUCCEEDED(profiles->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD,&active))&&IsEqualCLSID(active.clsid,service);
  TF_STATUS status{};if(context)context->GetStatus(&status);
  wchar_t text[2048]{};GetWindowTextW(field,text,2048);char utf8[8192]{};WideCharToMultiByte(CP_UTF8,0,text,-1,utf8,8192,nullptr,nullptr);
  // This controlled editor never reads or sends user documents or messages.
  std::ofstream file(report);file<<"{\"context\":"<<(focused?"true":"false")<<",\"foreground\":"<<(GetForegroundWindow()==host?"true":"false")<<",\"focus\":"<<(GetFocus()==field?"true":"false")<<",\"activate_hresult\":"<<activate_result<<",\"own_profile\":"<<(ours?"true":"false")<<",\"keyboard_open_type\":"<<open.vt<<",\"keyboard_open\":"<<open.lVal<<",\"dynamic_flags\":"<<status.dwDynamicFlags<<",\"new_frontend_loaded\":"<<((GetModuleHandleW(L"bihua64.dll")||GetModuleHandleW(L"bihua32.dll"))?"true":"false")<<",\"text\":\""<<json_escape(utf8)<<"\",\"return_down\":"<<returns<<",\"keypad_return_down\":"<<keypad_returns<<",\"return_chars\":"<<return_chars<<",\"return_up\":"<<return_ups<<",\"last_down_eaten\":"<<(last_down_eaten?"true":"false")<<",\"last_up_eaten\":"<<(last_up_eaten?"true":"false")<<"}";
}
static LRESULT CALLBACK proc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp){
  if(message==WM_TIMER&&wp==111){
    if(commit_test){
      HWND target=nullptr;while((target=FindWindowExW(HWND_MESSAGE,target,L"BihuaMouseTargetV1",nullptr))){DWORD pid=0;GetWindowThreadProcessId(target,&pid);if(pid==GetCurrentProcessId())break;}
      if(self_stage==0){
        ComPtr<ITfDocumentMgr> readyDoc;ComPtr<ITfContext> readyContext;bool ready=manager&&SUCCEEDED(manager->GetFocus(&readyDoc))&&readyDoc&&SUCCEEDED(readyDoc->GetTop(&readyContext))&&readyContext;
        if((!target||!ready||GetForegroundWindow()!=host)&&++shift_ready_polls<300){SetFocus(field);activate_result=activate();return 0;}
        if(target&&(SendMessageW(target,WM_APP+83,0,0)&1)){SendMessageW(hwnd,WM_APP+101,VK_SHIFT,0);SendMessageW(hwnd,WM_APP+101,VK_SHIFT,1);}
        SendMessageW(hwnd,WM_APP+91,VK_ESCAPE,0);SetWindowTextW(field,L"");
      }else if(self_stage==1){SendMessageW(hwnd,WM_APP+91,'H',0);}
      else if(self_stage==2){auto panel=FindWindowW(L"BihuaMousePanelV1",nullptr);wchar_t caption[4096]{};if(panel)GetWindowTextW(panel,caption,4096);commit_candidate_seen=std::wstring(caption).find(L"一")!=std::wstring::npos;SendMessageW(hwnd,WM_APP+91,VK_NUMPAD0,0);}
      else if(self_stage==3){wchar_t text[2048]{};GetWindowTextW(field,text,2048);char utf8[8192]{};WideCharToMultiByte(CP_UTF8,0,text,-1,utf8,8192,nullptr,nullptr);self_result=commit_candidate_seen&&std::wstring(text)==L"一"?0:1;std::ofstream output(report);output<<"{\"result\":\""<<(self_result?"FAIL":"PASS")<<"\",\"bits\":"<<sizeof(void*)*8<<",\"candidate_seen\":"<<(commit_candidate_seen?"true":"false")<<",\"text\":\""<<json_escape(utf8)<<"\",\"keypad_zero_eaten\":"<<(last_down_eaten?"true":"false")<<'}';output.close();DestroyWindow(hwnd);return 0;}
      ++self_stage;return 0;
    }
    if(shift_test){
      ComPtr<ITfDocumentMgr> readyDocument;ComPtr<ITfContext> readyContext;
      HWND readyTarget=nullptr;while((readyTarget=FindWindowExW(HWND_MESSAGE,readyTarget,L"BihuaMouseTargetV1",nullptr))){DWORD readyPid=0;GetWindowThreadProcessId(readyTarget,&readyPid);if(readyPid==GetCurrentProcessId())break;}
      bool ready=manager&&SUCCEEDED(manager->GetFocus(&readyDocument))&&readyDocument&&SUCCEEDED(readyDocument->GetTop(&readyContext))&&readyContext&&readyTarget&&GetForegroundWindow()==host;
      if(!ready&&++shift_ready_polls<300){SetFocus(field);activate_result=activate();return 0;}
      KillTimer(hwnd,111);ComPtr<ITfKeystrokeMgr> keys;unsigned toggled=0;ULONGLONG maximum=0;
      std::string failures="[";unsigned failureCount=0;HWND target=nullptr;
      while((target=FindWindowExW(HWND_MESSAGE,target,L"BihuaMouseTargetV1",nullptr))){DWORD pid=0;GetWindowThreadProcessId(target,&pid);if(pid==GetCurrentProcessId())break;}
      if(manager)manager.As(&keys);
      for(unsigned i=0;target&&keys&&i<1000;++i){
        auto before=SendMessageW(target,WM_APP+83,0,0);auto began=GetTickCount64();BOOL eaten=FALSE;
        LPARAM down=1|(0x2a<<16),up=down|static_cast<LPARAM>(0xc0000000u);
        auto downHr=keys->TestKeyDown(VK_SHIFT,down,&eaten);if(eaten)keys->KeyDown(VK_SHIFT,down,&eaten);
        auto upHr=keys->TestKeyUp(VK_SHIFT,up,&eaten);if(eaten)keys->KeyUp(VK_SHIFT,up,&eaten);
        auto elapsed=GetTickCount64()-began;if(elapsed>maximum)maximum=elapsed;
        auto after=SendMessageW(target,WM_APP+83,0,0);
        if(((before^after)&1)&&(after&2)&&!(after&4))++toggled;
        else if(failureCount++<10){if(failures.size()>1)failures+=",";failures+="{\"i\":"+std::to_string(i)+",\"before\":"+std::to_string(before)+",\"after\":"+std::to_string(after)+",\"down_hr\":"+std::to_string(downHr)+",\"up_hr\":"+std::to_string(upHr)+",\"foreground\":"+(GetForegroundWindow()==host?std::string("true"):std::string("false"))+"}";}
        MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
      }
      auto panel=FindWindowW(L"BihuaMousePanelV1",nullptr);bool hidden=!panel||!IsWindowVisible(panel);
      self_result=toggled==1000&&maximum<200&&hidden?0:1;
      std::ofstream output(report);output<<"{\"result\":\""<<(self_result?"FAIL":"PASS")<<"\",\"bits\":"<<sizeof(void*)*8<<",\"shift_transitions\":"<<toggled<<",\"max_callback_ms\":"<<maximum<<",\"failures\":"<<failures<<"],\"caret_panel_hidden\":"<<(hidden?"true":"false")<<'}';output.close();DestroyWindow(hwnd);return 0;
    }
    auto panel=FindWindowW(L"BihuaMousePanelV1",nullptr);
    if(self_stage==0){idle_hidden=!panel||!IsWindowVisible(panel);SendMessageW(hwnd,WM_APP+104,VK_NUMLOCK,(0x45<<16)|(1L<<24));}
    else if(self_stage==1){
      wchar_t caption[4096]{};if(panel)GetWindowTextW(panel,caption,4096);
      symbols_verified=last_down_eaten&&panel&&IsWindowVisible(panel)&&std::wstring(caption).find(L"，")!=std::wstring::npos;
      SendMessageW(hwnd,WM_APP+91,VK_ESCAPE,0);
    }else if(self_stage==2){SendMessageW(hwnd,WM_APP+91,'H',0);}
    else if(self_stage==3){
      auto flags=panel?SendMessageW(panel,WM_APP+54,0,0):0;
      wchar_t caption[4096]{};if(panel)GetWindowTextW(panel,caption,4096);
      capsule_verified=last_down_eaten&&panel&&IsWindowVisible(panel)&&(flags&7)==7&&std::wstring(caption).find(L"一")!=std::wstring::npos;
      SendMessageW(hwnd,WM_APP+91,VK_ESCAPE,0);
    }else if(self_stage==4){
      wchar_t content[16]{};GetWindowTextW(field,content,16);
      bool cleared=!content[0]&&(!panel||!IsWindowVisible(panel));
      self_result=idle_hidden&&symbols_verified&&capsule_verified&&cleared?0:1;
      std::ofstream output(report);output<<"{\"result\":\""<<(self_result?"FAIL":"PASS")<<"\",\"bits\":"<<sizeof(void*)*8
        <<",\"numlock_empty_symbols\":"<<(symbols_verified?"true":"false")<<",\"keyboard_capsule\":"<<(capsule_verified?"true":"false")
        <<",\"idle_hidden\":"<<(idle_hidden?"true":"false")<<",\"cleared_without_text\":"<<(cleared?"true":"false")<<'}';
      output.close();DestroyWindow(hwnd);return 0;
    }
    ++self_stage;return 0;
  }
  if(message==WM_CREATE){field=CreateWindowW(L"RICHEDIT50W",L"",WS_CHILD|WS_VISIBLE|WS_BORDER|WS_TABSTOP|ES_MULTILINE,20,50,560,130,hwnd,reinterpret_cast<HMENU>(101),GetModuleHandleW(nullptr),nullptr);SendMessageW(field,EM_SETEDITSTYLE,SES_USECTF,SES_USECTF);original_field_proc=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(field,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(field_proc)));CreateWindowW(L"STATIC",L"鼠标输入验证 · 仅此空白测试窗口",WS_CHILD|WS_VISIBLE,20,15,560,25,hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);return 0;}
  if(message==WM_SETFOCUS){SetFocus(field);return 0;}
  if(message==WM_APP+90){snapshot();return 1;}
  if(message==WM_APP+91){ComPtr<ITfKeystrokeMgr> keys;BOOL eaten=FALSE;
    // This test process changes only its own queue's keyboard state, never the
    // user's system Caps Lock. TSF sees the same GetKeyState result as a key.
    if(wp==VK_CAPITAL){BYTE state[256]{};GetKeyboardState(state);state[VK_CAPITAL]^=1;SetKeyboardState(state);}
    LPARAM info=1|(MapVirtualKeyW(static_cast<UINT>(wp),MAPVK_VK_TO_VSC)<<16)|(lp&(1L<<24));if(manager&&SUCCEEDED(manager.As(&keys))){keys->TestKeyDown(wp,info,&eaten);if(eaten)keys->KeyDown(wp,info,&eaten);}last_down_eaten=!!eaten;if(!eaten){SendMessageW(field,WM_KEYDOWN,wp,info);if(wp==VK_RETURN)SendMessageW(field,WM_CHAR,L'\r',info);else if(wp>=L'A'&&wp<=L'Z')SendMessageW(field,WM_CHAR,((GetKeyState(VK_CAPITAL)&1)?L'A':L'a')+wp-L'A',info);else if(wp>=L'0'&&wp<=L'9')SendMessageW(field,WM_CHAR,wp,info);else if(wp>=VK_NUMPAD0&&wp<=VK_NUMPAD9)SendMessageW(field,WM_CHAR,L'0'+wp-VK_NUMPAD0,info);else if(wp==VK_SPACE)SendMessageW(field,WM_CHAR,L' ',info);else if(wp==VK_BACK)SendMessageW(field,WM_CHAR,L'\b',info);}PostMessageW(hwnd,WM_APP+96,wp,info|static_cast<LPARAM>(0xc0000000u));return 1;}
  if(message==WM_APP+102||message==WM_APP+105){BYTE state[256]{};GetKeyboardState(state);int key=message==WM_APP+105?VK_NUMLOCK:VK_CAPITAL;state[key]=static_cast<BYTE>((state[key]&~1)|(wp?1:0));SetKeyboardState(state);return 1;}
  if(message==WM_APP+104){ComPtr<ITfKeystrokeMgr> keys;BOOL eaten=FALSE;
    // Explicit physical scan/extended identity, including Num-Lock-off VKs.
    LPARAM info=1|(lp&0x01ff0000);
    if(manager&&SUCCEEDED(manager.As(&keys))){keys->TestKeyDown(wp,info,&eaten);if(eaten)keys->KeyDown(wp,info,&eaten);}
    last_down_eaten=!!eaten;PostMessageW(hwnd,WM_APP+96,wp,info|static_cast<LPARAM>(0xc0000000u));return 1;}
  if(message==WM_APP+103){SetWindowTextW(field,L"国");SendMessageW(field,EM_SETSEL,0,1);return 1;}
  if(message==WM_APP+96){ComPtr<ITfKeystrokeMgr> keys;BOOL eaten=FALSE;if(manager&&SUCCEEDED(manager.As(&keys))){keys->TestKeyUp(wp,lp,&eaten);if(eaten)keys->KeyUp(wp,lp,&eaten);}last_up_eaten=!!eaten;if(!eaten)SendMessageW(field,WM_KEYUP,wp,lp);return 1;}
  if(message==WM_APP+101){ComPtr<ITfKeystrokeMgr> keys;BOOL eaten=FALSE;
    LPARAM info=1|(MapVirtualKeyW(static_cast<UINT>(wp),MAPVK_VK_TO_VSC)<<16);
    if(manager&&SUCCEEDED(manager.As(&keys))){
      if(lp){info|=static_cast<LPARAM>(0xc0000000u);keys->TestKeyUp(wp,info,&eaten);if(eaten)keys->KeyUp(wp,info,&eaten);}
      else{keys->TestKeyDown(wp,info,&eaten);if(eaten)keys->KeyDown(wp,info,&eaten);}
    }return 1;}
  if(message==WM_APP+99){send_mode=!!wp;return 1;}
  if(message==WM_APP+92){ShowWindow(hwnd,SW_RESTORE);SetForegroundWindow(hwnd);SetFocus(field);activate_result=activate();return 1;}
  if(message==WM_APP+93){SendMessageW(field,EM_SETREADONLY,wp,0);SetFocus(nullptr);SetFocus(field);return 1;}
  if(message==WM_APP+100){SendMessageW(field,EM_SETREADONLY,wp,0);return 1;}
  if(message==WM_APP+94){SetFocus(nullptr);return 1;}
  if(message==WM_APP+97){ShowWindow(hwnd,SW_RESTORE);SetForegroundWindow(hwnd);SetFocus(field);return 1;}
  if(message==WM_APP+98)return AllowSetForegroundWindow(static_cast<DWORD>(wp));
  if(message==WM_APP+95){ComPtr<ITfInputProcessorProfileMgr> profiles;if(SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&profiles))))profiles->ActivateProfile(TF_PROFILETYPE_KEYBOARDLAYOUT,0x0409,CLSID_NULL,GUID_NULL,LoadKeyboardLayoutW(L"00000409",0),TF_IPPMF_FORPROCESS|TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);return 1;}
  if(message==WM_CLOSE){DestroyWindow(hwnd);return 0;}
  if(message==WM_DESTROY){PostQuitMessage(0);return 0;}
  return DefWindowProcW(hwnd,message,wp,lp);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR command,int){
  report=command;
  int count=0;auto arguments=CommandLineToArgvW(GetCommandLineW(),&count);
  if(count==3&&!wcscmp(arguments[1],L"--self-test")){self_test=true;report=arguments[2];}
  if(count==3&&!wcscmp(arguments[1],L"--shift-test")){self_test=true;shift_test=true;report=arguments[2];}
  if(count==3&&!wcscmp(arguments[1],L"--commit-test")){self_test=true;commit_test=true;report=arguments[2];}
  if(arguments)LocalFree(arguments);
  CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);LoadLibraryW(L"msftedit.dll");
  TfClientId client=0;CoCreateInstance(CLSID_TF_ThreadMgr,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&manager));if(manager)manager->Activate(&client);
  WNDCLASSW cls{};cls.lpfnWndProc=proc;cls.hInstance=instance;cls.hCursor=LoadCursor(nullptr,IDC_ARROW);cls.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_WINDOW+1);cls.lpszClassName=L"BihuaMouseEditorProbe";RegisterClassW(&cls);
  host=CreateWindowW(cls.lpszClassName,L"笔画鼠标输入验证",WS_OVERLAPPEDWINDOW,100,100,640,270,nullptr,nullptr,instance,nullptr);
  ShowWindow(host,SW_SHOW);SetForegroundWindow(host);SetFocus(field);activate_result=activate();
  if(self_test)SetTimer(host,111,350,nullptr);
  MSG msg;while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
  if(manager)manager->Deactivate();manager.Reset();CoUninitialize();return self_result;
}
