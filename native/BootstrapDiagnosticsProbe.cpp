#define UNICODE
#define _UNICODE
#include <windows.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include "BootstrapDiagnostics.h"
int wmain(int argc,wchar_t** argv){
  if(argc>1&&!wcscmp(argv[1],L"--child")){
    std::cout<<"child stdout retained\n";std::cerr<<"\xe6\xb5\x8b\xe8\xaf\x95 runtime failure retained\n";return 42;
  }
  wchar_t self[32768]{},temp[32768]{};GetModuleFileNameW(nullptr,self,32768);GetTempPathW(32768,temp);
  BihuaSetup::Diagnostics diagnostics;diagnostics.Begin(self);assert(!diagnostics.path.empty()&&std::filesystem::exists(diagnostics.path));
  diagnostics.Step(L"测试解包前失败");
  bool failed=false;
  try{diagnostics.Run(std::filesystem::path(temp)/L"BihuaMissingRuntime-no-such-file.exe",L"");}
  catch(const BihuaSetup::Failure& error){
    failed=true;auto report=diagnostics.Report(error.detail);
    assert(report.find(L"测试解包前失败")!=std::wstring::npos&&report.find(L"0x00000002")!=std::wstring::npos);
    assert(report.find(diagnostics.path.wstring())!=std::wstring::npos);
  }
  assert(failed);
  diagnostics.Step(L"测试子进程输出");assert(diagnostics.Run(self,L"--child")==42);
  auto output=diagnostics.OutputTail();assert(output.find(L"child stdout retained")!=std::wstring::npos&&output.find(L"测试 runtime failure retained")!=std::wstring::npos);
  assert(output.find(L"Exit code:")==std::wstring::npos);
  auto report=diagnostics.Report(L"故障注入");assert(report.find(L"故障注入")!=std::wstring::npos);
  std::ifstream stream(diagnostics.path,std::ios::binary);std::string log((std::istreambuf_iterator<char>(stream)),{});
  assert(log.find("Executable:")!=std::string::npos&&log.find("Exit code: 42 (0x0000002A)")!=std::string::npos);
  std::cout<<"{\"result\":\"PASS\",\"log_created_before_runtime\":true,\"win32_error_retained\":true,\"stdout_stderr_retained\":true,\"utf8_diagnostic\":true,\"failed_stage_visible\":true,\"own_test_processes_only\":true}"<<std::endl;
}
