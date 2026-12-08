#pragma once
#include <QHash>
#include <QString>
#include <memory>
#include <tsre/sim/VehicleModel.h>

class CabControls;
struct lua_State;

namespace Script {
class State;
}

namespace Sim {

class LuaLoco;

// A run's loco scripts (task driving 02): one Lua state of the simulation's
// kind for the run, made on first use in the thread that steps the run,
// each script file loaded once; its functions are shared, each loco has a
// state table of its own. For now every electric engine runs TSRE's
// electric.lua (the user's, 2026-10-28), every diesel diesel.lua (task
// driving 03), every steam engine steam.lua (task driving 04, its
// thermodynamics in the native module tsre.steam); a vehicle's own script
// comes later.
//
// A script's functions, all optional but update:
//   init(state, vehicle)        once, `vehicle` its file's keys in SI;
//   update(dt, inputs, state, out)   every step; inputs.vehicle the loco's
//       definition for TSRE's native modules (require "tsre.steam"), not
//       for the state table;
//   command(name, value, state[, from])  every message for it; `from`
//       "line" for one from another unit on the control line;
//   save(state)                 what to save (else the state table).
// While they run, `send(name, value)` sends an event (to the UI, the cab,
// the sounds) and `line(name, value)` a message to the train's other units,
// also from the modules they call. `require` finds modules in the scripts'
// folder; the parts TSRE's locos share are there in tsre/ (require
// "tsre.brakes"), for any loco script to use.
//
// `vehicle` reads its file through the key catalogue, in SI:
//   vehicle.engine.maxforce, vehicle.wagon.mass  a key's first value (a
//       block of blocks gives a table to index further);
//   vehicle.number(path [, index [, default]])  ("engine(maxforce", 1-based);
//   vehicle.text(path [, index]);
//   vehicle.values(path)   the last such block's values, in order;
//   vehicle.all(path)      every such block's values, a table each;
//   vehicle.blocks(path)   the blocks in the last such block, each
//       {name, values} (curves: their throttle values are block names);
//   vehicle.has(path);
//   vehicle.each(path)     a reader for each such block, with these
//       functions (no dot form), its paths starting in the block: a loco's
//       engines, vehicle.each("engine(ortsdieselengines(diesel");
//   vehicle.exhaustKinds   the kinds of its effects' emitters, in order
//       ("exhaust", "stack", ...; task driving 05).
//
// trackAhead() (task explore 07), beside send() and line(): what its train
// has ahead, as the track monitor shows it, nil for none: speed,
// projected, allowed (m/s), gradient (%), direction (1, 0, -1),
// signalMode, why ("end_of_path", ...), milepost (nil for none),
// metricRoute, rearFree, and items, by distance, each {kind ("signal",
// "speed_signal", "speed_post", "milepost", "station", "reversal",
// "switch", "authority"), distance (m), speed (m/s, -1 none), aspect
// ("clear_2" ... "stop", "permission", "none"), speedKind ("standard",
// "warning", "zone_start", "zone_end"), text, length, enabled, right,
// exact (a milepost's value is exact at it), authority}. Made on the first
// call in a step.
// Don't keep `vehicle` in the state table: it isn't saved.
class LocoScripts {
public:
    // `folder`: TSRE's loco scripts (appdata/<version>/scripts/loco).
    explicit LocoScripts(const QString &folder, unsigned seed = 0);
    ~LocoScripts();
    LocoScripts(const LocoScripts &) = delete;
    LocoScripts &operator=(const LocoScripts &) = delete;

    // The script a vehicle runs: its file, empty for none.
    QString scriptFor(const VehicleDefinition &definition) const;
    // A scripted vehicle's model; null for a vehicle without a script.
    std::unique_ptr<VehicleModel> make(const std::shared_ptr<const VehicleDefinition> &definition);

    Script::State &lua();
    // send() and line(): a message from the loco whose script runs, an
    // event or one for the control line.
    void deliver(const Message &message, bool toLine);
    // trackAhead(): the track ahead of the train of the loco whose script
    // runs (task explore 07), null for none.
    const TrackAhead *trackAheadNow() const;
    // For a native module: the definition at `index` (an inputs.vehicle),
    // one of this run's scripted locos'; else a Lua error.
    static const VehicleDefinition &definitionAt(lua_State *L, int index);

private:
    friend class LuaLoco;
    QString folder;
    unsigned seed;
    // Shared with its locos' models, which release their tables in it.
    std::shared_ptr<Script::State> state;
    // Script numbers by file (-1: it failed to load), and why.
    QHash<QString, int> loaded;
    QHash<QString, QString> errors;
    // The loco whose script runs (send() and line() write to it).
    LuaLoco *current = nullptr;
    // Its scripted locos' definitions, kept for the run: the ones a native
    // module takes.
    QHash<const VehicleDefinition *, std::shared_ptr<const VehicleDefinition>> definitions;
    // A 3D cab's controls' values (task driving 08): the script calling
    // their Lua module (tsre.cabview, maszyna.cab: task maszyna 04), by the
    // module, loaded on first use (-1 failed); each cab's controls as a Lua
    // table, kept (its definition keeps them).
    QHash<QByteArray, int> cabModules;
    QHash<const CabControls *, int> cabControls;

    int load(const QString &path);
    int cabScript(const QByteArray &module);
    void pushCabControls(const CabControls &controls);
};

}
