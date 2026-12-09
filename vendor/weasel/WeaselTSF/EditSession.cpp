#include "stdafx.h"
#include "WeaselTSF.h"
#include "EditSession.h"
#include "CandidateList.h"
#include "ResponseParser.h"

struct BihuaEditResponse {
  ULONG activation = 0;
  ULONGLONG projection = 0;
  std::wstring commit;
  std::shared_ptr<weasel::Context> context = std::make_shared<weasel::Context>();
  weasel::Status status;
  weasel::Config config;
  weasel::UIStyle style;
};

class CBihuaResponseEditSession : public CEditSession {
 public:
  CBihuaResponseEditSession(WeaselTSF* service, com_ptr<ITfContext> context,
                           std::shared_ptr<const BihuaEditResponse> response)
      : CEditSession(service, context), response_(std::move(response)) {}
  STDMETHODIMP DoEditSession(TfEditCookie ec) override {
    auto response = std::move(response_);
    return response ? _pTextService->ApplyEditResponse(ec, _pContext, *response)
                    : S_FALSE;
  }
 private:
  std::shared_ptr<const BihuaEditResponse> response_;
};

void WeaselTSF::_UpdateComposition(com_ptr<ITfContext> context, bool expectedResponse) {
  if (!context || !_pThreadMgr) return;
  auto response = std::make_shared<BihuaEditResponse>();
  response->activation = _editActivation;
  response->status = _status;
  response->style = _cand->style();
  response->config.inline_preedit = response->style.inline_preedit;
  response->config.mouse_panel_enabled = _mousePanelEnabled;
  response->config.server_candidate_ui = _serverCandidateUI;
  response->config.mouse_selection_enabled = _mouseSelectionEnabled;
  weasel::ResponseParser parser(&response->commit, response->context.get(),
                               &response->status, &response->config,
                               &response->style);
  // Capture before geometry, focus, echo, or another key can reuse IPC.
  if (!m_client.HasResponseData()) {if(expectedResponse)InvalidateEditResponse(E_UNEXPECTED);return;}
  if (!m_client.GetResponseData(std::ref(parser))) {InvalidateEditResponse(E_INVALIDARG);return;}
  if (!response->config.server_candidate_ui) {InvalidateEditResponse(E_NOINTERFACE);return;}
  response->projection=++_editProjection;
  _status = response->status;
  _cand->style() = response->style;
  _mousePanelEnabled = response->config.mouse_panel_enabled;
  _serverCandidateUI = response->config.server_candidate_ui;
  _mouseSelectionEnabled = response->config.mouse_selection_enabled;
  _UpdateLanguageBar(_status);
  _pEditSessionContext = context;
  com_ptr<CBihuaResponseEditSession> session;
  session.Attach(new CBihuaResponseEditSession(this, context, response));
  HRESULT result = E_FAIL;
  const HRESULT request = context->RequestEditSession(
      _tfClientId, session, TF_ES_ASYNC | TF_ES_READWRITE, &result);
  if (FAILED(request) || FAILED(result)) {
    InvalidateEditResponse(FAILED(request) ? request : result);
    return;
  }
}

// The service object is never scheduled against mutable shared IPC storage.
STDAPI WeaselTSF::DoEditSession(TfEditCookie) { return S_FALSE; }

void WeaselTSF::InvalidateEditResponse(HRESULT result) {
  wchar_t message[160]{};
  swprintf_s(message,L"Bihua confirmed text write failed (0x%08lX); session discarded, no replay.\n",static_cast<unsigned long>(result));
  OutputDebugStringW(message);
  ++_editActivation;
  m_client.Disconnect();
  _nextServerRetry=GetTickCount64()+1000;
}

HRESULT WeaselTSF::ApplyEditResponse(TfEditCookie ec,
                                   com_ptr<ITfContext> textContext,
                                   const BihuaEditResponse& response) {
  if (!_pThreadMgr || response.activation != _editActivation) return S_FALSE;
  com_ptr<ITfDocumentMgr> document;
  const auto documentResult=textContext->GetDocumentMgr(&document);
  if (FAILED(documentResult)||!document) {InvalidateEditResponse(TF_E_DISCONNECTED);return TF_E_DISCONNECTED;}
  auto write = [&]() -> HRESULT {
    if (response.commit.empty()) return S_OK;
    com_ptr<ITfRange> range;
    auto composition = _pCompositionContext == textContext ? _pComposition : com_ptr<ITfComposition>();
    HRESULT result;
    if (composition) {
      result = composition->GetRange(&range);
      if (FAILED(result)) return result;
      result = range->SetText(ec, 0, response.commit.c_str(),
                              static_cast<LONG>(response.commit.size()));
    } else {
      com_ptr<ITfInsertAtSelection> insert;
      result = textContext->QueryInterface(IID_ITfInsertAtSelection,
                                           reinterpret_cast<void**>(&insert));
      if (FAILED(result)) return result;
      result = insert->InsertTextAtSelection(
          ec, 0, response.commit.c_str(),
          static_cast<LONG>(response.commit.size()), &range);
    }
    if (FAILED(result)) return result;
    result = range->Collapse(ec, TF_ANCHOR_END);
    if (FAILED(result)) return result;
    TF_SELECTION selection{};
    selection.range = range;
    selection.style.ase = TF_AE_NONE;
    result = textContext->SetSelection(ec, 1, &selection);
    if (FAILED(result)) return result;
    if (composition) {
      _endingMouseComposition = true;
      _ClearCompositionDisplayAttributes(ec, textContext);
      result = composition->EndComposition(ec);
      _endingMouseComposition = false;
      if (FAILED(result)) return result;
      if (_pComposition == composition) _FinalizeComposition();
      _cand->EndUI();
    }
    return S_OK;
  };
  HRESULT result = write();
  if (FAILED(result)) {
    InvalidateEditResponse(result);
    return result;
  }
  _committed = !response.commit.empty();
  if (response.commit.empty() && _pComposition && _pCompositionContext == textContext) {
    auto composition=_pComposition;com_ptr<ITfRange> range;
    result=composition->GetRange(&range);
    if(SUCCEEDED(result))result=range->SetText(ec,0,L"",0);
    if(SUCCEEDED(result)){
      _endingMouseComposition=true;
      _ClearCompositionDisplayAttributes(ec,textContext);
      result=composition->EndComposition(ec);
      _endingMouseComposition=false;
      if(SUCCEEDED(result)&&_pComposition==composition)_FinalizeComposition();
      _cand->EndUI();
    }
    if(FAILED(result)){InvalidateEditResponse(result);return result;}
  }
  if(CanProject(textContext,response.activation,response.projection)){
    _UpdateCompositionWindow(textContext);
    _UpdateUI(*response.context, response.status);
  }
  return S_OK;
}

bool WeaselTSF::CanProject(com_ptr<ITfContext> context, ULONG activation, ULONGLONG serial) {
  if(!_pThreadMgr||!_mouseOwnActive||activation!=_editActivation||serial!=_editProjection)return false;
  com_ptr<ITfDocumentMgr> focus;com_ptr<ITfContext> current;
  if(FAILED(_pThreadMgr->GetFocus(&focus))||!focus||FAILED(focus->GetTop(&current))||!current)return false;
  com_ptr<IUnknown> left,right;
  return SUCCEEDED(current->QueryInterface(IID_IUnknown,reinterpret_cast<void**>(&left)))&&SUCCEEDED(context->QueryInterface(IID_IUnknown,reinterpret_cast<void**>(&right)))&&left==right;
}
