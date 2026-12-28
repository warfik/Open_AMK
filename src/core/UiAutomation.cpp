#include "core/UiAutomation.hpp"

#include <QVector>
#include <algorithm>
#include <cmath>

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
#include <QQueue>
#endif

namespace openamk {

#if defined(Q_OS_WIN)
namespace {

using Microsoft::WRL::ComPtr;

struct CoInitGuard {
    bool initialized = false;
    CoInitGuard() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        initialized = (hr == S_OK || hr == S_FALSE);
    }
    ~CoInitGuard() {
        if (initialized) CoUninitialize();
    }
};

QString bstrToQString(BSTR b) {
    if (!b) return {};
    return QString::fromWCharArray(b, static_cast<qsizetype>(SysStringLen(b)));
}

QString controlTypeName(CONTROLTYPEID id) {
    switch (id) {
        case UIA_ButtonControlTypeId: return QStringLiteral("Button");
        case UIA_EditControlTypeId: return QStringLiteral("Edit");
        case UIA_TextControlTypeId: return QStringLiteral("Text");
        case UIA_CheckBoxControlTypeId: return QStringLiteral("CheckBox");
        case UIA_RadioButtonControlTypeId: return QStringLiteral("RadioButton");
        case UIA_ComboBoxControlTypeId: return QStringLiteral("ComboBox");
        case UIA_ListItemControlTypeId: return QStringLiteral("ListItem");
        case UIA_ListControlTypeId: return QStringLiteral("List");
        case UIA_MenuItemControlTypeId: return QStringLiteral("MenuItem");
        case UIA_TabItemControlTypeId: return QStringLiteral("TabItem");
        case UIA_HyperlinkControlTypeId: return QStringLiteral("Hyperlink");
        case UIA_WindowControlTypeId: return QStringLiteral("Window");
        case UIA_DocumentControlTypeId: return QStringLiteral("Document");
        case UIA_TreeItemControlTypeId: return QStringLiteral("TreeItem");
        case UIA_ToolBarControlTypeId: return QStringLiteral("ToolBar");
        case UIA_PaneControlTypeId: return QStringLiteral("Pane");
        case UIA_CustomControlTypeId: return QStringLiteral("Custom");
        default: return QString::number(static_cast<int>(id));
    }
}

CONTROLTYPEID controlTypeFromName(const QString& name) {
    const QString l = name.trimmed().toLower();
    if (l == QLatin1String("button")) return UIA_ButtonControlTypeId;
    if (l == QLatin1String("edit")) return UIA_EditControlTypeId;
    if (l == QLatin1String("text")) return UIA_TextControlTypeId;
    if (l == QLatin1String("checkbox")) return UIA_CheckBoxControlTypeId;
    if (l == QLatin1String("radiobutton")) return UIA_RadioButtonControlTypeId;
    if (l == QLatin1String("combobox")) return UIA_ComboBoxControlTypeId;
    if (l == QLatin1String("listitem")) return UIA_ListItemControlTypeId;
    if (l == QLatin1String("list")) return UIA_ListControlTypeId;
    if (l == QLatin1String("menuitem")) return UIA_MenuItemControlTypeId;
    if (l == QLatin1String("tabitem")) return UIA_TabItemControlTypeId;
    if (l == QLatin1String("hyperlink")) return UIA_HyperlinkControlTypeId;
    if (l == QLatin1String("window")) return UIA_WindowControlTypeId;
    if (l == QLatin1String("document")) return UIA_DocumentControlTypeId;
    if (l == QLatin1String("treeitem")) return UIA_TreeItemControlTypeId;
    if (l == QLatin1String("toolbar")) return UIA_ToolBarControlTypeId;
    if (l == QLatin1String("pane")) return UIA_PaneControlTypeId;
    if (l == QLatin1String("custom")) return UIA_CustomControlTypeId;
    return 0;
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
                                            QString* errorOut) {
    if (!uia) return nullptr;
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

    const QString idTrim = automationId.trimmed();
    const QString nameTrim = name.trimmed();
    const CONTROLTYPEID ctId = controlTypeFromName(controlType);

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

} // namespace

UiElementInfo UiAutomation::inspectAt(QPoint globalPoint, QString* errorOut) {
    CoInitGuard co;
    ComPtr<IUIAutomation> uia;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia))) || !uia) {
        if (errorOut) *errorOut = QStringLiteral("Failed to initialize Windows UI Automation");
        return {};
    }
    ComPtr<IUIAutomationElement> elem;
    const POINT pt{globalPoint.x(), globalPoint.y()};
    if (FAILED(uia->ElementFromPoint(pt, &elem)) || !elem) {
        if (errorOut) *errorOut = QStringLiteral("No UI element at cursor position");
        return {};
    }
    return extractInfo(uia.Get(), elem.Get());
}

UiElementInfo UiAutomation::inspectAtCursor(QString* errorOut) {
    POINT pt{};
    if (!GetCursorPos(&pt)) {
        if (errorOut) *errorOut = QStringLiteral("Failed to read cursor position");
        return {};
    }
    return inspectAt(QPoint(pt.x, pt.y), errorOut);
}

UiElementInfo UiAutomation::findElement(const QString& windowTitle,
                                        const QString& name,
                                        const QString& automationId,
                                        const QString& controlType,
                                        QString* errorOut) {
    CoInitGuard co;
    ComPtr<IUIAutomation> uia;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia))) || !uia) {
        if (errorOut) *errorOut = QStringLiteral("Failed to initialize Windows UI Automation");
        return {};
    }
    ComPtr<IUIAutomationElement> elem = findElementCom(uia.Get(), windowTitle, name, automationId, controlType, errorOut);
    if (!elem) return {};
    return extractInfo(uia.Get(), elem.Get());
}

bool UiAutomation::invokeElement(const QString& windowTitle,
                                 const QString& name,
                                 const QString& automationId,
                                 const QString& controlType,
                                 bool* invokedByPatternOut,
                                 QRect* outBounds,
                                 QString* errorOut) {
    if (invokedByPatternOut) *invokedByPatternOut = false;
    CoInitGuard co;
    ComPtr<IUIAutomation> uia;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia))) || !uia) {
        if (errorOut) *errorOut = QStringLiteral("Failed to initialize Windows UI Automation");
        return false;
    }
    ComPtr<IUIAutomationElement> elem = findElementCom(uia.Get(), windowTitle, name, automationId, controlType, errorOut);
    if (!elem) return false;
    const UiElementInfo info = extractInfo(uia.Get(), elem.Get());
    if (outBounds) *outBounds = info.bounds;

    ComPtr<IUIAutomationInvokePattern> invPat;
    if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invPat))) && invPat) {
        if (SUCCEEDED(invPat->Invoke())) {
            if (invokedByPatternOut) *invokedByPatternOut = true;
            return true;
        }
    }
    ComPtr<IUIAutomationTogglePattern> togPat;
    if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&togPat))) && togPat) {
        if (SUCCEEDED(togPat->Toggle())) {
            if (invokedByPatternOut) *invokedByPatternOut = true;
            return true;
        }
    }
    ComPtr<IUIAutomationSelectionItemPattern> selPat;
    if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&selPat))) && selPat) {
        if (SUCCEEDED(selPat->Select())) {
            if (invokedByPatternOut) *invokedByPatternOut = true;
            return true;
        }
    }
    return info.bounds.isValid() && !info.bounds.isEmpty();
}

bool UiAutomation::getElementText(const QString& windowTitle,
                                  const QString& name,
                                  const QString& automationId,
                                  const QString& controlType,
                                  QString& outText,
                                  QRect* outBounds,
                                  QString* errorOut) {
    CoInitGuard co;
    ComPtr<IUIAutomation> uia;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia))) || !uia) {
        if (errorOut) *errorOut = QStringLiteral("Failed to initialize Windows UI Automation");
        return false;
    }
    ComPtr<IUIAutomationElement> elem = findElementCom(uia.Get(), windowTitle, name, automationId, controlType, errorOut);
    if (!elem) return false;
    const UiElementInfo info = extractInfo(uia.Get(), elem.Get());
    if (outBounds) *outBounds = info.bounds;
    outText = !info.value.isEmpty() ? info.value : info.name;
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

QString axAttrString(AXUIElementRef elem, CFStringRef attr) {
    CFTypeRef val = nullptr;
    if (AXUIElementCopyAttributeValue(elem, attr, &val) != kAXErrorSuccess || !val) return {};
    const QString out = cfStringToQString(val);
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

UiElementInfo axExtractInfo(AXUIElementRef elem) {
    UiElementInfo info;
    if (!elem) return info;
    info.name = axAttrString(elem, kAXTitleAttribute);
    if (info.name.isEmpty()) info.name = axAttrString(elem, kAXDescriptionAttribute);
    info.automationId = axAttrString(elem, CFSTR("AXIdentifier"));
    info.controlType = axAttrString(elem, kAXRoleAttribute);
    info.value = axAttrString(elem, kAXValueAttribute);
    info.bounds = axBounds(elem);
    info.valid = true;
    return info;
}

AXUIElementRef axFindElement(const QString& windowTitle,
                             const QString& name,
                             const QString& automationId,
                             const QString& controlType,
                             QString* errorOut) {
    QVector<pid_t> pids;
    CFArrayRef winList = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    if (winList) {
        const CFIndex count = CFArrayGetCount(winList);
        for (CFIndex i = 0; i < count; ++i) {
            CFDictionaryRef dict = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(winList, i));
            if (!dict) continue;
            const QString owner = cfStringToQString(CFDictionaryGetValue(dict, kCGWindowOwnerName));
            const QString wname = cfStringToQString(CFDictionaryGetValue(dict, kCGWindowName));
            const QString combined = wname.isEmpty() ? owner : wname;
            if (!windowTitle.trimmed().isEmpty() &&
                !combined.contains(windowTitle.trimmed(), Qt::CaseInsensitive) &&
                !owner.contains(windowTitle.trimmed(), Qt::CaseInsensitive)) {
                continue;
            }
            CFNumberRef pidNum = static_cast<CFNumberRef>(CFDictionaryGetValue(dict, kCGWindowOwnerPID));
            pid_t pid = 0;
            if (pidNum && CFNumberGetValue(pidNum, kCFNumberIntType, &pid) && pid > 0 && !pids.contains(pid)) {
                pids.append(pid);
            }
        }
        CFRelease(winList);
    }
    const QString idTrim = automationId.trimmed();
    const QString nameTrim = name.trimmed();
    const QString ctTrim = controlType.trimmed();

    int visited = 0;
    constexpr int kMaxNodes = 2000;
    for (pid_t pid : pids) {
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        if (!app) continue;
        QQueue<AXUIElementRef> q;
        q.enqueue(app);
        while (!q.isEmpty() && visited < kMaxNodes) {
            AXUIElementRef cur = q.dequeue();
            ++visited;
            const UiElementInfo info = axExtractInfo(cur);
            bool match = true;
            if (!idTrim.isEmpty() && info.automationId.compare(idTrim, Qt::CaseInsensitive) != 0) match = false;
            if (match && !ctTrim.isEmpty() && !info.controlType.contains(ctTrim, Qt::CaseInsensitive)) match = false;
            if (match && !nameTrim.isEmpty() && !info.name.contains(nameTrim, Qt::CaseInsensitive)) match = false;
            if (match && (!idTrim.isEmpty() || !nameTrim.isEmpty() || !ctTrim.isEmpty())) {
                while (!q.isEmpty()) CFRelease(q.dequeue());
                return cur;
            }
            CFTypeRef children = nullptr;
            if (AXUIElementCopyAttributeValue(cur, kAXChildrenAttribute, &children) == kAXErrorSuccess && children) {
                if (CFGetTypeID(children) == CFArrayGetTypeID()) {
                    CFArrayRef arr = static_cast<CFArrayRef>(children);
                    const CFIndex n = CFArrayGetCount(arr);
                    for (CFIndex i = 0; i < n && visited + q.size() < kMaxNodes; ++i) {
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
    if (errorOut) *errorOut = QStringLiteral("UI element not found");
    return nullptr;
}

} // namespace

UiElementInfo UiAutomation::inspectAt(QPoint globalPoint, QString* errorOut) {
    AXUIElementRef sys = AXUIElementCreateSystemWide();
    if (!sys) {
        if (errorOut) *errorOut = QStringLiteral("macOS Accessibility unavailable");
        return {};
    }
    AXUIElementRef elem = nullptr;
    const AXError err = AXUIElementCopyElementAtPosition(sys, float(globalPoint.x()), float(globalPoint.y()), &elem);
    CFRelease(sys);
    if (err != kAXErrorSuccess || !elem) {
        if (errorOut) *errorOut = QStringLiteral("No UI element at cursor position (check Accessibility permission)");
        return {};
    }
    const UiElementInfo info = axExtractInfo(elem);
    CFRelease(elem);
    return info;
}

UiElementInfo UiAutomation::inspectAtCursor(QString* errorOut) {
    CGEventRef ev = CGEventCreate(nullptr);
    if (!ev) {
        if (errorOut) *errorOut = QStringLiteral("Failed to read cursor position");
        return {};
    }
    const CGPoint loc = CGEventGetLocation(ev);
    CFRelease(ev);
    return inspectAt(QPoint(int(std::lround(loc.x)), int(std::lround(loc.y))), errorOut);
}

UiElementInfo UiAutomation::findElement(const QString& windowTitle,
                                        const QString& name,
                                        const QString& automationId,
                                        const QString& controlType,
                                        QString* errorOut) {
    AXUIElementRef elem = axFindElement(windowTitle, name, automationId, controlType, errorOut);
    if (!elem) return {};
    const UiElementInfo info = axExtractInfo(elem);
    CFRelease(elem);
    return info;
}

bool UiAutomation::invokeElement(const QString& windowTitle,
                                 const QString& name,
                                 const QString& automationId,
                                 const QString& controlType,
                                 bool* invokedByPatternOut,
                                 QRect* outBounds,
                                 QString* errorOut) {
    if (invokedByPatternOut) *invokedByPatternOut = false;
    AXUIElementRef elem = axFindElement(windowTitle, name, automationId, controlType, errorOut);
    if (!elem) return false;
    const UiElementInfo info = axExtractInfo(elem);
    if (outBounds) *outBounds = info.bounds;
    const AXError err = AXUIElementPerformAction(elem, kAXPressAction);
    CFRelease(elem);
    if (err == kAXErrorSuccess) {
        if (invokedByPatternOut) *invokedByPatternOut = true;
        return true;
    }
    return info.bounds.isValid() && !info.bounds.isEmpty();
}

bool UiAutomation::getElementText(const QString& windowTitle,
                                  const QString& name,
                                  const QString& automationId,
                                  const QString& controlType,
                                  QString& outText,
                                  QRect* outBounds,
                                  QString* errorOut) {
    AXUIElementRef elem = axFindElement(windowTitle, name, automationId, controlType, errorOut);
    if (!elem) return false;
    const UiElementInfo info = axExtractInfo(elem);
    CFRelease(elem);
    if (outBounds) *outBounds = info.bounds;
    outText = !info.value.isEmpty() ? info.value : info.name;
    return true;
}

#else

UiElementInfo UiAutomation::inspectAt(QPoint, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("UI Automation is supported on Windows and macOS");
    return {};
}

UiElementInfo UiAutomation::inspectAtCursor(QString* errorOut) {
    return inspectAt(QPoint(), errorOut);
}

UiElementInfo UiAutomation::findElement(const QString&, const QString&, const QString&, const QString&, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("UI Automation is supported on Windows and macOS");
    return {};
}

bool UiAutomation::invokeElement(const QString&, const QString&, const QString&, const QString&, bool* invokedByPatternOut, QRect*, QString* errorOut) {
    if (invokedByPatternOut) *invokedByPatternOut = false;
    if (errorOut) *errorOut = QStringLiteral("UI Automation is supported on Windows and macOS");
    return false;
}

bool UiAutomation::getElementText(const QString&, const QString&, const QString&, const QString&, QString&, QRect*, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("UI Automation is supported on Windows and macOS");
    return false;
}

#endif

} // namespace openamk
