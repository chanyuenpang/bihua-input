#define UNICODE
#define _UNICODE
#include <PipeChannel.h>
extern "C" __declspec(dllexport) int StartDelayedPipeRead(const wchar_t* name){
  weasel::PipeChannel<DWORD> client{std::wstring(name)};
  if(!client.Connect())return 2;
  DWORD message=7;
  try{client.Transact(message);return 3;}catch(DWORD){return client.Connected()?4:0;}
}
