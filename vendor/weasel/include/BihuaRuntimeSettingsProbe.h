// Executes the real handler in a marked private profile, without IPC, hooks or UI.
int RimeWithWeaselHandler::VerifySettingsRuntime(const std::filesystem::path& shared,const std::filesystem::path& user,const std::filesystem::path& stage,const std::filesystem::path& report){
  try{
    if(SettingsBytes(user/L".bihua-runtime-probe")!="Bihua isolated runtime settings probe\n")return 2;
    if(stage.parent_path()!=user/L".bihua-settings-stage")return 3;
    weasel::UI ui;RimeWithWeaselHandler handler(&ui,user,shared);handler.Initialize();
    std::wstring response;
    auto eat=[&](std::wstring& line){response+=line;return true;};
    wchar_t client[]=L"action=session\nsession.client_app=bihua-settings-probe\nsession.client_type=tsf\n.\n";
    auto session=handler.AddSession(client,eat);
    if(!session)throw std::runtime_error("private session creation failed");
    const auto rime_session=handler.to_session_id(session);
    handler.FindSession(session);
    handler.ProcessKeyEvent(weasel::KeyEvent(handler.m_settings_revision?'q':'h',0),session,eat);
    auto before_input=std::string(rime_api->get_input(rime_session));
    if(before_input!="h")throw std::runtime_error("baseline key did not produce h");
    char init_before[64]{};rime_api->get_property(rime_session,"bihua_association_init_count",init_before,sizeof(init_before));
    const auto personal=user/L"bihua_personal_association_v1.jsonl";
    const auto personal_before=std::filesystem::exists(personal)?SettingsBytes(personal):"";
    BihuaSettingsRequest request;request.revision=handler.m_settings_revision+1;
    wcscpy_s(request.stage,stage.c_str());
    auto source=SettingsHash(SettingsBytes(stage/L"bihua_mvp.custom.yaml")+'\0'+SettingsBytes(stage/L"weasel.custom.yaml"));
    auto compiled=SettingsHash(SettingsBytes(stage/L"build/bihua_mvp.schema.yaml")+'\0'+SettingsBytes(stage/L"build/weasel.yaml"));
    strcpy_s(request.source_hash,source.c_str());strcpy_s(request.compiled_hash,compiled.c_str());
    auto token=handler.SettingsCommand(WEASEL_IPC_SETTINGS_PREPARE,sizeof(request),GetCurrentProcessId(),&request,eat);
    if(!token)throw std::runtime_error("prepare failed");
    if(handler.SettingsCommand(WEASEL_IPC_SETTINGS_COMMIT,token,GetCurrentProcessId()+1,nullptr,eat))throw std::runtime_error("foreign token owner accepted");
    for(const auto& name:{L"bihua_mvp.custom.yaml",L"weasel.custom.yaml",L"build/bihua_mvp.schema.yaml",L"build/weasel.yaml"})
      std::filesystem::copy_file(stage/name,user/name,std::filesystem::copy_options::overwrite_existing);
    {std::ofstream manifest(user/L".bihua-settings.json",std::ios::binary);manifest<<"{\"revision\":"<<request.revision<<",\"source_hash\":\""<<source<<"\",\"compiled_hash\":\""<<compiled<<"\"}\n";}
    const auto start=GetTickCount64();response.clear();
    if(!handler.SettingsCommand(WEASEL_IPC_SETTINGS_COMMIT,token,GetCurrentProcessId(),nullptr,eat))throw std::runtime_error("commit failed");
    const auto elapsed=GetTickCount64()-start;
    if(!handler.SettingsCommand(WEASEL_IPC_SETTINGS_COMMIT,token,GetCurrentProcessId(),nullptr,eat))throw std::runtime_error("commit retry was not idempotent");
    if(handler.FindSession(session)!=session||handler.to_session_id(session)!=rime_session||handler.m_disabled)
      throw std::runtime_error("save replaced or disabled the live session");
    if(std::string(rime_api->get_input(rime_session))!=before_input)throw std::runtime_error("save changed composition");
    handler.ProcessKeyEvent(weasel::KeyEvent('q',0),session,eat);
    if(std::string(rime_api->get_input(rime_session))!="hh")throw std::runtime_error("new binding did not apply to existing session");
    handler.ProcessKeyEvent(weasel::KeyEvent('h',0),session,eat);
    if(std::string(rime_api->get_input(rime_session))!="hh")throw std::runtime_error("old key still used old binding");
    char init_after[64]{};rime_api->get_property(rime_session,"bihua_association_init_count",init_after,sizeof(init_after));
    if(std::string(init_before)!=init_after)throw std::runtime_error("key save reinitialized personal association");
    if((std::filesystem::exists(personal)?SettingsBytes(personal):"")!=personal_before)throw std::runtime_error("settings save changed personal snapshot");
    SettingsConfig expected_style(SettingsBytes(stage/L"build/weasel.yaml"));
    if(handler.m_base_style.font_point!=expected_style.Int("style/font_point")||handler.m_mouse_enabled!=expected_style.Boolean("bihua_mouse/enabled"))
      throw std::runtime_error("appearance or mouse setting did not apply");
    const auto mode_started=GetTickCount64();
    for(unsigned index=0;index<1000;++index){
      const DWORD desired=index%2;
      for(unsigned repeat=0;repeat<2;++repeat){
        response.clear();
        if(!handler.MouseCommand(WEASEL_IPC_SET_ASCII_MODE,desired,session,eat)||
            !!rime_api->get_option(rime_session,"ascii_mode")!=!!desired)
          throw std::runtime_error("desired ASCII mode was not idempotent");
      }
    }
    const auto mode_elapsed=GetTickCount64()-mode_started;
    if(handler.to_session_id(session)!=rime_session)throw std::runtime_error("mode switch replaced session");
    if((std::filesystem::exists(personal)?SettingsBytes(personal):"")!=personal_before)throw std::runtime_error("mode switch wrote personal history");
    response.clear();
    if(!handler.SettingsCommand(WEASEL_IPC_SETTINGS_QUERY,0,GetCurrentProcessId(),nullptr,eat))throw std::runtime_error("binding query failed");
    std::ofstream output(report);output<<"{\"mode_transitions\":1000,\"idempotent_mode_retries\":1000,\"mode_elapsed_ms\":"<<mode_elapsed<<",\"result\":\"PASS\",\"same_rime_session\":true,\"composition_preserved\":true,\"new_key_applied\":true,\"old_key_removed\":true,\"association_not_reinitialized\":true,\"foreign_token_rejected\":true,\"commit_ms\":"<<elapsed<<",\"production_state_changed\":false,\"runtime_binding\":"<<wtou8(response)<<"}";
    handler.Finalize();return elapsed<100?0:4;
  }catch(const std::exception& error){std::ofstream output(report);output<<"{\"result\":\"FAIL\",\"error\":"<<SettingsQuote(error.what())<<'}';return 1;}
}
