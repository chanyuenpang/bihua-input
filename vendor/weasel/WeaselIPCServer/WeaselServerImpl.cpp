// Bihua physical event v1
#include "stdafx.h"
#include "WeaselServerImpl.h"
#include <mutex>
#include <atomic>
#include <Windows.h>
#include <BihuaServerIdentity.h>
#include <resource.h>
#include <WeaselUtility.h>

namespace weasel {
// Connection buffers must never be shared between concurrent pipe threads.
class ServerPipeConnection : public PipeChannel<DWORD,PipeMessage> {
 public:
  ServerPipeConnection():PipeChannel(GetPipeName()){}
  void CopyRequest(const ServerPipeConnection& other){
    memcpy(buffer.get(),other.buffer.get(),buff_size);
    received_body_bytes=other.received_body_bytes;has_body=false;
  }
  void CopyReply(const ServerPipeConnection& other){
    memcpy(buffer.get(),other.buffer.get(),buff_size);
    has_body=other.has_body;received_body_bytes=other.received_body_bytes;
  }
  void Receive(HANDLE pipe,PipeMessage& message){_Receive(pipe,&message,sizeof(message));}
  void Reply(HANDLE pipe,DWORD result){
    *reinterpret_cast<DWORD*>(buffer.get())=result;
    DWORD size=static_cast<DWORD>(has_body?buff_size:sizeof(result)),written=0;
    // Write after the Rime API lock is released. Do not flush a named pipe:
    // FlushFileBuffers waits for its peer and can freeze every input client.
    // A stalled reader cannot retain its connection worker/session forever.
    DWORD mode=PIPE_READMODE_MESSAGE|PIPE_NOWAIT;
    if(!SetNamedPipeHandleState(pipe,&mode,nullptr,nullptr))throw GetLastError();
    BOOL ok=WriteFile(pipe,buffer.get(),size,&written,nullptr);
    DWORD error=ok?ERROR_WRITE_FAULT:GetLastError();
    mode=PIPE_READMODE_MESSAGE|PIPE_WAIT;
    if(!SetNamedPipeHandleState(pipe,&mode,nullptr,nullptr))throw GetLastError();
    ClearBufferStream();
    if(!ok||written!=size)throw error;
  }
};
struct PipeDispatch {
  PipeMessage message{};DWORD pid=0,result=0;ULONGLONG connection=0,expires=0;
  bool closing=false;
  enum {Queued,Running,Completed,Expired};std::atomic<int> state{Queued};
  ServerPipeConnection channel;
  HANDLE done=CreateEventW(nullptr,TRUE,FALSE,nullptr);
  ~PipeDispatch(){if(done)CloseHandle(done);}
};
class PipeServer : public PipeChannel<DWORD, PipeMessage> {
 public:
  using ServerRunner = std::function<void()>;
  using Respond = std::function<void(Msg)>;
  using ServerHandler = std::function<void(PipeMessage,DWORD,ULONGLONG,bool,ServerPipeConnection&,Respond)>;

  PipeServer(std::wstring&& pn_cmd, SECURITY_ATTRIBUTES* s);

 public:
  void Listen(ServerHandler const& handler);
  /* Get a server runner */
  ServerRunner GetServerRunner(ServerHandler const& handler);

 private:
  static void _ProcessPipeThread(HANDLE pipe, ServerHandler const& handler);
};
}  // namespace weasel

using namespace weasel;

extern CAppModule _Module;

ServerImpl::ServerImpl()
    : m_pRequestHandler(NULL),
      m_darkMode(IsUserDarkMode()),
      channel(std::make_unique<PipeServer>(GetPipeName(), sa.get_attr())) {
  m_hUser32Module = GetModuleHandle(_T("user32.dll"));
}

ServerImpl::~ServerImpl() {
  _Finailize();
}

void ServerImpl::_Finailize() {
  if (pipeThread != nullptr) {
    pipeThread->interrupt();
    pipeThread = nullptr;
  } else {
    // avoid finalize again
    return;
  }

  if (IsWindow()) {
    DestroyWindow();
  }
}

LRESULT ServerImpl::OnColorChange(UINT uMsg,
                                  WPARAM wParam,
                                  LPARAM lParam,
                                  BOOL& bHandled) {
  if (IsUserDarkMode() != m_darkMode) {
    m_darkMode = IsUserDarkMode();
    m_pRequestHandler->UpdateColorTheme(m_darkMode);
  }
  return 0;
}

LRESULT ServerImpl::OnCreate(UINT uMsg,
                             WPARAM wParam,
                             LPARAM lParam,
                             BOOL& bHandled) {
  // not neccessary...
  ::SetWindowText(m_hWnd, WEASEL_IPC_WINDOW);
  return 0;
}

LRESULT ServerImpl::OnClose(UINT uMsg,
                            WPARAM wParam,
                            LPARAM lParam,
                            BOOL& bHandled) {
  Stop();
  return 0;
}

LRESULT ServerImpl::OnDestroy(UINT uMsg,
                              WPARAM wParam,
                              LPARAM lParam,
                              BOOL& bHandled) {
  bHandled = FALSE;
  return 1;
}

LRESULT ServerImpl::OnQueryEndSystemSession(UINT uMsg,
                                            WPARAM wParam,
                                            LPARAM lParam,
                                            BOOL& bHandled) {
  return TRUE;
}

LRESULT ServerImpl::OnEndSystemSession(UINT uMsg,
                                       WPARAM wParam,
                                       LPARAM lParam,
                                       BOOL& bHandled) {
  // Do not wait for persistence in the synchronous Windows shutdown callback.
  // The application finalizes after its owner message loop has exited.
  if(wParam)Stop();
  return 0;
}

LRESULT ServerImpl::OnCommand(UINT uMsg,
                              WPARAM wParam,
                              LPARAM lParam,
                              BOOL& bHandled) {
  UINT uID = LOWORD(wParam);
  switch (uID) {
    case ID_WEASELTRAY_ENABLE_ASCII:
      m_pRequestHandler->SetOption(lParam, "ascii_mode", true);
      return 0;
    case ID_WEASELTRAY_DISABLE_ASCII:
      m_pRequestHandler->SetOption(lParam, "ascii_mode", false);
      return 0;
    default:;
  }

  std::map<UINT, CommandHandler>::iterator it = m_MenuHandlers.find(uID);
  if (it == m_MenuHandlers.end()) {
    bHandled = FALSE;
    return 0;
  }
  bHandled = it->second() ? TRUE : FALSE;  // return command acknowledgement
  return 0;
}

DWORD ServerImpl::OnCommand(WEASEL_IPC_COMMAND uMsg,
                            DWORD wParam,
                            DWORD lParam) {
  BOOL handled = TRUE;
  OnCommand(uMsg, wParam, lParam, handled);
  return handled;
}

int ServerImpl::Start() {
  std::wstring instanceName = L"(WEASEL)Furandōru-Sukāretto-";
  instanceName += getUsername();
  HANDLE hMutexOneInstance = ::CreateMutex(NULL, FALSE, instanceName.c_str());
  bool areYouOK = (::GetLastError() == ERROR_ALREADY_EXISTS ||
                   ::GetLastError() == ERROR_ACCESS_DENIED);

  if (areYouOK) {
    return 0;  // assure single instance
  }

  HWND hwnd = Create(NULL);

  return (int)hwnd;
}

int ServerImpl::Stop() {
  // DO NOT exit process or finalize here
  // Let WeaselServer handle this
  PostMessage(WM_QUIT);
  return 0;
}

LRESULT ServerImpl::OnPipeDispatch(UINT,WPARAM,LPARAM value,BOOL&){
  std::unique_ptr<std::shared_ptr<PipeDispatch>> delivery(reinterpret_cast<std::shared_ptr<PipeDispatch>*>(value));
  auto request=*delivery;
  if(request->closing){
    for(auto it=m_session_connections.begin();it!=m_session_connections.end();){
      if(it->second!=request->connection){++it;continue;}
      auto session=it->first;it=m_session_connections.erase(it);m_session_owners.erase(session);
      if(m_pRequestHandler)m_pRequestHandler->RemoveSession(session);
    }
  }else if(GetTickCount64()<request->expires){
    int expected=PipeDispatch::Queued;
    if(!request->state.compare_exchange_strong(expected,PipeDispatch::Running)){SetEvent(request->done);return 0;}
    m_request_pid=request->pid;m_request_channel=&request->channel;m_request_connection=request->connection;
    try{HandlePipeMessage(request->message,[&](DWORD result){request->result=result;});}
    catch(...){request->result=0;}
    m_request_channel=nullptr;m_request_pid=0;m_request_connection=0;
  }
  request->state=PipeDispatch::Completed;
  SetEvent(request->done);return 0;
}

int ServerImpl::Run() {
  // This workaround causes a VC internal error:
  // void PipeServer::Listen(ServerHandler handler);
  //
  // auto handler = boost::bind(&ServerImpl::HandlePipeMessage, this);
  // auto listener = boost::bind(&PipeServer::Listen, channel.get(), handler);
  //
  const auto target=m_hWnd;
  auto listener = [target](PipeMessage msg,DWORD pid,ULONGLONG epoch,bool closing,ServerPipeConnection& connection,PipeServer::Respond resp) -> void {
    // Rime and HWND state have one owner: this window's thread. Pipe workers
    // only transfer value buffers and write replies; neither owns UI locks.
    auto request=std::make_shared<PipeDispatch>();
    request->message=msg;request->pid=pid;request->connection=epoch;request->closing=closing;
    request->channel.CopyRequest(connection);
    const DWORD budget=msg.Msg>=WEASEL_IPC_SETTINGS_PREPARE&&msg.Msg<=WEASEL_IPC_SETTINGS_QUERY?2000:
        msg.Msg==WEASEL_IPC_START_SESSION?250:msg.Msg==WEASEL_IPC_TRAY_COMMAND?1500:100;
    request->expires=GetTickCount64()+budget;
    auto delivery=std::make_unique<std::shared_ptr<PipeDispatch>>(request);
    if(!request->done||!::PostMessageW(target,WM_APP+90,0,reinterpret_cast<LPARAM>(delivery.get())))throw DWORD(ERROR_INVALID_WINDOW_HANDLE);
    delivery.release();
    if(closing)return;
    if(WaitForSingleObject(request->done,budget)!=WAIT_OBJECT_0){
      int expected=PipeDispatch::Queued;request->state.compare_exchange_strong(expected,PipeDispatch::Expired);
      throw DWORD(ERROR_TIMEOUT);
    }
    // Owner completed before the buffer is transferred back to this worker.
    connection.CopyReply(request->channel);
    resp(request->result);
  };
  pipeThread = std::make_unique<boost::thread>(
      [this, &listener]() { channel->Listen(listener); });

  CMessageLoop theLoop;
  _Module.AddMessageLoop(&theLoop);
  int nRet = theLoop.Run();
  _Module.RemoveMessageLoop();
  return nRet;
}

DWORD ServerImpl::OnEcho(WEASEL_IPC_COMMAND uMsg, DWORD wParam, DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  return m_pRequestHandler->FindSession(lParam);
}

DWORD ServerImpl::OnStartSession(WEASEL_IPC_COMMAND uMsg,
                                 DWORD wParam,
                                 DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  return m_pRequestHandler->AddSession(
      reinterpret_cast<LPWSTR>(m_request_channel->ReceiveBuffer()),
      [this](std::wstring& msg) -> bool {
        *m_request_channel << msg;
        return true;
      });
}

DWORD ServerImpl::OnEndSession(WEASEL_IPC_COMMAND uMsg,
                               DWORD wParam,
                               DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  return m_pRequestHandler->RemoveSession(lParam);
}

DWORD ServerImpl::OnKeyEvent(WEASEL_IPC_COMMAND uMsg,
                             DWORD wParam,
                             DWORD lParam) {
  if (!m_pRequestHandler /* || !m_pSharedMemory*/)
    return 0;

  auto eat = [this](std::wstring& msg) -> bool {
    *m_request_channel << msg;
    return true;
  };
  return m_pRequestHandler->ProcessKeyEvent(KeyEvent(wParam), lParam, eat);
}

DWORD ServerImpl::OnShutdownServer(WEASEL_IPC_COMMAND uMsg,
                                   DWORD wParam,
                                   DWORD lParam) {
  Stop();
  return 0;
}

DWORD ServerImpl::OnFocusIn(WEASEL_IPC_COMMAND uMsg,
                            DWORD wParam,
                            DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  m_pRequestHandler->FocusIn(wParam, lParam);
  return 0;
}

DWORD ServerImpl::OnFocusOut(WEASEL_IPC_COMMAND uMsg,
                             DWORD wParam,
                             DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  m_pRequestHandler->FocusOut(wParam, lParam);
  return 0;
}

DWORD ServerImpl::OnUpdateInputPosition(WEASEL_IPC_COMMAND uMsg,
                                        DWORD wParam,
                                        DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  /*
   * 移位标志 = 1bit == 0
   * height: 0~127 = 7bit
   * top:-2048~2047 = 12bit（有符号）
   * left:-2048~2047 = 12bit（有符号）
   *
   * 高解析度下：
   * 移位标志 = 1bit == 1
   * height: 0~254 = 7bit（舍弃低1位）
   * top: -4096~4094 = 12bit（有符号，舍弃低1位）
   * left: -4096~4094 = 12bit（有符号，舍弃低1位）
   */
  RECT rc;
  int hi_res = (wParam >> 31) & 0x01;
  rc.left = ((wParam & 0x7ff) - (wParam & 0x800)) << hi_res;
  rc.top = (((wParam >> 12) & 0x7ff) - ((wParam >> 12) & 0x800)) << hi_res;
  const int width = 6;
  int height = ((wParam >> 24) & 0x7f) << hi_res;
  rc.right = rc.left + width;
  rc.bottom = rc.top + height;

  {
    using PPTLPFPMDPI = BOOL(WINAPI*)(HWND, LPPOINT);
    PPTLPFPMDPI PhysicalToLogicalPointForPerMonitorDPI =
        (PPTLPFPMDPI)::GetProcAddress(m_hUser32Module,
                                      "PhysicalToLogicalPointForPerMonitorDPI");
    POINT lt = {rc.left, rc.top};
    POINT rb = {rc.right, rc.bottom};
    PhysicalToLogicalPointForPerMonitorDPI(NULL, &lt);
    PhysicalToLogicalPointForPerMonitorDPI(NULL, &rb);
    rc = {lt.x, lt.y, rb.x, rb.y};
  }

  m_pRequestHandler->UpdateInputPosition(rc, lParam);
  return 0;
}

DWORD ServerImpl::OnStartMaintenance(WEASEL_IPC_COMMAND uMsg,
                                     DWORD wParam,
                                     DWORD lParam) {
  if (m_pRequestHandler)
    m_pRequestHandler->StartMaintenance();
  return 0;
}

DWORD ServerImpl::OnEndMaintenance(WEASEL_IPC_COMMAND uMsg,
                                   DWORD wParam,
                                   DWORD lParam) {
  if (m_pRequestHandler)
    m_pRequestHandler->EndMaintenance();
  return 0;
}

DWORD ServerImpl::OnCommitComposition(WEASEL_IPC_COMMAND uMsg,
                                      DWORD wParam,
                                      DWORD lParam) {
  if (m_pRequestHandler)
    m_pRequestHandler->CommitComposition(lParam);
  return 0;
}

DWORD ServerImpl::OnClearComposition(WEASEL_IPC_COMMAND uMsg,
                                     DWORD wParam,
                                     DWORD lParam) {
  if (m_pRequestHandler)
    m_pRequestHandler->ClearComposition(lParam);
  return 0;
}

DWORD ServerImpl::OnSelectCandidateOnCurrentPage(WEASEL_IPC_COMMAND uMsg,
                                                 DWORD wParam,
                                                 DWORD lParam) {
  if (m_pRequestHandler)
    m_pRequestHandler->SelectCandidateOnCurrentPage(wParam, lParam);
  return 0;
}

DWORD ServerImpl::OnHighlightCandidateOnCurrentPage(WEASEL_IPC_COMMAND uMsg,
                                                    DWORD wParam,
                                                    DWORD lParam) {
  if (m_pRequestHandler) {
    auto eat = [this](std::wstring& msg) -> bool {
      *m_request_channel << msg;
      return true;
    };
    m_pRequestHandler->HighlightCandidateOnCurrentPage(wParam, lParam, eat);
  }
  return 0;
}

DWORD ServerImpl::OnChangePage(WEASEL_IPC_COMMAND uMsg,
                               DWORD wParam,
                               DWORD lParam) {
  if (m_pRequestHandler) {
    auto eat = [this](std::wstring& msg) -> bool {
      *m_request_channel << msg;
      return true;
    };
    m_pRequestHandler->ChangePage(wParam, lParam, eat);
  }
  return 0;
}

DWORD ServerImpl::OnMouseCommand(WEASEL_IPC_COMMAND command,DWORD value,DWORD session) {
  auto owner=m_session_owners.find(session);
  if(!m_pRequestHandler||!m_request_pid||owner==m_session_owners.end()||owner->second!=m_request_pid)return 0;
  if(command==WEASEL_IPC_MOUSE_REGISTER&&value){
    DWORD pid=0;GetWindowThreadProcessId(reinterpret_cast<HWND>(static_cast<UINT_PTR>(value)),&pid);
    if(pid!=m_request_pid)return 0;
  }
  return m_pRequestHandler->MouseCommand(command,value,session,[this](std::wstring& line){*m_request_channel<<line;return true;});
}

DWORD ServerImpl::OnSettings(WEASEL_IPC_COMMAND command,DWORD token,DWORD unused){
  if(!m_pRequestHandler||!m_request_pid)return 0;
  BihuaSettingsRequest request;
  const BihuaSettingsRequest* input=nullptr;
  if(command==WEASEL_IPC_SETTINGS_PREPARE){
    if(token!=sizeof(request)||m_request_channel->ReceivedBodyBytes()!=sizeof(request))return 0;
    memcpy(&request,m_request_channel->ReceivedPayload(),sizeof(request));input=&request;
  }
  return m_pRequestHandler->SettingsCommand(command,token,m_request_pid,input,
      [this](std::wstring& line){*m_request_channel<<line;return true;});
}
DWORD ServerImpl::OnPhysicalKey(WEASEL_IPC_COMMAND command,DWORD size,DWORD session){
  auto owner=m_session_owners.find(session);
  if(!m_pRequestHandler||!m_request_pid||owner==m_session_owners.end()||owner->second!=m_request_pid)return 0;
  if(command==WEASEL_IPC_PHYSICAL_CAPABILITY)return 1;
  if(size!=sizeof(BihuaPhysicalEventV1)||m_request_channel->ReceivedBodyBytes()<sizeof(BihuaPhysicalEventV1)){
    OutputDebugStringW(L"Bihua physical event rejected: truncated ABI.\n");return 0;
  }
  BihuaPhysicalEventV1 event;memcpy(&event,m_request_channel->ReceivedPayload(),sizeof(event));
  if(!event.Valid()){OutputDebugStringW(L"Bihua physical event rejected: invalid ABI.\n");return 0;}
  return m_pRequestHandler->PhysicalKeyEvent(event,session,[this](std::wstring& line){*m_request_channel<<line;return true;},command==WEASEL_IPC_PHYSICAL_QUERY);
}
#define MAP_PIPE_MSG_HANDLE(__msg, __wParam, __lParam) \
  {                                                    \
    auto lParam = __lParam;                            \
    auto wParam = __wParam;                            \
    LRESULT _result = 0;                               \
    switch (__msg) {
#define PIPE_MSG_HANDLE(__msg, __func)       \
  case __msg:                                \
    _result = __func(__msg, wParam, lParam); \
    break;

#define END_MAP_PIPE_MSG_HANDLE(__result) \
  }                                       \
  __result = _result;                     \
  }

template <typename _Resp>
void ServerImpl::HandlePipeMessage(PipeMessage pipe_msg, _Resp resp) {
  DWORD result = 0;
  if(pipe_msg.lParam&&pipe_msg.Msg<WEASEL_IPC_SETTINGS_PREPARE&&pipe_msg.Msg!=WEASEL_IPC_START_SESSION){
    auto owner=m_session_connections.find(pipe_msg.lParam);
    if(owner==m_session_connections.end()||owner->second!=m_request_connection){resp(0);return;}
  }

  MAP_PIPE_MSG_HANDLE(pipe_msg.Msg, pipe_msg.wParam, pipe_msg.lParam)
  PIPE_MSG_HANDLE(WEASEL_IPC_SETTINGS_PREPARE, OnSettings)
  PIPE_MSG_HANDLE(WEASEL_IPC_SETTINGS_COMMIT, OnSettings)
  PIPE_MSG_HANDLE(WEASEL_IPC_SETTINGS_ABORT, OnSettings)
  PIPE_MSG_HANDLE(WEASEL_IPC_SETTINGS_QUERY, OnSettings)
  PIPE_MSG_HANDLE(WEASEL_IPC_MOUSE_REGISTER, OnMouseCommand)
  PIPE_MSG_HANDLE(WEASEL_IPC_MOUSE_TAKE, OnMouseCommand)
  PIPE_MSG_HANDLE(WEASEL_IPC_MOUSE_EXECUTE, OnMouseCommand)
  PIPE_MSG_HANDLE(WEASEL_IPC_MOUSE_FINISH, OnMouseCommand)
  PIPE_MSG_HANDLE(WEASEL_IPC_MOUSE_PROFILE, OnMouseCommand)
  PIPE_MSG_HANDLE(WEASEL_IPC_MOUSE_VIEW, OnMouseCommand)
  PIPE_MSG_HANDLE(WEASEL_IPC_MOUSE_KEYBOARD_MODE, OnMouseCommand)
  PIPE_MSG_HANDLE(WEASEL_IPC_MOUSE_MODE_TAKE, OnMouseCommand)
  PIPE_MSG_HANDLE(WEASEL_IPC_SET_ASCII_MODE, OnMouseCommand)
  PIPE_MSG_HANDLE(WEASEL_IPC_MOUSE_SELECTION, OnMouseCommand)
  PIPE_MSG_HANDLE(WEASEL_IPC_PHYSICAL_CAPABILITY, OnPhysicalKey)
  PIPE_MSG_HANDLE(WEASEL_IPC_PHYSICAL_KEY, OnPhysicalKey)
  PIPE_MSG_HANDLE(WEASEL_IPC_PHYSICAL_QUERY, OnPhysicalKey)
  PIPE_MSG_HANDLE(WEASEL_IPC_ECHO, OnEcho)
  PIPE_MSG_HANDLE(WEASEL_IPC_START_SESSION, OnStartSession)
  PIPE_MSG_HANDLE(WEASEL_IPC_END_SESSION, OnEndSession)
  PIPE_MSG_HANDLE(WEASEL_IPC_PROCESS_KEY_EVENT, OnKeyEvent)
  PIPE_MSG_HANDLE(WEASEL_IPC_SHUTDOWN_SERVER, OnShutdownServer)
  PIPE_MSG_HANDLE(WEASEL_IPC_FOCUS_IN, OnFocusIn)
  PIPE_MSG_HANDLE(WEASEL_IPC_FOCUS_OUT, OnFocusOut)
  PIPE_MSG_HANDLE(WEASEL_IPC_UPDATE_INPUT_POS, OnUpdateInputPosition)
  PIPE_MSG_HANDLE(WEASEL_IPC_START_MAINTENANCE, OnStartMaintenance)
  PIPE_MSG_HANDLE(WEASEL_IPC_END_MAINTENANCE, OnEndMaintenance)
  PIPE_MSG_HANDLE(WEASEL_IPC_COMMIT_COMPOSITION, OnCommitComposition)
  PIPE_MSG_HANDLE(WEASEL_IPC_CLEAR_COMPOSITION, OnClearComposition);
  PIPE_MSG_HANDLE(WEASEL_IPC_SELECT_CANDIDATE_ON_CURRENT_PAGE,
                  OnSelectCandidateOnCurrentPage);
  PIPE_MSG_HANDLE(WEASEL_IPC_HIGHLIGHT_CANDIDATE_ON_CURRENT_PAGE,
                  OnHighlightCandidateOnCurrentPage);
  PIPE_MSG_HANDLE(WEASEL_IPC_CHANGE_PAGE, OnChangePage);
  PIPE_MSG_HANDLE(WEASEL_IPC_TRAY_COMMAND, OnCommand);
  END_MAP_PIPE_MSG_HANDLE(result);
  if(pipe_msg.Msg==WEASEL_IPC_START_SESSION&&result){m_session_owners[result]=m_request_pid;m_session_connections[result]=m_request_connection;}
  if(pipe_msg.Msg==WEASEL_IPC_END_SESSION){m_session_owners.erase(pipe_msg.lParam);m_session_connections.erase(pipe_msg.lParam);}
  resp(result);
}

PipeServer::PipeServer(std::wstring&& pn_cmd, SECURITY_ATTRIBUTES* s)
    : PipeChannel(std::move(pn_cmd), s) {}

void PipeServer::Listen(ServerHandler const& handler) {
  for (;;) {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    try {
      boost::this_thread::interruption_point();
      pipe = _ConnectServerPipe(pname);
      boost::thread th(
          [handler, pipe] { _ProcessPipeThread(pipe, handler); });
    } catch (DWORD ex) {
      _FinalizePipe(pipe);
    }
    boost::this_thread::interruption_point();
  }
}

PipeServer::ServerRunner PipeServer::GetServerRunner(
    ServerHandler const& handler) {
  return [&handler, this]() { Listen(handler); };
}

void PipeServer::_ProcessPipeThread(HANDLE pipe, ServerHandler const& handler) {
  static std::atomic<ULONGLONG> next{0};auto epoch=++next;
  ServerPipeConnection connection;
  ULONG peer_pid=0;GetNamedPipeClientProcessId(pipe,&peer_pid);
  try {
    for (;;) {
      Res msg;
      connection.Receive(pipe,msg);
      if (msg.Msg == WEASEL_IPC_SHUTDOWN_SERVER && BihuaIsOtherServerCaller(pipe)) {
        DWORD rejected = 0;
        connection.Reply(pipe,rejected);
        continue;
      }
      handler(msg,peer_pid,epoch,false,connection,[&connection,pipe](Msg result){connection.Reply(pipe,result);});
    }
  } catch (...) {
    DisconnectNamedPipe(pipe);CloseHandle(pipe);
  }
  try{handler({},peer_pid,epoch,true,connection,[](Msg){});}catch(...){}
}

// weasel::Server

Server::Server() : m_pImpl(new ServerImpl) {}

Server::~Server() {
  if (m_pImpl)
    delete m_pImpl;
}

int Server::Start() {
  return m_pImpl->Start();
}

int Server::Stop() {
  return m_pImpl->Stop();
}

int Server::Run() {
  return m_pImpl->Run();
}

void Server::SetRequestHandler(RequestHandler* pHandler) {
  m_pImpl->SetRequestHandler(pHandler);
}

void Server::AddMenuHandler(UINT uID, CommandHandler handler) {
  m_pImpl->AddMenuHandler(uID, handler);
}

HWND Server::GetHWnd() {
  return m_pImpl->m_hWnd;
}
