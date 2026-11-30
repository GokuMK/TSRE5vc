-- TSRE's cab radio panel (koliber.rml): its volume shown for 3 s after it
-- changes (displays.koliber_volume, shared with the Koliber documents in a
-- user's assets). Documents share one Lua state, so the globals are named
-- koliberTsre...
local volume = require "displays.koliber_volume"

function koliberTsreUpdate(event, document)
    volume.update(event, document, 3)
end
