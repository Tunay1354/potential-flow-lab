# Flowy 2.0 — Roadmap (branch `v2`)

Bu dosya Flowy 2.0'ın planını tutar. 1.x'in geçmişi `ROADMAP.md`'de.
(✅ bitti — o denedi ve onayladı · ⏳ yapıldı, onun denemesini / ölçümünü bekliyor · ▶ sıradaki · ☐ planlı ·
🔧 ara düzeltme paketi)

## Şu an

- ✅ **V2-01 + V2-01a** bitti (2 Ara): onun ölçümü `benchmarks/v2_baseline_1x.json` (.venv'de, Numba 0.68.1,
  i7-11800H + RTX 3050 Laptop, 144 Hz, 125 %). 2.0'ın her adımı bu sayılarla karşılaştırılır (aşağıda özet).
- ✅ Onun tek seferlik kurulumu (2 Ara akşam): VS Build Tools 2022 (MSVC 19.44), CMake 4.5.1, VS Code C/C++
  Extension Pack, **Qt 6.12.1 MSVC 2022 64-bit** (resmi installer, `C:\Qt`). Deneme programı (`C:\flowy-check`):
  Qt 6.12.1, OpenGL 4.6, **RTX 3050** kendiliğinden seçildi (NvOptimusEnablement).
- ✅ **V2-02** bitti (2 Ara 23:57, onun PC'si, F5): MSVC 19.44, Qt 6.12.1, **RTX 3050 kendiliğinden**, OpenGL 3.3
  core, **145 fps** (ekran 144 Hz), en kötü kare 9.4 ms — her pikselde çizilen lifting cylinder.
- ✅ 🔧 **V2-02a** (3 Ara, kapatıldı): GitHub'daki Windows kontrolü (`v2-cpp.yml`) artık **sadece derliyor**. conda-forge
  Qt ile runner'da `test_core` her başlatma yolunda QApplication kurulurken takıldı (bir kez ayrı bir job'da `-v1`
  ile geçti); 7 deneme. Testler sunucuda ve onun PC'sinde koşuyor. Sonra bakılacak: runner'da resmi Qt.
- ✅ **V2-03** bitti (3 Ara 00:15, onun PC'si): "Physics: 10740 results compared: all match 1.x", MSVC 19.44,
  RTX 3050, 143 fps; hata yok. GitHub'daki Windows derlemesi de başarılı.
- ✅ **V2-04** bitti (3 Ara 20:37, onun PC'si): RTX 3050, 144 Hz, "22318 results compared: all match 1.x"; pan
  Unlimited'da 300+ fps, F3 ve zoom limitleri doğru, hata yok. Tekerlek zoom'unda fps 30–40 görünüyor: tekerlek
  çentik çentik döndüğü için her çentik tek kare (çizim yavaş değil, iki çentik arası "bekleme" sayılıyor).
- ✅ **V2-05** bitti (3 Ara 21:05, onun PC'si): streamline'lar preset'lerde doğru, pan / zoom'da sorun yok.
- ✅ **V2-06** (3 Ara gece, onun PC'si): duvarlı preset'lerde pan / zoom "sonsuz çizilmiş gibi" smooth; tek sorun
  köşe zoom'u (→ 🔧 V2-06a / V2-06b). Benchmark JSON'ları henüz gelmedi (V2-06b'den sonra tekrar istenecek).
- ✅ 🔧 **V2-06a** (4 Ara 00:40, onun PC'si): 03_vortex_in_60_corner ve diğer duvarlı örnekler düzeldi; sadece
  02_source_in_corner'da köşe hâlâ bozuk (→ V2-06b).
- ⏳ 🔧 **V2-06b** yapıldı (4 Ara), onun denemesini bekliyor: 02_source_in_corner'da köşeye zoom'da kumlanma, pan'da
  sağa sola sıçrayan asimetrik çizgiler, Fit'te köşeye giden tek çizgi. Kök nedenler, çözümler, ölçümler: tablodaki satır.
- ⏳ 🔧 **V2-06c** yapıldı (4 Ara), onun denemesini bekliyor: kod kontrolü ve küçük temizlik (onun isteği). Davranış
  değişmedi: 746 frame'de ikiz ve GPU çıktısı önce / sonra **bit bit aynı**.
- ▶ Sıradaki: **V2-07** (φ çizgileri + field map'ler + CPU renderer).

## Hedef (2 Aralık 2026'da kararlaştırıldı)

- **Görünüş ve özellikler 1.0.0 ile aynı**: tema, paneller, menüler, kunduz, tur, export, verification.
  Tek bilinçli fark: streamline'lar "çok seviyeli ψ çizgileri" ile çizilir (mock-up'ı beğendi).
- **Mimari oyun motoru gibi**: her kare GPU'da, her pikselde formülden baştan sona çizilir. Pan / zoom /
  sürükleme sırasında boş alan, gecikip sonradan gelen parça, "önce tahmin, sonra gerçeği" geçişi yok.
- **fps**: varsayılan = ekranın yenileme hızı (onun ekranında 144), ayrıca **Unlimited** seçeneği.
  **Hiçbir sahnede 45'in altına düşmeyecek** (gerekirse dynamic resolution).
- **Doğruluk aynı**: verification **108 / 108**, Surface pressure / export / verification sayıları CPU'da
  float64. GPU'da float32, ama ekran merkezine göre hesap (çok uzakta 10 000× zoom'da bile bozulmaz).
- **Dil: tamamen C++** (yol A, Python yok). Gerekçe: açılış < 1 s (1.x: 18 s ilk, 3 s sonra), GC / GIL
  kaynaklı takılma yok, CPU işleri çok çekirdekte, exe ~40–60 MB (1.x: ~300 MB).
- **1.0.0 dokunulmaz**: `main` branch'i, `v1.0.0` tag'i ve Release zip'leri (hocaya teslim edilen sürüm)
  aynen kalır. 2.0 bitince `v2` → `main` ve Release `v2.0.0`.
- **exe en sonda** (V2-25). O zamana kadar her paketten sonra VS Code'dan derleyip açıyor (F5).

## Çalışma kuralları

- **Bir paket = bir commit**, `v2`'ye push. Her commit bu dosyayı, gerekirse README / CLAUDE.md'yi günceller.
- **Her paketten sonra o açıp dener** ("Nasıl denersin" sütunu). Onayı gelmeden sonraki pakete geçilmez.
- **Hatırlatma (onun isteği, 2 Ara):** v2 üzerine her cevabın sonunda kısa bir durum satırı: "Şu an: … ·
  Sıradaki: …". Bu dosyanın "Şu an" bölümü ve paket işaretleri her pakette güncellenir; bir paket ancak o
  denedikten sonra ✅ olur; ara paketler (🔧) ortaya çıktıkça tabloya eklenir.
- **Ara düzeltme paketleri** normal: denerken çıkan hata / eksik → aynı numaranın harfli paketi
  (ör. 🔧 V2-05a, V2-05b). Plan da gerekirse değişir; değişiklik burada not edilir.
- **1.x kehanet (oracle) olarak kalır**: Python 1.x kodu V2-26'ya kadar branch'te durur. Fizik sonuçları
  "golden test" ile karşılaştırılır: 1.x'in ürettiği referans sayılar (JSON) ↔ C++ sonuçları (tolerans
  ~1e-12 göreli; toplama sırası değiştiği için bit-identical beklenmez). Görüntüler presetler × katmanlar ×
  temalar üzerinden yan yana.
- CLAUDE.md §7'deki her çözülmüş sorun C++'ta da aynı şekilde çözülür (yeniden öğrenilmez); her paket
  ilgili maddeleri test olarak taşır.
- Fps sadece onun PC'sinde ölçülebilir; sunucuda doğruluk ve görüntü kontrol edilir.

## Teknik seçimler

| Konu | Seçim |
|---|---|
| Dil / build | C++20, CMake + Ninja, CMakePresets (`windows-dev`, `linux-dev`) |
| Arayüz | Qt 6.8 LTS (C++): Widgets, OpenGL, OpenGLWidgets, Svg, Concurrent; sunucuda ve onda **aynı Qt sürümü** |
| GPU | OpenGL 3.3 core, GLSL shader'lar (`cpp/shaders/`). GPU yoksa: C++ CPU renderer (çok thread, double) |
| Hassasiyet | GPU float32 + view-centre referansı (double); CPU referans renderer double |
| Test | Qt Test (ek bağımlılık yok) + golden JSON (1.x'ten) + GPU↔CPU görüntü karşılaştırma |
| Veri | Metinler (kunduz repliği, FAQ, tur, user guide), presetler, tema, fontlar → `cpp/data/` (JSON / dosya) |
| Klasör | `cpp/src/{physics,render,app,beaver,cli}`, `cpp/shaders`, `cpp/data`, `cpp/tests`, kökte `CMakeLists.txt` |
| Sunucu | Qt conda-forge'dan (download.qt.io buradan kapalı), Linux build + Xvfb (llvmpipe) ile GL testleri |

## Paketler

### Faz A — Hazırlık

| # | Paket | İçerik | Nasıl denersin |
|---|---|---|---|
| ✅ V2-01 | Başlangıç ölçümü (1.x) | **View → Frame rate meter (F3)**: plot'un sol üstünde kart — şimdiki fps, son 5 s'nin ortalaması, **1 % low** (en yavaş %1'lik karelerin ortalama fps'i), en kötü kare, 45 fps altında geçen süre, bir karenin çizimi ve son hesap (ms); hareketsiz plot "still" (sayılmaz); export'larda yok. **`benchmark.py --baseline`** (= yeni `smooth` bölümü, önce işlemci sonra ekran kartı): 7 sahne (lifting cylinder, aynısı her katmanla, Rankine oval, channel, 4 duvarla kapalı lifting cylinder, busy 8, stress 16 her katmanla) × pan / hızlı pan (~16 ekran/s) / 30× zoom in-out / eleman sürükleme; değişiklikler 4 ms'de bir (hızlı fare), plot'un gerçekten çizdiği kareler sayılır (`FrameMeter.summary`, gösterge ile aynı hesap). Sunucuda (2 çekirdek, offscreen, `--quick`): drag dışında hemen her satır 45'in altında — 1 % low 4–57, stress + her katman pan 17 fps / en kötü kare 270 ms | Python 1.x'i aç, F3, sürükle / zoom yap; `python scripts/benchmark.py --baseline` (~6 dk) → `benchmarks/v2_baseline_1x.json`'ı gönder |
| ✅ 🔧 V2-01a | Numba yoksa uyar | O, benchmark'ı .venv dışındaki bir Python'la çalıştırdı: Numba yok → program sessizce NumPy yoluna düştü (çok yavaş), 35 dk'lık ölçüm sonunda `machine()`'deki `import numba` ile çöktü, JSON yazılmadı. Şimdi: program Numba yoksa status bar'da kalıcı kırmızı **"SLOW: Numba missing"** + ne yapılacağını söyleyen mesaj (log'a da); benchmark Numba yoksa hiç başlamaz, .venv'i nasıl açacağını söyler (`--allow-numpy` ile bilerek ölçülebilir); sonuç dosyası rapor yazdırılmadan önce kaydedilir, `machine()` hatası ölçümü kaybettirmez | `.venv\Scripts\activate` olmadan `python main.py` → status bar'da kırmızı uyarı; .venv ile → uyarı yok. Sonra .venv'le `--baseline` |
| ✅ V2-02 | C++ iskeleti + geliştirme ortamı | `cpp/` (CMake + `CMakePresets.json`: `windows-dev` = Ninja + MSVC x64 + `C:/Qt/6.12.1/msvc2022_64`, build `C:/flowy-build/windows-dev` — kısa, düz harfli yol; `linux-dev` sunucu; `windows-ci`), `flowy_core` kütüphanesi + `Flowy` programı + `test_core` (Qt Test, 7 test: kimlik, CSS renk okuma, iki temanın anahtarları, 1.x boyutları, gömülü fontlar, sistem bilgisi, pencere iki temada). Tema 1.x'ten kopya: `cpp/tools/gen_theme.py` → `theme_data.inc` (Python testi `--check` ile senkron kontrol). Pencere: 1.x'in ahşap header'ı + logo + cetvel menüleri (File / View: light-dark / Help: About) birebir C++'a, kağıt ızgara, **"engine room" kartı**: program / Qt / derleyici / işlemci / ekran / ekran kartı + **OpenGL 3.3 core shader ile her pikselde çizilen lifting cylinder** (ψ çizgileri, Γ ve akış yönü zamanla değişir) + fps / en kötü kare. Windows 11 başlık çubuğu plank renginde (DWM). `NvOptimusEnablement` / `AmdPowerXpressRequestHighPerformance` → laptopta güçlü kart (1.x'teki yeniden başlatma hilesi gereksiz). `Flowy.code-workspace` (F5 = "Flowy 2.0 (C++)": önce build task, Qt'nin `bin`'i PATH'te; ikinci seçenek "Flowy 1.x (Python)"), `run-flowy2.bat` (VS Code'suz aynı şey; vswhere → vcvars64), `.github/workflows/v2-cpp.yml` (v2'ye her C++ push'unda windows-latest'te derle + test; Qt conda-forge'dan). Sunucuda: Qt 6.12.1 conda-forge'dan (micromamba, `/opt/qt6`), GCC 13.3, uyarısız derleme, test geçti, Xvfb'de iki tema ekran görüntüsü. Öğrenilen: Developer PowerShell varsayılanı 32-bit (x86) → Qt 64-bit ile "uyumsuz sürüm"; preset `architecture x64` + VS Code CMake Tools bunu çözer; aqtinstall 3.3.0, Qt ≥ 6.10'un yeni indirme düzenini okuyamıyor | Workspace'i aç, preset `windows-dev`, **F5** → pencere: ekran kartı NVIDIA mı, fps ≈ 144 mü? Light / Dark (View menüsü). Bir dosyada küçük değişiklik → F5 saniyelerde mi? |

**1.x'in ölçümü (V2-01, onun PC'si, 2 Ara 2026, `benchmarks/v2_baseline_1x.json`)** — 7 sahne × 4 hareket = 28
satır; hedef her satırda 1 % low ≥ 45:

| | İşlemci (1.x varsayılan) | Ekran kartı açık |
|---|---|---|
| Hedefi tutan satır | **4 / 28** (sadece bazı sürüklemeler) | **4 / 28** |
| Ortalama fps (aralık) | 25–128 | 38–93 |
| 1 % low (aralık) | **6.4** – 64 | **10.2** – 53 |
| En kötü kare | **191 ms** (stress + her katman, pan) | 141 ms |
| 45 fps altında geçen süre | %0 – **%98.5** | %0 – %78 |
| Streamline hesabı (tek) | 20 ms – 1.3 s | 6 ms – 1.0 s |

Örnek: lifting cylinder pan 79 fps ama 1 % low 30; aynı sahne her katmanla zoom 33 fps / 1 % low 13; 4 duvarla
kapalı lifting cylinder hızlı pan 1 % low 12 (en kötü kare 101 ms). **Ekran kartını açmak neredeyse hiç fark
etmiyor** → darboğaz çizim değil, karenin CPU / Python tarafı (hesap + pyqtgraph). 2.0'ın mimarisi tam bunu
hedefliyor.

### Faz B — Motor (en riskli kısım önce)

| # | Paket | İçerik | Nasıl denersin |
|---|---|---|---|
| ✅ V2-03 | Fizik çekirdeği 1 | `cpp/src/physics/` (Qt'siz): 6 eleman tipi tek tabloda (1.x'in parametre adları / sırası / sınırları), `check` (sonlu, min/max, "= 0: no effect"), `summary` (eleman listesi metni), w(z) / F(z), duvar ve sektör geometrisi (signed distance, fluid region, implied walls), superposition, \|V∞\|, Cp, singular / coincident noktalar; `checkScene` (eleman kontrolleri, duvarın arkası / üstü, kama dışı, sıvı bırakmayan duvarlar, çakışan noktalar — image-system kontrolleri V2-06'da, doublet hizası V2-10'da). `cpp/src/model/`: `.pflow` okuma / yazma 1.x ile **byte byte aynı** (kendi JSON okuyucusu: anahtar sırası, int / float ayrımı, Python'un hata mesajları ve satır numarası; Python `repr` sayı yazımı: 1.0, 1e-05, 1e+16), uyarılar ve hata mesajları 1.x'in aynısı, kayıt geçici dosya + rename. **Golden test**: `cpp/tools/make_golden.py` 1.x ile hesaplar (`cpp/tests/golden/v203_*.json`; Python testi `--check` ile güncelliğini denetler), `dev::compareWith1x` karşılaştırır: 71 sahne × 48 noktada w ve F (**6816 / 6816, en büyük fark terimlerin 2.1e-15'i**), sıvı bölgesi / \|V∞\| / tekil noktalar / eleman metinleri 3729 / 3729, sahne kontrolü mesajları 120 / 120 (102 sahne), 22 / 22 preset byte byte, 53 / 53 bozuk-dosya mesajı. Mutasyon denemesi: vortex işareti ters → 1488 değer yakalandı. Pencere: **File → Open… / Save as…**, kartta sahnenin elemanları + scene check, "Physics: 10740 results compared: all match 1.x" satırı, **Help → Compare with 1.x…** (rapor penceresi); komut satırından sahne açma (`Flowy scene.pflow`). Testler: test_core, test_physics, test_scene_file (ç İ'li dosya adıyla kaydet → aç) | Pull, F5: kartta "Physics … all match 1.x" var mı? Help → Compare with 1.x. File → Open → preset'ler: eleman listesi ve scene check 1.x'teki ile aynı mı? Save as → kaydettiğini 1.x'te aç (`python main.py dosya.pflow`). Ctrl+Shift+P → Tasks: Run Task → Flowy 2.0: tests (3 test geçmeli; takılırsa söyle) |
| ✅ V2-04 | Plot motoru | `cpp/src/plot/`: **görünüm double'da** (`view.h`: merkez + piksel başına birim; GPU'ya sadece piksel farkları gider → 123456.7'de 10 000× zoom'da bile titremez), pyqtgraph gibi aspect kilitli; **pan** (sol / orta sürükleme), **wheel zoom** fare etrafında (1.02^(−delta/8), çentik başı 0.743×), **sağ sürükleme zoom** (basılan nokta etrafında), **Fit** (F; 1.x `fit_range`), **zoom limitleri 1e4 × Fit** (1.x `scaleBy` kuralı: limite tam oturur, sonraki çentik bir şey yapmaz; varışta bir kez status bar mesajı, 1.x'in metni). Her kare baştan çizilir (önbellek / arka plan hesabı yok): **data grid her pikselde shader'da** (1.x `PaperGridItem`'in iki seviyesi ve solması, 1 piksel çizgi, Qt gibi kenar yumuşatma), sonra aynı OpenGL yüzeyine QPainter ile (4× MSAA) **elemanların sembolleri** (1.x `MARKERS`: source o / sink rengi, vortex halka, doublet elmas, sector kare) ve **duvarlar** (`wall_geometry.h` = `app/geometry.py`: katı bölge gölgesi, duvar sadece sıvıya bakan yerde — köşeler L, tarama çizgileri katı tarafta, görünüm köşegenine 70 tane, duvara sabitli; sector kenarları, cut / fill / none gölge) ve **1.x'in eksenleri** (`ticks.h` = pyqtgraph `AxisItem`: tick aralıkları, sayıların yazımı, kalabalıkta seviye atlama, etiket alanı sadece büyür). **F3 frame rate meter** (1.x kartı: now / last 5 s avg, 1 % low, worst, < 45 fps, draw ms + frame rate ayarı), **View → Frame rate**: Screen refresh (vsync) / **Unlimited** (pencere yeni ayarla yeniden kurulur — sahne, görünüm, tema kalır; seçim kaydedilir: `QSettings` IZTECH / "Flowy 2 (development)", 1.x'ten ayrı). Kartta **preset seçici** + sahne listesi, altında canlı satır (fps, görünüm merkezi / genişliği, kaç × Fit, imlecin x, y'si). **Help → Smoothness benchmark…** (`dev/benchmark.h`; komut satırı `--benchmark FILE [--fps screen\|unlimited] [--seconds S] [--quit]`): 8 sahne (boş, lifting cylinder, Rankine oval, channel, corner 270°, 4 duvarla kapalı, busy 8, stress 16) × pan / whip pan / zoom 30× / **deep zoom 10 000×**, her karede yeni görünüm, V2-01 ile aynı sayılar → JSON + sonuç penceresi. VS Code Run and Debug'da iki yeni seçenek: "Flowy 2.0: benchmark (screen refresh)" / "(unlimited)" → `C:/flowy-build/benchmark-*.json`. Golden: `v204_view.json` (1.x'ten: 154 aralıkta tick değerleri ve yazıları, 55 sahnede Fit / zoom limitleri, 72 duvarlı / sector'lü sahne × 4 görünümde duvar geometrisi) → Compare with 1.x artık **22318** sonuç. Testler: `test_plot` (13: görünüm uzakta / çok yakında, limitler, Fit, tick, grid, frame meter, duvar geometrisi, 1.x karşılaştırması, fare / wheel, çizilen pikseller, bütün preset'ler), `test_core` + pencerenin Frame rate ile yeniden kurulması. Ayrıca: `strerror` → `generic_category` (MSVC C4996). Sunucuda (llvmpipe, yazılımla OpenGL, 60 Hz): ~50 fps, kare çizimi ~2 ms CPU — gerçek sayılar onun PC'sinde | Pull, **F5**: kartta "Same as 1.x … all match". Preset seçiciden sahneler (duvarlı / sector'lü olanlar: köşeler, tarama, gölge 1.x gibi mi?). Sol sürükle = pan, tekerlek = zoom (fare altındaki nokta yerinde kalmalı), sağ sürükle = zoom, **F** = Fit; çok hızlı pan / zoom: boşluk, titreme, gecikme var mı? Zoom'u sonuna kadar it (status bar'da limit mesajı, sayılar bozulmamalı). **F3**: hareket ederken 144 civarı mı, 1 % low ≥ 45 mi? View → Frame rate → Unlimited (pencere bir an kapanıp açılır) → F3'te fps kaç? Run and Debug → "Flowy 2.0: benchmark (screen refresh)" ve "(unlimited)" (~2 dk, fareye dokunma) → iki JSON'u ve sonuç pencerelerinin ekran görüntüsünü gönder |
| ✅ V2-05 | Streamline shader | Streamline'lar artık her karede, her pikselde **ψ çizgileri** (mock-up'taki yöntem): `cpp/shaders/streamlines.frag` + `plot/stream_field.h` (CPU tarafı) + `plot/stream_gl.h` (GPU geçişi). Bir piksel, ψ'si Δψ'nin bir katına yakınsa çizgidir; **Δψ = q · 2^L, L yerel hızdan** seçilir → çizgiler ekranda hep ~aynı aralıkta, tek seviyenin "tek" çizgileri hızla birlikte yumuşakça belirip kaybolur (iç içe seviyeler). Hiçbir çizgi izlenmiyor (trace), önbellek / arka plan hesabı yok → pan / zoom / ileride sürükleme sırasında hep o anki akış. **Hassasiyet**: ψ = ψ_ref (CPU, double, görünüm merkezinde) + δ(p) (GPU, float32); uzaktaki elemanlar göreli formüllerle (log1p, p/d; GPU'nun atan / log / exp / sin'i 1e-7 mutlak hatalı olduğu için küçük değerlerde kısa seriler); her şey 2'nin bir kuvvetine (N) bölünür → float taşmaz. **Bütün eleman tipleri** (uniform, source / sink, vortex, doublet, sector; sector kamasının dışında çizgi yok). **Branch cut'lar**: source'un ψ'si bir ışın boyunca m kadar sıçrar → ışın free stream yönünde (half-body'nin içinde, Rankine oval'in ekseninde: hiçbir çizgi kesmez) ya da zıt işaretli eşine doğru; seviyeler sahnenin "akı kuantumu" q'ya göre (bütün \|m\|'ler q'nun tam katı: 2 ve 1.5 → q = 0.5) → çizgiler ışının iki yanında birbirini tutar. Çizgi sıklığı 1.x'in kuralı (görünümün sıvı kısmına 26 aralık, `density`), çok yavaş bölgelerde (90 % hızın %1.2'si altı) çizgiler açılır. Duvarlı sahnelerde (image gerekir) çizgi yok, plot'ta "V2-06" notu. Kartta **STREAMLINES: Show, Density (0.2–2×), Line width (1.0–2.6 px)** (1.x'in slider'ları), sahne dosyasındaki `density` / `line_width` okunur. Testler: `test_stream` (float32 ikiz ↔ double fizik: 8 sahne × 4 görünüm — Fit, 1000× yakın, 100× uzak, **1e5'te 10 000× yakın** — ψ hatası < çizgi aralığının 0.002'si, hız < 1e-3; akı kuantumu, cut yönü, sector maskesi, düzgün akışta eşit aralık), **`test_gpu`** (GPU'nun çizdiği ↔ C++ ikizi piksel piksel, 6 sahne × 4 görünüm; Windows'ta gerçek ekran kartında, sunucuda llvmpipe; burada GPU'nun atan'ının küçük açılarda bozuk olduğu bulundu → seriler). Sunucuda (llvmpipe, 2 çekirdek) 20–37 fps — GPU işi; onun kartında çok daha hızlı olmalı | Pull, **F5**. Preset'ler: lifting cylinder, Rankine half-body / oval, source, vortex, sector'ler (30°, 90°, 270°, plate) — çizgiler 1.x'tekilerle aynı şekilde mi, mock-up'taki gibi mi? Aşırı pan / zoom (F3 açık): çizgiler kopuyor, titriyor, geç geliyor mu? Source'un çevresinde "dikiş" (çizgilerin kesilip kaydığı bir ışın) var mı? Density / Line width slider'ları. İki benchmark'ı tekrar çalıştır (artık streamline'lı), JSON'ları gönder. Ctrl+Shift+P → Tasks: Run Task → Flowy 2.0: tests (test_gpu senin kartında koşar) |
| ✅ V2-06 | Duvarlar ve image'lar | **Method of images C++'ta** (`cpp/src/physics/images.h` = 1.x `images.py`, birebir): tek duvar, iki duvar π/k açıyla (2k − 1 image), başka açılar → hata (image sıvıya düşer), **kanal** (iki paralel duvar) + 0 / 1 / 2 karşı duvar: sonsuz satırlar **kapalı formda** (Σ 1/(z − a − nP) = (π/P) cot(π(z − a)/P); dikdörtgende satırlar 2L'de bir tekrar, her yanda birkaç kopya, kutuda Σm = 0 şartı), 3+ duvar → genişlik öncelikli yansımalar (16 seviye / 200 image, kesik seri uyarısı); sector'ün kenarları diğer elemanlar için duvar. Sahne kontrolünün 4. adımı (image sistemi mesajları: uniform duvara paralel değil, bir sector, β > 180° …) eklendi. **1.x ile karşılaştırma** (`v206_images.json`): 80 image'lı sahne (preset'ler, rastgele tek duvar / köşe / kanal / kapalı uç / dikdörtgen / 3 duvar, sector + eleman, 4 duvarla kapalı lifting cylinder) → image sistemi 80 / 80, w ve F **7406 / 7406** (en büyük fark terimlerin 1.4e-12'si); sahne kontrolü mesajları artık image adımıyla birlikte 165 / 165 ("α = -0°" gibi işaret-sıfır ayrıntısına kadar). **Shader'da**: image'lar düz eleman olarak, kanal satırlarının her kopyası kapalı formda (cot, log sin; görünüm periyoda göre küçükse göreli formlar — derin zoom'da hassasiyet), duvarların katı tarafında çizgi yok. Image sistemi sahne değişince bir kez kurulur (her karede değil). **Dynamic resolution**: streamline geçişinin GPU süresi ölçülür (timer query); ekran hızındaki bir karenin %55'ini aşarsa çizgiler daha az piksele çizilip gerilir (en az %35; aşağı hemen, yukarı yavaş), durunca 0.15 s sonra bir keskin kare. F3'te "lines … ms on the GPU · resolution … %", benchmark'ta "res." sütunu. Kartta WALL IMAGES satırı (kaç image / kapalı form, exact / approximate). Testler: `test_stream` +6 duvarlı sahne × 4 görünüm (10 000× yakın, kanal boyunca 1e5'te), `test_gpu` +köşe / kanal / kutu, +yarım çözünürlük. Sunucuda llvmpipe'ın timer'ı gerçek süreyi ölçmüyor → dynamic resolution orada devreye girmiyor (`FLOWY_RES_SCALE=0.5` ile elle denendi) | Pull, **F5**. Duvarlı preset'ler (4 Walls, cylinder above ground, source near wall, source in corner flow): çizgiler duvara teğet mi, duvarın arkasında çizgi yok mu? Channel'da uzağa pan, derin zoom. Kendi sahnen: "4 duvarla kapalı lifting cylinder" (1.x'te 1–4 fps) — F3 ile pan / zoom. Benchmark'ları tekrar çalıştır (artık her satırda streamline var), JSON + sonuç pencereleri. F3'te "resolution" yazısı çıkıyor mu (çıkmıyorsa kartın yetiyor demek) |
| ✅ 🔧 V2-06a | Köşede kumlanma | **Onun bulduğu (3 Ara)**: duvar köşesine 200–350× zoom'da (02_source_in_corner, 03_vortex_in_60_corner; density 2×) çizgiler noktalı, kumlu; dururken de. Sector flow'larda yok. **Kök neden**: köşede akış çok yavaş (w ∝ z); oradaki ψ, image'ların büyük ve neredeyse birbirini götüren δ'larının toplamı. Her piksel bunları float32'de topluyordu → yuvarlama hatası (~4e-10) köşedeki çizgi aralığından (~1.2e-10) büyük: ψ 9.5 aralık kayık, hız 12× yanlış. C++ ikizi aynı hatayı verdi (GPU'ya özgü değil). **Çözüm**: görünümden uzak bütün source / vortex / doublet'ler (image'lar dahil) tek terim `ST_TAYLOR` olur: F_far(c + p) − F_far(c) = Σ b_j (p/R)^j, b_j CPU'da double toplanır (birbirini götürme orada, tam), piksel sadece seriyi Horner'la hesaplar (J ≤ 32, \|p/d\| ≤ 1/4 → kesme hatası 1e-14). Cut'ı görünümden geçebilecek source kendi formunda kalır. Ayrıca far formlarda GPU atan / log yerine log1p serisi, sector'de e^z − 1 serisi. **Uzaktan kapalı kutu**: 30× uzakta kutu örnek noktaların arasına düşüyordu → çizgi yoktu; şimdi elemanların çevresi ayrıca örnekleniyor. Testler: `test_stream` +onun 3 görünümü (ψ hatası < aralığın 0.005'i; şimdi en kötü 2e-5), kutu 30× uzakta çizilmeli; `test_gpu` +onun 3 görünümü + uzak kutu, density 2× | Pull, **F5**. Aynı preset'ler, aynı zoom'lar, density 2×: köşede kumlanma kaldı mı? Duvarlı diğer preset'lerde de köşelere / duvara çok yakın zoom. 4 duvarlı kutu: çok uzaktan (zoom out sınırına kadar) çizgiler görünüyor mu? Ctrl+Shift+P → Tasks: Run Task → Flowy 2.0: tests |
| ⏳ 🔧 V2-06b | Köşede kumlanma 2, sıçrayan çizgiler | **Onun bulduğu (4 Ara, video)**: sadece 02_source_in_corner'da (source köşenin tam köşegeninde): 16×'te köşede kumlanma; 3379×'te pan yaparken köşedeki çizgiler sağa sola sıçrıyor, asimetrik; Fit'te köşeye giden tek çizgi göze batıyor. **Kök nedenler** (C++ ikizi + yeni "tam" referansla bulundu): (1) Simetrik yerleşimde köşede w ∝ z³ (ψ ∝ r⁴), 90° köşenin normalinden (w ∝ z) çok daha yavaş: 3379×'te çizgi aralığı ψ'nin ~1e-15'i → görünüm merkezindeki ψ_ref'in double yuvarlaması (1e-16) aralığın %40'ı, her karede farklı → **sıçrama**. (2) cos 90° = 6e-17 → (1, 1)'in image'ı (−0.99999999999999989, 1.0000000000000002): bu kadar yavaş akışta bu yuvarlama akışı eğiyor → **asimetri**. (3) 16×'te image'lar görünümün 1.3–1.6 yarı-köşegeni uzağında: V2-06a'nın serisine girmiyorlardı (sınır 4×), float32'de birbirini götürüyorlardı → **kumlanma**. (4) Yavaş eşik (görünümün %90 hızının %1.2'si) köşeyi boş bırakıyordu → **tek çizgi**. Ayrıca: GPU'nun atan / log / sin'i karttan karta farklı yaklaşık değerler (NVIDIA'da ~1e-6) → testlerin gördüğüyle ekrandaki farklı olabiliyordu. **Çözümler**: `physics/ddouble.h` (double-double, ~32 basamak, sadece + − × ÷: her derleyicide aynı) → ψ_ref ve seri katsayıları dd ile; `physics::unitDeg` → 90°'nin katları tam (image'lar tam simetrik), 30° / 45° simetrik; seri artık 1.6 yarı-köşegenden uzak her source / vortex / doublet ve kanal satırı kopyası için (J ≤ 64, kesme hatası en ince aralığın 1e-3'ü altında; satırlar için cot'un Taylor katsayıları kendi rekürsiyonuyla, dd); yakın elemanlar da görünüm merkezine göre; source'un cut'ı geçilince ψ'ye eklenen m ayrıca tam sayı olarak sayılıp modülo aralık ekleniyor (float'ta 2π·s yuvarlaması yok); shader'da ve ikizde atan / log / exp / sin / cos artık + − × ÷'dan (her kartta aynı sonuç: llvmpipe'ta GPU = ikiz, 0 piksel farklı); yavaş eşik %1.2 → 2⁻¹² (%0.024): köşelere kadar çizgi; eşiğin altında çizgiler söner (yarısında tamamen: durma noktasının tam üstü, float32'nin sınırı). Cut geçişlerinin "tam" eklenmesi sadece bütün m'ler ortak bir kuantumun tam katıyken; değilse (ör. m = 1.37 ve −2.11) eskisi gibi doğrudan eklenir (onun sorusu üzerine yapılan rastgele simetrik olmayan sahne testi bu hatayı yakaladı: 16 sahneden 2'sinde). Cut'ı görünümün yanından geçen source da seride; sadece cut'ın geçilip geçilmediğini sayan küçük bir kayıt (`ST_CUT`) eklenir (30° köşede böyle bir image tek başına float32'de toplanınca hızı bozuyordu: 16×'te 2436 piksel). **Ölçüm**: 27 sahne (bütün preset'ler + 30° köşegen source, 45° vortex, 90° doublet, simetrik kare kutu, kanal) × köşeler / elemanlar / rastgele noktalar × Fit … 10 000× → 39 milyon piksel, ikiz ile "tam" çizim (dd) arasında **0 piksel** farklı (önce: kutuda 7492, onun 16× görünümünde 2740). **Onun sorusu ("simetrik olmayan sahnede de sorun çıkmaz dimi?") üzerine** rastgele simetrik olmayan sahneler (1–3 source / vortex / doublet, 90° / 60° / 45° köşe veya kanal, rastgele m / Γ / μ) denendi; iki sorun daha bulundu ve düzeltildi: (a) ortak kuantumu olmayan m'lerde cut geçişi (yukarıda); (b) 60° köşede iki vortex uzaktan bakınca: image'lar görünüm serisine girecek kadar uzak değil (görünüm yarı-köşegeninin ~1.2 katı), yavaş bölgede float32'de birbirini götürüyordu → bulanık, kumlu çizgiler (V2-06b'den önce de vardı). **Çözüm: tile'lar** — görünüm 4 × 4 parçaya bölünür, her tile'ın kendi merkezi etrafında kendi serisi (FMM'deki "local expansion" gibi) ve kendi ψ_ref'i / seviye tablosu var; bir eleman ancak çok yakın olduğu tile'larda kendi formunda hesaplanır (orada akış hızlı). Set-up karede ~0.1–0.4 ms daha (sunucuda). Ölçüm: 46 rastgele sahne + bütün preset'ler + sentetik köşeler, Fit … 10 000×: 0 piksel farklı (tile'sız: o görünümde 494). Testler: `test_stream` +köşeler piksel piksel (onun 3 görünümü, 30° köşegen 16× / 1000×, ortak kuantumu olmayan m'ler, 60° köşede vortex çifti uzaktan, simetrik kutu 16× / 3000×, her biri 3 pan adımı: 0 piksel), image'lar tam / ψ(x,y) = −ψ(y,x), dd fonksiyonları (atan2, log, exp, sin, cos: 1e-31); ψ testi artık dd referansla; `test_gpu` eşiği 10× sıkı (GPU = ikiz). Sunucuda llvmpipe'ta fps ~%10–20 düşük görünüyor (gürültülü; gerçek ölçüm onun PC'sinde) | Pull, **F5**. 02_source_in_corner, density 2×: Fit'te köşe; 16×'te köşe (kumlanma?); köşeye 3000–10 000× zoom ve orada pan (çizgiler sıçrıyor mu, simetrik mi?). Diğer duvarlı preset'ler ve sector'ler bozulmadı mı? Bütün preset'lerde durma noktalarının yakınına zoom (lifting cylinder, Rankine). F3 ile fps (öncekiyle aynı mı?). İki benchmark'ı çalıştır, JSON'ları gönder. Tasks: Flowy 2.0: tests |
| ⏳ 🔧 V2-06c | Kod kontrolü, temizlik | **Onun isteği (4 Ara)**: "kullanılmayan, gereksiz, düzensiz kod var mı, çalışan hiçbir şeyi bozmadan". Tarama: cppcheck (kullanılmayan fonksiyon / alan, gereksiz kod), shader'da ve ikizde tek kullanımlı fonksiyon, TODO / debug kalıntısı. **Bulunan ve düzeltilen**: ölü kod — `StreamFrame::why` ve plot'taki "neden streamline yok" not kutusu (V2-06'dan beri hiç dolmuyordu), `FarTerm::ratio` (tile'lardan sonra okunmuyordu), `Benchmark::running()`; tekrar eden kod — seri hesabı (Horner) görünüm + tile için iki kez, source açısı + cut sayımı `ST_SOURCE` ve `ST_CUT` için iki kez → ikizde ve shader'da `seriesAt` / `relAngle` / `countCut`; gereksiz iş — her kayıt için yapılan `p / d` bölmesi (duvarlar, seri başlıkları için de) artık sadece gereken 3 yerde (GPU'da piksel başına daha az bölme); eskimiş yorumlar (`stream_field.h`'nin "Precision" bölümü V2-05'i anlatıyordu) ve CLAUDE.md'de iki eskimiş not. **Kalanlar bilerek bırakıldı**: `pressureCoefficient`, `u()` / `v()` (V2-07'de Cp haritası için), getter'lar, Qt'nin çağırdığı override'lar (cppcheck'in yanlış alarmları). **Doğrulama**: snapshot (27 sahne × 5 zoom × 3 nokta × 2 density = 746 frame; her frame'in kayıtları, tabloları, ψ_ref'i ve her pikselin coverage / ψ / w / jumps değeri, ikizden ve GPU'dan): önce / sonra **bit bit aynı**; testler, `test_gpu` (0 piksel farklı), program açılıyor | Pull, **F5**: her şey önceki gibi olmalı (hiçbir görüntü değişmedi). Tasks: Flowy 2.0: tests |
| ☐ V2-07 | φ çizgileri + field map'ler | φ çizgileri (kesikli, vortex branch cut'ında boşluksuz), \|V\| / φ / Cp map'leri ve legend; **CPU referans renderer** (GPU yoksa yedek + testlerde GPU↔CPU karşılaştırma) | Katmanları aç / kapat, pan / zoom |
| ☐ V2-08 | Stagnation point'ler | Newton (eleman ölçeğinde tohumlar, köşede üçlü kök, noise floor, singular tohum = NaN), dividing streamline'lar, işaretler | Preset'lerde noktalar ve dividing çizgiler 1.x ile aynı mı |
| ☐ V2-09 | Streamline okları | Çizgi üzerinde eşit aralıklı, pan / zoom'da kaymayan, titremeyen oklar; "Arrow density" ayarı | Oklara dikkatle bak: zıplıyor / titriyor mu |
| ☐ V2-10 | Solid bodies | Akışın nereden geldiği (origin) → body haritası; §7 kök neden 1–4, `open_elements`, gruplar, staged trace; sürüklerken her karede yetişecek kadar hızlı (async + incremental); 1.x ile çok görünümlü rastgele karşılaştırma (ROADMAP 14e) | Body'li preset'ler, zoom in / out, body sürükleme |
| ☐ V2-11 | Yüzey ve parçacık fiziği | Body yüzeyleri, Cp, pressure force, Kutta–Joukowski, yakın body'lerin ayrılması; particles + pulse travel time; Jobard–Lefer + RK4 (Pulses için) | `--selftest`; sayılar 1.x ile aynı |
| ☐ V2-12 | Verification + CLI | `verification` + `program_checks`, `--verify` raporu (HTML içinde görseller / MD / CSV) | `flowy --verify` → **108 / 108** |

### Faz C — Uygulama (aynı görünüm)

| # | Paket | İçerik | Nasıl denersin |
|---|---|---|---|
| ☐ V2-13 | Pencere kabuğu | Ahşap header + logo + SHEET pill, cetvel menü rayı, yan paneller (~320 px), plot kartı, status bar, title block; light / dark tema; 1536 × 864'e sığar | 1.x ile yan yana: aynı mı görünüyor |
| ☐ V2-14 | Sahne düzenleme | Sahne modeli + undo / redo, eleman paneli (ekle / düzenle / sil / çoğalt / gizle), plot settings, Select / Move / Pan modları, plot'ta sürükleme, değiştirilebilir kısayollar | Elle sahne kur, undo / redo, sürüklerken fps |
| ☐ V2-15 | Dosyalar ve güvenlik ağı | New / Open / Save / Save as / son açılanlar, preset menüsü, scene check (status bar + popup), autosave + çökme sonrası kurtarma, error log + hata penceresi + crash dosyası | Kaydet → aç (case 5), programı zorla kapat → kurtarma |
| ☐ V2-16 | Surface pressure paneli | Grafik, hover halkası, lift / drag ↔ Kutta–Joukowski | Body'li preset'lerde paneli 1.x ile karşılaştır |
| ☐ V2-17 | Animasyon | Particles + Pulses GPU'da (instanced, izler), hız ayarları | 144 Hz'de Particles / Pulses; sürükleme ile birlikte |
| ☐ V2-18 | Export | Figure PNG / SVG / PDF, data CSV, GIF / MP4 (ffmpeg birlikte gelir), CLI `--figure` / `--data` | Her formatta export, dosyaları aç |
| ☐ V2-19 | Help ve ayarlar | Verification dialog ("how" açıklamalarıyla), user guide (F1), sign conventions, kısayol editörü, About; ayarların kaydı | Help menüsünün hepsi |
| ☐ V2-20 | Açılış ve GPU | Splash / loading, ilk açılış, GPU kontrolü ve CPU yedeğe düşme, NVIDIA / AMD güçlü kartı otomatik seçme (1.x'teki yeniden başlatma hilesinin yerine), restart | Açılış süresi, GPU'yu kapatıp açma |
| ☐ V2-21 | Kunduz 1 | Şekillerden pixel art, konuşma balonu, plot'taki davranışlar (Static / Particles / Pulses), ~570 replik (veri dosyasından), remark'lar, View → Beaver | Kunduzla oyna: taşı, tıkla, animasyonlarda izle |
| ☐ V2-22 | Kunduz 2 | Q&A (P), ilk açılış turu (19 adım, spotlight, pencere kilidi, geri alma) | `--first-run` ile turu baştan sona |

### Faz D — Bitiriş

| # | Paket | İçerik | Nasıl denersin |
|---|---|---|---|
| ☐ V2-23 | Tam karşılaştırma | Bütün preset'ler × katmanlar × temalar 1.x ↔ 2.0 yan yana; random test (seed 2, 3); bütün golden testler | Karşılaştırma sayfasına göz at, kendi sahnelerin |
| ☐ V2-24 | Performans turu | Onun PC'sinde en kötü sahneler: %1 low ≥ 45 her yerde, Unlimited'da maksimum; çıkan darboğazlar | Yeni benchmark, V2-01 ile karşılaştırma |
| ☐ V2-25 | Paketleme 2.0.0 | windeployqt, zip + Inno Setup installer, workflow, ikon, sürüm 2.0.0; hiçbir şey kurulu olmayan PC'de test | Zip'i ve installer'ı başka bir PC'de dene |
| ☐ V2-26 | Temizlik ve birleştirme | Python 1.x kodu branch'ten çıkar (main'in geçmişinde ve `v1.0.0`'da kalır), README / CLAUDE.md C++'a göre, `v2` → `main`, Release `v2.0.0` | Son genel deneme |

Tahmin: 26 paket + denerken çıkacak ara paketler (muhtemelen 8–12 tane). Süre onun deneme hızına bağlı;
birkaç hafta.

## Sonra karar verilecekler (ilgili pakette sorulacak)

- Ayarlar 1.x ile ortak mı ayrı mı (ayrı olursa iki sürüm aynı PC'de karışmadan durur) — V2-19.
- Export'ta isteğe bağlı "klasik eşit aralıklı streamline" (Jobard–Lefer) seçeneği kalsın mı — V2-18.
- ~~Qt'nin tam sürüm numarası~~ → 6.12.1 (V2-02).
- GitHub'daki Windows kontrolüne testleri geri koymak (resmi Qt ile) — V2-25'ten önce, exe paketlemesiyle birlikte.
- Tekerlek zoom'u yumuşak (her çentik ~0.1 s'de akarak) mı olsun, 1.x gibi anında mı — V2-14 (sahne düzenleme) ile.
- V2-26 temizliğinde: `submission/` (1.0 teslim PDF'leri) 2.0'da kalsın mı; `benchmarks/` (1.x ölçümleri) kalsın mı;
  `ROADMAP.md` + `ROADMAP_V2.md` birleşsin mi. (Python 1.x kodu, `scripts/`, 1.x paketleme, `cpp/tools/` ve
  karşılaştırma araçları çıkar; C++ kökte toplanır; 1.0.0 `main` / `v1.0.0` / Release'te kalır.)

## Riskler

- **Solid bodies sürüklerken** (V2-10): her karede yetişemezse body sınırı 1–2 kare gecikebilir (çizgiler
  gecikmez). En zor paket.
- **Çok duvarlı sahneler** (V2-06): piksel başına 200 image; RTX 3050 kaldırmalı, Intel UHD'de dynamic
  resolution devreye girer.
- **Pulses** (V2-17): hazır çizgi kalmadığı için çizgiler arka planda ayrıca hesaplanır.
- **Çok derin zoom'da float32**: view-centre tekniği mock-up'ta x = 900, y = 600, 10 000× zoom'da çalıştı;
  yine de sınırda CPU (double) renderer'a geçiş yedek olarak hazır.

## Geliştirme ortamı (Windows, tek seferlik — 2 Ara'da kuruldu; ayrıntılar README'de)

1. **Visual Studio Build Tools 2022** (https://aka.ms/vs/17/release/vs_BuildTools.exe) → "Desktop development
   with C++" (MSVC v143 x64/x86, Windows 11 SDK, C++ CMake tools).
2. **CMake** (https://cmake.org/download/, "Add CMake to the PATH"); sonra bilgisayarı yeniden başlat.
3. **VS Code**: "C/C++ Extension Pack" (C/C++ + CMake Tools).
4. **Qt 6.12.1 → MSVC 2022 64-bit**, resmi installer ile (https://www.qt.io/download-qt-installer-oss, ücretsiz Qt
   hesabı, Custom installation, `C:\Qt`). aqtinstall bu sürümü kuramıyor.
5. **GitHub Desktop** → Current branch → `v2` → Pull. VS Code'da `Flowy.code-workspace`'i aç → preset
   `windows-dev` → **F5**: sadece değişen dosyalar derlenir ve program açılır. VS Code'suz: `run-flowy2.bat`.
