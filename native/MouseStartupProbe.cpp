// Verifies the visibility of the real panel window with the option that hides
// the mouse panel while this input method is out of use: the option off, the
// option on from a start of the backend together with the frontend events that
// reveal the panel, the rule that keeps the panel only while a text field of
// the program in the foreground has the focus, the entry to a personal stroke
// order that a copied character opens wherever the panel is hidden, and the
// taking back of that entry when the user moves on to another program. The
// option switched while the backend runs is checked too. The clipboard is a
// private provider, so the clipboard of the user is neither read nor replaced.
// Shows panel windows, so it belongs on a desktop of its own.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <cassert>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
static DWORD sequence=1;static HGLOBAL data{};
static DWORD WINAPI TestSequence(){return sequence;}
static BOOL WINAPI TestOpen(HWND){return TRUE;}
static BOOL WINAPI TestClose(){return TRUE;}
static BOOL WINAPI TestFormat(UINT format){return format==CF_UNICODETEXT;}
static HANDLE WINAPI TestData(UINT){return data;}
#define GetClipboardSequenceNumber TestSequence
#define OpenClipboard TestOpen
#define CloseClipboard TestClose
#define IsClipboardFormatAvailable TestFormat
#define GetClipboardData TestData
#include "BihuaMousePanel.h"
#undef GetClipboardSequenceNumber
#undef OpenClipboard
#undef CloseClipboard
#undef IsClipboardFormatAvailable
#undef GetClipboardData
static void pump(){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
int main(){
  BihuaMousePanel panel;panel.Create();panel.ConfigurePersonal({},{},true,true);
  // Each value of the policy object is one backend process.
  BihuaMouseVisibility visibility;
  weasel::Context context;weasel::UIStyle style;
  const bool enabled=true;
  auto active=[&](bool value){panel.SetProfileActive(value);pump();};
  // The frontend reports the focused text field of a window in the foreground
  // and its loss; the backend turns that into the target state of the panel,
  // which it also clears while this input method is in its English state.
  auto focus=[&](bool value){panel.SetTargetActive(value);pump();};
  auto visible=[&]{pump();return IsWindowVisible(panel.window)!=0;};
  auto backspace=[&]{RECT r=panel.ButtonRect(17);return !IsRectEmpty(&r);};
  // The view of the panel: the ordinary one, the entry to a personal stroke
  // order, or its draft.
  auto view=[&]{pump();return LOWORD(SendMessageW(panel.window,WM_APP+49,0,0));};
  auto copy=[&](const wchar_t* value){
    if(data)GlobalFree(data);data=GlobalAlloc(GMEM_MOVEABLE,(wcslen(value)+1)*sizeof(wchar_t)+64);
    auto memory=GlobalLock(data);memcpy(memory,value,(wcslen(value)+1)*sizeof(wchar_t));GlobalUnlock(data);
    ++sequence;SendMessageW(panel.window,WM_CLIPBOARDUPDATE,0,0);pump();};
  auto click=[&](int id){RECT r=panel.ButtonRect(id);assert(!IsRectEmpty(&r));
    LPARAM point=MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2);
    SendMessageW(panel.window,WM_LBUTTONDOWN,MK_LBUTTON,point);SendMessageW(panel.window,WM_LBUTTONUP,0,point);pump();};
  // The caption of the panel names the draft and the strokes entered so far.
  auto entered=[&](const wchar_t* code){wchar_t caption[512]{};GetWindowTextW(panel.window,caption,512);
    return std::wstring(caption).find(code)!=std::wstring::npos;};
  // What the backend tells the panel on every heartbeat: the program in the
  // foreground, or 0 when it cannot tell.
  auto place=[&](uint64_t program){panel.ObserveForeground(program);pump();};

  // What the backend does with the events of a frontend. A new client
  // registers as active. At logon the system loads this input method into
  // whatever program is in the foreground exactly as a switch does, so that
  // is no activation: no key and no window is watched.
  auto register_client=[&]{active(true);};
  // A profile that is activated again is the user switching back.
  auto profile=[&](bool was_active){if(!was_active)visibility.Activated(panel);active(true);};
  // A focused text field, reported by the frontend only from the foreground
  // and while its profile is active.
  auto focus_in=[&](bool foreground,bool profile_active){if(foreground&&profile_active){visibility.Activated(panel);focus(true);}};
  // The text field lost the focus, or its window is in the background.
  auto focus_out=[&]{focus(false);};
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
  // A program without a focused text field keeps the bar.
  focus_out();assert(visible());focus(true);

  // The option on: every start of the backend begins with the panel hidden,
  // although the input method is active and strokes arrive from the keyboard.
  // Reading the option again keeps that state, and so does another input method.
  context.preedit.str=L"一";panel.Update(enabled,true,style,context,2);
  for(int startup=0;startup<2;++startup){
    visibility=BihuaMouseVisibility{};visibility.Load(panel,true);active(true);
    assert(!visible()&&backspace());
    visibility.Load(panel,true);assert(!visible());
    active(false);assert(!visible());
    // Activating this input method in a window with a focused text field
    // reveals the current projection without another update.
    switch_in();assert(visible()&&backspace());
    // The same window stays in the foreground with this input method active,
    // but its text field lost the focus to a toolbar, a menu or a dialog of
    // that program: no bar is kept. The panel is back with the text field.
    focus_out();assert(!visible());
    focus_in(true,true);assert(visible()&&backspace());
  }
  // Logon: one client after another registers in the foreground and the user
  // has not used this input method. The panel stays hidden, also when a text
  // field of a program that is not in the foreground has the focus reported.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);focus_out();
  register_client();register_client();focus_in(false,true);
  assert(!visible()&&backspace());
  // The user switches to this input method in a window that has a focused text
  // field.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  register_client();assert(!visible());
  focus_in(true,true);assert(visible()&&backspace());
  // A window that remembers this input method gets the focused text field.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  register_client();register_client();focus_in(true,true);assert(visible());
  // The text field is not in the foreground, or its profile is not active.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);focus_out();
  register_client();focus_in(false,true);focus_in(true,false);assert(!visible());
  // The user switches away from this input method and back in a window with a
  // focused text field. Away, the frontend reports the lost text field; back,
  // it connects again, registers the profile and reports the text field. The
  // panel waits for that report, as for any window without a focused one.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  switch_in();active(false);focus_out();assert(!visible());
  profile(false);assert(!visible());
  focus_in(true,true);assert(visible());
  // A profile that was already active is not activated again.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);focus_out();
  register_client();profile(true);assert(!visible());
  // Revealed once, the panel follows the input method: switching away hides
  // it, and it is back with the text field and no further event.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  switch_in();assert(visible());
  active(false);assert(!visible());
  focus_out();profile(false);focus_in(true,true);assert(visible());

  // The option is switched while the backend runs. Turning it off shows a
  // panel that started hidden at once, without an activation.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);focus(true);active(true);assert(!visible());
  visibility.Load(panel,false);assert(visible());
  active(false);assert(!visible());register_client();assert(visible());
  // With the option off the bar stays without a focused text field.
  focus_out();assert(visible());
  // Turning it on keeps the panel after an activation in this backend process,
  // and from then on switching away hides it.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,false);switch_in();assert(visible());
  visibility.Load(panel,true);active(true);assert(visible());
  active(false);assert(!visible());switch_in();assert(visible());
  // Turning it on before this input method was activated in this backend
  // process hides the panel at once; the next activation reveals it.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,false);focus_out();
  register_client();assert(visible());
  visibility.Load(panel,true);assert(!visible());
  register_client();assert(!visible());
  focus_in(true,true);assert(visible()&&backspace());

  // A disabled panel or input method stays hidden after a reveal.
  context={};panel.Update(false,false,style,context,2);
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);visibility.Activated(panel);
  active(true);assert(!visible());
  panel.Update(enabled,true,style,context,3);focus(true);active(true);assert(visible());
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
  // The English state of this input method reaches the panel as a text field
  // without the focus: the panel is hidden, and is back in Chinese.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  switch_in();assert(visible());
  focus_out();assert(!visible());
  focus_in(true,true);assert(visible());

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

  // The same through the real panel, revealed once. The desktop: the frontend
  // reports the lost text field and the backend finds no session. Back in the
  // window: the session is back at once, the panel when the frontend reports
  // the text field.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  switch_in();active(session(10,11,true)==7);assert(visible());
  focus_out();active(session(20,21,true)==7);assert(!visible());
  active(session(10,11,true)==7);assert(!visible());
  focus_in(true,true);assert(visible());
  // The lock screen is no user desktop: nothing is shown there, and coming back
  // is no activation. A panel that was not revealed stays hidden; a revealed
  // one comes back.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);focus_out();register_client();
  active(false);active(session(10,11,true)==7);assert(!visible());
  switch_in();active(false);active(session(10,11,true)==7);assert(visible());

  // The entry to a personal stroke order is the one thing the option shows
  // where the panel is hidden. The desktop: a copied character opens the
  // entry, its keys work, and leaving it hides the panel again.
  focus_out();active(session(20,21,true)==7);assert(!visible());
  copy(L"国");assert(visible()&&view()==BihuaPersonalRecorder::Offer);
  click(56);assert(view()==BihuaPersonalRecorder::Draft);
  click(0);click(1);click(2);click(3);click(4);assert(entered(L"个人笔顺 国 12345"));
  click(57);assert(view()==BihuaPersonalRecorder::Normal&&!visible());
  // A character selected in a text control opens it in the same way.
  panel.ObserveSelection(0x4e2d);pump();assert(visible()&&view()==BihuaPersonalRecorder::Offer);
  click(57);assert(!visible());
  // From a start of the backend, before this input method was activated.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);focus_out();register_client();assert(!visible());
  copy(L"中");assert(visible()&&view()==BihuaPersonalRecorder::Offer);
  click(57);assert(!visible());
  // In a program that has this input method, without a focused text field.
  switch_in();assert(visible());
  focus_out();assert(!visible());
  copy(L"鼠");assert(visible()&&view()==BihuaPersonalRecorder::Offer);
  click(56);assert(view()==BihuaPersonalRecorder::Draft);
  click(3);click(4);assert(entered(L"个人笔顺 鼠 45"));
  click(57);assert(!visible());
  // The entry stays open when the user comes back to the text field, and the
  // panel stays after the entry is left.
  copy(L"龙");assert(visible()&&view()==BihuaPersonalRecorder::Offer);
  focus_in(true,true);assert(visible()&&view()==BihuaPersonalRecorder::Offer);
  click(57);assert(view()==BihuaPersonalRecorder::Normal&&visible());

  // An entry that nobody has entered yet is taken back when the user moves on
  // to another program. The same program again, or a heartbeat that cannot
  // tell, changes nothing. Coming back does not bring the entry back; copying
  // again does.
  focus_out();active(session(20,21,true)==7);assert(!visible());
  place(31);copy(L"风");assert(visible()&&view()==BihuaPersonalRecorder::Offer);
  place(31);place(0);assert(visible()&&view()==BihuaPersonalRecorder::Offer);
  place(32);assert(view()==BihuaPersonalRecorder::Normal&&!visible());
  place(31);assert(!visible());
  copy(L"风");assert(visible()&&view()==BihuaPersonalRecorder::Offer);
  // One that is being filled in stays in the other program, and its keys keep
  // working there. It is left by hand, and the panel is hidden again.
  click(56);assert(view()==BihuaPersonalRecorder::Draft);
  place(32);assert(visible()&&view()==BihuaPersonalRecorder::Draft);
  click(3);click(4);assert(entered(L"个人笔顺 风 45"));
  place(31);assert(entered(L"个人笔顺 风 45"));
  click(57);assert(view()==BihuaPersonalRecorder::Normal&&!visible());
  // The same from a panel that is on screen: the entry goes with the move, and
  // the panel hides as it always did when its window is left. Back in the
  // window there is no entry until a character is copied again.
  switch_in();assert(visible());
  copy(L"雨");assert(visible()&&view()==BihuaPersonalRecorder::Offer);
  place(34);assert(view()==BihuaPersonalRecorder::Normal&&visible());
  focus_out();active(session(20,21,true)==7);assert(!visible());
  active(session(10,11,true)==7);focus_in(true,true);assert(visible()&&view()==BihuaPersonalRecorder::Normal);
  copy(L"雨");assert(view()==BihuaPersonalRecorder::Offer);
  click(57);assert(view()==BihuaPersonalRecorder::Normal&&visible());

  // Without the option nothing changed: the bar stays in a program without a
  // focused text field, and the entry opens while the panel is on screen and
  // stays when the user moves on.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,false);register_client();focus_out();assert(visible());
  copy(L"国");assert(view()==BihuaPersonalRecorder::Offer&&visible());
  place(35);assert(view()==BihuaPersonalRecorder::Offer&&visible());
  click(57);assert(visible());
  // While that panel is off screen, with no profile of this input method
  // active, a copy is taken only when the panel is shown again.
  active(false);assert(!visible());
  copy(L"中");assert(view()==BihuaPersonalRecorder::Normal&&!visible());
  register_client();assert(visible()&&view()==BihuaPersonalRecorder::Offer);click(57);assert(visible());

  // The resident panel is off: there is the keyboard candidate bar only, and
  // no entry in any state.
  panel.Update(false,false,style,context,4);
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  copy(L"国");assert(view()==BihuaPersonalRecorder::Normal&&!visible());
  if(data)GlobalFree(data);
  std::cout<<"{\"result\":\"PASS\""
    <<",\"option_off_shows_panel_as_before\":true,\"every_backend_start_hidden\":true,\"keyboard_strokes_stay_hidden\":true"
    <<",\"other_input_method_keeps_hidden\":true,\"logon_registrations_stay_hidden\":true,\"switch_in_with_focused_text_field_reveals\":true"
    <<",\"remembering_window_with_text_focus_reveals\":true,\"background_or_inactive_focus_does_not_reveal\":true,\"profile_activated_again_reveals\":true"
    <<",\"already_active_profile_does_not_reveal\":true,\"revealed_panel_follows_input_method\":true,\"option_off_shows_hidden_panel_at_once\":true"
    <<",\"option_on_keeps_panel_after_activation\":true,\"option_on_without_activation_hides_at_once\":true,\"disabled_panel_stays_hidden\":true"
    <<",\"switch_away_cancels_press\":true,\"option_off_keeps_last_active_profile\":true,\"foreground_without_this_input_method_hides\":true"
    <<",\"back_to_the_window_restores\":true,\"other_thread_of_the_program_keeps\":true,\"lock_screen_is_no_activation\":true"
    <<",\"focus_lost_inside_the_program_hides\":true,\"focus_back_inside_the_program_shows\":true,\"english_state_hides\":true,\"option_off_keeps_bar_without_focus\":true"
    <<",\"copy_opens_entry_on_desktop\":true,\"entry_stroke_keys_work\":true,\"entry_left_hides_again\":true,\"selection_opens_entry_where_hidden\":true"
    <<",\"copy_opens_entry_from_a_start\":true,\"copy_opens_entry_without_focus\":true,\"entry_kept_when_focus_returns\":true"
    <<",\"option_off_entry_needs_the_panel_on_screen\":true,\"resident_panel_off_has_no_entry\":true"
    <<",\"offer_kept_in_the_same_program\":true,\"offer_kept_when_the_place_is_unknown\":true,\"offer_taken_back_in_another_program\":true"
    <<",\"offer_comes_back_only_by_copying_again\":true,\"draft_kept_in_another_program\":true,\"offer_taken_back_from_a_shown_panel\":true"
    <<",\"option_off_keeps_the_entry_in_another_program\":true}\n";
}
