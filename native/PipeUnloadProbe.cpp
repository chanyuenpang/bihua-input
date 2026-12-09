#define UNICODE
#define _UNICODE
#include <windows.h>
#include <thread>
#include <string>
#include <iostream>
#include <cassert>
int wmain(int argc,wchar_t** argv){
  if(argc!=2)return 2;
  auto name=L"\\\\.\\pipe\\BihuaUnloadProbe-"+std::to_wstring(GetCurrentProcessId());
  HANDLE pipe=CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX,
    PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_WAIT,1,4096,4096,0,nullptr);
  assert(pipe!=INVALID_HANDLE_VALUE);
  std::thread server([&]{BOOL connected=ConnectNamedPipe(pipe,nullptr);assert(connected||GetLastError()==ERROR_PIPE_CONNECTED);
    DWORD message=0,count=0;ReadFile(pipe,&message,4,&count,nullptr);
    Sleep(1500);DisconnectNamedPipe(pipe);CloseHandle(pipe);});
  auto module=LoadLibraryW(argv[1]);assert(module);
  auto start=reinterpret_cast<int(__cdecl*)(const wchar_t*)>(GetProcAddress(module,"StartDelayedPipeRead"));assert(start);
  auto began=GetTickCount64();int result=start(name.c_str());auto elapsed=GetTickCount64()-began;
  FreeLibrary(module);bool pinned=GetModuleHandleW(argv[1])!=nullptr;
  server.join();auto until=GetTickCount64()+2000;
  while(GetModuleHandleW(argv[1])&&GetTickCount64()<until)Sleep(10);
  bool released=GetModuleHandleW(argv[1])==nullptr;
  bool pass=result==0&&elapsed<300&&pinned&&released;
  std::cout<<"{\"result\":\""<<(pass?"PASS":"FAIL")<<"\",\"callback_ms\":"<<elapsed<<",\"module_pinned_during_pending_io\":"<<(pinned?"true":"false")<<",\"module_released_after_callback\":"<<(released?"true":"false")<<"}"<<std::endl;
  return pass?0:1;
}
