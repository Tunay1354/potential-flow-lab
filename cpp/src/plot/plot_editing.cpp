// plot_editing.cpp — the hand on the plot (PlotWidget, V2-14; 1.x app/canvas/interaction.py): the mouse modes, picking
// elements, dragging one (Move mode), the wheel (smooth or at once), an element type dropped from the palette.
#include "plot/plot_widget.h"

#include "plot/wall_geometry.h"
#include "theme/theme.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace flowy::plot {

using physics::cplx;
using physics::Element;
using physics::ElementType;

namespace {
constexpr double CLICK_PX = 6.0;                 // a press is a click until the mouse moves this far
constexpr double ZOOM_TAU_S = 0.035;             // the smooth wheel: ~95 % of a notch within 0.1 s
}

// ------------------------------------------------------------------------------------------------ modes, picking
void PlotWidget::setMouseMode(MouseMode m) {
    if (drag_ == Drag::Element)
        cancelDrag();
    mode_ = m;
    setCursorForMode();
}

void PlotWidget::setCursorForMode() {
    setCursor(mode_ == MouseMode::Pan ? Qt::OpenHandCursor : Qt::ArrowCursor);
}

void PlotWidget::setSelectedElement(int row) {
    if (row == selectedElement_)
        return;
    selectedElement_ = row;
    update();
}

void PlotWidget::setDragMode(DragMode m) {
    if (m == dragMode_)
        return;
    if (drag_ == Drag::Element)                   // (a new mode starts with the next drag)
        cancelDrag();
    dragMode_ = m;
    update();
}

std::vector<int> PlotWidget::pickElements(QPointF pos) const {
    // markers (source, vortex, doublet, sector vertex) and the drawn lines (walls, sector sides); a marker wins a tie
    // with a line (+ 0.5 px); the uniform flow has nothing on the plot (it is selected in the list)
    const double radius = layoutValue("pick_radius_px");
    const cplx click(pos.x(), pos.y());
    auto px = [this](cplx z) {
        const QPointF q = toWidget(z);
        return cplx(q.x(), q.y());
    };
    const Rect r = view_.shown();
    std::vector<Element> walls;
    for (const Element &e : elements_)
        if (e.enabled && e.type == ElementType::Wall)
            walls.push_back(e);
    std::vector<std::pair<double, int>> hits;
    for (size_t i = 0; i < elements_.size(); ++i) {
        const Element &e = elements_[i];
        if (!e.enabled)
            continue;
        double best = 1e300;                      // (1.x: also with the Element markers / Walls layers off)
        for (const cplx &z : physics::markerPoints(e))
            best = std::min(best, std::abs(px(z) - click));
        {
            if (e.type == ElementType::Wall) {
                std::vector<Element> others;
                for (const Element &w : walls)
                    if (!(w == e))
                        others.push_back(w);
                if (auto seg = visibleWallSegment(e, others, r))
                    best = std::min(best, pointSegmentDistance(click, px(seg->first), px(seg->second)) + 0.5);
            } else if (e.type == ElementType::Sector) {
                for (const auto &[seg, normal] : sectorSides(e, r))
                    best = std::min(best, pointSegmentDistance(click, px(seg.first), px(seg.second)) + 0.5);
            }
        }
        if (best <= radius)
            hits.emplace_back(best, int(i));
    }
    std::stable_sort(hits.begin(), hits.end());
    std::vector<int> out;
    for (const auto &h : hits)
        out.push_back(h.second);
    return out;
}

double PlotWidget::snapStep(double viewWidth) {
    return std::pow(10.0, std::floor(std::log10(std::max(viewWidth, 1e-9) / 50.0)));
}

double PlotWidget::snapped(double value, double step, bool snap) {
    // Shift held: the nearest multiple of `step`; otherwise rounded to step / 100 (clean numbers)
    const double q = snap ? step : step / 100.0;
    const int digits = q < 1 ? std::max(0, int(-std::floor(std::log10(q)))) : 0;
    const double r = std::round(value / q) * q;
    const double k = std::pow(10.0, digits);
    return std::round(r * k) / k + 0.0;
}

// ------------------------------------------------------------------------------------------------ the mouse
void PlotWidget::mousePressEvent(QMouseEvent *e) {
    last_ = pressPos_ = e->position();
    if (e->button() == Qt::LeftButton && mode_ == MouseMode::Move && beginDragAt(e->position())) {
        e->accept();
        return;
    }
    if (e->button() == Qt::LeftButton || e->button() == Qt::MiddleButton) {
        drag_ = Drag::Pan;
        if (mode_ == MouseMode::Pan)
            setCursor(Qt::ClosedHandCursor);
    } else if (e->button() == Qt::RightButton) {
        drag_ = Drag::Zoom;
    }
    e->accept();
}

void PlotWidget::mouseMoveEvent(QMouseEvent *e) {
    const QPointF pos = e->position();
    mouse_ = pos;
    if (drag_ == Drag::Element) {
        dragTo(pos, e->modifiers() & Qt::ShiftModifier);
    } else if (drag_ == Drag::Pan) {
        panByPixels(pos.x() - last_.x(), pos.y() - last_.y());
    } else if (drag_ == Drag::Zoom) {
        // pyqtgraph with the aspect locked: 1.02 per pixel moved down (= out), about the point first pressed
        zoomAt(std::pow(1.02, pos.y() - last_.y()), pressPos_);
    } else if (mode_ == MouseMode::Move) {        // the grip over what can be dragged
        bool grab = false;
        for (int row : pickElements(pos))
            grab = grab || elements_[size_t(row)].info().posX >= 0;
        setCursor(grab ? Qt::OpenHandCursor : Qt::ArrowCursor);
    }
    last_ = pos;
    emit cursorMoved();
}

void PlotWidget::mouseReleaseEvent(QMouseEvent *e) {
    if (drag_ == Drag::Element) {
        endDrag();
        e->accept();
        return;
    }
    const bool click = drag_ == Drag::Pan && e->button() == Qt::LeftButton
                       && std::hypot(e->position().x() - pressPos_.x(), e->position().y() - pressPos_.y()) <= CLICK_PX;
    drag_ = Drag::None;
    setCursorForMode();
    if (click)                                   // a "needs a reference speed" card: Set V_ref (V2-16)
        for (const QRectF &card : noteCards_)
            if (card.contains(e->position())) {
                emit cpReferenceRequested();
                e->accept();
                return;
            }
    if (click && mode_ != MouseMode::Pan) {      // (Pan never selects)
        // everything under the mouse, nearest first: stagnation points, then elements; a click again on symbols on
        // the same spot (a doublet + a vortex) selects the next one
        const bool inside = data_.contains(e->position());
        std::vector<std::pair<char, int>> hits;
        if (inside) {
            if (const auto s = pickStagnation(e->position()))
                hits.emplace_back('s', *s);
            for (int row : pickElements(e->position()))
                hits.emplace_back('e', row);
        }
        if (hits.empty()) {
            selectStagnation(std::nullopt);
            emit elementClicked(-1);
        } else {
            const std::pair<char, int> current = selectedElement_ >= 0 ? std::pair<char, int>('e', selectedElement_)
                                                 : selected_ ? std::pair<char, int>('s', *selected_)
                                                             : std::pair<char, int>('-', -1);
            auto it = std::find(hits.begin(), hits.end(), current);
            const auto next = it == hits.end() ? hits.front() : hits[size_t((it - hits.begin() + 1) % hits.size())];
            if (next.first == 's') {
                selectStagnation(next.second);
                emit stagnationClicked(next.second);
            } else {
                selectStagnation(std::nullopt);
                emit elementClicked(next.second);
            }
        }
    }
    e->accept();
}

void PlotWidget::mouseDoubleClickEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && mode_ != MouseMode::Pan) {
        const std::vector<int> rows = pickElements(e->position());
        if (!rows.empty()) {
            emit elementDoubleClicked(rows.front());
            e->accept();
            return;
        }
    }
    mousePressEvent(e);                           // (otherwise a press as any other)
}

// ------------------------------------------------------------------------------------------------ the wheel
void PlotWidget::wheelEvent(QWheelEvent *e) {
    const double delta = e->angleDelta().y() != 0 ? e->angleDelta().y() : e->angleDelta().x();
    if (delta != 0) {
        const double k = std::pow(WHEEL_STEP, delta * WHEEL_SCALE);
        if (smoothZoom_) {
            zoomAnchor_ = e->position();
            zoomLeft_ += std::log(k);
            if (!zoomTimer_->isActive()) {
                zoomClock_.start();
                zoomTimer_->start();
            }
        } else {
            zoomAt(k, e->position());
        }
    }
    e->accept();
}

void PlotWidget::zoomTick() {
    // the rest of the wheel's zoom flows in: a share 1 − e^(−dt/τ) of it per tick (each about the mouse's point)
    const double dt = std::max(1e-4, double(zoomClock_.nsecsElapsed()) / 1e9);
    zoomClock_.restart();
    double step = zoomLeft_ * (1.0 - std::exp(-dt / ZOOM_TAU_S));
    if (std::abs(zoomLeft_) < 2e-3)
        step = zoomLeft_;
    zoomLeft_ -= step;
    const bool moved = zoomAt(std::exp(step), zoomAnchor_);
    if (!moved || zoomLeft_ == 0.0) {             // (at a limit: the rest is dropped)
        zoomLeft_ = 0.0;
        zoomTimer_->stop();
    }
}

// ------------------------------------------------------------------------------------------------ dragging an element
bool PlotWidget::beginDragAt(QPointF pos) {
    std::vector<int> rows;
    for (int row : pickElements(pos))
        if (elements_[size_t(row)].info().posX >= 0)
            rows.push_back(row);
    if (rows.empty())
        return false;
    const int row = rows.front();
    const Element &el = elements_[size_t(row)];
    const physics::TypeInfo &info = el.info();
    const cplx p(view_.fromPx(pos.x() - data_.left()), view_.fromPy(pos.y() - data_.top()));
    dragRow_ = row;
    dragOriginal_ = el;
    dragScene_ = elements_;
    dragOffset_ = cplx(el.v[size_t(info.posX)], el.v[size_t(info.posY)]) - p;
    dragPreview_.reset();
    dragStats_ = {};
    shownDragGeneration_ = sceneGeneration_;      // (a job of an earlier drag still running is never shown)
    drag_ = Drag::Element;
    selectStagnation(std::nullopt);
    emit elementClicked(row);                     // (the dragged element is the selected one)
    setSelectedElement(row);
    setCursor(Qt::ClosedHandCursor);
    emit dragStarted();
    return true;
}

void PlotWidget::dragTo(QPointF pos, bool snap) {
    if (drag_ != Drag::Element)
        return;
    const physics::TypeInfo &info = dragOriginal_.info();
    const cplx p(view_.fromPx(pos.x() - data_.left()), view_.fromPy(pos.y() - data_.top()));
    const double step = snapStep(view_.shown().width());
    Element moved = dragOriginal_;
    moved.v[size_t(info.posX)] = snapped(p.real() + dragOffset_.real(), step, snap);
    moved.v[size_t(info.posY)] = snapped(p.imag() + dragOffset_.imag(), step, snap);
    dragSnap_ = snap;
    ++dragStats_.moves;
    if (dragPreview_ && *dragPreview_ == moved)
        return;
    if (dragMode_ == DragMode::Freeze) {          // the picture stays; only the faint symbol + coordinates move
        dragPreview_ = moved;
        update();
        return;
    }
    applyPreview(moved);
}

void PlotWidget::applyPreview(const Element &moved) {
    // the scene with the element where it is dragged now: the streamlines, φ and the maps follow in the next frame;
    // the features as fast as they are worked out (Live) or hidden (HideFeatures). Not in the model until let go.
    dragPreview_ = moved;
    elements_ = dragScene_;
    elements_[size_t(dragRow_)] = moved;
    images_ = physics::buildImageSystem(elements_);
    ++sceneGeneration_;
    contextTried_ = false;
    hint_.reset();
    selected_.reset();
    selectedZ_.reset();
    bandsTimer_->start();                         // (the map's bands when it stops moving)
    requestFeatures();                            // (→ the drag's job)
    animSceneChanged();                           // (the particles flow round it, the pulses' lines follow)
    update();
}

void PlotWidget::endDrag() {
    if (drag_ != Drag::Element)
        return;
    const std::optional<Element> moved = dragPreview_;
    const int row = dragRow_;
    finishDrag();
    if (moved && !(*moved == dragOriginal_)) {
        emit elementMoved(row, *moved);            // (the window puts it in the model: setElements follows)
    } else {
        setElements(dragScene_, originalFeatures(moved.has_value()));
    }
}

bool PlotWidget::cancelDrag() {
    if (drag_ != Drag::Element)
        return false;
    const bool keep = originalFeatures(dragPreview_.has_value());
    finishDrag();
    setElements(dragScene_, keep);                // the element goes back
    return true;
}

bool PlotWidget::originalFeatures(bool moved) const {
    // the features shown still belong to the scene before the drag: kept while the new ones are worked out (no flash)
    return dragMode_ != DragMode::Live || !moved;
}

void PlotWidget::finishDrag() {
    drag_ = Drag::None;
    dragPreview_.reset();
    setCursor(mode_ == MouseMode::Pan ? Qt::OpenHandCursor : Qt::ArrowCursor);
    emit dragFinished();
    update();
}

std::optional<Element> PlotWidget::dragPreview() const {
    return drag_ == Drag::Element ? dragPreview_ : std::nullopt;
}

// ------------------------------------------------------------------------------------------------ palette → plot
std::optional<cplx> PlotWidget::dropPosition(const QString &key, QPointF pos, bool snap) const {
    const physics::TypeInfo *info = physics::typeByKey(key.toStdString());
    if (!info || info->posX < 0)
        return std::nullopt;
    const double step = snapStep(view_.shown().width());
    return cplx(snapped(view_.fromPx(pos.x() - data_.left()), step, snap),
                snapped(view_.fromPy(pos.y() - data_.top()), step, snap));
}

void PlotWidget::showDropGhost(const QString &key, std::optional<cplx> at, bool snap) {
    if (at)
        ghost_ = Ghost{key, *at, snap};
    else
        ghost_.reset();
    update();
}

void PlotWidget::dragEnterEvent(QDragEnterEvent *e) {
    if (e->mimeData()->hasFormat(QString::fromLatin1(ELEMENT_MIME)))
        e->acceptProposedAction();
    else
        e->ignore();
}

void PlotWidget::dragMoveEvent(QDragMoveEvent *e) {
    if (!e->mimeData()->hasFormat(QString::fromLatin1(ELEMENT_MIME))) {
        e->ignore();
        return;
    }
    const QString key = QString::fromUtf8(e->mimeData()->data(QString::fromLatin1(ELEMENT_MIME)));
    const QPointF pos = e->position();
    if (!data_.contains(pos)) {
        showDropGhost(key, std::nullopt);
        e->ignore();
        return;
    }
    showDropGhost(key, dropPosition(key, pos, e->modifiers() & Qt::ShiftModifier),
                  e->modifiers() & Qt::ShiftModifier);
    e->acceptProposedAction();
}

void PlotWidget::dragLeaveEvent(QDragLeaveEvent *) {
    showDropGhost(QString(), std::nullopt);
}

void PlotWidget::dropEvent(QDropEvent *e) {
    showDropGhost(QString(), std::nullopt);
    if (!e->mimeData()->hasFormat(QString::fromLatin1(ELEMENT_MIME)) || !data_.contains(e->position())) {
        e->ignore();
        return;
    }
    const QString key = QString::fromUtf8(e->mimeData()->data(QString::fromLatin1(ELEMENT_MIME)));
    const std::optional<cplx> at = dropPosition(key, e->position(), e->modifiers() & Qt::ShiftModifier);
    e->acceptProposedAction();
    QTimer::singleShot(0, this, [this, key, at] {    // (the Add dialog after the drop has finished)
        emit elementDropped(key, at.has_value(), at ? at->real() : 0.0, at ? at->imag() : 0.0);
    });
}

}  // namespace flowy::plot
