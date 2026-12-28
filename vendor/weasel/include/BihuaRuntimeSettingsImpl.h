// Included after the existing style readers in RimeWithWeasel.cpp.
#include <wincrypt.h>
#include <fstream>
#include <sstream>
#include <stdexcept>
#pragma comment(lib,"crypt32.lib")

namespace {
std::string SettingsBytes(const std::filesystem::path& path){
  if([](const std::wstring& file){auto attributes=GetFileAttributesW(file.c_str());return attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT);}(path.wstring()))throw std::runtime_error("configuration file cannot be a link");
  auto length=std::filesystem::file_size(path);
  if(length>2*1024*1024)throw std::runtime_error("configuration exceeds size limit");
  std::ifstream stream(path,std::ios::binary);
  if(!stream)throw std::runtime_error("configuration file is unreadable");
  return std::string(std::istreambuf_iterator<char>(stream),{});
}
std::string SettingsHash(const std::string& bytes){
  BYTE digest[32]{};DWORD length=32;
  if(!CryptHashCertificate2(L"SHA256",0,nullptr,reinterpret_cast<const BYTE*>(bytes.data()),static_cast<DWORD>(bytes.size()),digest,&length))
    throw std::runtime_error("configuration hash failed");
  std::string result;
  for(auto value:digest){char pair[3]{};sprintf_s(pair,"%02x",value);result+=pair;}
  return result;
}
std::string SettingsIdentity(const std::filesystem::path& path){
  HANDLE file=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
  if(file==INVALID_HANDLE_VALUE){
    auto error=GetLastError();if(error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND)return "missing";
    throw std::runtime_error("cannot identify settings file view");
  }
  BY_HANDLE_FILE_INFORMATION info{};bool ok=GetFileInformationByHandle(file,&info);CloseHandle(file);
  if(!ok)throw std::runtime_error("cannot identify settings file view");
  return std::to_string(info.dwVolumeSerialNumber)+":"+std::to_string(info.nFileIndexHigh)+":"+std::to_string(info.nFileIndexLow);
}
std::string SettingsViewFingerprint(const std::filesystem::path& root){
  std::string bytes="bihua-view-v1\n"+SettingsIdentity(root)+"\n";
  for(const wchar_t* name:{L".bihua-settings.json",L"bihua_mvp.custom.yaml",L"weasel.custom.yaml",L"build/bihua_mvp.schema.yaml",L"build/weasel.yaml"}){
    auto path=root/name;auto identity=SettingsIdentity(path);
    bytes+=wtou8(name)+"\t"+identity+"\t"+(identity=="missing"?"":SettingsHash(SettingsBytes(path)))+"\n";
  }
  return SettingsHash(bytes);
}
std::filesystem::path SettingsRuntimeRoot(){
  wchar_t executable[32768]{};if(!GetModuleFileNameW(nullptr,executable,32768))throw std::runtime_error("cannot locate settings runtime");
  return std::filesystem::path(executable).parent_path();
}
struct SettingsConfig {
  RimeConfig value{};
  explicit SettingsConfig(const std::string& bytes){
    if(!rime_api->config_init(&value))throw std::runtime_error("configuration allocation failed");
    if(!rime_api->config_load_string(&value,bytes.c_str())){rime_api->config_close(&value);throw std::runtime_error("configuration YAML is invalid");}
  }
  ~SettingsConfig(){rime_api->config_close(&value);}
  std::string String(const char* path)const{char result[1024]{};return rime_api->config_get_string(const_cast<RimeConfig*>(&value),path,result,sizeof(result))?result:"";}
  bool Boolean(const char* path,bool fallback=false)const{int value=fallback;return rime_api->config_get_bool(const_cast<RimeConfig*>(&this->value),path,&value)?!!value:fallback;}
  int Int(const char* path,int fallback=0)const{int value=fallback;return rime_api->config_get_int(const_cast<RimeConfig*>(&this->value),path,&value)?value:fallback;}
};
std::string SettingsQuote(const std::string& text){
  std::string out="\"";
  for(unsigned char ch:text){if(ch=='\\'||ch=='\"')out+='\\';if(ch<32)throw std::runtime_error("invalid configuration string");out+=ch;}
  return out+'\"';
}
BihuaPreparedSettings ReadSettingsCandidate(const std::filesystem::path& root,uint64_t revision,const std::string& source_hash,const std::string& compiled_hash,const weasel::UIStyle& base){
  const auto schema_bytes=SettingsBytes(root/L"build/bihua_mvp.schema.yaml");
  const auto style_bytes=SettingsBytes(root/L"build/weasel.yaml");
  if(SettingsHash(SettingsBytes(root/L"bihua_mvp.custom.yaml")+'\0'+SettingsBytes(root/L"weasel.custom.yaml"))!=source_hash||
     SettingsHash(schema_bytes+'\0'+style_bytes)!=compiled_hash)throw std::runtime_error("configuration source hash mismatch");
  SettingsConfig schema(schema_bytes),appearance(style_bytes);
  BihuaPreparedSettings candidate;candidate.revision=revision;candidate.stage=root;
  candidate.source_hash=source_hash;candidate.compiled_hash=compiled_hash;
  candidate.keys=BihuaPhysicalBindings::Read([&](const std::string& key){return schema.String(key.c_str());});
  if(!candidate.keys.valid)throw std::runtime_error("invalid or overlapping key bindings");
  candidate.style=base;_ReadUIStyle(&appearance.value,candidate.style,true);
  if(IsUserDarkMode())_UpdateUIStyleColor(&appearance.value,candidate.style,"style/color_scheme_dark");
  candidate.mouse=appearance.Boolean("bihua_mouse/enabled");candidate.info=appearance.Boolean("bihua_mouse/stroke_info",true);
  candidate.arrows=appearance.Boolean("bihua_mouse/arrow_navigation",true);candidate.copy=appearance.Boolean("bihua_mouse/copy_stroke",true);
  candidate.selection=appearance.Boolean("bihua_mouse/selection_stroke");
  candidate.keypad_center_start=schema.Boolean("bihua_keys/keypad_center_start");
  const auto pages=schema.Int("bihua_association/pages",5);
  if(pages<1||pages>5)throw std::runtime_error("invalid prediction page count");
  std::ostringstream projection;
  projection<<"{\"revision\":"<<SettingsQuote(std::to_string(revision))<<",\"association\":"<<(schema.Boolean("bihua_matcher/personal_association")?"true":"false")
      <<",\"pages\":"<<pages<<",\"page_keypad\":"<<(schema.Boolean("bihua_keys/page_keypad",true)?"true":"false")
      <<",\"keypad_center_start\":"<<(candidate.keypad_center_start?"true":"false")
      <<",\"symbol_toggle\":"<<SettingsQuote(schema.String("bihua_keys/symbol_toggle"))
      <<",\"letter_style\":"<<SettingsQuote(schema.String("bihua_keys/letter_style"));
  const char* names[]={"h","s","p","n","z","wildcard","separator"};
  for(const char* device:{"letter","keypad"}){
    projection<<",\""<<device<<"\":{";
    for(int i=0;i<7;++i){if(i)projection<<',';projection<<SettingsQuote(names[i])<<':'<<SettingsQuote(schema.String((std::string("bihua_keys/")+device+"/"+names[i]).c_str()));}
    projection<<'}';
  }
  projection<<",\"paging\":[";
  for(int i=0;i<128;++i){
    const auto prefix="key_binder/bindings/@"+std::to_string(i);
    auto accept=schema.String((prefix+"/accept").c_str());if(accept.empty())break;
    auto send=schema.String((prefix+"/send").c_str());
    if(schema.String((prefix+"/when").c_str())=="has_menu"&&(send=="Page_Up"||send=="Page_Down")){
      if(projection.str().back()!='[')projection<<',';
      projection<<'['<<SettingsQuote(accept)<<','<<SettingsQuote(send)<<']';
    }
  }
  projection<<"]}";candidate.projection=projection.str();return candidate;
}
}

bool RimeWithWeaselHandler::_RecoverSettingsFiles(){
  const auto root=_UserDataPath(),journal=root/L".bihua-settings-transaction.json";
  try{
    auto normalized=std::filesystem::weakly_canonical(root).wstring();
    std::transform(normalized.begin(),normalized.end(),normalized.begin(),towlower);
    auto mutex_name=L"Local\\BihuaSettings-"+u8tow(SettingsHash(wtou8(normalized)));
    struct Lease{HANDLE handle=nullptr;bool owned=false;~Lease(){if(owned)ReleaseMutex(handle);if(handle)CloseHandle(handle);}}lease;
    lease.handle=CreateMutexW(nullptr,FALSE,mutex_name.c_str());
    if(!lease.handle)throw std::runtime_error("cannot create settings recovery lock");
    auto waited=WaitForSingleObject(lease.handle,0);lease.owned=waited==WAIT_OBJECT_0||waited==WAIT_ABANDONED;
    if(!lease.owned)throw std::runtime_error("settings save is in progress; recovery deferred");
    if(!std::filesystem::exists(journal))return true;
    SettingsConfig saved(SettingsBytes(journal));
    auto backup_name=saved.String("backup");
    if(backup_name.size()!=32||backup_name.find_first_not_of("0123456789abcdef")!=std::string::npos)
      throw std::runtime_error("invalid recovery backup directory");
    const auto backup=root/L"bihua-settings-backups"/backup_name;
    for(auto path=backup;path!=root&&!path.empty();path=path.parent_path())
      if([](const std::wstring& file){auto attributes=GetFileAttributesW(file.c_str());return attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT);}(path.wstring()))throw std::runtime_error("recovery backup cannot be a link");
    const wchar_t* names[]={L"bihua_mvp.custom.yaml",L"weasel.custom.yaml",L"build/bihua_mvp.schema.yaml",L"build/weasel.yaml",L".bihua-settings.json"};
    std::string old_hash[5],new_hash[5],current[5];bool all_new=true;
    for(int i=0;i<5;++i){
      old_hash[i]=saved.String(("old_hashes/@"+std::to_string(i)).c_str());
      new_hash[i]=saved.String(("new_hashes/@"+std::to_string(i)).c_str());
      if(new_hash[i].size()!=64||(!old_hash[i].empty()&&old_hash[i].size()!=64))throw std::runtime_error("invalid recovery hash");
      auto target=root/names[i];current[i]=std::filesystem::exists(target)?SettingsHash(SettingsBytes(target)):"";
      if(current[i]!=new_hash[i])all_new=false;
      if(current[i]!=old_hash[i]&&current[i]!=new_hash[i])throw std::runtime_error("configuration changed outside interrupted save; preserving recovery files");
      if(!old_hash[i].empty()&&SettingsHash(SettingsBytes(backup/std::to_wstring(i)))!=old_hash[i])
        throw std::runtime_error("recovery backup hash mismatch");
    }
    // Manifest is published last. A complete verified generation can be loaded
    // on startup even when the previous process never acknowledged COMMIT.
    if(!all_new){
      for(int i=0;i<5;++i){
        auto target=root/names[i];if(current[i]==old_hash[i])continue;
        if(old_hash[i].empty()){
          if(!DeleteFileW(target.c_str()))throw std::runtime_error("cannot remove interrupted settings file");
        }else{
          auto temporary=target;temporary+=L".bihua-recover-"+std::to_wstring(GetCurrentProcessId());
          if(!CopyFileW((backup/std::to_wstring(i)).c_str(),temporary.c_str(),FALSE)||
             !MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("cannot restore interrupted settings file");
        }
      }
    }
    if(!DeleteFileW(journal.c_str()))throw std::runtime_error("cannot complete settings recovery");
    LOG(INFO)<<"Bihua settings recovered: "<<(all_new?"complete generation":"previous generation");return true;
  }catch(const std::exception& error){LOG(ERROR)<<"Bihua settings recovery required: "<<error.what();return false;}
}

void RimeWithWeaselHandler::_ApplyRuntimeSettings(DWORD session){
  auto found=m_session_status_map.find(session);
  if(!m_settings_revision||found==m_session_status_map.end()||found->second.settings_revision==m_settings_revision)return;
  rime_api->set_property(found->second.session_id,"bihua_runtime_settings",m_settings_projection.c_str());
  std::vector<char> verified(m_settings_projection.size()+1);
  if(rime_api->get_property(found->second.session_id,"bihua_runtime_settings",verified.data(),verified.size())&&m_settings_projection==verified.data())
    found->second.settings_revision=m_settings_revision;
}
void RimeWithWeaselHandler::_LoadRuntimeSettingsCold(){
  const auto root=_UserDataPath();const auto manifest=root/L".bihua-settings.json";
  if(!std::filesystem::is_regular_file(manifest))return;
  try{
    SettingsConfig saved(SettingsBytes(manifest));
    auto revision_text=saved.String("revision");
    uint64_t revision=std::stoull(revision_text);
    if(saved.Boolean("recovery_required"))throw std::runtime_error("settings recovery is required");
    auto candidate=ReadSettingsCandidate(root,revision,saved.String("source_hash"),saved.String("compiled_hash"),m_base_style);
    m_settings_revision=revision;m_settings_source_hash=candidate.source_hash;m_settings_projection=candidate.projection;
    static_cast<BihuaPhysicalBindings&>(m_keyboard_bindings)=candidate.keys;m_base_style=candidate.style;
    m_keypad_center_start=candidate.keypad_center_start;m_mouse_enabled=candidate.mouse;m_mouse_info=candidate.info;m_mouse_arrows=candidate.arrows;m_mouse_copy=candidate.copy;m_mouse_selection=candidate.selection;
  }catch(const std::exception& error){LOG(ERROR)<<"Bihua settings recovery required: "<<error.what();}
}
DWORD RimeWithWeaselHandler::SettingsCommand(WEASEL_IPC_COMMAND command,DWORD token,DWORD owner,const BihuaSettingsRequest* request,EatLine eat){
  auto report=[&](){
    size_t received=0,applied=0,legacy=0,valid=0;
    std::ostringstream clients;clients<<'[';
    for(const auto& pair:m_session_status_map){
      if(!pair.first||!rime_api->find_session(pair.second.session_id))continue;
      if(valid++)clients<<',';
      char build[80]{},app[260]{},protocol[8]{};
      rime_api->get_property(pair.second.session_id,"bihua_frontend_build",build,sizeof(build));
      rime_api->get_property(pair.second.session_id,"client_app",app,sizeof(app));
      rime_api->get_property(pair.second.session_id,"bihua_physical_protocol",protocol,sizeof(protocol));
      clients<<"{\"session\":"<<pair.first<<",\"app\":"<<SettingsQuote(app)<<",\"generation\":"<<SettingsQuote(build)<<",\"physical_protocol\":"<<(protocol[0]=='1'?1:0)
        <<",\"server_candidate_ui\":"<<(rime_api->get_option(pair.second.session_id,"bihua_server_candidate_ui")?"true":"false")
        <<",\"bounded_ipc\":"<<(rime_api->get_option(pair.second.session_id,"bihua_bounded_ipc")?"true":"false")
        <<",\"tray_only_mode\":"<<(rime_api->get_option(pair.second.session_id,"bihua_tray_only_mode")?"true":"false")<<'}';
      if(pair.second.settings_revision==m_settings_revision)++received;
      char revision[64]{};rime_api->get_property(pair.second.session_id,"bihua_runtime_applied",revision,sizeof(revision));
      if(revision==std::to_string(m_settings_revision))++applied;
      if(std::string(build)!="0.5.17")++legacy;
    }
    clients<<']';
    const auto learning=m_association_writer.Inspect();
    const auto learning_error=m_association_error.empty()?learning.error:m_association_error;
    std::ostringstream text;text<<"{\"revision\":"<<m_settings_revision<<",\"source_hash\":"<<SettingsQuote(m_settings_source_hash)
        <<",\"sessions\":"<<valid<<",\"sessions_received\":"<<received<<",\"sessions_lua_applied\":"<<applied
        <<",\"binding_version\":1,\"runtime_root\":"<<SettingsQuote(wtou8(SettingsRuntimeRoot().wstring()))
        <<",\"user_directory\":"<<SettingsQuote(wtou8(_UserDataPath().wstring()))<<",\"view_fingerprint\":"<<SettingsQuote(SettingsViewFingerprint(_UserDataPath()))
        <<",\"learning_staged_revision\":"<<learning.staged<<",\"learning_durable_revision\":"<<learning.durable
        <<",\"learning_error\":"<<SettingsQuote(learning_error)<<",\"learning_ready\":"<<(learning.ready&&learning_error.empty()?"true":"false")
        <<",\"legacy_sessions\":"<<legacy<<",\"clients\":"<<clients.str()<<",\"active_session\":"<<m_active_session<<",\"maintenance\":"<<(m_disabled?"true":"false")<<'}';
    auto line=u8tow(text.str());if(eat)eat(line);return DWORD(1);
  };
  try{
    if(command==WEASEL_IPC_SETTINGS_QUERY)return report();
    if(command==WEASEL_IPC_SETTINGS_COMMIT&&token&&token==m_settings_last_token&&owner==m_settings_last_owner)return report();
    if(command==WEASEL_IPC_SETTINGS_PREPARE){
      if(!request||request->magic!=0x42535231||request->version!=1||!request->revision||
         request->stage[767]||request->source_hash[64]||request->compiled_hash[64])throw std::runtime_error("invalid settings ABI");
      if(m_disabled)throw std::runtime_error("input engine is in maintenance");
      auto root=std::filesystem::weakly_canonical(_UserDataPath()/L".bihua-settings-stage");
      auto stage=std::filesystem::weakly_canonical(request->stage);
      if(stage.parent_path()!=root||stage.filename().wstring().size()!=32)throw std::runtime_error("settings stage is outside user scope");
      for(auto path=stage;!path.empty()&&path!=root.parent_path();path=path.parent_path())
        if([](const std::wstring& file){auto attributes=GetFileAttributesW(file.c_str());return attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT);}(path.wstring()))throw std::runtime_error("settings stage cannot be a link");
      auto candidate=ReadSettingsCandidate(stage,request->revision,request->source_hash,request->compiled_hash,m_base_style);
      if(candidate.revision<=m_settings_revision)throw std::runtime_error("stale settings revision");
      for(auto it=m_settings_pending.begin();it!=m_settings_pending.end();)if(GetTickCount64()-it->second.prepared_at>60000)it=m_settings_pending.erase(it);else++it;
      if(m_settings_pending.size()>=8)throw std::runtime_error("too many pending settings saves");
      candidate.owner=owner;candidate.prepared_at=GetTickCount64();token=++m_settings_token;if(!token)token=++m_settings_token;
      m_settings_pending[token]=std::move(candidate);return token;
    }
    auto pending=m_settings_pending.find(token);
    if(pending==m_settings_pending.end()||pending->second.owner!=owner||GetTickCount64()-pending->second.prepared_at>60000)
      throw std::runtime_error("unknown or expired settings token");
    if(command==WEASEL_IPC_SETTINGS_ABORT){m_settings_pending.erase(pending);return 1;}
    if(command!=WEASEL_IPC_SETTINGS_COMMIT)throw std::runtime_error("unknown settings operation");
    const auto& next=pending->second;
    SettingsConfig manifest(SettingsBytes(_UserDataPath()/L".bihua-settings.json"));
    if(manifest.String("revision")!=std::to_string(next.revision)||manifest.String("source_hash")!=next.source_hash||manifest.String("compiled_hash")!=next.compiled_hash)
      throw std::runtime_error("committed settings manifest does not match prepared settings");
    if(SettingsHash(SettingsBytes(_UserDataPath()/L"bihua_mvp.custom.yaml")+'\0'+SettingsBytes(_UserDataPath()/L"weasel.custom.yaml"))!=next.source_hash)
      throw std::runtime_error("settings changed during save");
    if(SettingsHash(SettingsBytes(_UserDataPath()/L"build/bihua_mvp.schema.yaml")+'\0'+SettingsBytes(_UserDataPath()/L"build/weasel.yaml"))!=next.compiled_hash)
      throw std::runtime_error("compiled settings changed during save");
    std::lock_guard<std::recursive_mutex> lock(m_mouse_mutex);
    static_cast<BihuaPhysicalBindings&>(m_keyboard_bindings)=next.keys;m_base_style=next.style;
    m_keypad_center_start=next.keypad_center_start;m_mouse_enabled=next.mouse;m_mouse_info=next.info;m_mouse_arrows=next.arrows;m_mouse_copy=next.copy;m_mouse_selection=next.selection;
    m_settings_revision=next.revision;m_settings_source_hash=next.source_hash;m_settings_projection=next.projection;
    m_physical_keys.clear();m_keypad_previous=!m_keyboard_bindings.UsesVirtual(VK_DIVIDE);m_keypad_next=!m_keyboard_bindings.UsesVirtual(VK_MULTIPLY);
    for(auto& pair:m_session_status_map){pair.second.style=m_base_style;pair.second.__synced=false;_ApplyRuntimeSettings(pair.first);}
    if(m_mouse_panel)m_mouse_panel->ConfigurePersonalKeys(m_keyboard_bindings);
    m_settings_last_token=token;m_settings_last_owner=owner;
    m_settings_pending.erase(pending);_UpdateMouse(m_mouse_state.session);return report();
  }catch(const std::exception& error){auto text=u8tow(error.what());if(eat)eat(text);LOG(ERROR)<<"Bihua settings apply rejected: "<<error.what();return 0;}
}
