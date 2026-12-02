/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */
#ifndef CHARACTERS_CAST_H
#define CHARACTERS_CAST_H

#include <deque>
#include <map>
#include <memory>
#include <vector>
#include <tsre/sim/SimulationCharacters.h>

class RenderQueue;
class TextObj;

namespace Characters {

class Character;

// The run's player characters (task characters 02 step 5), on the main
// thread: made by Walk, kept for the run (Fly leaves one where it stands,
// Walk goes back to it), let go of when the run ends (stopped, reset,
// another started, the route left). One for now; task 04 makes this the
// renderer's half of the simulation's characters (switching between them).
// The player's character is the one the camera rides (walking); none while
// flying.
class Cast {
public:
    static Cast &instance();

    int count() const { return int(characters.size()); }
    Character *at(int index) const { return characters[size_t(index)].get(); }
    // The player's own character in a slot (task characters 04: one a
    // player now, slot 0), null none.
    Character *own(int slot = 0) const;
    // The run they are of (SimulationController::shownRun()).
    unsigned int run() const { return ofRun; }
    // A new character of a run (the others let go of when of another).
    Character *add(unsigned int run);
    // The player's: walking (its keys and the camera's look), or none.
    Character *player() const { return playing; }
    void setPlayer(Character *character);
    // Each frame before the camera: every character (the player's as the
    // camera looks; one left, as it stands), drawn in the camera's tile's
    // space.
    void update(float seconds, float yaw, float pitch, const int *cameraTile, const float *cameraAt);
    void push(RenderQueue &queue);
    // All let go of (their shapes' states: before the shapes go).
    void clear();

    // Other players' characters (task server 07), shown as the frames
    // have them, ShowBehind seconds behind (between the two states around
    // that time), their names over them within NameReach (greyed while
    // nobody moves one). Each frame with the run's (run: its id).
    static constexpr double ShowBehind = 0.1;
    static constexpr float NameReach = 30.0f;
    void showOthers(unsigned int run, float seconds, float yaw, const int *cameraTile, const float *cameraAt);
    int othersShown() const { return int(others.size()); }
    std::vector<const Character *> shownOthers() const;
    // Another player's character by the keeper's id, null none.
    const Character *other(int id) const;

private:
    std::vector<std::unique_ptr<Character>> characters;
    Character *playing = nullptr;
    unsigned int ofRun = 0;
    struct Other {
        std::unique_ptr<Character> character;
        std::unique_ptr<TextObj> name;
        bool controlled = true;
        QString owner;
    };
    std::map<int, Other> others;
    // The frames' characters lately: their time on this view's clock.
    struct Seen {
        long long ns = 0;
        std::shared_ptr<const std::vector<Sim::CharacterState>> list;
    };
    std::deque<Seen> seen;
    unsigned int othersRun = 0;
    float cameraYaw = 0.0f;
    int cameraTileNow[2] = {0, 0};
    float cameraAt[3] = {0.0f, 0.0f, 0.0f};
    void clearOthers();
};

}

#endif
