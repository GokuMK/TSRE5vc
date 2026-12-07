/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <QtGlobal>

// Texts of TSRE's own UI documents (appdata/<version>/ui) by the translation
// ids the documents name (task scripting 01): listed here so lupdate puts
// them in the catalogues. The rmlui suite checks every id a document uses is
// in them.
namespace {
[[maybe_unused]] const char *const UiTexts[] = {
    //% "Speed"
    QT_TRID_NOOP("ui.hud.speed"),
    //% "Distance"
    QT_TRID_NOOP("ui.hud.distance"),
    //% "Throttle"
    QT_TRID_NOOP("ui.hud.throttle"),
    //% "Brake"
    QT_TRID_NOOP("ui.hud.brake"),
    // The driven loco's controls (loco.rml, loco.lua; task driving 02).
    //% "Driving"
    QT_TRID_NOOP("ui.loco.title"),
    //% "Leave"
    QT_TRID_NOOP("ui.loco.leave"),
    //% "Battery"
    QT_TRID_NOOP("ui.loco.battery"),
    //% "Key"
    QT_TRID_NOOP("ui.loco.master.key"),
    //% "On"
    QT_TRID_NOOP("ui.loco.on"),
    //% "Off"
    QT_TRID_NOOP("ui.loco.off"),
    //% "Pantograph 1"
    QT_TRID_NOOP("ui.loco.pantograph1"),
    //% "2"
    QT_TRID_NOOP("ui.loco.pantograph2"),
    //% "Up"
    QT_TRID_NOOP("ui.loco.up"),
    //% "Down"
    QT_TRID_NOOP("ui.loco.down"),
    //% "Breaker"
    QT_TRID_NOOP("ui.loco.breaker"),
    //% "Close"
    QT_TRID_NOOP("ui.loco.close"),
    //% "Open"
    QT_TRID_NOOP("ui.loco.open"),
    //% "Direction"
    QT_TRID_NOOP("ui.loco.direction"),
    //% "R"
    QT_TRID_NOOP("ui.loco.reverse"),
    //% "N"
    QT_TRID_NOOP("ui.loco.neutral"),
    //% "F"
    QT_TRID_NOOP("ui.loco.forward"),
    //% "Throttle"
    QT_TRID_NOOP("ui.loco.throttle"),
    //% "Train brake"
    QT_TRID_NOOP("ui.loco.train.brake"),
    //% "Engine brake"
    QT_TRID_NOOP("ui.loco.engine.brake"),
    //% "Dynamic brake"
    QT_TRID_NOOP("ui.loco.dynamic.brake"),
    //% "Emergency"
    QT_TRID_NOOP("ui.loco.emergency"),
    //% "Horn"
    QT_TRID_NOOP("ui.loco.horn"),
    //% "Bell"
    QT_TRID_NOOP("ui.loco.bell"),
    //% "Sander"
    QT_TRID_NOOP("ui.loco.sander"),
    //% "Wipers"
    QT_TRID_NOOP("ui.loco.wipers"),
    //% "Cab radio"
    QT_TRID_NOOP("ui.loco.cab.radio"),
    //% "Mirrors"
    QT_TRID_NOOP("ui.loco.mirrors"),
    //% "Cab light"
    QT_TRID_NOOP("ui.loco.cab.light"),
    //% "Left doors"
    QT_TRID_NOOP("ui.loco.doors.left"),
    //% "Right doors"
    QT_TRID_NOOP("ui.loco.doors.right"),
    //% "Left window"
    QT_TRID_NOOP("ui.loco.window.left"),
    //% "Right window"
    QT_TRID_NOOP("ui.loco.window.right"),
    //% "Lights"
    QT_TRID_NOOP("ui.loco.headlight"),
    //% "All values"
    QT_TRID_NOOP("ui.loco.all.values"),
    //% "Speed"
    QT_TRID_NOOP("ui.loco.speed"),
    //% "Line voltage"
    QT_TRID_NOOP("ui.loco.line.voltage"),
    //% "Current"
    QT_TRID_NOOP("ui.loco.ammeter"),
    //% "Force"
    QT_TRID_NOOP("ui.loco.force"),
    //% "Brake pipe"
    QT_TRID_NOOP("ui.loco.brake.pipe"),
    //% "Main reservoir"
    QT_TRID_NOOP("ui.loco.main.reservoir"),
    //% "Brake cylinder"
    QT_TRID_NOOP("ui.loco.brake.cylinder"),
    //% "Pantographs"
    QT_TRID_NOOP("ui.loco.pantographs"),
    //% "Power"
    QT_TRID_NOOP("ui.loco.power"),
    // The diesel's (task driving 03).
    //% "Engine"
    QT_TRID_NOOP("ui.loco.engine"),
    //% "Helpers"
    QT_TRID_NOOP("ui.loco.helpers"),
    //% "Traction relay"
    QT_TRID_NOOP("ui.loco.relay"),
    //% "Engine RPM"
    QT_TRID_NOOP("ui.loco.engine.rpm"),
    //% "Fuel"
    QT_TRID_NOOP("ui.loco.fuel"),
    //% "Oil pressure"
    QT_TRID_NOOP("ui.loco.oil.pressure"),
    //% "Engine temperature"
    QT_TRID_NOOP("ui.loco.engine.temperature"),
    // The steam heating's (task driving 06).
    //% "Steam heat"
    QT_TRID_NOOP("ui.loco.steam.heat"),
    //% "Heating pressure"
    QT_TRID_NOOP("ui.loco.heating.pressure"),
    //% "Heating at the last car"
    QT_TRID_NOOP("ui.loco.heating.end"),
    //% "Coldest car"
    QT_TRID_NOOP("ui.loco.heating.coldest"),
    //% "Heating boiler water"
    QT_TRID_NOOP("ui.loco.heating.water"),
    //% "Outside air"
    QT_TRID_NOOP("ui.loco.air.temperature"),
    // The Keys list (loco.lua; task driving 07).
    //% "Keys"
    QT_TRID_NOOP("ui.loco.keys"),
    //% "Bail off"
    QT_TRID_NOOP("ui.loco.bail.off"),
    //% "Firing rate"
    QT_TRID_NOOP("ui.loco.firing.rate"),
    //% "Fire door"
    QT_TRID_NOOP("ui.loco.fire.door"),
    //% "Manual firing"
    QT_TRID_NOOP("ui.loco.manual.firing"),
    //% "Fireman (on, off, reset)"
    QT_TRID_NOOP("ui.loco.fireman"),
    //% "Blower"
    QT_TRID_NOOP("ui.loco.blower"),
    //% "Damper"
    QT_TRID_NOOP("ui.loco.damper"),
    //% "Injector 1"
    QT_TRID_NOOP("ui.loco.injector1"),
    //% "Injector 2"
    QT_TRID_NOOP("ui.loco.injector2"),
    //% "Cylinder cocks"
    QT_TRID_NOOP("ui.loco.cylinder.cocks"),
    //% "Blowdown valve"
    QT_TRID_NOOP("ui.loco.blowdown"),
    //% "Refill"
    QT_TRID_NOOP("ui.loco.refill"),
    //% "Pause"
    QT_TRID_NOOP("ui.loco.pause"),
    // MaSzyna's series motors (task maszyna 03).
    //% "Shunt field"
    QT_TRID_NOOP("ui.loco.shunt.field"),
    //% "Overload relay"
    QT_TRID_NOOP("ui.loco.overload"),
    //% "Reset"
    QT_TRID_NOOP("ui.loco.reset"),
    //% "High current"
    QT_TRID_NOOP("ui.loco.high.current"),
    //% "Controller position"
    QT_TRID_NOOP("ui.loco.controller.position"),
    //% "Motor current"
    QT_TRID_NOOP("ui.loco.motor.current"),
    // The second controller's label by what it is (task maszyna 06).
    //% "Speed control"
    QT_TRID_NOOP("ui.loco.speed.control"),
    //% "Gear"
    QT_TRID_NOOP("ui.loco.gear"),
    // Explore mode's menus (explore-menu.rml, explore-window.rml; task
    // explore 01).
    //% "Explore"
    QT_TRID_NOOP("ui.explore.explore"),
    //% "Multiplayer"
    QT_TRID_NOOP("ui.explore.multiplayer"),
    //% "Options"
    QT_TRID_NOOP("ui.explore.options"),
    //% "Exit"
    QT_TRID_NOOP("ui.explore.exit"),
    //% "Later"
    QT_TRID_NOOP("ui.explore.later"),
    // The Explore window and the run's documents (explore-menu.rml,
    // explore-game.rml, loading.rml; task explore 02). Its other texts are
    // in ExplorePanel.cpp and ExploreRun.cpp.
    //% "Routes"
    QT_TRID_NOOP("ui.explore.routes"),
    //% "Choose a route, then a run: exploring the route, an activity or a timetable."
    QT_TRID_NOOP("ui.explore.choose.route"),
    //% "Reading the consists…"
    QT_TRID_NOOP("ui.explore.reading.consists"),
    //% "Minutes"
    QT_TRID_NOOP("ui.explore.minutes"),
    //% "Month"
    QT_TRID_NOOP("ui.explore.month"),
    //% "Season"
    QT_TRID_NOOP("ui.explore.season"),
    //% "Difficulty"
    QT_TRID_NOOP("ui.explore.difficulty"),
    //% "Path"
    QT_TRID_NOOP("ui.explore.path"),
    //% "Filter"
    QT_TRID_NOOP("ui.explore.filter"),
    //% "Drivable only"
    QT_TRID_NOOP("ui.explore.drivable.only"),
    //% "Train"
    QT_TRID_NOOP("ui.explore.train"),
    //% "Starts"
    QT_TRID_NOOP("ui.explore.starts"),
    //% "From"
    QT_TRID_NOOP("ui.explore.from"),
    //% "To"
    QT_TRID_NOOP("ui.explore.to"),
    //% "Category"
    QT_TRID_NOOP("ui.explore.category"),
    //% "Number"
    QT_TRID_NOOP("ui.explore.number"),
    //% "Line"
    QT_TRID_NOOP("ui.explore.line"),
    //% "Engine"
    QT_TRID_NOOP("ui.explore.engine"),
    // Walking runs (task explore 04): Drive or Walk.
    //% "Drive"
    QT_TRID_NOOP("ui.explore.drive"),
    //% "Walk"
    QT_TRID_NOOP("ui.explore.walk"),
    //% "Reading the stations…"
    QT_TRID_NOOP("ui.explore.reading.stations"),
    // The Explore window's pages (task explore 05).
    //% "Start"
    QT_TRID_NOOP("ui.explore.start"),
    //% "Activity"
    QT_TRID_NOOP("ui.explore.activity"),
    //% "Briefing"
    QT_TRID_NOOP("ui.explore.briefing"),
    //% "Your train"
    QT_TRID_NOOP("ui.explore.your.train"),
    //% "Arrives"
    QT_TRID_NOOP("ui.explore.arrives"),
    //% "Departs"
    QT_TRID_NOOP("ui.explore.departs"),
    //% "Ends"
    QT_TRID_NOOP("ui.explore.ends"),
    //% "Stops"
    QT_TRID_NOOP("ui.explore.stops"),
    //% "No train"
    QT_TRID_NOOP("ui.explore.no.train"),
    //% "Start at"
    QT_TRID_NOOP("ui.explore.start.at"),
    //% "Heading to"
    QT_TRID_NOOP("ui.explore.heading.to"),
    //% "Consist"
    QT_TRID_NOOP("ui.explore.consist"),
    //% "Resume"
    QT_TRID_NOOP("ui.explore.resume"),
    //% "Main menu"
    QT_TRID_NOOP("ui.explore.main.menu"),
    // The wait (explore-wait.rml and the game menu's Wait, task explore 06).
    //% "Wait"
    QT_TRID_NOOP("ui.explore.wait"),
    //% "Waiting"
    QT_TRID_NOOP("ui.explore.wait.title"),
    //% "Wait for"
    QT_TRID_NOOP("ui.explore.wait.for"),
    //% "Next train"
    QT_TRID_NOOP("ui.explore.wait.next.train"),
    //% "Next stop"
    QT_TRID_NOOP("ui.explore.wait.next.stop"),
    //% "Cancel"
    QT_TRID_NOOP("ui.explore.wait.cancel"),
    //% "Stop"
    QT_TRID_NOOP("ui.explore.wait.stop"),
    //% "Skip"
    QT_TRID_NOOP("ui.explore.wait.skip"),
    // The track monitor (task explore 07), as Open Rails names its rows.
    //% "Track Monitor"
    QT_TRID_NOOP("ui.explore.monitor.title"),
    //% "Speed:"
    QT_TRID_NOOP("ui.explore.monitor.speed"),
    //% "Projected:"
    QT_TRID_NOOP("ui.explore.monitor.projected"),
    //% "Limit:"
    QT_TRID_NOOP("ui.explore.monitor.limit"),
    //% "Milepost"
    QT_TRID_NOOP("ui.explore.monitor.milepost"),
    //% "Limit"
    QT_TRID_NOOP("ui.explore.monitor.column.limit"),
    //% "Dist"
    QT_TRID_NOOP("ui.explore.monitor.distance"),
    // The driver's timetable (task explore 09).
    //% "Driver's timetable"
    QT_TRID_NOOP("ui.explore.monitor.book.title"),
    //% "Km"
    QT_TRID_NOOP("ui.explore.monitor.book.km"),
    //% "V"
    QT_TRID_NOOP("ui.explore.monitor.book.speed"),
    //% "Station"
    QT_TRID_NOOP("ui.explore.monitor.book.station"),
    //% "Time"
    QT_TRID_NOOP("ui.explore.monitor.book.time"),
    //% "Run"
    QT_TRID_NOOP("ui.explore.monitor.book.run"),
    // The Multiplayer window (explore-menu.rml, task explore 08) and the
    // game menu's Leave on a server's run.
    //% "Servers"
    QT_TRID_NOOP("ui.explore.mp.servers"),
    //% "+ Add a server"
    QT_TRID_NOOP("ui.explore.mp.add"),
    //% "No server yet: add one."
    QT_TRID_NOOP("ui.explore.mp.no.servers"),
    //% "Name"
    QT_TRID_NOOP("ui.explore.mp.name"),
    //% "Address"
    QT_TRID_NOOP("ui.explore.mp.address"),
    //% "host:port"
    QT_TRID_NOOP("ui.explore.mp.address.hint"),
    //% "User"
    QT_TRID_NOOP("ui.explore.mp.user"),
    //% "Password"
    QT_TRID_NOOP("ui.explore.mp.password"),
    //% "Server list"
    QT_TRID_NOOP("ui.explore.mp.storage.list"),
    //% "Secrets file"
    QT_TRID_NOOP("ui.explore.mp.storage.secrets"),
    //% "Don't keep"
    QT_TRID_NOOP("ui.explore.mp.storage.none"),
    //% "Secret's key"
    QT_TRID_NOOP("ui.explore.mp.secret.key"),
    //% "Kept in this list (servers.json in your profile)."
    QT_TRID_NOOP("ui.explore.mp.storage.list.note"),
    //% "Read from your secrets file (secrets.json) by its key; TSRE never writes that file."
    QT_TRID_NOOP("ui.explore.mp.storage.secrets.note"),
    //% "Typed for this connection only, never written."
    QT_TRID_NOOP("ui.explore.mp.storage.none.note"),
    //% "Character"
    QT_TRID_NOOP("ui.explore.mp.character"),
    //% "Remove"
    QT_TRID_NOOP("ui.explore.mp.remove"),
    //% "Connect"
    QT_TRID_NOOP("ui.explore.mp.connect"),
    //% "Disconnect"
    QT_TRID_NOOP("ui.explore.mp.disconnect"),
    //% "Driven by"
    QT_TRID_NOOP("ui.explore.mp.driven.by"),
    //% "Join"
    QT_TRID_NOOP("ui.explore.mp.join"),
    //% "Leave"
    QT_TRID_NOOP("ui.explore.mp.leave"),
};
}
