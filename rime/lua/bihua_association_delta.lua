-- Persistence projections only. Learning and ranking remain owned by Core.
local Json = require("bihua_json")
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

-- The same projection M.between describes, assembled with the window array
-- spliced in as a pre-encoded string. Staging concatenates the immutable
-- events' cached encodings instead of re-walking up to capacity tables on
-- every keystroke; the native writer (BihuaAssociationWriter.h) applies these
-- exact fields, so the encoded output must stay field-compatible with it.
function M.encode(delta, window_json)
  return '{"format":' .. delta.format ..
    ',"base_revision":' .. delta.base_revision ..
    ',"revision":' .. delta.revision ..
    ',"version":' .. delta.version ..
    ',"policy":' .. Json.encode(delta.policy) ..
    ',"capacity":' .. delta.capacity ..
    ',"sequence":' .. delta.sequence ..
    ',"segment":' .. delta.segment ..
    ',"window":' .. window_json ..
    ',"upsert":' .. Json.encode(delta.upsert) ..
    ',"removed":' .. Json.encode(delta.removed) .. '}'
end

return M
