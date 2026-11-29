-- TSRE's cab radio panel (koliber.rml): its volume shown for 3 s after it
-- changes (MaSzyna's koliber.py), tracked only while the panel works (the
-- cab's power and the radio on: the radio's volume buttons act only then),
-- so not at power-on nor when the vehicle's values first arrive (a value
-- not yet published reads 0). Documents share one Lua state, so the globals
-- are named koliberTsre... (the MaSzyna-picture copy in a user's assets has
-- koliber...); the state lives on the document (its attributes).

function koliberTsreUpdate(event, document)
    local box = document:GetElementById("values")
    local now = event.parameters.time or 0
    if box == nil or box:GetAttribute("working") ~= "yes" then
        document:SetAttribute("koliber-tsre-volume", "")
        document:SetAttribute("koliber-tsre-since", "")
        document:SetClass("volume", false)
        return
    end
    local volume = tonumber(box:GetAttribute("volume") or "")
    local before = tonumber(document:GetAttribute("koliber-tsre-volume") or "")
    if volume ~= nil and before ~= nil and volume ~= before then
        document:SetAttribute("koliber-tsre-since", tostring(now))
    end
    if volume ~= nil then document:SetAttribute("koliber-tsre-volume", tostring(volume)) end
    local since = tonumber(document:GetAttribute("koliber-tsre-since") or "")
    local age = since and (now - since + 86400) % 86400 or nil
    document:SetClass("volume", age ~= nil and age < 3)
end
