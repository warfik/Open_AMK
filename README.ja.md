# OpenAMK

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [हिन्दी](README.hi.md) · [日本語](README.ja.md) · [中文](README.zh.md)

**OpenAMK** は、**C++20** と **Qt 6** (`Core`, `Gui`, `Widgets`, `Network`, `Sql`, `Xml`) でクリーンルーム実装されたクロスプラットフォームのマウス＆キーボード自動化エディタおよびヘッドレス実行ランナーです。

対応言語：**日本語** (`ja`)、**English** (`en`)、**Русский** (`ru`)、**Deutsch** (`de`)、**Français** (`fr`)、**Español** (`es`)、**Italiano** (`it`)、**हिन्दी** (`hi`)、**中文** (`zh`)。既定では Windows / Linux / macOS の OS 言語に自動追従し、**言語 (Language)** メニューや `--lang=system|ja|en|ru|de|fr|es|it|hi|zh` からいつでも切り替えられます。

---

## ダウンロード

最新の GitHub リリースからビルド済みパッケージを入手できます（[すべてのリリース](https://github.com/warfik/Open_AMK/releases) · [SHA-256 チェックサム](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)）：

| プラットフォーム | パッケージ |
|---|---|
| **Windows 10 / 11 (x64)** | [ポータブル EXE (単一ファイル)](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [ZIP アーカイブ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) |
| **Linux (x86_64)** | [DEB パッケージ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [TAR.GZ アーカイブ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) |
| **macOS Apple Silicon (arm64)** | [DMG インストーラ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) |
| **macOS Intel (x86_64)** | [DMG インストーラ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) |
| **Linux ARM64 (Raspberry Pi 4/5, Ubuntu)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.tar.gz) |
| **Linux Elbrus (e2k)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.tar.gz) |
| **FreeBSD (x86_64)** | [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-FreeBSD-x86_64.tar.gz) |

[GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [クリーンルーム仕様](docs/clean-room-spec.md) · [互換性マトリクス (RU)](docs/parity-ru.md) · [スマートクリックガイド (RU)](docs/smart-click-ru.md) · [MIT ライセンス](LICENSE)

---

## 主な機能

### マウス・キーボード・操作記録
- **マウス操作：** 左/右/中クリック、ダブルクリック、押し下げ/離す、ホイールスクロール、絶対/相対/ランダム/滑らか移動、ドラッグ＆ドロップ、カーソル座標取得。
- **キーボード操作：** `Ctrl`/`Alt`/`Shift`/`Win` 修飾キー付き入力、押下/解放の個別制御、Windows スキャンコード入力、テキスト入力、クリップボード貼り付け。
- **記録と軌跡エディタ：** マウスとキーボードの操作を記録（`Alt+F1` / フローティング停止ボタン）、固定または相対モードで `10–1000%` 速度再生、軌跡最適化、色分けテーブル編集、UTF-16 LE `.txt` インポート/エクスポート、**記録をステップに展開**。

### スマートクリック・画像認識・画像処理
- **テンプレート一致：** クリックで `32 × 32` px またはドラッグで任意範囲を切り出し（`Ctrl` でルーペ）、最大 9 枚の代替画像、透過色キー、円形マスク、HiDPI マルチスケール検索、検索範囲 (ROI)、AMK 互換ピクセル許容差一致。
- **高度なターゲット検出：** **360° 回転検索**（1° 刻み）、指定半径内の必須/除外**隣接マーカー**、**動く対象のみ**フィルター、クリック前のリアルタイム**追従 (`trackMs`)**、ピクセル色検索（`GetPixelColor`, `SearchPixelColor`, `IfPixelColor`）。
- **メモリ画像とクリップボード：** `LoadImage`, `CreateImage`, `CopyImage`, `GetSubImage`, `SaveImage`, `GetImageWidth`/`Height`, `GetClipboardImage`/`SetClipboardImage`, `CaptureWindow`, `SaveScreenshot`。

### 制御フロー・数式・スクリプト
- **制御フロー：** `If` / `Else` / `EndIf`（変数、文字列/正規表現、ファイル、ウィンドウ、画像、ピクセル色）、`For`（回数/時間）と `While` ループ、`Switch` / `Case` / `Default`、`ExitLoop`、`ContinueLoop`、`Label` / `Goto`、`CallScript`、`PlayRandomScript`、`StopScript`、`ExitScript`。
- **数式と計算：** インライン式 `${= ... }`、`EvalExpression`（`abs`, `round`, `floor`, `ceil`, `sqrt`, `min`, `max`, `pow`, `clamp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `log`, `log10`, `mod`）、方程式ソルバー（`CreateSolver` / `Solve`）、実行時トークン（`${CURSOR_X}`, `${SCREEN_W}`, `${ITERATION}`, `${ACTIVE_WINDOW}`, `${TIMESTAMP_MS}`）。
- **文字列・日時・ハッシュ：** 正規表現抽出（`StringRegexMatch`）、`StringFormat`、トリム/置換/反転、`MD5`、日時ヘルパー（`DateTime*`, `Tomorrow`, `Yesterday`, `DayOfWeek`, `TimeSpan*`）。

### データ・ネットワーク・UI・自動化
- **構造化データ：** 配列（`Array_*`）、辞書（`NamedData_*`）、ネイティブ **JSON**（`JsonGet`, `JsonSet`, `NamedData_ToJSON`/`FromJSON`）、**CSV**（`CsvReadCell`/`WriteCell`）、**Excel `.xlsx`**（`XLS_*`）、**SQLite / ODBC** データベース（`Database_*`）。
- **ネットワークとシステム：** `HttpGet`（タイムアウトおよび 8 MiB 上限付き HTTP/HTTPS）、`RunCommand`、`PlaySound` (WAV)、`TaskKill`、`GetCPUID`、`BinData_*`（＋**クリップボードをバイナリ変換…**）、クリップボード テキスト/HTML＋`WaitClipboardText`、ファイル操作とタイムスタンプ（`FindFiles`, `SetFileCreationTime`, `SetFileLastModifyTime`）、クロスプラットフォームのプロセスメモリ操作（Windows/Linux/macOS の `OpenProcess`, `GetModuleBaseAddress`, `ReadProcessMemory*`, `WriteProcessMemory*`）、Windows **COM / OLE Automation**（`CreateObject`, `OleInvoke`, `OleGet/SetProperty`）。
- **対話ダイアログとフォーム：** `MessageBox`, `MessageBoxEx`, `ConfirmBox`, `InputBox`, `InputBoxMultiLine`, `InputNumber`, `SelectList`, `InputPara`、モーダル GUI フォーム構築（`CreateDialog`, `CreateEdit`, `CreateButton`, `CreateStatic`, `CreatePictureBox`）。
- **ウィンドウ制御：** アクティブ化、表示/終了待機、閉じる、最小化/最大化、移動/リサイズ、中央配置・整列（`MoveWindowToCenter`, `AlignLeft`/`Right`/`Top`/`Bottom`/`HMid`/`VMid`）、`WindowFromPoint`、`SendMessage`（Win32 / X11-EWMH / macOS CoreGraphics-AX）、バックグラウンド入力（`PostMessage`）。

### 内蔵ツール・互換性・安全性
- **シミュレーション (Dry Run)：** OS へ実入力を送らずメモリ上で安全に検証できます。CLI は外部スクリプトを既定でシミュレーション実行し、`--frame file.png` でオフライン画像認識テストが可能です。
- **内蔵ユーティリティ：** オートホットキー、スケジュールタスク、マウスクリッカー、キー連打、変数名変更、遅延一括編集、ブレークポイント対応デバッガ（`Ctrl+F5` / `F9` / `F10`）、スタンドアロン EXE / `.app` コンパイル。
- **AMK 109 互換：** 対応する `.amk` スクリプトの読み込み・実行・変換・エクスポート（`OpenAMKRunner --convert out.oamk input.amk`）。
- **アップデート：** GitHub Releases 更新確認（**ヘルプ → アップデートを確認…**）および Windows ポータブル EXE 向け **SHA-256 検証付き自動更新**。

---

## はじめに

1. [examples/demo_variables_and_loops.oamk](examples/demo_variables_and_loops.oamk) を開きます。
2. 安全に試すため、**再生** を押す前にツールバーの **シミュレーション** をオンにしてください。
3. 実入力モードでは信頼できるスクリプトのみを実行してください。
4. **ステップ** 列の **−** / **+**（または左右矢印キー）でネストされたブロック（`6.1`, `6.2`, ...）を折りたためます。

---

## ソースからのビルド

### Windows 10 / 11 (x64)
前提条件：**Visual Studio 2022** (C++)、**CMake 3.20+**、**Ninja**、**Qt 6.8.3** (`msvc2022_64`)。
```powershell
.\scripts\build_windows.ps1 -Package
.\build\win-release\OpenAMK.exe --lang=ja
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```

### Linux (x86_64 / aarch64)
```bash
sudo apt update && sudo apt install -y build-essential cmake ninja-build \
  qt6-base-dev libx11-dev libxtst-dev libxcb1-dev libqt6sql6-sqlite qt6-qpa-plugins
bash scripts/build_linux.sh --package
./build/linux-release/open_amk --lang=ja
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Wayland 注意事項：** グローバル入力には X11/XTest/XCB を使用します。Wayland 環境の XWayland ウィンドウでは `QT_QPA_PLATFORM=xcb` を指定してください。

### macOS 12+ (arm64 / x86_64)
```bash
brew install cmake ninja qt
bash scripts/build_macos.sh --package
open build/macos-release/OpenAMK.app --args --lang=ja
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **macOS 権限：** **システム設定 → プライバシーとセキュリティ** で **アクセシビリティ** と **画面収録** を許可してください。


---

## プロジェクトを支援する（コーヒーをおごる）

OpenAMK は **MIT ライセンス** の下で無料・オープンソースとして公開されています。お役に立てた場合は、任意の寄付で開発をご支援いただけます：

- **USDT (Tron / TRC20):** `TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET`

> **ネットワーク注意:** このアドレスには **Tron (TRC20)** のアセットのみ送金してください。他のネットワークからの送金は失われます。
