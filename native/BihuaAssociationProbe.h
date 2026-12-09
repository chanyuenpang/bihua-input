// Real backend/Rime acceptance in an explicitly marked private user directory.
int RimeWithWeaselHandler::VerifyAssociationRuntime(const std::filesystem::path& shared,
    const std::filesystem::path& user,const std::filesystem::path& report) {
  try {
    if(SettingsBytes(user/L".bihua-association-probe")!="Bihua isolated association persistence probe\n")return 2;
    weasel::UI ui;RimeWithWeaselHandler handler(&ui,user,shared);handler.Initialize();
    std::wstring response;
    auto eat=[&](std::wstring& line){response+=line;return true;};
    wchar_t client[]=L"action=session\nsession.client_app=bihua-association-probe\nsession.client_type=tsf\nsession.frontend_build=0.5.16\nsession.server_candidate_ui=1\nsession.bounded_ipc=1\nsession.tray_only_mode=1\n.\n";
    auto session=handler.AddSession(client,eat);
    if(!session)throw std::runtime_error("private session creation failed");
    auto rime=handler.to_session_id(session);
    rime_api->set_option(rime,"ascii_mode",false);
    auto first=handler.m_association_writer.Inspect();
    if(!first.ready||!first.error.empty()||!handler.m_association_error.empty())
      throw std::runtime_error("native persistence handshake failed: "+first.error+handler.m_association_error);
    ULONGLONG maximum=0;unsigned commits=0;
    for(unsigned index=0;index<100;++index) {
      handler.ClearComposition(session);response.clear();
      handler.ProcessKeyEvent(weasel::KeyEvent('h',0),session,eat);
      response.clear();const auto started=GetTickCount64();
      handler.ProcessKeyEvent(weasel::KeyEvent(0xffb0,0),session,eat);
      auto elapsed=GetTickCount64()-started;if(elapsed>maximum)maximum=elapsed;
      if(response.find(L"commit=一\n")==std::wstring::npos)
        throw std::runtime_error("candidate commit missing from response");
      ++commits;
      auto status=handler.m_association_writer.Inspect();
      if(!status.error.empty()||status.staged<=first.staged)
        throw std::runtime_error("learning delta not accepted: "+status.error);
      char error[256]{};rime_api->get_property(rime,"bihua_personal_storage_status",error,sizeof(error));
      if(std::string(error)!="pending")throw std::runtime_error(std::string("unexpected learning state: ")+error);
    }
    unsigned cross_cases=0;bool finalized=false;
    if(std::filesystem::is_regular_file(user/L".bihua-association-cross-probe")) {
      auto peer=handler.AddSession(client,eat);
      if(!peer||peer==session)throw std::runtime_error("second private session creation failed");
      rime_api->set_option(handler.to_session_id(peer),"ascii_mode",false);
      auto peer_commit=[&](){
        handler.ClearComposition(peer);response.clear();
        handler.ProcessKeyEvent(weasel::KeyEvent('h',0),peer,eat);
        response.clear();handler.ProcessKeyEvent(weasel::KeyEvent(0xffb0,0),peer,eat);
        if(response.find(L"commit=一\n")==std::wstring::npos||
            !handler.m_association_writer.Inspect().error.empty())
          throw std::runtime_error("cross-session mutation lost text or revision order");
      };
      handler.ClearComposition(session);
      handler.ProcessKeyEvent(weasel::KeyEvent('h',0),session,eat);
      handler.SelectCandidateOnCurrentPage(0,session);peer_commit();
      response.clear();handler._Respond(session,eat);
      if(response.find(L"commit=一\n")==std::wstring::npos)throw std::runtime_error("selection commit overwritten");
      ++cross_cases;
      handler.ProcessKeyEvent(weasel::KeyEvent('h',0),session,eat);
      handler.CommitComposition(session);peer_commit();
      response.clear();handler._Respond(session,eat);
      if(response.find(L"commit=一\n")==std::wstring::npos)throw std::runtime_error("explicit composition commit overwritten");
      ++cross_cases;
      handler.ProcessKeyEvent(weasel::KeyEvent('h',0),session,eat);
      handler.ClearComposition(session);peer_commit();++cross_cases;
      handler.FocusOut(0,session);peer_commit();++cross_cases;
      handler.m_global_ascii_mode=true;
      handler.ProcessKeyEvent(weasel::KeyEvent('h',0),session,eat);
      handler.ProcessKeyEvent(weasel::KeyEvent(0xffb0,0),session,eat);
      handler.SetOption(peer,"ascii_mode",true);handler._Respond(peer,eat);
      handler.SetOption(peer,"ascii_mode",false);handler._Respond(peer,eat);
      handler.ClearComposition(session);
      handler.ProcessKeyEvent(weasel::KeyEvent('h',0),session,eat);
      response.clear();handler.ProcessKeyEvent(weasel::KeyEvent(0xffb0,0),session,eat);
      if(response.find(L"commit=一\n")==std::wstring::npos||!handler.m_association_writer.Inspect().error.empty())
        throw std::runtime_error("global ASCII propagation broke learning or text commit");
      handler.m_global_ascii_mode=false;++cross_cases;
      handler.ProcessKeyEvent(weasel::KeyEvent('h',0),session,eat);
      rime_api->commit_composition(handler.to_session_id(session));
      handler.RemoveSession(session);peer_commit();++cross_cases;
      handler.ProcessKeyEvent(weasel::KeyEvent('h',0),peer,eat);
      rime_api->commit_composition(handler.to_session_id(peer));
      handler.StartMaintenance();finalized=true;++cross_cases;
    }
    if(!finalized)handler.Finalize();auto final=handler.m_association_writer.Inspect();
    if(!final.error.empty()||final.staged!=final.durable)throw std::runtime_error("shutdown did not drain learning");
    boost::json::object proof{{"result",maximum<100?"PASS":"FAIL"},{"commits",commits},
      {"maximum_commit_ms",maximum},{"staged_revision",final.staged},{"durable_revision",final.durable},
      {"cross_session_mutation_cases",cross_cases},
      {"production_state_changed",false}};
    std::ofstream output(report);output<<boost::json::serialize(proof);
    return maximum<100?0:4;
  } catch(const std::exception& ex) {
    std::ofstream output(report);output<<boost::json::serialize(boost::json::object{{"result","FAIL"},{"error",ex.what()}});return 1;
  }
}
