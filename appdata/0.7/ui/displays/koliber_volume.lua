-- The Koliber radio's volume shown a while after it changes (MaSzyna's
-- koliber.py), once for TSRE's koliber.rml and the Koliber documents in a
-- user's assets: require "displays.koliber_volume". Tracked only while the
-- panel works (its device on and the cab's radio on: the volume buttons act
-- only then), so not at power-on nor when the vehicle's values first arrive
-- (a value not yet published reads 0). The state lives on the document (its
-- attributes).
local common = require "displays.common"
local M = {}

-- Each update: the document's class `volume` for `hold` seconds (3 when
-- not given) after the volume changed.
function M.update(event, document, hold)
    local d = display
    local now = event.parameters.time or 0
    if not d or not (d.device.on and common.on(d.eng.cabRadio)) then
        document:SetAttribute("koliber-volume", "")
        document:SetAttribute("koliber-since", "")
        document:SetClass("volume", false)
        return
    end
    local volume = common.number(d.eng.radioVolume)
    local before = tonumber(document:GetAttribute("koliber-volume") or "")
    if before ~= nil and volume ~= before then
        document:SetAttribute("koliber-since", tostring(now))
    end
    document:SetAttribute("koliber-volume", tostring(volume))
    local since = tonumber(document:GetAttribute("koliber-since") or "")
    local age = since and (now - since + 86400) % 86400 or nil
    document:SetClass("volume", age ~= nil and age < (hold or 3))
end

return M
