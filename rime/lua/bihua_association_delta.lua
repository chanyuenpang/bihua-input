-- Persistence projections only. Learning and ranking remain owned by Core.
local M = {}
local fields = {"score", "positive_count", "negative_count", "recent",
  "last_feedback_at", "hidden_sequence", "origin"}

local function equal(a, b)
  if not a or not b then return a == b end
  for _, key in ipairs(fields) do
    if a[key] ~= b[key] then return false end
  end
  return true
end

function M.between(previous, current, revision)
  local upsert, removed = {}, {}
  for phrase, record in pairs(current.confirmed) do
    if not equal(previous.confirmed[phrase], record) then
      upsert[phrase] = record
    end
  end
  for phrase in pairs(previous.confirmed) do
    if not current.confirmed[phrase] then removed[#removed + 1] = phrase end
  end
  return {format=1, base_revision=revision, revision=revision + 1,
    version=current.version, policy=current.policy, capacity=current.capacity,
    sequence=current.sequence, segment=current.segment, window=current.window,
    upsert=upsert, removed=removed}
end

return M
