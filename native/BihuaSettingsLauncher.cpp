#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#pragma comment(lib,"shell32.lib")

namespace {
std::wstring Quote(const std::wstring& value){
  std::wstring out=L"\"";size_t slashes=0;
  for(auto ch:value){if(ch==L'\\'){++slashes;continue;}if(ch==L'\"'){out.append(slashes*2+1,L'\\');out+=ch;}else{out.append(slashes,L'\\');out+=ch;}slashes=0;}
  out.append(slashes*2,L'\\');return out+L"\"";
}
DWORD RunShort(const std::filesystem::path& executable,const std::wstring& args,DWORD timeout=3000){
  auto command=Quote(executable.wstring())+L" "+args;STARTUPINFOW startup{sizeof(startup)};
  startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;PROCESS_INFORMATION process{};
  if(!CreateProcessW(executable.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,executable.parent_path().c_str(),&startup,&process))return 3;
  auto waited=WaitForSingleObject(process.hProcess,timeout);DWORD result=3;
  if(waited==WAIT_OBJECT_0)GetExitCodeProcess(process.hProcess,&result);
  else{TerminateProcess(process.hProcess,ERROR_TIMEOUT);WaitForSingleObject(process.hProcess,500);result=ERROR_TIMEOUT;}
  CloseHandle(process.hThread);CloseHandle(process.hProcess);return result;
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){
  wchar_t executable[32768]{};GetModuleFileNameW(nullptr,executable,32768);
  auto directory=std::filesystem::path(executable).parent_path();
  int count=0;auto arguments=CommandLineToArgvW(GetCommandLineW(),&count);if(!arguments)return 2;
  bool worker=false,invalid=false;std::wstring page=L"keys",smoke,user;
  std::vector<std::wstring> seen;
  for(int i=1;i<count&&!invalid;++i){
    std::wstring name=arguments[i];if(std::find(seen.begin(),seen.end(),name)!=seen.end()){invalid=true;break;}seen.push_back(name);
    if(name==L"--server-owned")worker=true;
    else if((name==L"--page"||name==L"--smoke"||name==L"--rime-dir")&&i+1<count){
      auto value=std::wstring(arguments[++i]);if(name==L"--page")page=value;else if(name==L"--smoke")smoke=value;else user=value;
    }else invalid=true;
  }
  LocalFree(arguments);
  const std::vector<std::wstring> pages={L"keys",L"mouse",L"paging",L"prediction",L"words",L"strokes",L"appearance"};
  auto selected=std::find(pages.begin(),pages.end(),page);
  if(invalid||selected==pages.end()||smoke.empty()!=user.empty()||(!smoke.empty()&&worker))return 2;
  if(!worker&&smoke.empty()){
    // The current backend owns the production process environment and profile.
    const auto deadline=GetTickCount64()+30000;
    auto result=RunShort(directory/L"WeaselServer.exe",L"/bihua-settings");
    if(result){
      wchar_t system[32768]{};GetSystemDirectoryW(system,32768);
      RunShort(std::filesystem::path(system)/L"schtasks.exe",L"/Run /TN BihuaInputMethod");
      // Starting the scheduled backend can outlive schtasks itself. Poll the
      // existing command within one total deadline, without launching a server.
      while(result && GetTickCount64()<deadline){
        Sleep(200);
        auto remaining=deadline>GetTickCount64()?deadline-GetTickCount64():0;
        if(!remaining)break;
        result=RunShort(directory/L"WeaselServer.exe",L"/bihua-settings",static_cast<DWORD>((std::min<ULONGLONG>)(remaining,3000)));
      }
    }
    if(result){MessageBoxW(nullptr,L"输入法后台尚未就绪，设置没有打开。请稍后重试。",L"笔画设置",MB_ICONERROR);return 3;}
    // Acknowledged dispatch is not proof that the worker reached WindowReady.
    while(GetTickCount64()<deadline){
      auto window=FindWindowW(L"BihuaNativeSettingsV20",nullptr);
      if(window && IsWindowVisible(window) && GetPropW(window,L"BihuaSettingsViewV1")){
        DWORD_PTR reply=0;
        if(SendMessageTimeoutW(window,WM_APP+2,selected-pages.begin(),0,SMTO_ABORTIFHUNG,500,&reply))return 0;
      }
      Sleep(100);
    }
    MessageBoxW(nullptr,L"设置窗口尚未就绪。若原设置窗口有未保存提示，请先处理该提示后重试。",L"笔画设置",MB_ICONERROR);return 4;
  }
  const auto script=directory/L"scripts/Native-Settings.py",python=directory/L"python/pythonw.exe";
  if(!std::filesystem::is_regular_file(script)||!std::filesystem::is_regular_file(python)){
    MessageBoxW(nullptr,L"笔画设置文件不存在，请重新安装设置入口。",L"笔画设置",MB_ICONERROR);return 2;
  }
  std::wstring command=Quote(python.wstring())+L" -X utf8 -B "+Quote(script.wstring())+L" --page "+Quote(page);
  if(worker)command+=L" --server-owned";
  else command+=L" --rime-dir "+Quote(user)+L" --smoke "+Quote(smoke);
  STARTUPINFOW startup{sizeof(startup)};startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;PROCESS_INFORMATION process{};
  if(!CreateProcessW(python.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,directory.c_str(),&startup,&process))return 3;
  WaitForSingleObject(process.hProcess,15000);DWORD result=1;GetExitCodeProcess(process.hProcess,&result);
  CloseHandle(process.hThread);CloseHandle(process.hProcess);
  std::ofstream receipt(directory/L"settings-last-launch.json");
  receipt<<"{\"launcher_pid\":"<<GetCurrentProcessId()<<",\"settings_pid\":"<<process.dwProcessId<<",\"exit_code\":"<<result<<",\"server_owned\":"<<(worker?"true":"false")<<"}";
  if(result!=0&&result!=STILL_ACTIVE&&worker)MessageBoxW(nullptr,L"笔画设置未能启动，请查看设置服务日志。",L"笔画设置",MB_ICONERROR);
  return result==STILL_ACTIVE?0:static_cast<int>(result);
}
