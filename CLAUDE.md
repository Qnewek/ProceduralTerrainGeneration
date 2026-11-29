# CLAUDE.md — Procedural Terrain Generator

Kontekst dla nowej instancji Claude. Projekt: desktopowa aplikacja C++20 / OpenGL 4.5 do interaktywnego
generowania terenu (szum Simplex, erozja hydrauliczna, multi-noise terrain jak w Minecraft 1.18+, biomy).
UI w Dear ImGui + ImPlot. Projekt dyplomowy autora, rozwijany dalej. Właściciel pisze po polsku.

Plan napraw i rozwoju: `docs/ROADMAP.md` (ID zadań `B*`, `A*`, `F*` są tam zdefiniowane).

## Build i uruchomienie

- CMake (`CMakeLists.txt` + `CMakePresets.json` w katalogu głównym) + vcpkg w trybie manifestu (`vcpkg.json`,
  `builtin-baseline` = commit vcpkg z wersjami bibliotek). Tylko Windows x64, MSVC (VS 2022), generator Ninja,
  triplet `x64-windows-static` (statyczny CRT, jeden exe bez DLL). Presety: `x64-debug`, `x64-release`.
  Build trafia do `out/build/<preset>/` (ignorowane). Pierwszy configure buduje zależności vcpkg (~3 min).
- Build z CLI wymaga środowiska MSVC (Developer PowerShell / `VsDevCmd.bat -arch=x64`) i `VCPKG_ROOT`
  (VS ustawia go na swój vcpkg):
  ```
  cmake --preset x64-release
  cmake --build --preset x64-release
  ```
  W VS: *Open Folder* na katalogu repo — VS czyta presety sam.
- Targety: `ptg_vendor` (`stb_image` impl., bez ostrzeżeń), `ptg_core` (`INTERFACE` agregujący `ptg_config`, `ptg_gis`,
  `ptg_hydrology`, `ptg_mesh`, `ptg_export`, `ptg_project` w `terrainGeneration/` — bez GL/ImGui, pod testy),
  `ptg_platform` (`platform/ResourceDir.*`), `ptg_render` (`opengl/` + `scene/`, bez ImGui), `ProceduralTerrainGenerator` (exe),
  `ptg_gpu_check` (exe), `ptg_veg_tools` (exe), `ptg_tests`. `/W4 /WX /permissive-` dla targetów własnych (GCC/Clang `-Wall -Wextra -Werror`);
  nagłówki zależności są `SYSTEM` (`/external:W0`), więc ich ostrzeżenia nie przerywają buildu. Opcja `PTG_USE_PCH` (domyślnie `ON`) włącza precompiled headers.
- Shadery/tekstury czytane z `res/`: `platform::EnterResourceDir` sprawdza kolejno katalog exe, katalog roboczy i
  `PTG_RESOURCE_DIR` (= `ProceduralTerrainGenerator/` w źródłach, wpisany przez CMake). `cmake --install` kopiuje wszystkie 3 exe wraz z `res/`. Hot-reload działa na źródłach.
- CI: `.github/workflows/build.yml` — Windows (`windows-2022` = VS 2022, jak lokalnie), oba presety, vcpkg na commicie z baseline
  (cache binarek w `actions/cache`), testy jednostkowe, a w Release `cmake --install` oraz `ptg_gpu_check.exe --no-timings` na Mesa llvmpipe (programowy GL 4.5: `opengl32.dll` +
  `libgallium_wgl.dll` z mesa-dist-win obok kopii exe, wersja i SHA256 archiwum w `MESA_VERSION` / `MESA_SHA256` w workflow, cache w `actions/cache`),
  plus job `linux-core-tests` na `ubuntu-latest` (GCC `-Wall -Wextra -Werror` + ASan/UBSan dla `ptg_core`/`ptg_tests` oraz testy skryptów Pythona w `tools/`).
  Nie kładź tych DLL w `out/build` — aplikacja ruszy wtedy na CPU. Lokalnie llvmpipe: to samo w katalogu poza buildem, `GALLIUM_DRIVER=llvmpipe`.
- Testy: `ctest --preset x64-release` (doctest, target `ptg_tests`, kod w `ProceduralTerrainGenerator/tests/`, `ptg_core` + `ptg_platform` + `telemetry/`).
  Presety `x64-*` pomijają testy z etykietą `gpu`; preset `x64-release-gpu` uruchamia `ptg_gpu_check --no-timings` i `ptg_veg_tools --vegetation-preview`.
  Szczegóły doctesta: `out\build\x64-release\ptg_tests.exe`. Pliki czytane przez testy: `tests/data/` (`PTG_TESTS_DIR`); `light_set.json` =
  `light_set_json` z `terrain_materials.json` (pilnuje `tools/test_fetchers.py`) — zmiana listy materiałów wymaga nowej wersji tego pliku. Mapy testowe są niekwadratowe. Znany błąd = test z `doctest::should_fail()`
  i ID z ROADMAP; po naprawie błędu test zacznie zgłaszać niepowodzenie, wtedy usuń oznaczenie.
- **Test generacji: `out\build\x64-release\ptg_gpu_check.exe`** (ukryte okno, potrzebny GPU z OpenGL 4.5; uruchamiaj po każdej
  zmianie shaderów generacji; narzędzia roślinności w `out\build\x64-release\ptg_veg_tools.exe`). Sprawdza: wartości skończone i w zakresie opcji (każda opcja, ridge, wyspy, metody terenu), determinizm i wpływ seeda,
  zagnieżdżone splajny (GPU = `nested::Evaluate`), zgodność id i kolorów biomów (też biomów Imported map, `mapbiomes:`), chunki i poziomy LOD bit w bit z pełną mapą, mapę pochodnych na mapach o znanych pochodnych, udział wody domyślnego świata
  (55–65%, ≥ 80% lądu w kontynentach), rzeki (obie metody: zakres, jeden przebieg = dwa, chunki), erozję (krople i rury), pędzle (GPU = `sculpt::Apply`); potem czasy GPU generacji i erozji.
  Nowa opcja generacji = nowy przypadek w `CheckRanges` (`tools/GpuHeightCheck.cpp`).
- **Wielkość liter ścieżek = dokładnie taka jak w gicie** (`git ls-files`): `src/opengl`, `src/platform`, `src/scene`, `src/subSystems`,
  `src/telemetry`, `src/terrainGeneration`, `src/tools`, `src/ui`, `src/vendor`, `res/shaders`, `res/textures`.
  Dotyczy kodu (`#include`, `"res/..."`), ścieżek w `CMakeLists.txt` i nazw katalogów na dysku.
  Windows i git (`core.ignorecase=true`) nie wyłapią rozjazdu — wyjdzie dopiero na Linuksie.
- Nowy `.cpp` trzeba dopisać do odpowiedniego targetu w `CMakeLists.txt` (lista jawna, bez glob).
  Kod obcy, trzymany w repo (`src/vendor/`), idzie do `ptg_vendor` — tam nie ma `/W4 /WX`.
- Nowa biblioteka: dopisać do `vcpkg.json` i `find_package` + `target_link_libraries` w `CMakeLists.txt`.
  Aktualizacja wersji bibliotek = zmiana `builtin-baseline` (commit z github.com/microsoft/vcpkg).

## Struktura

```
ProceduralTerrainGenerator/
  src/
    Application.cpp              main(): new TerrainGenApp → Initialize → Start
    subSystems/
      TerrainGenApp.*            okno GLFW, pętla główna, layout 4 paneli ImGui, przełączanie trybów (`ITerrainMode` + `AppServices` + `RenderContext`); lewy panel = zakładki widoku
                                 (Display, Camera, Sun & sky, Materials, Presets, Saving, About), prawy = zakładki generacji subsystemu trybu
      ITerrainMode.h, AppServices.*, RenderContext.h   interfejs trybu oraz współdzielone zasoby GPU (generator, erozja, woda, materiały, modele roślin)
      NoiseBasedGenerationSys.*  tryb "Noise heightmap": jeden szum + erozja (podgląd obok)
      TerrainGenerationSys.*     tryb "TerrainGen": 3 szumy + splajny + biomy, edytory ImPlot
      MapImportSys.*             tryb "Imported map": projekt z jedną kopią roboczą mapy (z pliku mapy, z projektu .ptgmap albo wysłana z innego trybu),
                                 zakładki Project (Open/Save/Save as, Ctrl+S, `*`), Edit, Biomes, Vegetation i Load, Saving = paczka eksportu;
                                 MapImportEdit.cpp = zakładka Edit tej klasy (erozja, wygładzanie, skala wysokości, oryginał, Cofnij/Ponów, morze);
                                 MapFileBrowser.* = zakładka Load (wybór pliku, podgląd nagłówka, wycinek, zmniejszenie);
                                 MapBrushController.* = pędzle (wybór aktywnego pędzla, wejście myszy, async depth picking, obrys, GpuSculpt);
                                 MapHydrologyController.* = sieć rzek i jezior w tle + sekcja „Rivers and lakes”;
                                 MapBiomesPipeline.* = zakładka Biomes (klimat z terenu w tle, pokrycie terenu i georeferencja, malowane biomy, przebieg GPU);
                                 MapVegetationController.* = zakładka „Vegetation” (rośliny automatyczne w tle, pędzel roślin, kropki 2D, lista modeli)
    terrainGeneration/
      WorldConfig.h              umbrella łącząca nagłówki domenowe: `TerrainConfig.h`, `BiomeConfig.h`, `RiverConfig.h`, `ErosionConfig.h`, `SplineConfig.h` + `NoiseMapConfig`
      MapProjectSession.*        stan sesji projektu Imported map (wersja mapy, dirty, ścieżka, okno „Unsaved changes”) — bez GL/UI, pod testy
      Noise.h                    noise::NoiseConfigParameters (fBm, ridge, island, redistribution); sam szum jest tylko w GLSL
      MapBiomes.*                biomy mapy niegenerowanej (Imported map): `mapbiomes::Settings` (JSON w projekcie), C i M z mapy w metrach (`ComputeClimate`:
                                 odległość od brzegu, rzeźba w promieniu), wysokość dla klimatu (`ClimateHeight`) — wzorzec CPU dla `map_biome_compute.shader`
      GeoReference.*             georeferencja map rzeczywistych (D3): stopnie (EPSG 4326) i Transverse Mercator (UTM, ETRS89, PUWG 1992/2000), piksel ↔ układ ↔ stopnie,
                                 odczyt znaczników GeoTIFF (`FromGeoTiffTags`), wycinek i zmniejszenie (`Cropped`); TiffFile.* = wspólne otwieranie TIFF (libtiff)
      LandCover.*                mapa klas pokrycia terenu (D3, np. ESA WorldCover) pod mapą: kilka plików GeoTIFF uint8, większość z k × k próbek, rozciągnięcie bez georeferencji
      BiomePaint.*               malowane biomy Imported map (D2): warstwa (paleta nazw + slot i siła na teksel), dab pędzla, slot → biom tabeli po nazwie,
                                 materiały teksela pomalowanego — wzorzec CPU mieszania w `map_biome_compute.shader`
      Biome.*                    biom = zakresy 6 parametrów (5 szumów + elewacja) + kolor; najbliższy biom (Nearest) i wagi przejść (BlendWeight) — opis reguł, które liczy biome_compute.shader
      Grid.h                     mapy Grid<T>
      SplineSampling.*           próbkowanie splajnu do tablicy (dla GPU i wykresu w edytorze), `EvaluateSpline` = wartość w jednym punkcie
      NestedSpline.*             metoda NESTED: drzewo krzywych C → M → W (`nested::Evaluate` = wzorzec CPU dla `terrain.glsl`), przeliczenie z LAYERED
                                 (`FromLayered`), spłaszczenie dla GPU (`Flatten`), walidacja (`Problem`), ścieżka edytora (`ValidPath`)
      Frustum.h                  płaszczyzny frustum z macierzy i test AABB (culling chunków)
      Preset.*                   zapis/odczyt WorldConfig i NoiseMapConfig jako JSON + walidacja; opcjonalne `mapOffset` (położenie mapy częściowej)
      Places.*                   nazwane miejsca trybu (kamera przed Model scale, yaw/pitch, `mapOffset`) w jednym pliku JSON: places/world.json, places/noise.json
      HeightmapExport.*          zapis mapy jako PNG 16-bit, RAW R16 lub EXR float32 w metrach (własny zapis, bez kompresji); FileIO.* = zapis przez plik tymczasowy
      ExportManifest.*           <nazwa>.json paczki eksportu: rozmiar i wysokości w metrach, kodowanie każdego pliku, poziom morza, wskazówki importu, parametry generacji,
                                 lista materiałów (plik splat + kanał, mapa wag) i biomów (id, nazwa, kolor, udział); `ReadSource`/`ListPacks` = odczyt paczki dla „Load from pack”
      MaterialExport.*           mapy materiałów i biomów paczki (8-bit PNG): splat RGBA po 4 materiały, mapa wag na materiał, id i kolory biomów; Normalize = suma 255 na teksel
      TerrainMesh.*              siatki eksportu (metry, Y w górę): pełna siatka mapy, LOD-y (meshopt_simplify bez fałd), błąd wysokości, kafle, woda (quad, zupa trójkątów → siatka)
      MeshFile.*                 zapis GLB (glTF 2.0, ręcznie: JSON + bufor; węzeł = prymityw na materiał) i OBJ; MeshExport.* = pliki siatek paczki (LOD-y z kaflami + woda), bez GL — w tle
      EngineExport.*             paczka dla silników: kopie tekstur materiałów obecnych na mapie (`materials/<asset>/`, `TileMetres`) i skryptów importu (`res/engine` → `engine/`)
      VegetationExport.*         roślinność paczki: PlaceChunk na chunkach skończonej mapy (jak świat nieskończony) → _vegetation.json, modele z LOD-ami aplikacji → vegetation/*.glb
      HeightmapImport.*          odczyt mapy z PNG, R16/RAW, GeoTIFF (libtiff), SRTM .hgt, ESRI .asc; format po rozszerzeniu, nowy = czytnik i rozszerzenie w tym pliku;
                                 `Inspect` = sam nagłówek, `Import(ImportOptions)` = odczyt → wycinek → NoData (tylko w wycinku) → zmniejszenie → wynik ≤ 8192²;
                                 próbki |v| ≥ 1e30 to też NoData (±FLT_MAX bez znacznika)
      DemTools.*                 mapy rzeczywiste: wypełnianie NoData z sąsiadów, wycinek, zmniejszenie (średnia bloków), piksel w metrach ze stopni
      MapProject.*               plik projektu .ptgmap: sygnatura + długość + nagłówek JSON (rozmiar, piksel, morze, źródło, preset, przewyższenie) + bloki zlib
                                 (float32 w metrach rozdzielone na 4 płaszczyzny bajtów): kopia robocza i oryginał (tylko gdy się różni); zmiana pól = podbicie `currentVersion`
                                 (2 = ustawienia rzek jako JSON `preset::RiversJson`, 3 = ustawienia biomów `mapbiomes::ToJson`, 4 = malowane biomy: paleta
                                 w nagłówku `biomePaint`, blok `biomePaint` = zlib uint16 LE; 5 = georeferencja `georeference` w nagłówku; 6 = rośliny `vegetation`
                                 {enabled, density 0–3}; 7 = rośliny z pędzla: `placedPlants` {palette, count} w nagłówku, blok `placedPlants` =
                                 zlib `placedplants::Pack`; starsze wersje nadal czytane)
      MapEdit.*                  operacje na mapie w metrach (wygładzanie pudełkowe, skala + przesunięcie, `ErosionScale`) i historia Cofnij/Ponów z limitem pamięci
                                 (`DropLast` = cofnięcie wpisu operacji, która nie powiodła się po `Push`)
      Sculpt.*                   pędzle (podnieś, obniż, wygładź, spłaszcz, szum) na CPU = wzorzec `sculpt_compute.shader`, zanik, rzut kursora na teksel mapy (głębia → teksel)
      CameraMath.*               matematyka kamery edytora: rozglądanie, orbita wokół punktu (punkt zostaje w tym samym miejscu widoku), przesuwanie, jednostki na piksel
      GenerationJob.h            jedno zadanie generacji w tle (std::async + TryTake)
      MaterialSets.*             zestawy materiałów terenu (domyślny + sets/<id>/set.json), materiał zastępczy dla numerów spoza listy (`Resolve`),
                                 przeskalowanie map do rozmiaru warstwy (`ResampleImage`) — bez GL, pod testy
      ModelSets.*                zestawy modeli roślinności (domyślny + sets/<id>/set.json), modele zastępcze (aliasy nazw), ścieżki źródeł/cache/eksportu,
                                 plik wybranych zestawów settings/assets.json — bez GL, pod testy
      AssetImport.*              dodawanie modeli i materiałów do zestawów (`ptg_mesh`, cgltf, testy): kopia glTF z plikami, do których się odwołuje,
                                 rozpoznanie map po nazwach (ambientCG / Poly Haven), kopie map jako albedo/normal/…, dopisanie do listy zestawu, nowy zestaw z folderu
      LandStats.*                udział wody i masy lądu (flood fill) z rzadkiej próbki świata (GpuHeightGenerator::SampleTerrain); „Land statistics” w zakładce Terrain i sekcja land: w --gpu-check
      Hydrology.*                sieć rzek regionu (metoda REGION): priority-flood, spływ D8, akumulacja, jeziora, biegi rzek → siatki dla RiverMap;
                                 `ComputeOnMap` = sieć całej mapy w metrach (Imported map)
    opengl/                      cienkie wrappery i renderery (`ptg_render`, bez ImGui — panele UI w `ui/RenderPanels`): Shader, VertexArray/Buffer, IndexBuffer, TextureClass, Renderer, GpuQuery, DisplayMode.h, PatchGrid.*
      GpuBindings.h              rejestr wszystkich jednostek tekstur (0–15), UBO i SSBO; te same liczby w res/shaders/common/bindings.glsl (makra UNIT_*, UBO_*, SSBO_*)
      TerrainView.*              siatka + shader + tekstury (TERRAIN/OVERLAY/BIOMES), wspólny dla obu trybów
      GpuHeightGenerator.*       jedyna generacja: szum, teren i biomy w compute shaderach (GenerateWorld = teren + biomy w jednym przebiegu)
      NoisePreview.*             podgląd edytowanego szumu jako mapa 2D w panelu ImGui (≤ 512 tekseli na dłuższym boku, preview_compute.shader = skala szarości)
      RiverMap.*                 sieć rzek z Hydrology na GPU (2 tekstury, jednostki 8–9), czytana przy generacji przez common/rivers.glsl, + siatka wody rzek i jezior
      GpuSurfacePass.*           mapa pochodnych (gradient + laplasjan) z mapy wysokości; uruchamia ją TerrainView i ChunkWorld (RunRegion = tylko wokół zmienionego prostokąta)
      AsyncRead.*                odczyt z GPU bez czekania (bufor pikseli + fence): Start*, w kolejnych klatkach Ready(), potem Take(); próbka rzek, głębia pod pędzlem
      GpuErosion.*               erozja w compute: kroplowa (erosion_droplet_compute.shader, algorytm dawnej wersji CPU) albo rury wirtualne + termiczna
                                 (erosion_pipe_compute.shader); metoda = ErosionConfig::method
      GpuSculpt.*                pędzel na GPU (sculpt_compute.shader): jeden dab w kwadracie wokół pędzla, wprost do warstwy wysokości
      Sky.*                      atmosfera: LUT transmitancji i widoku nieba (rozpraszanie Rayleigh/Mie/ozon, compute, co klatkę) + tło 3D (niebo, tarcza słońca, gwiazdy)
      Clouds.*                   chmury wolumetryczne: szumy 3D + mapa pogody (raz), ray march w compute w połowie rozdzielczości, składane przez niebo / po scenie
      ShadowMap.*                cienie słońca: cascaded shadow maps (teren + roślinność), dane kaskad w FrameBlock; WaterSurface.* = woda
      ChunkWorld.*               „Infinite generation”: quadtree chunków 128² z LOD wokół kamery, kolejka wg odległości, cache, skirts, rysowanie shaderem terenu
      TerrainMaterials.*         materiały terenu (tryb TEXTURED): lista z terrain_materials.json, texture arrays (albedo+wysokość, normal+roughness+AO; jednostki 4, 5)
                                 + UBO parametrów FS (binding 0)
    scene/                       kamera i światło (`ptg_render`, bez ImGui)
      Camera.*                   kamera FPS (WASD, Space/lewy Shift, M = mysz, Esc = zwolnij mysz)
      LightSource.*              słońce: światło kierunkowe (azymut, pora dnia = wysokość, cykl dnia), ambient, mgła (zamglenie wysokościowe + zanikanie na granicy)
    platform/                    warstwa platformowa (`ptg_platform` + dialogi okienkowe aplikacji)
      ResourceDir.*, PathUtf8.h  szukanie `res/` obok exe / roboczego / `PTG_RESOURCE_DIR`; konwersje UTF-8 dla `std::filesystem::path`
      FileDialog.*               systemowe okna otwierania i zapisu pliku oraz wyboru folderu (tylko Windows, comdlg32 + IFileOpenDialog); przy porcie na Linuksa do zastąpienia
    telemetry/                   pomiary wydajności (`FrameMetrics.*`, `RollingStats.h`, `FlightRecord.h`)
    tools/                       osobne programy narzędziowe GPU (`ptg_gpu_check`: `GpuCheckMain.cpp`, `GpuHeightCheck.*`; `ptg_veg_tools`: `VegetationToolsMain.cpp`, `VegetationCheck.*`, `VegetationBench.cpp`)
    ui/                          panele Dear ImGui / ImPlot i projekcja 2D/3D
      RenderPanels.*, MaterialsPanel.cpp, VegetationModelsPanel.cpp   sekcje ImGui dla klas `opengl/` i `scene/`
      AssetImportPanel.*         sekcje „Add models” (zakładka Vegetation) i „Add materials” (Materials): formularz pojedynczego pliku, okna „New model set” /
                                 „New texture set” z folderu; kopiowanie w tle (`GenerationJob`), potem `ReloadSet` aktywnego zestawu albo `SwitchSet` na nowy
      EditorCamera.*             sterowanie myszą jak w edytorach (prawy, Alt + lewy, środkowy, kółko)
      PresetPanel.*, PlacesPanel.*, PackPicker.*, WorldPresetsSection.h   sekcje zakładki Presets i pozycja mapy częściowej
      ErosionPanel.*, RiverSettingsPanel.*, SplineEditorPanel.*, NestedSplineEditor.*   panele ustawień i edytory splajnów
      MapLabels.*, ViewportProjector.*   projekcja napisów map, obrysu pędzla i kropek roślin na ekran
      ExportPanel.*, SendToImported.*    eksport paczek oraz wysyłanie mapy do trybu Imported map
      BiomeEditor.*, BiomeSettingsPanel.*  edytor tabeli biomów i wspólne ustawienia biomów
      PanelTabs.*, utilities.*   zakładki panelu i helpery ImGui (`NoiseImGui`, `DisplayModeImGui`...)
    vendor/                      stb_image (jednostka translacji implementacji)
  tests/                         testy jednostkowe `ptg_core`, `ptg_platform` i `telemetry/` (doctest)
  res/shaders/
    TerrainShaders/              VS → TCS → TES → FS, jedyny zestaw dla terenu (oba tryby)
    ComputeShaders/              height_compute.shader (szum, teren), biome_compute.shader, map_biome_compute.shader (biomy Imported map), surface_compute.shader, erosion_droplet/pipe_compute.shader; wspólne: common/noise.glsl, noise_params.glsl, simplex.glsl, surface.glsl,
                                 terrain.glsl (wysokość terenu z C/M/W), rivers.glsl (żłobienie koryt), world_input.glsl (wspólny bufor wejściowy), biomes.glsl (reguły biomów, klimat, modyfikatory terenu, mieszanie materiałów),
                                 bindings.glsl (= GpuBindings.h), hash_noise.glsl (hash + value noise bez tablic), brdf.glsl (połysk Blinn-Phong terenu i roślin)
    common/materials.glsl        próbkowanie materiałów w trybie TEXTURED (triplanar, anti-tiling), blok TerrainMaterialBlock = TerrainMaterials::Block
    sky_vertex/fragment.shader   niebo; kolory nieba i światła w common/sky.glsl (z LUT), mgła w common/fog.glsl; model atmosfery common/atmosphere_model.glsl, LUT-y w AtmosphereShaders/;
                                 chmury: CloudShaders/ + common/clouds.glsl (gęstość, mapa pogody, cień chmur w sunShadow)
  res/engine/                    importery paczki eksportu kopiowane do niej („Engine import scripts”): unity/Editor/PtgPackImporter.cs (Unity Terrain),
                                 godot/addons/ptg_import (wtyczka Godot 4: kafle siatki glTF, shader materiałów, kolizja, woda, MultiMesh roślin), README.md;
                                 sprawdzenie Godota: tools/check_godot_import.bat na paczkach z testu „Engine sample packs” (tests/engine/godot_import_check.gd)
  res/textures/terrain_materials.json   lista materiałów (kolejność = id); same tekstury w res/textures/terrain/ (poza gitem)
tools/fetch_textures.py          pobiera tekstury materiałów (CC0, Poly Haven / ambientCG), tylko biblioteka standardowa Pythona;
                                 `--set light` = te same materiały w 1K do res/textures/sets/light/ z set.json (`resolution` 512) — lekki zestaw
tools/fetch_models.py            pobiera modele roślinności i kamieni (CC0 glTF, Poly Haven) z mapami alpha liści
CMakeLists.txt, CMakePresets.json, vcpkg.json   build; GLFW, GLEW, glm, ImGui, ImPlot, stb, libtiff (z zlib, tylko ptg_core i testy), zlib (projekty .ptgmap, ptg_core) z vcpkg
.github/workflows/build.yml      CI (Windows x64 Debug/Release, build + testy jednostkowe)
```

## Przepływ danych (jak to działa)

1. Aplikacja generuje mapy wyłącznie na GPU (`GpuHeightGenerator`). UI ustawia flagi w `WorldRequest` / `NoiseRequest`, a `Update()` subsystemu
   (co klatkę, przed `Draw`, w wątku głównym) uruchamia compute shader, który pisze wprost do tekstury warstwy `TerrainView` (`LayerTexture`).
   Biomy liczą w shaderze wszystkie 5 szumów, więc nie ma osobnych tekstur szumów ani zależności między krokami.
   Generacji na CPU nie ma (usunięta 2026-11-08; ostatnia wersja z nią: `56eae39`).
2. Mapy na CPU powstają tylko na żądanie przez `TerrainView::ReadLayer` (eksport). Erozja (od 2026-11-16) też na GPU: `GpuErosion` w `Update()`
   czyta warstwę TERRAIN (albo OVERLAY, gdy erozja się kumuluje) i pisze OVERLAY. Mapa z pliku w trybie Imported map idzie przez `TerrainView::SetLayer`.
   Tekstury mają niezmienny storage, nowa powstaje przy zmianie rozmiaru.
3. Siatka (`TerrainView`): stała siatka `mapResolution × mapResolution` (50×50) patchy-quadów o rozmiarze
   `width * worldUnitsPerTexel` (= 4, `GetWorldWidth()`), rysowana `GL_PATCHES` (4 wierzchołki).
4. TCS: w 3D poziom teselacji z długości krawędzi na ekranie (`tessPixels`, suwak „Terrain detail”, 1–64), w widoku 2D po staremu 4–64 od odległości (ma zostać ostry). Normalna i kolor biomów liczone w FS na piksel (z `surfaceMap` / `biomeMap`). TES: próbkuje `heightMap`,
   przesuwa wierzchołek o `height * heightScale`, bierze normalną z `surfaceMap`, koloruje wg `displayMode`
   (0 grey, 1 topo, 2 mono, 3 biomy z `biomeMap`, 4 nachylenie, 5 krzywizna, 6 TEXTURED — materiały liczy FS z `splatMap`, 7 LAND COVER — klasy pokrycia z `landCoverMap`, tylko Imported map). `surfaceMap` (gradient + laplasjan surowej wysokości, `RGBA16F` = `GpuSurfacePass::format`; kolory biomów `RGBA8` = `GpuHeightGenerator::colorFormat`)
   liczy `TerrainView::Draw` przez `GpuSurfacePass`, tylko gdy warstwa wysokości zmieniła się od ostatniego razu (`LayerTexture` oznacza ją jako nieaktualną;
   `LayerTextureRegion` — dab pędzla — tylko prostokąt, sumowany do następnego Draw).
5. Tryb „infinite” (TerrainGen i Noise heightmap) to `ChunkWorld`: w `Update(camera)` subsystem woła `Plan` (chunki w zasięgu „Render distance”)
   i `GenerateNext` z własną funkcją generującą (`GpuHeightGenerator` z originem chunka i `islandSize` = rozmiar mapy), a `Draw` rysuje chunki zamiast `TerrainView`.
   Każde żądanie (`Request*`) w tym trybie unieważnia wszystkie chunki; skończona mapa jest odświeżana po powrocie do „Partial generation”. Eksport i erozja działają tylko na skończonej mapie.
   Pozycja mapy p (teksele) leży w świecie w `mapOrigin + p * worldUnitsPerTexel`; `mapOrigin` ustawia świat tak, że pokrywa skończoną mapę (`AlignWithMap`).
   Mapa częściowa to wycinek świata: `mapOffset` (subsystem) = pozycja mapy jej teksela (0, 0), generacja z `MapArea::origin = mapOffset` i `islandSize` = rozmiar
   mapy (wyspa zostaje w początku świata), `TerrainView::SetMapOffset` przesuwa siatkę, więc środek mapy leży w `mapOffset * worldUnitsPerTexel`. Wyjście
   z „Infinite generation” ustawia `mapOffset` pod kamerą (`OffsetUnder`), Display → „Partial map” pozwala ją przesunąć / śledzić kamerę. Region rzek (REGION)
   i „Land statistics” liczone wokół środka mapy z offsetem. W TerrainGen chunki działają też w trybie częściowym, ograniczone do prostokąta mapy
   (`ChunkWorld::SetBounds`, nierysowane): z nich roślinność (`VegetationLayer` odrzuca rośliny poza prostokątem), trawa (obszar przycięty) i cienie
   (rzuca teren chunków — chunk na krawędzi rzuca też cień terenu tuż za mapą); checkbox „Plants, grass and shadows”. `--gpu-check` (`chunk: moved map`)
   sprawdza, że mapa z offsetem równa się bit w bit tym samym tekselom mapy z początku świata.

Wartości szumów są w [-1, 1]. Konwencja indeksowania: `map[y * width + x]`.

## Konwencje kodu

- Klasy PascalCase, metody PascalCase, pola camelCase, parametry ctor/Initialize z prefiksem `_` (`_width`).
- Wzorzec: konstruktor domyślny + `bool Initialize(...)` + `Resize(...)`; błędy jako `return false` +
  `std::cout << "[ERROR] ..."`; logi `"[LOG] ..."`.
- Mapy jako `Grid<T>` (`terrainGeneration/Grid.h`: `HeightField`, `BiomeMap`) — bez surowych `new[]/delete[]`.
  Do OpenGL przez `.Data()`. OpenGL obiekty w `std::unique_ptr`.
- Warstwy (A3): parametry świata to same dane w `WorldConfig.h`, trzymane przez subsystem (`world` / `config`).
  Generatory (`GpuHeightGenerator`, `GpuErosion`) **nie trzymają configu** — dostają `const XxxConfig&` w każdym wywołaniu.
  UI (immediate-mode w subsystemach: `ImGuiDisplay/Presets/Saving`, `ImGuiRightPanel`, `ImGuiOutput`) edytuje config i zgłasza żądanie (`Request*`),
  subsystem generuje w tle i przekazuje wynik do `TerrainView`. Stan edytorów (wybrany szum, wciśnięte przyciski) to nie config.
- Includy własne po nazwie pliku (`#include "Noise.h"` — katalogi `src/*` są w include path targetów).
  Zależności z vcpkg bez podkatalogu (`"imgui.h"`, `"implot.h"`, `"stb_image.h"`, `<GL/glew.h>`, `"glm/glm.hpp"`).
- Komentarze po angielsku, w stylu `//@param`.

## Pułapki — przeczytaj zanim zaczniesz zmieniać

- **Rozmiary zawsze jako `(width, height)`** (ujednolicone w B5) — nowe API też tak. Mapy niekwadratowe
  powinny działać; zmieniając generację sprawdź też taki przypadek.
- Tablica permutacji szumu zależy tylko od seeda (`noise::MakePermutation` w `terrainGeneration/Permutation.h`, test z ustalonymi wartościami w `PermutationTests.cpp`);
  zmiana tablicy lub tasowania zmienia każdy wygenerowany świat.
- Erozja (`GpuErosion`, tryb Noise heightmap, tylko skończona mapa): każda metoda ma własną mapę wynikową — krople w warstwie OVERLAY `view`, rury w warstwie TERRAIN
  drugiego widoku `pipesView` (TerrainView ma tylko jedną wolną warstwę wysokości; jednostki tekstur 0–2 są zajęte). Kolejne „Erode map” kumulują się na mapie metody
  (`ErodedMap::fromBase`), nowy szum lub „Reset” zaczyna obie od TERRAIN. „Compare both methods” eroduje obiema naraz i rysuje 3 mapy obok siebie (oba widoki dostają
  te same `SetFlatViewBounds`). Podpisy map (`MapLabels::Place` w `Draw` rzutuje środek górnej krawędzi każdej mapy macierzą kamery albo kamery 2D z `TerrainView::FrameBlock`,
  `MapLabels::ImGuiDraw` rysuje je na `GetBackgroundDrawList` — nad sceną, pod panelami) pojawiają się, gdy obok szumu jest choć jedna mapa po erozji.
- Erozja w TerrainGen (od 2026-11-20): tylko mapa częściowa (w świecie nieskończonym odrzucona — symulacja, nie deterministyczna generacja). Kopia po erozji
  w warstwie OVERLAY `view` (`SetOverlaySplat(true)`: rysowana z mapą materiałów terenu; biomy i splat są te z mapy, nie przeliczane), obok mapy w X
  (`ErodedShift`), z drugim `WaterSurface::DrawMap` (morze z wysokości kopii, rzeki i jeziora z poziomów sieci) i podpisami. Parametry w `WorldConfig::erosion`
  (preset świata; `pipes.heightScale` = 256 pod skalę 1024). Każde `request.terrain` w `GenerateFinite` i wyjście do świata nieskończonego wołają `ResetErosion`.
  Rośliny kopii: `vegexport::PlaceMap` na odczytanej kopii (wątek roboczy, `ErodedTerrain::version` odrzuca wynik starszej kopii) → `ToAppInstances` →
  `VegetationLayer::SetExtraInstances` (osobny zakres bufora, kwadraty chunku poziomu 0 do cullingu; zostaje przy `Update`/`ForgetChunks`); powyżej 2048² tylko drzewa.
  Trawa i cień terenu na kopii — nie ma (biorą się z chunków). „Follow camera” czeka, gdy kopia jest pokazana (lot nad kopię przesunąłby mapę i ją skasował);
  wyłączenie biomów czyści rośliny kopii, włączenie (`RequestBiomes`) rozmieszcza je znowu. Krople: mapa w buforze stałoprzecinkowym (2^-24, |h| ≤ 127) zmienianym `atomicAdd` (GL 4.5 nie ma
  atomików float), krok `i` wszystkich kropel przed krokiem `i + 1` jak w wersji CPU (dispatch na krok, paczki po `dropletBatch`); kolejność zapisów nie jest stała,
  więc wynik nie jest bit w bit powtarzalny (statystycznie zgodny z CPU — sprawdzone na legacy). Rury: 4 tekstury stanu `RGBA32F` tworzone na każde wywołanie
  i zwalniane po `PIPE_STORE` (1 GB przy 4096²), deterministyczne, osad płynie rurami razem z wodą
  (zachowanie masy poza tym, co woda wynosi za krawędź), wymywanie nie schodzi poniżej najniższego sąsiada (bez dołów), a odkładanie i końcowy zrzut osadu
  nie podnoszą teksela ponad najwyższego sąsiada + wysokość kąta zsypu (bez linii kolców wzdłuż strużek); po iteracjach faza wysychania bez deszczu
  (`dryingEvaporation` w `GpuErosion.cpp` — szybsze wysychanie = więcej kolców). Nowa metoda = `erosion::Method` + shader +
  przypadki w `CheckErosion` (`GpuHeightCheck.cpp`). OpenGL tylko w wątku głównym, więc `GpuHeightGenerator` i `GpuErosion` działają w `Update()`.
- Odczyt z GPU (`ReadLayer`, `TextureClass::Read`) czeka na zakończenie pracy GPU; nie wołaj go co klatkę. Wyjątek: identyfikatory biomów po każdej ich generacji, dla nazwy biomu pod kamerą.
- `GpuHeightGenerator::BeginMeasure`/`EndMeasure` to `GL_TIME_ELAPSED`, więc nie mogą nachodzić na pomiary sceny; działają, bo `Update()` idzie przed `BeginScene`.
- Splajny: liniowe albo kubiczne wg `SplinePoints::cubic` (checkbox „Smooth (cubic)” w edytorze). Kubiczny = monotoniczny PCHIP (własna implementacja,
  tk::spline usunięty 2026-11-08): nie wychodzi poza wartości sąsiednich punktów, więc splajn z punktami w [0, 1] daje wynik w [0, 1]. GPU dostaje splajn jako tablicę 1024 próbek, a edytor rysuje
  krzywą tą samą funkcją (`SampleSpline`, `SplineSampling.*`). Edytor zmienia splajn w configu na żywo (bez kopii); końce zostają w x = -1 i 1, minimum 3 punkty.
  Domyślna metoda terenu to LAYERED (Linear nie używa splajnów).
- Zagnieżdżone splajny (metoda NESTED, od 2026-11-27): `TerrainConfig::nested` = drzewo (`NestedCurve` / `NestedPoint`: punkt = liczba albo krzywa poziom niżej)
  + własny poziom morza (`WaterHeight()` zwraca `nested.seaLevel`; `HasSea()` = LAYERED lub NESTED — tego używaj, gdy chodzi o „świat ma morze”, a `method == LAYERED`
  tylko dla pól LAYERED). Limity: 3–16 punktów na krzywą, ≤ 64 krzywe W, głębokość 3. GPU nie dostaje tablicy próbek: drzewo idzie spłaszczone (`nested::Flatten`)
  na koniec bufora `WorldInput` (`nestedCurves[81]`, `nestedKnots[81 * 16]` = `GpuWorldInput`), a `terrain.glsl` liczy je wprost (`nestedC/M/W`, tylko węzły potrzebne
  segmentowi). Reguła jest dwa razy: `nested::EvaluateAt` (`NestedSpline.cpp`) i `terrain.glsl` — zmiana w jednym wymaga zmiany w drugim, sprawdza `ptg_gpu_check`
  (sekcja `nested:`, ≤ 1e-5; chunki i jeden przebieg bit w bit). Puste drzewo = jeszcze nie zrobione: pierwsze przełączenie na NESTED (`SetTerrainMethod`), odczyt presetu
  z NESTED bez drzewa i `nested::RootFor` (generacja) biorą `FromLayered` (gęste splajny LAYERED: krzywe M przycinane do 64 / liczba punktów lądu C,
  żeby drzewo zmieściło się w buforze; `SetNestedCurves` i tak sprawdza `Problem` przed kopiowaniem). Preset: pole `terrain.nested` {seaLevel, root}, `Check` odrzuca drzewo z `Problem`.
  Przy NESTED zakładka splajnów pokazuje `NestedSplineEditor` (suwaki LAYERED są ukryte); mapa ciepła liczy CPU (96², ok. 0,3 ms), więc działa przy przeciąganiu.
- Uniformy terenu ustawia wyłącznie `TerrainView::Draw` — subsystemy nie dotykają shadera. Wysokość bierze się
  z warstwy podanej w `Draw` (`heightLayer`: TERRAIN = jednostka 0, OVERLAY = 1 dla podglądu szumu / erozji w Noise heightmap).
  TerrainGen zawsze pokazuje teren wynikowy; edytowany szum składowy widać tylko w `NoisePreview` w panelu, a zmiany jego parametrów od razu regenerują teren (i biomy, jeśli są włączone).
- Oświetlenie w world space: `FragPos = model * p`, normalna z gradientu `surfaceMap` (krok `worldUnitsPerTexel`)
  przez `normalMatrix`. Zmieniając skalę siatki, zmień `worldUnitsPerTexel`, nie shader. Światło to słońce (kierunek `light.direction`), więc nie zależy od położenia.
  Atmosfera (`Sky`): `Sky::Update` (co klatkę, przed rysowaniem, też w 2D) liczy w compute LUT widoku nieba (192×108 + wiersz kolorów światła: transmitancja do słońca
  = `sunlightTint`, oświetlenie całym niebem = `ambientTint`, unormowane do słońca na 45° stałą `AMBIENT_REFERENCE`) i trzyma go na jednostce 14 (`Sky::skyViewUnit`,
  `layout(binding = UNIT_SKY_VIEW)` w `sky.glsl`) — nie używaj jej do niczego innego. Każde narzędzie z własnym oknem rysujące oświetlone shadery musi mieć `Sky` i wołać `Update`
  (bez LUT światło jest czarne). LUT jest liniowy, `skyToDisplay` = 1 − exp(−L · `SKY_EXPOSURE`), bez gammy (reszta oświetlenia też jej nie ma). Noc: `NIGHT_SKY`, `NIGHT_AMBIENT`, gwiazdy.
  Księżyc: `FrameBlock::light.direction` = światło kierunkowe (`LightSource::GetLightDirection`: słońce, nocą księżyc), a niebo / mgła / ambient biorą
  słońce z `skySun.xyz` (w = światło księżyca). Oświetlone shadery wołają `directLightTint()` i `ambientLightTint()` (`common/light.glsl`), nie
  `sunlightTint(light.direction)` — LUT zna tylko słońce. `LightSource::GetDirection` = zawsze słońce (LUT nieba); cienie i impostory idą za światłem kierunkowym.
  Mgła (`applyFog` w `common/fog.glsl`, wszystkie shadery sceny): zamglenie o gęstości malejącej wykładniczo z wysokością (`FrameBlock::hazeDensity/hazeFalloff`, z „Haze visibility/height”,
  całka analityczna wzdłuż promienia) w kolor nieba przy horyzoncie (`fogColor`), potem zanikanie w niebo od „Fog start” do „Render distance”; w widoku 2D mgły i nieba nie ma.
  Kolory ambient i słońca z UI są w shaderze mnożone przez `ambientLightTint()` / `directLightTint()` (`light.glsl`, na bazie `ambientTint` / `sunlightTint` z `sky.glsl`).
  Chmury (`Clouds`, ustawienia w `LightSource`, sekcja „Clouds” w Sun & sky; w `FrameBlock` jako `cloudLayer` / `cloudWind`): warstwa między „Cloud base” a base + thickness (metry),
  gęstość = mapa pogody 512² (kafel 24 km, przesuwana wiatrem) × szum kształtu 128³ (Perlin-Worley) erodowany szumem detalu 32³ — wszystko w `cloud_noise_compute.shader`,
  liczone raz. Ray march (`cloud_compute.shader`) w połowie rozdzielczości viewportu, światło: krótki marsz ku słońcu + faza dwupłatowa + niebo; daleko zanikają w niebo.
  Pomijanie pustki: po `EMPTY_RUN` pustych krokach marsz sprawdza tylko gęstość bez detalu co `SKIP_STEPS` kroków (ta sama siatka próbek), przy trafieniu cofa się
  o skok i idzie znowu krok po kroku (chmura cieńsza niż 2 kroki między pustymi próbami może zniknąć).
  Wynik (rgb = światło, a = transmitancja): `RenderSky` przed niebem, które składa chmury na sobie — teren rysowany później je zasłania, co jest poprawne, dopóki kamera
  jest pod podstawą chmur (dlatego podstawa ≥ 400 m > najwyższy teren); kamera na wysokości chmur lub wyżej (`Clouds::AboveBase`) → `RenderSky` nie marszuje (wiąże tylko
  mapę pogody), a jedyny marsz to `DrawOver` po scenie (kopia głębi, promień kończy się na scenie, teksele nieba do końca warstwy, blend `GL_ONE, GL_SRC_ALPHA`) —
  wtedy SSR wody nie widzi chmur w kopii nieba. Mapa pogody stale na jednostce 13 (`Clouds::weatherUnit`, `layout(binding = UNIT_CLOUD_WEATHER)` w `clouds.glsl`): `sunShadow` = cień kaskad × `cloudShadow`
  (pokrycie tam, gdzie promień ku słońcu przecina środek warstwy), więc cienie chmur padają na wszystko; w 2D wyłączone. Woda odbija niebo z chmurami z kopii sceny,
  gdy kierunek odbicia jest na ekranie. Koszt ok. 1 ms (1080p, pokrycie 0,45). Benchmark ma linię „clouds GPU” (tylko `RenderSky`).
  Akumulacja czasowa („Temporal smoothing”): marsz pisze też odległość rozpraszania (R32F), `cloud_resolve_compute.shader` reprojektuje teksel macierzą
  poprzedniej klatki, przycina historię do min/max 3×3 marszu i miesza 10% nowej klatki; `Clouds::History` osobno dla nieba i `DrawOver`,
  ważna tylko po klatce `frameIndex − 1` tego samego marszu (przerwa, zmiana rozmiaru, wyłączenie = od nowa).
- Po wyłączeniu „Infinite generation” subsystem przesuwa mapę pod kamerę i woła `TerrainView::BringCameraToMap` (kamera przenoszona tylko, gdy nie jest nad mapą
  z offsetem), dlatego `Update` dostaje `Camera&`. Kod liczący pozycję w świecie z teksela mapy musi uwzględnić `TerrainView::GetWorldCenter` / `GetMapOffset`
  (biom pod kamerą, woda `DrawMap`, podpisy map w Noise heightmap, eksport: `worldOrigin` w manifeście, rośliny i rzeki względem teksela (0, 0) mapy).
- Chunki: tekstura ma margines 1 teksela (`textureSize = chunkSize + 3`, origin = `coord * chunkSize - 1`), a sąsiednie chunki dzielą teksele krawędzi.
  Brak szwów wymaga, żeby generacja była funkcją samej pozycji mapy: `float(texel) + origin` musi być dokładne (liczby całkowite), a nic nie może zależeć od
  rozmiaru tekstury — wyspa używa `islandSize`, nie `mapSize`. `ptg_gpu_check` (sekcja `chunk:`) porównuje chunk z fragmentem pełnej mapy bit w bit.
  Uniformy shadera terenu ustawia `TerrainView::SetFrameUniforms` dla obu (`TerrainView` i `ChunkWorld` używają tych samych plików shaderów).
- Kto pisze do warstwy wysokości, musi wziąć teksturę przez `LayerTexture` / `SetLayer` (one oznaczają `surfaceMap` jako nieaktualną). Zapis inną drogą zostawi
  starą normalną. `surfaceMap` nie zależy od `heightScale`: skala jest stosowana w `surface.glsl`.
- Tryb „2D map” nie ma osobnej gałęzi w shaderze — `TerrainView` podmienia `view`/`projection` na ortogonalną
  kamerę z góry (+X w prawo, −Z w górę) kadrującą `SetFlatViewBounds` (domyślnie cała mapa). Tryb podaje tylko obszar do pokazania; powiększenie i przesunięcie
  to `TerrainRenderSettings::flatZoom` (`cameramath::FlatZoom`, osobne w każdym trybie, zmieniane przez `EditorCamera`), które `TerrainView::FrameBlock` stosuje
  (`FitFlatFrame` → `Zoomed`) i w którym zapisuje obszar — obszar innego rozmiaru resetuje powiększenie (tolerancja na zaokrąglenia obszaru jadącego za kamerą),
  przesunięty je zostawia. Każdy użytkownik widoku 2D bierze macierze z `FrameBlock` (teren, chunki, woda, pędzle, podpisy, kropki roślin), więc idzie za powiększeniem.
  Mapa skończona: od 32 tekseli na krótszym boku do 1,25 obszaru, środek w obszarze; świat nieskończony (`fixedFrame`): tylko przybliżenie wewnątrz obszaru z „Render distance”.
- Shadery obsługują `#include "plik"` (ścieżka względna do pliku zawierającego, każdy plik raz na etap; wspólne
  w `res/shaders/common/`). F5 w oknie aplikacji przeładowuje wszystkie shadery — przy błędzie zostaje stary program,
  a błąd idzie do konsoli. Ścieżki includów są normalizowane (`lexically_normal`), więc ten sam plik przez `../common/x` i `x` wchodzi raz.
  Każdy plik dostaje numer (`#line N <numer>`), a błąd kompilacji wypisuje pod logiem tabelę numer → plik (NVIDIA: `0(12)` = plik 0, linia 12).
  `Shader` nie woła `glValidateProgram` (wynik zależy od stanu GL w chwili wywołania). Samplery i bloki mają `layout(binding = ...)` z `bindings.glsl`,
  więc kod C++ nie ustawia ich `SetUniform1i` (wyjątek: `heightMap` terenu, który zmienia jednostkę 0/1 wg warstwy). Nowa jednostka / blok = `GpuBindings.h` + `bindings.glsl`;
  jednostki 13–15 są wiązane raz na klatkę i nic innego ich nie używa, przebiegi niewykonywane razem dzielą 8–12. Tablice uniformów: `SetUniform4fvArray` (bez surowego `glGetUniformLocation`).
- MSVC/vcpkg nie znoszą ścieżek > 260 znaków — testowy clean build z eksportu repo rób w krótkiej ścieżce
  (np. `%TEMP%\ptg_cc`), nie w scratchpadzie.
- Pomiary GPU: `GL_TIME_ELAPSED` nie może się zagnieżdżać, więc scena i UI mają osobne, kolejne zapytania — nie otwieraj
  kolejnego w ich trakcie. Liczba trójkątów obejmuje też trójkąt nieba i podgląd erozji, i jest liczona przed przycinaniem.
- Biomy (Faza 3): tabela w `BiomeConfig::table` (w presetach), id biomu = indeks w tabeli. Każdy texel dostaje najbliższy biom w przestrzeni (C, M, W, T, H, E),
  odległość = długość wektora wyjścia poza zakresy; kolor miesza wszystkie biomy wagą `BlendWeight` (`blendWidth`), więc mapa id ma ostre granice, a kolory płynne.
  Reguły są dwa razy: `Biome.cpp` (testy) i `common/biomes.glsl` — zmiana w jednym wymaga zmiany w drugim. Tabela nie może być pusta (sprawdza `Check`).
  Parametrów biomu jest 6: pięć szumów i `ELEVATION` = wysokość względem lustra wody w [-1, 1] (`biome::Elevation`, ustawiana w `ApplyClimate`; 0 = lustro,
  -1 = dno na wysokości 0, 1 = wysokość 1). W shaderach pętla po szumach idzie do `NOISE_COUNT`, a `PARAMETER_COUNT` obejmuje elewację; nowy parametr
  = `biome::Parameter` + `parameterNames` + `biomeParameterNames` (`Preset.cpp`) + stałe w `biomes.glsl` + rozmiar `GpuBiomeEntry`. Brakujący zakres w presecie = [-1, 1].
  Domyślna tabela (18 biomów, `DefaultBiomes`) dzieli całą przestrzeń parametrów bez dziur i nakładania (testy „cover the whole parameter space” / „do not overlap”);
  woda, wybrzeże, pagórki i góry są wybierane elewacją, więc tabela nie zależy od splajnu C ani `seaLevel` (C nieużywane). Progi skalibrowane na domyślnym świecie
  (udziały w ROADMAP, sekcja „Nowa tabela biomów”) — po zmianie domyślnego terenu lub klimatu warto je zmierzyć ponownie.
  Modyfikatory terenu: sąsiednie biomy lądowe mają podobną amplitudę (0,85–1), bo różnica amplitud robi rampę na granicy biomów; charakter rzeźby daje szum szczegółu
  (nachylenie ~ `detailAmplitude * heightScale / (4 * detailSize)`). TerrainGen wyświetla wysokość 1 jako 1024 jednostki (`worldHeightScale`), pozostałe tryby 256.
  Przed wyborem biomu T i H zmienia klimat (`biome::ApplyClimate`: lapse rate i wilgotność przy brzegu, od wysokości nad `TerrainConfig::WaterHeight()`);
  shader biomów liczy wysokość sam (`common/terrain.glsl`), więc biomy zależą od całego `TerrainConfig` — `RequestTerrain` przy włączonych biomach przelicza też biomy.
  Modyfikatory terenu (`biome::TerrainModifier`, `ModifyHeight`): przy włączonych biomach i `modifyTerrain` teren zależy od `BiomeConfig` (`GenerateTerrain(..., &biomes)`),
  więc `RequestBiomes` przelicza też teren. Biomy wybiera wysokość przed modyfikatorami (bez pętli). Teren po modyfikatorach jest w [0, 1].
  Teren + biomy razem = `GpuHeightGenerator::GenerateWorld`: jeden przebieg `biome_compute.shader` (`writeHeight`) pisze wysokość, kolory, id i splat, szumy i odległości
  do biomów liczone raz (jedna pętla po biomach dla koloru, modyfikatorów i materiałów). Używają go chunki z biomami i mapa skończona, gdy trzeba obu.
  Ścieżka modyfikatorów w `height_compute.shader` (`modifyHeight`) zostaje jako wzorzec: `ptg_gpu_check` (sekcja `world:`) wymaga, żeby jeden przebieg był bit w bit
  równy dwóm osobnym — sumy w pętli `biome_compute.shader` muszą iść w tej samej kolejności co w `modifyHeight`.
- Teksturowanie (tryb TEXTURED): tekstury materiałów nie są w gicie — `python tools/fetch_textures.py` pobiera je do `res/textures/terrain/` (lista i id = kolejność
  w `res/textures/terrain_materials.json`). Limit 16 = `TerrainMaterials::maxMaterials` = `biome::maxMaterials` = `MAX_MATERIALS` w GLSL — zmiana wymaga wszystkich trzech.
  Brak tekstur nie jest błędem: warstwa tablicy dostaje `fallbackColor`. Biomy i presety zapisują id materiałów, nie nazwy, więc zmiana kolejności w JSON zmienia materiały biomów.
  Zestawy materiałów (`MaterialSets.*`, `ptg_config`, testy): domyślny = `terrain_materials.json` (+ opcjonalny `terrain_materials.user.json`) z mapami w `terrain/`,
  inne = `res/textures/sets/<id>/set.json` z folderami map w `sets/<id>/<asset>/` (poza gitem); każdy zestaw ma własną listę (≤ 16), `fallback` (nazwa, domyślnie
  „Grass”) i opcjonalne `resolution`. Mapy `albedo|height|normal|roughness|ao` w `.jpg`/`.jpeg`/`.png` (`MapFile`), każda przeskalowana do rozmiaru warstwy
  (`ResampleImage`: średnia obszaru przy zmniejszaniu, dwuliniowo z zawinięciem przy powiększaniu; rozmiar = `resolution` albo albedo pierwszego materiału).
  Numer materiału spoza listy aktywnego zestawu = `fallback` — przemapowany przy wysyłaniu tabeli biomów i dna rzek na GPU (`GpuHeightGenerator::SetMaterials`
  → `materialsets::Resolve`, ustawia `AppServices`), więc splat ma tylko numery aktywnej listy i jego odbiorcy (FS terenu, trawa, eksport) się nie zmieniają;
  `ptg_gpu_check` (`materials: past the set = fallback`). Przełączanie (combo „Texture set” w zakładce Materials, wybór w `settings/assets.json`):
  `TerrainMaterials::SwitchSet` czyta zestaw i dekoduje go w tle, `Update` (z `AppServices::Update`, co klatkę przed trybami) wgrywa nowe tablice i podbija
  `ListVersion` — tryby odświeżają wtedy nazwy materiałów i raz przeliczają biomy (TerrainGen `RequestBiomes`, Imported map `biomesStale`).
  Dodawanie z UI (`AssetImport.*` + `AssetImportPanel.*`): materiał = wybrane albedo, reszta map z tego samego folderu o tym samym rdzeniu nazwy (`MapsFor`:
  bez słów map, rozmiaru `2k` i formatu; mapa normalnych GL wygrywa z DX, sama DX = ostrzeżenie), kopie jako `albedo|normal|roughness|ao|height.<ext>`
  w `<folder zestawu>/<asset>/`, `fallbackColor` = `grassColor` = średni kolor albedo, `grass` = 0. Wpis trafia do `terrain_materials.user.json` (zestaw
  domyślny — plik z repo się nie zmienia; ta sama nazwa podmienia materiał bazowy) albo `sets/<id>/set.json`; limit 16 liczony z całej listy, potem
  `TerrainMaterials::ReloadSet`. Nowy zestaw z folderu: podfoldery (i sam folder) z albedo = wiersze, `WriteMaterialSet` (przy błędzie folder zestawu usunięty).
  Każdy biom ma do 4 warstw `biome::MaterialLayer`. Mapę udziałów materiałów (splat, RGBA8 × 4 warstwy) pisze `biome_compute.shader` razem z biomami; mieszanka i plamy to
  `biome::MixMaterials` (CPU, testy) = sumy w pętli `biome_compute.shader` + `finishMaterials` w `common/biomes.glsl` — jak reguły biomów, zmiana w obu. Bez biomów splat mapy nie ma (`useSplat = false`)
  i cały teren ma materiał wybrany w „Terrain materials”.
- Roślinność (Faza 4): modele glTF z Poly Haven nie są w gicie — `python tools/fetch_models.py` pobiera je do `res/vegetation/models/` (lista w `res/vegetation/vegetation_models.json`).
  `VegetationModels` wczytuje je w tle (wątki, bez GL) i instaluje w `Update` na wątku GL; LOD-y budowane przy pierwszym wczytaniu (`vegetation::BuildLods`) i trzymane
  w `res/vegetation/cache/` — zmiana algorytmu LOD-ów lub formatu wymaga podbicia `cacheVersion` w `VegetationMesh.cpp`, inaczej zostaną stare. Modele są w metrach
  (1 m = 4 jednostki świata), podstawa w początku układu; jeden plik = kilka wariantów. Jakość LOD-ów sprawdza `ptg_veg_tools --vegetation-preview [folder]` (PNG);
  oba narzędzia `ptg_veg_tools` biorą `--model-set <id>` / `--texture-set <id>` (nieznany zestaw = błąd, nie cichy domyślny).
  `LoadGltf` czyta plik do pamięci (`cgltf_parse`); scena wskazująca węzeł z rodzicem (Kenney / UniGLTF, niezgodne z glTF, cgltf: `invalid_gltf`)
  dostaje korzenie tych węzłów (`RepairSceneRoots`) i plik jest parsowany ponownie. Lekki zestaw (Kenney Nature Kit + tekstury 1K): instrukcja w ROADMAP.
  Zestawy modeli (`ModelSets.*`, `ptg_config`, testy): zestaw domyślny = `vegetation_models.json` (+ opcjonalny `vegetation_models.user.json` dopisywany do niego),
  inne = `res/vegetation/sets/<id>/set.json` z modelami w `sets/<id>/models/` (poza gitem); pole `scale` na model, `fallback` {rodzaj → nazwa} = model zastępczy.
  Wszystko wskazuje modele po nazwie (biomy, presety, palety `.ptgmap`, manifest), więc format plików się nie zmienia: nazwa, której aktywny zestaw nie ma, idzie
  do zastępcy swojego rodzaju (`ModelInfo::aliases` / `vegexport::Model::aliases`, rodzaj nazwy z wszystkich zestawów — `KnownKinds`; najpierw prawdziwe nazwy,
  potem aliasy). Przełączanie w locie (combo „Model set” w zakładce Vegetation, wybór w `settings/assets.json` = `modelsets::settingsFile`, czytany przy starcie
  w `AppServices`): `VegetationModels::SwitchSet` zwalnia modele i kolejkuje nowe (zadania wątków niosą kopie ścieżek, wyniki starej listy odrzucane), podbija
  `ListVersion` — `VegetationLayer::DropOldList` kasuje wtedy wszystkie instancje (zestaw „extra” pamięta wersję listy, z którą powstał), a tryby przesadzają rośliny
  i odświeżają nazwy w edytorach biomów. Cache i plik eksportu zestawu innego niż domyślny: `cache/<id>/<asset>.mesh`, `vegetation/<id>_<asset>.glb`.
  Dodawanie z UI (`AssetImport.*` + `AssetImportPanel.*`): `.glb` kopiowany sam, `.gltf` z buforami i obrazami z URI (dekodowane `%20`, podfoldery zachowane,
  `..` i ścieżki bezwzględne odrzucane; przy błędzie folder modelu usunięty) do `<folder zestawu>/models/<asset>/<asset>.<ext>`; wpis do
  `vegetation_models.user.json` (zestaw domyślny) albo `sets/<id>/set.json`, potem `VegetationModels::ReloadSet` + `SelectPreview`. Nowy zestaw z folderu:
  `.gltf`/`.glb` z folderu i podfolderów = wiersze (nazwa, rodzaj, skala), zastępca na rodzaj, `lodTriangles` jak w zestawie domyślnym (`WriteModelSet`).
  `vegetation::LoadOrBuild` = jedyna droga cache albo glTF → LOD-y (aplikacja i eksport). Obrazy osadzone w glTF/GLB (data URI, bufferView) są wypakowywane
  raz do `<folder modelu>/ptg_textures/`. `Material::baseColor` (`baseColorFactor`) mnoży albedo w shaderze (uniform `baseColor`); materiał bez tekstury = biel × kolor.
  Prymityw bez `TEXCOORD_0` dostaje UV cylindryczne (`CylinderUvs`; stałe UV = rama tangentów z pochodnych NaN = czarny). Wariant ma `sinkPerSlope`
  (największy promień dolnych 10% modelu, metry): `PlaceChunk` obniża instancję o to · skala · gradient, żeby podstawa nie wisiała nad zboczem — gradient w jednostkach
  `PlacementSettings::gradientUnitsPerMetre` (świat: 4, nachylenie z wysokości mapy w metrach: 1); `ModelInfo` / `vegexport::Model` niosą to z `SinksOf`.
  Rozmieszczenie (`VegetationPlacement.*`, CPU, testy): siatka komórek z jitterem na warstwę (drzewa/krzewy/skały), komórki w całości w jednym chunku, wszystko
  z hasha pozycji komórki → deterministyczne i bez szwów. Siatka jest w metrach (teksel TerrainGen = 1 m): `ChunkMaps::step` = metry na teksel map
  (1, 2^L dla grubszych chunków, piksel mapy rzeczywistej), `PlacementSettings::elevation*` / `river*` przeliczają wysokość dla elewacji roślin i pozycje
  oraz poziomy sieci rzek (domyślne = bez zmian). Testy „pinned output” trzymają wynik TerrainGen bit w bit — zmiana, która go zmienia, zmienia
  rośliny każdego świata. Co rośnie, mówią rośliny biomu (`biome::Plant` w `Biome::plants`, ≤ 16: model po nazwie, gęstość, skala,
  maks. nachylenie, zakres elewacji, klastrowanie), edytowane w edytorze biomów i zapisywane w presetach; warstwę (komórki 8 / 4 m) wyznacza `kind` modelu w JSON
  (`vegetation::LayerOfKind`). Domyślne rośliny: `biome::DefaultPlants(nazwa)`; biom z presetu bez pola `plants` dostaje je po nazwie. Zmiana roślin nie regeneruje
  terenu (edytor nie zgłasza jej jako zmiany biomów) — `VegetationLayer` porównuje rośliny sam i rozmieszcza chunki od nowa, rysując stare instancje do czasu podmiany.
  `VegetationLayer` (w `TerrainGenerationSys`) rozmieszcza na liściach quadtree w zasięgu (`ChunkWorld::GroundChunks`: nie nakładają się, teren rysowany
  z tych samych map): poziom 0 = wszystkie warstwy, grubsze (daleko) tylko drzewa (`PlacementSettings::layerMask`, `ChunkMaps::step`; ten sam hash komórki, więc
  te same drzewa co na drobnych chunkach). Mapy czyta wątek GL (≤ 4 chunki na klatkę), `PlaceChunk` idzie na wątku roboczym (`GenerationJob`, ≤ 8 naraz).
  Instancje chunka leżą na GPU na stałe (jeden bufor, `RangeAllocator`), posortowane po blokach 128 m w porządku Morton (`SortByBlock`), więc część grubszego
  chunka zastępuje nierozmieszczone drobniejsze (i odwrotnie). Co klatkę `cull_compute.shader` (3 przebiegi: klasyfikacja frustum/odległość/LOD z licznikami,
  sumy prefiksowe + komendy, rozrzut do grup) i `glMultiDrawElementsIndirect` per (model, materiał) / `glMultiDrawArraysIndirect` dla impostorów.
  Shader ma 7 bloków SSBO (GL 4.5 gwarantuje 8): liczniki i początki grup w jednym buforze, tabele modeli / wariantów (bity floatów) / grup komend w drugim
  (offsety jako uniformy `variantsAt`, `meshGroupsAt`, `impostorGroupsAt`), komendy siatek (5 uintów) i za nimi impostorów (4 uinty, od `impostorCommandsAt`) w trzecim —
  `DrawImpostorsIndirect` dostaje offset bajtowy części impostorów.
  Instancje idą do shaderów jako atrybuty z dzielnikiem (GL 4.5 nie ma `gl_BaseInstance`), wariant impostora w danych instancji. Statystyki wracają z GPU klatkę później.
  Bez biomów roślinności nie ma.
  Kolejność rysowania (`TerrainGenerationSys::Draw`): roślinność, trawa, teren — teren za drzewami odpada na teście głębi przed shaderem materiałów;
  chunki terenu rysowane od najbliższego (sort w `ChunkWorld::Plan`). W stałej kolejności patrzenie w stronę −X/−Z podwajało koszt trybu TEXTURED.
  Woda (`WaterSurface`, w `TerrainGenerationSys`, sekcja „Water” w Display): rysowana **na końcu**, quad na poziomie `TerrainConfig::WaterHeight() * heightScale`
  na każdym chunku gruntu (`Draw`) albo jeden na skończonej mapie (`DrawMap`, tekstura z `TerrainView::GetLayerTexture`), bez zapisu głębi, nieprzezroczysta.
  Chunk ma teksturę 1×1 `heightRange` (min, max wysokości, `height_range_compute.shader` po generacji); VS wody (`skipDry`) zwija quad chunka całego nad wodą
  do zera (min(min, max) · heightScale ≥ poziom, więc działa też przy ujemnym heightScale); `DrawMap` rysuje zawsze.
  SSR liczy na krok jeden rzut punktu i jeden odczyt głębi, a z głębi bierze tylko z widoku (wiersze z i w `inverseProjection`).
  Przed nią `CopyScene` kopiuje kolor i głębię viewportu (`glCopyTextureSubImage2D`, jednostki 9–10): dno = kopia przesunięta falami (refrakcja), osłabiana wodą
  wzdłuż promienia widzenia (grubość z kopii głębi); odbicie = SSR po kopii głębi dla **gładkiej** tafli (fale tylko przesuwają odczyt — promień na każdą falę
  migał między brzegiem a niebem), z grubością trafienia `SSR_THICKNESS`; poza ekranem, ku kamerze i bez trafienia niebo z `skyColor` + refleks słońca, Fresnel.
  Głębokość pionowa z mapy wysokości (kolor toni, piana). W 2D widziana z góry (`flatView`, kamera z `TerrainView::FrameBlock`), bez SSR, nigdy całkiem przezroczysta.
  Koszt ok. 0,5 ms (wybrzeże w kadrze, 1080p).
  Cienie słońca (`ShadowMap`, w `TerrainGenerationSys`, sekcja „Shadows” w Display): cascaded shadow maps, do 4 kaskad w tablicy głębokości (`GL_DEPTH_COMPONENT32F`,
  porównanie sprzętowe), zasięg „Shadow distance”. Kaskada = ortho ze słońca wokół sfery swojego wycinka frustum, środek przyciągany do tekseli (bez migotania),
  zakres głębokości wydłużony ku słońcu o najwyższy teren + `GL_DEPTH_CLAMP`; na czas przebiegu wyłączony `GL_SCISSOR_TEST` (prostokąt viewportu z `TerrainGenApp` zostawiał resztę mapy niewyczyszczoną = cień na pół ekranu). `ShadowMap::Render` idzie w `Draw` **przed** roślinnością: na kaskadę teren
  (`ChunkWorld::DrawShadow`: wszystkie liście quadtree w frustum słońca, nie tylko widoczne; teselacja 4× rzadsza; własny lekki program
  `Terrain_depthTes` + pusty `Terrain_depth_fragment` — sama pozycja z `heightMap`, bez `surfaceMap`/`biomeMap`; zmiana pozycji w `Terrain_evalTes` wymaga tej samej w `Terrain_depthTes`) i rośliny (`VegetationLayer::CullShadows` +
  `DrawShadow`: przycinanie per kaskada w te same bufory co kamera, krótsze LOD-y `shadowDetail`, krzewy i skały do `shadowSmallRange`; impostory obrócone do słońca).
  Ostatnia kaskada (≥ 2 kaskady, `farEveryOther`) rysowana co drugą klatkę: `Prepare` podstawia wtedy `drawnLast` (macierz z klatki rysującej, `farDepth` bieżący),
  `Render` ją pomija; nowy rysunek po zmianie światła > 0,25°, teksela kaskady (rozmiar wycinka: zasięg, podział, FOV, okno), liczby kaskad, rozdzielczości, `modelScale` / `heightScale`, nowej tekstury i klatce bez cieni.
  Koszt cieni roślin to głównie wypełnianie liści z testem alfa, nie trójkąty (impostory w dalszych kaskadach prawie nic nie dały).
  Dane kaskad idą przez `FrameBlock` (`shadowMatrices`, `shadowSplits`, `shadowTexels`, `shadowCascades` = 0 → brak cieni), a tekstura na jednostce 15
  (`FrameUniforms::shadowUnit`, `layout(binding = UNIT_SHADOW)` w `common/shadow.glsl`) — nie używaj jej do niczego innego. `TerrainView::FrameBlock` dokłada cienie z
  `TerrainRenderSettings::shadows` (subsystem ustawia wskaźnik co klatkę). Odbiorcy wołają `sunShadow(FragPos, normalna, pcf)` (offset po normalnej ~ teksel kaskady; na ostatnich `CASCADE_BLEND` = 10% głębokości kaskady cień miesza się z następną, bez skoku ostrości na granicy);
  przebieg głębokości = `FrameBlock::depthPass`: FS terenu wraca od razu, FS roślin robi tylko test alfa. Impostor bierze cień przesunięty ku słońcu o promień
  (płaski quad nie cieniuje sam siebie). Koszt w gęstym lesie ok. 3–5,5 ms (głównie rośliny; połowa to wypełnianie alfa-testowanych liści w 2048²).
  Trawa (`GrassLayer`, w `TerrainGenerationSys`): co klatkę `grass_compute.shader` przechodzi po tekselach wokół kamery na chunkach gruntu i dopisuje do bufora źdźbła,
  które tam rosną (udział trawy materiałów ze splat mapy: pola `grass` i `grassColor` w `terrain_materials.json`, mniej na klifach, rzadsze z odległością)
  i są w kadrze; jedno `glDrawArraysIndirect`, źdźbło budowane z `gl_VertexID`, wiatr w VS. Nic nie jest trzymane między klatkami ani czytane z GPU.
  Cień w trawie: FS terenu (tryby TEXTURED i BIOMES) przyciemnia grunt pod źdźbłami — pokrycie = udziały splat × `grass` materiału (`materialParams[m].z`,
  z przekazaniem wagi klifom jak w `texturedSurface`), wygaszane jak źdźbła (0,8–1 zasięgu), × `grassShade` (`GrassLayer::GroundShade`: pełne od 8 źdźbeł/m² i 0,3 m),
  światło kierunkowe mocniej przy niskim słońcu, ambient słabiej.
  Zasięg = `TerrainRenderSettings::grassRange` (ustawia subsystem po `GrassLayer::Draw` z `DrawnRange`, 0 = bez trawy: inne tryby, 2D, kopia po erozji).
  Shader źdźbła traci światło kierunkowe ku podstawie, tym bardziej, im niżej słońce. Narzędzie rysujące teren TEXTURED/BIOMES musi wołać `TerrainMaterials::Bind`
  (UBO materiałów, w aplikacji `TerrainGenApp`), inaczej `grass` = 0.
  Kamera, słońce i mgła idą do shaderów terenu, roślinności i trawy przez blok `FrameBlock` (`common/frame.glsl`, std140, binding 1) = `FrameUniforms::Block`
  (pole w pole); każdy renderer ma własny `FrameUniforms` i wgrywa blok przed rysowaniem (widok 2D, pieczenie impostorów i podgląd podmieniają kamerę).
  Impostory (tylko `kind` "tree"): przy instalacji `VegetationModels::BakeImpostors` renderuje LOD0 każdego wariantu z 8×8 kierunków półsfery (hemi-octahedral,
  `Impostor.h` = `common/impostor.glsl`, zmiana w obu; testy `ImpostorTests.cpp`) do tablicy tekstur 1024² (warstwa = wariant): albedo i normalna w przestrzeni modelu,
  tło przezroczyste, więc mipmapy są „premultiplied” (shader dzieli przez A). Rysowane jako czwarty poziom (`VegetationLayer::impostorLod`) od „Impostors from”,
  quad do kamery mieszający 4 najbliższe klatki (`impostor_vertex/fragment.shader`); checkbox „Impostors” = LOD2 zamiast nich. Atlas zapisuje też `ptg_veg_tools --vegetation-preview`.
  Pomiar: `ptg_veg_tools --vegetation-bench [gęstość] [wysokość oka m] [prefiks zrzutów, - = bez] [zasięg widoku m] [wysokość słońca °]` — las domyślnego świata, kamera w stronę największego lądu
  z roślinnością, ten sam układ mierzony z siatkami i z impostorami, czasy CPU też w czasie ładowania, zrzuty PNG.
  Narzędzia z własnym oknem (`ptg_gpu_check`, `ptg_veg_tools`) muszą same ustawić `glPatchParameteri(GL_PATCH_VERTICES, 4)` (w aplikacji robi to `TerrainGenApp`), inaczej teren to śmieci.
  Klify, height blending, triplanar, specular i anti-tiling są w FS (`Terrain_fragment.shader`, `common/materials.glsl`), parametry w UBO `TerrainMaterials::Block`,
  który musi odpowiadać `TerrainMaterialBlock` (std140) pole w pole. Odczyty materiałów w FS przez `textureGrad` (pochodne z `surfaceSampling`, liczone w jednolitym
  przepływie sterowania). W FS uniform izolinii nazywa się `step` i zasłania wbudowane `step()` — nie używaj go w tym shaderze.
  Jednostki tekstur terenu: 0–1 wysokość, 2 biomy, 3 `surfaceMap`, 4–5 materiały, 6 splat, 7 klasy pokrycia terenu (`usampler2D`, tryb LAND COVER) — pełna lista w `GpuBindings.h`.
  FS terenu czyta splat raz (`readSplat`, tylko warstwy do `materialCount`) dla materiałów i cienia trawy, kąt zbocza (`acos`) raz; klify przekazują wagę z udziałów
  splat (nie z kopii tablicy), 4 najmocniejsze materiały jednym przejściem z wstawianiem (remis = niższe id).
- Presety (`Preset.cpp`): nowe pole w `WorldConfig.h` trzeba dopisać do zapisu i odczytu oraz do `tests/PresetTests.cpp` (funkcje `Distinct*` / `CheckSame*`).
  Wersja 2 (2026-11-08, tabela biomów zamiast poziomów); wersja 1 nie jest już czytana (`minVersion`).
  Nowe wymaganie generacji wobec wartości configu = nowy warunek w `Check*`, bo plik można edytować ręcznie. Nie zmieniaj nazw pól
  ani enumów w JSON bez podbicia `currentVersion`. Pliki trafiają do `presets/` względem katalogu roboczego (poza gitem).
  Położenie mapy (`mapOffset`, od 2026-11-20) nie jest częścią configu: osobny parametr `ToJson/FromJson/Save/Load`, zapisywane przy checkboxie
  „Map position” (w świecie nieskończonym = `OffsetUnder(camera)`, bo tam trafi mapa po wyjściu z niego). Wczytanie presetu z położeniem / paczki
  (`grid.worldOrigin`) = `MoveMap` + `TerrainView::LookDownAtMap` (kamera wysoko nad środkiem, blisko pionu — „Follow camera” nie przesuwa mapy z powrotem).
  W TerrainGen `MoveMap` także w świecie nieskończonym (region rzek idzie za miejscem); w Noise heightmap tylko na mapie skończonej (chunki nie zależą od offsetu).
  Miejsca (`places/`, poza gitem) nie trzymają parametrów generacji.
- Eksport map: zakres wartości plików 16-bit jest stały (`heightmap::terrainRange`, `noiseRange`), nie min–max mapy. Zmiana zakresu generacji wymaga zmiany
  tych stałych, inaczej wartości zostaną przycięte. Eksport czyta mapę z tekstury w chwili zapisu, w wątku głównym.
  Paczka (`exports/<nazwa>/`): pliki `<nazwa>_height*.{png,r16,exr}` + `<nazwa>.json` (`exportpack::ToJson`). Metry: 1 teksel = `Pack::metresPerTexel` (mapy generowane 1 m, Imported map = piksel mapy, roślinność też: `vegexport::Input::metresPerTexel`),
  wysokość 1 = `heightScale / worldUnitsPerTexel` m z bieżącego „Height scale” (TerrainGen domyślnie 256 m). EXR trzyma metry, 16-bit — wartości z zakresu.
  Kolejne części eksportu (siatki, roślinność) dopisują swoje pliki do `Manifest::files`; zmiana nazw pól JSON = podbicie `manifestVersion`.
  Mapy materiałów i biomów (tylko TerrainGen z biomami): splat czytany z GPU (`TextureClass::Read` tablicy = warstwa po warstwie, materiał m = warstwa m/4,
  kanał m%4, jak `imageStore` w `biome_compute.shader`), `splatmap::Normalize` (największe reszty) daje sumę 255 na teksel, której oczekują Unity i Unreal.
  `_splat_N.png` = materiały 4N..4N+3 (id z `terrain_materials.json`), `_weight_ID_nazwa.png` tylko dla materiałów obecnych na mapie, `_biome_ids.png` = id
  z `BiomeConfig::table` (≤ 64, 8 bit), `_biome_colors.png` = warstwa BIOMES.
  Siatki (`meshexport::Write`, w tle przez `GenerationJob`; mapy i manifest w wątku głównym, manifest dopiero po siatkach — `ExportPanel::Update` co klatkę
  w `Update` subsystemu, bo zakładka Saving może być zamknięta): `_terrain_lod<n>.glb|obj`, kafle jako węzły `terrain_<x>_<z>_LOD<n>` (podział po środku
  trójkąta, po upraszczaniu — bez szczelin), LOD n+1 z LOD n (¼ trójkątów). `meshopt_simplify` odrzuca tylko obrót normalnej > 90°, więc na stromym zboczu
  robił fałdy (trójkąt odwrócony w rzucie z góry): upraszczana jest kopia ze ściśniętą wysokością (najbardziej strome nachylenie 0,25), przy fałdzie ponownie
  4× mocniej (`terrainmesh::Folds`; trójkąty pionowe są dozwolone). Błąd w JSON = `MaxHeightError` (maks. różnica pionowa względem pełnej siatki), nie metryka
  meshoptimizer (ta jest prostopadła do powierzchni, na stromiznach wielokrotnie mniejsza). Pomiar: test „Mesh export timing” (`--no-skip`).
  Woda `_water.*`: węzeł `sea` (quad na poziomie morza) i `rivers_lakes` (`hydrology::BuildWaterMesh` z `riverNetwork`, tylko REGION, przycięte do mapy).
  Tekstura terenu w glTF = `_biome_colors.png`, jeśli eksportowany (zewnętrzny plik obok).
  Roślinność (`vegexport::Write`, w tym samym zadaniu w tle co siatki; mapa pochodnych `TerrainView::ReadSurface` i id biomów czytane w wątku głównym):
  roślinność rośnie tylko w świecie nieskończonym, więc eksport sam woła `vegetation::PlaceChunk` na chunkach 128 tekseli skończonej mapy (margines
  1 teksela wycięty z pełnej mapy z przycięciem do krawędzi), z `mapOrigin = 0` i 1 jednostką na teksel — hash komórki zależy tylko od pozycji mapy,
  więc rośliny są te same co w aplikacji (test w `VegetationExportTests.cpp`). Zmiana ustawień rozmieszczenia w `VegetationLayer::World` /
  `PlacementSettings` wymaga tej samej zmiany w `vegexport::Input` budowanym w `TerrainGenerationSys::ImGuiSaving`. Modele: LOD-y z cache aplikacji
  (`vegetation::CacheKey` w `VegetationMesh`, wspólny z `VegetationModels`), węzły `<nazwa>_<wariant>_LOD<n>`; id wariantu w JSON = kolejność wariantów
  `LoadGltf`, więc liczba wariantów pliku musi zgadzać się z aplikacją (`Result::modelErrors`, jeśli nie).
  Dla silników (krok 5): „Engine import scripts” kopiuje `res/engine` do `engine/` paczki i zawsze dopisuje R16 mapy głównej (importery czytają tylko R16:
  Godot zamienia PNG 16-bit na 8 bitów); „Material textures” kopiuje tekstury materiałów z udziałem > 0 (`engineexport::CopyMaterialTextures`, ścieżki
  w `exportpack::Material`), `_vegetation.json` ma `lodRanges` z `VegetationLayer::LodRanges`. Osie importerów: Godot = osie paczki, Unity = (x, y, rozmiarZ − z),
  obrót π − yaw (glTFast odwraca X). Zmiana pól manifestu lub `_vegetation.json`, które czytają importery, wymaga zmiany `PtgPackImporter.cs`, `ptg_pack.gd` /
  `ptg_builder.gd` i ponownego `tools\check_godot_import.bat`.
- Import map: PNG/R16 nie przechowują zakresu wartości, więc wybiera go użytkownik (`valueRanges` w `MapFileBrowser.cpp`, albo „Custom (metres)”). `lodepng` nie zamienia koloru na szary
  ani niższej głębi na 16 bitów (błąd 56), dlatego PNG dekodujemy do RGBA o głębi pliku. Mapa żyje w `MapImportSys::map`, stąd pójdą przyszłe operacje na niej
  (Faza 6: jedna widoczna kopia robocza). Jednostki: mapa = metry / `metresPerUnit` (DEM i „Custom”: max(|min|, |max|, 1 m); zakres TerrainGen = 256, Noise = 64),
  więc tryby wyświetlania i culling (|h| ≤ 1,5) widzą ok. [-1, 1]; prawdziwe proporcje `trueHeightScale = metresPerUnit · worldUnitsPerTexel / piksel [m]`
  (piksel po zmniejszeniu), ustawiane po wczytaniu, „Vertical exaggeration” = `heightScale / trueHeightScale`. libtiff 4.7 nie zna znaczników GeoTIFF
  (33550, 33922, 34735) ani GDAL_NODATA (42113) — czytamy je jako pola anonimowe (licznik uint16 albo uint32, `GetArray`); testowy zapis rejestruje je
  `TIFFMergeFieldInfo`. Mapy w stopniach (GeoTIFF `GTModelTypeGeoKey` = 2, `.hgt`, `.asc` z małą komórką) bez reprojekcji: piksel w metrach przy szerokości środka.
  Projekt (B1, `MapProject.*`): plik trzyma metry, pamięć — jednostki; `metresPerUnit` liczone od nowa przy Open i przyjęciu mapy (max |h| kopii i oryginału, ≥ 1 m).
  Każda akcja, która zastępuje mapę (Open, Load, przyjęcie mapy, zamknięcie okna), idzie przez `MapImportSys::Request`: przy niezapisanych zmianach okno
  „Unsaved changes” (Save → akcja po udanym zapisie). Wyjątek: zmiana zakresu wartości przeładowuje ten sam plik bez pytania. Każda instalacja mapy podbija
  `mapVersion`; wynik wczytywania lub zapisu rozpoczęty przy starszej wersji jest odrzucany (zapis nie nadaje projektowi nazwy). `MapImportSys::Update` idzie
  co klatkę w każdym trybie (zapis przed zamknięciem z innego trybu), a `ImGuiModals` też. Mapa wysłana z TerrainGen/Noise = to, co eksport (`Pack`), w metrach.
  Edycja (B2, zakładka Edit, `MapImportEdit.cpp`): każda operacja = krok `mapedit::History` (mapy w metrach, stan sprzed operacji; krok morza bez mapy),
  `ApplyEdit` → `ShowMetres` (jednostki od nowa z max |h| kopii i oryginału, przewyższenie zachowane, `mapVersion++`); pierwsza zmiana mapy bez oryginału
  zapamiętuje go. Nowa mapa (`InstallMap`) czyści historię; `ShowUnits` jej nie rusza. Wygładzanie i skala w tle (`editJob`), erozja w `Update` (GL):
  jednostki erozji = metry / (piksel · 256), więc parametry TerrainGen (`DefaultWorldErosion`) działają tak samo na każdej mapie; krople odrzucają mapę
  z |h| > 127 jednostek (bufor stałoprzecinkowy). Rzeki: `OnMapChanged` ustawia flagę, `UpdateRivers` liczy `hydrology::ComputeOnMap` w tle (wysokości
  metry / 256, długości w pikselach, próbka = całe komórki), wynik starszej `mapVersion` odrzucany; woda przez `WaterSurface::DrawMap` (poziomy siatki
  przeliczane na jednostki mapy w `UploadRiverWater`), bez żłobienia koryt. Historia nie trafia do pliku, ustawienia rzek tak.
  Pędzle (C, sekcja „Sculpt” zakładki Edit, `MapBrushController.*`): wzory pędzli są dwa razy — `sculpt::Apply` (`Sculpt.cpp`, testy) i `sculpt_compute.shader`
  (`GpuSculpt`, kwadrat `sculpt::Area` wokół pędzla, czyta kopię kwadratu poszerzoną o zasięg SMOOTH) — zmiana w jednym wymaga zmiany w drugim, sprawdza
  `ptg_gpu_check` (sekcja `sculpt:`, ≤ 1e-5). Punkt pod kursorem: `PickUnderCursor` po `view.Draw` zleca odczyt 1 piksela głębi (`AsyncRead`, bez czekania na GPU) i odwraca macierze
  `TerrainView::FrameBlock` (te same w 3D i 2D), `sculpt::PickTexel` zakłada mapę bez offsetu. Wejście myszy (przycisk, Shift + kółko) zapamiętuje
  `SculptInputImGui` w ramce ImGui (`io.MouseWheel` znika w `EndFrame`), `UpdateSculpt` (w `Update`, następna klatka) prowadzi pociągnięcie: w trakcie mapa
  żyje tylko na GPU (`view.LayerTexture`) w niezmienionych jednostkach (kolory, „Height scale” i izolinie stoją), przycięta do `Stroke::limit`: 1,5, a dla
  podnieś/obniż/szum `sculpt::StrokeLimit` = miejsce na 30 s malowania nad najwyższym punktem (płaska mapa ma jednostkę 1 m); tę samą granicę dostaje culling
  patchy w TCS (`TerrainRenderSettings::heightBound`, ustawiane w `MapImportSys::Draw`), `map` na CPU = stan sprzed pociągnięcia (FLATTEN bierze z niej cel),
  `Busy()` obejmuje pociągnięcie; puszczenie przycisku (też utrata fokusu, wyjście z trybu, M) = `ReadLayer` → `ApplyEdit` jednym krokiem historii.
  Działanie na klatkę × `deltaTime` (≤ 0,1 s). Klatka malowania liczy `surfaceMap` tylko w kwadracie dabu poszerzonym o 2 (`LayerTextureRegion` → `GpuSurfacePass::RunRegion`).
  Teksel pod kursorem pochodzi z odczytu sprzed 1–2 klatek (z macierzami, viewportem i rozmiarem mapy z chwili zlecenia; inny viewport / rozmiar,
  odczyt starszy niż 3 klatki albo nowa mapa = odrzucony).
  Biomy (D1, zakładka Biomes, `MapBiomesPipeline.*`): tabela, klimat, szumy T/H i materiały jak w TerrainGen (`mapbiomes::Settings::config`), ale C i M
  z mapy: C = podpisana odległość od brzegu (transformata odległości, ląd > morze) / `coastMetres` w [-1, 1] (bez morza 1), M = 2 · (max − min
  w promieniu `reliefRadiusMetres`) / `reliefMetres` − 1, W = 0; T i H = szumy w `climateOrigin + teksel · piksel` (metry), plamy materiałów w tekselach
  (`patchOrigin` = origin / piksel + teksel — na DEM 30 m plamy w metrach byłyby mniejsze od piksela). Klimat i elewacja biomów widzą
  wysokość h' = (metry − `baseMetres`) / `heightUnitMetres`, a płaskie morze mapy rzeczywistej (≤ 1 m pod poziomem) h' = `WaterHeight` · (1 − |C|), żeby
  biomy wody głębiały od brzegu. C/M liczy CPU w tle (`climateJob`, half2 → `GL_RG16F`) po każdej zmianie mapy/morza/ustawień klimatu (`climateStale`,
  ustawiane też w `OnMapChanged`; „Height of terrain 1” i „Height 0 at” tylko przebieg GPU), przebieg GPU (`GenerateMapBiomes` → warstwa BIOMES, id `GL_R32I`, splat) po zmianie tabeli/szumów/materiałów
  (`biomesStale`); w trakcie pociągnięcia pędzla nic się nie przelicza. Wzory są dwa razy: `MapBiomes.cpp` (+ `Biome.cpp`) i `map_biome_compute.shader`
  (+ `common/biomes.glsl`) — sprawdza `ptg_gpu_check` (sekcja `mapbiomes:`). Modyfikatorów terenu i rzek w biomach mapy nie ma. Id czytane z GPU dopiero
  przy eksporcie (eksport map biomów zablokowany, gdy coś jest nieaktualne). Mapa wysłana z TerrainGen: `mapbiomes::FromGeneration` (tabela presetu,
  `heightUnitMetres` = metry na jednostkę, origin = `worldOrigin`), więc biomy wychodzą podobne do TerrainGen (C/M z mapy, nie z szumów).
  Pędzel biomów (D2, sekcja „Paint” zakładki Biomes, `MapBiomesPipeline.*`; wyklucza się ze Sculpt, to samo wejście myszy co pędzle terenu):
  `biomePaint` (`biomepaint::Layer`) = paleta nazw biomów (≤ 255, slot 0 = nic) + na teksel slot i siła 0–255; 0×0 do pierwszego pociągnięcia,
  potem rozmiar mapy, `paintTexture` (`GL_RG8UI`) istnieje dokładnie wtedy. Shader miesza wg siły s: kolor automatu → biomu, materiały = znormalizowana
  mieszanka automatu i znormalizowane warstwy biomu (przed plamami), id = biom od s ≥ 128/255; slot o nazwie spoza tabeli (`SlotBiomes` = -1) = automat,
  więc zmiana kolejności tabeli nie psuje malowania. Reguły dwa razy: `BiomePaint.cpp` (`Apply`, `PaintedMaterials`) i `map_biome_compute.shader`
  (`paintMaterials`) — sprawdza `ptg_gpu_check` (`mapbiomes: paint…`, `region equals the whole map`). Dab: zmiana na CPU → `UploadRegion` prostokąta →
  `RunBiomePass(prostokąt)` (`MapBiomeInput::region`; świeży cel BIOMES/splat/id = cała mapa). Pociągnięcie = krok historii z warstwą sprzed niego
  (`mapedit::Step::paint`, Cofnij takiego kroku nie liczy klimatu ani jednostek), „Clear painting” też. Nowa mapa czyści warstwę, edycja terenu ją zostawia,
  reload tego samego pliku zostawia przy tym samym rozmiarze; projekt v4 trzyma ją, gdy coś jest pomalowane.
  Pokrycie terenu (D3, sekcja „Land cover” zakładki Biomes): źródło `mapbiomes::Source::LAND_COVER` = klasy z plików (`landCoverFiles`, w projekcie też
  `landCoverFilesRelative` względem folderu projektu) ograniczają biomy: klasa ma listę nazw biomów → maska 64 bitów (`ClassMasks`, 0 = wszystkie),
  klimat wybiera najbliższy biom z dozwolonych, a kolor i materiały mieszają tylko dozwolone (`biome::Nearest/MixColor/MixMaterials` z maską =
  `effectiveMask`/`nearestAllowed` w `map_biome_compute.shader`, obraz klas binding 6, SSBO masek binding 2; malowanie idzie po nich). Mapa klas
  (`landcover::Compute`) liczona w tle (`landCoverJob`) po nowej mapie (`landCoverMapId`), zmianie plików lub georeferencji (`landCoverFilesVersion`),
  nie po edycji terenu; wynik → `classTexture` (`GL_R8UI`, filtrowanie NEAREST — tekstura całkowita z LINEAR jest niekompletna). Georeferencja mapy
  (`MapImportSys::georeference`, `geo::GeoReference`, z pliku mapy albo „Take georeference from file…”) w systemie spoza `geo::Supported` = rozciągnięcie
  pierwszego pliku. Nowa mapa z pliku zachowuje źródło, pliki i klasy. Tryb LAND COVER rysuje kolory klas (`TerrainView::SetLandCover`).
  Rośliny z pędzla (zakładka „Vegetation”): `PlacedPlants.*` (rdzeń, testy) — warstwa = paleta nazw modeli + rośliny w metrach od środka teksela
  (0, 0); `Scatter` (Count 1 = pod kursorem, więcej = próby w kole z odstępem), `Erase`, `ToPlaced` (wysokość z mapy przy wgraniu, nieznane / poza
  mapą pomijane, ale zostają w warstwie), `Pack/Unpack`. Osobny `placedLayer` (zestaw „extra”), w `mapedit::Step::plants`, w projekcie i w eksporcie
  (`vegexport::Input::extra`, poza limitem); przesadzanie roślin automatycznych ich nie rusza. Reload tego samego pliku (zakres wartości) je zostawia.
  Widok 2D roślin nie rysuje: rośliny z pędzla jako kropki (`ProjectPlacedDots` po `Draw`, rysowane w `SculptInputImGui`, ≤ 50 tys.).
  Rośliny automatyczne (D4, sekcja „Automatic plants” zakładki „Vegetation”, `MapVegetationController.*`): prawdziwa skala piksela — `vegexport::PlaceMapLimited` (chunki
  `vegexport::ChunkMetres(piksel)` ≈ 128 pikseli, wielokrotność 8 m; pozycje względem teksela (0, 0) przez `PlacementSettings::gridOrigin`, więc
  floaty trzymają centymetry daleko od początku świata, a komórki i hashe zostają na siatce; nachylenie z wysokości mapy, bez `surfaceMap`; wiersze na wątkach) na kopii mapy i id biomów odczytanych z GPU, w tle (`plantJob`),
  wynik sortowany w zadaniu (`vegetation::SortIntoSquares`, `SetExtraInstances` tylko sprawdza kolejność),
  limit `vegexport::maxMapInstances` (2 mln: najpierw drzewa, drzew więcej → brak, razem więcej → same drzewa, przerwanie po progu), piksel < 1 cm = bez roślin
  (`vegexport::minPlantPixelMetres`). `PlantsChanged()`
  po każdym udanym `RunBiomePass`, nowej / usuniętej sieci rzek, zmianie roślin tabeli lub gotowych modeli, Density, „Plants”, nowej mapie (czyści od razu);
  start dopiero bez pociągnięcia i bez nieaktualnego klimatu / biomów / pokrycia / rzek i z id biomów tej samej `mapVersion`, wynik starszej
  `plantVersion` odrzucany, a każda zmiana przerywa trwające sadzenie (`vegexport::Input::cancel`); sieć rzek dzielona bez kopii (`shared_ptr`). `PlantInput()` (ekran
  i eksport, te same rośliny): elewacja jak w biomach mapy (`elevationScale/Offset` z „Height of terrain 1” / „Height 0 at”, woda `mapbiomes::WaterHeight`),
  bez morza nic nie jest wodą, komórki od `round(climateOrigin)` (mapa z TerrainGen = te same drzewa), rzeki przez `river*`. Rysuje własny
  `VegetationLayer` (tylko zestaw „extra”, `SetUnitsPerMetre(4 / piksel)` w `ShowUnits` — LOD i zasięgi w metrach) po `PickUnderCursor`, więc pędzel
  i orbita czytają głębię terenu. Cieni i trawy nie ma (wymagają `ChunkWorld`).
- Kamera edytora (`EditorCamera`, wszystkie tryby, bez M): prawy przycisk = rozglądanie (z WASD lot), Alt + lewy = orbita, środkowy = przesuwanie,
  kółko = przód/tył (Shift + kółko nigdy — zostaje dla promienia pędzla). Na mapie 2D (`Update`/`ImGuiWheel` dostają `FlatZoom*`): kółko = przybliżenie wokół kursora,
  środkowy lub prawy = przeciąganie mapy, F / „Fit 2D map” w Display = cała mapa. Punkt obrotu i odległość przesuwania: `AfterDraw` czyta głębię pod kursorem po `Draw`
  (macierze `camera.GetViewProjection()`), bez trafienia punkt przed kamerą. Matematyka w `CameraMath.*` (`ptg_core`, testy). Lewy przycisk bez Alt należy do pędzli.
- Rzeki (tylko TerrainGen, zakładka „Rivers”, `WorldConfig::rivers`, domyślnie `NONE`): `carveRivers` (`common/rivers.glsl`) to ostatni krok wysokości w obu ścieżkach
  (`height_compute` i `biome_compute` z `writeHeight`), po modyfikatorach; biomy wybiera wysokość sprzed rzek. Generacja dostaje `const RiverInput*` (config + `RiverMap`);
  `SampleTerrain` zawsze bez rzek (z niej liczy się sieć — inaczej sprzężenie). Każdy dispatch ustawia `riverMethod` (program pamięta uniformy).
  REGION: `TerrainGenerationSys::UpdateRivers` próbkuje teren (`StartSampleTerrain` + `AsyncRead`, odbiór w następnych klatkach; prośba o nową sieć w tym czasie odrzuca odczyt) i liczy `hydrology::Compute` w tle (`GenerationJob`), po przyjściu sieci ustawia
  `pending.terrain` bezpośrednio — nie `RequestTerrain`, które oznacza sieć jako nieaktualną (pętla). `RequestTerrain` i `RequestBiomes` (z modyfikatorami) unieważniają sieć.
  Region leży wokół środka mapy częściowej; w świecie nieskończonym (checkbox „Follow camera”, `riversFollowCamera`) przeskakuje za kamerą na stałej siatce
  (krok ¼ regionu w całych komórkach, `hydrology::PlaceRegion` / `LeftRegion`): `UpdateRivers(camera)` ustawia wtedy `riversStale` bezpośrednio (teren się nie
  zmienił), środek i krok ostatniej sieci = `riverRegion` (krok zapamiętany z siecią, więc przeciąganie „Region size” nie przesuwa regionu przed puszczeniem),
  bez śledzenia region w świecie nieskończonym zostaje w miejscu (edycja liczy sieć tam), pozycja mapy pod kamerą = `MapPositionUnder`.
  Koryto w teksturze to wektor do najbliższego punktu biegu (dokładny przy próbkowaniu dwuliniowym) plus odległość skalarna, bo wektor między dwiema rzekami
  maleje do 0 — shader bierze `max(|wektor|, odległość − komórka)`; ten sam odczyt na CPU = `hydrology::WaterLevelAt` (roślinność nie stoi w wodzie rzek i jezior). NOISE: tablica permutacji 6 (`WorldInput` ma 7 tablic),
  nie żłobi dna morza (wygaszanie na głębokości koryta pod lustrem). `channelAt` raz na teksel, potem `carveRivers` / `riverHumidity` (wilgotność dla biomów, dodawana po `applyClimate`
  w obu ścieżkach — zmienia biomy, więc i modyfikatory; dlatego test „rzeki tylko obniżają” idzie z wilgotnością 0) / `riverBedShare` (materiał dna w splat, po `finishMaterials`).
  `GenerateBiomes` też dostaje `RiverInput` (wilgotność, dno), żeby zgadzał się z `GenerateWorld`. Woda rzek i jezior (REGION): `hydrology::BuildWaterMesh` (w zadaniu w tle) → siatka
  w `RiverMap`, rysowana przez `WaterSurface` po morzu tą samą kopią sceny (`water_mesh_vertex.shader` + wspólny FS, `meshWater`: głębokość z kopii głębi, fale niesione przepływem);
  brzeg przycina test głębi z terenem, na skończonej mapie `clipRect`. Poziom wody zostaje tylko w jeziorach i korytach (dno wyżłobione); suche narożniki
  i brzegi rzek schodzą pod grunt próbki (`Network::ground`), inaczej tafla wisiała nad niższym terenem (odpływ jeziora, zbocze obok rzeki). Wodospady i kaskady: wierzchołek ma `slope` (nachylenie tafli rzeki) i `foam` (najbardziej stromy spadek w górę biegu, zanik `foamLength` = 12 tekseli w dół, liczony w `Compute` po kolejności spływu), oba w wysokości na teksel; VS przelicza je na nachylenie rysowane (`heightScale / texelSize`, Imported map skaluje je jak `level`), FS: stroma woda (0,3–0,7) = biały smugowany strumień, poniżej kotłująca się piana. Jeziora mniejsze od `minLakeArea` (grupa 4-spójnych komórek) są lądem — testy na małych mapach
  z jeziorem ustawiają `minLakeArea = 0`. Nowy parametr rzek = `RiverConfig` + presety
  (`RiversToJson`/`ReadRivers`/`CheckRivers`) + `PresetTests` + UI; zmiana shadera → `ptg_gpu_check` (sekcja `rivers:`).
- **Generacja jest tylko w GLSL** (`ComputeShaders/`, `common/noise.glsl`, `common/simplex.glsl`, `common/surface.glsl`). Nowe pole configu szumu trzeba
  dopisać do `NoiseParams` (`noise_params.glsl`), `GpuNoiseParams`/`SetNoise` (`GpuHeightGenerator.cpp`), presetów i UI, a potem uruchomić `ptg_gpu_check`.
- LOD chunków: poziom L bierze co 2^L-tą próbkę (`MapArea::step`, potęga dwójki, więc próbki poziomów się pokrywają). Siatka chunka jest jedna, skalowana w XZ uniformem
  `meshScale` (VS), a skirty (wierzchołki z `aPos.y = -1`) TES opuszcza o `skirtDepth`; `SetFrameUniforms` ustawia oba na neutralne (1 i 0) dla `TerrainView`.
  Culling (chunki na CPU w `ChunkWorld`, patche w TCS) zakłada |wysokość| ≤ 1,5 (`heightBound` w `ChunkWorld.cpp` = uniform `heightBound` w TCS z
  `TerrainRenderSettings::heightBound`, domyślnie 1,5); mapa o większych wartościach wymaga zmiany obu, inaczej teren przy krawędzi ekranu zniknie. Nie skaluj `model` niejednorodnie — `normalMatrix` i mapa pochodnych (liczona z krokiem `worldUnitsPerTexel · 2^L`) zakładają jednostki świata. Stara roślinność — w historii (`fb8b840`), opis w ROADMAP, Faza 4.

## Kierunek rozwoju (skrót z ROADMAP)

Cel: edycja parametrów w czasie rzeczywistym + maksymalna wydajność + biomy, roślinność, woda, eksport do silników i edycja rzeczywistych map DEM.
Fazy 0–6 zostały zrealizowane (szczegółowa historia i punkty kontrolne w `docs/ROADMAP.md`), a dalsze prace koncentrują się na bezpieczeństwie, wydajności GPU/CPU, zgodności z OpenGL 4.5 oraz utrzymywalności architektury.
