-- Reorder the actual simplified, deduplicated menu without adding candidates.
local M = {}
function M.func(input, env)
  local ctx = env.engine.context
  -- Protect the literal single horizontal stroke after learning and carry
  -- promotion. Preserve every other candidate's relative order and metadata.
  local rest,pinned={},nil
  local protect=ctx.input=='h' and ctx:get_property('bihua_symbol_active')==''
  local function emit(candidate)
    if not protect then yield(candidate)
    elseif candidate.text=='一' then pinned=pinned or candidate
    else rest[#rest+1]=candidate end
  end
  if ctx:get_property("bihua_feedback_session") ~= "" then
    require("bihua_association_runtime").filter(input, ctx,emit)
  else
    for candidate in input:iter() do emit(candidate) end
  end
  if protect then
    if pinned then yield(pinned) end
    for _,candidate in ipairs(rest) do yield(candidate) end
  end
end
return M
