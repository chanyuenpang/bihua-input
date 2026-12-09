-- Runtime projection owned by the server; custom YAML remains the saved source.
local Json=require('bihua_json')
local M={}
local last_text,last_projection
local owners={}
function M.current(ctx)
  local text=ctx:get_property('bihua_runtime_settings')
  if text=='' then return nil end
  if text~=last_text then
    local projection=Json.decode(text)
    assert(type(projection)=='table' and (type(projection.revision)=='number' or type(projection.revision)=='string'),'Invalid runtime settings')
    last_text,last_projection=text,projection
  end
  return last_projection
end
function M.register(env)
  owners[env.engine.context:get_property('bihua_symbol_session')]=env
end
function M.unregister(env)
  owners[env.engine.context:get_property('bihua_symbol_session')]=nil
end
function M.refresh(ctx)
  local projection=M.current(ctx)
  local env=owners[ctx:get_property('bihua_symbol_session')]
  if not projection or not env or env.runtime_refreshing or env.runtime_revision==projection.revision then return end
  env.runtime_refreshing=true
  local ok,err=pcall(function()
  if env.association_runtime then env.prediction_limit=9*projection.pages end
  local enabled=env.association_runtime~=nil
  if enabled~=projection.association then
    -- Preserve live composition and feedback; apply this lifecycle change at
    -- the next neutral boundary instead of destroying a user's input.
    if ctx.input~='' or not ctx.composition:empty() then
      ctx:set_property('bihua_runtime_pending',tostring(projection.revision));return
    end
    if projection.association then
      env.association_runtime=require('bihua_association_runtime')
      env.association_runtime.init(env)
    else
      env.association_runtime.fini(env);env.association_runtime=nil
    end
  end
  env.runtime_revision=projection.revision
  ctx:set_property('bihua_runtime_pending','')
  ctx:set_property('bihua_runtime_applied',tostring(projection.revision))
  end)
  env.runtime_refreshing=false
  if not ok then error(err) end
end
return M
