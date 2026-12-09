// Bihua physical event v1
#include "stdafx.h"
#include "WeaselIPC.h"
#include "WeaselTSF.h"
#include <KeyEvent.h>
#include "CandidateList.h"

static weasel::KeyEvent prevKeyEvent;
static BOOL prevfEaten = FALSE;
static int keyCountToSimulate = 0;

bool WeaselTSF::_ProcessKeyEvent(WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
  // when _IsKeyboardDisabled don't eat the key,
  // when keyboard closable and keyboard closed, don't eat the key
  if ((_isToOpenClose && !_IsKeyboardOpen()) || _IsKeyboardDisabled()) {
    *pfEaten = FALSE;
    return false;
  }

  // if server connection is Not OK, don't eat it.
  if (!_EnsureServerConnected()) {
    *pfEaten = FALSE;
    return false;
  }
  _RefreshMouseFocus();
  bool requestIssued=false;
  weasel::KeyEvent ke;
  GetKeyboardState(_lpbKeyState);
  KeyInfo physical_info(lParam);
  UINT normalized=BihuaPhysicalKey::Normalize(static_cast<UINT>(wParam),physical_info.scanCode,physical_info.isExtended);
  bool converted=ConvertKeyEvent(normalized,lParam,_lpbKeyState,ke);
  if((GetKeyState(VK_LWIN)&0x8000)||(GetKeyState(VK_RWIN)&0x8000))ke.mask|=ibus::SUPER_MASK;
  if (!converted) {
    // Unknown VKs retain their physical identity even without a Rime name.
    requestIssued=true;
    *pfEaten = m_client.ProcessPhysicalKeyEvent(static_cast<UINT>(wParam),lParam,ke);
  } else {
    // cheet key code when vertical auto reverse happened, swap up and down
    if (_cand->GetIsReposition()) {
      if (ke.keycode == ibus::Up)
        ke.keycode = ibus::Down;
      else if (ke.keycode == ibus::Down)
        ke.keycode = ibus::Up;
    }
    if (!keyCountToSimulate){
      requestIssued=true;
      *pfEaten = (BOOL)m_client.ProcessPhysicalKeyEvent(static_cast<UINT>(wParam),lParam,ke);
    }

    if (ke.keycode == ibus::Caps_Lock) {
      if (prevKeyEvent.keycode == ibus::Caps_Lock && prevfEaten == TRUE &&
          (ke.mask & ibus::RELEASE_MASK) && (!keyCountToSimulate)) {
        if ((GetKeyState(VK_CAPITAL) & 0x01)) {
          if (_committed || (!*pfEaten && _status.composing)) {
            keyCountToSimulate = 2;
            INPUT inputs[2];
            inputs[0].type = INPUT_KEYBOARD;
            inputs[0].ki = {VK_CAPITAL, 0, 0, 0, 0};
            inputs[1].type = INPUT_KEYBOARD;
            inputs[1].ki = {VK_CAPITAL, 0, KEYEVENTF_KEYUP, 0, 0};
            ::SendInput(sizeof(inputs) / sizeof(INPUT), inputs, sizeof(INPUT));
          }
        }
        *pfEaten = TRUE;
      }
      if (keyCountToSimulate)
        keyCountToSimulate--;
    }

    prevfEaten = *pfEaten;
    prevKeyEvent = ke;
  }
  return requestIssued;
}

STDAPI WeaselTSF::OnSetFocus(BOOL fForeground) {
  if (fForeground)
    _RefreshMouseFocus();
  else {
    m_client.FocusOut();
    _AbortComposition();
  }

  return S_OK;
}

/* Some apps sends strange OnTestKeyDown/OnKeyDown combinations:
 *  Some sends OnKeyDown() only. (QQ2012)
 *  Some sends multiple OnTestKeyDown() for a single key event. (MS WORD 2010
 * x64)
 *
 * We assume every key event will eventually cause a OnKeyDown() call.
 * We use _fTestKeyDownPending to omit multiple OnTestKeyDown() calls,
 *  and for OnKeyDown() to check if the key has already been sent to the server.
 */

STDAPI WeaselTSF::OnTestKeyDown(ITfContext* pContext,
                                WPARAM wParam,
                                LPARAM lParam,
                                BOOL* pfEaten) {
  if (_RouteMouseKey(wParam,lParam,pfEaten,0)) return S_OK;
  // Mouse mode leaves Return entirely to the application. In particular, do
  // not process a Rime key or run an edit session for either press or release.
  // Both physical Enter keys have VK_RETURN; modifiers remain application-owned.
  if (_mousePanelEnabled && wParam == VK_RETURN) {
    *pfEaten = FALSE;
    return S_OK;
  }
  _fTestKeyUpPending = FALSE;
  if (_fTestKeyDownPending) {
    *pfEaten = TRUE;
    return S_OK;
  }
  const bool expectedResponse=_ProcessKeyEvent(wParam, lParam, pfEaten);
  _UpdateComposition(pContext,expectedResponse);
  if (*pfEaten)
    _fTestKeyDownPending = TRUE;
  return S_OK;
}

STDAPI WeaselTSF::OnKeyDown(ITfContext* pContext,
                            WPARAM wParam,
                            LPARAM lParam,
                            BOOL* pfEaten) {
  if (_RouteMouseKey(wParam,lParam,pfEaten,1)) return S_OK;
  // Mouse mode leaves Return entirely to the application. In particular, do
  // not process a Rime key or run an edit session for either press or release.
  // Both physical Enter keys have VK_RETURN; modifiers remain application-owned.
  if (_mousePanelEnabled && wParam == VK_RETURN) {
    *pfEaten = FALSE;
    return S_OK;
  }
  _fTestKeyUpPending = FALSE;
  if (_fTestKeyDownPending) {
    _fTestKeyDownPending = FALSE;
    *pfEaten = TRUE;
  } else {
    const bool expectedResponse=_ProcessKeyEvent(wParam, lParam, pfEaten);
    _UpdateComposition(pContext,expectedResponse);
  }
  return S_OK;
}

STDAPI WeaselTSF::OnTestKeyUp(ITfContext* pContext,
                              WPARAM wParam,
                              LPARAM lParam,
                              BOOL* pfEaten) {
  if (_RouteMouseKey(wParam,lParam,pfEaten,2)) return S_OK;
  // Mouse mode leaves Return entirely to the application. In particular, do
  // not process a Rime key or run an edit session for either press or release.
  // Both physical Enter keys have VK_RETURN; modifiers remain application-owned.
  if (_mousePanelEnabled && wParam == VK_RETURN) {
    *pfEaten = FALSE;
    return S_OK;
  }
  _fTestKeyDownPending = FALSE;
  if (_fTestKeyUpPending) {
    *pfEaten = TRUE;
    return S_OK;
  }
  const bool expectedResponse=_ProcessKeyEvent(wParam, lParam, pfEaten);
  _UpdateComposition(pContext,expectedResponse);
  if (*pfEaten)
    _fTestKeyUpPending = TRUE;
  return S_OK;
}

STDAPI WeaselTSF::OnKeyUp(ITfContext* pContext,
                          WPARAM wParam,
                          LPARAM lParam,
                          BOOL* pfEaten) {
  if (_RouteMouseKey(wParam,lParam,pfEaten,3)) return S_OK;
  // Mouse mode leaves Return entirely to the application. In particular, do
  // not process a Rime key or run an edit session for either press or release.
  // Both physical Enter keys have VK_RETURN; modifiers remain application-owned.
  if (_mousePanelEnabled && wParam == VK_RETURN) {
    *pfEaten = FALSE;
    return S_OK;
  }
  _fTestKeyDownPending = FALSE;
  if (_fTestKeyUpPending) {
    _fTestKeyUpPending = FALSE;
    *pfEaten = TRUE;
  } else {
    const bool expectedResponse=_ProcessKeyEvent(wParam, lParam, pfEaten);
    _UpdateComposition(pContext,expectedResponse);
  }
  return S_OK;
}

STDAPI WeaselTSF::OnPreservedKey(ITfContext* pContext,
                                 REFGUID rguid,
                                 BOOL* pfEaten) {
  *pfEaten = FALSE;
  return S_OK;
}

BOOL WeaselTSF::_InitKeyEventSink() {
  com_ptr<ITfKeystrokeMgr> pKeystrokeMgr;
  HRESULT hr;

  if (_pThreadMgr->QueryInterface(&pKeystrokeMgr) != S_OK)
    return FALSE;

  hr = pKeystrokeMgr->AdviseKeyEventSink(_tfClientId, (ITfKeyEventSink*)this,
                                         TRUE);

  return (hr == S_OK);
}

void WeaselTSF::_UninitKeyEventSink() {
  com_ptr<ITfKeystrokeMgr> pKeystrokeMgr;

  if (_pThreadMgr->QueryInterface(&pKeystrokeMgr) != S_OK)
    return;

  pKeystrokeMgr->UnadviseKeyEventSink(_tfClientId);
}

BOOL WeaselTSF::_InitPreservedKey() {
  return TRUE;
#if 0
	com_ptr<ITfKeystrokeMgr> pKeystrokeMgr;
	if (_pThreadMgr->QueryInterface(pKeystrokeMgr.GetAddressOf()) != S_OK)
	{
		return FALSE;
	}
	TF_PRESERVEDKEY preservedKeyImeMode;

	/* Define SHIFT ONLY for now */
	preservedKeyImeMode.uVKey = VK_SHIFT;
	preservedKeyImeMode.uModifiers = TF_MOD_ON_KEYUP;

	auto hr = pKeystrokeMgr->PreserveKey(
		_tfClientId,
		GUID_IME_MODE_PRESERVED_KEY,
		&preservedKeyImeMode, L"", 0);
	
	return SUCCEEDED(hr);
#endif
}

void WeaselTSF::_UninitPreservedKey() {}
