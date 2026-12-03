/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef UIRUNTIME_H
#define UIRUNTIME_H

#include <QString>
#include <QStringList>
#include <functional>
#include <memory>
#include <vector>

namespace Script {
class State;
}

namespace Ui {

// RmlUi in TSRE (task scripting 01): one for the process, used on the GUI
// thread only (RmlUi is not thread safe). RmlUi gets Qt's clock, log,
// clipboard and files, fonts drawn by Qt (RmlQtFontInterface.cpp), text
// translated by TSRE's catalogues, and the UI's sandboxed Lua state for its
// Lua plugin (documents' scripts and event handlers). Contexts are made by
// the views, each with its renderer's render interface.
//
// Lua runs only under a deadline: wrap calls that may run a document's
// scripts (loading a document, input, Context::Update) in a
// Script::State::Deadline on lua(). Keep nothing on the UI state's stack
// across them: RmlUi's plugin empties it before each handler.
class Runtime {
public:
    // RmlUi started with TSRE's UI folder (appdata/<version>/ui): the fonts
    // in its `fonts` folder loaded, those in `fonts/fallback` as fallback
    // faces, its Lua modules found by `require`.
    // False, nothing started, when RmlUi does not start.
    static bool start(const QString &folder);
    // Contexts are to be removed first.
    static void stop();
    // Null when not started.
    static Runtime *get();

    Script::State &lua();
    // A document's load runs its scripts and makes its event handlers (Lua)
    // between RmlUi parsing and styling it (C++), all under one deadline:
    // this much, not the call limit. The Impuls TFT's display (task maszyna
    // 08) took 76 ms to load on the test box (Release), 242 ms with its 700
    // diagram elements: past the 100 ms limit, its handlers made after that
    // failed and its touches did nothing.
    static constexpr int LoadMs = 1000;
    const QString &folder() const { return uiFolder; }
    // A font file for documents (its family, style and weight read from
    // it); a fallback face fills characters other faces lack. The only way a
    // font is loaded: font files open only in here (Files).
    bool loadFont(const QString &path, bool fallback = false);
    // Each family loaded without an italic face gets its upright faces
    // slanted as its italic (task scripting 16), as browsers make one:
    // RmlUi draws nothing for italic text without a face of that style.
    void slantItalics();
    // Whether documents may read the file (task scripting 02's file access,
    // the user's 2026-11-03): inside TSRE's UI folder, the game folder
    // (Game::root) or a folder a display's document was loaded from
    // (loadsFrom), either as written (cleaned: no `..`) or with symbolic
    // links followed. A link the user put inside the game folder is the
    // game's (task scripting 07: MaSzyna's dynamic/ linked into
    // TRAINS/TRAINSET, its textures/ as TEXTURES).
    bool reads(const QString &path) const;
    // A display's document TSRE loads: its game folder becomes readable
    // (::ShapeDisplays::roots), its own folder for one outside a game's (a
    // shared one's: assets/displays).
    void loadsFrom(const QString &document);
    // Where the pointer shape RmlUi asks for ("pointer", "text", "move" or
    // empty) goes: the view showing the documents.
    void setCursorHandler(std::function<void(const QString &)> handler);
    // TSRE_UI_MEMORY_LOG=<seconds> (task scripting 04): every so many
    // seconds a line of the UI's Lua: its bytes as TSRE counts them, its
    // main stack's depth, its registry's and globals' entries;
    // TSRE_UI_MEMORY_CENSUS adds what full collections leave and the
    // largest tables.
    static void logMemory();
    // After a frame's documents, outside any script: the UI's Lua collected
    // in full once it holds 16 MB (task scripting 04), a backstop under its
    // generational collector, a quarter of the state's 64 MB.
    static void collectIfGrown();
    // While it lives, RmlUi's errors and warnings are a display's document's
    // (its path): to its author's messages, each once (task scripting 02).
    class Reporting {
    public:
        explicit Reporting(const QString &document);
        ~Reporting();
        Reporting(const Reporting &) = delete;
        Reporting &operator=(const Reporting &) = delete;

    private:
        QString previous;
    };

    ~Runtime();

private:
    struct Interfaces;
    explicit Runtime(const QString &folder);

    // A font loadFont loaded: what slantItalics needs.
    struct LoadedFont {
        QString path;
        QString family;
        bool italic = false;
        int weight = 400;
        // Its slanted copy made (slantItalics).
        bool slanted = false;
    };

    QString uiFolder;
    QStringList readable;
    std::vector<LoadedFont> fonts;
    std::unique_ptr<Interfaces> interfaces;
    std::unique_ptr<Script::State> state;
};

}

#endif // UIRUNTIME_H
