/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/ui/UiDisplay.h>
#include <tsre/ui/UiDeviceStart.h>
#include <tsre/ui/UiRenderInterface.h>
#include <tsre/ui/UiRuntime.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/script/ScriptState.h>
#include <tsre/texture/TexLib.h>
#include <tsre/texture/Texture.h>
#include <tsre/Game.h>

#include <RmlUi/Core.h>
#include <QDebug>
#include <QElapsedTimer>

namespace Ui {

struct Display::Private {
    std::unique_ptr<RenderInterface> renderInterface = std::make_unique<RenderInterface>();
    Rml::Context *context = nullptr;
    Rml::ElementDocument *document = nullptr;
    std::string name;
    bool picturesPending = false;
    bool bottomRowFirst = false;
    unsigned int texture = 0;
};

namespace {
int nextDisplay = 0;
}

Display::Display(int width, int height) : d(new Private) {
    if (width < 1 || height < 1 || !Runtime::start(QString("appdata/") + Game::AppDataVersion + "/ui"))
        return;
    d->name = "display" + std::to_string(nextDisplay++);
    d->context = Rml::CreateContext(d->name, Rml::Vector2i(width, height), d->renderInterface.get());
}

Display::~Display() {
    // RmlUi lets go of the render interface before it goes: its document's
    // pictures (TexLib's, released through it) and its render manager.
    if (d->context != nullptr && Runtime::get() != nullptr) {
        Rml::RemoveContext(d->name);
        Rml::ReleaseTextures(d->renderInterface.get());
        Rml::ReleaseRenderManagers();
    }
}

Rml::Context *Display::context() const {
    return d->context;
}

bool Display::load(const QString &path) {
    if (d->context == nullptr)
        return false;
    Runtime::get()->loadsFrom(path);
    Script::State::Deadline deadline(Runtime::get()->lua(), Runtime::LoadMs);
    // TSRE's templates (task scripting 08) before the first document.
    Templates::load(d->context);
    Rml::ElementDocument *document = d->context->LoadDocument(path.toStdString());
    if (document == nullptr) {
        qWarning().noquote() << "[ui] the display's document did not load:" << path;
        return false;
    }
    document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    d->document = document;
    return true;
}

Rml::ElementDocument *Display::document() const {
    return d->document;
}

bool Display::picturesPending() const {
    return d->picturesPending;
}

void Display::update() {
    if (d->context == nullptr)
        return;
    Script::State::Deadline deadline(Runtime::get()->lua());
    d->context->Update();
}

void Display::setBottomRowFirst(bool bottomFirst) {
    d->bottomRowFirst = bottomFirst;
}

UiDrawList &Display::render() {
    if (d->context != nullptr) {
        const Rml::Vector2i size = d->context->GetDimensions();
        d->renderInterface->beginFrame(size.x, size.y);
        d->renderInterface->list().bottomRowFirst = d->bottomRowFirst;
        d->context->Render();
        d->renderInterface->resolveViews();
    }
    return d->renderInterface->list();
}

RenderInterface *Display::counts() const {
    return d->renderInterface.get();
}

void Display::resetCounts() {
    d->renderInterface->resetCounts();
}

unsigned int Display::draw(Renderer &renderer) {
    if (d->context == nullptr)
        return 0;
    QElapsedTimer timer;
    timer.start();
    UiDrawList &list = render();
    renderMs = double(timer.nsecsElapsed()) * 1e-6;
    // Its pictures drawn this time not yet uploaded before the draw (the
    // renderers upload loaded ones as they draw, QRhi within a budget):
    // maybe left out. A hidden one (an app while its device starts, task
    // scripting 08) is not uploaded and does not count.
    d->picturesPending = false;
    for (const UiDrawList::Draw &draw : list.draws) {
        const auto library = list.libraryTextures.find(draw.texture);
        if (library == list.libraryTextures.end())
            continue;
        const auto found = TexLib::mtex.find(library->second);
        if (found == TexLib::mtex.end() || found->second == nullptr || !found->second->glLoaded) {
            d->picturesPending = true;
            break;
        }
    }
    timer.restart();
    d->texture = renderer.drawUiTexture(list, d->texture);
    glMs = double(timer.nsecsElapsed()) * 1e-6;
    return d->texture;
}

unsigned int Display::texture() const {
    return d->texture;
}

void Display::setViews(std::function<unsigned int(const QString &name)> views) {
    d->renderInterface->setViews(std::move(views));
}

QStringList Display::viewNames() const {
    return d->renderInterface->viewNames();
}

void Display::release(Renderer &renderer) {
    if (d->texture != 0)
        renderer.releaseUiTexture(d->texture);
    d->texture = 0;
}

}
