// Verifies the startup visibility of the real panel window with the option
// off, a hidden startup, the switch back to this input method, and the state
// remembered for the next startup. The registry is redirected to a sandbox.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include "BihuaMousePanel.h"
#include <cassert>
#include <iostream>
static void pump(){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
int wmain(int argc,wchar_t**argv){
  _set_error_mode(_OUT_TO_STDERR);
  assert(argc==2);
  HKEY sandbox{};
  auto key=L"Software\\BihuaInputMethodTests\\Startup-"+std::to_wstring(GetCurrentProcessId());
  assert(RegCreateKeyExW(HKEY_CURRENT_USER,key.c_str(),0,nullptr,0,KEY_ALL_ACCESS,nullptr,&sandbox,nullptr)==ERROR_SUCCESS);
  assert(RegOverridePredefKey(HKEY_CURRENT_USER,sandbox)==ERROR_SUCCESS);
  auto remembered=[&]{return BihuaMousePanel::ReadRememberedVisible();};
  BihuaMousePanel::ForgetRememberedVisible();assert(!remembered());
  BihuaMousePanel::RememberVisible(true);assert(remembered());
  BihuaMousePanel::RememberVisible(false);assert(!remembered());
  BihuaMousePanel::RememberVisible(true);
  BihuaMousePanel::ForgetRememberedVisible();assert(!remembered());

  BihuaMousePanel panel;panel.Create();
  // Each value of the policy is one backend process.
  BihuaMouseVisibility visibility;
  weasel::Context context;weasel::UIStyle style;
  const bool enabled=true;
  // The backend reports the profile state after every update.
  auto active=[&](bool value){panel.SetProfileActive(value);visibility.Shown(panel,value,enabled);pump();};
  auto visible=[&]{pump();return IsWindowVisible(panel.window)!=0;};
  auto backspace=[&]{RECT r=panel.ButtonRect(17);return !IsRectEmpty(&r);};

  // Without the option the panel follows the input method as before, and
  // nothing is kept for the next startup.
  BihuaMousePanel::RememberVisible(true);
  panel.Update(enabled,true,style,context,1);
  visibility.Load(panel,false);active(true);
  assert(visible()&&!remembered());
  active(false);assert(!visible());
  visibility.Activated(panel);active(true);
  assert(visible()&&!remembered());

  // Enabling the option while the backend runs does not hide a visible panel.
  visibility.Load(panel,true);active(true);assert(visible());
  // The first startup with the option is hidden, although the input method
  // is active and strokes arrive from the keyboard. Reading the option again
  // keeps that state.
  BihuaMousePanel::ForgetRememberedVisible();
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);active(true);
  assert(!visible());
  context.preedit.str=L"一";panel.Update(enabled,true,style,context,2);
  assert(!visible()&&backspace());
  visibility.Load(panel,true);assert(!visible());
  // Switching to another input method and back reveals the current
  // projection without another update, which is remembered.
  active(false);assert(!visible()&&!remembered());
  visibility.Activated(panel);active(true);
  assert(visible()&&backspace()&&remembered());
  // A backend restarted while the panel is visible comes back visible.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);active(true);
  assert(visible());
  // Leaving it hidden, for example on another input method, is remembered;
  // the next startup stays hidden until the next switch back.
  active(false);assert(!visible()&&!remembered());
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);active(true);
  assert(!visible());
  // A panel that was never shown does not restore a visible startup.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);active(true);
  assert(!visible());
  visibility.Activated(panel);active(true);assert(visible()&&remembered());
  // Turning the option off shows the panel and forgets the remembered state.
  visibility.Load(panel,false);assert(visible()&&!remembered());
  // A disabled panel or input method stays hidden after a reveal.
  context={};panel.Update(false,false,style,context,3);
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);visibility.Activated(panel);
  active(true);assert(!visible());
  panel.Update(enabled,true,style,context,4);active(true);assert(visible());
  // Switching away cancels a press that started on the visible panel.
  auto button=panel.ButtonRect(0);
  LPARAM point=MAKELPARAM((button.left+button.right)/2,(button.top+button.bottom)/2);
  int clicks=0;panel.clicked=[&](int,int,uint32_t,uint64_t,uint64_t){++clicks;};
  SendMessageW(panel.window,WM_LBUTTONDOWN,MK_LBUTTON,point);
  active(false);
  SendMessageW(panel.window,WM_LBUTTONUP,0,point);
  assert(!visible()&&clicks==0);
  BihuaMousePanel::ForgetRememberedVisible();
  RegOverridePredefKey(HKEY_CURRENT_USER,nullptr);RegCloseKey(sandbox);
  assert(RegDeleteTreeW(HKEY_CURRENT_USER,key.c_str())==ERROR_SUCCESS);
  std::cout<<"{\"result\":\"PASS\",\"remembered_state_roundtrip\":true,\"option_off_unchanged\":true,\"option_enabled_later_keeps_visible\":true,\"first_startup_hidden\":true,\"keyboard_strokes_stay_hidden\":true,\"switch_back_reveals\":true,\"visible_and_hidden_remembered\":true,\"restart_restores_remembered\":true,\"option_off_reveals_and_forgets\":true,\"disabled_panel_stays_hidden\":true}";
}
