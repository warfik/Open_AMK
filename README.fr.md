# OpenAMK

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [हिन्दी](README.hi.md) · [日本語](README.ja.md) · [中文](README.zh.md)

**OpenAMK** est un éditeur et exécuteur en ligne de commande multiplateforme d'automatisation souris et clavier, développé en « clean-room » en **C++20** et **Qt 6** (`Core`, `Gui`, `Widgets`, `Network`, `Sql`, `Xml`).

Langues de l'interface : **Français** (`fr`), **English** (`en`), **Русский** (`ru`), **Deutsch** (`de`), **Español** (`es`), **Italiano** (`it`), **हिन्दी** (`hi`), **日本語** (`ja`), **中文** (`zh`). Par défaut, OpenAMK suit automatiquement la langue de votre système sur Windows, Linux et macOS, et vous pouvez changer de langue à tout moment dans le menu **Langue** ou via `--lang=system|fr|en|ru|de|es|it|hi|ja|zh`.

---

## Téléchargements

Paquets précompilés de la dernière version GitHub ([toutes les versions](https://github.com/warfik/Open_AMK/releases) · [sommes SHA-256](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)) :

| Plateforme | Paquet |
|---|---|
| **Windows 10 / 11 (x64)** | [EXE portable (fichier unique)](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [Archive ZIP](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) |
| **Linux (x86_64)** | [Paquet DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [Archive TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) |
| **macOS Apple Silicon (arm64)** | [Image DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) |
| **macOS Intel (x86_64)** | [Image DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) |
| **Linux ARM64 (Raspberry Pi 4/5, Ubuntu)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.tar.gz) |
| **Linux Elbrus (e2k)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.tar.gz) |
| **FreeBSD (x86_64)** | [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-FreeBSD-x86_64.tar.gz) |

[GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [Spécification Clean-Room](docs/clean-room-spec.md) · [Matrice de compatibilité (RU)](docs/parity-ru.md) · [Guide Clic malin (RU)](docs/smart-click-ru.md) · [Licence MIT](LICENSE)

---

## Fonctionnalités

### Souris, clavier et enregistrement
- **Souris :** clic gauche/droit/milieu, double-clic, maintien/relâchement, molette, déplacement absolu/relatif/aléatoire/fluide, glisser-déposer, lecture de la position du curseur.
- **Clavier :** touches avec modificateurs `Ctrl`/`Alt`/`Maj`/`Win`, appui/relâchement séparés, codes de balayage Windows, saisie de texte et collage via le presse-papiers.
- **Enregistrement et éditeur de trajectoire :** enregistrement souris/clavier (`Alt+F1` / bouton flottant Arrêt), lecture en mode fixe ou relatif de `10 à 1000 %`, optimisation de trajectoire, éditeur tabulaire coloré, import/export `.txt` UTF-16 LE et **Déplier l'enregistrement en étapes**.

### Clic malin, vision par ordinateur et images
- **Recherche par modèle :** clic de `32 × 32` px ou sélection libre (`Ctrl` pour la loupe), jusqu'à 9 variantes, couleur transparente, masque circulaire, recherche multi-échelle HiDPI, zone d'intérêt (ROI) et comparaison pixel par pixel compatible AMK.
- **Ciblage avancé :** **rotation à 360°** (pas de 1°), **marqueur voisin** requis ou exclu dans un rayon, filtre d'**objets en mouvement** et **suivi de cible (`trackMs`)** avant le clic, plus recherche par couleur de pixel (`GetPixelColor`, `SearchPixelColor`, `IfPixelColor`).
- **Images en mémoire et presse-papiers :** `LoadImage`, `CreateImage`, `CopyImage`, `GetSubImage`, `SaveImage`, `GetImageWidth`/`Height`, `GetClipboardImage`/`SetClipboardImage`, `CaptureWindow` et `SaveScreenshot`.

### Contrôle de flux, mathématiques et scripts
- **Flux de contrôle :** `If` / `Else` / `EndIf` (variables, chaînes/regex, fichiers, fenêtres, images, pixels), boucles `For` (compteur ou durée) et `While`, `Switch` / `Case` / `Default`, `ExitLoop`, `ContinueLoop`, `Label` / `Goto`, `CallScript`, `PlayRandomScript`, `StopScript`, `ExitScript`.
- **Expressions et maths :** formules `${= ... }`, `EvalExpression` (`abs`, `round`, `floor`, `ceil`, `sqrt`, `min`, `max`, `pow`, `clamp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `log`, `log10`, `mod`), solveur algébrique (`CreateSolver` / `Solve`) et jetons dynamiques (`${CURSOR_X}`, `${SCREEN_W}`, `${ITERATION}`, `${ACTIVE_WINDOW}`, `${TIMESTAMP_MS}`).
- **Chaînes, dates et hachage :** regex (`StringRegexMatch`), `StringFormat`, découpage/remplacement/inversion, `MD5` et outils de date (`DateTime*`, `Tomorrow`, `Yesterday`, `DayOfWeek`, `TimeSpan*`).

### Données, réseau, dialogues et automatisation
- **Données structurées :** tableaux (`Array_*`), dictionnaires (`NamedData_*`), **JSON** natif (`JsonGet`, `JsonSet`, `NamedData_ToJSON`/`FromJSON`), **CSV** (`CsvReadCell`/`WriteCell`), **Excel `.xlsx`** (`XLS_*`) et bases **SQLite / ODBC** (`Database_*`).
- **Réseau et système :** `HttpGet` (HTTP/HTTPS avec délai max et limite de 8 Mio), `RunCommand`, `PlaySound` (WAV), `TaskKill`, `GetCPUID`, `BinData_*` (+ **Presse-papiers en binaire…**), presse-papiers texte/HTML + `WaitClipboardText`, fichiers et horodatages (`FindFiles`, `SetFileCreationTime`, `SetFileLastModifyTime`), mémoire de processus multiplateforme (`OpenProcess`, `GetModuleBaseAddress`, `ReadProcessMemory*`, `WriteProcessMemory*` sous Windows/Linux/macOS) et **COM / OLE Automation** Windows (`CreateObject`, `OleInvoke`, `OleGet/SetProperty`).
- **Dialogues interactifs et formulaires :** `MessageBox`, `MessageBoxEx`, `ConfirmBox`, `InputBox`, `InputBoxMultiLine`, `InputNumber`, `SelectList`, `InputPara`, plus un générateur de formulaires modaux (`CreateDialog`, `CreateEdit`, `CreateButton`, `CreateStatic`, `CreatePictureBox`).
- **Contrôle des fenêtres :** activer, attendre apparition/disparition, fermer, réduire, agrandir, déplacer/redimensionner, centrer et aligner (`MoveWindowToCenter`, `AlignLeft`/`Right`/`Top`/`Bottom`/`HMid`/`VMid`), `WindowFromPoint`, `SendMessage` (Win32 / X11-EWMH / macOS CoreGraphics-AX) et saisie en arrière-plan (`PostMessage`).

### Outils intégrés, compatibilité et sécurité
- **Simulation (Dry Run) :** exécution sûre en mémoire sans action réelle sur l'OS. La CLI simule les scripts externes par défaut et accepte `--frame fichier.png` pour tester la vision hors ligne.
- **Utilitaires intégrés :** raccourcis globaux (`Auto Hotkey`), tâches planifiées, cliqueur automatique, presseur de touches, renommage de variables, édition des délais par lot, débogueur pas à pas (`Ctrl+F5` / `F9` / `F10`) et compilation en exécutable autonome EXE / `.app`.
- **Compatibilité AMK 109 :** ouverture, exécution, conversion et export de scripts `.amk` pris en charge via l'éditeur ou `OpenAMKRunner --convert sortie.oamk entree.amk`.
- **Mises à jour :** vérification GitHub Releases (**Aide → Vérifier les mises à jour…**) et **mise à jour automatique vérifiée par SHA-256** pour l'EXE portable Windows.

---

## Premiers pas

1. Ouvrez [examples/demo_variables_and_loops.oamk](examples/demo_variables_and_loops.oamk).
2. Activez **Simuler** dans la barre d'outils avant de cliquer sur **Lire** pour tester en toute sécurité.
3. N'exécutez en mode réel que des scripts de confiance.
4. Cliquez sur **−** / **+** dans la colonne **Étape** (ou flèches Gauche/Droite) pour replier les blocs imbriqués (`6.1`, `6.2`, ...).

---

## Compiler depuis les sources

### Windows 10 / 11 (x64)
Prérequis : **Visual Studio 2022** (C++), **CMake 3.20+**, **Ninja**, **Qt 6.8.3** (`msvc2022_64`).
```powershell
.\scripts\build_windows.ps1 -Package
.\build\win-release\OpenAMK.exe --lang=fr
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```

### Linux (x86_64 / aarch64)
```bash
sudo apt update && sudo apt install -y build-essential cmake ninja-build \
  qt6-base-dev libx11-dev libxtst-dev libxcb1-dev libqt6sql6-sqlite qt6-qpa-plugins
bash scripts/build_linux.sh --package
./build/linux-release/open_amk --lang=fr
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Note Wayland :** l'injection globale utilise X11/XTest/XCB. Sous Wayland, utilisez `QT_QPA_PLATFORM=xcb` pour les fenêtres XWayland.

### macOS 12+ (arm64 / x86_64)
```bash
brew install cmake ninja qt
bash scripts/build_macos.sh --package
open build/macos-release/OpenAMK.app --args --lang=fr
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Autorisations macOS :** accordez **Accessibilité** et **Enregistrement de l'écran** dans **Réglages Système → Confidentialité et sécurité**.


---

## Soutenir le projet (M'offrir un café)

OpenAMK est gratuit et open-source sous **licence MIT**. Si ce logiciel vous fait gagner du temps, les dons facultatifs sont les bienvenus :

- **USDT (Tron / TRC20) :** `TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET`

> **Important :** envoyez **uniquement des actifs Tron (TRC20)** à cette adresse. Les fonds envoyés via d'autres réseaux seront perdus.
