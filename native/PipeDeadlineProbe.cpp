#define UNICODE
#define _UNICODE
#include <windows.h>
#include <PipeChannel.h>
#include <thread>
#include <iostream>
#include <cassert>

// Private pipe only: exercise the production channel against a stalled peer.
int wmain(int argc,wchar_t** argv){
  const std::wstring kind=argc>1?argv[1]:L"reply";
  const bool unread=kind==L"unread"||kind==L"write";
  const bool normal=kind==L"normal",partial=kind==L"partial";
  std::wstring name=L"\\\\.\\pipe\\BihuaDeadlineProbe-"+std::to_wstring(GetCurrentProcessId());
  HANDLE pipe=CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX,
      PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_WAIT,1,4096,4096,0,nullptr);
  assert(pipe!=INVALID_HANDLE_VALUE);
  HANDLE accepted=CreateEventW(nullptr,TRUE,FALSE,nullptr);
  HANDLE consumed=CreateEventW(nullptr,TRUE,FALSE,nullptr);
  std::thread server([&]{
    BOOL ok=ConnectNamedPipe(pipe,nullptr);assert(ok||GetLastError()==ERROR_PIPE_CONNECTED);
    SetEvent(accepted);
    if(!unread){DWORD request=0,count=0;ReadFile(pipe,&request,sizeof(request),&count,nullptr);}
    if(normal||partial){
      struct {DWORD result;wchar_t body[32];} response{9,L"commit=test\n.\n"};DWORD count=0;
      WriteFile(pipe,&response,partial?2:sizeof(response),&count,nullptr);
      if(normal)WaitForSingleObject(consumed,2000);
    }else Sleep(2000); // Finite rescue: broken baseline cannot hang forever.
    DisconnectNamedPipe(pipe);CloseHandle(pipe);
  });
  weasel::PipeChannel<DWORD> client(std::move(name));
  assert(client.Connect());WaitForSingleObject(accepted,1000);
  if(kind==L"write")client<<std::wstring(30000,L'x');
  DWORD request=7,error=0;auto start=GetTickCount64();
  try{client.Transact(request);}catch(DWORD code){error=code;}
  auto elapsed=GetTickCount64()-start;
  bool detached=!client.Connected();
  bool valid_body=normal&&client.ReceivedBodyBytes()>=14&&
      client.HandleResponseData([](LPWSTR value,UINT){return std::wstring(value)==L"commit=test\n.\n";});
  SetEvent(consumed);server.join();CloseHandle(accepted);CloseHandle(consumed);
  bool pass=normal?(!error&&valid_body&&elapsed<500):(error&&elapsed<500&&detached);
  std::cout<<"{\"result\":\""<<(pass?"PASS":"FAIL")<<"\",\"case\":\""<<(normal?"full_body":partial?"partial_header":kind==L"write"?"blocked_write":unread?"peer_never_reads":"peer_never_replies")
    <<"\",\"elapsed_ms\":"<<elapsed<<",\"error\":"<<error<<",\"detached\":"<<(detached?"true":"false")<<"}"<<std::endl;
  return pass?0:1;
}
