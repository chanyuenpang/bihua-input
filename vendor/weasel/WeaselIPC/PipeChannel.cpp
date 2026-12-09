// Bihua physical event v1
#include "stdafx.h"

#include <PipeChannel.h>
#include <atomic>
#include <vector>

using namespace weasel;
using namespace std;
using namespace boost;

#define _ThrowLastError throw ::GetLastError()
#define _ThrowCode(__c) throw __c
#define _ThrowIfNot(__c)                 \
  {                                      \
    DWORD err;                           \
    if ((err = ::GetLastError()) != __c) \
      throw err;                         \
  }

PipeChannelBase::PipeChannelBase(std::wstring&& pn_cmd,
                                 size_t bs = 4 * 1024,
                                 SECURITY_ATTRIBUTES* s = NULL)
    : pname(pn_cmd),
      write_stream(nullptr),
      buff_size(bs),
      buffer(std::make_unique<char[]>(bs)),
      hpipe(INVALID_HANDLE_VALUE),
      has_body(false),
      sa(s) {};

PipeChannelBase::PipeChannelBase(PipeChannelBase&& r)
    : write_stream(std::move(r.write_stream)),
      pname(std::move(r.pname)),
      buff_size(r.buff_size),
      buffer(std::move(r.buffer)),
      hpipe(r.hpipe),
      has_body(r.has_body),
      sa(r.sa) {};

PipeChannelBase::~PipeChannelBase() {
  _FinalizePipe(hpipe);
}

bool PipeChannelBase::_Ensure() {
  try {
    if (_Invalid(hpipe)) {
      hpipe = _Connect(pname.c_str());
      return !_Invalid(hpipe);
    }
  } catch (...) {
    return false;
  }

  return true;
}

HANDLE PipeChannelBase::_Connect(const wchar_t* name) {
  HANDLE pipe = INVALID_HANDLE_VALUE;
  const auto until=deadline?deadline:GetTickCount64()+100;
  while (_Invalid(pipe = _TryConnect())) {
    const auto now=GetTickCount64();
    if(now>=until)throw DWORD(ERROR_TIMEOUT);
    ::WaitNamedPipe(name,static_cast<DWORD>((std::min)(ULONGLONG(20),until-now)));
  }
  DWORD mode = PIPE_READMODE_MESSAGE;
  if (!SetNamedPipeHandleState(pipe, &mode, NULL, NULL)) {
    auto error=GetLastError();CloseHandle(pipe);throw error;
  }
  return pipe;
}

void PipeChannelBase::_Reconnect() {
  _FinalizePipe(hpipe);
  _Ensure();
}

HANDLE PipeChannelBase::_TryConnect() {
  auto pipe = ::CreateFile(pname.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
  if (!_Invalid(pipe)) {
    // connected to the pipe
    return pipe;
  }
  // being busy is not really an error since we just need to wait.
  _ThrowIfNot(ERROR_PIPE_BUSY);
  // All pipe instances are busy
  return INVALID_HANDLE_VALUE;
}

size_t PipeChannelBase::_WritePipe(HANDLE pipe, size_t s, char* b) {
  DWORD lwritten=0;
  // Once a write starts its side effect is uncertain until a reply arrives.
  request_sent=true;
  if (!_ClientIO(pipe,b,static_cast<DWORD>(s),lwritten,true) || lwritten != s) {
    _ThrowLastError;
  }
  return lwritten;
}

namespace {
std::atomic<unsigned> pending_pipe_io{0};
struct PendingPipeIO {
  OVERLAPPED operation{};HANDLE pipe=INVALID_HANDLE_VALUE;PTP_WAIT cleanup=nullptr;
  HMODULE module=nullptr;
  std::vector<char> bytes;
  ~PendingPipeIO(){
    const auto error=GetLastError();
    if(cleanup)CloseThreadpoolWait(cleanup);
    if(operation.hEvent)CloseHandle(operation.hEvent);
    if(pipe!=INVALID_HANDLE_VALUE)CloseHandle(pipe);
    --pending_pipe_io;
    if(module)FreeLibrary(module);
    SetLastError(error);
  }
  static VOID CALLBACK Reap(PTP_CALLBACK_INSTANCE instance,PVOID value,PTP_WAIT wait,TP_WAIT_RESULT){
    auto self=static_cast<PendingPipeIO*>(value);
    SetThreadpoolWait(wait,nullptr,nullptr);
    self->cleanup=nullptr;CloseThreadpoolWait(wait);
    // The host may release its TSF object while cancellation is pending.
    // Keep this callback's DLL loaded through its final instruction.
    auto module=self->module;self->module=nullptr;
    if(module)FreeLibraryWhenCallbackReturns(instance,module);
    delete self;
  }
};
}
BOOL PipeChannelBase::_ClientIO(HANDLE pipe,void* data,DWORD size,DWORD& count,bool write){
  count=0;
  if(pending_pipe_io.fetch_add(1)>=32){--pending_pipe_io;SetLastError(ERROR_NOT_ENOUGH_MEMORY);return FALSE;}
  auto io=std::unique_ptr<PendingPipeIO>(new(std::nothrow) PendingPipeIO);
  if(!io){--pending_pipe_io;SetLastError(ERROR_NOT_ENOUGH_MEMORY);return FALSE;}
  try{io->bytes.resize(size);}catch(...){SetLastError(ERROR_NOT_ENOUGH_MEMORY);return FALSE;}
  if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
      reinterpret_cast<LPCWSTR>(&PendingPipeIO::Reap),&io->module))return FALSE;
  if(!DuplicateHandle(GetCurrentProcess(),pipe,GetCurrentProcess(),&io->pipe,0,FALSE,DUPLICATE_SAME_ACCESS))return FALSE;
  io->operation.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
  if(!io->operation.hEvent)return FALSE;
  io->cleanup=CreateThreadpoolWait(PendingPipeIO::Reap,io.get(),nullptr);
  if(!io->cleanup)return FALSE;
  if(write)memcpy(io->bytes.data(),data,size);
  BOOL ok=write?WriteFile(io->pipe,io->bytes.data(),size,nullptr,&io->operation)
      : ReadFile(io->pipe,io->bytes.data(),size,nullptr,&io->operation);
  DWORD error=ok?ERROR_SUCCESS:GetLastError();
  if(!ok&&error==ERROR_IO_PENDING){
    auto now=GetTickCount64();
    DWORD wait=deadline&&deadline>now?static_cast<DWORD>(deadline-now):0;
    if(WaitForSingleObject(io->operation.hEvent,wait)!=WAIT_OBJECT_0){
      CancelIoEx(io->pipe,&io->operation);
      // Cancellation completion is asynchronous. Kernel-owned memory and a
      // duplicate handle outlive this callback; never wait on the host thread.
      SetThreadpoolWait(io->cleanup,io->operation.hEvent,nullptr);
      io.release();SetLastError(ERROR_TIMEOUT);return FALSE;
    }
    ok=GetOverlappedResult(io->pipe,&io->operation,&count,FALSE);
    error=ok?ERROR_SUCCESS:GetLastError();
  }else if(ok||error==ERROR_MORE_DATA){
    // Overlapped message reads can complete immediately with MORE_DATA.
    // ReadFile's byte-count pointer is not the result of that operation.
    ok=GetOverlappedResult(io->pipe,&io->operation,&count,FALSE);
    error=ok?ERROR_SUCCESS:GetLastError();
  }
  if(!write&&(ok||error==ERROR_MORE_DATA)&&count<=size)memcpy(data,io->bytes.data(),count);
  io.reset();SetLastError(error);return ok;
}

void PipeChannelBase::_FinalizePipe(HANDLE& p) {
  if (!_Invalid(p)) {
    DisconnectNamedPipe(p);
    CloseHandle(p);
  }
  p = INVALID_HANDLE_VALUE;
}

void PipeChannelBase::_Receive(HANDLE pipe, LPVOID msg, size_t rec_len) {
  received_body_bytes=0;bool body=false;
  memset(buffer.get(),0,buff_size);
  DWORD lread=0;
  // Accepted server handles remain synchronous, each on its own connection
  // thread. Only client handles participate in the transaction deadline.
  BOOL success=pipe==hpipe?_ClientIO(pipe,msg,static_cast<DWORD>(rec_len),lread,false)
      : ::ReadFile(pipe,msg,static_cast<DWORD>(rec_len),&lread,NULL);
  if(!success&&GetLastError()!=ERROR_MORE_DATA)_ThrowLastError;
  if(lread!=rec_len)throw DWORD(ERROR_INVALID_DATA);
  if (!success) {
    _ThrowIfNot(ERROR_MORE_DATA);

    body=true;
    memset(buffer.get(), 0, buff_size);
    success=pipe==hpipe?_ClientIO(pipe,buffer.get(),static_cast<DWORD>(buff_size),lread,false)
        : ::ReadFile(pipe,buffer.get(),static_cast<DWORD>(buff_size),&lread,NULL);
    if (!success) {
      _ThrowLastError;
    }
  }
  if(!success)throw DWORD(ERROR_READ_FAULT);
  received_body_bytes=body?lread:0;
  has_body = false;
}

HANDLE PipeChannelBase::_ConnectServerPipe(std::wstring& pn) {
  HANDLE pipe =
      CreateNamedPipe(pn.c_str(), PIPE_ACCESS_DUPLEX,
                      PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                      PIPE_UNLIMITED_INSTANCES, buff_size, buff_size, 0, sa);
  if (pipe == INVALID_HANDLE_VALUE) {
    _ThrowLastError;
  }
  if (!::ConnectNamedPipe(pipe, NULL)) {
    DWORD error = ::GetLastError();
    // A client can connect between CreateNamedPipe and ConnectNamedPipe.
    // ERROR_PIPE_CONNECTED is a valid connection; abandoning its local handle
    // leaves that client waiting forever for a server that never reads it.
    if (error != ERROR_PIPE_CONNECTED) {
      ::CloseHandle(pipe);
      throw error;
    }
  }
  return pipe;
}
