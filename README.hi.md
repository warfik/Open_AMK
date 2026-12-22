# OpenAMK

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [हिन्दी](README.hi.md) · [日本語](README.ja.md) · [中文](README.zh.md)

**OpenAMK** **C++20** और **Qt 6** (`Core`, `Gui`, `Widgets`, `Network`, `Sql`, `Xml`) में बना एक स्वतंत्र (*clean-room*), क्रॉस-प्लेटफ़ॉर्म माउस और कीबोर्ड ऑटोमेशन एडिटर व हेडलेस स्क्रिप्ट रनर है।

इंटरफ़ेस भाषाएँ: **हिन्दी** (`hi`), **English** (`en`), **Русский** (`ru`), **Deutsch** (`de`), **Français** (`fr`), **Español** (`es`), **Italiano** (`it`), **日本語** (`ja`), **中文** (`zh`)। डिफ़ॉल्ट रूप से OpenAMK Windows, Linux और macOS पर आपके सिस्टम की भाषा स्वतः चुनता है, और आप कभी भी **भाषा (Language)** मेनू या `--lang=system|hi|en|ru|de|fr|es|it|ja|zh` से भाषा बदल सकते हैं।

---

## डाउनलोड

नवीनतम GitHub रिलीज़ से तैयार पैकेज ([सभी रिलीज़](https://github.com/warfik/Open_AMK/releases) · [SHA-256 चेकसम](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)):

| प्लेटफ़ॉर्म | पैकेज |
|---|---|
| **Windows 10 / 11 (x64)** | [पोर्टेबल EXE (एकल फ़ाइल)](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [ZIP संग्रह](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) |
| **Linux (x86_64)** | [DEB पैकेज](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [TAR.GZ संग्रह](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) |
| **macOS Apple Silicon (arm64)** | [DMG इंस्टॉलर](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) |
| **macOS Intel (x86_64)** | [DMG इंस्टॉलर](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) |
| **Linux ARM64 (Raspberry Pi 4/5, Ubuntu)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.tar.gz) |
| **Linux Elbrus (e2k)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.tar.gz) |
| **FreeBSD (x86_64)** | [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-FreeBSD-x86_64.tar.gz) |

[GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [Clean-Room विनिर्देश](docs/clean-room-spec.md) · [संगतता तालिका (RU)](docs/parity-ru.md) · [स्मार्ट क्लिक गाइड (RU)](docs/smart-click-ru.md) · [MIT लाइसेंस](LICENSE)

---

## मुख्य क्षमताएँ

### माउस, कीबोर्ड और रिकॉर्डिंग
- **माउस क्रियाएँ:** बायाँ/दायाँ/मध्य क्लिक, डबल-क्लिक, बटन दबाना/छोड़ना, स्क्रॉल व्हील, निरपेक्ष/सापेक्ष/यादृच्छिक/स्मूथ मूव, ड्रैग-एंड-ड्रॉप और कर्सर स्थिति पढ़ना।
- **कीबोर्ड क्रियाएँ:** `Ctrl`/`Alt`/`Shift`/`Win` मॉडिफ़ायर के साथ कुंजी दबाना, अलग-अलग प्रेस/रिलीज़, Windows स्कैन कोड, टेक्स्ट टाइपिंग और क्लिपबोर्ड पेस्ट।
- **रिकॉर्डिंग और पथ एडिटर:** माउस व कीबोर्ड क्रियाएँ रिकॉर्ड करें (`Alt+F1` / फ़्लोटिंग स्टॉप बटन), निश्चित या सापेक्ष मोड में `10–1000%` गति पर चलाएँ, पथ अनुकूलित करें, रंगीन तालिका में संपादित करें, UTF-16 LE `.txt` आयात/निर्यात करें और **रिकॉर्डिंग को चरणों में फैलाएँ**।

### स्मार्ट क्लिक, कंप्यूटर विज़न और छवियाँ
- **टेम्पलेट मिलान:** `32 × 32` पिक्सेल क्लिक या कस्टम क्षेत्र (`Ctrl` से मैग्निफ़ायर), अधिकतम 9 वैकल्पिक छवियाँ, पारदर्शी रंग-कुंजी, वृत्ताकार मास्क, HiDPI मल्टी-स्केल खोज, खोज क्षेत्र (ROI) और AMK-संगत पिक्सेल-सहिष्णुता मिलान।
- **उन्नत लक्ष्य पहचान:** **360° घूर्णन** (1° चरण), त्रिज्या के भीतर आवश्यक या निषिद्ध **पड़ोसी मार्कर**, **गतिशील लक्ष्य फ़िल्टर** और क्लिक से पहले लाइव **ट्रैकिंग (`trackMs`)**, साथ ही पिक्सेल रंग खोज (`GetPixelColor`, `SearchPixelColor`, `IfPixelColor`)।
- **मेमोरी छवियाँ और क्लिपबोर्ड:** `LoadImage`, `CreateImage`, `CopyImage`, `GetSubImage`, `SaveImage`, `GetImageWidth`/`Height`, `GetClipboardImage`/`SetClipboardImage`, `CaptureWindow` और `SaveScreenshot`।

### नियंत्रण प्रवाह, गणित और स्क्रिप्टिंग
- **नियंत्रण प्रवाह:** `If` / `Else` / `EndIf` (वेरिएबल, टेक्स्ट/रेगेक्स, फ़ाइलें, विंडोज़, छवियाँ, पिक्सेल), `For` (गिनती या समय) और `While` लूप, `Switch` / `Case` / `Default`, `ExitLoop`, `ContinueLoop`, `Label` / `Goto`, `CallScript`, `PlayRandomScript`, `StopScript`, `ExitScript`।
- **व्यंजक और गणित:** इनलाइन सूत्र `${= ... }`, `EvalExpression` (`abs`, `round`, `floor`, `ceil`, `sqrt`, `min`, `max`, `pow`, `clamp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `log`, `log10`, `mod`), बीजगणितीय समीकरण हलकर्ता (`CreateSolver` / `Solve`) और रनटाइम टोकन (`${CURSOR_X}`, `${SCREEN_W}`, `${ITERATION}`, `${ACTIVE_WINDOW}`, `${TIMESTAMP_MS}`)।
- **स्ट्रिंग, दिनांक और हैश:** रेगेक्स मिलान (`StringRegexMatch`), `StringFormat`, ट्रिम/बदलना/उलटना, `MD5` और दिनांक फ़ंक्शन (`DateTime*`, `Tomorrow`, `Yesterday`, `DayOfWeek`, `TimeSpan*`)।

### डेटा, नेटवर्क, संवाद और ऑटोमेशन
- **संरचित डेटा:** ऐरे (`Array_*`), शब्दकोश (`NamedData_*`), नेटिव **JSON** (`JsonGet`, `JsonSet`, `NamedData_ToJSON`/`FromJSON`), **CSV** (`CsvReadCell`/`WriteCell`), **Excel `.xlsx`** (`XLS_*`) और **SQLite / ODBC** डेटाबेस (`Database_*`)।
- **नेटवर्क और सिस्टम:** `HttpGet` (टाइमआउट और 8 MiB सीमा के साथ HTTP/HTTPS), `RunCommand`, `PlaySound` (WAV), `TaskKill`, `GetCPUID`, `BinData_*` (+ **क्लिपबोर्ड से बाइनरी…**), क्लिपबोर्ड टेक्स्ट/HTML + `WaitClipboardText`, फ़ाइल संचालन व टाइमस्टैम्प (`FindFiles`, `SetFileCreationTime`, `SetFileLastModifyTime`), क्रॉस-प्लेटफ़ॉर्म प्रोसेस मेमोरी (`OpenProcess`, `GetModuleBaseAddress`, `ReadProcessMemory*`, `WriteProcessMemory*` Windows/Linux/macOS पर) और Windows **COM / OLE Automation** (`CreateObject`, `OleInvoke`, `OleGet/SetProperty`)।
- **संवाद और कस्टम फ़ॉर्म:** `MessageBox`, `MessageBoxEx`, `ConfirmBox`, `InputBox`, `InputBoxMultiLine`, `InputNumber`, `SelectList`, `InputPara` तथा मॉडल GUI फ़ॉर्म बिल्डर (`CreateDialog`, `CreateEdit`, `CreateButton`, `CreateStatic`, `CreatePictureBox`)।
- **विंडो नियंत्रण:** सक्रिय करना, प्रकट/गायब होने की प्रतीक्षा, बंद करना, छोटा/बड़ा करना, स्थानांतरण व संरेखण (`MoveWindowToCenter`, `AlignLeft`/`Right`/`Top`/`Bottom`/`HMid`/`VMid`), `WindowFromPoint`, `SendMessage` (Win32 / X11-EWMH / macOS CoreGraphics-AX) और बैकग्राउंड इनपुट (`PostMessage`)।

### अंतर्निहित उपकरण, संगतता और सुरक्षा
- **सिमुलेशन (Dry Run):** वास्तविक OS इनपुट के बिना सुरक्षित इन-मेमोरी परीक्षण। CLI बाहरी स्क्रिप्ट को डिफ़ॉल्ट रूप से सिमुलेशन में चलाता है और ऑफ़लाइन विज़न परीक्षण के लिए `--frame file.png` समर्थित करता है।
- **उपयोगिताएँ:** ऑटो हॉटकी, नियोजित कार्य, माउस क्लिकर, की प्रेसर, वेरिएबल नाम बदलना, विलंब बैच संपादन, ब्रेकपॉइंट डीबगर (`Ctrl+F5` / `F9` / `F10`) और स्टैंडअलोन EXE / `.app` संकलन।
- **AMK 109 संगतता:** समर्थित `.amk` स्क्रिप्ट खोलें, चलाएँ, बदलें और निर्यात करें (`OpenAMKRunner --convert out.oamk input.amk`)।
- **अपडेट:** GitHub Releases से अंतर्निहित अपडेट जाँच (**सहायता → अपडेट जाँचें…**) और Windows पोर्टेबल EXE के लिए **SHA-256 सत्यापित स्व-अपडेट**।

---

## प्रारंभिक चरण

1. [examples/demo_variables_and_loops.oamk](examples/demo_variables_and_loops.oamk) खोलें।
2. सुरक्षित परीक्षण के लिए **चलाएँ** दबाने से पहले टूलबार पर **सिमुलेट करें** चालू करें।
3. लाइव मोड में केवल विश्वसनीय स्क्रिप्ट ही चलाएँ।
4. नेस्टेड ब्लॉक (`6.1`, `6.2`, ...) को समेटने के लिए **चरण** कॉलम में **−** / **+** पर क्लिक करें।

---

## स्रोत कोड से बिल्ड करें

### Windows 10 / 11 (x64)
आवश्यकताएँ: **Visual Studio 2022** (C++), **CMake 3.20+**, **Ninja**, **Qt 6.8.3** (`msvc2022_64`)।
```powershell
.\scripts\build_windows.ps1 -Package
.\build\win-release\OpenAMK.exe --lang=hi
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```

### Linux (x86_64 / aarch64)
```bash
sudo apt update && sudo apt install -y build-essential cmake ninja-build \
  qt6-base-dev libx11-dev libxtst-dev libxcb1-dev libqt6sql6-sqlite qt6-qpa-plugins
bash scripts/build_linux.sh --package
./build/linux-release/open_amk --lang=hi
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Wayland नोट:** ग्लोबल इनपुट X11/XTest/XCB का उपयोग करता है। Wayland पर XWayland विंडो के लिए `QT_QPA_PLATFORM=xcb` उपयोग करें।

### macOS 12+ (arm64 / x86_64)
```bash
brew install cmake ninja qt
bash scripts/build_macos.sh --package
open build/macos-release/OpenAMK.app --args --lang=hi
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **macOS अनुमतियाँ:** **System Settings → Privacy & Security** में **Accessibility** और **Screen Recording** अनुमति दें।


---

## परियोजना का समर्थन करें (कॉफ़ी के लिए)

OpenAMK **MIT लाइसेंस** के तहत निःशुल्क और ओपन-सोर्स है। यदि यह आपका समय बचाता है, तो आप स्वैच्छिक रूप से विकास का समर्थन कर सकते हैं:

- **USDT (Tron / TRC20):** `TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET`

> **नेटवर्क सूचना:** इस पते पर **केवल Tron (TRC20)** एसेट भेजें। अन्य नेटवर्क से भेजे गए फंड स्थायी रूप से खो सकते हैं।
