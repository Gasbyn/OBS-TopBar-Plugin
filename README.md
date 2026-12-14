# Gasbyn OBS TopBar 1.2.4

Vlastní plugin pro **OBS Studio 33.0.3 (Windows x64)**. Přidává kompaktní ovládání do stejného horního řádku, ve kterém jsou nativní menu OBS:

`File | Edit | View | Docks | Profile | Scene Collection | Tools | Help | Stream | LIVE timer | FPS / dropped frames | Record | REC timer | Virtual Cam`

Nejde o další dock. Plugin vloží Qt widget přímo do OBS `QMenuBar`, za vestavěné položky menu.

## Funkce

- **Stream** – start/stop streamu. Neaktivní tlačítko je tmavé, při živém vysílání se změní na modré **Stop Stream**.
- **Record** – start/stop nahrávání. Při nahrávání se tlačítko změní na červené **Stop Recording**.
- **Virtual Cam** – zapnutí/vypnutí virtuální kamery; aktivní stav je fialový.
- **LIVE timer** – skrytý, dokud neběží stream; potom zobrazuje čas ve formátu `00:00:00`.
- **Stream stats** – při streamování zobrazuje aktuální/cílové FPS a počet dropped frames i jejich procento.
- **REC timer** – skrytý, dokud neběží nahrávání; potom zobrazuje čas ve formátu `00:00:00`.
- Tlačítka mají vlastní hover/pressed stavy a zaoblený vzhled.
- Původní OBS **Controls** dock se při načtení pluginu skryje a při odpojení pluginu se obnoví jeho předchozí viditelnost.

Replay a Studio Mode ovládání byla z horní lišty odstraněna. Původní spodní OBS status bar zůstává zachovaný.

Ovládací prvky využívají celou šířku samostatného horního toolbaru pod nativním menu OBS a tlačítka se roztahují podle dostupného prostoru. Statistiky se aktualizují jednou za sekundu, pouze když běží stream. Čtou přímo čítače OBS streaming outputu (`obs_output_get_frames_dropped`, `obs_output_get_total_frames`) a `obs_get_active_fps`; plugin nevytváří další vlákno, callback na každý snímek ani vlastní enkodér. Při samotném nahrávání se zobrazí pouze REC čas.

## Kompatibilita

- Windows 10/11 x64
- OBS Studio 33.0.3
- Qt 6 / OBS Frontend API

Verze **1.2.4** přináší přepracovaný vzhled horní lišty, barevné aktivní stavy a podmíněné časovače. Zachovává instalační strukturu pro OBS 33+: DLL je umístěna přímo v kořenové složce pluginu vedle `data`.

## Stažení a instalace

Po úspěšném GitHub Actions buildu otevři [Releases](https://github.com/Gasbyn/OBS-TopBar-Plugin/releases) a stáhni:

- `Gasbyn-OBS-TopBar-Setup-1.2.4.exe` – doporučený instalátor.
- `Gasbyn-OBS-TopBar-1.2.4-windows-x64.zip` – ruční plugin balíček.

Instalace:

1. Úplně zavři OBS Studio.
2. Spusť `Gasbyn-OBS-TopBar-Setup-1.2.4.exe` (vyžaduje oprávnění správce).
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
- po úspěšném buildu publikuje GitHub Release `v1.2.4`.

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
