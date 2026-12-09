#include "stdafx.h"
#include "Deserializer.h"
#include "Configurator.h"

using namespace weasel;

Deserializer::Ptr Configurator::Create(ResponseParser* pTarget) {
  return Deserializer::Ptr(new Configurator(pTarget));
}

Configurator::Configurator(ResponseParser* pTarget) : Deserializer(pTarget) {}

Configurator::~Configurator() {}

void Configurator::Store(Deserializer::KeyType const& key,
                         std::wstring const& value) {
  if (!m_pTarget->p_config || key.size() < 2)
    return;
  bool bool_value = (!value.empty() && value != L"0");
  if (key[1] == L"server_candidate_ui") m_pTarget->p_config->server_candidate_ui = bool_value;
  if (key[1] == L"mouse_selection_enabled") m_pTarget->p_config->mouse_selection_enabled = bool_value;
  if (key[1] == L"mouse_panel_enabled") m_pTarget->p_config->mouse_panel_enabled = bool_value;
  if (key[1] == L"inline_preedit") {
    m_pTarget->p_config->inline_preedit = bool_value;
  }
}
