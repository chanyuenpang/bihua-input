// Verifies the startup visibility of the real panel window with the option
// off, a hidden startup, and the switch back to this input method.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <cassert>
#include <iostream>
static bool win=false,ctrl=false,shift=false,alt=false,failed=false;
static SHORT WINAPI ProbeAsync(int key){
  if(failed)return -1;
  bool down=key==VK_LWIN||key==VK_RWIN?win:key==VK_CONTROL?ctrl:key==VK_SHIFT?shift:key==VK_MENU?alt:false;
  return down?static_cast<SHORT>(0x8000):0;
}
#define GetAsyncKeyState ProbeAsync
#include "BihuaMousePanel.h"
#undef GetAsyncKeyState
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
    // Switching back reveals the current projection without another update.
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

  // The keys that switch input methods, and nothing else.
  auto keys=[&](bool w,bool c,bool s,bool a){win=w;ctrl=c;shift=s;alt=a;};
  keys(false,false,false,false);assert(!BihuaMouseSwitchKeysDown());
  keys(true,false,false,false);assert(BihuaMouseSwitchKeysDown());
  keys(false,true,true,false);assert(BihuaMouseSwitchKeysDown());
  keys(false,false,true,true);assert(BihuaMouseSwitchKeysDown());
  keys(false,false,true,false);assert(!BihuaMouseSwitchKeysDown());
  keys(false,true,false,true);assert(!BihuaMouseSwitchKeysDown());
  failed=true;assert(!BihuaMouseSwitchKeysDown());failed=false;
  keys(false,false,false,false);

  // The first switch after a startup loads this input method into a program
  // that did not have it. The new client registers as active and no
  // activation follows, so the switch keys recognize the switch.
  const DWORD program=GetCurrentThreadId(),other=program+1;
  // What the backend does while a new client registers.
  auto register_client=[&](DWORD thread){
    if(visibility.SwitchedTo(thread,BihuaMouseSwitchKeysDown()))visibility.Activated(panel);
    active(true);
  };
  auto timer=[&](bool down,DWORD thread,ULONGLONG now=GetTickCount64()){visibility.Observe(down,thread,now);};
  context.preedit.str=L"一";panel.Update(enabled,true,style,context,4);
  // A program that starts with this input method active stays hidden.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  timer(false,program);timer(false,program);register_client(program);
  assert(!visible()&&backspace());
  // Each switch key in a program that was in the foreground reveals the panel,
  // also when the keys are released before the client registers.
  for(int chord=0;chord<3;++chord){
    visibility=BihuaMouseVisibility{};visibility.Load(panel,true);assert(!visible());
    timer(false,program);timer(false,program);
    keys(chord==0,chord==1,chord>0,chord==2);timer(true,program);timer(true,program);
    keys(false,false,false,false);
    register_client(program);assert(visible()&&backspace());
  }
  // Keys held while cycling through the input methods, with the switch
  // overlay in the foreground, are still that switch.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  ULONGLONG cycle=GetTickCount64()-2500;timer(false,program,cycle);
  for(int i=0;i<16;++i)timer(true,other,cycle+150*(i+1));
  register_client(program);assert(visible());
  // Keys that the timer has not seen yet are read when the client registers.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  timer(false,program);timer(false,program);keys(true,false,false,false);
  register_client(program);keys(false,false,false,false);assert(visible());
  // Another program that comes to the foreground while the keys are down, as
  // a keyboard shortcut that starts it, is not a switch.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  timer(false,program);timer(false,program);keys(true,false,false,false);timer(true,other);
  register_client(other);keys(false,false,false,false);assert(!visible());
  // Keys that went down with no program in the foreground, a long time ago or
  // before any sample do not reveal the panel.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  timer(false,0);timer(true,0);register_client(program);assert(!visible());
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  timer(false,program,GetTickCount64()-3000);timer(true,program,GetTickCount64()-2850);
  register_client(program);assert(!visible());
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  keys(true,false,false,false);timer(false,program,GetTickCount64()-3000);
  register_client(program);keys(false,false,false,false);assert(!visible());
  visibility=BihuaMouseVisibility{};visibility.Load(panel,true);
  keys(true,false,false,false);register_client(program);keys(false,false,false,false);
  assert(!visible());
  // Without the option a new client shows the panel as before.
  visibility=BihuaMouseVisibility{};visibility.Load(panel,false);
  timer(false,program);register_client(program);assert(visible());
  std::cout<<"{\"result\":\"PASS\",\"option_off_unchanged\":true,\"option_enabled_later_keeps_visible\":true,\"every_startup_hidden\":true,\"keyboard_strokes_stay_hidden\":true,\"other_input_method_keeps_hidden\":true,\"switch_back_reveals\":true,\"restart_hides_again\":true,\"option_off_reveals\":true,\"disabled_panel_stays_hidden\":true,\"switch_keys_only\":true,\"first_client_without_keys_stays_hidden\":true,\"first_switch_keys_reveal\":true,\"held_keys_cycle_reveal\":true,\"keys_read_at_first_client\":true,\"other_program_during_keys_stays_hidden\":true,\"stale_keys_stay_hidden\":true}";
}
