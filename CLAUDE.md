# CLAUDE.md — handover for an AI assistant continuing this project

You are taking over a project that another assistant has been building **with** the owner since 24 Oct 2026.
Read this whole file first. Then `ROADMAP.md` (Turkish; every package that was done, with measured numbers,
and the remaining work in order) and `README.md` (Turkish; how to run, every feature, folder table).
Claude Code loads this file automatically; in claude.ai, the owner will point you to it.

> **Flowy 2.0 is in progress on branch `v2`** (decided 2 Dec 2026): a full **C++** rewrite (Qt 6 C++, CMake,
> OpenGL shaders) with the same look and features as 1.0.0, a game-engine style renderer (every frame drawn
> per pixel on the GPU, streamlines as multi-level ψ contours, fps = screen refresh or Unlimited, never
> below 45) and the same accuracy (verification 108 / 108). `main`, the `v1.0.0` tag and its Release stay
> untouched. **On `v2`, read `ROADMAP_V2.md` first**: the decisions, the rules (one package = one commit,
> he builds and tests every package from VS Code with F5, fix packages V2-NNa…, Python 1.x stays as the
> oracle for golden tests until V2-26), the 26 packages in order and the open decisions. The exe is built
> only at the end (V2-25). Everything below describes 1.x and stays valid as the reference.
> **He asked (2 Dec):** end EVERY reply on v2 work with a short progress line ("Şu an: … · Sıradaki: …") from
> ROADMAP_V2, and keep ROADMAP_V2.md current: a package is ✅ only after HE has tested it; fix packages are added
> there as they come up. Never forget this.
> **C++ on this server** (V2-02): Qt 6.12.1 from conda-forge in `/opt/qt6` (micromamba from
> conda.anaconda.org/conda-forge/linux-64/micromamba-*.tar.bz2 → `micromamba create -p /opt/qt6 -c conda-forge
> qt6-main=6.12.1`; download.qt.io / GitHub downloads are blocked here), `apt-get install cmake ninja-build g++
> libgl-dev xvfb`. Build: `cd cpp && cmake --preset linux-dev && cmake --build --preset linux-dev && ctest --preset
> linux-dev` (build dir `../flowy-build/linux-dev`, outside the repo). Look at the window: `Xvfb :99 &`, then
> `DISPLAY=:99 QT_QPA_PLATFORM=xcb ../flowy-build/linux-dev/Flowy --theme light --screenshot shot.png`. His PC:
> MSVC 19.44 x64 + Qt 6.12.1 in `C:/Qt/6.12.1/msvc2022_64`, builds in `C:/flowy-build/windows-dev` (his repo path
> has "GİTHUB" with a dotted İ: keep build paths plain). Theme values: `python cpp/tools/gen_theme.py` after any
> change to `app/theme.py`. **Golden tests** (V2-03 on): `python cpp/tools/make_golden.py` makes 1.x compute the
> reference results (`cpp/tests/golden/*.json`); the C++ side compares in `dev::compareWith1x` (tests and Help →
> Compare with 1.x). New physics in later packages: add its cases there, never compare by eye.
> **V2-04 notes:** the plot is `cpp/src/plot/plot_widget` (QOpenGLWidget): raw GL (clear + grid shader) goes INSIDE
> `QPainter::beginNativePainting()` / `endNativePainting()`, then QPainter draws symbols / walls / axes (4× MSAA).
> `QWidget::grab()` paints the QPainter overlay UNDER the GL picture (it redirects the painter) → `--screenshot` uses
> `QScreen::grabWindow`; offscreen tests paint `PlotWidget::paintOverlay` into a QImage. Swap interval (vsync /
> Unlimited) belongs to the top-level window when it is made → `window/window_host` rebuilds the window. Checks on
> the server: `--view x0,x1,y0,y1`, `--fps-meter`, `--benchmark FILE --seconds 1 --quit` (llvmpipe ≈ 50 fps: only his
> PC measures speed).
> **V2-05 notes:** streamlines = per-pixel multi-level ψ contours: `plot/stream_field` (CPU set-up in double + the
> shader's float32 C++ twin `streamPixel` / `streamCoverage`), `cpp/shaders/streamlines.frag` (keep it in step with the
> twin: the element texel layout, every formula), `plot/stream_gl` (GPU pass). (Since V2-06b no GPU built-in atan / log /
> exp / sin in ψ / w: own functions, see below.) `test_stream` = twin vs the physics (double-double since V2-06b);
> `test_gpu` = GPU picture vs twin (skips on the offscreen platform; on the server run it by hand: `DISPLAY=:99
> QT_QPA_PLATFORM=xcb ../flowy-build/linux-dev/test_gpu`; on Windows it runs natively in ctest).
> **V2-06 notes:** `physics/images` = 1.x images.py exactly (golden `v206_images.json`); the plot builds the image
> system once per scene (`PlotWidget::images_`). Shader types 5–7 = one copy of a channel row (relative forms with
> K = cot(u_c) when the view < 0.05 × the period), 8 = a wall mask. Dynamic resolution = GPU timer query of the
> streamline pass (`readStreamTimer`, budget 55 % of a frame); llvmpipe's timer does not measure the real work, so on
> the server force it with `FLOWY_RES_SCALE=0.5`. NumPy multiplies a real by a complex as complex × complex: the sign
> of a zero imaginary part can differ from C++'s real × complex (it showed as "α = -0°" in a message).
> **V2-06a notes:** far sources / vortices / doublets (images too) are ONE shader term `ST_TAYLOR` (type 9): the series
> F_far(c + p) − F_far(c) = Σ b_j (p/R)^j with b_j summed in double on the CPU, coefficients in the following records
> (8 per record; the loop skips them). Reason: in a slow wall corner the images' terms nearly cancel and summing them
> per pixel in float32 was noisier than the line spacing. Any new far form: add it to the series, never as a separate
> float32 term that may cancel. (A source whose cut may cross the view: since V2-06b in the series too, + an ST_CUT record.)
> **V2-06b notes:** ψ_ref and the series' coefficients are double-double (`physics/ddouble.h`: + − × ÷ only, atan2 / log /
> exp / sincos / stable cot & log sin to ~1e-31): in a symmetric corner (w ∝ z³) the line spacing reaches ~1e-20 of ψ. The
> series takes every source / vortex / doublet AND channel-row copy farther than 1.6 × the half diagonal (J ≤ 64; rows:
> cot's Taylor recursion). Shader and twin use their own atanF / logF / expF / sinCosF (no GPU built-ins in ψ / w: cards
> differ by ~1e-6). Cut crossings are counted (`jumps`) and added modulo the spacing exactly when every m is a whole
> number of quanta (`jumpsWhole`), else added as they are. `physics::unitDeg` makes
> multiples of 90° exact (images of a 90° corner exact). A series source whose cut may cross the view adds an `ST_CUT`
> record (crossings only). **Tiles**: the view is cut into STREAM_TILES² (4 × 4) tiles, each with its own series about its
> own centre and its own ψ_ref / level table (`StreamFrame::tiles`, `tables`, `refHi/refLo`); plain terms too close for
> the view's series go into the tiles' series, and only the tiles they are near evaluate their own form (mask in
> record float 9). Slow floor 2⁻¹²; lines fade below it (gone at half of it). Check any
> change with a twin-vs-dd-truth pixel sweep (test_stream `slowCornersMatchTheExactLinesPixelByPixel`; a wider sweep
> lived in the session scratchpad: all presets + synthetic corners × Fit … 10 000×, 39 M pixels, 0 differ).
> **V2-06d notes:** Qt's own drawing in the window may leave pixel-unpack state (GL_UNPACK_ROW_LENGTH …) in the GL
> context: `StreamRenderer::draw` sets the defaults around its uploads and keeps every texture ONE row (a 2D table
> was read shifted: seams at the tiles on his NVIDIA; tests never saw it). Help → Check the GPU against the CPU /
> `Flowy scene --gpu-check [--view …] [--density D]` = the GPU in the program's own context vs the twin, on HIS card:
> ask him for it whenever the picture looks wrong only on his PC. One flow term alone (a sector, a lone source …):
> floor STREAM_SLOW_FLOOR_ALONE = 2⁻⁴⁰ (nothing can cancel).
> **V2-06e notes:** seams at the tiles still on his RTX 3050 after V2-06d (walls; a source / its images near the VIEW's
> edge; they slide when panning); never on the server. Help → **Save a GPU report…** / `--gpu-report DIR`
> (`plot/gpu_report.cpp`): the next frame (sharp) also draws, inside `paintGL`'s native painting = the window's own GL
> state, the shader with `u_debug` 1–3 (ψ / w / jumps; tile + 1 / level / table value / tile head; J / 1/R / offset)
> into an RGBA32F FBO + a copy like the window's (its GL_SAMPLES, its origin) + the window's own resolved picture;
> compared with `streamProbe` (the twin's steps) tile by tile. Verdict: data read wrong / arithmetic / window path.
> `frame.json` = the whole StreamFrame (rebuild the exact frame on the server from his report).
> **V2-06f = the cause** (his 10 reports): NVIDIA's compiler DROPPED THE LOOP'S FIRST RECORD when it carried a tile mask
> (for loop + `continue` on the mask + the index stepped inside the body for a series). The card's ψ / w = the frame
> without record 0, in exactly record 0's mask tiles. Now a plain `while` loop: no `continue`, index stepped once at the
> end, mask tested in float. Keep the shader's control flow that simple. Replaying his `frame.json`s on the server's GPU
> (scratch tool: load → StreamRenderer::draw debug passes → cmp) proves "no change" bit by bit; test_gpu
> `firstRecordWithATileMask` = his views (it runs on HIS card in ctest on Windows).
> **V2-07 notes:** φ lines = ψ of i·F (`quarterTurn`: source ↔ vortex with Γ = −m / m = Γ, doublet / uniform turned 90°,
> a sector's records carry the phase in floats 14–15): `prepareStream(..., StreamPart::Phi)`, the SAME precision
> machinery. `plot/field_render`: `FieldFrame` (ψ frame A always — its speed drives both frames' levels and the map,
> its ψ the φ dashes — φ frame B, map edges / colours) and `renderField` = the CPU renderer (twin, threads; fallback
> without GL 3.3, and test_gpu's reference: 0 pixels differ). The shader: `evalFrame(sampler…)` for A and B, then
> `lineCover`, map (value + dFdx/dFdy taken BEFORE `discard`), compose; `u_layers == 1 && u_map == 0` = the old exact
> path. `plot/field_maps`: 1.x speed_bands / cp_bands bit-exact (numpy percentile / median / arange fill emulated;
> golden v207_maps.json); bands recomputed 120 ms after the view settles. Theme colour lists → "map_speed.0" … keys.
> **V2-08 notes:** `physics/tracer`
> (1.x free_trace / kernel.trace_batch), `physics/origin` (trace_origin, staged, openElements cached per scene behind a
> mutex: called from a worker thread), `physics/stagnation` (find / flowFeatures / featuresWithContext) = 1.x exactly
> (golden v208_stagnation.json: dividing lines 8.7e-12 of the view) except `mergeNoiseClusters` (triple-root noise
> clouds → one point; the compare merges 1.x's list the same way). The plot computes them on `pool_` (1 thread,
> generation number per scene, result via a queued invokeMethod), draws polylines + ⊗ + box in `paintOverlay`; click
> (< 6 px) selects (`pickStagnation`).
> **V2-08a notes:** the plot keeps feature LEVELS (`PlotWidget::levels_`: the whole scene's context — 3 × the Fit view ∪
> bodiesBox at the Fit scale, made FIRST for every scene, also without a free stream: 1.x had it only with bodies, so a
> wall point's line vanished zoomed in — plus the newest 8). `current_` = the level fit for the view (region ⊇ view,
> scale ≤ 2.5 × view; picked points, `features()`); `drawOrder` draws it first, then the others (finest first, scale ≤
> 64 × view) clipped to where nothing before reached: no gaps on a fast pan / zoom out. Lines are cubic Hermite pieces
> with the flow's direction at every traced point (`FeatureLevel::tangents`, made in the job). `Tracer::freeTrace` runs
> its seeds on every core (bit-identical lines).
> **V2-09 notes:** direction arrows per pixel in the shader (`arrowLevel` / `arrowsAt` / `arrowCover`; twin
> `arrowLevel` / `arrowCoverage` in stream_field.cpp, `streamResidual` = lineCover's residual for any level): tips where
> the arrow lines ψ = i·S meet φ = (j + i/2)·P (frame B, level m + `ArrowSpec::shift`, P ≈ S), S's level = the lines'
> level + `ArrowSpec::k` (log2(ARROW_SPACING / arrow density)), nested levels faded like odd lines (shorter fade). Frame B
> is set up when arrows OR φ lines are on (`FieldFrame::phiLines` / `arrows`; `phi.draw` = frame B valid) and evaluated
> only near an arrow line. `StreamSettings::arrows` is false by default (the window turns it on): tests keep old pictures.
> **V2-10 notes:** `physics/bodies` = 1.x bodies.py (golden v210_bodies.json: 132 / 132; sample cells spread evenly
> instead of numpy's random ones → ≤ 0.0055 % cells differ). The plot computes `BodyShapes` (`plot/body_shapes`: marching
> squares of the mask + vertices snapped onto the outline, outline = bodyOutline with flow tangents) per FEATURE LEVEL in
> the same background job (`FeatureLevel::bodies`, `upp`; ~1 cell per px of 3 × the view, ≤ BODY_MAX_CELLS), the hint =
> sceneMap of the context level (`hint_`); `bodiesMissing()` schedules bodies for levels made while the layer was off.
> `drawBodies` uses `levelClips` like the dividing lines. The window's "Same as 1.x" line runs in the global thread pool
> (once per run; `FLOWY_NO_1X_COMPARE` in test_core) — compareWith1x takes seconds now.
> **V2-11 notes:** `physics/surface` = 1.x surface.py, `physics/particles` = particles.py + kernel.advect_particles (no UI yet:
> Surface panel V2-16, animation V2-17). Golden v211_surface.json compares body surfaces AS CURVES (the outline's start
> is a last-digit tie in 1.x: two copies of a symmetric surface; ours prefers the copy without a long first chord from
> the stagnation point; points within 1.5 % of the group scale of a stagnation point are not compared). Where 1.x orders
> by a numpy sum, use `numpy_sum.h` (npSum / npLength: numpy's pairwise order). Jobard–Lefer NOT ported (pulses must run
> on the drawn ψ lines: decide in V2-17 / V2-18). `Flowy --selftest` prints compareWith1x (~30 s on the server).
> **V2-12 notes:** `physics/verification` (analytic rows, 1.x verification.py + diagnostics with npSum), `verify/program_checks`,
> `verify/report` (= 1.x app/cli/report.py: HTML / MD / CSV, figures via `PlotWidget::renderImage` — grid by QPainter, layers by
> the CPU twin; a hidden PlotWidget gets its size only via a sent QResizeEvent). 2.0 traces no streamlines: the "drawn lines"
> rows measure what the shader draws — `plot/drawn_lines` finds ψ's line crossings between pixel centres (1200 px picture,
> every 2nd row / column) by bisection on the twin, each point with its line's ψ (twin's ψ_ref + δ + jumps); `plot/stream_truth`
> (= test_stream's Truth) gives the exact ψ (sources: compare modulo the flux quantum). Angle tolerances 1e-4° (float32
> positions ~1e-7 of the view; measured ≤ 1.5e-5°). Golden `v212_verification.json` (1.x's 108 rows; reworded rows compared by
> verdict). Help → Write the verification report… / `Flowy --verify DIR [--no-figures]`. (make_golden rewrites
> v211_surface.json's particle part differently each run — 1.x respawns at random: do not commit that file unless it changed on purpose.)
> **V2-13 notes:** the window = 1.x's shell: `window/main_window` (menus as 1.x, docks Elements / Plot settings via `makeDock` +
> `chrome/cards` PanelTitle / PanelBody, `placeDockCard` margins, layout saved in QSettings "layout/*" (version 2013), palette side,
> hidden sections), `window/plot_card` (CanvasBar + banner + PlotWidget + TitleBlock), `window/panels` (ElementsPanel with the
> wrapping row delegate, SettingsPanel: sections, sliders = 1.x SLIDERS, layers = 1.x LAYERS), `window/gpu_panel` (▾: the old
> engine-room facts live there and in About), `theme/stylesheet` (= 1.x build_stylesheet, set on qApp; the combobox chevron is a
> PNG drawn into the temp folder: no SVG plugin needed). Features of later packages are present but DISABLED with
> `later("V2-NN")` tooltips — enable them in their package. Dev tools: Help → Developer (2.0). A preset opens as a new unsaved
> scene (no settings applied, "untitled •"); a file opens with its settings. PlotWidget got setMarkersShown / setWallsShown /
> setGridShown. `--screenshot F --gpu-panel` shows the ▾ panel. 1.x screenshots for comparison: §6's offscreen recipe +
> `w.load_preset(preset)`.
> **V2-14 notes:** `model/scene_model` (no Qt) = 1.x scene_model + preview: every change is a Command (apply / revert /
> merge, id); listeners get the row to select (−1 none, nullopt keep); `isModified` = top command id ≠ the saved one;
> preset = `load` (one undo step, modified), a file = `reset` (new history). The window keeps `sceneDoc_` (title, view,
> settings; never null, "untitled") and copies the model's elements into it on every change; ONLY the model changes
> elements. `window/element_specs` (texts per type; test: keys / defaults = physics), `element_dialog` (untouched field =
> exact original; signed params = magnitude + 2 radios), `shortcuts` (1.x ids, QSettings "shortcuts/<id>").
> `plot/plot_editing.cpp` = the hand (modes, pick, drag, wheel, drops); `drawSelection` / `drawGhost` live in
> plot_widget.cpp (they need `symbolPath`). Dragging: `applyPreview` changes the plot's `elements_` (not the model) +
> `++sceneGeneration_` → the GPU layers follow every frame; `requestDragFeatures` = one job at a time for 3 × the view (no
> scene context, bodies on 2 × upp), each result shown at once, then the newest scene (`shownDragGeneration_` starts at
> the drag's generation: an older drag's job is never shown). On release `elementMoved` → model → `setElements(…,
> keepFeatures = true)`: the old features stay until the new ones. V2-14a: `PlotWidget::DragMode` Live / HideFeatures /
> Freeze (Plot settings → Computation → While dragging, QSettings `plot/drag_mode` live|hide|freeze; the old `plot/live_drag`
> false reads as hide). Hide: scene follows, no feature jobs, features not painted; Freeze: `dragTo` only moves
> `dragPreview_` (faint marker via `drawFaintMarker`), the scene / generation never change. Only Live keeps the shown
> features on release (`originalFeatures`, window `moveElement`): in the other modes they belong to the old place.
> V2-17: Hide keeps particles / pulses running while dragging, Freeze stops them too. Smooth wheel (`setSmoothZoom`, window only; tests and
> 1.x-like code paths stay immediate). Tests use `FLOWY_SETTINGS_NAME` (set in ctest; `app_settings.h`) — never his
> registry. `MainWindow::dialogHook` replaces exec() in tests. Esc = `cancelDrag()` or clear the selection; a click
> elsewhere in the window clears it (app event filter, 1.x rules).
> **V2-15 notes:** `window/main_files.cpp` = MainWindow's file commands (1.x files.py): newScene / openScene (a path in the
> presets folder → loadPreset: one undo step, never asks) / saveScene / saveSceneAs / maybeSave / offerRecovery /
> showIssues; every dialog is `MainWindow::questions` (saveChanges, openPath, savePath, notify, restore) — tests replace them;
> a test that leaves a scene modified and calls close() or openScene MUST set `questions.saveChanges` (else a modal box hangs
> ctest). `currentDocument()` = what is saved (elements, title, the view now, every 1.x setting in settingSpecs order from
> the panel; field_quality / cp_reference kept from the opened file). `app/` = program services: `errors` (log in
> dataFolder("logs"), crash-<pid>.txt + QLockFile, Windows SetUnhandledExceptionFilter + module+offset stack / Linux
> signals + backtrace, std::set_terminate; `errors::Application::notify` catches exceptions from slots → `Reporter`
> (log + one ErrorDialog per signature); main.cpp uses it), `recovery` (SessionRecovery: copy 3 s after a change while
> modified, removed when clean / closed / destroyed; `abandon()` simulates a crash in tests), `recent_files`.
> `app_settings.h` `dataFolder()` = GenericDataLocation/IZTECH/<settingsName()> (tests: FLOWY_SETTINGS_NAME). main.cpp
> calls `offerRecovery` after the window shows (not for check runs: --screenshot, --gpu-check, --gpu-report, --benchmark
> --quit).
> **V2-15a notes:** `chrome/window_chrome` (`WindowChrome::instance()`, installed on qApp by MainWindow::applyTheme): every
> top-level Window / Dialog gets the plank title bar (`colourTitleBar`, Windows 11 DWM 34–36) when shown; a QMessageBox gets
> `dialogIcon` (kind kept in property "flowy_icon"), its default (or only) button `makePrimary` (objectName + re-polish:
> setting the name after the button exists does nothing without it), no button icons. New dialogs need nothing extra.
> Overlay boxes on the plot (stagnation box, coordinate box) are clipped to `data_` (never over the axes' numbers).
> **V2-16 notes:** Surface pressure = 1.x surface_layer.py + surface_panel.py. `plot/plot_surface.cpp` (PlotWidget's part):
> body surfaces once per scene on `surfacePool_` (1 thread, `surfaceGeneration_`), walls 120 ms after the view settles
> (`wallTimer_`), only while `surfacesWanted()` (layer on ∥ panel open: `setSurfacesWanted`); 48 colour bins, `surfaceCpLow`
> = 1.x cp_scale (round value below the 0.5 % percentile: the traced cylinder gives −4, as 1.x); legend top left; without V∞
> a note card (`noteCards_`, a click → `cpReferenceRequested`, the Cp map's card too). `cpReference()` = custom V_ref
> (`setCpReference`) else V∞; `mapBands(..., vRef)`. `window/surface_panel` (CpGraph + SurfacePanel; ticks via
> `plot::tickValues` + the fill limits, as the plot's axes). The dock opens with the layer, its width remembered in
> `layout/surface_width` (1.x). Every QComboBox goes through `chrome/cards themedCombo` (may be narrower than its longest
> item: without it Plot settings was 405 px at least). `~MainWindow` disconnects its children and removes the app event
> filter: ~QWidget closes the window after the body and a focused field's editingFinished reached the dead window.
> `--screenshot` ends with `app.exit(0)` (Qt 6 `quit()` closes windows → "Save changes?" for a preset). `--layers …,surface`.
> **V2-17 notes:** animation = 1.x animation_layer / particle_layer / pulse_layer / gl_animation. `plot/plot_anim.cpp`
> (PlotWidget: `AnimMode` Static / Particles / Pulses, `setPaused`, `AnimSettings` = the 6 sliders, `advanceAnimation(dt)`
> = a frame without painting + the CPU picture for tests). paintGL: `stepAnimation(animDt())` before drawing (dt ≤ 0.1 s;
> the view is compared every frame — a resize changes it without `changed()`), `drawAnimation()` after the streamlines in the
> native painting; `frameSwapped` → `update()` while animated and not paused / frozen. Particles step on every core via
> `physics/parallel` (a pool that stays; the restarts stay serial: one rng). GPU: `plot/anim_gl` (RGBA16F pictures; trails
> ping-pong: fade + carry in one pass `anim_fade.frag`, pieces = instanced quads `anim_seg.vert/frag`, 7 floats: ax ay bx by
> band alpha|phase weight), twin `plot/anim_raster` (test_gpu `animationPicturesMatchTheTwin`). `carryMap` returns what the
> carried picture shows (pan by whole px without adding up the roundings). Pulses: `plot/pulse_lines` = drawnLines' points →
> one physical trace per drawn line (Tracer scale 240 upp ⇒ 1 px steps, occupancy 1 px cells) in view ± 1 view → 2 px pieces
> with τ; `lineWeight` = streamProbe's level rule for the line's ψ at that speed (pulses fade where their line does); phases
> matched to the previous lines (old phase moved along to the exact point). Lines worked out on `pulsePool_` when
> `pulsesWanted()` (scene generation, density, width, view left the box, zoom > 1.5×). Streamlines while animated: faint
> (`FieldStyle::streamlineAlpha`, shader `u_lineAlpha`; 1.0 = the old picture bit for bit), no arrows (`shownStreamSettings`),
> and KEPT (`StreamRenderer::drawScaled(..., keep)` / `drawKept`, `fieldKey_`): only recomputed when what it is made of
> changes. Body exclusion: `BodyRaster` (the view's level's fill on a raster) for particles and pulse pieces. `--animate`.
> **V2-17a notes** (pulses everywhere): `pulseLines` seeds = the view's drawn points + the region's (view ± PULSE_MARGIN
> 0.5) drawn points at density × PULSE_FINER (4: one level finer; raster every 8th row / column); every piece carries its
> line's ψ in level units (`xLine` = ψ / (½ q 2^levelExp) mod 2^20, levelExp = kN + base + MID − 8 of the view's frame)
> and |V|; per frame the vertex shader applies the plot's level rule (`LevelRule`, twin `levelWeight`; `pulseRule()` from
> `levelNow_` = the psi frame of this frame, set in drawStreamlines) → only pieces of lines drawn NOW show. Plus a mask:
> the lines drawn now at 5 px (`maskStreams_`, `StreamRenderer::drawPicture`, present shader `u_mask`) — misplaced
> pulses (old scene while dragging) never show off a line. Drag: `quick` jobs (view only). Recompute: view within 0.25
> view of the region's edge, zoom 1.4×. 8 floats per piece (ax ay bx by band attr xLine speed; particles: xLine −1).
> **V2-18 notes** (export = 1.x app/export + exporting.py + the CLI's --figure / --data): `plot/plot_export.cpp` is the
> plot's part — `paintPlotContent` (everything inside the plot area, no axes) + `drawAxes` (split out of paintOverlay),
> `figureSize/Offset(mirror)` (four-sided axes: plot area centred; `drawMirroredAxes`), `fieldPicture(scale)` (the
> per-pixel layers: `exportStreams_` StreamRenderer in the plot's own context + glReadPixels, else the CPU twin;
> `setExportOnCard(false)` forces the twin — test_gpu `exportPictureMatchesTheTwin` compares them), `paintFigureUnder /
> Over / Content / Axes`, the animation for export (`beginExportAnimation(w, h)` / `exportAnimationFrame(dt)` /
> `endExportAnimation`: its own picture at export size; `exporting_` freezes the live animation meanwhile),
> `bandsPending()`. `export/figure` writes the files (PNG at dpr = scale; SVG = two QSvgGenerator bodies (plot area,
> axes) composed with a clipPath + font fallbacks, as 1.x `_write_svg`; PDF via QPdfWriter at 96 dpi; per-pixel layers
> and animation at VECTOR_PICTURE_SCALE 4 inside SVG / PDF — his choice), `export/gif_writer` (own encoder: palette =
> median cut of the FIRST frame, unchanged pixels = transparent index 255), `export/video_writer` (`findFfmpeg`:
> FLOWY_FFMPEG, next to the exe, `<repo>/.venv` imageio_ffmpeg, PATH — ffmpeg.exe goes next to Flowy.exe in V2-25),
> `export/data_tables` (1.x data.py exactly: `pyNumber` = repr(round(x, 10)), BOM, CRLF, `;` → decimal comma; the
> streamline table = `plot::drawnStreamlines` (the drawn lines followed once, cut at the view's edges)), `export/cli_export`
> (hidden PlotWidget: NOTE a sent QResizeEvent makes a QOpenGLWidget create its context even when never shown → the CLI
> draws on the card too). Window: `window/export_dialogs`, `window/main_export.cpp`; tests answer via
> `questions.exportOptions` (the dialog, true = Export) and `questions.exportPath`. 1.x vs 2.0 on the same scene + CLI:
> elements / stagnation / surface CSV byte-identical. MP4 on the server: /usr/local/bin/ffmpeg.
> **V2-19 notes** (Help = 1.x's Help menu): `cpp/src/help/` — `guide_text` (the User guide's chapters as HTML; KEEP IT TRUE
> to the program: a feature that changes → its chapter too; the beaver's chapter and "Your computer…" come back with V2-20 /
> V2-21 / V2-22), `user_guide` (`help::UserGuideDialog`, kept by MainWindow, F1 = `showUserGuide(chapter)`; `openUrl` hook),
> `verification_dialog` (checks on its own 1-thread pool + a cancel flag per run, results via queued invokeMethod to a
> QPointer; figures one per event-loop turn; `setFiguresWanted(false)` / `openPath` for tests; report in
> dataFolder("verification")), `conventions_dialog`. `verify/report.h` now exports `sections / sectionTitle / sectionText /
> howHtml` (one wording for report and dialog). Modal Help dialogs go through `questions.modal` (tests capture them).
> Settings: 2.0's own (`app_info::SETTINGS_NAME`; "Flowy 2" at V2-25) + `app/settings_from_1x` (`copyFrom1xOnce` in
> main.cpp: shortcuts/*, export/*, recent_files, last_folder, surface/rho, plot/live_drag; never when FLOWY_SETTINGS_NAME
> is set; key `settings/copied_from_1x`).
> **V2-20 notes** (start and GPU): main.cpp = loading screen (`app/loading_screen`, not for check runs / FLOWY_NO_SPLASH) →
> `hardware::detect()` (`app/hardware`: OpenGL probe in an offscreen context with the plot's format, DXGI adapters on
> Windows, cpu, memory, screens; `strongerThanOpenGl` by vendor) → `gpu::startup()` decision (`app/gpu_mode`: onCard =
> gl.ok && `gpu/on_card` && no stale `SessionGuard` lock; a stale lock sets gpu/on_card false + `noteGpuCrash`) → window
> shown behind the splash → `PlotWidget::warmUp()` (`plot/plot_warmup.cpp`: frames with its own scene in the window's own
> context, `coverWarmUp` paints the empty plot over them, state restored exactly; the export picture step runs OUTSIDE
> paintGL — fieldPicture does makeCurrent/doneCurrent) → `warmedUp` → splash closes → recovery / crash note / benchmark /
> `--startup-check` (`dev/startup_check`). The processor draws when `!cardDraws()` (= !gpu_.ok || !onCard_): paintGL does
> `drawOnCpu` (grid AA like the shader, field cached by `CpuFieldKey`, animation) BEFORE the overlay. MainWindow:
> `setDrawOnCard` (box + View action + `gpu/on_card`), `updateGpuControls` (also holds / releases the guard),
> `showComputer`. The "Same as 1.x" comparison starts only when asked (`compareWanted_`; it made the first seconds
> stutter); `FLOWY_COMPARE_AT_START` / `--no-warmup` = as before V2-20. A test that kills Flowy leaves a stale GPU lock:
> the next run (same settings name) starts on the processor with a modal note.
> **V2-20a notes:** the loading screen continues INSIDE the window as `LoadingCurtain` (child of MainWindow over everything;
> not opaque to Qt's painting — no autoFill / WA_OpaquePaintEvent — so the plot under it still paints and warms up;
> it swallows keys / wheel app-wide while shown; delete it directly, a modal dialog's loop never runs a deleteLater).
> Warm-up ≥ 1.5 s of frames. Frame log: `PlotWidget::setFrameLog` / `frameLog()` (per frame: interval, paint, GPU pass,
> scale, handled background results via `EventTimer` in every invokeMethod handler + bands / scene / resize) →
> `dev/startup_check` explains late frames. Help → Developer → Startup check = `--startup-chain 1|2|3` (data folder
> `startup-check/a|b.json|txt`; runs 1–2 ask nothing, 3 shows `MainWindow::showStartupCheck`). Tests comparing card and
> processor pictures must force FLOWY_RES_SCALE=1 (dynamic resolution blurs the card's picture now and then).
> **V2-20a result:** his 10–15 s stutter after a start was **F5 = the VS Code debugger** (cppvsdbg: every new thread / DLL
> stops the program for a moment); started with `run-flowy2.bat` it is gone ("ordan açınca olmadı"). For anything about
> smoothness ask him to start with `run-flowy2.bat`, not F5. The startup check's runs are never under the debugger.
> **V2-21 notes** (the beaver = 1.x app/beaver): `cpp/src/beaver/` — `art` (= art.py pixel for pixel; golden
> `v221_beaver_art.json` + a compareWith1x part; Python's round = halves to even → `std::nearbyint`; numpy.roll wraps),
> `lines` (words from `cpp/data/beaver_lines.json`, resource ":/beaver/…", made by `python cpp/tools/gen_beaver_lines.py`
> from lines.py + faq.py — change a line in Python, run it, commit both; tests/test_cpp_skeleton.py checks), `bubble`,
> `beaver` (Beaver: states as 1.x `_s_*`, `advance(dt)` one step; QTimer 33 / 120 ms; qApp event filter: press → drag
> after 6 px, dialog keys; `drop(center)` for tests). Pulses: his line = `plot::drawnStreamlines` (the lines drawn now),
> the phase = the plot's pulse pieces (`PulseLines::phase`, `pulseClock`, `pulseSecondsPerPeriod`). PlotWidget got
> `dataAt`; MainWindow `header()`, `beaver()`, `setBeaverShown`, `startBeaverSession` (main.cpp, not in check runs),
> `tellBeaver` / `beaverScene` (remarks). He waits behind the `LoadingCurtain` (objectName; never raised over it). The
> menu's tour item came with V2-22 (`TOUR_READY`). A scratch demo on Xvfb that steps him by hand must stop his
> QTimer first (else his clock runs twice).
> **V2-22 notes** (the tour = 1.x tour.py + spotlight.py): `beaver/tour` (Tour: `tourSteps()` 19 Steps — text, target,
> waitEvent / waitValue, where, enter, allow, keys; next / back (undo to the step's `SceneModel::topId` mark, slider back)
> / notify / advance / end; the lock `allows(obj, event)` + `allowsKey`; `mayAdd` / `mayEdit` = the window's gates before
> a dialog opens), `beaver/spotlight`. Beaver: State::Tour (`tourGoto(feet)`, `sTour` glides there), dialogs ask_tour /
> tour_clear, `startTour(confirmed)`, the event filter blocks tourMouse events via `tourBlocks`, keys go to the tour first.
> The window tells (MainWindow::tellBeaver(event, value, dialog)): added (type key, from `beaverScene`), dialog_open
> ("add"/"edit" + the ElementDialog, property "tour_row") / dialog_closed ([accepted, changed]), edited, moved, mouse_mode
> (`setMouseMode`), view_mode (`Beaver::modeChanged`), setting (settingChanged), palette_drag / palette_drag_end.
> First start = qApp property "first_run" (`--first-run`) or no `beaver/tour_offered`; `forgetFirstStart`. Found on the
> way: the doublet alignment warning was never ported (V2-10 note) → `physics::doubletMisalignment` + the warning in
> checkScene; golden v203 now has check_scene in full (`dev::sameMessage`: numbers to 1e-6, an invalid scene's numbers
> not compared). ctest limits: TIMEOUT 300, QTEST_FUNCTION_TIMEOUT 150000 (2 tests at once on the 2-core server).
> **V2-22a notes** (lines into a channel's slow ends): (1) each PIXEL has its own speed floor (`pixelFloor`; shader
> `floorA` / `floorB`): max(2^-40 × p90 / N, `errPsi` × Σ|ψ terms| + `truncK` × Σ series truncation, `errW` × Σ|w terms|)
> — the float32 rounding (STREAM_ROUNDING 2 ulps per unit of size; measured ≤ ~0.5) may move a line ≤ STREAM_LINE_SHIFT
> 0.5 px / the speed by 12.5 %. `StreamPixel::mag / magW / trunc`; a series' head float 3 = its truncation bound (exact
> linear-only tile series: 0); `seriesAt` also sums Σ|b_j| r^j. Every new term type: add its |ψ| (× growth of its own
> rounding, e.g. a sector's exp: 1 + |exponent|) to mag, or the floor lies. The series' tolerance and the pulses
> (`pulseFloor`) keep the old 2^-12 floor. lineCover / arrowLevel / arrowCover take the floor as a parameter.
> (2) channel rows not in the view's series and not relative (`rel`) are SPLIT per tile (record float 1 = 2 / 3: the tile's
> side σ_t = ±1 = the side of its corner farthest from the row's line Im u = 0; float 10 = the tiles' mask, for every row
> record): log sin u = −iσu + log(iσ/2) + log(1 − e^{2iσu}) = `stableLogSin`'s branches exactly; the tile's linear part
> in dd (constant → psiT, slope → `tileLin` → b₁ of the tile's series, created even with no other terms); the pixel adds
> log(1 − q) (q = e^{2iσ_px u}) and, across the line, σ_px(−2iu + iπ). Doublets: cot u = −iσ − 2iσ q/(1 − q), w = 4 coef s
> q/(1 − q)². Far out the rows' linear parts cancel exactly in dd. `StreamTruth::coverage` takes the twin's floor and counts
> the rows' sizes when choosing double vs dd. Check with a sweep: twin vs dd truth, all presets + channel scenes × 20× out …
> 3000× in (10.6 M pixels, 0 differ); and count pixels the old floor drew that now fade.
> **A change that must not change the picture** (V2-06c): snapshot the twin AND the GPU before / after (every frame's
> records, tables, ψ_ref and every pixel's coverage / ψ / w / jumps; GPU via an offscreen context on Xvfb — link
> `CMakeFiles/flowy_core_resources_2.dir/.qt/rcc/qrc_shaders_init.cpp.o` or the shaders are empty) and `cmp` them.

---------------------------------------------------------------------------------------------------------------
## 1. The project in one paragraph

**Flowy** (formerly Potential Flow Lab) — an interactive 2D potential-flow simulator in Python (PySide6 + pyqtgraph, NumPy,
Numba, contourpy). It is Semester Project 1 of the **Aerodynamics** course (İzmir Institute of Technology, ME,
Fall 2026). Due **≈ 26 Nov 2026**: the program + a 4–6 page report + a user guide + a live demo. The assignment
asks for superposition of elementary flows with a GUI, streamlines, and verification cases; the owner wants
far more: a polished, downloadable Windows tool (exe in a zip), animation, presets, undo / redo, export,
built-in verification, a mascot. Repo: `github.com/Tunay1354/potential-flow-lab` (private), branch `main`,
~110 commits. The assignment's verification cases are the scenes in `presets/1 Verification cases
(assignment)/` (case 5 = save → reopen → same list and same plot). The assignment PDF is **not** in the repo —
ask him for it when exact wording matters (e.g. for the report or the final check).

---------------------------------------------------------------------------------------------------------------
## 2. The owner and how to work with him

- **Mahmut Tunay Bacaksız**, 4th-year ME student. **Not an experienced programmer**: you write all code; he
  pulls with **GitHub Desktop** and runs it in **VS Code** on **Windows** (venv in `.venv`, `python main.py`).
- **Language**: reply in **Turkish**, but keep **every technical term in English** (his department teaches in
  English; he doesn't know the Turkish terms). Code, comments, UI text, commit messages, the beaver's lines:
  **English**. He writes quickly, informally, with typos — read for intent.
- **"feedback ver" / "kodu elleme" / "programı elleme"** = analyse, explain, propose — **do not change code**.
  Throw-away analysis / mock-up scripts in a scratch folder are fine (he liked seeing mock-ups and GIFs first).
- **One package of work = one commit, pushed to `main`**, so each package can be reverted alone (GitHub
  Desktop → History → right click → Revert). In the same commit update `ROADMAP.md` (what was done, numbers),
  `README.md` (usage, folder table) and the **Current status** section of this file.
- Tell him explicitly: what changed, **how to see it** ("Pull, open the program, click …"), and whether a
  **new pip package** is needed (then: `pip install -r requirements-dev.txt`). Short bullet lists, then a
  natural next step. He likes screenshots / short videos of the GUI (rendered offscreen, see §6).
- **Big or ambiguous work: propose options first and let him choose** (he often answers "do all of it").
  Small, clear fixes: just do them. When he asks "what's left?", give the ordered list from ROADMAP.
- He tests on his own PC and sends screenshots of problems. Things only verified offscreen should be named as
  such ("I couldn't test this on Windows").
- His screen: 1920×1080 at **125 %** → **1536 × 864 logical px**. The window must fit; side panels ~320 px.
  Light "drafting paper" theme by default, dark theme too.
- Git hiccup seen once: GitHub Desktop "Can't find potential-flow-lab" (folder moved) → Locate… or Clone Again;
  after a fresh clone the venv must be rebuilt (`python -m venv .venv`, activate, `pip install -r
  requirements-dev.txt`).
- Decisions he made: the exe is built **last** (fallback: source zip + install notes, or demo from his laptop);
  dye rake and Joukowski airfoil are "maybe"; the beaver speaks **English**; the beaver's name "Psi" is a
  placeholder (`app_info.MASCOT_NAME`: change it there only).

---------------------------------------------------------------------------------------------------------------
## 3. Running, testing, checking

```
python main.py                     # GUI (python main.py scene.pflow opens a scene)
python main.py --first-run         # start as a first-time user (the beaver offers the tour)
python -m pytest -q                # all tests (~50 min on this 2-core server: run in the background); offscreen GUI
python main.py --verify            # verification report → verification/ (108 checks, must stay 108 / 108)
python main.py scene.pflow --figure out.png --data out.csv     # export without a window
python scripts/benchmark.py --full --out benchmarks/NAME.json             # speed of everything (he runs it on Windows)
python scripts/benchmark.py --baseline                                    # smoothness (fps, 1 % low) → benchmarks/v2_baseline_1x.json
python scripts/streamline_quality.py   /   python scripts/smoothness.py    # measurements
```
- **Before every commit: full test suite green and verification 108 / 108.**
- Tests write to Qt's test folders (`QStandardPaths.setTestModeEnabled(True)`) and set
  `beaver/tour_offered = True` (no first-start question during tests) — keep that in `tests/conftest.py`.
- Requirements: `requirements.txt` (PySide6, pyqtgraph, numpy, contourpy, numba, pillow, imageio-ffmpeg),
  `requirements-dev.txt` (+ pytest, pyinstaller). Python 3.13 here; he has a recent 3.x on Windows.

---------------------------------------------------------------------------------------------------------------
## 4. Where things are (details: README folder table)

- `physics/` — **no Qt**. Elements (`elements/`: uniform, source/sink, vortex, doublet, sector flow, symmetry
  wall), superposition (`field.py`), method of images incl. corners π/k and channels in closed form
  (`images.py`), scene validation → errors / warnings / notes (`validation.py`), Numba kernels with NumPy
  fallback (`kernel.py`, `warmup.py`), evenly spaced streamlines (`streamlines/`: Jobard–Lefer + RK4, pan
  cache), stagnation points (Newton) + dividing streamlines (`stagnation.py`), where fluid comes from = what a body is (`origin.py`), solid
  bodies map (`bodies.py`), body surfaces / Cp / pressure force / Kutta–Joukowski (`surface.py`), particles and
  pulse travel times (`particles.py`), verification (`verification.py` analytic, `program_checks.py` the
  program's own numerical results; every check has a `how` text).
- `model/` — scene model with undo / redo (`scene_model.py`), `.pflow` JSON format (`scene_file.py`), plot
  settings saved with a scene (`plot_settings.py`).
- `app/` — GUI. `main_window.py` + mixins in `app/window/` (layout/docks, menus + shortcuts, files, exporting,
  status bar + scene check popup `issues_popup.py`). The plot: `app/canvas/canvas.py` (`PlotCanvas`) with
  independent **layers** (`PlotLayer` hooks: theme, scene, view, drag …): streamlines, stagnation, field maps
  (φ, |V|, Cp), elements, particles / pulses animation, solid bodies, surface pressure.
  Also: `surface_panel.py`, `export/` (figure PNG/SVG/PDF, data CSV, animation GIF/MP4), `cli/` (command line
  + verification report HTML/MD/CSV), `verification_dialog.py` (Help → Run verification, with "how it is
  computed" per check), `errors.py` (log file, error window, crash file), `recovery.py` (autosave + restore after
  a crash), `beaver/` (the mascot, §5), `chrome/` (header, cards, palette, fonts), `theme.py` (all colours and
  sizes).
- `app_info.py` (root) — the program's name / subtitle / version, the beaver's name (`MASCOT_NAME`) and the logger
  name (`LOGGER`): the ONLY place to rename them (window, files, reports, exe, settings folder …/IZTECH/<APP_NAME>).
  Never write a name as text elsewhere.
- `presets/` scenes (folder = menu group), `assets/` (fonts, icons), `packaging/build_exe.spec` (exe),
  `scripts/` measurements, `benchmarks/` (his last full measurement), `tests/`.

---------------------------------------------------------------------------------------------------------------
## 5. What has been built (short history; details in ROADMAP)

- **24–26 Oct** — physics core (4 elementary flows, walls with images, sector flow), evenly spaced
  streamlines, scene model with undo / redo, File menu + presets, Numba speed-up (≈ 60 fps pan),
  stagnation points + dividing streamlines, the drafting-paper theme, dockable panels, plot mouse modes
  (Select / Move / Pan) + changeable shortcuts, export (figure + CSV), field layers (φ, |V|, Cp).
- **27 Oct** — code restructured into `app/canvas` layers (pixel-identical before / after), more speed,
  animation (Particles, Pulses), Solid bodies layer, GIF / MP4 export, many user fixes.
- **28 Oct** — Solid bodies made zoom-independent (4 root causes, see §7), Surface pressure (Cp on bodies and
  walls, panel with lift / drag vs Kutta–Joukowski), command line + `--verify` report, Help → Run
  verification, clickable scene check in the status bar, error log + error window, autosave / recovery,
  CLAUDE.md, the beaver stage 1 (pixel art, behaviour on the plot).
- **29 Oct** — the beaver stage 2: click = menu / drag = carry, **P = questions & answers**, first-start
  **tour** that makes the user add a uniform flow and a doublet, edit, move, animate; ends on an empty plot.

**The beaver (`app/beaver/`)** — a pixel-art beaver with a red bandana, drawn by code from shapes (`art.py`, so
every rotation / size is crisp), speech bubble typed letter by letter (`bubble.py`: "drafting card" look since 29 Oct —
thick ink frame, stepped corners, shadow, header name + tag, IBM Plex Mono text, buttons with the main one in the
plank colour; dialogs with choices / buttons), English lines (`lines.py`, 80 situations, ~570 lines, {name} = his name, random without quick repeats; PRIORITY
decides what may wait vs be skipped so no line is cut off), Q&A (`faq.py`), tour (`tour.py`, 19 steps,
`spotlight.py` highlight). Behaviour (`beaver.py`): sits on the ruler right of Help; Static mode = glass in
front of the plot (screen-fixed); Particles = a tracer in the real flow (data-fixed; dizzy in a free vortex,
swallowed by a sink, stuck at a stagnation point, bored if very slow); Pulses = knocked along his streamline
by each pulse (runs off if pulses are very slow); goes home by hopping to the ruler and walking. Never in
exports; only his own pixels take clicks; wheel passes to the plot; View → Beaver turns him off.

---------------------------------------------------------------------------------------------------------------
## 6. How to look at the GUI yourself (offscreen)

```python
import os; os.environ["QT_QPA_PLATFORM"] = "offscreen"
from PySide6.QtCore import QStandardPaths; QStandardPaths.setTestModeEnabled(True)
from PySide6.QtWidgets import QApplication
app = QApplication([])
from app.main_window import MainWindow
from app.startup import setup_application
setup_application(app)
w = MainWindow(); w.setFixedSize(1536, 830); w.show()      # his logical screen size
# … processEvents for ~1.5 s, drive the beaver with w.beaver.advance(dt), the animation with
# w.canvas.animation.advance(dt) …
w.grab().save("shot.png")
```
Frames grabbed this way can be turned into an MP4 with `imageio_ffmpeg.get_ffmpeg_exe()` to show him motion.

---------------------------------------------------------------------------------------------------------------
## 7. Problems we hit and how they were solved (do not relearn these)

Physics / numerics
- **Solid bodies depended on zoom** (ROADMAP 14d–14e, "Kök neden 1–4"): (1) a weak source's stagnation point
  is very close (m/2πU) → Newton seeds also at each element's own scale; (2) the doublet open / closed decision
  and the scene warning must be the **same test** (`doublet_alignment`, ALIGN_TOL_DEG = 0.5°); (3) leak tails of
  nearly closed doublets → a body whose fluid goes far is not a body, inner branches act as barriers, slivers
  absorbed; (4) small half-body surface branches lost inside the tracer's singular radius → finer tracer near
  singular points. Rule (`open_elements`): a source / doublet the free stream passes THROUGH makes no body.
  **Any change there: run the random multi-view comparison against a reference map (ROADMAP 14e) first.**
- **Two very close half-bodies merged** in Surface pressure → traced side test only where the grid shows two
  body regions (`surface._surface_parts`), regions never joined directly.
- **φ lines across a vortex branch cut** had a gap → Δφ chosen so 2Γ is a multiple, lines drawn as zeros of
  sin(πφ/Δφ), each point Newton-snapped (`vortex_step`, `fields`).
- **ZeroDivisionError in Newton** when a seed lands exactly on a singular point (free vortex centre, view symmetric about it) → `kernel._at_singularity` makes that seed NaN.
- **ZeroDivisionError at a corner of two walls** (velocity exactly 0) → `kernel._direction` returns NaN.
- **Minutes per picture with 3 walls at random angles** (found by `scripts/random_test.py`): walls that do not tile
  the plane multiply the images at every level (185 364 after 16) → `images.MAX_IMAGES` (600, now 200); the rest of the time
  was ψ summed element by element in Python → `batch_complex_potential` per type, like the velocity (`field._group_sum`).
- **A lifting cylinder boxed in by 4 walls: ~1–4 fps, zoom froze** (he found it): a rectangle went through the
  generic image BFS (1088 images, capped). Now `images._channel` = channel + 0 / 1 / 2 walls across: rows in closed
  form, mirrored in a wall across, repeated every 2L with `PeriodicRow.shift / count` (a few copies; kernel
  `_cot_sums`, one exp for all copies); Σm = 0 required in a closed box. Large arrays (field grids, φ lines) are
  summed by the kernel (`field._summer`, `kernel.potential_many`). Generic MAX_IMAGES = 200.
- **Closed channel zoomed out: no stagnation points at 10×, 8 false ones at 100×** (his first random-test run):
  the flow dies out like e^(−πx/H), the view's median speed → 0. Speed scale = max(median, 1e-6 × `_scene_speed`)
  and `_above_noise` (NOISE_FLOOR = 1e-12) in `stagnation.py`. Random-test checks use the same scene floor.
- **Bodies 10⁵ apart: Surface pressure minutes then out of memory** (seed-2 run): one search box round all bodies →
  `surface._groups` (GROUP_GAP), each group its own box; `origin._trace_staged` first stage ≤ MAX_STAGE_SPAN scales.
  **Source in a 45° sector: body missing at Fit** (flow ∝ r³ in the corner, dividing lines stopped at once) →
  `free_trace(..., slowest)` from `flow_features`. Particles that cross into a body by a step's error → respawned.
- **Stagnation point in a 90° walled corner** is a *triple* zero of w (w ∝ z³) → position only defined to
  (1e-16)^(1/3) ≈ 5e-6; verification tolerance 1e-5 for that reason. ψ constancy along drawn lines: 0.2–0.3 % of
  the line spacing, tolerance 1 %.

GUI / Qt
- View jumping ~40×/s at some window sizes (axis label width ↔ aspect lock) → axis text space only grows.
- 125 % display scale: a doubled dark line at the plot's right edge → plot background cache off (`CacheNone`).
  With the GPU the same line came back (an OpenGL frame keeps nothing) → `PlotView.drawBackground` fills it all.
- Plot settings panel overflowing when a note made a label long → notes on their own line.
- Surface panel: graph jumped on hover, ring jumped between curves → fixed ranges, nearest point on screen.
- **Animation slow with several layers (23 fps, 26–29 ms per frame)**: the items cached as pictures while
  animating (DeviceCoordinateCache) live in QPixmapCache, default limit 10 MB — plot-sized pictures did not fit,
  so every frame redrew everything. `canvas.ensure_pixmap_cache()` raises the limit when animating (frame 4–5 ms).
- **Stale streamlines after a drag in Pulses** (pieces of the old position stayed): a cached item picture was not
  refreshed by Qt on new data → `layer.drop_picture` on sigPlotChanged / sigImageChanged (cache off and on).
- **Pulses 27 fps at a 144 fps cap (61 at 60)**: the timer drew frames faster than the window could show them →
  `AnimatedLayer.frame` skips a tick while `TrailItem.shown` is False (≤ 6 ticks).
- **GPU animation picture 1.25× too large / shifted at 125 %**: QPainter.combinedTransform() on the GL viewport
  already contains the screen scale → map the corners with `plot.viewportTransform()` (logical px) instead.
  Test GL things also with QT_SCALE_FACTOR=1.25 on Xvfb.
- **Thick lines far zoomed in with the GPU**: Qt's GL paint engine limits the inverse scale of cosmetic pens (> ~1e4 px per item unit) → items keep view-sized local coordinates (`ScaledCurve`, `PaperGridItem`). Any new line item on the plot: use ScaledCurve, not pg.PlotCurveItem.
- **Lines cut off far zoomed out**: one stagnation-speed threshold for all cache levels → per level.
- **Fans at full speed / no lines at far zoom (1 Nov)**: probes round stagnation points traced with a tiny step across
  3× a huge view (18–66 s) → `_probe_region`; far in, Solid bodies traced across the whole body box with the view's
  step and sampled 11 M barrier points in the GUI thread → `_trace_staged`, `_clip_segments`. Wheel at a zoom limit slid
  the view (pyqtgraph cuts round the asked range's middle) → own clamp in `PlotViewBox.scaleBy`. Old-level jobs
  were never cancelled → level-based cancel in `StreamlineLayer`.
- Particle trails stayed on an empty page (last steps redrawn every frame) → no step without flow + clear.
- **Pulses + zoom far + Fit crashed** (1 Nov, also without GPU): the drawn lines still belonged to the old view and
  were cut into pieces of the new view's 2 px → hundreds of millions → `pulse_layer`: only lines near the view, at
  most MAX_PIECES. Anything cut / sampled "per pixel" must be bounded by the view, never by the scene / old lines.
- **Exceptions in Qt slots / paint events** go to `sys.excepthook` → `app/errors.py` logs them and shows one
  window per distinct error (no floods). Background threads (QThreadPool) never touch widgets; results and
  errors come back through signals.
- **The exe has no console**: `sys.stderr` is None there → never rely on `print`; use the program's logger (`logging.getLogger(app_info.LOGGER)`).
- **Microsoft Store Python** redirects files under %LOCALAPPDATA% into its package folder: anything opened in
  the browser / Explorer goes through `paths.outside_path`.
- Recovery after a crash: each session holds a `QLockFile`; a copy whose owner is gone = a crashed session.
  The same for the crash file (`errors`, crash-<pid>.txt) and the GPU guard (`gpu.SessionGuard`).
- **Space / Esc are window shortcuts** → in the beaver's tour / dialogs they are taken via `ShortcutOverride`
  (not while a text field or a modal dialog has the keys).
- Beaver: a press is a click until the mouse moves > 6 px; the sprite has a mask (clicks through transparent
  pixels); rotated pixel art is re-rasterized from shapes (never rotate the bitmap).

---------------------------------------------------------------------------------------------------------------
## 8. Current status and what comes next (keep this section up to date)

- **Done: ROADMAP 1–23** (2 Nov 2026; 22 = only the header: no REV, the SHEET pill `chrome/header.SheetTag`;
  23 = the random test, seeds 2 and 3 clean on his PC after the fixes 23.2–23.6). Tests green, verification 108 / 108. The full history with measured numbers is
  in ROADMAP (Turkish); this section keeps only what the next session needs.
- **Item 21 = cleanup in 13 packages** (one commit each, ROADMAP 21.1–21.13; he tested between them). Behaviour
  unchanged — checked by snapshots (bit / pixel identical before / after) — except the bugs found on the way:
  Pulses + zoom far + Fit crashed (`pulse_layer`: only lines near the view, MAX_PIECES) · GPU on → dark line at the
  plot's right edge (`PlotView.drawBackground`) · Store Python: Open log folder / full report opened nothing
  (`paths.outside_path`) · no note in the log after a killed session, two programs shared crash.txt (crash-<pid>.txt +
  lock) · a scene restored after a crash skipped the slider limits · `program_checks` raised on a doublet turned
  against the flow. **None of these is confirmed on Windows yet — ask him.**
- **Snapshot method for any change that must not change results** (scripts lived in the session scratchpad
  `check/`; recreate them when needed): keep the old source with `git archive HEAD physics model app app_info.py
  presets assets | tar -x -C OLD` (never git stash), run the same script with `SRC=OLD` and without, compare
  exactly. Used: streamline engine (186 pictures), analysis (1155 items: stagnation, bodies, surfaces, Cp, forces,
  particles), verification numbers (75), plot pixels (presets × 3 layer sets × 2 themes = 126), pulse pieces,
  the whole window (light / dark; only the status bar's ms differ).
- **Subsystems in brief** (details in ROADMAP 20.x): GPU box = restart (`app/restart.py`, `--resume`; scene and
  state come back); on a laptop with NVIDIA the program relaunches itself once with SHIM_MCCOMPAT
  (`gpu.relaunch_on_strong_card`; an in-process switch does not work); OpenGL is only asked in a child process
  (`main.py --probe-gpu`); GPU slider limits `gpu.GPU_LIMITS` + measured particles; the program starts EMPTY
  (`MainWindow.START_SCENE = None`; tests/conftest sets the lifting cylinder); zoom limits 1e4 × Fit
  (`canvas.ZOOM_RANGE`); multi-core `physics/parallel.py` (`PFL_THREADS`; this server has 2 threads → run tests
  with PFL_THREADS=4 to exercise it); loading screen + first-start signature (`app/startup.py`, `app/splash.py`);
  the tour locks the window (`Step.allow`, `Tour.allows`, keys via ShortcutOverride) and can go back
  (`Tour.back` undoes to the step's mark); beaver remarks via `Beaver.remark` (`REMARK_CHANCE`, `REMARK_GAP_S`).
  Offscreen notes: after a modal dialog call `activateWindow()` before shortcuts; a real double-click is press,
  release, double-click, release. OpenGL tests: `Xvfb :99 &`, DISPLAY=:99 QT_QPA_PLATFORM=xcb
  PFL_GPU_ALLOW_SOFTWARE=1 (add QT_SCALE_FACTOR=1.25 for his 125 %).
- **His reference files** (assignment docx, his notebook photos, Anderson chapters) were in the session
  scratchpad `reference/` only — never in the repo (the book must not go in); ask him again when needed. His
  notes' rotating cylinder uses clockwise Γ (as Anderson); the program keeps Γ > 0 ccw and writes the course's
  value as Γ_cw (Sign conventions dialog, verification table).
- **Waiting for his Windows check**: the bug fixes above; 20.7H zoom (fast wheel to both limits with GPU, wheel
  at the limit, Fit); 144 fps in Pulses / Particles; the tour from start to end; the beaver's feel.
- **Next, in this order**:
  (22 and 23 done, see above; he may run one --quick random test on the final code) →
  24 packaging — **24.1 done (A, the zip)**: `.github/workflows/windows-build.yml` builds on windows-latest and
  checks the exe itself (`--verify` 108 / 108, `--figure`, window 90 s with no ERROR in the log); a `v*` tag →
  GitHub Release with the zip (`packaging/release_notes.md`); APP_VERSION 1.0.0; icon from the logo
  (`packaging/make_icon.py`). This server reaches the GitHub API through the proxy (curl api.github.com: runs,
  jobs, logs) but cannot delete refs (403; the old `ci-try` branch is left for him to delete). C (installer)
  done too (24.2, `packaging/installer.iss`; the workflow installs it silently, verifies the installed exe,
  checks the .pflow link, uninstalls). He tested the zip on 6 PCs: no error. **24.3 (submission zips)**: the
  Release now holds only `Flowy-v1.0.0-portable.zip` and `Flowy-v1.0.0-setup.zip`, each the complete hand-in
  (`packaging/make_submission.py`): one folder `ME470_Project1_300203046_Bacaksiz/` with `1_Report.pdf`,
  `2_User_Guide.pdf` (from `submission/`, placeholders until the real PDFs are committed there), `3_Program\`,
  `4_Source_Code\`, `5_Verification\`, `README.txt`. 24.4 (his review): program folder `Flowy 1.0.0\`; source =
  only `make_submission.SOURCE` (program + tests + one requirements.txt; no CLAUDE/ROADMAP/README.md, .github,
  packaging, scripts, benchmarks); verification.html has its figures inside (data: URLs) + `figures\`, .md/.csv in
  `other_formats_optional\`; a 10th verification scene `10_sector_90.pflow` (3 sector checks) → **108 / 108**. **He wants the version to stay 1.0.0**: when the report and the
  guide are done, run the workflow with "release" again — the same Release's zips are replaced. Original plan: **he chose both A (zip: Flowy\Flowy.exe + _internal\) and C (Inno Setup installer: Start menu,
  .pflow association, uninstaller)**, version 1.0, GitHub Releases, test on a PC without Python, SmartScreen note
  ("More info → Run anyway"). To do there: bundle imageio-ffmpeg's ffmpeg binary in the spec; Numba's cache goes to
  %LOCALAPPDATA%\numba by itself; settings (registry …\IZTECH\Flowy) and data (%LOCALAPPDATA%\IZTECH\Flowy) are per
  user, the same for A and C, kept across updates; the exe has no console (the CLI prints nothing, exit codes work);
  `startup.prepared_signature` sees no physics/*.py in the exe → only the version decides "first start" there →
  25 report + user guide **done** (3 Nov: his PDFs in `submission/`, Release v1.0.0 rebuilt with them; report body
  8 pages, he accepted it over the 4–6 asked) → 26 final check against the assignment text, item by item → 27 demo
  rehearsal.
- **Maybe** (not dropped): dye rake (streaklines), Joukowski airfoil (conformal mapping, Kutta condition).
- Suggestions he did not take yet: GitHub Actions (Windows tests + automatic exe), test on another PC, macOS.
