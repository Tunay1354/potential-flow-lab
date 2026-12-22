// scene_model.h — the list of elements of the open scene, changed ONLY through commands (port of 1.x
// model/scene_model.py + model/preview.py, V2-14). No Qt here.
//
// Every change (add, edit, delete, hide, move, clear, load) is a command with do / undo, so every change can be
// undone. Elements are never changed in place: a command replaces an element by a new one, which makes undo exact.
// Listeners are called after every change with the row that should be selected afterwards (−1: none; nullopt: keep the
// selection). Commands that say so (the steps of one drag) merge into ONE undo step.
#pragma once

#include "physics/validation.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace flowy::model {

using physics::Element;
using physics::Scene;

using Focus = std::optional<int>;                 // the row to select after a change (−1: none; nullopt: keep)

class Command {
public:
    Command();
    virtual ~Command() = default;
    virtual Focus apply(Scene &elements) = 0;    // (do)
    virtual Focus revert(Scene &elements) = 0;   // (undo)
    virtual bool merge(const Command &) { return false; }   // absorb a later command (already applied)
    std::string text;
    long id;
};

class SceneModel {
public:
    explicit SceneModel(Scene elements = {}, size_t undoLimit = 200);
    const Scene &elements() const { return elements_; }

    using Listener = std::function<void(Focus)>;
    void subscribe(Listener fn) { listeners_.push_back(std::move(fn)); }

    Focus push(std::unique_ptr<Command> cmd);
    void undo();
    void redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    std::string undoText() const { return undo_.empty() ? std::string() : undo_.back()->text; }
    std::string redoText() const { return redo_.empty() ? std::string() : redo_.back()->text; }
    std::optional<long> topId() const {          // the last undo step's id (the tour: how things were at a step)
        return undo_.empty() ? std::nullopt : std::optional<long>(undo_.back()->id);
    }

    // saved / modified (the File menu, the SHEET pill)
    void markModified();                         // unsaved whatever the history says
    void markClean();                            // as just saved
    bool isModified() const;

    // the commands
    Focus add(const Element &e, std::optional<int> row = std::nullopt, const std::string &text = {});
    Focus remove(int row);
    // replace row by `e` (edit, move); nothing (nullopt, no undo step) if it is the same; `mergeKey`: steps with the
    // same key and row merge into one undo step (a drag)
    Focus replace(int row, const Element &e, const std::string &text = {}, const std::string &mergeKey = {});
    Focus setEnabled(int row, bool enabled);
    Focus duplicate(int row, physics::cplx offset = {0.5, 0.5});
    Focus clear();                               // nullopt if there was nothing
    Focus load(const Scene &elements, const std::string &text = "Load scene");
    void reset(const Scene &elements);           // a new document: new elements, no history, not modified

private:
    void check(int row) const;
    void notify(Focus f);
    Scene elements_;
    std::vector<std::unique_ptr<Command>> undo_, redo_;
    size_t limit_;
    std::vector<Listener> listeners_;
    std::optional<long> cleanId_;                // the top command's id when last saved (nullopt: none; −1: never)
};

std::string lowerName(const Element &e);         // "source / sink", "sink", "wall" … (the undo texts)
std::string elementTitle(const Element &e);      // "Source", "Sink", "Wall", "Uniform flow" …
// what an element moved by `offset` is (sources … by their position, a wall by its point)
Element translated(const Element &e, physics::cplx offset);

// what a change WOULD do (the Add / Edit dialog): the scene with row replaced by `e` (row nullopt: `e` added at the
// end), and the problems to show — every one about the changed element, and every other one the scene does not
// have yet (adding a wall puts a source "behind the wall")
std::pair<Scene, std::vector<physics::SceneIssue>> previewChange(const Scene &elements, const Element &e,
                                                                 std::optional<int> row);

}  // namespace flowy::model
