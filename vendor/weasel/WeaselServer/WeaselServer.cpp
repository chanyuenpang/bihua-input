// WeaselServer.cpp : main source file for WeaselServer.exe
//
//	WTL MessageLoop 封装了消息循环. 实现了 getmessage/dispatchmessage....

#include "stdafx.h"
#include "resource.h"
#include "WeaselService.h"
#include <WeaselIPC.h>
#include <WeaselUI.h>
#include <RimeWithWeasel.h>
#include <WeaselUtility.h>
#include <winsparkle.h>
#include <functional>
#include <ShellScalingApi.h>
#include <WinUser.h>
#include <memory>
#include <fstream>
#include <atlstr.h>
#pragma comment(lib, "Shcore.lib")
CAppModule _Module;

int WINAPI _tWinMain(HINSTANCE hInstance,
                     HINSTANCE /*hPrevInstance*/,
                     LPTSTR lpstrCmdLine,
                     int nCmdShow) {
  LANGID langId = get_language_id();
  SetThreadUILanguage(langId);
  SetThreadLocale(langId);

  if (!IsWindowsBlueOrLaterEx()) {
    CString info, cap;
    info.LoadStringW(IDS_STR_SYSTEM_VERSION_WARNING);
    cap.LoadStringW(IDS_STR_SYSTEM_VERSION_WARNING_CAPTION);
    MessageBoxExW(NULL, info, cap, MB_ICONERROR, langId);
    return 0;
  }
  SetProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE);

  // 防止服务进程开启输入法
  ImmDisableIME(-1);

  WCHAR user_name[20] = {0};
  DWORD size = _countof(user_name);
  GetUserName(user_name, &size);
  if (!_wcsicmp(user_name, L"SYSTEM")) {
    return 1;
  }

  HRESULT hRes = ::CoInitialize(NULL);
  // If you are running on NT 4.0 or higher you can use the following call
  // instead to make the EXE free threaded. This means that calls come in on a
  // random RPC thread.
  // HRESULT hRes = ::CoInitializeEx(NULL, COINIT_MULTITHREADED);
  ATLASSERT(SUCCEEDED(hRes));

  // this resolves ATL window thunking problem when Microsoft Layer for Unicode
  // (MSLU) is used
  ::DefWindowProc(NULL, 0, 0, 0L);

  AtlInitCommonControls(
      ICC_BAR_CLASSES);  // add flags to support other controls

  hRes = _Module.Init(NULL, hInstance);
  ATLASSERT(SUCCEEDED(hRes));
  if(wcsncmp(lpstrCmdLine,L"/bihua-settings-probe",21)==0){
    int count=0;auto args=CommandLineToArgvW(GetCommandLineW(),&count);
    int result=2;
    if(args&&count==6)result=RimeWithWeaselHandler::VerifySettingsRuntime(args[2],args[3],args[4],args[5]);
    if(args)LocalFree(args);return result;
  }
  if(wcsncmp(lpstrCmdLine,L"/bihua-association-probe",24)==0){
    int count=0;auto args=CommandLineToArgvW(GetCommandLineW(),&count);
    int result=2;
    if(args&&count==5)result=RimeWithWeaselHandler::VerifyAssociationRuntime(args[2],args[3],args[4]);
    if(args)LocalFree(args);return result;
  }

  if (!wcscmp(L"/userdir", lpstrCmdLine)) {
    CreateDirectory(WeaselUserDataPath().c_str(), NULL);
    WeaselServerApp::explore(WeaselUserDataPath());
    return 0;
  }
  if (!wcscmp(L"/weaseldir", lpstrCmdLine)) {
    WeaselServerApp::explore(WeaselServerApp::install_dir());
    return 0;
  }
  if (!wcscmp(L"/ascii", lpstrCmdLine) || !wcscmp(L"/nascii", lpstrCmdLine)) {
    weasel::Client client;
    bool ascii = !wcscmp(L"/ascii", lpstrCmdLine);
    if (client.Connect())  // try to connect to running server
    {
      if (ascii)
        client.TrayCommand(ID_WEASELTRAY_ENABLE_ASCII);
      else
        client.TrayCommand(ID_WEASELTRAY_DISABLE_ASCII);
    }
    return 0;
  }

  if (!wcscmp(L"/bihua-enable", lpstrCmdLine)) {
    weasel::Client client;
    if (!client.Connect()) return 2;
    client.TrayCommand(ID_BIHUA_ENABLE);
    return 0;
  }
  if (!wcscmp(L"/bihua-reload", lpstrCmdLine)) {
    weasel::Client client;
    if (!client.Connect()) return 2;
    client.StartMaintenance(); client.EndMaintenance();
    return 0;
  }
  if (!wcscmp(L"/bihua-settings", lpstrCmdLine)) {
    weasel::Client client;
    if (!client.Connect()) return 2;
    return client.TrayCommandResult(ID_WEASELTRAY_BIHUA_SETTINGS) ? 0 : 3;
  }
  if (!wcscmp(L"/bihua-engine-probe", lpstrCmdLine)) {
    weasel::Client client;
    if (!client.Connect()) return 2;
    client.StartSession();
    std::string status_lines;
    client.GetResponseData([&](LPWSTR buffer, DWORD length) {
      std::wstring response(buffer);
      size_t position = 0;
      while (position < response.size()) {
        auto end = response.find(L'\n', position);
        auto line = response.substr(position, end == std::wstring::npos ? end : end-position);
        if (line.find(L"status.") == 0) status_lines += wtou8(line) + "\n";
        if (end == std::wstring::npos) break;
        position = end + 1;
      }
      return true;
    });
    std::ofstream proof(WeaselServerApp::install_dir() / L"bihua-engine-session.txt");
    proof << status_lines;
    bool alive = client.Echo();
    client.FocusOut();
    client.EndSession();
    return alive && status_lines.find("status.schema_id=bihua_mvp") != std::string::npos ? 0 : 3;
  }
  // command line option /q stops the running server
  bool quit = !wcscmp(L"/q", lpstrCmdLine) || !wcscmp(L"/quit", lpstrCmdLine);
  // restart if already running
  {
    weasel::Client client;
    if (client.Connect())  // try to connect to running server
    {
      client.ShutdownServer();
      if (quit)
        return 0;
      int retry = 0;
      while (client.Connect() && retry < 10) {
        client.ShutdownServer();
        retry++;
        Sleep(50);
      }
      if (retry >= 10)
        return 0;
    } else if (quit)
      return 0;
  }

  bool check_updates = !wcscmp(L"/update", lpstrCmdLine);
  if (check_updates) {
    WeaselServerApp::check_update();
  }

  CreateDirectory(WeaselUserDataPath().c_str(), NULL);

  int nRet = 0;
  try {
    WeaselServerApp app;
    RegisterApplicationRestart(NULL, 0);
    nRet = app.Run();
  } catch (...) {
    // bad luck...
    nRet = -1;
  }

  _Module.Term();
  ::CoUninitialize();

  return nRet;
}
