# Gasbyn OBS TopBar 1.4.4

Vlastní plugin pro **OBS Studio 33.0.3 (Windows x64)**. Přidává kompaktní ovládání do stejného horního řádku, ve kterém jsou nativní menu OBS:

`File | Edit | View | Docks | Profile | Scene Collection | Tools | Help | Virtual Cam | Stream | 00:00:00 | Record | 00:00:00 | DROP: 0 (0.0%) | CPU | 60 / 60 FPS`

Nejde o další dock. Plugin vloží kompaktní Qt widget přímo do pravého horního rohu OBS `QMenuBar` přes `setCornerWidget(..., Qt::TopRightCorner)`. Šířka jednotlivých prvků se automaticky řídí jejich obsahem; layout používá rozestupy 6 px a proporčně zvětšené vnitřní odsazení.

## Funkce

- **Stream** – tlačítko start/stop umístěné na místě původního LIVE indikátoru; v aktivním stavu je modré a zobrazuje `■ LIVE`.
- **Record** – tlačítko start/stop umístěné na místě původního REC indikátoru; v aktivním stavu je červené a zobrazuje `■ REC`.
- **Virtual Cam** – tlačítko zapnutí/vypnutí s fialovým aktivním stavem.
- **Vlastní ikony** – sada originálních SVG ikon pro stream, nahrávání, pauzu, pokračování a virtuální kameru.
- **Úzká okna OBS** – lišta zjišťuje skutečné volné místo vedle menu. Při nedostatku prostoru postupně skryje kameru a sekundární statistiky, zkrátí časovače a přejde na kompaktní ikony; FPS zůstává poslední a nepřetéká mimo pravý okraj.
- **Pořadí prvků** – `Virtual Cam | Stream + čas | Record + čas | Dropped Frames (počet a %) | CPU | FPS`; každý prvek má šířku podle svého textu a mezery jsou zmenšené na minimum.
- **Dropped Frames** – samostatný údaj `DROP: 0 (0.0%)`, který zobrazuje počet vynechaných snímků a jejich procento z celkového počtu snímků streamu; mimo stream ukazuje `DROP: --`.
- **Časovače** – pevná šířka; mimo aktivitu ukazují `00:00:00`, při streamu/nahrávání počítají čas.
- **FPS** – zobrazuje celá čísla (např. `45 / 60 FPS`) bez desetinných míst.
- **Výkon** – status se aktualizuje jednou za sekundu; CPU používá OBS OS sampler a dropped frames čte přímo ze stream outputu. Zaokrouhlení FPS mění jen zobrazení; nízkou režii zajišťuje hlavně jedn sekundový interval aktualizace.
- Původní OBS **Controls** dock se při načtení pluginu skryje a při odpojení pluginu se obnoví jeho předchozí viditelnost.

Replay a Studio Mode ovládání byla z horní lišty odstraněna. Původní spodní OBS status bar zůstává zachovaný.

## Kompatibilita

- Windows 10/11 x64
- OBS Studio 33.0.3
- Qt 6 / OBS Frontend API

Verze **1.4.4** zmenšuje okraje a rozestupy mezi prvky; šířku řídí obsah jednotlivých ovládacích skupin. Rozložení zůstává stabilní při změně stavu i hodnot: Pause slot, tlačítka a stavová pole mají pevné šířky, dlouhé časy a statistiky se zkrátí v poli a celou hodnotu ukáže tooltip. Změna velikosti menu okamžitě přepočítá kompaktní rozložení.

## Stažení a instalace

Po úspěšném GitHub Actions buildu otevři [Releases](https://github.com/Gasbyn/OBS-TopBar-Plugin/releases) a stáhni:

- `Gasbyn-OBS-TopBar-Setup-1.4.4.exe` – doporučený instalátor.
- `Gasbyn-OBS-TopBar-1.4.4-windows-x64.zip` – ruční plugin balíček.

Instalace:

1. Úplně zavři OBS Studio.
2. Spusť `Gasbyn-OBS-TopBar-Setup-1.4.4.exe` (vyžaduje oprávnění správce).
3. Nech výchozí instalační cestu, pokud nepoužíváš portable OBS.
4. Spusť OBS Studio 33.0.3.
5. Ověř v OBS logu zprávu `[Gasbyn OBS TopBar] Top menu controls created`.

Původní Controls panel můžeš znovu zobrazit z menu Docks, pokud chceš používat obě rozhraní současně.


## OBS 33+ plugin folder structure

For installed Windows OBS 33+, the plugin uses the non-legacy layout:

```text
C:\\ProgramData\\obs-studio\\plugins\\gasbyn-obs-topbar\\
  gasbyn-obs-topbar.dll
  data\\
    locale\\
      en-US.ini
```

The installer upgrades the previous Gasbyn OBS TopBar layout and removes its old `bin\\64bit` subfolder. Close OBS before updating.

## GitHub Actions a Release

Workflow je v `.github/workflows/build-windows.yml`:

- automaticky se spouští při každém pushi do `main`;
- lze jej spustit ručně v záložce **Actions → Build Windows Installer → Run workflow**;
- sestaví plugin pro Windows x64 na GitHub-hosted runneru;
- vytvoří instalátor přes Inno Setup a samostatný ZIP pluginu;
- po úspěšném buildu publikuje GitHub Release `v1.4.4`.

Pro sestavení workflow stáhne CMake helpery z oficiálního OBS Plugin Template na připnutém commitu. Verze OBS a závislostí jsou uvedeny v `buildspec.json`.

## Vývoj a sestavení lokálně

Vyžaduje CMake 3.28+, Visual Studio 2022 C++ workload a prostředí/SDK odpovídající OBS 33.0.3.

Workflow na GitHubu automaticky připravuje build helpery; při lokálním sestavení je nejprve zkopíruj z připnutého OBS Plugin Template commitu:

```powershell
git clone --filter=blob:none https://github.com/obsproject/obs-plugintemplate.git .obs-plugintemplate
git -C .obs-plugintemplate checkout 3e7d7ac3b5342cd7d9b88890b9c70b472d1520fc
Copy-Item .obs-plugintemplate\cmake .\cmake -Recurse -Force

cmake --preset windows-x64
cmake --build --preset windows-x64 --config RelWithDebInfo
```

## Bezpečnost a odinstalace

- Plugin nepřepisuje soubory OBS.
- Před instalací si udělej zálohu OBS profilu a Scene Collections.
- Pokud OBS po instalaci nenaběhne, zavři OBS a odstraň pouze složku `gasbyn-obs-topbar` z adresáře OBS pluginů.
- Odinstalace: **Windows Nastavení → Aplikace → Nainstalované aplikace → Gasbyn OBS TopBar → Odinstalovat**.

## License

GPL-2.0. Viz `LICENSE` a `NOTICE.md`.
