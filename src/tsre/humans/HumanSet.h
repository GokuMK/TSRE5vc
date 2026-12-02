/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef HUMANS_HUMANSET_H
#define HUMANS_HUMANSET_H

#include <QString>
#include <QStringList>
#include <vector>

namespace Humans {

// The humans a route's people are made of (task humans 05): the route's
// own, listed in `humans.dat` in its main folder (their files in its SHAPES
// and TEXTURES), else TSRE's own, as the player's setting
// core.content.people says. TSRE's own (the user, 2026-11-12): the full set
// in the assets folder (assets/humans, not in git nor in releases), else a
// basic set in appdata (appdata/<version>/humans, in git and in releases);
// each laid out as a route: humans.dat, SHAPES, TEXTURES.
//
// | Setting          | A route with humans.dat | A route without                 |
// | Always (default) | its own humans          | assets' humans, else appdata's  |
// | Route defined    | its own humans          | no people                       |
// | Never            | no people               | no people                       |
//
// humans.dat, named lists as Open Rails' CarSpawnerList (the first list is
// the platforms'); a human its own block (the user, 2026-11-12: it grows
// later, colours, heights, kinds), its Weight how often it is picked against
// the list's others (1 when not given), its Temperature the outside air (°C,
// lowest and highest) its clothes are for (the user, 2026-11-13: no coats
// in summer, no T-shirts in winter; any weather when not given):
//
//     HumanList (
//         Name ( "Passengers" )
//         Animations ( "people_clips.glb" )
//         Human ( Name ( "woman.glb" ) Weight ( 2 ) Temperature ( 8 26 ) )
//         Human ( Name ( "man.glb" ) )
//     )
struct HumanSet {
    enum Mode { Always = 0, RouteDefined = 1, Never = 2 };
    enum class Source { None, Route, Assets, Basic };

    struct Human {
        // The human's file (full path) and how often it is picked.
        QString path;
        float weight = 1.0f;
        // The air (°C) its clothes are for; any without a Temperature.
        float lowest = -1000.0f;
        float highest = 1000.0f;
        // How far `celsius` is outside its range (0 inside).
        float outside(float celsius) const {
            return celsius < lowest ? lowest - celsius : celsius > highest ? celsius - highest : 0.0f;
        }
    };
    struct List {
        QString name;
        // The shared clips file (full path), empty for none.
        QString clips;
        std::vector<Human> humans;
    };

    Source source = Source::None;
    // The humans.dat read, and the folders its files are in.
    QString file;
    QString shapes;
    QString textures;
    std::vector<List> lists;
    // What was wrong in it (files missing, empty lists), for the log.
    QStringList problems;

    // Whether there is anyone to show.
    bool empty() const { return lists.empty() || lists.front().humans.empty(); }

    // The humans for a route (its main folder) by the setting's mode; TSRE's
    // own from `assetsFolder` (assetsHumansFolder()), else `basicFolder`
    // (basicHumansFolder()).
    static HumanSet forRoute(const QString &routeFolder, int mode, const QString &assetsFolder,
                             const QString &basicFolder);
    // A humans.dat; its files looked for in `folder`'s SHAPES. False when
    // the file is not there.
    static bool read(const QString &humansDat, const QString &folder, HumanSet &out);
    // TSRE's own humans: the full set (assets/humans) and the basic one
    // (appdata/<version>/humans).
    static QString assetsHumansFolder();
    static QString basicHumansFolder();
    // A player's character's human (task server 07): `wanted` (a human's
    // file in TSRE's own basic set, appdata: the only namespace for now)
    // when it is one of its humans; else one picked by their weights from
    // `forName` (the same on every machine). Empty when the set has none.
    static QString appdataHuman(const QString &wanted, const QString &forName);
};

}

#endif
