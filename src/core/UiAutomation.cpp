#include "core/UiAutomation.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>
#include <QVector>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <oleauto.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#elif defined(Q_OS_MACOS)
#include <ApplicationServices/ApplicationServices.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <QHash>
#include <QQueue>
#endif

namespace openamk {

int UiAutomation::controlTypeIdFromName(const QString& name) {
    const QString l = name.trimmed().toLower();
    if (l.isEmpty()) return 0;

    if (l == QLatin1String("button")) return 50000;
    if (l == QLatin1String("calendar")) return 50001;
    if (l == QLatin1String("checkbox")) return 50002;
    if (l == QLatin1String("combobox")) return 50003;
    if (l == QLatin1String("edit")) return 50004;
    if (l == QLatin1String("hyperlink")) return 50005;
    if (l == QLatin1String("image")) return 50006;
    if (l == QLatin1String("listitem")) return 50007;
    if (l == QLatin1String("list")) return 50008;
    if (l == QLatin1String("menu")) return 50009;
    if (l == QLatin1String("menubar")) return 50010;
    if (l == QLatin1String("menuitem")) return 50011;
    if (l == QLatin1String("progressbar")) return 50012;
    if (l == QLatin1String("radiobutton")) return 50013;
    if (l == QLatin1String("scrollbar")) return 50014;
    if (l == QLatin1String("slider")) return 50015;
    if (l == QLatin1String("spinner")) return 50016;
    if (l == QLatin1String("statusbar")) return 50017;
    if (l == QLatin1String("tab")) return 50018;
    if (l == QLatin1String("tabitem")) return 50019;
    if (l == QLatin1String("text")) return 50020;
    if (l == QLatin1String("toolbar")) return 50021;
    if (l == QLatin1String("tooltip")) return 50022;
    if (l == QLatin1String("tree")) return 50023;
    if (l == QLatin1String("treeitem")) return 50024;
    if (l == QLatin1String("custom")) return 50025;
    if (l == QLatin1String("group")) return 50026;
    if (l == QLatin1String("thumb")) return 50027;
    if (l == QLatin1String("datagrid")) return 50028;
    if (l == QLatin1String("dataitem")) return 50029;
    if (l == QLatin1String("document")) return 50030;
    if (l == QLatin1String("splitbutton")) return 50031;
    if (l == QLatin1String("window")) return 50032;
    if (l == QLatin1String("pane")) return 50033;
    if (l == QLatin1String("header")) return 50034;
    if (l == QLatin1String("headeritem")) return 50035;
    if (l == QLatin1String("table")) return 50036;
    if (l == QLatin1String("titlebar")) return 50037;
    if (l == QLatin1String("separator")) return 50038;
    if (l == QLatin1String("semanticzoom")) return 50039;
    if (l == QLatin1String("appbar")) return 50040;

    QString numPart = l;
    if (numPart.startsWith(QLatin1String("controltype_"))) {
        numPart = numPart.mid(12);
    } else if (numPart.startsWith(QLatin1String("controltype"))) {
        numPart = numPart.mid(11);
    }
    bool ok = false;
    const int parsed = numPart.toInt(&ok);
    if (ok && parsed > 0) return parsed;
    return 0;
}

#if defined(Q_OS_WIN)
namespace {

using Microsoft::WRL::ComPtr;

QString bstrToQString(BSTR b) {
    if (!b) return {};
    return QString::fromWCharArray(b, static_cast<qsizetype>(SysStringLen(b)));
}

QString controlTypeName(CONTROLTYPEID id) {
    switch (id) {
        case UIA_ButtonControlTypeId: return QStringLiteral("Button");
        case UIA_CalendarControlTypeId: return QStringLiteral("Calendar");
        case UIA_CheckBoxControlTypeId: return QStringLiteral("CheckBox");
        case UIA_ComboBoxControlTypeId: return QStringLiteral("ComboBox");
        case UIA_EditControlTypeId: return QStringLiteral("Edit");
        case UIA_HyperlinkControlTypeId: return QStringLiteral("Hyperlink");
        case UIA_ImageControlTypeId: return QStringLiteral("Image");
        case UIA_ListItemControlTypeId: return QStringLiteral("ListItem");
        case UIA_ListControlTypeId: return QStringLiteral("List");
        case UIA_MenuControlTypeId: return QStringLiteral("Menu");
        case UIA_MenuBarControlTypeId: return QStringLiteral("MenuBar");
        case UIA_MenuItemControlTypeId: return QStringLiteral("MenuItem");
        case UIA_ProgressBarControlTypeId: return QStringLiteral("ProgressBar");
        case UIA_RadioButtonControlTypeId: return QStringLiteral("RadioButton");
        case UIA_ScrollBarControlTypeId: return QStringLiteral("ScrollBar");
        case UIA_SliderControlTypeId: return QStringLiteral("Slider");
        case UIA_SpinnerControlTypeId: return QStringLiteral("Spinner");
        case UIA_StatusBarControlTypeId: return QStringLiteral("StatusBar");
        case UIA_TabControlTypeId: return QStringLiteral("Tab");
        case UIA_TabItemControlTypeId: return QStringLiteral("TabItem");
        case UIA_TextControlTypeId: return QStringLiteral("Text");
        case UIA_ToolBarControlTypeId: return QStringLiteral("ToolBar");
        case UIA_ToolTipControlTypeId: return QStringLiteral("ToolTip");
        case UIA_TreeControlTypeId: return QStringLiteral("Tree");
        case UIA_TreeItemControlTypeId: return QStringLiteral("TreeItem");
        case UIA_CustomControlTypeId: return QStringLiteral("Custom");
        case UIA_GroupControlTypeId: return QStringLiteral("Group");
        case UIA_ThumbControlTypeId: return QStringLiteral("Thumb");
        case UIA_DataGridControlTypeId: return QStringLiteral("DataGrid");
        case UIA_DataItemControlTypeId: return QStringLiteral("DataItem");
        case UIA_DocumentControlTypeId: return QStringLiteral("Document");
        case UIA_SplitButtonControlTypeId: return QStringLiteral("SplitButton");
        case UIA_WindowControlTypeId: return QStringLiteral("Window");
        case UIA_PaneControlTypeId: return QStringLiteral("Pane");
        case UIA_HeaderControlTypeId: return QStringLiteral("Header");
        case UIA_HeaderItemControlTypeId: return QStringLiteral("HeaderItem");
        case UIA_TableControlTypeId: return QStringLiteral("Table");
        case UIA_TitleBarControlTypeId: return QStringLiteral("TitleBar");
        case UIA_SeparatorControlTypeId: return QStringLiteral("Separator");
        default: return QString::number(static_cast<int>(id));
    }
}

QString readElementValue(IUIAutomationElement* elem) {
    if (!elem) return {};
    ComPtr<IUIAutomationValuePattern> valPat;
    if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&valPat))) && valPat) {
        BSTR v = nullptr;
        if (SUCCEEDED(valPat->get_CurrentValue(&v)) && v) {
            const QString s = bstrToQString(v);
            SysFreeString(v);
            return s;
        }
    }
    ComPtr<IUIAutomationTextPattern> txtPat;
    if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&txtPat))) && txtPat) {
        ComPtr<IUIAutomationTextRange> range;
        if (SUCCEEDED(txtPat->get_DocumentRange(&range)) && range) {
            BSTR v = nullptr;
            if (SUCCEEDED(range->GetText(4096, &v)) && v) {
                const QString s = bstrToQString(v);
                SysFreeString(v);
                return s;
            }
        }
    }
    return {};
}

UiElementInfo extractInfo(IUIAutomation* uia, IUIAutomationElement* elem) {
    UiElementInfo info;
    if (!elem) return info;
    BSTR bName = nullptr;
    if (SUCCEEDED(elem->get_CurrentName(&bName)) && bName) {
        info.name = bstrToQString(bName);
        SysFreeString(bName);
    }
    BSTR bId = nullptr;
    if (SUCCEEDED(elem->get_CurrentAutomationId(&bId)) && bId) {
        info.automationId = bstrToQString(bId);
        SysFreeString(bId);
    }
    CONTROLTYPEID ct = 0;
    if (SUCCEEDED(elem->get_CurrentControlType(&ct))) {
        info.controlType = controlTypeName(ct);
    }
    RECT rc{};
    if (SUCCEEDED(elem->get_CurrentBoundingRectangle(&rc))) {
        info.bounds = QRect(rc.left, rc.top, std::max(0L, rc.right - rc.left), std::max(0L, rc.bottom - rc.top));
    }
    info.value = readElementValue(elem);
    if (uia) {
        ComPtr<IUIAutomationTreeWalker> walker;
        if (SUCCEEDED(uia->get_ControlViewWalker(&walker)) && walker) {
            ComPtr<IUIAutomationElement> cur = elem;
            for (int depth = 0; depth < 64 && cur; ++depth) {
                CONTROLTYPEID curCt = 0;
                if (SUCCEEDED(cur->get_CurrentControlType(&curCt)) && curCt == UIA_WindowControlTypeId) {
                    BSTR wTitle = nullptr;
                    if (SUCCEEDED(cur->get_CurrentName(&wTitle)) && wTitle) {
                        info.windowTitle = bstrToQString(wTitle);
                        SysFreeString(wTitle);
                        break;
                    }
                }
                ComPtr<IUIAutomationElement> parent;
                if (FAILED(walker->GetParentElement(cur.Get(), &parent)) || !parent) break;
                cur = parent;
            }
        }
    }
    info.valid = true;
    return info;
}

ComPtr<IUIAutomationElement> findElementCom(IUIAutomation* uia,
                                            const QString& windowTitle,
                                            const QString& name,
                                            const QString& automationId,
                                            const QString& controlType,
                                            const std::atomic<bool>& cancelled,
                                            QString* errorOut) {
    if (!uia) {
        if (errorOut) *errorOut = QStringLiteral("Failed to initialize Windows UI Automation");
        return nullptr;
    }
    if (cancelled.load()) {
        if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
        return nullptr;
    }

    const QString ctTrim = controlType.trimmed();
    const CONTROLTYPEID ctId = static_cast<CONTROLTYPEID>(UiAutomation::controlTypeIdFromName(ctTrim));
    if (!ctTrim.isEmpty() && ctId == 0) {
        if (errorOut) *errorOut = QStringLiteral("Unknown UI control type: %1").arg(ctTrim);
        return nullptr;
    }

    ComPtr<IUIAutomationElement> root;
    if (FAILED(uia->GetRootElement(&root)) || !root) {
        if (errorOut) *errorOut = QStringLiteral("Failed to get UI Automation root element");
        return nullptr;
    }

    ComPtr<IUIAutomationElement> scope = root;
    const QString winFilter = windowTitle.trimmed();
    if (!winFilter.isEmpty()) {
        ComPtr<IUIAutomationCondition> trueCond;
        uia->CreateTrueCondition(&trueCond);
        ComPtr<IUIAutomationElementArray> topWindows;
        if (trueCond && SUCCEEDED(root->FindAll(TreeScope_Children, trueCond.Get(), &topWindows)) && topWindows) {
            int len = 0;
            topWindows->get_Length(&len);
            ComPtr<IUIAutomationElement> matchedWin;
            for (int i = 0; i < len; ++i) {
                if (cancelled.load()) {
                    if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
                    return nullptr;
                }
                ComPtr<IUIAutomationElement> w;
                if (FAILED(topWindows->GetElement(i, &w)) || !w) continue;
                BSTR bTitle = nullptr;
                if (SUCCEEDED(w->get_CurrentName(&bTitle)) && bTitle) {
                    const QString t = bstrToQString(bTitle);
                    SysFreeString(bTitle);
                    if (t.contains(winFilter, Qt::CaseInsensitive)) {
                        matchedWin = w;
                        break;
                    }
                }
            }
            if (!matchedWin) {
                if (errorOut) *errorOut = QStringLiteral("UI window not found: %1").arg(winFilter);
                return nullptr;
            }
            scope = matchedWin;
        }
    }

    if (cancelled.load()) {
        if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
        return nullptr;
    }

    const QString idTrim = automationId.trimmed();
    const QString nameTrim = name.trimmed();

    auto makeStrCond = [&](PROPERTYID propId, const QString& val) -> ComPtr<IUIAutomationCondition> {
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_BSTR;
        const std::wstring w = val.toStdWString();
        v.bstrVal = SysAllocString(w.c_str());
        ComPtr<IUIAutomationCondition> cond;
        uia->CreatePropertyCondition(propId, v, &cond);
        VariantClear(&v);
        return cond;
    };
    auto makeIntCond = [&](PROPERTYID propId, int val) -> ComPtr<IUIAutomationCondition> {
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_I4;
        v.lVal = val;
        ComPtr<IUIAutomationCondition> cond;
        uia->CreatePropertyCondition(propId, v, &cond);
        VariantClear(&v);
        return cond;
    };

    auto combineConds = [&](const QVector<ComPtr<IUIAutomationCondition>>& parts) -> ComPtr<IUIAutomationCondition> {
        if (parts.isEmpty()) {
            ComPtr<IUIAutomationCondition> tc;
            uia->CreateTrueCondition(&tc);
            return tc;
        }
        ComPtr<IUIAutomationCondition> cur = parts.first();
        for (int i = 1; i < parts.size(); ++i) {
            ComPtr<IUIAutomationCondition> next;
            if (FAILED(uia->CreateAndCondition(cur.Get(), parts.at(i).Get(), &next)) || !next) return nullptr;
            cur = next;
        }
        return cur;
    };

    // Fast path: exact UIA property condition
    QVector<ComPtr<IUIAutomationCondition>> exactParts;
    if (!idTrim.isEmpty()) exactParts.append(makeStrCond(UIA_AutomationIdPropertyId, idTrim));
    if (ctId != 0) exactParts.append(makeIntCond(UIA_ControlTypePropertyId, ctId));
    if (!nameTrim.isEmpty()) exactParts.append(makeStrCond(UIA_NamePropertyId, nameTrim));

    if (!exactParts.isEmpty()) {
        ComPtr<IUIAutomationCondition> cond = combineConds(exactParts);
        ComPtr<IUIAutomationElement> found;
        if (cond && SUCCEEDED(scope->FindFirst(TreeScope_Descendants, cond.Get(), &found)) && found) {
            return found;
        }
    }

    if (cancelled.load()) {
        if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
        return nullptr;
    }

    // Fallback: case-insensitive substring match on Name (when Name is provided)
    if (!nameTrim.isEmpty()) {
        QVector<ComPtr<IUIAutomationCondition>> broadParts;
        if (!idTrim.isEmpty()) broadParts.append(makeStrCond(UIA_AutomationIdPropertyId, idTrim));
        if (ctId != 0) broadParts.append(makeIntCond(UIA_ControlTypePropertyId, ctId));
        ComPtr<IUIAutomationCondition> broad = combineConds(broadParts);
        ComPtr<IUIAutomationElementArray> all;
        if (broad && SUCCEEDED(scope->FindAll(TreeScope_Descendants, broad.Get(), &all)) && all) {
            int len = 0;
            all->get_Length(&len);
            const int limit = std::min(len, 2000);
            for (int i = 0; i < limit; ++i) {
                if (cancelled.load()) {
                    if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
                    return nullptr;
                }
                ComPtr<IUIAutomationElement> cand;
                if (FAILED(all->GetElement(i, &cand)) || !cand) continue;
                BSTR bName = nullptr;
                if (SUCCEEDED(cand->get_CurrentName(&bName)) && bName) {
                    const QString t = bstrToQString(bName);
                    SysFreeString(bName);
                    if (t.contains(nameTrim, Qt::CaseInsensitive)) return cand;
                }
            }
        }
    }

    if (errorOut) *errorOut = QStringLiteral("UI element not found");
    return nullptr;
}

// Persistent dedicated MTA worker thread so COM UI Automation calls never run on
// Qt's GUI STA thread (preventing self-deadlock on WM_GETOBJECT and GUI freezes).
class WinUiaWorker {
public:
    struct Task {
        std::mutex mutex;
        std::condition_variable cv;
        bool done = false;
        std::atomic<bool> cancelled{false};
        std::function<void(IUIAutomation*, const std::atomic<bool>&)> fn;
    };

    static WinUiaWorker& instance() {
        static WinUiaWorker worker;
        return worker;
    }

    bool execute(std::function<void(IUIAutomation*, const std::atomic<bool>&)> fn,
                 const std::function<bool()>& pumpEvents,
                 QString* errorOut,
                 int timeoutMs = 10000) {
        if (pumpEvents && !pumpEvents()) {
            if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
            return false;
        }
        ensureStarted();
        auto task = std::make_shared<Task>();
        task->fn = std::move(fn);
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            if (m_shuttingDown) {
                if (errorOut) *errorOut = QStringLiteral("UI Automation worker is shutting down");
                return false;
            }
            m_queue.push_back(task);
        }
        m_queueCv.notify_one();

        const bool pumpGuiFallback = !pumpEvents &&
                                     QCoreApplication::instance() &&
                                     QThread::currentThread() == QCoreApplication::instance()->thread();
        const auto start = std::chrono::steady_clock::now();
        while (true) {
            {
                std::unique_lock<std::mutex> lock(task->mutex);
                if (task->cv.wait_for(lock, std::chrono::milliseconds(15), [&] { return task->done; })) {
                    return true;
                }
            }
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start).count();
            if (elapsed >= timeoutMs) {
                task->cancelled.store(true);
                if (errorOut) *errorOut = QStringLiteral("UI Automation operation timed out");
                return false;
            }
            if (pumpEvents) {
                if (!pumpEvents()) {
                    task->cancelled.store(true);
                    if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
                    return false;
                }
            } else if (pumpGuiFallback) {
                // Keep WM_GETOBJECT responsive when inspecting OpenAMK's own window from GUI dialogs.
                QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
            }
        }
    }

private:
    WinUiaWorker() = default;
    ~WinUiaWorker() {
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            m_shuttingDown = true;
            for (auto& t : m_queue) {
                if (t) t->cancelled.store(true);
            }
        }
        m_queueCv.notify_all();
        if (m_thread.joinable()) {
            std::unique_lock<std::mutex> lock(m_exitMutex);
            if (m_exitCv.wait_for(lock, std::chrono::milliseconds(500), [this] { return m_exited; })) {
                m_thread.join();
            } else {
                m_thread.detach();
            }
        }
    }

    void ensureStarted() {
        std::call_once(m_startOnce, [this] {
            m_thread = std::thread([this] { threadMain(); });
        });
    }

    void threadMain() {
        const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool coInit = (coHr == S_OK || coHr == S_FALSE);
        ComPtr<IUIAutomation> uia;
        if (coInit) {
            CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia));
        }

        while (true) {
            std::shared_ptr<Task> task;
            {
                std::unique_lock<std::mutex> lock(m_queueMutex);
                m_queueCv.wait(lock, [this] { return m_shuttingDown || !m_queue.empty(); });
                if (m_shuttingDown && m_queue.empty()) break;
                task = std::move(m_queue.front());
                m_queue.pop_front();
            }
            if (!task) continue;
            if (!task->cancelled.load()) {
                if (!uia && coInit) {
                    CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia));
                }
                task->fn(uia.Get(), task->cancelled);
            }
            {
                std::lock_guard<std::mutex> lock(task->mutex);
                task->done = true;
            }
            task->cv.notify_all();
        }

        uia.Reset();
        if (coInit) CoUninitialize();
        {
            std::lock_guard<std::mutex> lock(m_exitMutex);
            m_exited = true;
        }
        m_exitCv.notify_all();
    }

    std::once_flag m_startOnce;
    std::thread m_thread;
    std::mutex m_queueMutex;
    std::condition_variable m_queueCv;
    std::deque<std::shared_ptr<Task>> m_queue;
    bool m_shuttingDown = false;
    std::mutex m_exitMutex;
    std::condition_variable m_exitCv;
    bool m_exited = false;
};

} // namespace

UiElementInfo UiAutomation::inspectAt(QPoint globalPoint,
                                      QString* errorOut,
                                      const std::function<bool()>& pumpEvents) {
    struct Result {
        UiElementInfo info;
        QString error;
    };
    auto out = std::make_shared<Result>();
    const bool done = WinUiaWorker::instance().execute(
        [globalPoint, out](IUIAutomation* uia, const std::atomic<bool>& cancelled) {
            if (cancelled.load()) return;
            if (!uia) {
                out->error = QStringLiteral("Failed to initialize Windows UI Automation");
                return;
            }
            ComPtr<IUIAutomationElement> elem;
            const POINT pt{globalPoint.x(), globalPoint.y()};
            if (FAILED(uia->ElementFromPoint(pt, &elem)) || !elem) {
                out->error = QStringLiteral("No UI element at cursor position");
                return;
            }
            out->info = extractInfo(uia, elem.Get());
        },
        pumpEvents, errorOut);
    if (!done) return {};
    if (!out->info.valid && errorOut && !out->error.isEmpty()) *errorOut = out->error;
    return out->info;
}

UiElementInfo UiAutomation::inspectAtCursor(QString* errorOut,
                                            const std::function<bool()>& pumpEvents) {
    POINT pt{};
    if (!GetCursorPos(&pt)) {
        if (errorOut) *errorOut = QStringLiteral("Failed to read cursor position");
        return {};
    }
    return inspectAt(QPoint(pt.x, pt.y), errorOut, pumpEvents);
}

UiElementInfo UiAutomation::findElement(const QString& windowTitle,
                                        const QString& name,
                                        const QString& automationId,
                                        const QString& controlType,
                                        QString* errorOut,
                                        const std::function<bool()>& pumpEvents) {
    struct Result {
        UiElementInfo info;
        QString error;
    };
    auto out = std::make_shared<Result>();
    const bool done = WinUiaWorker::instance().execute(
        [windowTitle, name, automationId, controlType, out](IUIAutomation* uia, const std::atomic<bool>& cancelled) {
            ComPtr<IUIAutomationElement> elem = findElementCom(
                uia, windowTitle, name, automationId, controlType, cancelled, &out->error);
            if (!elem || cancelled.load()) return;
            out->info = extractInfo(uia, elem.Get());
        },
        pumpEvents, errorOut);
    if (!done) return {};
    if (!out->info.valid && errorOut && !out->error.isEmpty()) *errorOut = out->error;
    return out->info;
}

bool UiAutomation::invokeElement(const QString& windowTitle,
                                 const QString& name,
                                 const QString& automationId,
                                 const QString& controlType,
                                 bool* invokedByPatternOut,
                                 QRect* outBounds,
                                 QString* errorOut,
                                 const std::function<bool()>& pumpEvents) {
    if (invokedByPatternOut) *invokedByPatternOut = false;
    struct Result {
        bool ok = false;
        bool invokedByPattern = false;
        QRect bounds;
        QString error;
    };
    auto out = std::make_shared<Result>();
    const bool done = WinUiaWorker::instance().execute(
        [windowTitle, name, automationId, controlType, out](IUIAutomation* uia, const std::atomic<bool>& cancelled) {
            ComPtr<IUIAutomationElement> elem = findElementCom(
                uia, windowTitle, name, automationId, controlType, cancelled, &out->error);
            if (!elem || cancelled.load()) return;
            const UiElementInfo info = extractInfo(uia, elem.Get());
            out->bounds = info.bounds;

            ComPtr<IUIAutomationInvokePattern> invPat;
            if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invPat))) && invPat) {
                if (SUCCEEDED(invPat->Invoke())) {
                    out->invokedByPattern = true;
                    out->ok = true;
                    return;
                }
            }
            ComPtr<IUIAutomationTogglePattern> togPat;
            if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&togPat))) && togPat) {
                if (SUCCEEDED(togPat->Toggle())) {
                    out->invokedByPattern = true;
                    out->ok = true;
                    return;
                }
            }
            ComPtr<IUIAutomationSelectionItemPattern> selPat;
            if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&selPat))) && selPat) {
                if (SUCCEEDED(selPat->Select())) {
                    out->invokedByPattern = true;
                    out->ok = true;
                    return;
                }
            }
            out->ok = info.bounds.isValid() && !info.bounds.isEmpty();
        },
        pumpEvents, errorOut);
    if (!done) return false;
    if (invokedByPatternOut) *invokedByPatternOut = out->invokedByPattern;
    if (outBounds) *outBounds = out->bounds;
    if (!out->ok && errorOut && !out->error.isEmpty()) *errorOut = out->error;
    return out->ok;
}

bool UiAutomation::getElementText(const QString& windowTitle,
                                  const QString& name,
                                  const QString& automationId,
                                  const QString& controlType,
                                  QString& outText,
                                  QRect* outBounds,
                                  QString* errorOut,
                                  const std::function<bool()>& pumpEvents) {
    struct Result {
        bool ok = false;
        QString text;
        QRect bounds;
        QString error;
    };
    auto out = std::make_shared<Result>();
    const bool done = WinUiaWorker::instance().execute(
        [windowTitle, name, automationId, controlType, out](IUIAutomation* uia, const std::atomic<bool>& cancelled) {
            ComPtr<IUIAutomationElement> elem = findElementCom(
                uia, windowTitle, name, automationId, controlType, cancelled, &out->error);
            if (!elem || cancelled.load()) return;
            const UiElementInfo info = extractInfo(uia, elem.Get());
            out->bounds = info.bounds;
            out->text = !info.value.isEmpty() ? info.value : info.name;
            out->ok = true;
        },
        pumpEvents, errorOut);
    if (!done) return false;
    if (!out->ok) {
        if (errorOut && !out->error.isEmpty()) *errorOut = out->error;
        return false;
    }
    if (outBounds) *outBounds = out->bounds;
    outText = out->text;
    return true;
}

#elif defined(Q_OS_MACOS)
namespace {

QString cfStringToQString(CFTypeRef ref) {
    if (!ref || CFGetTypeID(ref) != CFStringGetTypeID()) return {};
    CFStringRef s = static_cast<CFStringRef>(ref);
    const CFIndex len = CFStringGetLength(s);
    const CFIndex maxBuf = CFStringGetMaximumSizeForEncoding(len, kCFStringEncodingUTF8) + 1;
    QByteArray buf(static_cast<qsizetype>(maxBuf), '\0');
    if (CFStringGetCString(s, buf.data(), maxBuf, kCFStringEncodingUTF8)) {
        return QString::fromUtf8(buf.constData());
    }
    return {};
}

QString cfValueToQString(CFTypeRef ref) {
    if (!ref) return {};
    const CFTypeID tid = CFGetTypeID(ref);
    if (tid == CFStringGetTypeID()) return cfStringToQString(ref);
    if (tid == CFNumberGetTypeID()) {
        CFNumberRef num = static_cast<CFNumberRef>(ref);
        if (CFNumberIsFloatType(num)) {
            double d = 0.0;
            if (CFNumberGetValue(num, kCFNumberDoubleType, &d)) return QString::number(d);
        } else {
            long long ll = 0;
            if (CFNumberGetValue(num, kCFNumberLongLongType, &ll)) return QString::number(ll);
        }
        return {};
    }
    if (tid == CFBooleanGetTypeID()) {
        return CFBooleanGetValue(static_cast<CFBooleanRef>(ref)) ? QStringLiteral("true") : QStringLiteral("false");
    }
    return {};
}

QString axAttrString(AXUIElementRef elem, CFStringRef attr) {
    CFTypeRef val = nullptr;
    if (AXUIElementCopyAttributeValue(elem, attr, &val) != kAXErrorSuccess || !val) return {};
    const QString out = cfStringToQString(val);
    CFRelease(val);
    return out;
}

QString axAttrValue(AXUIElementRef elem, CFStringRef attr) {
    CFTypeRef val = nullptr;
    if (AXUIElementCopyAttributeValue(elem, attr, &val) != kAXErrorSuccess || !val) return {};
    const QString out = cfValueToQString(val);
    CFRelease(val);
    return out;
}

QRect axBounds(AXUIElementRef elem) {
    CFTypeRef posRef = nullptr, sizeRef = nullptr;
    CGPoint pt{};
    CGSize sz{};
    bool okPos = false, okSz = false;
    if (AXUIElementCopyAttributeValue(elem, kAXPositionAttribute, &posRef) == kAXErrorSuccess && posRef) {
        okPos = AXValueGetValue(static_cast<AXValueRef>(posRef), kAXValueTypeCGPoint, &pt);
        CFRelease(posRef);
    }
    if (AXUIElementCopyAttributeValue(elem, kAXSizeAttribute, &sizeRef) == kAXErrorSuccess && sizeRef) {
        okSz = AXValueGetValue(static_cast<AXValueRef>(sizeRef), kAXValueTypeCGSize, &sz);
        CFRelease(sizeRef);
    }
    if (!okPos || !okSz) return {};
    return QRect(int(std::lround(pt.x)), int(std::lround(pt.y)),
                 std::max(0, int(std::lround(sz.width))), std::max(0, int(std::lround(sz.height))));
}

QString axWindowTitleForElement(AXUIElementRef elem) {
    if (!elem) return {};
    CFTypeRef winRef = nullptr;
    if (AXUIElementCopyAttributeValue(elem, kAXWindowAttribute, &winRef) == kAXErrorSuccess && winRef) {
        QString title;
        if (CFGetTypeID(winRef) == AXUIElementGetTypeID()) {
            title = axAttrString(static_cast<AXUIElementRef>(const_cast<void*>(winRef)), kAXTitleAttribute);
        }
        CFRelease(winRef);
        if (!title.isEmpty()) return title;
    }
    AXUIElementRef cur = elem;
    CFRetain(cur);
    for (int depth = 0; depth < 64 && cur; ++depth) {
        if (axAttrString(cur, kAXRoleAttribute) == QLatin1String("AXWindow")) {
            const QString title = axAttrString(cur, kAXTitleAttribute);
            CFRelease(cur);
            return title;
        }
        CFTypeRef parentRef = nullptr;
        if (AXUIElementCopyAttributeValue(cur, kAXParentAttribute, &parentRef) != kAXErrorSuccess || !parentRef) {
            CFRelease(cur);
            return {};
        }
        CFRelease(cur);
        if (CFGetTypeID(parentRef) != AXUIElementGetTypeID()) {
            CFRelease(parentRef);
            return {};
        }
        cur = static_cast<AXUIElementRef>(const_cast<void*>(parentRef));
    }
    if (cur) CFRelease(cur);
    return {};
}

UiElementInfo axExtractInfo(AXUIElementRef elem, const QString& knownWindowTitle = {}) {
    UiElementInfo info;
    if (!elem) return info;
    info.name = axAttrString(elem, kAXTitleAttribute);
    if (info.name.isEmpty()) info.name = axAttrString(elem, kAXDescriptionAttribute);
    info.automationId = axAttrString(elem, CFSTR("AXIdentifier"));
    info.controlType = axAttrString(elem, kAXRoleAttribute);
    info.value = axAttrValue(elem, kAXValueAttribute);
    info.bounds = axBounds(elem);
    info.windowTitle = !knownWindowTitle.isEmpty() ? knownWindowTitle : axWindowTitleForElement(elem);
    info.valid = true;
    return info;
}

bool axMatchesFilter(AXUIElementRef elem,
                     const QString& idTrim,
                     const QString& ctTrim,
                     const QString& nameTrim) {
    if (idTrim.isEmpty() && ctTrim.isEmpty() && nameTrim.isEmpty()) return false;
    // Filter cheap attributes first before ever fetching AXValue / bounds.
    if (!ctTrim.isEmpty()) {
        const QString role = axAttrString(elem, kAXRoleAttribute);
        if (!role.contains(ctTrim, Qt::CaseInsensitive)) return false;
    }
    if (!idTrim.isEmpty()) {
        const QString id = axAttrString(elem, CFSTR("AXIdentifier"));
        if (id.compare(idTrim, Qt::CaseInsensitive) != 0) return false;
    }
    if (!nameTrim.isEmpty()) {
        QString title = axAttrString(elem, kAXTitleAttribute);
        if (title.isEmpty()) title = axAttrString(elem, kAXDescriptionAttribute);
        if (!title.contains(nameTrim, Qt::CaseInsensitive)) return false;
    }
    return true;
}

AXUIElementRef axFindElement(const QString& windowTitle,
                             const QString& name,
                             const QString& automationId,
                             const QString& controlType,
                             const std::atomic<bool>& cancelled,
                             QString* matchedWindowTitleOut,
                             QString* errorOut) {
    const QString winFilter = windowTitle.trimmed();
    QVector<pid_t> pids;
    QHash<pid_t, QString> pidOwners;
    CFArrayRef winList = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    if (winList) {
        const CFIndex count = CFArrayGetCount(winList);
        for (CFIndex i = 0; i < count; ++i) {
            CFDictionaryRef dict = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(winList, i));
            if (!dict) continue;
            const QString owner = cfStringToQString(CFDictionaryGetValue(dict, kCGWindowOwnerName));
            const QString wname = cfStringToQString(CFDictionaryGetValue(dict, kCGWindowName));
            // Include entries with empty kCGWindowName (e.g. without Screen Recording permission)
            // so we can still match via AXTitle on kAXWindowsAttribute.
            if (!winFilter.isEmpty() && !wname.isEmpty() &&
                !wname.contains(winFilter, Qt::CaseInsensitive) &&
                !owner.contains(winFilter, Qt::CaseInsensitive)) {
                continue;
            }
            CFNumberRef pidNum = static_cast<CFNumberRef>(CFDictionaryGetValue(dict, kCGWindowOwnerPID));
            pid_t pid = 0;
            if (pidNum && CFNumberGetValue(pidNum, kCFNumberIntType, &pid) && pid > 0 && !pids.contains(pid)) {
                pids.append(pid);
                pidOwners.insert(pid, owner);
            }
        }
        CFRelease(winList);
    }

    const QString idTrim = automationId.trimmed();
    const QString nameTrim = name.trimmed();
    const QString ctTrim = controlType.trimmed();
    constexpr int kMaxNodesPerRoot = 2000;

    for (pid_t pid : pids) {
        if (cancelled.load()) {
            if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
            return nullptr;
        }
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        if (!app) continue;

        struct RootEntry {
            AXUIElementRef elem;
            QString winTitle;
        };
        QVector<RootEntry> roots;
        CFTypeRef windowsVal = nullptr;
        if (AXUIElementCopyAttributeValue(app, kAXWindowsAttribute, &windowsVal) == kAXErrorSuccess && windowsVal) {
            if (CFGetTypeID(windowsVal) == CFArrayGetTypeID()) {
                CFArrayRef arr = static_cast<CFArrayRef>(windowsVal);
                const CFIndex n = CFArrayGetCount(arr);
                QVector<RootEntry> allWins;
                for (CFIndex i = 0; i < n; ++i) {
                    AXUIElementRef w = static_cast<AXUIElementRef>(const_cast<void*>(CFArrayGetValueAtIndex(arr, i)));
                    if (!w) continue;
                    const QString wt = axAttrString(w, kAXTitleAttribute);
                    CFRetain(w);
                    allWins.append({w, wt});
                }
                if (winFilter.isEmpty()) {
                    roots = std::move(allWins);
                } else {
                    for (const auto& entry : allWins) {
                        if (entry.winTitle.contains(winFilter, Qt::CaseInsensitive)) {
                            CFRetain(entry.elem);
                            roots.append(entry);
                        }
                    }
                    // Fallback: if owner process name matched winFilter, search all its windows
                    if (roots.isEmpty() && pidOwners.value(pid).contains(winFilter, Qt::CaseInsensitive)) {
                        for (const auto& entry : allWins) {
                            CFRetain(entry.elem);
                            roots.append(entry);
                        }
                    }
                    for (const auto& entry : allWins) CFRelease(entry.elem);
                }
            }
            CFRelease(windowsVal);
        } else if (winFilter.isEmpty()) {
            CFRetain(app);
            roots.append({app, pidOwners.value(pid)});
        }
        CFRelease(app);

        AXUIElementRef found = nullptr;
        for (int rIdx = 0; rIdx < roots.size(); ++rIdx) {
            if (found || cancelled.load()) {
                CFRelease(roots[rIdx].elem);
                continue;
            }
            // Reset budget per app/window root so one large app cannot starve others.
            int visited = 0;
            QQueue<AXUIElementRef> q;
            q.enqueue(roots[rIdx].elem); // transfers ownership of roots[rIdx].elem
            while (!q.isEmpty() && visited < kMaxNodesPerRoot && !cancelled.load()) {
                AXUIElementRef cur = q.dequeue();
                ++visited;
                if (axMatchesFilter(cur, idTrim, ctTrim, nameTrim)) {
                    found = cur;
                    if (matchedWindowTitleOut) *matchedWindowTitleOut = roots[rIdx].winTitle;
                    break;
                }
                CFTypeRef children = nullptr;
                if (AXUIElementCopyAttributeValue(cur, kAXChildrenAttribute, &children) == kAXErrorSuccess && children) {
                    if (CFGetTypeID(children) == CFArrayGetTypeID()) {
                        CFArrayRef arr = static_cast<CFArrayRef>(children);
                        const CFIndex n = CFArrayGetCount(arr);
                        for (CFIndex i = 0; i < n && visited + q.size() < kMaxNodesPerRoot; ++i) {
                            AXUIElementRef child = static_cast<AXUIElementRef>(const_cast<void*>(CFArrayGetValueAtIndex(arr, i)));
                            if (child) {
                                CFRetain(child);
                                q.enqueue(child);
                            }
                        }
                    }
                    CFRelease(children);
                }
                CFRelease(cur);
            }
            while (!q.isEmpty()) CFRelease(q.dequeue());
        }
        if (found) return found;
        if (cancelled.load()) {
            if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
            return nullptr;
        }
    }
    if (errorOut) *errorOut = QStringLiteral("UI element not found");
    return nullptr;
}

bool runAxAsync(std::function<void(const std::atomic<bool>&)> fn,
                const std::function<bool()>& pumpEvents,
                QString* errorOut,
                int timeoutMs = 10000) {
    if (pumpEvents && !pumpEvents()) {
        if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
        return false;
    }
    const bool pumpGuiFallback = !pumpEvents &&
                                 QCoreApplication::instance() &&
                                 QThread::currentThread() == QCoreApplication::instance()->thread();
    if (!pumpEvents && !pumpGuiFallback) {
        std::atomic<bool> neverCancelled{false};
        fn(neverCancelled);
        return true;
    }
    struct AsyncState {
        std::mutex mutex;
        std::condition_variable cv;
        bool done = false;
        std::atomic<bool> cancelled{false};
    };
    auto state = std::make_shared<AsyncState>();
    std::thread worker([state, fn = std::move(fn)] {
        fn(state->cancelled);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->done = true;
        }
        state->cv.notify_all();
    });
    const auto start = std::chrono::steady_clock::now();
    while (true) {
        {
            std::unique_lock<std::mutex> lock(state->mutex);
            if (state->cv.wait_for(lock, std::chrono::milliseconds(15), [&] { return state->done; })) {
                lock.unlock();
                if (worker.joinable()) worker.join();
                return true;
            }
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed >= timeoutMs) {
            state->cancelled.store(true);
            if (worker.joinable()) worker.detach();
            if (errorOut) *errorOut = QStringLiteral("UI Automation operation timed out");
            return false;
        }
        if (pumpEvents) {
            if (!pumpEvents()) {
                state->cancelled.store(true);
                if (worker.joinable()) worker.detach();
                if (errorOut) *errorOut = QStringLiteral("UI Automation operation cancelled");
                return false;
            }
        } else if (pumpGuiFallback) {
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
        }
    }
}

} // namespace

UiElementInfo UiAutomation::inspectAt(QPoint globalPoint,
                                      QString* errorOut,
                                      const std::function<bool()>& pumpEvents) {
    struct Result {
        UiElementInfo info;
        QString error;
    };
    auto out = std::make_shared<Result>();
    const bool done = runAxAsync(
        [globalPoint, out](const std::atomic<bool>& cancelled) {
            if (cancelled.load()) return;
            AXUIElementRef sys = AXUIElementCreateSystemWide();
            if (!sys) {
                out->error = QStringLiteral("macOS Accessibility unavailable");
                return;
            }
            AXUIElementRef elem = nullptr;
            const AXError err = AXUIElementCopyElementAtPosition(sys, float(globalPoint.x()), float(globalPoint.y()), &elem);
            CFRelease(sys);
            if (err != kAXErrorSuccess || !elem) {
                out->error = QStringLiteral("No UI element at cursor position (check Accessibility permission)");
                return;
            }
            out->info = axExtractInfo(elem);
            CFRelease(elem);
        },
        pumpEvents, errorOut);
    if (!done) return {};
    if (!out->info.valid && errorOut && !out->error.isEmpty()) *errorOut = out->error;
    return out->info;
}

UiElementInfo UiAutomation::inspectAtCursor(QString* errorOut,
                                            const std::function<bool()>& pumpEvents) {
    CGEventRef ev = CGEventCreate(nullptr);
    if (!ev) {
        if (errorOut) *errorOut = QStringLiteral("Failed to read cursor position");
        return {};
    }
    const CGPoint loc = CGEventGetLocation(ev);
    CFRelease(ev);
    return inspectAt(QPoint(int(std::lround(loc.x)), int(std::lround(loc.y))), errorOut, pumpEvents);
}

UiElementInfo UiAutomation::findElement(const QString& windowTitle,
                                        const QString& name,
                                        const QString& automationId,
                                        const QString& controlType,
                                        QString* errorOut,
                                        const std::function<bool()>& pumpEvents) {
    struct Result {
        UiElementInfo info;
        QString error;
    };
    auto out = std::make_shared<Result>();
    const bool done = runAxAsync(
        [windowTitle, name, automationId, controlType, out](const std::atomic<bool>& cancelled) {
            QString winTitle;
            AXUIElementRef elem = axFindElement(windowTitle, name, automationId, controlType, cancelled, &winTitle, &out->error);
            if (!elem) return;
            out->info = axExtractInfo(elem, winTitle);
            CFRelease(elem);
        },
        pumpEvents, errorOut);
    if (!done) return {};
    if (!out->info.valid && errorOut && !out->error.isEmpty()) *errorOut = out->error;
    return out->info;
}

bool UiAutomation::invokeElement(const QString& windowTitle,
                                 const QString& name,
                                 const QString& automationId,
                                 const QString& controlType,
                                 bool* invokedByPatternOut,
                                 QRect* outBounds,
                                 QString* errorOut,
                                 const std::function<bool()>& pumpEvents) {
    if (invokedByPatternOut) *invokedByPatternOut = false;
    struct Result {
        bool ok = false;
        bool invokedByPattern = false;
        QRect bounds;
        QString error;
    };
    auto out = std::make_shared<Result>();
    const bool done = runAxAsync(
        [windowTitle, name, automationId, controlType, out](const std::atomic<bool>& cancelled) {
            QString winTitle;
            AXUIElementRef elem = axFindElement(windowTitle, name, automationId, controlType, cancelled, &winTitle, &out->error);
            if (!elem) return;
            const UiElementInfo info = axExtractInfo(elem, winTitle);
            out->bounds = info.bounds;
            const AXError err = AXUIElementPerformAction(elem, kAXPressAction);
            CFRelease(elem);
            if (err == kAXErrorSuccess) {
                out->invokedByPattern = true;
                out->ok = true;
                return;
            }
            out->ok = info.bounds.isValid() && !info.bounds.isEmpty();
        },
        pumpEvents, errorOut);
    if (!done) return false;
    if (invokedByPatternOut) *invokedByPatternOut = out->invokedByPattern;
    if (outBounds) *outBounds = out->bounds;
    if (!out->ok && errorOut && !out->error.isEmpty()) *errorOut = out->error;
    return out->ok;
}

bool UiAutomation::getElementText(const QString& windowTitle,
                                  const QString& name,
                                  const QString& automationId,
                                  const QString& controlType,
                                  QString& outText,
                                  QRect* outBounds,
                                  QString* errorOut,
                                  const std::function<bool()>& pumpEvents) {
    struct Result {
        bool ok = false;
        QString text;
        QRect bounds;
        QString error;
    };
    auto out = std::make_shared<Result>();
    const bool done = runAxAsync(
        [windowTitle, name, automationId, controlType, out](const std::atomic<bool>& cancelled) {
            QString winTitle;
            AXUIElementRef elem = axFindElement(windowTitle, name, automationId, controlType, cancelled, &winTitle, &out->error);
            if (!elem) return;
            const UiElementInfo info = axExtractInfo(elem, winTitle);
            CFRelease(elem);
            out->bounds = info.bounds;
            out->text = !info.value.isEmpty() ? info.value : info.name;
            out->ok = true;
        },
        pumpEvents, errorOut);
    if (!done) return false;
    if (!out->ok) {
        if (errorOut && !out->error.isEmpty()) *errorOut = out->error;
        return false;
    }
    if (outBounds) *outBounds = out->bounds;
    outText = out->text;
    return true;
}

#else

UiElementInfo UiAutomation::inspectAt(QPoint, QString* errorOut, const std::function<bool()>&) {
    if (errorOut) *errorOut = QStringLiteral("UI Automation is supported on Windows and macOS");
    return {};
}

UiElementInfo UiAutomation::inspectAtCursor(QString* errorOut, const std::function<bool()>&) {
    return inspectAt(QPoint(), errorOut);
}

UiElementInfo UiAutomation::findElement(const QString&, const QString&, const QString&, const QString&, QString* errorOut, const std::function<bool()>&) {
    if (errorOut) *errorOut = QStringLiteral("UI Automation is supported on Windows and macOS");
    return {};
}

bool UiAutomation::invokeElement(const QString&, const QString&, const QString&, const QString&, bool* invokedByPatternOut, QRect*, QString* errorOut, const std::function<bool()>&) {
    if (invokedByPatternOut) *invokedByPatternOut = false;
    if (errorOut) *errorOut = QStringLiteral("UI Automation is supported on Windows and macOS");
    return false;
}

bool UiAutomation::getElementText(const QString&, const QString&, const QString&, const QString&, QString&, QRect*, QString* errorOut, const std::function<bool()>&) {
    if (errorOut) *errorOut = QStringLiteral("UI Automation is supported on Windows and macOS");
    return false;
}

#endif

} // namespace openamk
