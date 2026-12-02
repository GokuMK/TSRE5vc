/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */
#include "Cast.h"

#include <tsre/characters/Character.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/humans/StationPeople.h>
#include <tsre/ogl/TextObj.h>
#include <tsre/renderer/RenderQueue.h>
#include <tsre/sim/SimulationController.h>
#include <tsre/sim/SimulationFrame.h>
#include <algorithm>
#include <cmath>

namespace Characters {

Cast &Cast::instance() {
    static Cast cast;
    return cast;
}

Character *Cast::add(unsigned int run) {
    if (run != ofRun)
        clear();
    ofRun = run;
    characters.push_back(std::make_unique<Character>());
    return characters.back().get();
}

Character *Cast::own(int slot) const {
    for (const std::unique_ptr<Character> &character : characters)
        if (character->slot() == slot)
            return character.get();
    return nullptr;
}

void Cast::setPlayer(Character *character) {
    if (playing == character)
        return;
    if (playing != nullptr)
        playing->setControlled(false);
    playing = character;
    if (playing != nullptr)
        playing->setControlled(true);
}

void Cast::update(float seconds, float yaw, float pitch, const int *cameraTile, const float *cameraAt) {
    for (const std::unique_ptr<Character> &character : characters)
        character->update(seconds, yaw, pitch, cameraTile, cameraAt);
}

void Cast::push(RenderQueue &queue) {
    for (const std::unique_ptr<Character> &character : characters)
        character->push(queue);
    for (auto &[id, other] : others) {
        other.character->push(queue);
        float at[3];
        if (other.name == nullptr || !other.character->nameAt(at)
                || std::hypot(at[0] - cameraAt[0], at[2] - cameraAt[2]) > NameReach)
            continue;
        queue.pushTransform();
        Mat4::translate(queue.transform(), queue.transform(), at[0], at[1], at[2]);
        other.name->pushRenderItem(queue, cameraYaw);
        queue.popTransform();
    }
}

void Cast::clear() {
    playing = nullptr;
    characters.clear();
    clearOthers();
}

void Cast::clearOthers() {
    others.clear();
    seen.clear();
}

std::vector<const Character *> Cast::shownOthers() const {
    std::vector<const Character *> list;
    for (const auto &[id, other] : others)
        list.push_back(other.character.get());
    return list;
}

const Character *Cast::other(int id) const {
    const auto found = others.find(id);
    return found != others.end() ? found->second.character.get() : nullptr;
}

namespace {

// A state between two, `k` of the way (the same car or both on the ground;
// else the first).
Sim::CharacterState between(const Sim::CharacterState &a, const Sim::CharacterState &b, float k) {
    Sim::CharacterState s = a;
    if (a.place.inTrain() != b.place.inTrain() || a.place.car != b.place.car)
        return s;
    if (a.place.inTrain()) {
        for (int i = 0; i < 3; ++i)
            s.place.inCar[i] = a.place.inCar[i] + (b.place.inCar[i] - a.place.inCar[i]) * k;
    } else {
        for (int i = 0; i < 3; i += 2) {
            const int t = i == 0 ? 0 : 1;
            const double from = double(a.place.tile[t]) * 2048.0 + double(a.place.feet[i]);
            const double to = double(b.place.tile[t]) * 2048.0 + double(b.place.feet[i]);
            s.place.feet[i] = float(from + (to - from) * double(k) - double(a.place.tile[t]) * 2048.0);
        }
        s.place.feet[1] = a.place.feet[1] + (b.place.feet[1] - a.place.feet[1]) * k;
    }
    s.heading = a.heading + std::remainder(b.heading - a.heading, 2.0f * float(M_PI)) * k;
    return s;
}

}

void Cast::showOthers(unsigned int run, float seconds, float yaw, const int *cameraTile, const float *cameraAt) {
    cameraYaw = yaw;
    std::copy(cameraTile, cameraTile + 2, cameraTileNow);
    std::copy(cameraAt, cameraAt + 3, this->cameraAt);
    Sim::SimulationController *simulation = Sim::SimulationController::instance();
    const std::shared_ptr<const Sim::SimulationFrame> frame = simulation != nullptr ? simulation->viewFrame() : nullptr;
    if (run != othersRun) {
        clearOthers();
        othersRun = run;
    }
    if (!frame || frame->characters == nullptr) {
        clearOthers();
        return;
    }
    // The frames' characters as they come, a couple of seconds of them.
    if (seen.empty() || seen.back().list != frame->characters)
        seen.push_back({frame->publishedNs, frame->characters});
    const long long now = Sim::SteadyNs();
    while (seen.size() > 2 && seen[1].ns < now - 2000000000LL)
        seen.pop_front();
    // The states ShowBehind ago: the last at or before it, the next after.
    const long long showNs = now - (long long)(ShowBehind * 1e9);
    size_t a = 0;
    for (size_t i = 0; i < seen.size(); ++i)
        if (seen[i].ns <= showNs)
            a = i;
    const Seen &first = seen[a];
    const Seen *second = a + 1 < seen.size() ? &seen[a + 1] : nullptr;
    const float k = second != nullptr && second->ns > first.ns
            ? float(std::clamp(double(showNs - first.ns) / double(second->ns - first.ns), 0.0, 1.0)) : 0.0f;
    const QString player = simulation->player();
    std::map<int, bool> present;
    for (const Sim::CharacterState &state : *first.list) {
        if (state.owner == player || !state.placed)
            continue;
        present[state.id] = true;
        const Sim::CharacterState *next = nullptr;
        if (second != nullptr)
            for (const Sim::CharacterState &other : *second->list)
                if (other.id == state.id)
                    next = &other;
        const Sim::CharacterState shown = next != nullptr ? between(state, *next, k) : state;
        Other &o = others[state.id];
        if (o.character == nullptr) {
            o.character = std::make_unique<Character>();
            o.owner = state.owner;
        }
        o.character->show(shown, std::max(0.0, double(showNs - first.ns) * 1e-9));
        o.character->updateShown(seconds, cameraTile, cameraAt);
        // Its name, greyed while nobody moves it.
        if (o.name == nullptr || o.controlled != state.controlled) {
            // On a darker half-transparent box (the user, 2026-12-02),
            // painted at four times the size.
            o.name = std::make_unique<TextObj>(state.owner, 8, 0.1f, 4);
            if (state.controlled)
                o.name->setColor(255, 255, 255);
            else
                o.name->setColor(150, 150, 150);
            o.name->setBackground(QColor(0, 0, 0, 140));
            o.controlled = state.controlled;
        }
    }
    for (auto it = others.begin(); it != others.end();)
        it = present.count(it->first) != 0 ? std::next(it) : others.erase(it);
    // Their seats taken for the station's people (by car id in this view's
    // frame).
    std::vector<std::array<int, 3>> seats;
    for (const Sim::CharacterState &state : *first.list) {
        int train = -1, car = -1;
        if (state.owner != player && state.placed && state.seat >= 0 && state.place.inTrain()
                && Sim::FindCar(*frame, state.place.car, train, car, state.place.train))
            seats.push_back({train, car, state.seat});
    }
    Humans::StationPeople::instance().setOtherSeats(seats);
}

}
