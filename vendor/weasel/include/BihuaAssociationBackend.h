// Included once in the backend owner translation unit. All Rime calls stay here.
static std::string BihuaStoreProperty(RimeSessionId session,const char* name,size_t limit=128) {
  std::vector<char> bytes(limit+1,0);
  if(!rime_api->get_property(session,name,bytes.data(),bytes.size()))return {};
  return std::string(bytes.data());
}

void RimeWithWeaselHandler::_InitializeAssociation(RimeSessionId session) {
  if(!m_association_writer_started) {
    m_association_writer_started=true;
    try {
      if(BihuaStoreProperty(session,"bihua_store_lock")!="1")
        throw std::runtime_error("learning_lock_not_owned");
      auto text=BihuaStoreProperty(session,"bihua_store_revision");
      size_t consumed=0;auto revision=std::stoull(text,&consumed);
      if(consumed!=text.size())throw std::runtime_error("invalid_learning_revision");
      if(!m_association_writer.Start(_UserDataPath()/L"bihua_personal_association_v1.jsonl",revision,
          BihuaStoreProperty(session,"bihua_store_checksum")))
        m_association_error=m_association_writer.Inspect().error;
    } catch(const std::exception& ex) {m_association_error=ex.what();}
  }
  // A native handshake failure disables learning writes. It must never silently
  // fall back to full synchronous encoding/IO on an interactive key request.
  rime_api->set_property(session,"bihua_store_async","1");
  _PublishAssociation(session);
}

void RimeWithWeaselHandler::_PublishAssociation(RimeSessionId session) {
  if(!session||!m_association_writer_started)return;
  auto status=m_association_writer.Inspect();
  auto error=m_association_error.empty()?status.error:m_association_error;
  rime_api->set_property(session,"bihua_store_error",error.c_str());
  rime_api->set_property(session,"bihua_store_staged",std::to_string(status.staged).c_str());
  rime_api->set_property(session,"bihua_store_durable",std::to_string(status.durable).c_str());
}

void RimeWithWeaselHandler::_DrainAssociation(RimeSessionId session) {
  if(!session||!m_association_writer_started)return;
  auto delta=BihuaStoreProperty(session,"bihua_store_delta",256*1024);
  if(!delta.empty()) {
    m_association_writer.Submit(std::move(delta));
    rime_api->set_property(session,"bihua_store_delta","");
  }
  _PublishAssociation(session);
}
