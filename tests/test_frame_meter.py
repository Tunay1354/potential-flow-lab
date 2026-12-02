"""The frame rate meter (View → Frame rate meter, F3) and FrameMeter.summary, which benchmark.py's "smooth" section
uses too (ROADMAP_V2 V2-01: the yardstick of Flowy 2.0)."""
import os

import pytest

from app.canvas.gl_viewport import FrameMeter


def meter_with(gaps_s, start=100.0):
    m = FrameMeter()
    t = start
    m.add(t, t)
    for g in gaps_s:
        t += g
        m.add(t - 0.002, t)
    return m, start, t


def test_steady_60_fps():
    m, t0, t1 = meter_with([1 / 60] * 300)
    s = m.summary(t0, t1)
    assert s["frames"] == 301
    assert s["fps"] == pytest.approx(60.0, rel=1e-6)
    assert s["low_1"] == pytest.approx(60.0, rel=1e-6)
    assert s["worst_ms"] == pytest.approx(1000 / 60, rel=1e-6)
    assert s["below_45"] == 0.0


def test_one_stutter_shows_in_low_worst_and_below_45():
    gaps = [1 / 120] * 199 + [0.1]                # 200 frames, one of them 100 ms
    m, t0, t1 = meter_with(gaps)
    s = m.summary(t0, t1)
    assert s["worst_ms"] == pytest.approx(100.0)
    assert s["low_1"] == pytest.approx(2 / (0.1 + 1 / 120))      # the slowest 1 % (2 frames) includes the stutter
    assert s["below_45"] == pytest.approx(100 * 0.1 / sum(gaps))
    assert s["fps"] == pytest.approx(200 / sum(gaps))


def test_idle_pauses_are_not_slow_frames():
    """The plot is drawn only on a change: a pause while nothing moves is not counted by the meter."""
    gaps = [1 / 60] * 100 + [3.0] + [1 / 60] * 100
    m, t0, t1 = meter_with(gaps)
    assert m.summary(t0, t1, idle_gap_s=0.5)["worst_ms"] == pytest.approx(1000 / 60)
    assert m.summary(t0, t1)["worst_ms"] == pytest.approx(3000.0)        # the benchmark counts everything


def test_too_few_frames_says_nothing():
    m, t0, t1 = meter_with([0.02])
    s = m.summary(t0, t1)
    assert s["frames"] == 2 and s["fps"] is None and s["low_1"] is None


@pytest.fixture
def window(qapp):
    from app.main_window import MainWindow
    w = MainWindow()
    w._ask_save_changes = lambda: "discard"
    w._notify_user = lambda *a: None
    yield w
    w.close()
    w.deleteLater()


def test_meter_card_from_the_view_menu(window, qapp):
    hud = window.canvas.frame_hud
    assert not hud.isVisible()
    assert window.shortcuts.first_key("view.fps") == "F3"
    window.resize(1400, 860)
    window.show()
    qapp.processEvents()
    window.act_fps.setChecked(True)
    qapp.processEvents()
    assert hud.isVisible() and hud.timer.isActive()
    assert "still" in hud.text() or "fps" in hud.text()
    # frames at 30 fps: the 1 % low is below 45 → shown in the danger colour
    import time
    meter = window.canvas.plot.meter
    meter.clear()
    now = time.perf_counter()
    for k in range(60):
        meter.add(now - 2.0 + k / 30 - 0.001, now - 2.0 + k / 30)
    text = hud.text_now(now)
    assert "LAST 5 s" in text and "1% low" in text and window.theme["danger"] in text
    # the card sits on the plot widget, not in its scene: exports (scene.render) never contain it
    assert hud.parent() is window.canvas.plot
    assert all(getattr(it, "widget", lambda: None)() is not hud for it in window.canvas.plot.scene().items())
    window.act_fps.setChecked(False)
    assert not hud.isVisible() and not hud.timer.isActive()


def test_benchmark_knows_the_smooth_section():
    import importlib.util
    path = os.path.join(os.path.dirname(os.path.dirname(__file__)), "scripts", "benchmark.py")
    spec = importlib.util.spec_from_file_location("benchmark", path)
    b = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(b)
    assert "smooth" in b.SECTIONS and "smooth" in b.GPU_SECTIONS
    els, view = b.load(b.BOXED)
    assert len(els) == 6 and view[0][0] < view[0][1]


def test_window_says_when_numba_is_missing(window, qapp, monkeypatch):
    """V2-01a: started with a Python without Numba (not the .venv), everything is slow → the status bar says why."""
    import time

    from app.main_window import NUMBA_MISSING
    from physics import kernel
    monkeypatch.setattr(kernel, "HAVE_NUMBA", False)
    monkeypatch.delenv("PFL_NO_NUMBA", raising=False)
    window._warn_without_numba()
    end = time.perf_counter() + 2.5
    while time.perf_counter() < end:
        qapp.processEvents()
        time.sleep(0.01)
    assert window.numba_warning.isVisibleTo(window) and window.numba_warning.toolTip() == NUMBA_MISSING
    assert ".venv" in NUMBA_MISSING
