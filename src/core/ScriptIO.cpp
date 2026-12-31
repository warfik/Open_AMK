#include "core/ScriptIO.hpp"

#include <QFile>
#include <QSaveFile>
#include <QImageReader>
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace openamk {

namespace {

constexpr qint64 maxScriptBytes = 128 * 1024 * 1024;

bool isInteger(const QJsonValue& value) {
    return value.isDouble() && value.toDouble() == value.toInt();
}

struct ActionMeta {
    ActionType type;
    const char* name;
    ActionCategory cat;
};

constexpr ActionMeta kActionMeta[] = {
    {ActionType::MouseMove,           "MouseMove",           ActionCategory::Mouse},
    {ActionType::MouseMoveRelative,   "MouseMoveRelative",   ActionCategory::Mouse},
    {ActionType::MouseMoveRandom,     "MouseMoveRandom",     ActionCategory::Mouse},
    {ActionType::MouseClick,          "MouseClick",          ActionCategory::Mouse},
    {ActionType::MouseDoubleClick,    "MouseDoubleClick",    ActionCategory::Mouse},
    {ActionType::MouseDown,           "MouseDown",           ActionCategory::Mouse},
    {ActionType::MouseUp,             "MouseUp",             ActionCategory::Mouse},
    {ActionType::MouseScroll,         "MouseScroll",         ActionCategory::Mouse},
    {ActionType::MouseDrag,           "MouseDrag",           ActionCategory::Mouse},

    {ActionType::KeyPress,            "KeyPress",            ActionCategory::Keyboard},
    {ActionType::KeyDown,             "KeyDown",             ActionCategory::Keyboard},
    {ActionType::KeyUp,               "KeyUp",               ActionCategory::Keyboard},
    {ActionType::TypeText,            "TypeText",            ActionCategory::Keyboard},
    {ActionType::PasteText,           "PasteText",           ActionCategory::Keyboard},

    {ActionType::SearchPicture,       "SearchPicture",       ActionCategory::Picture},

    {ActionType::StringUppercase,     "StringUppercase",     ActionCategory::Text},
    {ActionType::StringLowercase,     "StringLowercase",     ActionCategory::Text},
    {ActionType::StringRandom,        "StringRandom",        ActionCategory::Text},
    {ActionType::StringReplace,       "StringReplace",       ActionCategory::Text},
    {ActionType::StringSubstring,     "StringSubstring",     ActionCategory::Text},
    {ActionType::StringLength,        "StringLength",        ActionCategory::Text},
    {ActionType::StringRegexMatch,    "StringRegexMatch",    ActionCategory::Text},

    {ActionType::IfVariableEquals,    "IfVariableEquals",    ActionCategory::ControlFlow},
    {ActionType::IfVariableNotEquals, "IfVariableNotEquals", ActionCategory::ControlFlow},
    {ActionType::IfVariableGreater,   "IfVariableGreater",   ActionCategory::ControlFlow},
    {ActionType::IfVariableLess,      "IfVariableLess",      ActionCategory::ControlFlow},
    {ActionType::IfFileExists,        "IfFileExists",        ActionCategory::ControlFlow},
    {ActionType::IfWindowExists,      "IfWindowExists",      ActionCategory::ControlFlow},
    {ActionType::IfPictureExists,     "IfPictureExists",     ActionCategory::ControlFlow},
    {ActionType::Else,                "Else",                ActionCategory::ControlFlow},
    {ActionType::EndIf,               "EndIf",               ActionCategory::ControlFlow},
    {ActionType::Switch,              "Switch",              ActionCategory::ControlFlow},
    {ActionType::Case,                "Case",                ActionCategory::ControlFlow},
    {ActionType::Default,             "Default",             ActionCategory::ControlFlow},
    {ActionType::EndSwitch,           "EndSwitch",           ActionCategory::ControlFlow},
    {ActionType::ForLoop,             "ForLoop",             ActionCategory::ControlFlow},
    {ActionType::EndFor,              "EndFor",              ActionCategory::ControlFlow},
    {ActionType::ExitLoop,            "ExitLoop",            ActionCategory::ControlFlow},
    {ActionType::ContinueLoop,        "ContinueLoop",        ActionCategory::ControlFlow},
    {ActionType::Label,               "Label",               ActionCategory::ControlFlow},
    {ActionType::Goto,                "Goto",                ActionCategory::ControlFlow},
    {ActionType::Comment,             "Comment",             ActionCategory::ControlFlow},

    {ActionType::SetVariable,         "SetVariable",         ActionCategory::Variables},
    {ActionType::AddVariable,         "AddVariable",         ActionCategory::Variables},
    {ActionType::SubVariable,         "SubVariable",         ActionCategory::Variables},
    {ActionType::MulVariable,         "MulVariable",         ActionCategory::Variables},
    {ActionType::DivVariable,         "DivVariable",         ActionCategory::Variables},
    {ActionType::RandomNumber,        "RandomNumber",        ActionCategory::Variables},
    {ActionType::RemoveVariable,      "RemoveVariable",      ActionCategory::Variables},

    {ActionType::SwitchToWindow,      "SwitchToWindow",      ActionCategory::Window},
    {ActionType::WaitForWindow,       "WaitForWindow",       ActionCategory::Window},
    {ActionType::CloseWindow,         "CloseWindow",         ActionCategory::Window},
    {ActionType::MinimizeWindow,      "MinimizeWindow",      ActionCategory::Window},
    {ActionType::MaximizeWindow,      "MaximizeWindow",      ActionCategory::Window},
    {ActionType::MoveResizeWindow,    "MoveResizeWindow",    ActionCategory::Window},

    {ActionType::OpenFileOrProgram,   "OpenFileOrProgram",   ActionCategory::File},
    {ActionType::OpenWebsite,         "OpenWebsite",         ActionCategory::File},
    {ActionType::CopyFile,            "CopyFile",            ActionCategory::File},
    {ActionType::DeleteFile,          "DeleteFile",          ActionCategory::File},
    {ActionType::WriteFile,           "WriteFile",           ActionCategory::File},
    {ActionType::ReadFileToVar,       "ReadFileToVar",       ActionCategory::File},
    {ActionType::FindFiles,           "FindFiles",           ActionCategory::File},

    {ActionType::Delay,               "Delay",               ActionCategory::System},
    {ActionType::MessageBox,          "MessageBox",          ActionCategory::System},
    {ActionType::Beep,                "Beep",                ActionCategory::System},
    {ActionType::RunCommand,          "RunCommand",          ActionCategory::System},
    {ActionType::SetClipboard,        "SetClipboard",        ActionCategory::System},
    {ActionType::GetClipboard,        "GetClipboard",        ActionCategory::System},
    {ActionType::StopScript,          "StopScript",          ActionCategory::System},

    {ActionType::MouseMoveSmooth,     "MouseMoveSmooth",     ActionCategory::Mouse},
    {ActionType::GetCursorPos,        "GetCursorPos",        ActionCategory::Mouse},
    {ActionType::GetPixelColor,       "GetPixelColor",       ActionCategory::Picture},
    {ActionType::SaveScreenshot,      "SaveScreenshot",      ActionCategory::Picture},
    {ActionType::SearchPixelColor,    "SearchPixelColor",    ActionCategory::Picture},

    {ActionType::IfStringContains,    "IfStringContains",    ActionCategory::ControlFlow},
    {ActionType::IfPixelColor,        "IfPixelColor",        ActionCategory::ControlFlow},
    {ActionType::WhileLoop,           "WhileLoop",           ActionCategory::ControlFlow},
    {ActionType::EndWhile,            "EndWhile",            ActionCategory::ControlFlow},

    {ActionType::EvalExpression,      "EvalExpression",      ActionCategory::Variables},
    {ActionType::ArraySplit,          "ArraySplit",          ActionCategory::Text},
    {ActionType::ArrayJoin,           "ArrayJoin",           ActionCategory::Text},
    {ActionType::ArrayGet,            "ArrayGet",            ActionCategory::Variables},
    {ActionType::ArraySet,            "ArraySet",            ActionCategory::Variables},
    {ActionType::JsonGet,             "JsonGet",             ActionCategory::Text},
    {ActionType::JsonSet,             "JsonSet",             ActionCategory::Text},
    {ActionType::CsvReadCell,         "CsvReadCell",         ActionCategory::File},
    {ActionType::CsvWriteCell,        "CsvWriteCell",        ActionCategory::File},
    {ActionType::CallScript,          "CallScript",          ActionCategory::System},

    {ActionType::Try,                 "Try",                 ActionCategory::ControlFlow},
    {ActionType::Catch,               "Catch",               ActionCategory::ControlFlow},
    {ActionType::EndTry,              "EndTry",              ActionCategory::ControlFlow},
    {ActionType::ReadScreenText,      "ReadScreenText",      ActionCategory::Picture},
    {ActionType::IfTextOnScreen,      "IfTextOnScreen",      ActionCategory::Picture},
    {ActionType::ClickText,           "ClickText",           ActionCategory::Picture},
    {ActionType::ClickUiElement,      "ClickUiElement",      ActionCategory::Window},
    {ActionType::GetUiElementText,    "GetUiElementText",    ActionCategory::Window},
    {ActionType::WaitUiElement,       "WaitUiElement",       ActionCategory::Window},
    {ActionType::HttpRequest,         "HttpRequest",         ActionCategory::System},
    {ActionType::SendNotification,    "SendNotification",    ActionCategory::System},
    {ActionType::ForEach,             "ForEach",             ActionCategory::ControlFlow},
    {ActionType::WaitForFile,         "WaitForFile",         ActionCategory::File},
    {ActionType::GetFileInfo,         "GetFileInfo",         ActionCategory::File},
    {ActionType::CsvReadColumn,       "CsvReadColumn",       ActionCategory::File},

#define AMK_ACTION(id, schema) {ActionType::id, #id, ActionCategory::System},
#include "core/DataActions.inc"
#undef AMK_ACTION
    {ActionType::PlayRecord,          "PlayRecord",          ActionCategory::PlayRecord},
};

QString eventTypeToString(RecordedEventType t) {
    switch (t) {
        case RecordedEventType::MouseMove:  return QStringLiteral("move");
        case RecordedEventType::MouseDown:  return QStringLiteral("mdown");
        case RecordedEventType::MouseUp:    return QStringLiteral("mup");
        case RecordedEventType::MouseWheel: return QStringLiteral("wheel");
        case RecordedEventType::KeyDown:    return QStringLiteral("kdown");
        case RecordedEventType::KeyUp:      return QStringLiteral("kup");
    }
    return QStringLiteral("move");
}

RecordedEventType eventTypeFromString(const QString& s) {
    if (s == QStringLiteral("mdown")) return RecordedEventType::MouseDown;
    if (s == QStringLiteral("mup"))   return RecordedEventType::MouseUp;
    if (s == QStringLiteral("wheel")) return RecordedEventType::MouseWheel;
    if (s == QStringLiteral("kdown")) return RecordedEventType::KeyDown;
    if (s == QStringLiteral("kup"))   return RecordedEventType::KeyUp;
    return RecordedEventType::MouseMove;
}

ActionCategory actionCategoryForDataAction(ActionType t) {
    if ((t >= ActionType::Array_Create && t <= ActionType::Array_Sort) ||
        t == ActionType::Array_Print ||
        (t >= ActionType::NamedData_Create && t <= ActionType::NamedData_FromJSON) ||
        t == ActionType::NamedData_Print ||
        (t >= ActionType::Database_Connect && t <= ActionType::Database_Close) ||
        (t >= ActionType::XLS_Open && t <= ActionType::XLS_SheetColumnCount) ||
        (t >= ActionType::DateTime && t <= ActionType::DayOfWeek) ||
        (t >= ActionType::TimeSpanDays && t <= ActionType::TimeSpanSeconds) ||
        t == ActionType::GetCurrentDateTime || t == ActionType::Tomorrow || t == ActionType::Yesterday ||
        (t >= ActionType::CreateRect && t <= ActionType::Rect_SetHeight) ||
        t == ActionType::GetRectInParent ||
        (t >= ActionType::BinData_FromText && t <= ActionType::BinData_ToHex) ||
        t == ActionType::CreateSolver || t == ActionType::Solve ||
        t == ActionType::Alias || t == ActionType::MD5) {
        return ActionCategory::Variables;
    }
    if ((t >= ActionType::String_Trim && t <= ActionType::String_Right) ||
        t == ActionType::CharToNumber || t == ActionType::NumberToChar ||
        t == ActionType::CompareString || t == ActionType::StringFormat ||
        t == ActionType::ReverseFindSubString || t == ActionType::StringGetChar ||
        t == ActionType::StringSetChar || t == ActionType::StringToNumber) {
        return ActionCategory::Text;
    }
    if (t == ActionType::IsFileExist || t == ActionType::GetFileSize ||
        t == ActionType::GetFileCreationTime || t == ActionType::GetFileLastModifyTime ||
        t == ActionType::SetFileCreationTime || t == ActionType::SetFileLastModifyTime ||
        t == ActionType::GetCurrentDirectory || t == ActionType::IsDir ||
        t == ActionType::CreateLog || t == ActionType::PlaySound ||
        t == ActionType::LoadImage || t == ActionType::SaveImage ||
        t == ActionType::HttpGet) {
        return ActionCategory::File;
    }
    if (t == ActionType::GetImageWidth || t == ActionType::GetImageHeight ||
        t == ActionType::CreateImage || t == ActionType::CopyImage || t == ActionType::GetSubImage ||
        t == ActionType::GetClipboardImage || t == ActionType::SetClipboardImage ||
        t == ActionType::CaptureWindow || t == ActionType::FindScreenImages ||
        t == ActionType::EnableScreenMonitor ||
        (t >= ActionType::GetLastBmpRegionX && t <= ActionType::GetLastBmpRegionHeight) ||
        t == ActionType::GetScreenWidth || t == ActionType::GetScreenHeight) {
        return ActionCategory::Picture;
    }
    if (t == ActionType::GetMousePositionX || t == ActionType::GetMousePositionY) {
        return ActionCategory::Mouse;
    }
    if ((t >= ActionType::CreateWindow && t <= ActionType::EndWindow) ||
        (t >= ActionType::SetWindowCommandHandler && t <= ActionType::GetDlgCtrlID) ||
        t == ActionType::EnableControl || t == ActionType::InvokeDefaultHandler ||
        t == ActionType::GetWindowTitle || t == ActionType::ListWindows ||
        t == ActionType::TaskKill || t == ActionType::SendMessage ||
        t == ActionType::WindowFromPoint || t == ActionType::MoveWindowToCenter ||
        (t >= ActionType::AlignLeft && t <= ActionType::AlignVMid) ||
        t == ActionType::GetClientWidth || t == ActionType::GetClientHeight) {
        return ActionCategory::Window;
    }
    return ActionCategory::System;
}

QString formatDataActionDescription(const char* actionName, const QVariantMap& params) {
    QStringList parts;
    static constexpr const char* kHighlightKeys[] = {
        "path", "url", "title", "sql", "dsn", "db", "book", "sheet",
        "name", "key", "form", "id", "proc", "object", "member",
        "equation", "format", "prompt", "message", "value"
    };
    for (const char* k : kHighlightKeys) {
        if (parts.size() >= 3) break;
        const QString key = QString::fromLatin1(k);
        if (!params.contains(key)) continue;
        QString v = params.value(key).toString().trimmed();
        if (v.isEmpty()) continue;
        if (v.size() > 40) v = v.left(37) + QStringLiteral("...");
        parts.append(QStringLiteral("%1=%2").arg(key, v));
    }
    const QString outVar = params.value(QStringLiteral("var")).toString().trimmed();
    QString base = QString::fromLatin1(actionName);
    if (!parts.isEmpty()) base += QStringLiteral(" (") + parts.join(QStringLiteral(", ")) + QLatin1Char(')');
    if (!outVar.isEmpty()) base += QStringLiteral(" -> ") + outVar;
    return base;
}

} // namespace

int PlayOptions::effectiveDurationSeconds() const {
    if (repeatSeconds > 0) return std::min(maxRepeatSeconds, repeatSeconds);
    if (repeatMinutes > 0) return std::min(maxRepeatSeconds, repeatMinutes * 60);
    return 0;
}

void PlayOptions::normalize() {
    speedPercent = std::clamp(speedPercent, 10, 1000);
    clickJitterPx = std::clamp(clickJitterPx, 0, 50);
    delayJitterPercent = std::clamp(delayJitterPercent, 0, 80);
    repeatCount = std::clamp(repeatCount, 0, maxRepeatCount);
    repeatMinutes = std::clamp(repeatMinutes, 0, 525600);
    repeatSeconds = std::clamp(repeatSeconds, 0, maxRepeatSeconds);
    repeatMode = std::clamp(repeatMode, 0, 2);
    repeatTimeUnit = std::clamp(repeatTimeUnit, 0, 2);
    repeatTimeValue = std::clamp(repeatTimeValue, 1, maxTimeValue(repeatTimeUnit));

    const int duration = effectiveDurationSeconds();
    if (repeatMode == 0) {
        repeatCount = 1;
        repeatSeconds = 0;
        repeatMinutes = 0;
    } else if (repeatMode == 1) {
        repeatSeconds = 0;
        repeatMinutes = 0;
    } else {
        repeatCount = 0;
        const int mult = (repeatTimeUnit == 2) ? 3600 : (repeatTimeUnit == 1 ? 60 : 1);
        const int uiSeconds = std::min(maxRepeatSeconds, repeatTimeValue * mult);
        const int effective = (duration > 0) ? duration : uiSeconds;
        if (effective != uiSeconds) {
            if (effective % 3600 == 0) {
                repeatTimeUnit = 2;
                repeatTimeValue = effective / 3600;
            } else if (effective % 60 == 0) {
                repeatTimeUnit = 1;
                repeatTimeValue = effective / 60;
            } else {
                repeatTimeUnit = 0;
                repeatTimeValue = effective;
            }
        }
        repeatSeconds = effective;
        repeatMinutes = (repeatTimeUnit == 0) ? 0 : (repeatSeconds / 60);
    }
}

QString actionTypeToString(ActionType type) {
    for (const auto& m : kActionMeta) {
        if (m.type == type) return QString::fromLatin1(m.name);
    }
    return QStringLiteral("Delay");
}

ActionType actionTypeFromString(const QString& name) {
    for (const auto& m : kActionMeta) {
        if (name.compare(QLatin1String(m.name), Qt::CaseInsensitive) == 0) {
            return m.type;
        }
    }
    return ActionType::Delay;
}

ActionCategory actionCategoryFor(ActionType type) {
    if (type >= ActionType::Array_Create && type < ActionType::PlayRecord) {
        return actionCategoryForDataAction(type);
    }
    for (const auto& m : kActionMeta) {
        if (m.type == type) return m.cat;
    }
    return ActionCategory::System;
}

QString Action::formatDescription() const {
    auto s = [this](const char* k, const QString& def = {}) {
        const QString key = QString::fromLatin1(k);
        return params.contains(key) ? params.value(key).toString() : def;
    };
    auto n = [this](const char* k, int def = 0) {
        const QString key = QString::fromLatin1(k);
        return params.contains(key) ? params.value(key).toInt() : def;
    };

    switch (type) {
        case ActionType::MouseMove:
            return QStringLiteral("Mouse Move to (%1, %2)").arg(s("x", "0"), s("y", "0"));
        case ActionType::MouseMoveRelative:
            return QStringLiteral("Mouse Move Relative (%1, %2)").arg(s("dx", "0"), s("dy", "0"));
        case ActionType::MouseMoveRandom:
            return QStringLiteral("Mouse Move Random [%1..%2, %3..%4]")
                .arg(s("x1", "0"), s("x2", "100"), s("y1", "0"), s("y2", "100"));
        case ActionType::MouseClick:
            return QStringLiteral("Mouse Click [%1] at (%2, %3)")
                .arg(s("button", "left"), s("x", "cursor"), s("y", "cursor"));
        case ActionType::MouseDoubleClick:
            return QStringLiteral("Mouse Double-Click [%1] at (%2, %3)")
                .arg(s("button", "left"), s("x", "cursor"), s("y", "cursor"));
        case ActionType::MouseDown:
            return QStringLiteral("Mouse Down [%1]").arg(s("button", "left"));
        case ActionType::MouseUp:
            return QStringLiteral("Mouse Up [%1]").arg(s("button", "left"));
        case ActionType::MouseScroll:
            return QStringLiteral("Mouse Scroll (%1)").arg(n("delta", -120));
        case ActionType::MouseDrag:
            if (params.value(QStringLiteral("relative")).toBool()) {
                return QStringLiteral("Mouse Relative Drag (%1, %2)")
                    .arg(params.contains(QStringLiteral("dx")) ? s("dx", "0") : s("x2", "0"),
                         params.contains(QStringLiteral("dy")) ? s("dy", "0") : s("y2", "0"));
            }
            return QStringLiteral("Mouse Drag (%1,%2) -> (%3,%4)")
                .arg(s("x1", "0"), s("y1", "0"), s("x2", "0"), s("y2", "0"));

        case ActionType::KeyPress: {
            QStringList parts;
            if (params.value("ctrl").toBool()) parts << QStringLiteral("Ctrl");
            if (params.value("alt").toBool()) parts << QStringLiteral("Alt");
            if (params.value("shift").toBool()) parts << QStringLiteral("Shift");
            parts << s("key", "Enter");
            return QStringLiteral("Key Press [%1]").arg(parts.join(QLatin1Char('+')));
        }
        case ActionType::KeyDown:
            return QStringLiteral("Key Down [%1]").arg(s("key", "Shift"));
        case ActionType::KeyUp:
            return QStringLiteral("Key Up [%1]").arg(s("key", "Shift"));
        case ActionType::TypeText:
            return QStringLiteral("Type Text: \"%1\"").arg(s("text"));
        case ActionType::PasteText:
            return QStringLiteral("Paste Text: \"%1\"").arg(s("text"));

        case ActionType::SearchPicture: {
            QString details = params.value("clickOnFound",true).toBool() ? "click" :
                (params.value("moveOnFound").toBool() || n("trackMs")>0 ? "move" : "locate");
            if (n("trackMs")>0) details += QStringLiteral(", follow %1ms").arg(n("trackMs"));
            if (params.value("rotation360").toBool()) details += QStringLiteral(", 360°");
            if (params.value("onlyMoving").toBool()) details += QStringLiteral(", moving");
            if (s("neighborMode")=="required" || s("neighborMode")=="excluded")
                details += QStringLiteral(", marker %1 within %2px").arg(s("neighborMode")).arg(n("neighborRadius",40));
            return QStringLiteral("Smart Click [%1] sim>=%2% timeout=%3ms [%4]")
                .arg(s("imageId", "none"))
                .arg(params.value("similarity", 90).toInt())
                .arg(n("timeoutMs", 3000))
                .arg(details);
        }

        case ActionType::StringUppercase:
            return QStringLiteral("Uppercase(%1) -> %2").arg(s("value"), s("var"));
        case ActionType::StringLowercase:
            return QStringLiteral("Lowercase(%1) -> %2").arg(s("value"), s("var"));
        case ActionType::StringRandom:
            return QStringLiteral("RandomString(len=%1) -> %2").arg(n("length", 8)).arg(s("var"));
        case ActionType::StringReplace:
            return QStringLiteral("Replace(\"%1\", \"%2\" -> \"%3\") -> %4")
                .arg(s("value"), s("search"), s("replace"), s("var"));
        case ActionType::StringSubstring:
            return QStringLiteral("Substring(\"%1\", %2, %3) -> %4")
                .arg(s("value")).arg(n("start", 0)).arg(n("length", 4)).arg(s("var"));
        case ActionType::StringLength:
            return QStringLiteral("Length(\"%1\") -> %2").arg(s("value"), s("var"));
        case ActionType::StringRegexMatch:
            return QStringLiteral("Match /%1/ group %2 -> %3").arg(s("pattern"), s("group", "0"), s("var"));

        case ActionType::IfVariableEquals:
            return QStringLiteral("IF %1 == %2").arg(s("var"), s("value"));
        case ActionType::IfVariableNotEquals:
            return QStringLiteral("IF %1 != %2").arg(s("var"), s("value"));
        case ActionType::IfVariableGreater:
            return QStringLiteral("IF %1 > %2").arg(s("var"), s("value"));
        case ActionType::IfVariableLess:
            return QStringLiteral("IF %1 < %2").arg(s("var"), s("value"));
        case ActionType::IfFileExists:
            return QStringLiteral("IF File Exists \"%1\"").arg(s("path"));
        case ActionType::IfWindowExists:
            return QStringLiteral("IF Window Exists \"%1\"").arg(s("title"));
        case ActionType::IfPictureExists:
            return QStringLiteral("IF Picture Exists [%1]").arg(s("imageId", "none"));
        case ActionType::Else:
            return QStringLiteral("ELSE");
        case ActionType::EndIf:
            return QStringLiteral("END IF");
        case ActionType::Switch:
            return QStringLiteral("SWITCH %1").arg(s("value"));
        case ActionType::Case:
            return QStringLiteral("CASE %1").arg(s("value"));
        case ActionType::Default:
            return QStringLiteral("DEFAULT");
        case ActionType::EndSwitch:
            return QStringLiteral("END SWITCH");
        case ActionType::ForEach:
            return QStringLiteral("FOR EACH %1 IN %2").arg(s("var", "item"), s("name", "files"));
        case ActionType::WaitForFile:
            return QStringLiteral("WAIT %1 %2 (%3 ms)").arg(
                params.value("disappear").toBool() ? QStringLiteral("REMOVED") : QStringLiteral("FILE"),
                s("path"), s("timeoutMs", "10000"));
        case ActionType::GetFileInfo:
            return QStringLiteral("%1 = %2(%3)").arg(s("var", "fileName"), s("property", "name"), s("path"));
        case ActionType::CsvReadColumn:
            return QStringLiteral("CSV %1 [%2] → %3").arg(s("path"), s("col", "0"), s("name", "items"));
        case ActionType::ForLoop:
            if (s("loopMode") == "time")
                return QStringLiteral("FOR %1 ms (%2 = %3 STEP %4)").arg(s("durationMs"), s("var", "i"),
                                                                        s("start", "1"), s("step", "1"));
            return QStringLiteral("FOR %1 = %2 TO %3").arg(s("var", "i"), s("start", "1"), s("end", "5"));
        case ActionType::EndFor:
            return QStringLiteral("END FOR");
        case ActionType::ExitLoop:
            return QStringLiteral("EXIT LOOP");
        case ActionType::ContinueLoop:
            return QStringLiteral("CONTINUE LOOP");
        case ActionType::Label:
            return QStringLiteral("LABEL: %1").arg(s("name"));
        case ActionType::Goto:
            return QStringLiteral("GOTO: %1").arg(s("name"));
        case ActionType::Comment:
            return QStringLiteral("// %1").arg(comment.isEmpty() ? s("text") : comment);

        case ActionType::SetVariable:
            return QStringLiteral("SET %1 = %2").arg(s("var"), s("value"));
        case ActionType::AddVariable:
            return QStringLiteral("ADD %1 += %2").arg(s("var"), s("value", "1"));
        case ActionType::SubVariable:
            return QStringLiteral("SUB %1 -= %2").arg(s("var"), s("value", "1"));
        case ActionType::MulVariable:
            return QStringLiteral("MUL %1 *= %2").arg(s("var"), s("value", "2"));
        case ActionType::DivVariable:
            return QStringLiteral("DIV %1 /= %2").arg(s("var"), s("value", "2"));
        case ActionType::RandomNumber:
            return QStringLiteral("RANDOM [%1..%2] -> %3").arg(s("min", "0"), s("max", "100"), s("var"));
        case ActionType::RemoveVariable:
            return QStringLiteral("REMOVE VAR %1").arg(s("var"));

        case ActionType::SwitchToWindow:
            return QStringLiteral("Switch to Window \"%1\"").arg(s("title"));
        case ActionType::WaitForWindow:
            return QStringLiteral("Wait for Window \"%1\" (%2ms)").arg(s("title")).arg(n("timeoutMs", 5000));
        case ActionType::CloseWindow:
            return QStringLiteral("Close Window \"%1\"").arg(s("title"));
        case ActionType::MinimizeWindow:
            return QStringLiteral("Minimize Window \"%1\"").arg(s("title"));
        case ActionType::MaximizeWindow:
            return QStringLiteral("Maximize Window \"%1\"").arg(s("title"));
        case ActionType::MoveResizeWindow:
            return QStringLiteral("Move/Resize \"%1\" -> (%2,%3 %4x%5)")
                .arg(s("title")).arg(n("x")).arg(n("y")).arg(n("w", 800)).arg(n("h", 600));

        case ActionType::OpenFileOrProgram:
            return QStringLiteral("Open File/Program \"%1\"").arg(s("path"));
        case ActionType::OpenWebsite:
            return QStringLiteral("Open Website \"%1\"").arg(s("url"));
        case ActionType::CopyFile:
            return QStringLiteral("Copy File \"%1\" -> \"%2\"").arg(s("src"), s("dst"));
        case ActionType::DeleteFile:
            return QStringLiteral("Delete File \"%1\"").arg(s("path"));
        case ActionType::WriteFile:
            return QStringLiteral("Write File \"%1\"").arg(s("path"));
        case ActionType::ReadFileToVar:
            return QStringLiteral("Read File \"%1\" -> %2").arg(s("path"), s("var"));
        case ActionType::FindFiles:
            return QStringLiteral("Find files in \"%1\" mask %2 -> %3[]").arg(s("path"), s("mask", "*"), s("name"));

        case ActionType::Delay:
            return QStringLiteral("Delay %1 ms").arg(n("ms", delayMs));
        case ActionType::MessageBox:
            return QStringLiteral("Message Box: \"%1\"").arg(s("text"));
        case ActionType::Beep:
            return QStringLiteral("Beep");
        case ActionType::RunCommand:
            return QStringLiteral("Run Command: \"%1\"").arg(s("command"));
        case ActionType::SetClipboard:
            return QStringLiteral("Set Clipboard: \"%1\"").arg(s("text"));
        case ActionType::GetClipboard:
            return QStringLiteral("Get Clipboard -> %1").arg(s("var"));
        case ActionType::StopScript:
            return QStringLiteral("STOP SCRIPT");

        case ActionType::MouseMoveSmooth:
            return QStringLiteral("Mouse Smooth Move to (%1, %2) in %3ms")
                .arg(s("x", "0"), s("y", "0"), s("durationMs", "250"));
        case ActionType::GetCursorPos:
            return QStringLiteral("Get Cursor Pos -> (%1, %2)").arg(s("varX", "cx"), s("varY", "cy"));
        case ActionType::GetPixelColor:
            return QStringLiteral("Get Pixel Color (%1, %2) -> %3").arg(s("x", "0"), s("y", "0"), s("var"));
        case ActionType::SaveScreenshot:
            if (params.value("useRegion").toBool())
                return QStringLiteral("Screenshot (%1, %2, %3 × %4) -> %5").arg(s("x"), s("y"), s("w"), s("h"), s("path"));
            return QStringLiteral("Screenshot (all screens) -> %1").arg(s("path"));
        case ActionType::SearchPixelColor:
            return QStringLiteral("Search Pixel %1 (±%2)")
                .arg(s("color", "#FF0000")).arg(n("colorTolerance", 10));

        case ActionType::IfStringContains:
            return QStringLiteral("IF \"%1\" %2 \"%3\"")
                .arg(s("value"), params.value("useRegex").toBool() ? QStringLiteral("~=") : QStringLiteral("contains"), s("search"));
        case ActionType::IfPixelColor:
            return QStringLiteral("IF Pixel (%1, %2) == %3 (±%4)")
                .arg(s("x", "0"), s("y", "0"), s("color", "#FF0000")).arg(n("colorTolerance", 10));
        case ActionType::WhileLoop:
            return QStringLiteral("WHILE %1 %2 %3").arg(s("var"), s("op", "=="), s("value"));
        case ActionType::EndWhile:
            return QStringLiteral("END WHILE");

        case ActionType::EvalExpression:
            return QStringLiteral("EVAL %1 = %2").arg(s("var"), s("expr"));
        case ActionType::ArraySplit:
            return QStringLiteral("ARRAY SPLIT \"%1\" by \"%2\" -> %3[]").arg(s("value"), s("delimiter", ","), s("name"));
        case ActionType::ArrayJoin:
            return QStringLiteral("ARRAY JOIN %1[] by \"%2\" -> %3").arg(s("name"), s("delimiter", ","), s("var"));
        case ActionType::ArrayGet:
            return QStringLiteral("ARRAY GET %1[%2] -> %3").arg(s("name"), s("index", "0"), s("var"));
        case ActionType::ArraySet:
            return QStringLiteral("ARRAY SET %1[%2] = %3").arg(s("name"), s("index", "-1"), s("value"));
        case ActionType::JsonGet:
            return QStringLiteral("JSON GET %1 -> %2").arg(s("path"), s("var"));
        case ActionType::JsonSet:
            return QStringLiteral("JSON SET %1[%2] = %3").arg(s("var"), s("path"), s("value"));
        case ActionType::CsvReadCell:
            return QStringLiteral("CSV READ \"%1\" [%2,%3] -> %4").arg(s("path"), s("row", "0"), s("col", "0"), s("var"));
        case ActionType::CsvWriteCell:
            return QStringLiteral("CSV WRITE \"%1\" [%2,%3] = \"%4\"").arg(s("path"), s("row", "0"), s("col", "0"), s("value"));
        case ActionType::CallScript:
            return QStringLiteral("CALL SCRIPT \"%1\"").arg(s("path"));

        case ActionType::Try:
            return QStringLiteral("TRY");
        case ActionType::Catch:
            return QStringLiteral("CATCH -> %1").arg(s("var", "lastError"));
        case ActionType::EndTry:
            return QStringLiteral("END TRY");
        case ActionType::ReadScreenText:
            return QStringLiteral("Read Screen Text -> %1").arg(s("var", "ocrText"));
        case ActionType::IfTextOnScreen:
            return QStringLiteral("IF Text On Screen \"%1\"").arg(s("search"));
        case ActionType::ClickText:
            return QStringLiteral("Click Text \"%1\"").arg(s("search"));
        case ActionType::ClickUiElement:
            return QStringLiteral("Click UI Element \"%1\"").arg(s("name").isEmpty() ? s("automationId") : s("name"));
        case ActionType::GetUiElementText:
            return QStringLiteral("Get UI Element Text \"%1\" -> %2")
                .arg(s("name").isEmpty() ? s("automationId") : s("name"), s("var", "uiText"));
        case ActionType::WaitUiElement:
            return QStringLiteral("Wait UI Element \"%1\"").arg(s("name").isEmpty() ? s("automationId") : s("name"));
        case ActionType::HttpRequest:
            return QStringLiteral("HTTP %1 %2 -> %3").arg(s("method", "GET"), s("url"), s("var", "httpBody"));
        case ActionType::SendNotification:
            return QStringLiteral("Notify [%1] \"%2\"").arg(s("channel", "system"), s("title", "OpenAMK"));

#define AMK_ACTION(id, schema) case ActionType::id: return formatDataActionDescription(#id, params);
#include "core/DataActions.inc"
#undef AMK_ACTION
        case ActionType::PlayRecord:
            return QStringLiteral("Play Record (%1 events, %2, %3%)")
                .arg(recordedEvents.size())
                .arg(s("mode", "fixed"))
                .arg(n("speedPercent", 100));
    }
    return actionTypeToString(type);
}

QByteArray ScriptIO::serializeToJson(const Script& script) {
    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("openamk"));
    root.insert(QStringLiteral("version"), script.version);
    root.insert(QStringLiteral("name"), script.name);

    QJsonArray actionsArr;
    for (const auto& act : script.actions) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), act.id);
        obj.insert(QStringLiteral("type"), actionTypeToString(act.type));
        obj.insert(QStringLiteral("enabled"), act.enabled);
        obj.insert(QStringLiteral("breakpoint"), act.breakpoint);
        obj.insert(QStringLiteral("delayMs"), act.delayMs);
        if (act.retryCount > 0) {
            obj.insert(QStringLiteral("retryCount"), act.retryCount);
            obj.insert(QStringLiteral("retryDelayMs"), act.retryDelayMs);
        }
        if (!act.comment.isEmpty()) {
            obj.insert(QStringLiteral("comment"), act.comment);
        }
        obj.insert(QStringLiteral("params"), QJsonObject::fromVariantMap(act.params));

        if (!act.recordedEvents.isEmpty()) {
            QJsonArray evArr;
            for (const auto& ev : act.recordedEvents) {
                QJsonObject eo;
                eo.insert(QStringLiteral("t"), eventTypeToString(ev.type));
                eo.insert(QStringLiteral("x"), ev.x);
                eo.insert(QStringLiteral("y"), ev.y);
                eo.insert(QStringLiteral("b"), mouseButtonToString(ev.button));
                if (ev.wheelDelta != 0) eo.insert(QStringLiteral("w"), ev.wheelDelta);
                if (ev.keyCode != 0) eo.insert(QStringLiteral("kc"), ev.keyCode);
                if (!ev.keyName.isEmpty()) eo.insert(QStringLiteral("kn"), ev.keyName);
                eo.insert(QStringLiteral("d"), static_cast<qint64>(ev.delayMs));
                evArr.append(eo);
            }
            obj.insert(QStringLiteral("events"), evArr);
        }
        actionsArr.append(obj);
    }
    root.insert(QStringLiteral("actions"), actionsArr);

    QJsonObject imgObj;
    for (auto it = script.embeddedImages.constBegin(); it != script.embeddedImages.constEnd(); ++it) {
        imgObj.insert(it.key(), QString::fromLatin1(it.value().toBase64()));
    }
    root.insert(QStringLiteral("images"), imgObj);

    if (script.hasPlayOptions) {
        const auto& po = script.playOptions;
        QJsonObject poObj;
        poObj.insert(QStringLiteral("repeatMode"), po.repeatMode);
        poObj.insert(QStringLiteral("repeatCount"), po.repeatCount);
        poObj.insert(QStringLiteral("repeatMinutes"), po.repeatMinutes);
        poObj.insert(QStringLiteral("repeatSeconds"), po.repeatSeconds);
        poObj.insert(QStringLiteral("repeatTimeValue"), po.repeatTimeValue);
        poObj.insert(QStringLiteral("repeatTimeUnit"), po.repeatTimeUnit);
        poObj.insert(QStringLiteral("speedPercent"), po.speedPercent);
        poObj.insert(QStringLiteral("backgroundMode"), po.backgroundMode);
        poObj.insert(QStringLiteral("stopOnError"), po.stopOnError);
        poObj.insert(QStringLiteral("returnFocus"), po.returnFocus);
        poObj.insert(QStringLiteral("shutdownAfter"), po.shutdownAfter);
        poObj.insert(QStringLiteral("humanizeMouse"), po.humanizeMouse);
        poObj.insert(QStringLiteral("clickJitterPx"), po.clickJitterPx);
        poObj.insert(QStringLiteral("delayJitterPercent"), po.delayJitterPercent);
        root.insert(QStringLiteral("playOptions"), poObj);
    }

    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool ScriptIO::deserializeFromJson(const QByteArray& jsonBytes, Script& outScript, QString* errorOut) {
    const auto fail = [&](const QString& msg) {
        if (errorOut) *errorOut = msg;
        return false;
    };
    if (jsonBytes.size() > maxScriptBytes) return fail(QStringLiteral("Script exceeds 128 MB."));
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid JSON: %1").arg(err.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    if (root.value("format") != "openamk" || root.value("version").toInt() != 1)
        return fail(QStringLiteral("Expected an OpenAMK version 1 script."));
    if (!root.value("actions").isArray() || (root.contains("images") && !root.value("images").isObject()) ||
        (root.contains("name") && !root.value("name").isString()) ||
        (root.contains("playOptions") && !root.value("playOptions").isObject()))
        return fail(QStringLiteral("Invalid OpenAMK document structure."));
    Script result;
    result.version = root.value(QStringLiteral("version")).toInt(1);
    result.name = root.value(QStringLiteral("name")).toString(QStringLiteral("Untitled"));

    const QJsonArray actionsArr = root.value(QStringLiteral("actions")).toArray();
    for (const auto& val : actionsArr) {
        const int row = int(result.actions.size()) + 1;
        const QJsonObject obj = val.toObject();
        if (!val.isObject() ||
            (obj.contains("id") && !obj.value("id").isString()) ||
            (obj.contains("enabled") && !obj.value("enabled").isBool()) ||
            (obj.contains("breakpoint") && !obj.value("breakpoint").isBool()) ||
            (obj.contains("delayMs") && obj.value("delayMs").toInt(-1) < 0) ||
            (obj.contains("retryCount") && (!isInteger(obj.value("retryCount")) || obj.value("retryCount").toInt(-1) < 0 || obj.value("retryCount").toInt(-1) > 100)) ||
            (obj.contains("retryDelayMs") && (!isInteger(obj.value("retryDelayMs")) || obj.value("retryDelayMs").toInt(-1) < 0 || obj.value("retryDelayMs").toInt(-1) > 3600000)) ||
            (obj.contains("comment") && !obj.value("comment").isString()) ||
            (obj.contains("params") && !obj.value("params").isObject()) ||
            (obj.contains("events") && !obj.value("events").isArray()))
            return fail(QStringLiteral("Invalid action at step %1.").arg(row));
        const auto parameters=obj.value("params").toObject();
        for (auto it=parameters.begin();it!=parameters.end();++it) {
            const auto value=it.value();
            if(it.key()=="variants" && value.isArray() && value.toArray().size()<=9) {
                for(const auto item:value.toArray()) {
                    auto variant=item.toObject();
                    int score=variant.value("similarity").toInt();
                    auto bytes=QByteArray::fromBase64(variant.value("png").toString().toLatin1());
                    if(score<1 || score>100 || QImage::fromData(bytes,"PNG").isNull())
                        return fail(QStringLiteral("Invalid image variant at step %1").arg(row));
                }
                continue;
            }
            if (!value.isBool() && !value.isDouble() && !value.isString())
                return fail(QStringLiteral("Invalid parameter at step %1.").arg(row));
        }
        Action act;
        const QString id = obj.value(QStringLiteral("id")).toString();
        if (!id.isEmpty()) act.id = id;
        const QString typeName = obj.value("type").toString();
        act.type = actionTypeFromString(typeName);
        if (typeName.compare(actionTypeToString(act.type), Qt::CaseInsensitive) != 0)
            return fail(QStringLiteral("Unknown action '%1' at step %2.").arg(typeName).arg(row));
        act.enabled = obj.value(QStringLiteral("enabled")).toBool(true);
        act.breakpoint = obj.value(QStringLiteral("breakpoint")).toBool(false);
        act.delayMs = obj.value(QStringLiteral("delayMs")).toInt(act.delayMs);
        act.retryCount = obj.value(QStringLiteral("retryCount")).toInt(0);
        act.retryDelayMs = obj.value(QStringLiteral("retryDelayMs")).toInt(500);
        act.comment = obj.value(QStringLiteral("comment")).toString();
        act.params = obj.value(QStringLiteral("params")).toObject().toVariantMap();

        const QJsonArray evArr = obj.value(QStringLiteral("events")).toArray();
        act.recordedEvents.reserve(evArr.size());
        for (const auto& evVal : evArr) {
            const QJsonObject eo = evVal.toObject();
            RecordedEvent ev;
            ev.type = eventTypeFromString(eo.value(QStringLiteral("t")).toString());
            const bool keyboard = ev.type == RecordedEventType::KeyDown || ev.type == RecordedEventType::KeyUp;
            const QString button = eo.value("b").toString();
            if (act.type != ActionType::PlayRecord || eo.value("t") != eventTypeToString(ev.type) ||
                (!keyboard && (!isInteger(eo.value("x")) || !isInteger(eo.value("y")))) ||
                (keyboard && eo.value("kn").toString().trimmed().isEmpty()) ||
                (eo.contains("b") && mouseButtonToString(mouseButtonFromString(button)) != button) ||
                (eo.contains("w") && !isInteger(eo.value("w"))) ||
                (eo.contains("kc") && !isInteger(eo.value("kc"))) ||
                (eo.contains("d") && eo.value("d").toInteger(-1) < 0))
                return fail(QStringLiteral("Invalid event %1 at step %2.").arg(act.recordedEvents.size() + 1).arg(row));
            ev.x = eo.value(QStringLiteral("x")).toInt();
            ev.y = eo.value(QStringLiteral("y")).toInt();
            ev.button = mouseButtonFromString(eo.value(QStringLiteral("b")).toString());
            ev.wheelDelta = eo.value(QStringLiteral("w")).toInt();
            ev.keyCode = eo.value(QStringLiteral("kc")).toInt();
            ev.keyName = eo.value(QStringLiteral("kn")).toString();
            ev.delayMs = eo.value(QStringLiteral("d")).toInteger();
            act.recordedEvents.append(ev);
        }
        result.actions.append(act);
    }

    const QJsonObject imgObj = root.value(QStringLiteral("images")).toObject();
    for (auto it = imgObj.constBegin(); it != imgObj.constEnd(); ++it) {
        QByteArray bytes = QByteArray::fromBase64(it.value().toString().toLatin1(),
                                                QByteArray::AbortOnBase64DecodingErrors);
        QBuffer source(&bytes);
        source.open(QIODevice::ReadOnly);
        QImageReader reader(&source, "png");
        reader.setAutoDetectImageFormat(false);
        if (it.key().isEmpty() || bytes.isEmpty() || !reader.canRead() || reader.size().isEmpty())
            return fail(QStringLiteral("Invalid PNG template '%1'.").arg(it.key()));
        result.embeddedImages.insert(it.key(), bytes);
    }

    if (root.contains(QStringLiteral("playOptions"))) {
        const QJsonObject poObj = root.value(QStringLiteral("playOptions")).toObject();
        PlayOptions po;
        auto checkInt = [&](const char* key, int lo, int hi, int def, int& dst) -> bool {
            const QString k = QString::fromLatin1(key);
            if (!poObj.contains(k)) { dst = def; return true; }
            if (!isInteger(poObj.value(k))) return false;
            const int v = poObj.value(k).toInt();
            if (v < lo || v > hi) return false;
            dst = v;
            return true;
        };
        auto checkBool = [&](const char* key, bool def, bool& dst) -> bool {
            const QString k = QString::fromLatin1(key);
            if (!poObj.contains(k)) { dst = def; return true; }
            if (!poObj.value(k).isBool()) return false;
            dst = poObj.value(k).toBool();
            return true;
        };
        if (!checkInt("repeatCount", 0, PlayOptions::maxRepeatCount, 1, po.repeatCount) ||
            !checkInt("repeatMinutes", 0, 525600, 0, po.repeatMinutes) ||
            !checkInt("repeatSeconds", 0, PlayOptions::maxRepeatSeconds, 0, po.repeatSeconds) ||
            !checkInt("speedPercent", 10, 1000, 100, po.speedPercent) ||
            !checkBool("backgroundMode", false, po.backgroundMode) ||
            !checkBool("stopOnError", true, po.stopOnError) ||
            !checkBool("returnFocus", true, po.returnFocus) ||
            !checkBool("shutdownAfter", false, po.shutdownAfter) ||
            !checkBool("humanizeMouse", false, po.humanizeMouse) ||
            !checkInt("clickJitterPx", 0, 50, 0, po.clickJitterPx) ||
            !checkInt("delayJitterPercent", 0, 80, 0, po.delayJitterPercent)) {
            return fail(QStringLiteral("Invalid playOptions in OpenAMK script."));
        }
        constexpr int maxDuration = PlayOptions::maxRepeatSeconds;
        const int duration = po.repeatSeconds > 0 ? po.repeatSeconds : std::min(maxDuration, po.repeatMinutes * 60);
        const int inferredMode = duration > 0 ? 2 : (po.repeatCount != 1 ? 1 : 0);
        int inferredUnit = 1;
        int inferredVal = 1;
        if (duration > 0) {
            if (duration % 3600 == 0) { inferredUnit = 2; inferredVal = duration / 3600; }
            else if (duration % 60 == 0) { inferredUnit = 1; inferredVal = duration / 60; }
            else { inferredUnit = 0; inferredVal = duration; }
        }
        if (!checkInt("repeatMode", 0, 2, inferredMode, po.repeatMode) ||
            !checkInt("repeatTimeUnit", 0, 2, inferredUnit, po.repeatTimeUnit) ||
            !checkInt("repeatTimeValue", 1, po.repeatTimeUnit == 0 ? maxDuration : 99999, inferredVal, po.repeatTimeValue)) {
            return fail(QStringLiteral("Invalid repeat mode or time unit in playOptions."));
        }
        po.normalize();
        result.hasPlayOptions = true;
        result.playOptions = po;
    }

    outScript = std::move(result);
    return true;
}

bool ScriptIO::saveToFile(const QString& path, const Script& script, QString* errorOut) {
    if (path.endsWith(".amk",Qt::CaseInsensitive)) return writeLegacy(path,script,errorOut);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    const QByteArray bytes = serializeToJson(script);
    if (bytes.size() > maxScriptBytes) {
        if (errorOut) *errorOut = QStringLiteral("Script exceeds 128 MB.");
        return false;
    }
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    return true;
}

bool ScriptIO::loadFromFile(const QString& path, Script& outScript, QString* errorOut) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    if (file.size() > maxScriptBytes) {
        if (errorOut) *errorOut = QStringLiteral("Script exceeds 128 MB.");
        return false;
    }
    const auto bytes=file.read(maxScriptBytes+1);
    if (path.endsWith(".amk",Qt::CaseInsensitive)) return readLegacy(bytes,outScript,errorOut);
    return deserializeFromJson(bytes,outScript,errorOut);
}

int ScriptIO::renameVariable(Script& script, const QString& oldName, const QString& newName) {
    if (oldName.isEmpty() || newName.isEmpty() || oldName == newName) {
        return 0;
    }
    int count = 0;
    const QString tokenDollarOld = QStringLiteral("${%1}").arg(oldName);
    const QString tokenDollarNew = QStringLiteral("${%1}").arg(newName);
    const QString tokenPctOld = QStringLiteral("%%1%").arg(oldName);
    const QString tokenPctNew = QStringLiteral("%%1%").arg(newName);

    for (auto& act : script.actions) {
        for (auto it = act.params.begin(); it != act.params.end(); ++it) {
            if (it.value().typeId() != QMetaType::QString) continue;
            const QString k = it.key();
            QString v = it.value().toString();
            if (((k == QStringLiteral("var") || k == QStringLiteral("varX") ||
                  k == QStringLiteral("varY") || k == QStringLiteral("varCount") ||
                  k == QStringLiteral("varLen") || k == QStringLiteral("varAngle") ||
                  k == QStringLiteral("varIndex") || k == QStringLiteral("statusVar")) ||
                 (act.type == ActionType::Alias && k == QStringLiteral("name"))) &&
                v == oldName) {
                it.value() = newName;
                ++count;
                continue;
            }
            if (v.contains(tokenDollarOld)) {
                count += v.count(tokenDollarOld);
                v.replace(tokenDollarOld, tokenDollarNew);
                it.value() = v;
            }
            if (v.contains(tokenPctOld)) {
                count += v.count(tokenPctOld);
                v.replace(tokenPctOld, tokenPctNew);
                it.value() = v;
            }
        }
    }
    return count;
}

// ----------------------------------------------------------------------------
// CommandStack (Undo / Redo)
// ----------------------------------------------------------------------------
void CommandStack::clear(const Script& initial) {
    m_history.clear();
    m_history.append(initial);
    m_index = 0;
}

void CommandStack::push(const Script& state) {
    if (m_index + 1 < m_history.size()) {
        m_history.resize(m_index + 1);
    }
    m_history.append(state);
    if (m_history.size() > m_maxDepth) {
        m_history.removeFirst();
    }
    m_index = m_history.size() - 1;
}

Script CommandStack::undo() {
    if (!canUndo()) return current();
    --m_index;
    return m_history.at(m_index);
}

Script CommandStack::redo() {
    if (!canRedo()) return current();
    ++m_index;
    return m_history.at(m_index);
}

const Script& CommandStack::current() const {
    static const Script kEmpty;
    if (m_index < 0 || m_index >= m_history.size()) return kEmpty;
    return m_history.at(m_index);
}

// ----------------------------------------------------------------------------
// TrajectoryOptimizer
// ----------------------------------------------------------------------------
QVector<RecordedEvent> TrajectoryOptimizer::optimize(const QVector<RecordedEvent>& input,
                                                     int minDistancePx,
                                                     int minDelayMs,
                                                     bool mergeConsecutiveMoves) {
    if (input.isEmpty()) return {};
    QVector<RecordedEvent> out;
    out.reserve(input.size());

    qint64 pendingDelay = 0;
    bool hasLastMove = false;
    QPoint lastMovePos;

    for (int i = 0; i < input.size(); ++i) {
        RecordedEvent ev = input.at(i);
        const bool isMove = (ev.type == RecordedEventType::MouseMove);
        const bool isLast = (i + 1 == input.size());

        if (isMove) {
            pendingDelay += std::max<qint64>(0, ev.delayMs);
            if (!isLast && hasLastMove) {
                const double dx = double(ev.x) - lastMovePos.x();
                const double dy = double(ev.y) - lastMovePos.y();
                const double dist = std::hypot(dx, dy);
                const bool nextIsMove = (input.at(i + 1).type == RecordedEventType::MouseMove);

                if (nextIsMove && ((dist < minDistancePx && pendingDelay < minDelayMs) ||
                    (mergeConsecutiveMoves && dist < minDistancePx * 1.5))) {
                    continue; // Drop redundant move, preserve its delay in pendingDelay
                }
            }
            ev.delayMs = pendingDelay;
            pendingDelay = 0;
            hasLastMove = true;
            lastMovePos = QPoint(ev.x, ev.y);
            out.append(ev);
        } else {
            ev.delayMs = std::max<qint64>(0, ev.delayMs) + pendingDelay;
            pendingDelay = 0;
            hasLastMove = false;
            out.append(ev);
        }
    }
    return out;
}

} // namespace openamk
