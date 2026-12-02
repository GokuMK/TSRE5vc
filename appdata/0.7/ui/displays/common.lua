-- Helpers for display documents' Lua (the review of task maszyna 08: once,
-- not copied per document): require "displays.common". A document's data
-- is `display` (its data model's values as tables, set by TSRE before its
-- Lua runs); TSRE's document functions are require "tsre.document".
local M = {}

-- Text for RML: & < > escaped.
function M.escape(text)
    return (tostring(text):gsub("&", "&amp;"):gsub("<", "&lt;"):gsub(">", "&gt;"))
end

-- A time's minutes after midnight ("10:35": 635); nil for none.
function M.minutesOf(time)
    local h, m = tostring(time or ""):match("^(%d+):(%d+)")
    if not h then return nil end
    return tonumber(h) * 60 + tonumber(m)
end

-- Text a vehicle publishes for on (as the simulation reads a flag,
-- Sim::Message::flag): circuitBreaker "closed", pantographs "up"...; any
-- other text ("open", "down", "raising") is off.
local ON_WORDS = { on = true, up = true, close = true, closed = true, ["true"] = true, yes = true, pressed = true }

-- Whether a value counts as on: true, a number not 0, one of the on words
-- (a value not published: nil, off). A data expression reads text as on
-- only for "true" or "1": compare text there (eng.circuitBreaker ==
-- 'closed').
function M.on(value)
    if type(value) == "number" then return value ~= 0 end
    if type(value) == "string" then return ON_WORDS[value:match("^%s*(.-)%s*$"):lower()] == true end
    return value == true
end

-- A number of the model, 0 for one not published (as a data expression
-- reads it).
function M.number(value)
    return tonumber(value) or 0
end

-- One of a document's pages shown: its class page-<name> set, the others'
-- cleared.
function M.showPage(document, pages, page)
    for _, name in ipairs(pages) do
        document:SetClass("page-" .. tostring(name), name == page)
    end
end

-- An element's text (escaped), set only when it changed.
function M.setText(document, id, text)
    local e = document:GetElementById(id)
    if e and e:GetAttribute("shown-text") ~= text then
        e:SetAttribute("shown-text", text)
        e.inner_rml = M.escape(text)
    end
end

return M
