#include "model/scene_model.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <stdexcept>

namespace flowy::model {

namespace {

std::atomic<long> nextId{1};

std::string lower(std::string s) {
    for (char &c : s)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

Focus clampFocus(int row, const Scene &els) {
    if (els.empty())
        return std::nullopt;
    return std::min(row, int(els.size()) - 1);
}

class AddElement : public Command {
public:
    AddElement(Element e, std::optional<int> row, std::string t) : element_(e), row_(row) {
        text = t.empty() ? "Add " + lower(e.info().name) : t;
    }
    Focus apply(Scene &els) override {
        if (!row_ || *row_ > int(els.size()) || *row_ < 0)
            row_ = int(els.size());
        els.insert(els.begin() + *row_, element_);
        return *row_;
    }
    Focus revert(Scene &els) override {
        els.erase(els.begin() + *row_);
        return clampFocus(*row_, els);
    }

private:
    Element element_;
    std::optional<int> row_;
};

class RemoveElement : public Command {
public:
    RemoveElement(int row, std::string t) : row_(row), given_(std::move(t)) {}
    Focus apply(Scene &els) override {
        element_ = els[size_t(row_)];
        els.erase(els.begin() + row_);
        text = given_.empty() ? "Delete " + lower(element_.info().name) : given_;
        return clampFocus(row_, els);
    }
    Focus revert(Scene &els) override {
        els.insert(els.begin() + row_, element_);
        return row_;
    }

private:
    int row_;
    Element element_;
    std::string given_;
};

class ReplaceElement : public Command {
public:
    ReplaceElement(int row, Element e, std::string t, std::string key)
        : row_(row), new_(e), mergeKey_(std::move(key)) {
        text = t.empty() ? "Edit " + lower(e.info().name) : t;
    }
    Focus apply(Scene &els) override {
        old_ = els[size_t(row_)];
        els[size_t(row_)] = new_;
        return row_;
    }
    Focus revert(Scene &els) override {
        els[size_t(row_)] = old_;
        return row_;
    }
    bool merge(const Command &other) override {
        const auto *o = dynamic_cast<const ReplaceElement *>(&other);
        if (mergeKey_.empty() || !o || o->mergeKey_ != mergeKey_ || o->row_ != row_)
            return false;
        new_ = o->new_;                         // keep our old, take their new
        return true;
    }

private:
    int row_;
    Element new_, old_;
    std::string mergeKey_;
};

class ReplaceAll : public Command {
public:
    ReplaceAll(Scene e, std::string t) : new_(std::move(e)) { text = std::move(t); }
    Focus apply(Scene &els) override {
        old_ = els;
        els = new_;
        return -1;                               // a whole new scene: nothing selected
    }
    Focus revert(Scene &els) override {
        els = old_;
        return -1;
    }

private:
    Scene new_, old_;
};

}  // namespace

Command::Command() : id(nextId++) {}

SceneModel::SceneModel(Scene elements, size_t undoLimit) : elements_(std::move(elements)), limit_(undoLimit) {
    markClean();
}

void SceneModel::notify(Focus f) {
    for (const Listener &fn : std::vector<Listener>(listeners_))
        fn(f);
}

Focus SceneModel::push(std::unique_ptr<Command> cmd) {
    const Focus focus = cmd->apply(elements_);
    if (!undo_.empty() && undo_.back()->merge(*cmd)) {
        undo_.back()->id = nextId++;             // a merged step differs from any saved state
    } else {
        undo_.push_back(std::move(cmd));
        if (undo_.size() > limit_)
            undo_.erase(undo_.begin());
    }
    redo_.clear();
    notify(focus);
    return focus;
}

void SceneModel::undo() {
    if (undo_.empty())
        return;
    std::unique_ptr<Command> cmd = std::move(undo_.back());
    undo_.pop_back();
    const Focus focus = cmd->revert(elements_);
    redo_.push_back(std::move(cmd));
    notify(focus);
}

void SceneModel::redo() {
    if (redo_.empty())
        return;
    std::unique_ptr<Command> cmd = std::move(redo_.back());
    redo_.pop_back();
    const Focus focus = cmd->apply(elements_);
    undo_.push_back(std::move(cmd));
    notify(focus);
}

void SceneModel::markModified() { cleanId_ = -1; }

void SceneModel::markClean() {
    cleanId_ = undo_.empty() ? std::nullopt : std::optional<long>(undo_.back()->id);
}

bool SceneModel::isModified() const {
    const std::optional<long> top = undo_.empty() ? std::nullopt : std::optional<long>(undo_.back()->id);
    return top != cleanId_;
}

void SceneModel::check(int row) const {
    if (row < 0 || row >= int(elements_.size()))
        throw std::out_of_range("No element at index " + std::to_string(row));
}

Focus SceneModel::add(const Element &e, std::optional<int> row, const std::string &text) {
    return push(std::make_unique<AddElement>(e, row, text));
}

Focus SceneModel::remove(int row) {
    check(row);
    return push(std::make_unique<RemoveElement>(row, std::string()));
}

Focus SceneModel::replace(int row, const Element &e, const std::string &text, const std::string &mergeKey) {
    check(row);
    if (e == elements_[size_t(row)])
        return std::nullopt;                     // nothing changed: no undo step
    return push(std::make_unique<ReplaceElement>(row, e, text, mergeKey));
}

Focus SceneModel::setEnabled(int row, bool enabled) {
    check(row);
    const Element &el = elements_[size_t(row)];
    if (el.enabled == enabled)
        return std::nullopt;
    Element changed = el;
    changed.enabled = enabled;
    return push(std::make_unique<ReplaceElement>(row, changed, (enabled ? "Show " : "Hide ") + lower(el.info().name),
                                                 std::string()));
}

Focus SceneModel::duplicate(int row, physics::cplx offset) {
    check(row);
    const Element &el = elements_[size_t(row)];
    return push(std::make_unique<AddElement>(translated(el, offset), row + 1, "Duplicate " + lower(el.info().name)));
}

Focus SceneModel::clear() {
    if (elements_.empty())
        return std::nullopt;
    return push(std::make_unique<ReplaceAll>(Scene{}, "Clear all elements"));
}

Focus SceneModel::load(const Scene &elements, const std::string &text) {
    return push(std::make_unique<ReplaceAll>(elements, text));
}

void SceneModel::reset(const Scene &elements) {
    elements_ = elements;
    undo_.clear();
    redo_.clear();
    markClean();
    notify(-1);                                  // nothing selected in a new document
}

std::string lowerName(const Element &e) { return lower(e.info().name); }

std::string elementTitle(const Element &e) {
    if (e.type == physics::ElementType::Source)
        return e.v[physics::P::S_M] < 0 ? "Sink" : "Source";
    if (e.type == physics::ElementType::Wall)
        return "Wall";
    return e.info().name;
}

Element translated(const Element &e, physics::cplx offset) {
    // (1.x FlowElement.translated: the POSITION_KEYS moved; the uniform flow has none)
    Element out = e;
    const physics::TypeInfo &info = e.info();
    if (info.posX >= 0 && info.posY >= 0) {
        out.v[size_t(info.posX)] += offset.real();
        out.v[size_t(info.posY)] += offset.imag();
    }
    return out;
}

std::pair<Scene, std::vector<physics::SceneIssue>> previewChange(const Scene &elements, const Element &e,
                                                                 std::optional<int> row) {
    Scene cand = elements;
    int idx;
    if (!row) {
        cand.push_back(e);
        idx = int(cand.size()) - 1;
    } else {
        cand[size_t(*row)] = e;
        idx = *row;
    }
    const std::vector<physics::SceneIssue> before = physics::checkScene(elements);
    std::vector<physics::SceneIssue> out;
    for (const physics::SceneIssue &s : physics::checkScene(cand)) {
        const bool known = std::any_of(before.begin(), before.end(), [&s](const physics::SceneIssue &b) {
            return b.index == s.index && b.issue.message == s.issue.message;
        });
        if ((s.index && *s.index == idx) || !known)
            out.push_back(s);
    }
    return {cand, out};
}

}  // namespace flowy::model
