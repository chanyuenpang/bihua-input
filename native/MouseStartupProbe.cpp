// Verifies the visibility of the real panel window after a startup: with the
// option off, with a hidden startup, and with the frontend events that reveal
// a hidden panel. Shows panel windows, so it belongs on a desktop of its own.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <cassert>
#include <iostream>
#include "BihuaMousePanel.h"
static void pump(){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
int main(){
  BihuaMousePanel panel;panel.Create();
  // Each value of the policy is one backend process.
  BihuaMouseVisibility visibility;
  weasel::Context context;weasel::UIStyle style;
  const bool enabled=true;
  auto active=[&](bool value){panel.SetProfileActive(value);pump();};
  auto visible=[&]{pump();return IsWindowVisible(panel.window)!=0;};
  auto backspace=[&]{RECT r=panel.ButtonRect(17);return !IsRectEmpty(&r);};

  // Without the option the panel follows the input method as before: it is
  // hidden on another input method and shown when switching back.
  panel.Update(enabled,true,style,context,1);
  visibility.Load(panel,false);active(true);
  assert(visible());
  active(false);assert(!visible());
  visibility.Activated(panel);active(true);assert(visible());
  // Enabling the option while the backend runs does not hide a visible panel.
  visibility.Load(panel,true);active(true);assert(visible());

  // Every startup with the option is hidden, although the input method is
  // active and strokes arrive from the keyboard. Reading the option again
  // keeps that state.
  context.preedit.str=L"一";panel.Update(enabled,true,style,context,2);
  for(int startup=0;startup<2;++startup){
    visibility=BihuaMouseVisibility{};visibility.Load(panel,true);active(true);
    assert(!visible()&&backspace());
    visibility.Load(panel,true);assert(!visible());
    // Another input method keeps it hidden.
    active(false);assert(!visible());
    // Activating this input method reveals the current projection without
    // another update.
    visibility.Activated(panel);active(true);
    assert(visible()&&backspace());
  }
  // A backend that starts again after the panel was revealed hides it once more.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);active(true);
  assert(!visible());
  // Turning the option off shows the panel.
  visibility.Load(panel,false);assert(visible());
  // A disabled panel or input method stays hidden after a reveal.
  context={};panel.Update(false,false,style,context,2);
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);visibility.Activated(panel);
  active(true);assert(!visible());
  panel.Update(enabled,true,style,context,3);active(true);assert(visible());
  active(false);assert(!visible());
  // Switching away cancels a press that started on the visible panel.
  auto button=panel.ButtonRect(0);
  LPARAM point=MAKELPARAM((button.left+button.right)/2,(button.top+button.bottom)/2);
  int clicks=0;panel.clicked=[&](int,int,uint32_t,uint64_t,uint64_t){++clicks;};
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);active(true);
  visibility.Activated(panel);active(true);
  SendMessageW(panel.window,WM_LBUTTONDOWN,MK_LBUTTON,point);
  active(false);
  SendMessageW(panel.window,WM_LBUTTONUP,0,point);
  assert(!visible()&&clicks==0);

  // What the backend does with the events of a frontend. A new client
  // registers as active. At logon the system loads this input method into
  // whatever program is in the foreground exactly as a switch does, so that
  // is no activation: no key and no window is watched.
  auto register_client=[&]{active(true);};
  // A profile that is activated again is the user switching back.
  auto profile=[&](bool was_active){if(!was_active)visibility.Activated(panel);active(true);};
  // A focused text field, reported by the frontend only from the foreground
  // and while its profile is active: a window that remembers this input
  // method is in use.
  auto focus_in=[&](bool foreground,bool profile_active){if(foreground&&profile_active)visibility.Activated(panel);};
  context.preedit.str=L"一";panel.Update(enabled,true,style,context,4);
  // Logon: one client after another registers in the foreground and the user
  // has not used this input method. The panel stays hidden, with and without a
  // focused text field in a program that is not in the foreground.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  register_client();register_client();focus_in(false,true);
  assert(!visible()&&backspace());
  // The user switches to this input method in a window that has a focused
  // text field, which loads it into that program.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  register_client();assert(!visible());
  focus_in(true,true);assert(visible()&&backspace());
  // A window that remembers this input method gets the focused text field.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  register_client();register_client();focus_in(true,true);assert(visible());
  // The text field is not in the foreground, or its profile is not active.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  register_client();focus_in(false,true);focus_in(true,false);assert(!visible());
  // The user switches back in a program that has this input method loaded.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  register_client();active(false);profile(false);assert(visible());
  // A profile that was already active is not activated again.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  register_client();profile(true);assert(!visible());
  // Revealed once, the panel follows the input method: it is hidden on another
  // input method and needs no event to come back.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  register_client();focus_in(true,true);assert(visible());
  active(false);assert(!visible());active(true);assert(visible());
  // Without the option a new client shows the panel as before.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,false);
  register_client();assert(visible());
  std::cout<<"{\"result\":\"PASS\",\"option_off_unchanged\":true,\"option_enabled_later_keeps_visible\":true,\"every_startup_hidden\":true,\"keyboard_strokes_stay_hidden\":true,\"other_input_method_keeps_hidden\":true,\"activation_reveals\":true,\"restart_hides_again\":true,\"option_off_reveals\":true,\"disabled_panel_stays_hidden\":true,\"logon_registrations_stay_hidden\":true,\"switch_with_focused_text_field_reveals\":true,\"remembering_window_with_text_focus_reveals\":true,\"background_or_inactive_focus_does_not_reveal\":true,\"profile_activated_again_reveals\":true,\"already_active_profile_does_not_reveal\":true,\"revealed_panel_follows_input_method\":true}";
}
