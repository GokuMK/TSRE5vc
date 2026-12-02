/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <explore/ExploreMenu.h>
#include <explore/ExploreMultiplayer.h>
#include <explore/ExplorePanel.h>
#include <tsre/Game.h>
#include <tsre/script/ScriptState.h>
#include <tsre/ui/UiRuntime.h>
#include <tsre/ui/UiScreen.h>

#include <RmlUi/Core.h>
#include <QDebug>
#include <QTimer>

namespace Explore {

namespace {

// An RmlUi event handled by a function.
class Listener : public Rml::EventListener {
public:
    explicit Listener(std::function<void(Rml::Event &)> handler) : handler(std::move(handler)) {}
    void ProcessEvent(Rml::Event &event) override { handler(event); }

private:
    std::function<void(Rml::Event &)> handler;
};

int keyOf(const Rml::Event &event) {
    return event.GetParameter<int>("key_identifier", 0);
}

// Whether `element` is `ancestor` or inside it.
bool inside(Rml::Element *element, Rml::Element *ancestor) {
    for (Rml::Element *e = element; e != nullptr; e = e->GetParentNode())
        if (e == ancestor)
            return true;
    return false;
}

}

struct Menu::Data {
    explicit Data(RouteEditorGLWidget &view) : view(view) {}
    RouteEditorGLWidget &view;
    QString root;
    QString route;
    std::function<void(const RunChoice &)> start;
    Multiplayer::Handlers multiplayerHandlers;
    Rml::ElementDocument *document = nullptr;
    // The Explore window, the Multiplayer window (task explore 08), and
    // the one the page shows (null on the main page).
    Rml::Element *window = nullptr;
    Rml::Element *mpWindow = nullptr;
    Rml::Element *shownWindow = nullptr;
    std::unique_ptr<Panel> panel;
    std::unique_ptr<Multiplayer> multiplayer;
    std::vector<std::unique_ptr<Listener>> listeners;
    // Each listener with what it listens on, to be removed.
    struct Attached {
        Rml::Element *element;
        Rml::EventId event;
        Listener *listener;
        bool capture;
    };
    std::vector<Attached> attached;
    // The keys go into the window once its entry is made (the model's
    // elements come with the next update).
    bool enterPending = false;
    int enterTries = 0;
    // The keys sent back to the menu (Esc, Left, "< Main menu"); the window
    // hidden then while it is over the menu.
    bool aside = false;

    // `capture`: before the element the event is for (a text field stops
    // every key it is given).
    void listen(Rml::Element *element, Rml::EventId event, std::function<void(Rml::Event &)> handler,
                bool capture = false) {
        if (element == nullptr)
            return;
        listeners.push_back(std::make_unique<Listener>(std::move(handler)));
        element->AddEventListener(event, listeners.back().get(), capture);
        attached.push_back({element, event, listeners.back().get(), capture});
    }
    Rml::Element *item(const char *id) const {
        return document != nullptr ? document->GetElementById(id) : nullptr;
    }
    // The window's left (its style's, hidden too) left of the menu's
    // right: explore.rcss puts it over the menu on a narrow view (both
    // windows alike).
    bool covers() const {
        Rml::Element *items = item("items");
        if (window == nullptr || items == nullptr)
            return false;
        const Rml::Style::LengthPercentageAuto left = window->GetComputedValues().left();
        if (left.type != Rml::Style::LengthPercentageAuto::Length)
            return false;
        return left.value < items->GetAbsoluteLeft() + items->GetBox().GetSize(Rml::BoxArea::Border).x;
    }
};

Menu::Menu(Ui::Screen &screen, RouteEditorGLWidget &view, const QString &root, const QString &route,
           std::function<void(const RunChoice &)> start, std::function<void()> exit,
           Multiplayer::Handlers multiplayer)
    : screen(screen), d(new Data(view)), exitHandler(std::move(exit)) {
    d->root = root;
    d->route = route;
    d->start = std::move(start);
    d->multiplayerHandlers = std::move(multiplayer);
}

Menu::~Menu() {
    for (const Data::Attached &a : d->attached)
        a.element->RemoveEventListener(a.event, a.listener, a.capture);
    if (d->document != nullptr)
        d->document->Close();
    // The document goes at the context's next update; its models after it.
    if ((d->panel || d->multiplayer) && screen.context() != nullptr)
        screen.context()->Update();
    d->panel.reset();
    d->multiplayer.reset();
}

Panel *Menu::panel() const {
    return d->panel.get();
}

Multiplayer *Menu::multiplayer() const {
    return d->multiplayer.get();
}

bool Menu::load() {
    Rml::Context *context = screen.context();
    Ui::Runtime *runtime = Ui::Runtime::get();
    if (context == nullptr || runtime == nullptr)
        return false;
    // The model first: the document binds it as it loads.
    d->panel = std::make_unique<Panel>(*context, d->root, d->route, [this](const RunChoice &choice) {
        // After RmlUi's event: the run hides this document.
        QTimer::singleShot(0, [start = d->start, choice] {
            if (start)
                start(choice);
        });
    });
    if (!d->panel->usable()) {
        qWarning().noquote() << "[explore] the Explore window's data model could not be made";
        return false;
    }
    // The Multiplayer window's (task explore 08): a run it chooses goes the
    // same way.
    Multiplayer::Handlers handlers = d->multiplayerHandlers;
    handlers.start = [start = d->start](const RunChoice &choice) {
        if (start)
            start(choice);
    };
    d->multiplayer = std::make_unique<Multiplayer>(*context, d->view, handlers);
    if (!d->multiplayer->usable()) {
        qWarning().noquote() << "[explore] the Multiplayer window's data model could not be made";
        return false;
    }
    const QString folder = runtime->folder();
    {
        Script::State::Deadline deadline(runtime->lua());
        d->document = context->LoadDocument((folder + "/explore-menu.rml").toStdString());
        // Styled before it is shown: its first control is focused only when
        // the keys can reach it (tab-index computed).
        context->Update();
    }
    if (d->document == nullptr) {
        qWarning().noquote() << "[explore] the menu's document did not load:" << folder;
        return false;
    }
    d->panel->setDocument(d->document);
    d->multiplayer->setDocument(d->document);
    d->window = d->document->GetElementById("explore-window");
    d->mpWindow = d->document->GetElementById("multiplayer-window");
    if (Rml::Element *version = d->item("version"))
        version->SetInnerRML(Rml::StringUtilities::EncodeRml(
                QString("%1 %2").arg(Game::AppName, Game::AppVersion).toStdString()));

    // The mouse over a menu item chooses it, as the keys do: one item lit.
    Rml::ElementList buttons;
    if (Rml::Element *items = d->item("items"))
        items->GetElementsByTagName(buttons, "button");
    for (Rml::Element *button : buttons)
        d->listen(button, Rml::EventId::Mouseover, [button](Rml::Event &) {
            if (button->IsClassSet("later"))
                return;
            button->Focus(true);
        });
    d->listen(d->item("explore"), Rml::EventId::Click, [this](Rml::Event &) {
        open(Page::Explore);
    });
    d->listen(d->item("multiplayer"), Rml::EventId::Click, [this](Rml::Event &) {
        open(Page::Multiplayer);
    });
    d->listen(d->item("exit"), Rml::EventId::Click, [this](Rml::Event &) {
        // After RmlUi's event: quitting may close the window under it.
        QTimer::singleShot(0, [exit = exitHandler] {
            if (exit)
                exit();
        });
    });
    // The keys between the menu and its window: Right on the marked item
    // in; Esc in the window back to it (a picker closed first; a run's page
    // back to the route page first, task explore 05). Esc on the menu stays
    // (the screen would hide the document), but hides a window over the
    // menu (no route took the keys into it). In the capture phase: a text
    // field (a filter) would stop Esc and Down itself.
    d->listen(d->document, Rml::EventId::Keydown, [this](Rml::Event &event) {
        Rml::Element *focus = screen.context() != nullptr ? screen.context()->GetFocusElement() : nullptr;
        // The window open: the Explore window's or the Multiplayer
        // window's (task explore 08), their models' keys alike.
        const bool mp = current == Page::Multiplayer;
        Rml::Element *window = mp ? d->mpWindow : d->window;
        const bool inWindow = window != nullptr && inside(focus, window);
        const int key = keyOf(event);
        const bool picking = mp ? d->multiplayer && d->multiplayer->picking() : d->panel && d->panel->picking();
        if (key == Rml::Input::KI_ESCAPE) {
            event.StopPropagation();
            if (picking) {
                if (mp)
                    d->multiplayer->closePicker();
                else
                    d->panel->closePicker();
            } else if (inWindow && !mp && d->panel && d->panel->back()) {
                return;
            } else if (inWindow || (window != nullptr && window->IsClassSet("shown") && d->covers())) {
                toMenu();
            }
            return;
        }
        // A list's first row and its filter (task explore 05), the
        // Multiplayer window's form; the page's text scrolled by Page Up
        // and Page Down.
        if ((key == Rml::Input::KI_UP || key == Rml::Input::KI_DOWN) && inWindow && !picking) {
            const bool down = key == Rml::Input::KI_DOWN;
            if (mp ? d->multiplayer && d->multiplayer->moveUpDown(focus, down)
                   : d->panel && d->panel->moveUpDown(focus, down)) {
                event.StopPropagation();
                return;
            }
        }
        if ((key == Rml::Input::KI_PRIOR || key == Rml::Input::KI_NEXT) && inWindow && !mp && d->panel
                && !picking && d->panel->scrollDetails(key == Rml::Input::KI_NEXT)) {
            event.StopPropagation();
            return;
        }
        if (key == Rml::Input::KI_RIGHT && focus != nullptr
                && (focus->GetId() == "explore" || focus->GetId() == "multiplayer")) {
            event.StopPropagation();
            open(focus->GetId() == "explore" ? Page::Explore : Page::Multiplayer);
            return;
        }
        // Across the window's columns (RmlUi's arrows stay in a list); none
        // while a picker is open.
        if ((key == Rml::Input::KI_LEFT || key == Rml::Input::KI_RIGHT) && inWindow) {
            const bool right = key == Rml::Input::KI_RIGHT;
            if (picking || (mp ? d->multiplayer && d->multiplayer->moveAcross(focus, right)
                               : d->panel && d->panel->moveAcross(focus, right))) {
                event.StopPropagation();
            } else if (!right && (inside(focus, d->item("routes")) || inside(focus, d->item("mp-servers"))
                                  || inside(focus, d->item("mp-trains")) || (focus != nullptr && focus->GetId() == "mp-add"))) {
                // The first column's Left: the menu's item (their nav-left),
                // the window hidden when it is over the menu.
                event.StopPropagation();
                toMenu();
            }
        }
    }, true);
    // The routes' "< Main menu", shown when the window is over the menu;
    // the servers' (task explore 08).
    d->listen(d->item("to-menu"), Rml::EventId::Click, [this](Rml::Event &) {
        toMenu();
    });
    d->listen(d->item("mp-to-menu"), Rml::EventId::Click, [this](Rml::Event &) {
        toMenu();
    });
    return true;
}

void Menu::frame() {
    if (failed)
        return;
    if (!loaded) {
        loaded = true;
        if (!load()) {
            failed = true;
            return;
        }
        if (current == Page::Explore)
            open(Page::Explore);
    }
    d->panel->frame();
    d->multiplayer->frame();
    if (showing && !d->document->IsVisible())
        screen.showMenu(d->document);
    placeWindow();
    if (d->enterPending)
        enterWindow();
}

void Menu::placeWindow() {
    if (d->window == nullptr)
        return;
    // Over the menu while the keys were sent to it: hidden; beside it (a
    // view made wider): shown again. The menu's items under a shown window
    // hidden (they showed through its background). One window at a time.
    const bool covers = d->covers();
    const bool show = current != Page::Main && (!d->aside || !covers);
    for (Rml::Element *window : {d->window, d->mpWindow}) {
        if (window == nullptr)
            continue;
        const bool on = show && window == (current == Page::Multiplayer ? d->mpWindow : d->window);
        if (window->IsClassSet("shown") != on)
            window->SetClass("shown", on);
    }
    if (Rml::Element *items = d->item("items"))
        if (items->IsClassSet("under") != (show && covers))
            items->SetClass("under", show && covers);
}

void Menu::toMenu() {
    d->aside = true;
    // Not taken back by a focus the window asked for before.
    if (d->multiplayer)
        d->multiplayer->cancelFocus();
    // The items shown before the keys go to them.
    placeWindow();
    if (Rml::Element *item = d->item(current == Page::Multiplayer ? "multiplayer" : "explore"))
        item->Focus(true);
}

void Menu::open(Page page) {
    current = page;
    if (!loaded || failed)
        return;
    const bool window = page != Page::Main;
    d->aside = false;
    if (page == Page::Explore)
        d->panel->open();
    if (page == Page::Multiplayer)
        d->multiplayer->open();
    if (Rml::Element *explore = d->item("explore"))
        explore->SetClass("current", page == Page::Explore);
    if (Rml::Element *multiplayer = d->item("multiplayer"))
        multiplayer->SetClass("current", page == Page::Multiplayer);
    placeWindow();
    if (showing && !d->document->IsVisible())
        screen.showMenu(d->document);
    if (window) {
        d->enterPending = true;
        d->enterTries = 0;
        enterWindow();
    } else if (Rml::Element *explore = d->item("explore")) {
        d->enterPending = false;
        explore->Focus(true);
    }
}

void Menu::enterWindow() {
    Rml::Element *entry = current == Page::Multiplayer ? (d->multiplayer ? d->multiplayer->entry() : nullptr)
                                                       : d->panel ? d->panel->entry() : nullptr;
    if (entry != nullptr) {
        entry->Focus(true);
        d->enterPending = false;
    } else if (++d->enterTries > 5) {
        // No route to go to: the item keeps the keys.
        d->enterPending = false;
    }
}

void Menu::setShown(bool shown) {
    showing = shown;
    if (!loaded || failed)
        return;
    if (!shown && d->document->IsVisible())
        d->document->Hide();
    if (shown) {
        screen.showMenu(d->document);
        // Back from a run: in the window it was in.
        open(current);
    }
}

bool Menu::click(const QString &id) {
    if (!loaded || failed)
        return false;
    Rml::Element *element = d->document->GetElementById(id.toStdString());
    if (element == nullptr)
        return false;
    // Focused first, as a mouse click focuses it (a text field).
    element->Focus();
    element->Click();
    return true;
}

bool Menu::covering() const {
    return loaded && !failed && d->covers();
}

bool Menu::windowShown() const {
    Rml::Element *window = current == Page::Multiplayer ? d->mpWindow : d->window;
    return loaded && !failed && window != nullptr && window->IsClassSet("shown");
}

QRectF Menu::box(const QString &id) const {
    Rml::Context *context = screen.context();
    if (!loaded || failed || context == nullptr)
        return QRectF();
    const float dp = context->GetDensityIndependentPixelRatio() > 0.0f ? context->GetDensityIndependentPixelRatio() : 1.0f;
    if (id.isEmpty())
        return QRectF(0.0, 0.0, context->GetDimensions().x / dp, context->GetDimensions().y / dp);
    Rml::Element *element = d->document->GetElementById(id.toStdString());
    if (element == nullptr)
        return QRectF();
    const Rml::Vector2f size = element->GetBox().GetSize(Rml::BoxArea::Border);
    return QRectF(element->GetAbsoluteLeft() / dp, element->GetAbsoluteTop() / dp, size.x / dp, size.y / dp);
}

bool Menu::shows(const QString &id) const {
    if (!loaded || failed)
        return false;
    Rml::Element *element = d->document->GetElementById(id.toStdString());
    return element != nullptr && element->IsVisible(true);
}

QString Menu::focused() const {
    Rml::Context *context = screen.context();
    Rml::Element *focus = context != nullptr ? context->GetFocusElement() : nullptr;
    if (focus == nullptr)
        return QString();
    if (!focus->GetId().empty())
        return QString::fromStdString(focus->GetId());
    for (Rml::Element *e = focus->GetParentNode(); e != nullptr; e = e->GetParentNode())
        if (!e->GetId().empty())
            return QString::fromStdString(e->GetId()) + ":item";
    return QString();
}

}
