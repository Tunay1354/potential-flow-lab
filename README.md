# Flowy

Interactive 2D potential-flow simulator (Aerodynamics semester project, IZTECH Mechanical Engineering).

**Durum:** ROADMAP 1–21 tamam (fizik, streamline'lar, duvarlar, sector flow, undo / redo, stagnation point'ler,
alan katmanları, animasyon, export, Solid bodies, Surface pressure, GPU, `--verify` 108 / 108, kunduz, kod
temizliği). Sıradaki işler ve her paketin ayrıntısı: `ROADMAP.md`. Programın kullanımı: **Help → User guide (F1)**.

**Flowy 2.0 (branch `v2`, Aralık 2026):** aynı program C++'ta, oyun motoru gibi bir çizimle (her kare GPU'da,
45 fps'in altına hiç düşmeden). Plan, kurallar ve paketlerin durumu: `ROADMAP_V2.md`. 2.0 bitene kadar bu
klasördeki Python 1.x çalışmaya devam eder (`python main.py`).

### Flowy 2.0'ı (C++) derleyip açmak

Bir kez kurulacaklar (ayrıntılı adımlar `ROADMAP_V2.md` → "Geliştirme ortamı"): **Visual Studio Build Tools 2022**
("Desktop development with C++"), **CMake** (PATH'e eklenmiş), VS Code'a **C/C++ Extension Pack**, **Qt 6.12.1 →
MSVC 2022 64-bit** (resmi Qt installer, `C:\Qt`).

1. GitHub Desktop: branch **`v2`**, Pull.
2. VS Code: **File → Open Workspace from File… → `Flowy.code-workspace`** (bir kez; VS Code klasörü açınca da
   önerir). CMake Tools preset sorarsa **`windows-dev`**.
3. **F5** (Run and Debug'da "Flowy 2.0 (C++)" seçili): değişen dosyalar derlenir, program açılır. İlk derleme
   birkaç dakika, sonrakiler saniyeler. Derlenenler `C:\flowy-build\windows-dev\` klasörüne gider (repo temiz
   kalır). "Flowy 1.x (Python)" seçeneği eski programı açar.
4. VS Code'suz: repo klasöründe **`run-flowy2.bat`**'a çift tıkla (aynı derleme + açma). **Akıcılığa bakarken
   bununla aç**: F5 programı debugger altında açar; debugger bağlıyken Windows her yeni thread / DLL'de programı bir an
   durdurur → ilk 10–15 s gözle görülür takılma (V2-20a'da ölçüldü; exe'de yok, çünkü exe hiç debugger altında
   çalışmaz).
5. C++ testleri: Ctrl+Shift+P → "Tasks: Run Task" → **Flowy 2.0: tests**.
6. Akıcılık ölçümü (V2-04'ten): Run and Debug'da **"Flowy 2.0: benchmark (screen refresh)"** veya **"(unlimited)"** →
   ~2 dk kendi kendine pan / zoom yapar (fareye dokunma), sonuç penceresi + `C:\flowy-build\benchmark-*.json`.
   Program içinde: **Help → Developer (2.0) → Smoothness benchmark…**; hareket ederken **F3** = frame rate meter; **Help → Developer (2.0) → Check the GPU
   against the CPU**: o anki görünüm ekran kartında çizilip C++ hesabıyla piksel piksel karşılaştırılır.
   **Help → Developer (2.0) → Save a GPU report…** (V2-06e): aynı karşılaştırma tile tile, kartın ara değerleriyle (ψ, hız, tile, tablo),
   pencerenin kendi OpenGL durumunda; Belgeler\Flowy GPU report\<tarih> klasörüne (report.txt, diff.png, frame.json …).

Şu anki 2.0 penceresi (V2-13): **1.x'in penceresi** — ahşap header (SHEET pill, GPU kutusu, ▾ Graphics card
paneli: hangi kart, canlı fps, Frame rate, program bilgileri), cetvelde File · Edit · Elements · View · Presets · Help,
solda ADD paleti (başlığından sürükle: öbür yana geçer), ortada plot kartı (Static / Particles / Pulses, Select / Move /
Pan, Fit, Export; altta SCENE · ELEMENTS · VIEW · FILE), sağda Elements ve Plot settings dock'ları (sola / sağa taşınır,
yerleşim saklanır, View → Panels → Reset layout), status bar (fare altındaki u, v, |V|, Cp, φ, ψ; scene check; fps).
**Sahne düzenleme** (V2-14): ADD paletinde bir elemana tıkla → Add diyaloğu (varsayılan değerler, konum görünümün ortası;
işaret radyo düğmeleriyle: Source / Sink, Counter-clockwise / Clockwise; altında canlı ipuçları ve sahneye ne yapacağı —
hata varsa düğme "Apply anyway"), ya da paletten plot'a **sürükle-bırak** (soluk sembol + koordinat; Shift = ızgaraya
oturt) → diyalog o konumla açılır. Elements listesinde: kutucuk = gizle / göster, çift tık / Enter / Edit… = düzenle,
Duplicate (Ctrl+D, (0.5, 0.5) kayık), Delete / Backspace; Elements menüsünde de hepsi + "Delete all elements", File →
Clear all. **Her değişiklik geri alınabilir**: Edit → Undo / Redo (Ctrl+Z / Ctrl+Y, Ctrl+Shift+Z; menüde ne geri
alınacağı yazıyor), preset yüklemek de tek adım. Plot'ta fare modları (bar'daki düğmeler, **V / M / H**): **Select**
(tıkla = eleman / stagnation point seç, seçilen parlar; üst üste semboller tıkladıkça sırayla), **Move** (elemanı
sürükle: streamline / φ / renk bantları her karede onunla, stagnation point / dividing streamline / body işlemcinin
yetiştiği hızda; Plot settings → Computation → **While dragging** (V2-14a): *Everything live* / *Hide stagnation &
bodies* (bunlar sürüklerken gizli, bırakınca çizilir) / *Freeze until released* (plot donar, soluk sembol gideceği yeri
gösterir, bırakınca her şey çizilir); Shift =
ızgara, **Esc** = geri koy, bırakınca tek undo adımı "Move …"), **Pan** (hiçbir şey seçmez). Tekerlek zoom'u yumuşak
(her çentik ~0.1 s'de akar). **Edit → Keyboard shortcuts…**: bütün kısayollar değiştirilebilir (aynı tuş iki komuta
verilemez; "Reset all to defaults"), program kapanınca saklanır. Boş yere tık / Esc = seçim kalkar.
**Dosyalar** (V2-15): File → New / Open… / Open recent / Save / Save as… (pencereye .pflow sürükle-bırak da açar);
kaydedilmemiş değişiklik varsa sahne değişmeden / pencere kapanmadan sorar. Status bar'daki scene check (✓ / ⚠ / ✖)
tıklanınca bütün sorunları listeler (satıra tıkla = eleman seçilir). Bütün diyaloglar programın stilinde (kahverengi başlık
çubuğu, programın ikonları, ana düğme kahverengi; V2-15a). Kaydedilmemiş sahnenin kopyası birkaç saniyede bir
veri klasörüne yazılır; program çökerse açılışta "Restore unsaved scene" sorar. Log: `%LOCALAPPDATA%\IZTECH\Flowy 2
(development)\logs\flowy.log` (Help → Open log folder); beklenmeyen bir hata programı kapatmaz, bir pencere söyler.
**Surface pressure** (V2-16): Layers → Surface pressure (Cp on surfaces) = body yüzeyleri ve duvarlar Cp renginde + "Cp
surface" lejandı; solda **Surface pressure paneli** açılır (View → Panels'ten de): yüzey seç, eksen (θ / x / s), Cp
grafiği (silindirde analitik eğri kesikli), üstünde gezinince plot'ta halka, altında lift / drag ↔ Kutta–Joukowski /
d'Alembert, ρ. **Computation → Cp reference**: V∞ ya da Custom V_ref (sahneyle kaydedilir); V∞'suz sahnede Layers'ta
"set V_ref…" notu, lejant kartına tıklamak da oraya götürür.
**Animasyon** (V2-17): plot'un üstündeki bar'da (ya da View menüsünde) **Static · Particles · Pulses**. Particles = akışla
taşınan, hıza göre renkli, sönen izli parçacıklar; Pulses = çizilen streamline'lar boyunca yerel hızla koşan parlak
dalgacıklar. **Space** = durdur / devam. Plot settings → Particles (Count, Speed, Trail length) ve Pulses (Speed, Pulse
length, Spacing). Animasyonda streamline'lar soluk, sağ üstte hız lejandı. Sürüklerken: While dragging = Everything live /
Hide → animasyon akar, Freeze → donar.
**Export** (V2-18): File → **Export figure… (Ctrl+E)** / **Export animation… (Ctrl+Shift+E)** / **Export data (CSV)…**,
ya da bar'daki **Export ▾**. Figure = ekrandaki plot eksenleriyle: PNG (1–4×), SVG / PDF (eksenler, yazılar, semboller
vektör; streamline / φ / renk katmanları 4× resim); arka plan (Plot color / White / Transparent), "Axes on all four sides",
koyu temada "Light colors (for printing)". Animation = Particles / Pulses kare kare: GIF (programın kendi encoder'ı) ya da
MP4 (H.264; **ffmpeg** gerekir: exe'nin yanındaki `ffmpeg.exe` — V2-25 koyacak; geliştirirken 1.x'in `.venv`'indeki
imageio-ffmpeg ya da PATH; `FLOWY_FFMPEG` ile başka bir yer). Data = elements, stagnation points, streamlines in view,
velocity field (ızgara), surface pressure tabloları (1.x'in CSV'si: Excel için UTF-8 BOM; Türkçe Excel'de "Semicolon ;").
Surface pressure panelinde **Export CSV…**. Seçimler ve son klasör hatırlanır. Pencere açmadan: `Flowy sahne.pflow
--figure f.png|svg|pdf --data d.csv [--tables all|elements,stagnation,streamlines,field,surface] [--view x0,x1,y0,y1]
[--layers +bodies,-markers | streamlines,bodies] [--width PX] [--height PX] [--scale 1–4] [--background
white|paper|transparent] [--dark] [--vref V] [--grid N] [--separator ,|;|tab]` (çıkış kodu 0 = yazıldı, 2 = yanlış
argüman / dosya okunamadı).
Henüz gelmeyen özelliklerin düğmeleri soluk, tooltip'inde paketi yazıyor. Plot: OpenGL (sol sürükle = pan,
tekerlek / sağ sürükle = zoom, **F** = Fit, zoom 10 000× limitli; grid, eksenler, elemanların sembolleri ve duvarlar,
**streamline'lar** her pikselde çok seviyeli ψ çizgileri olarak, duvarlı sahnelerde method of images ile; kart
zorlanırsa dynamic resolution; **φ çizgileri** (kesikli, streamline'larla akış ağı) ve **\|V\| / Cp renk bantları** +
legend da her pikselde; streamline'larda **yön okları** (pan'de kaymıyor, zoom'da yumuşakça girip çıkıyor);
**stagnation point'ler** (⊗, tıkla = seç: koordinatlar + dividing streamline'lar), arka planda
hesaplanıyor), **Solid bodies** (body'lerin içi dolu + taralı, kenarı yüzey boyunca), **View → Frame rate**: ekranın yenileme hızı (vsync) / Unlimited. Komut satırı: `Flowy [sahne.pflow] [--theme dark] [--fps unlimited] [--fps-meter]
[--view x0,x1,y0,y1] [--density D] [--benchmark DOSYA [--seconds S] [--quit]] [--screenshot DOSYA [--gpu-panel]] [--gpu-check] [--gpu-report KLASÖR] [--layers streamlines,arrows,phi,speed|cp,stagnation,dividing,bodies,surface] [--animate particles|pulses] [--selftest] [--verify KLASÖR [--no-figures]]`.
**Help** (V2-19, 1.x'in Help menüsü): **User guide (F1)** — açık kalabilen pencere: solda bölümler, sağda metin (2.0'a
göre güncellendi), arama (Enter = sonraki), kısayol tablosu o anki tuşlarla, "Save as web page…"; **Sign conventions** —
her eleman için kodla çizilmiş şekil, complex potential, + / − anlamları, basınç ve kuvvetler; **Run verification…** —
108 kontrol arka planda, sonra 10 sahnenin figürleri; ağaç (bölüm → sahne → kontrol), sağda "nasıl hesaplandı" (theory,
program, tolerance, sayılar) ve sahnenin figürü; Open full report / Open folder / Save report to… / Run again (rapor
programın veri klasöründe `verification\`); **About**. Komut satırında aynı rapor: `Flowy --verify KLASÖR`.
**Ayarlar**: 2.0'ınkiler 1.x'inkilerden ayrı (iki sürüm aynı PC'de birbirini bozmaz); ilk açılışta 1.x'in kısayolları,
export seçimleri, Open recent, son klasör, ρ ve sürükleme ayarı bir kez kopyalanır (`app/settings_from_1x`).
**Açılış ve GPU** (V2-20): 1.x'in loading ekranı (logo, ne yapıldığı, bilgisayarda bulunanlar, çubuk; bu sürümün bu
kart / sürücüdeki ilk açılışında "First start on this computer" kutusu). Arkada pencere açılır ve plot **ısınır**: kendi
küçük sahnesiyle her çizim türünden birkaç gizli kare (streamline + ok, φ, |V| / Cp, Particles, Pulses, export resmi) —
sürücünün ilk kullanım işleri (derleme, buffer'lar) kullanıcı pan yapmadan biter; ekran görüntüsü o sırada boş plot; sonra
plot'un kendi sahnesi / katmanları birebir geri. Loading ekranı ısınma bitince kapanır. "Same as 1.x" karşılaştırması artık
açılışta değil, ▾ paneli / About açılınca başlıyor (saniyelerce bütün çekirdekleri kullanıp ilk saniyeleri takıltıyordu).
**Kim çizer**: header'daki **GPU** kutusu (View → Draw with the graphics card): işaretli = kart, değil = işlemci (aynı
resim, shader'ın C++ ikizi; değişiklik anında, hatırlanıyor). OpenGL 3.3 yoksa işlemci (kutu kapalı); kart çizerken
program çöktüyse (kilit dosyası, `app/gpu_mode`) sonraki açılış işlemciyle ve söylüyor. Laptop: güçlü kart exe'den
isteniyor (NvOptimusEnablement / AmdPowerXpress); **Help → Your computer…** bulunanları gösteriyor (işlemci, bellek,
kartlar, OpenGL, ekranlar; Check again) ve Windows zayıf kartı verirse "Ask Windows for the strong card" (Ayarlar →
Ekran → Grafik'teki ayarın aynısı). V2-20a: yükleme ekranı ısınma bitene kadar **pencerenin içinde perde** (program
hazır olunca görünür). Ölçüm: **Help → Developer (2.0) → Startup check…** (program kendini 3 kez açar, sonunda sonuçlar
+ Copy all) ya da `Flowy --startup-check DOSYA [--no-warmup]` = açılıştan hemen sonra ve 25 s
sonra aynı pan (Static / Pulses / Particles): fps, 1 % low, en kötü kare, 25 / 50 ms'den uzun kareler; `--no-warmup` =
V2-20'den önceki gibi açılış (karşılaştırmak için).
**Kunduz** (V2-21; 1.x `app/beaver/`): ruler'da Help'in sağında oturan pixel-art kunduz (adı `app_info.h`
`MASCOT_NAME`, "Psi"). Resmi kodla şekillerden (1.x'in piksellerinin aynısı, `v221_beaver_art.json`), konuşma balonu
(harf harf yazar, okunmadan kesilmez), ~600 replik (`cpp/data/beaver_lines.json`, 1.x `lines.py` + `faq.py`'den
`python cpp/tools/gen_beaver_lines.py` ile). **Tıkla / P**: menüsü (Questions & answers, tur, fun fact). **Tur**
(V2-22; ilk açılışta sorar, Help → Beaver → Show me around): 19 adım, kullanıcı uniform + doublet ekler, düzenler,
taşır, slider'ı çeker, Particles'ı açar; spotlight + pencere kilidi, Enter / Space / → ileri, ← geri, Esc bitir; Help →
Beaver → Next start as a first-time user (ya da `Flowy --first-run`) ilk açılışı tekrar gösterir.
**Sürükle → plot'a bırak**: Static'te camda (tık tık, espri, eve döner), Particles'ta akışla gider (vortex'te başı döner,
sink yutar, durma noktasında takılır, katı cisme / duvarın arkasına bırakılamaz), Pulses'ta en yakın çizilen streamline'a
durur, her pulse onu devirip iter. Ara sıra yaptıklarına yorum (en çok 20 s'de bir, sadece ruler'dayken); 3 dk
dokunulmazsa uyur. View → Beaver kapatır (hatırlanır; 1.x'te kapattıysan ilk açılışta 2.0'da da kapalı). Export'larda
hiç görünmez; tekerlek üstünde de plot'u zoom'lar.
**Yavaş bölgelerde çizgiler** (V2-22a): bir çizgi, o pikselde toplanan terimlerin float32 yuvarlaması onu 0.5 px'ten
fazla oynatacak kadar yavaş bir yerde solar (her pikselin kendi sınırı; eskiden bütün görünüme tek sınır: 90 %'lik
hızın 2^-12'si). Kanalın row'ları her tile'da çizgilerinin iki yanına ayrılıp lineer kısımları double-double'da
toplanıyor → uniform'suz kanalda (source + sink, vortex, doublet) çizgiler 1.x gibi kanalın uçlarına kadar gider.

| Klasör / dosya | İçerik |
|---|---|
| `cpp/CMakeLists.txt`, `cpp/CMakePresets.json` | C++ projesi; `windows-dev` (onun PC'si), `linux-dev` (sunucu), `windows-ci` |
| `cpp/src/` | `main.cpp`, `app_info.h` (isim / sürüm), `theme/` (renkler, fontlar, boyutlar, eleman sembolleri; `stylesheet` = 1.x'in Qt stylesheet'i), `chrome/` (header + SHEET pill + GPU kutusu, `cards` (kağıt, çift çerçeveli kartlar, title block), `icons` (kodla çizilen ikonlar), `palette` (ADD paleti)), `window/` (pencere: `main_window` (menüler, dock'lar, status bar, yerleşim), `plot_card` (bar + plot + title block), `panels` (Elements, Plot settings), `gpu_panel` (▾ Graphics card), `surface_panel` (Surface pressure paneli, V2-16), `export_dialogs` + `main_export.cpp` (V2-18: Export diyalogları ve komutları), `window_host` = Frame rate değişince pencereyi yeniden kurar; V2-14: `element_specs` (her eleman tipinin metinleri, formülü, birimleri, işaret düğmeleri), `element_dialog` (Add / Edit diyaloğu), `shortcuts` (değiştirilebilir kısayollar + diyalog)), `app_settings.h` (programın ayarları; testler kendi adlarını kullanır) |
| `cpp/src/physics/` (V2-08 … V2-11) | `tracer` (1.x free_trace: RK4 + durma kuralları), `origin` (akışkan nereden geliyor = body'nin tanımı), `stagnation` (Newton, türler, dividing streamline'lar), `bodies` (1.x body_map, surface_pieces), `surface` (body / wall yüzeyleri, Cp, pressure force, Kutta–Joukowski), `particles` (parçacıklar, travel times), `numpy_sum.h` (NumPy'nin toplama sırası), `parallel` (V2-17: sürekli duran thread havuzu, her karede parçacıklar) |
| `cpp/src/plot/` | plot motoru: `view` (görünüm double'da, Fit, zoom limitleri), `ticks` (pyqtgraph eksenleri), `grid` (shader'daki data grid), `wall_geometry` (1.x `app/geometry.py`), `frame_meter` + `frame_hud` (F3), `stream_field` (streamline'ların CPU tarafı + shader'ın C++ ikizi; φ çizgileri = i·F'nin ψ'si, `quarterTurn`), `field_maps` (\|V\| / Cp bantları, 1.x `contours.py`), `field_render` (bir karenin bütün piksel katmanları + CPU renderer), `stream_gl` (hepsini GPU'da çizen geçiş), `body_shapes` (Solid bodies'in dolgusu ve kenarı), `gpu_report` (Help → Developer (2.0) → Save a GPU report), `plot_widget` (OpenGL: her kare baştan), `plot_editing` (V2-14: fare modları, eleman seçme / sürükleme, Shift-ızgara, yumuşak tekerlek, paletten bırakma), `plot_surface` (V2-16: Surface pressure katmanı), V2-17 animasyon: `plot_anim` (Particles / Pulses, kareler, lejant), `anim_gl` (GPU: izler, parçalar), `anim_raster` (aynısı işlemcide: GPU'nun ikizi), `pulse_lines` (çizilen çizgileri izleyip pulse parçaları + seyahat süreleri), `plot_export` (V2-18), `plot_warmup` (V2-20: açılıştaki ısınma) |
| `cpp/shaders/` | GPU programları (GLSL): `fullscreen.vert`, `grid.frag`, `streamlines.frag`, `upscale.frag` (dynamic resolution) — programın içine gömülür |
| `cpp/src/physics/` | elemanlar, method of images (`images`: köşeler, kanallar kapalı formda), superposition, sahne kontrolü (Qt'siz; 1.x `physics/`'in C++ hali); `ddouble` (double-double: ~32 basamak, streamline'ların referans değerleri) |
| `cpp/src/app/` (V2-15) | programın servisleri: `errors` (log, crash dosyası, hata penceresi, `Application::notify`), `recovery` (autosave + çökme sonrası kurtarma), `recent_files` (Open recent), `settings_from_1x` (V2-19: ilk açılışta 1.x'in ayarlarından bir kez kopya), V2-20: `hardware` (bilgisayarda bulunanlar, OpenGL yoklaması, güçlü kart kuralı, Windows tercihi), `gpu_mode` (kim çizer, crash kilidi, açılışın kararı), `loading_screen` |
| `cpp/src/model/` | `.pflow` okuma / yazma (1.x ile byte byte aynı), JSON; `scene_model` (V2-14: sahne modeli, her değişiklik undo / redo'lu bir komut; 1.x `scene_model.py` + `preview.py`) |
| `cpp/src/physics/verification`, `cpp/src/verify/` (V2-12) | doğrulama raporu: analitik formüller (`physics/verification`), programın sonuçları (`program_checks`: çizilen çizgiler `plot/drawn_lines` ile ölçülür, tam ψ `plot/stream_truth`), rapor (`report`: HTML / MD / CSV + figürler) |
| `cpp/src/export/` (V2-18) | File → Export: `figure` (PNG / SVG / PDF, GIF / MP4'nin kareleri), `gif_writer` (kendi GIF encoder'ımız: median cut palet, LZW), `video_writer` (MP4: ffmpeg'e ham kareler; `findFfmpeg`), `data_tables` (1.x'in CSV tabloları), `cli_export` (komut satırının `--figure` / `--data`'sı); plot tarafı `plot/plot_export.cpp`, diyaloglar `window/export_dialogs`, pencere komutları `window/main_export.cpp` |
| `cpp/src/beaver/` (V2-21, V2-22) | kunduz: `art` (pixel art, şekillerden), `lines` (replikleri `cpp/data/beaver_lines.json`'dan yükler, tekrar etmeyen seçici), `bubble` (konuşma balonu), `beaver` (davranışlar, menü, Q&A, yorumlar), `tour` (19 adımlık tur, kilit), `spotlight` (turun vurgusu) |
| `cpp/data/beaver_lines.json`, `cpp/tools/gen_beaver_lines.py` | kunduzun sözleri (1.x `app/beaver/lines.py` + `faq.py`'den üretilir; Python'da bir replik değişince çalıştır) + art golden'ı (`cpp/tests/golden/v221_beaver_art.json`) |
| `cpp/src/help/` (V2-19) | Help menüsünün pencereleri: `guide_text` (User guide'ın metni: bölüm bölüm HTML — bir özellik değişince buradaki bölümü de güncelle), `user_guide`, `verification_dialog` (`verify/report`'un üstünde), `conventions_dialog`, `computer_dialog` (V2-20: Your computer…) |
| `cpp/src/dev/` | 2.0 bitene kadar: 1.x ile karşılaştırma (Help → Developer (2.0) → Compare with 1.x), smoothness benchmark (Help → Developer (2.0) → Smoothness benchmark), `startup_check` (V2-20: `--startup-check`) |
| `cpp/tests/golden/`, `cpp/tools/make_golden.py` | 1.x'in hesapladığı referans sonuçlar (C++ testleri bunlarla karşılaştırır); `python cpp/tools/make_golden.py` yeniden üretir |
| `cpp/tests/` | C++ testleri (Qt Test, `ctest`); `test_gpu` ekran kartında çizilen resmi (streamline'lar, φ çizgileri, renk bantları) C++ ikiziyle / CPU renderer'la karşılaştırır (Windows'ta gerçek kartta) |
| `cpp/tools/gen_theme.py` | 1.x'in `app/theme.py`'sinden `cpp/src/theme/theme_data.inc`'i üretir (tema değişince çalıştır) |
| `Flowy.code-workspace`, `run-flowy2.bat` | VS Code ayarları (F5) / VS Code'suz derle + aç |
| `.github/workflows/v2-cpp.yml` | `v2`'ye her C++ push'unda Windows'ta derleme (GitHub'da yeşil / kırmızı; testler sunucuda ve onun PC'sinde, V2-02a) |

## Kurulum (Windows, VS Code) — bir kez

1. Repoyu GitHub Desktop ile clone'la → **Repository → Open in Visual Studio Code**.
2. **Terminal → New Terminal**:
   ```
   python -m venv .venv
   .venv\Scripts\activate
   pip install -r requirements-dev.txt
   ```
   `requirements.txt` = programın çalışması için gereken paketler; `requirements-dev.txt` = onlar + `pytest`
   (testler) + `pyinstaller` (exe). Exe'yi kullanan kişinin bunlara ihtiyacı yok.
   - `python` bulunamazsa: python.org'dan Python kur, ilk ekranda **"Add python.exe to PATH"** işaretle.
   - PowerShell "running scripts is disabled" derse bir kez: `Set-ExecutionPolicy -Scope CurrentUser RemoteSigned`.

## Her seferinde

```
.venv\Scripts\activate             # satırın başında (.venv) görünmeli
python main.py                     # programı aç   (python main.py sahne.pflow: sahneyle aç)
python main.py --first-run         # ilk açılış gibi (kunduz turu önerir)
pytest                             # tüm testler
python main.py --verify            # doğrulama raporu → verification/ (108 / 108 olmalı)
```
Güncelleme: GitHub Desktop → **Fetch origin → Pull origin**. `requirements*.txt` değiştiyse
`pip install -r requirements-dev.txt` komutunu tekrar çalıştır.

Bu bilgisayarda ilk açılış ~15–30 s (hızlı hesap çekirdekleri bir kez derlenir, donanım bir kez bulunur;
yükleme ekranı söyler); sonraki açılışlar birkaç saniye.

## Özellikler (kısa)

- **Elementler:** uniform flow, source / sink, vortex, doublet, sector (wedge) flow, symmetry wall (method of
  images; π/k köşeler, kanal, ucu kapalı kanal ve dikdörtgen kutu kesin — kapalı form satırlar). Ekle: soldaki palette (tıkla ya da plota sürükle) veya
  Elements → Add. Dialog, değerlerin sahnede yaratacağı sorunları canlı gösterir; durum çubuğundaki sahne
  kontrolü (✓ / ⚠ / ✖) tıklanınca hepsini listeler.
- **Plot:** eşit aralıklı streamline'lar ve oklar, stagnation point'ler (⊗, tıklayınca dividing streamline'lar),
  katmanlar: φ çizgileri, |V| ve Cp renk bantları, Solid bodies, Surface pressure (yüzeylerde Cp + panel:
  grafik, basınç integraliyle L′ / D′, Kutta–Joukowski / d'Alembert karşılaştırması). Fare modları Select /
  Move / Pan, tekerlekle zoom (Fit genişliğinin 10 000 katı yakına / uzağa kadar).
- **Animasyon:** Particles (iz bırakan tracer'lar) ve Pulses (streamline boyunca darbeler); Space duraklatır.
- **Dosyalar:** `.pflow` (düz JSON, tam hassasiyet: kaydet → aç = aynı liste ve aynı plot), Presets menüsü
  (ilk grup ödevin doğrulama durumları), undo / redo, kaydedilmemiş sahnenin otomatik kopyası ve çökmeden
  sonra geri getirme.
- **Export:** figür (PNG 1–4×, SVG, PDF), animasyon (GIF, MP4), veri (CSV).
- **Doğrulama:** Help → Run verification (ya da `--verify`): analitik formüller, ödevin 9 sahnesi, sayısal
  yöntemlerin doğruluğu; her check'in "nasıl hesaplandı" açıklaması.
- **GPU:** başlıktaki GPU kutusu plotu ve animasyonları ekran kartıyla çizer (değiştirmek programı birkaç
  saniyede yeniden başlatır, hiçbir şey kaybolmaz); yanındaki ok Graphics card panelini açar (FPS, frame rate
  sınırı, genişleyen slider sınırları). Laptop'ta NVIDIA kartı kendiliğinden istenir.
- **Kunduz** (isim geçici: `app_info.MASCOT_NAME`): cetvelde oturur; tıkla (ya da P) → soru–cevap, tanıtım turu,
  ilginç bilgi; plota sürükle → moduna göre camda / akışta / pulse'larda gezer. View → Beaver kapatır.
- **Bir hata olursa:** program kapanmaz, "Unexpected error" penceresi çıkar; her şey log'a yazılır
  (Help → Open log folder → `flowy.log`). Sorun bildirirken log dosyasını gönder.

## Komut satırı (pencere açmadan)

```
python main.py --verify [--out KLASÖR] [--no-figures]
python main.py sahne.pflow --figure sekil.png [--data veri.csv] [--view X0 X1 Y0 Y1] [--layers +bodies,-markers]
python main.py --help              # tüm seçenekler
```
Hata (dosya yok, bilinmeyen katman…) → çıkış kodu 2; `--verify`'da tutmayan bir check → 1.

## Ölçüm ve exe

- `python scripts/benchmark.py --full --out benchmarks/<isim>.json`: programın her şeyinin hızı (açılış, hesaplar,
  çizim, pan / zoom, animasyon, sınırlar, export), sonra bir de ekran kartıyla; ~8–10 dk, ayarlarına dokunmaz.
- `python scripts/benchmark.py --baseline` (~6 dk): **akıcılık ölçümü** — pan, hızlı pan, 30× zoom in / out, eleman
  sürükleme sırasında plot'un gerçekten çizdiği kareler: fps, **1 % low** (en yavaş %1'lik karelerin ortalaması),
  en kötü kare, 45 fps'in altında geçen süre; önce işlemciyle, sonra ekran kartıyla. Sonuç
  `benchmarks/v2_baseline_1x.json` (Flowy 2.0'ın karşılaştırma ölçütü, ROADMAP_V2 V2-01). Program içinde aynı
  sayılar: **View → Frame rate meter (F3)**.
- `python scripts/random_test.py [--minutes 25] [--quick] [--seed N]`: kapsamlı rastgele test (ROADMAP 23) —
  rastgele / uç sahnelerde fizik check'leri ve pencerede rastgele işlemler; sonuç `random_test_results/<tarih-saat>/`
  (`summary.md`, hatalı sahneler `failures/` altında .pflow olarak; `--replay DOSYA` tek sahneyi tekrar dener).
- `python scripts/streamline_quality.py` (çizgi kalitesi), `python scripts/smoothness.py` (pan / zoom akıcılığı).
- **Exe (Windows, ROADMAP 24):** GitHub kendi Windows bilgisayarında derler (`.github/workflows/windows-build.yml`):
  Actions → **Windows build** → **Run workflow** (zip o çalışmanın Artifacts'ında; "release" işaretlenirse
  `app_info.APP_VERSION` sürümüyle — v1.0.0 — **Releases** sayfasına da konur; bir `v*` etiketi pushlamak da aynısı). Derleme exe'yi de dener: pencere olmadan doğrulama
  108 / 108, preset'ten figür, pencere açılıyor ve log'da hata yok; sonra **kurulum dosyası** (Inno Setup,
  `packaging/installer.iss`: dil, kimin için, klasör, Başlat menüsü, masaüstü kısayolu, .pflow ile açma, Windows'la
  başlatma; kaldırırken kullanıcı verisini sorar) — o da sessizce kurulup kurulan yerden doğrulanır ve kaldırılır.
  Sonra **teslim zip'leri** (`packaging/make_submission.py`): Releases'ta iki dosya, ikisi de hocaya olduğu gibi
  verilecek tam teslim — `Flowy-v…-portable.zip` (programın klasörü, kurulumsuz) ve `Flowy-v…-setup.zip` (kurulum
  dosyası); ikisinde de tek klasör `ME470_Project1_…/`: `1_Report.pdf`, `2_User_Guide.pdf` (`submission/`'dan; şimdilik
  yer tutucu), `3_Program\` (`Flowy 1.0.0\` klasörü ya da kurulum dosyası), `4_Source_Code\` (sadece programın
  dosyaları ve testleri, tek `requirements.txt`; geliştirme notları, build dosyaları, scriptler yok), `5_Verification\`
  (exe'nin `--verify` raporu: resimleri içinde `verification.html`, `figures\`, `other_formats_optional\` içinde .md /
  .csv), `README.txt` (`submission/README.txt`'den). Rapor / kılavuz bitince PDF'leri `submission/`'a konur, workflow
  "release" ile tekrar çalıştırılır: aynı sürümün zip'leri yenilenir. Kendi bilgisayarında:
  `pyinstaller --noconfirm packaging/build_exe.spec` → `dist/Flowy/` (Flowy.exe + `_internal\`; adı ve sürümü
  `app_info.py`'den, ikon logodan: `packaging/make_icon.py`).

## Klasör yapısı

| Klasör / dosya | İçerik |
|---|---|
| `main.py` | Başlatır: yükleme ekranı → donanım → çekirdekler → pencere; komut satırı seçenekleri |
| `app_info.py` | Programın adı, alt başlığı, sürümü, kunduzun adı — isim değiştirmek için tek yer |
| `physics/` | Fizik motoru (Qt'siz): `elements/` (her element ayrı dosya), `field.py` (superposition), `images.py` (method of images), `validation.py` (sahne kontrolü), `kernel.py` + `warmup.py` (Numba), `parallel.py` (çok çekirdek), `streamlines/` (Jobard–Lefer + RK4, önbellek), `stagnation.py` (w = 0, dividing streamline'lar), `origin.py` (akışkan nereden geliyor = cisim), `bodies.py`, `surface.py` (Cp, kuvvetler), `particles.py`, `verification.py` + `program_checks.py` + `diagnostics.py` (doğrulama) |
| `model/` | Sahne modeli + undo / redo (`scene_model.py`), `.pflow` formatı (`scene_file.py`), plot ayarları |
| `app/main_window.py`, `app/window/` | Ana pencere ve parçaları: düzen, menüler, dosyalar, export, durum çubuğu, GPU |
| `app/canvas/` | Plot: `canvas.py` + katmanlar (`*_layer.py`), fare (`interaction.py`), ekran kartı (`gl_*.py`) |
| `app/export/`, `app/cli/` | Figür / animasyon / CSV export; komut satırı ve doğrulama raporu |
| `app/chrome/`, `app/theme.py` | "Çizim kağıdı" görünümü; bütün renkler, fontlar, boyutlar |
| `app/panels.py`, `app/dialogs.py`, `app/surface_panel.py`, `app/gpu_panel.py` | Elements / Plot settings panelleri, element penceresi, Surface pressure ve Graphics card panelleri |
| `app/beaver/` | Kunduz: davranış, piksel art, konuşma balonu, replikler, soru–cevap, tur |
| `app/errors.py`, `app/recovery.py`, `app/restart.py` | Log + hata penceresi + çökme notu; otomatik kopya; yeniden başlatma |
| `app/hardware.py`, `app/gpu.py`, `app/splash.py`, `app/startup.py`, `app/paths.py` | Donanım, GPU kuralları, yükleme ekranı, uygulama ayarları, dosya / veri klasörü yolları |
| `app/user_guide*.py`, `app/conventions_dialog.py`, `app/verification_dialog.py` | Help menüsü: User guide, Sign conventions, Run verification |
| `presets/` | Hazır sahneler (klasör = menüdeki grup) |
| `assets/` | Fontlar, ikonlar |
| `packaging/`, `.github/workflows/` | Exe tarifi (`build_exe.spec`), ikon (`make_icon.py`), kurulum dosyası (`installer.iss`), teslim zip'leri (`make_submission.py`), Releases notu; GitHub'ın Windows derlemesi |
| `submission/` | Teslimin rapor ve user guide PDF'leri, teslim zip'inin README.txt şablonu |
| `scripts/`, `benchmarks/` | Ölçüm scriptleri; son tam ölçüm (`windows_full_nvidia.json`) |
| `tests/` | Otomatik testler (`pytest`) |
| `CLAUDE.md`, `ROADMAP.md` | AI asistan için devir notu; yapılanlar ve sıradaki işler |

**Yeni bir plot katmanı:** `app/canvas/layer.py`'deki `PlotLayer`'dan bir sınıf, `PlotCanvas.__init__`'te bir
`add_layer(...)` satırı, gerekiyorsa `canvas.LAYERS`'a bir anahtar. **Yeni bir plot ayarı:** `model/plot_settings.py`'de
bir alan, slider'ı varsa `app/canvas/settings.py` → `SLIDERS`'a bir satır, `PlotCanvas.set_<ad>(değer)`.

## Notasyon (ders notlarıyla aynı)

- F(z) = φ + iψ (complex potential), w = dF/dz = u − iv (complex velocity)
- Source/sink: F = (m/2π) log(z − z₀), m > 0 source
- Vortex: F = −i(Γ/2π) log(z − z₀), **Γ > 0 counter-clockwise** (dersteki dönen silindir clockwise Γ_cw = −Γ
  ile yazılır: L′ = ρ V∞ Γ_cw; Help → Sign conventions)
- Doublet: F = μ e^{iδ}/(z − z₀); uniform + doublet (δ = α) → cylinder, a = √(μ/V∞)
- Cp = 1 − (V/V∞)²
- Symmetry wall: image'lar plane theorem'den: source → aynı m, vortex → −Γ, doublet → δ* = 2θ_w − δ; uniform
  flow duvara paralel olmalı. Kanal (iki paralel duvar): image satırları kapalı formda, (π/P) cot(π(z − z₀)/P);
  karşısına dik 1 duvar → satırların aynası, 2 duvar (dikdörtgen) → satırlar kanal boyunca 2L arayla tekrar
  (birkaç kopya yeter, e^(−πd/H) ile sönüyor). Kapalı kutuda source'ların toplamı Σm = 0 olmalı
- Sector flow: ζ = (z − z₀)e^{−iθ₁}, F = Vζⁿ, n = π/β; akışkan sadece wedge'in içi. Wedge kenarları diğer
  elementler için duvardır; β = 180°/k ise source / vortex / doublet köşe image'larıyla tam eklenir, diğer
  durumlar hata verir (ayrıntı: User guide → Adding elements)

## Fonts

The program ships IBM Plex Mono, Barlow and Barlow Condensed (`assets/fonts`), all under the
SIL Open Font License 1.1 (license text next to each font).
