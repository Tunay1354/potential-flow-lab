"""
frame_hud.py — the frame rate meter (View → Frame rate meter, F3): a small card in the plot's top left corner.

It shows how smooth the plot is while you work, with the numbers games use:
    now        frames painted in the last second ("still" when nothing moves: the plot is drawn only on a change)
    last 5 s   average fps, the 1 % low (the slowest 1 % of the frames) and the worst frame
    < 45 fps   share of the time spent in frames slower than 45 fps
    draw / compute   one frame's paint time (median) and the last computation of the streamlines
The numbers come from the plot's FrameMeter (gl_viewport.py), the same as benchmark.py's "smooth" section.
The card is a child widget over the plot: never in exports (they render the plot's scene, not its widgets),
and mouse clicks pass through it.
"""
from __future__ import annotations

import time

from PySide6.QtCore import Qt, QTimer
from PySide6.QtWidgets import QLabel

from ..chrome.style import font

WINDOW_S = 5.0          # the averages cover the last 5 seconds of movement
IDLE_GAP_S = 0.5        # a longer pause between two frames = the plot stood still (not counted)
TARGET_FPS = 45.0       # Flowy 2.0's floor: the 1 % low turns red below it
REFRESH_MS = 250


class FrameHud(QLabel):
    def __init__(self, canvas):
        super().__init__(canvas.plot)
        self.canvas = canvas
        self.setAttribute(Qt.WA_TransparentForMouseEvents)
        self.setTextFormat(Qt.RichText)
        self.setFont(font("mono", 8.5))
        self.setMargin(7)
        self.compute_ms = None
        self._theme = None
        canvas.computed.connect(self._computed)
        self.timer = QTimer(self)
        self.timer.setInterval(REFRESH_MS)
        self.timer.timeout.connect(self.refresh)
        self.hide()

    def set_on(self, on: bool):
        self.setVisible(bool(on))
        if on:
            self.refresh()
            self.timer.start()
        else:
            self.timer.stop()

    def _computed(self, _n, ms):
        self.compute_ms = float(ms)

    def text_now(self, now: float | None = None) -> str:
        """The card's text (rich text), from the plot's frame counter."""
        meter = self.canvas.plot.meter
        now = time.perf_counter() if now is None else now
        t = self.canvas.theme
        bad = t.get("danger", "#B03A2E")
        muted = t.get("text_muted", "#4E4434")
        fps_now = meter.fps(now)
        s = meter.summary(now - WINDOW_S, now, IDLE_GAP_S)
        rows = [f"<b>NOW</b>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;"
                + (f"<b>{fps_now:.0f} fps</b>" if fps_now >= 1.5 else f"<span style='color:{muted}'>still</span>")]
        if s["fps"] is None:
            rows.append(f"<span style='color:{muted}'>move, zoom or drag to measure</span>")
        else:
            low = s["low_1"] or 0.0
            low_txt = f"{low:.0f}"
            if low < TARGET_FPS:
                low_txt = f"<span style='color:{bad}'><b>{low_txt}</b></span>"
            rows.append(f"<b>LAST 5 s</b> avg {s['fps']:.0f} · 1% low {low_txt} · worst {s['worst_ms']:.0f} ms")
            below = s["below_45"]
            below_txt = f"{below:.1f} %"
            if below >= 1.0:
                below_txt = f"<span style='color:{bad}'>{below_txt}</span>"
            rows.append(f"<b>&lt; 45 fps</b> {below_txt} of the time")
        paint = meter.paint_median()
        rows.append(f"<span style='color:{muted}'>draw "
                    + (f"{paint:.1f} ms" if paint is not None else "—")
                    + " · compute " + (f"{self.compute_ms:.0f} ms" if self.compute_ms is not None else "—")
                    + "</span>")
        return "<br>".join(rows)

    def refresh(self):
        t = self.canvas.theme
        if t is not self._theme:
            self._theme = t
            self.setStyleSheet(f"QLabel {{ background: {t['panel_bg']}; color: {t['text']}; "
                               f"border: 1px solid {t['ink']}; }}")
        self.setText(self.text_now())
        self.adjustSize()
        # top left of the plot area (inside the axes)
        vb = self.canvas.vb
        r = self.canvas.plot.mapFromScene(vb.sceneBoundingRect()).boundingRect()
        self.move(r.left() + 10, r.top() + 10)
        self.raise_()
