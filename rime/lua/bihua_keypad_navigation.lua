-- First operator press starts near the middle of the visible page.
local M={}
function M.key(key,env)
  if key:release() then return nil end
  local code=key.keycode
  -- Candidate exposure is server bookkeeping, not a new user gesture.
  -- It runs before each real key in keyboard mode as well as mouse mode.
  if code==0xffd5 and env.engine.context:get_property('bihua_mouse_action')=='expose' then
    return nil
  end
  local operator=code==0xffaf or code==0xffaa
  if not operator or key:ctrl() or key:alt() or key:shift() or key:super() then
    env.keypad_navigation=nil;return nil
  end
  local ctx=env.engine.context
  if ctx:get_option('ascii_mode') or env.bindings[code] or not ctx:has_menu() then
    env.keypad_navigation=nil;return nil
  end
  local runtime=require('bihua_runtime_settings').current(ctx)
  local enabled=runtime and runtime.keypad_center_start or
    not runtime and env.engine.schema.config:get_bool('bihua_keys/keypad_center_start')
  if not enabled then env.keypad_navigation=nil;return nil end
  local segment=ctx.composition:back()
  local size=env.engine.schema.config:get_int('menu/page_size') or 9
  local page=math.floor(segment.selected_index/size)*size
  local identity=ctx.input..':'..ctx:get_property('bihua_symbol_active')..':'..page
  if env.keypad_navigation~=identity then
    local target=page+(code==0xffaf and 3 or 4)
    while target>page and not segment.menu:get_candidate_at(target) do target=target-1 end
    segment.selected_index=target
    env.keypad_navigation=identity
    return 1
  end
  return nil
end
return M
