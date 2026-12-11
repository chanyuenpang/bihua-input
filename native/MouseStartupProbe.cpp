// Verifies the visibility of the real panel window with the option that hides
// the mouse panel while this input method is out of use: the option off, the
// option on from a start of the backend together with the frontend events that
// reveal the panel, the option switched while the backend runs, and the rule
// that keeps the panel only while the program in the foreground has this input
// method. Shows panel windows, so it belongs on a desktop of its own.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <cassert>
#include <iostream>
#include <map>
#include "BihuaMousePanel.h"
static void pump(){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
int main(){
  BihuaMousePanel panel;panel.Create();
  // Each value of the policy object is one backend process.
  BihuaMouseVisibility visibility;
  weasel::Context context;weasel::UIStyle style;
  const bool enabled=true;
  auto active=[&](bool value){panel.SetProfileActive(value);pump();};
  auto visible=[&]{pump();return IsWindowVisible(panel.window)!=0;};
  auto backspace=[&]{RECT r=panel.ButtonRect(17);return !IsRectEmpty(&r);};

  // What the backend does with the events of a frontend. A new client
  // registers as active. At logon the system loads this input method into
  // whatever program is in the foreground exactly as a switch does, so that
  // is no activation: no key and no window is watched.
  auto register_client=[&]{active(true);};
  // A profile that is activated again is the user switching back.
  auto profile=[&](bool was_active){if(!was_active)visibility.Activated(panel);active(true);};
  // A focused text field, reported by the frontend only from the foreground
  // and while its profile is active.
  auto focus_in=[&](bool foreground,bool profile_active){if(foreground&&profile_active)visibility.Activated(panel);};
  // The user switches to this input method in a window with a focused text
  // field, which loads it into that program.
  auto switch_in=[&]{register_client();focus_in(true,true);};

  // The option off: the panel is shown as it always was. A new client shows
  // it, another input method hides it and switching back shows it again.
  panel.Update(enabled,true,style,context,1);
  visibility=BihuaMouseVisibility{};visibility.Load(panel,false);
  register_client();assert(visible());
  active(false);assert(!visible());
  profile(false);assert(visible());
  active(false);assert(!visible());
  register_client();assert(visible());

  // The option on: every start of the backend begins with the panel hidden,
  // although the input method is active and strokes arrive from the keyboard.
  // Reading the option again keeps that state, and so does another input method.
  context.preedit.str=L"一";panel.Update(enabled,true,style,context,2);
  for(int startup=0;startup<2;++startup){
    visibility=BihuaMouseVisibility{};visibility.Load(panel,true);active(true);
    assert(!visible()&&backspace());
    visibility.Load(panel,true);assert(!visible());
    active(false);assert(!visible());
    // Activating this input method reveals the current projection without
    // another update.
    visibility.Activated(panel);active(true);
    assert(visible()&&backspace());
  }
  // Logon: one client after another registers in the foreground and the user
  // has not used this input method. The panel stays hidden, also when a text
  // field of a program that is not in the foreground has the focus reported.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  register_client();register_client();focus_in(false,true);
  assert(!visible()&&backspace());
  // The user switches to this input method in a window that has a focused
  // text field.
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
  // Revealed once, the panel follows the input method: switching away hides
  // it, and it comes back with no further event.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  switch_in();assert(visible());
  active(false);assert(!visible());active(true);assert(visible());

  // The option is switched while the backend runs. Turning it off shows a
  // panel that started hidden at once, without an activation.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);active(true);assert(!visible());
  visibility.Load(panel,false);assert(visible());
  active(false);assert(!visible());register_client();assert(visible());
  // Turning it on keeps the panel after an activation in this backend process,
  // and from then on switching away hides it.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,false);switch_in();assert(visible());
  visibility.Load(panel,true);active(true);assert(visible());
  active(false);assert(!visible());switch_in();assert(visible());
  // Turning it on before this input method was activated in this backend
  // process hides the panel at once; the next activation reveals it.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,false);
  register_client();assert(visible());
  visibility.Load(panel,true);assert(!visible());
  register_client();assert(!visible());
  focus_in(true,true);assert(visible()&&backspace());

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
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  switch_in();active(true);
  SendMessageW(panel.window,WM_LBUTTONDOWN,MK_LBUTTON,point);
  active(false);
  SendMessageW(panel.window,WM_LBUTTONUP,0,point);
  assert(!visible()&&clicks==0);

  // The foreground rule itself, on the maps of the backend: a document of
  // program 10 has this input method active and its window exists.
  struct Profile{DWORD pid,thread;bool active;int mode;};
  std::map<DWORD,Profile> profiles;std::map<DWORD,HWND> targets;DWORD last=0;
  profiles[7]={10,11,true,-1};targets[7]=panel.window;
  auto session=[&](DWORD pid,DWORD thread,bool option_on){
    return BihuaMouseForegroundSession(profiles,targets,last,pid,thread,!option_on);
  };
  // The option off: the bar of the document stays while the desktop or a
  // program without this input method is in the foreground, as it always was,
  // but not once the document's input method is off or its window is gone.
  assert(session(10,11,false)==7&&session(20,21,false)==7);
  profiles[7].active=false;assert(session(10,11,true)==0&&session(20,21,false)==0);
  profiles[7].active=true;targets.erase(7);assert(session(20,21,false)==0);
  targets[7]=panel.window;
  // The option on: the panel stands only while the program in the foreground
  // has this input method. Leaving for another program or the desktop gives no
  // session, coming back gives it again with no further event, and another
  // thread of the same program keeps it.
  assert(session(10,11,true)==7&&session(20,21,true)==0&&session(10,12,true)==7);

  // The same through the real panel, revealed once.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  switch_in();active(session(10,11,true)==7);assert(visible());
  active(session(20,21,true)==7);assert(!visible());
  active(session(10,11,true)==7);assert(visible());
  // The lock screen is no user desktop: nothing is shown there, and coming back
  // is no activation. A panel that was not revealed stays hidden; a revealed
  // one comes back.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);register_client();
  active(false);active(session(10,11,true)==7);assert(!visible());
  visibility.Activated(panel);active(false);active(session(10,11,true)==7);assert(visible());
  std::cout<<"{\"result\":\"PASS\",\"option_off_shows_panel_as_before\":true,\"every_backend_start_hidden\":true,\"keyboard_strokes_stay_hidden\":true,\"other_input_method_keeps_hidden\":true,\"logon_registrations_stay_hidden\":true,\"switch_in_with_focused_text_field_reveals\":true,\"remembering_window_with_text_focus_reveals\":true,\"background_or_inactive_focus_does_not_reveal\":true,\"profile_activated_again_reveals\":true,\"already_active_profile_does_not_reveal\":true,\"revealed_panel_follows_input_method\":true,\"option_off_shows_hidden_panel_at_once\":true,\"option_on_keeps_panel_after_activation\":true,\"option_on_without_activation_hides_at_once\":true,\"disabled_panel_stays_hidden\":true,\"switch_away_cancels_press\":true,\"option_off_keeps_last_active_profile\":true,\"foreground_without_this_input_method_hides\":true,\"back_to_the_window_restores\":true,\"other_thread_of_the_program_keeps\":true,\"lock_screen_is_no_activation\":true}";
}
