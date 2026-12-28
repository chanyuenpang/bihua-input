#define UNICODE
#define _UNICODE
#include <windows.h>
#include <msctf.h>
#include <atlbase.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "BihuaLegacyStartup.h"

static const GUID BihuaClass={0x2f2765ad,0xe1d8,0x4e3f,{0x94,0x07,0xc6,0xa3,0xc0,0xc9,0x29,0xd2}};
static const GUID BihuaProfile={0xa98d9568,0x9281,0x4ba8,{0xbe,0xd5,0x7f,0xba,0x86,0x50,0x77,0xde}};
static const GUID PreviousClass={0xe7917d61,0x9cf4,0x5902,{0xb4,0x72,0xcc,0x3a,0x5c,0xcc,0x78,0x4d}};
static const GUID PreviousProfile={0xe1358019,0xe9eb,0x5647,{0xb6,0x39,0x13,0x75,0x24,0x7a,0xe4,0x2a}};
static const GUID AncestorClass={0x386cf5f8,0x2ac3,0x5ff5,{0x84,0xfd,0xae,0x4a,0x32,0x1d,0x81,0x94}};
static const GUID AncestorProfile={0x3d3aa6bb,0xff5d,0x5bbd,{0xae,0x30,0x99,0xce,0x8a,0x6a,0x94,0xea}};
static const GUID OldestClass={0x1d31bf35,0xf1b8,0x4352,{0x98,0x0e,0xb3,0x37,0x26,0x4d,0x82,0xfb}};
static const GUID OldestProfile={0x49504670,0x200c,0x4a58,{0x9a,0x4f,0x72,0xb7,0xdc,0x6c,0xfb,0xa2}};
static const GUID StockClass={0xa3f4cded,0xb1e9,0x41ee,{0x9c,0xa6,0x7b,0x4d,0x0d,0xe6,0xcb,0x0a}};
static const GUID StockProfile={0x3d02cab6,0x2b8e,0x4781,{0xba,0x20,0x1c,0x92,0x67,0x52,0x94,0x67}};

static const GUID OwnedProfiles[][2]={{{0x2f2765ad,0xe1d8,0x4e3f,{0x94,0x07,0xc6,0xa3,0xc0,0xc9,0x29,0xd2}},{0xa98d9568,0x9281,0x4ba8,{0xbe,0xd5,0x7f,0xba,0x86,0x50,0x77,0xde}}},{{0xe7917d61,0x9cf4,0x5902,{0xb4,0x72,0xcc,0x3a,0x5c,0xcc,0x78,0x4d}},{0xe1358019,0xe9eb,0x5647,{0xb6,0x39,0x13,0x75,0x24,0x7a,0xe4,0x2a}}},{{0xa18cbb69,0xfc20,0x5732,{0x93,0x19,0x73,0xf5,0x67,0xe2,0xe0,0x34}},{0xc9183c0e,0x2400,0x5025,{0x95,0xfc,0x8e,0x29,0xb9,0x76,0x4c,0x1f}}},{{0xcd690a2e,0x153a,0x533f,{0x81,0xb1,0x78,0x4c,0x52,0x07,0xd1,0xc2}},{0x81a75536,0x607a,0x5ab3,{0xa6,0x2d,0x3b,0x3b,0xde,0xd0,0x72,0x6b}}},{{0x386cf5f8,0x2ac3,0x5ff5,{0x84,0xfd,0xae,0x4a,0x32,0x1d,0x81,0x94}},{0x3d3aa6bb,0xff5d,0x5bbd,{0xae,0x30,0x99,0xce,0x8a,0x6a,0x94,0xea}}},{{0x1d31bf35,0xf1b8,0x4352,{0x98,0x0e,0xb3,0x37,0x26,0x4d,0x82,0xfb}},{0x49504670,0x200c,0x4a58,{0x9a,0x4f,0x72,0xb7,0xdc,0x6c,0xfb,0xa2}}}};

int wmain(int argc,wchar_t** argv) {
  const bool machine=argc==4 && !wcscmp(argv[1],L"--machine");
  const bool activate=argc==4 && !wcscmp(argv[1],L"--activate");
  const bool restoreOwned=argc==5 && !wcscmp(argv[1],L"--restore-owned");
  const bool inspect=argc==4 && !wcscmp(argv[1],L"--inspect");
  const bool verify=argc==4 && !wcscmp(argv[1],L"--verify-machine");
  const bool retire=argc==4 && !wcscmp(argv[1],L"--retire-previous");
  const bool remove=argc==4 && !wcscmp(argv[1],L"--disable-owned");
  const bool restore=(argc==5||argc==7||argc==9) && !wcscmp(argv[1],L"--restore-user");
  const bool option=machine||activate||inspect||restore||verify||retire||remove||restoreOwned;
  if(argc!=3 && !option)return 2;
  auto directory=std::filesystem::path(argv[option?2:1]);
  std::ofstream report{std::filesystem::path(argv[option?3:2])};
  BihuaLegacyStartup legacy;
  auto finish=[&](const char* phase,HRESULT hr){
    LONG recovery=FAILED(hr)?legacy.Rollback():ERROR_SUCCESS;
    report<<"{\"phase\":\""<<phase<<"\",\"hresult\":"<<static_cast<unsigned long>(hr)<<",\"legacy_run_removed\":"<<legacy.removed.size()<<",\"legacy_run_recovery\":"<<recovery<<"}";return FAILED(hr)?1:0;
  };
  HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
  if(FAILED(hr))return finish("COM_initialize",hr);
  if(verify){
    CComPtr<ITfInputProcessorProfileMgr> manager;
    hr=manager.CoCreateInstance(CLSID_TF_InputProcessorProfiles);if(FAILED(hr))return finish("profile_manager",hr);
    TF_INPUTPROCESSORPROFILE profile{};
    hr=manager->GetProfile(TF_PROFILETYPE_INPUTPROCESSOR,0x0804,BihuaClass,BihuaProfile,nullptr,&profile);
    if(FAILED(hr))return finish("machine_profile_missing",hr);
    CComPtr<ITfCategoryMgr> categories;hr=categories.CoCreateInstance(CLSID_TF_CategoryMgr);
    if(FAILED(hr))return finish("category_manager",hr);
    CComPtr<IEnumGUID> values;hr=categories->EnumCategoriesInItem(BihuaClass,&values);
    if(FAILED(hr))return finish("machine_categories_missing",hr);
    std::vector<GUID> registered;GUID value{};ULONG count=0;
    while(values->Next(1,&value,&count)==S_OK)registered.push_back(value);
    const GUID required[]={GUID_TFCAT_TIP_KEYBOARD,GUID_TFCAT_TIPCAP_SECUREMODE,GUID_TFCAT_TIPCAP_UIELEMENTENABLED,
      GUID_TFCAT_TIPCAP_COMLESS,GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT,
      GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT,GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER,GUID_TFCAT_DISPLAYATTRIBUTEPROPERTY};
    for(const auto& category:required){bool found=false;for(const auto& item:registered)if(IsEqualGUID(item,category))found=true;
      if(!found)return finish("machine_category_missing",E_FAIL);}
    return finish("machine_verified",S_OK);
  }
  if(restoreOwned){
    wchar_t* end=nullptr;auto mask=wcstoul(argv[4],&end,10);
    constexpr size_t count=sizeof(OwnedProfiles)/sizeof(OwnedProfiles[0]);
    if(!end||*end||mask>=(1ul<<count))return finish("owned_mask_invalid",E_INVALIDARG);
    CComPtr<ITfInputProcessorProfiles> profiles;hr=profiles.CoCreateInstance(CLSID_TF_InputProcessorProfiles);
    if(FAILED(hr))return finish("profile_preferences",hr);
    for(size_t i=0;i<count;++i){
      BOOL enabled=FALSE;const BOOL desired=(mask&(1ul<<i))?TRUE:FALSE;
      hr=profiles->IsEnabledLanguageProfile(OwnedProfiles[i][0],0x0804,OwnedProfiles[i][1],&enabled);
      if(FAILED(hr)){if(desired)return finish("owned_profile_missing",hr);continue;}
      if(enabled!=desired){hr=profiles->EnableLanguageProfile(OwnedProfiles[i][0],0x0804,OwnedProfiles[i][1],desired);if(FAILED(hr))return finish("owned_profile_restore",hr);}
    }
    return finish("owned_profiles_restored",S_OK);
  }
  if(retire||remove){
    CComPtr<ITfInputProcessorProfiles> profiles;hr=profiles.CoCreateInstance(CLSID_TF_InputProcessorProfiles);
    if(FAILED(hr))return finish("profile_preferences",hr);
    constexpr size_t count=sizeof(OwnedProfiles)/sizeof(OwnedProfiles[0]);
    for(size_t i=1;i<count;++i){
      const auto& tip=OwnedProfiles[i];
      BOOL enabled=FALSE;
      if(SUCCEEDED(profiles->IsEnabledLanguageProfile(tip[0],0x0804,tip[1],&enabled))&&enabled){
        hr=profiles->EnableLanguageProfile(tip[0],0x0804,tip[1],FALSE);
        if(FAILED(hr))return finish("previous_generation_disable",hr);
      }
    }
    if(remove)hr=profiles->EnableLanguageProfile(BihuaClass,0x0804,BihuaProfile,FALSE);
    return finish("previous_generation_retired",hr);
  }
  if(inspect||restore) {
    CComPtr<ITfInputProcessorProfiles> profiles;
    hr=profiles.CoCreateInstance(CLSID_TF_InputProcessorProfiles);
    if(FAILED(hr))return finish("profile_preferences",hr);
    BOOL own_enabled=FALSE,stock_enabled=FALSE,previous_enabled=FALSE;
    if(restore) {
      hr=profiles->EnableLanguageProfile(BihuaClass,0x0804,BihuaProfile,!wcscmp(argv[4],L"2")?TRUE:FALSE);
      if(FAILED(hr))return finish("own_profile_disable",hr);
      if(argc==9){
        profiles->EnableLanguageProfile(PreviousClass,0x0804,PreviousProfile,!wcscmp(argv[7],L"1"));
        hr=profiles->EnableLanguageProfile(StockClass,0x0804,StockProfile,!wcscmp(argv[8],L"1"));
        if(FAILED(hr))return finish("stock_profile_restore",hr);
      }
      if(!wcscmp(argv[4],L"1")) {
        hr=profiles->EnableLanguageProfile(StockClass,0x0804,StockProfile,TRUE);
        if(FAILED(hr))return finish("previous_profile_enable",hr);
        hr=profiles->SetDefaultLanguageProfile(0x0804,StockClass,StockProfile);
        if(FAILED(hr))return finish("previous_default",hr);
      }
      if(argc>=7) {
        GUID previous_class{},previous_profile{};
        if(FAILED(CLSIDFromString(argv[5],&previous_class))||FAILED(CLSIDFromString(argv[6],&previous_profile)))
          return finish("previous_default_parse",E_INVALIDARG);
        hr=profiles->SetDefaultLanguageProfile(0x0804,previous_class,previous_profile);
        if(FAILED(hr))return finish("previous_default_restore",hr);
        CComPtr<ITfInputProcessorProfileMgr> previous_manager;
        hr=previous_manager.CoCreateInstance(CLSID_TF_InputProcessorProfiles);
        if(FAILED(hr))return finish("previous_profile_manager",hr);
        hr=previous_manager->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR,0x0804,previous_class,previous_profile,nullptr,
            TF_IPPMF_FORSESSION|TF_IPPMF_ENABLEPROFILE|TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
        if(FAILED(hr))return finish("previous_profile_activation",hr);
      }
      return finish("user_profile_restored",S_OK);
    }
    hr=profiles->IsEnabledLanguageProfile(BihuaClass,0x0804,BihuaProfile,&own_enabled);
    if(FAILED(hr))return finish("own_profile_query",hr);
    profiles->IsEnabledLanguageProfile(StockClass,0x0804,StockProfile,&stock_enabled);
    profiles->IsEnabledLanguageProfile(PreviousClass,0x0804,PreviousProfile,&previous_enabled);
    CLSID current_class{};GUID current_profile{};
    hr=profiles->GetDefaultLanguageProfile(0x0804,GUID_TFCAT_TIP_KEYBOARD,&current_class,&current_profile);
    if(FAILED(hr))return finish("default_profile_query",hr);
    unsigned long ownedMask=0;
    for(size_t i=0;i<sizeof(OwnedProfiles)/sizeof(OwnedProfiles[0]);++i){BOOL enabled=FALSE;if(SUCCEEDED(profiles->IsEnabledLanguageProfile(OwnedProfiles[i][0],0x0804,OwnedProfiles[i][1],&enabled))&&enabled)ownedMask|=(1ul<<i);}
    const bool own_default=IsEqualGUID(current_class,BihuaClass)&&IsEqualGUID(current_profile,BihuaProfile);
    wchar_t class_text[40]{},profile_text[40]{};
    StringFromGUID2(current_class,class_text,40);StringFromGUID2(current_profile,profile_text,40);
    const std::wstring wc(class_text),wp(profile_text);
    const std::string previous_class(wc.begin(),wc.end()),previous_profile(wp.begin(),wp.end());
    report<<"{\"phase\":\"inspected\",\"hresult\":0,\"own_enabled\":"<<(own_enabled?"true":"false")
          <<",\"owned_enable_mask\":"<<ownedMask<<",\"stock_enabled\":"<<(stock_enabled?"true":"false")<<",\"previous_enabled\":"<<(previous_enabled?"true":"false")<<",\"own_default\":"<<(own_default?"true":"false")
          <<",\"default_class\":\""<<previous_class<<"\",\"default_profile\":\""<<previous_profile<<"\"}";
    return 0;
  }
  if(machine) {
    wchar_t program_files[32768]{};
    if(!GetEnvironmentVariableW(L"ProgramFiles",program_files,32768))return finish("program_directory",E_FAIL);
    const auto destination=std::filesystem::path(program_files)/L"BihuaInputMethod"/L"0.5.17";
    std::error_code error;
    std::filesystem::create_directories(destination,error);
    if(error)return finish("protected_directory",HRESULT_FROM_WIN32(error.value()));
    for(const auto* name:{L"bihua64.dll",L"bihua32.dll",L"LICENSE.txt"}) {
      const auto source=directory/name,target=destination/name;
      if(std::filesystem::exists(target)) {
        std::ifstream left(source,std::ios::binary),right(target,std::ios::binary);
        std::string a((std::istreambuf_iterator<char>(left)),{}),b((std::istreambuf_iterator<char>(right)),{});
        if(a!=b)return finish("existing_binary_conflict",E_UNEXPECTED);
      } else {
        std::filesystem::copy_file(source,target,std::filesystem::copy_options::none,error);
        if(error)return finish("frontend_copy",HRESULT_FROM_WIN32(error.value()));
      }
    }
    auto retired=legacy.Retire(destination/L"legacy-startup-backup",(std::filesystem::path(program_files)/L"Rime/weasel-0.17.4/WeaselServer.exe").wstring());
    if(retired)return finish("legacy_startup_retirement",HRESULT_FROM_WIN32(retired));
    directory=destination;
  }
  const std::wstring key=L"Software\\Classes\\CLSID\\{E7917D61-9CF4-5902-B472-CC3A5CCC784D}\\InprocServer32";
  if(!activate)for(auto view:{KEY_WOW64_64KEY,KEY_WOW64_32KEY}) {
    HKEY registry{};
    LONG result=RegCreateKeyExW(machine?HKEY_LOCAL_MACHINE:HKEY_CURRENT_USER,key.c_str(),0,nullptr,0,KEY_WRITE|view,nullptr,&registry,nullptr);
    if(result)return finish("class_registration",HRESULT_FROM_WIN32(result));
    const auto file=(directory/(view==KEY_WOW64_64KEY?L"bihua64.dll":L"bihua32.dll")).wstring();
    result=RegSetValueExW(registry,nullptr,0,REG_SZ,reinterpret_cast<const BYTE*>(file.c_str()),static_cast<DWORD>((file.size()+1)*sizeof(wchar_t)));
    if(!result)result=RegSetValueExW(registry,L"ThreadingModel",0,REG_SZ,reinterpret_cast<const BYTE*>(L"Apartment"),sizeof(L"Apartment"));
    RegCloseKey(registry);
    if(result)return finish("class_registration",HRESULT_FROM_WIN32(result));
  }
  auto module=LoadLibraryW((directory/L"bihua64.dll").c_str());
  if(!module)return finish("frontend_load",HRESULT_FROM_WIN32(GetLastError()));
  CComPtr<ITfInputProcessorProfileMgr> manager;
  hr=manager.CoCreateInstance(CLSID_TF_InputProcessorProfiles);
  if(FAILED(hr))return finish("profile_manager",hr);
  const auto icon=(directory/L"bihua64.dll").wstring();
  const std::wstring description=L"笔画输入法";
  if(!activate) {
    hr=manager->RegisterProfile(BihuaClass,0x0804,BihuaProfile,description.c_str(),static_cast<ULONG>(description.size()),
          icon.c_str(),static_cast<ULONG>(icon.size()),0,nullptr,0,machine?FALSE:TRUE,0);
    if(FAILED(hr))return finish("profile_registration",hr);
  }
  CComPtr<ITfCategoryMgr> categories;
  hr=categories.CoCreateInstance(CLSID_TF_CategoryMgr);
  if(FAILED(hr))return finish("category_manager",hr);
  const GUID supported[]={GUID_TFCAT_TIP_KEYBOARD,GUID_TFCAT_TIPCAP_SECUREMODE,GUID_TFCAT_TIPCAP_UIELEMENTENABLED,
       GUID_TFCAT_TIPCAP_COMLESS,GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT,
       GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT,GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER,GUID_TFCAT_DISPLAYATTRIBUTEPROPERTY};
  if(!activate)for(const auto& category:supported) {
    hr=categories->RegisterCategory(BihuaClass,category,BihuaClass);
    if(FAILED(hr))return finish("category_registration",hr);
  }
  if(machine)return finish("machine_registered",S_OK);
  CComPtr<ITfInputProcessorProfiles> profiles;
  hr=profiles.CoCreateInstance(CLSID_TF_InputProcessorProfiles);
  if(FAILED(hr))return finish("profile_preferences",hr);
  hr=profiles->ChangeCurrentLanguage(0x0804);
  if(FAILED(hr))return finish("input_language",hr);
  hr=profiles->SetDefaultLanguageProfile(0x0804,BihuaClass,BihuaProfile);
  if(FAILED(hr))return finish("default_profile",hr);
  hr=manager->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR,0x0804,BihuaClass,BihuaProfile,nullptr,
       TF_IPPMF_FORSESSION|TF_IPPMF_ENABLEPROFILE|TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
  if(FAILED(hr))return finish("profile_activation",hr);
  // Enabling a previously disabled profile can rewrite language defaults.
  // Persist the default after activation has completed.
  hr=profiles->SetDefaultLanguageProfile(0x0804,BihuaClass,BihuaProfile);
  if(FAILED(hr))return finish("default_profile_after_activation",hr);
  BOOL stock_enabled=FALSE;
  const HRESULT stock_query=profiles->IsEnabledLanguageProfile(StockClass,0x0804,StockProfile,&stock_enabled);
  if(SUCCEEDED(stock_query)) {
    hr=profiles->EnableLanguageProfile(StockClass,0x0804,StockProfile,FALSE);
    if(FAILED(hr))return finish("stock_profile_disable",hr);
  }
  report<<"{\"phase\":\"activated\",\"hresult\":0,\"stock_enabled_before\":"<<(stock_enabled?"true":"false")<<"}";
  return 0;
}
