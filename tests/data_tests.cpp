#include "core/Engine.hpp"
#include "core/PlatformDryRun.hpp"
#include "core/Workbook.hpp"
#include <QCoreApplication>
#include <QFile>
#include <iostream>
#ifdef Q_OS_WIN
#include <windows.h>
#undef CreateDialog
#endif
using namespace openamk;
using A=ActionType;
#define CHECK(v) do{if(!(v)){std::cerr<<"failed line "<<__LINE__<<std::endl;return 1;}}while(false)
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    if(app.arguments().contains("--echo-test")){std::cout<<"echoOK";return 0;}
#ifdef Q_OS_WIN
    {
        auto backend=createNativePlatform();
        HWND root=CreateWindowExW(0,L"STATIC",L"OpenAMK Test",WS_POPUP,0,0,240,100,nullptr,nullptr,nullptr,nullptr);
        CHECK(root);
        HWND child=CreateWindowExW(0,L"EDIT",L"",WS_CHILD,0,0,200,40,root,reinterpret_cast<HMENU>(101),nullptr,nullptr);
        CHECK(child);
        auto h=reinterpret_cast<uintptr_t>(root);
        auto target=backend.input->childTarget(h,"#101");
        CHECK(target==reinterpret_cast<uintptr_t>(child) && target==backend.input->childTarget(h,"Edit"));
        CHECK(!backend.input->childTarget(h,"#102"));
        CHECK(backend.input->postBackgroundText(target,"Тест 42"));
        MSG msg{};
        while(PeekMessageW(&msg,child,WM_CHAR,WM_CHAR,PM_REMOVE))DispatchMessageW(&msg);
        wchar_t buf[64]{};
        GetWindowTextW(child,buf,64);
        CHECK(QString::fromWCharArray(buf)=="Тест 42");
        DestroyWindow(root);
    }
#endif
    Script s;
    auto add=[&](A t,QVariantMap p={}) {
        Action a;
        a.type=t;a.params=p;a.delayMs=0;s.actions.append(a);
    };
    add(A::Array_Create);
    add(A::Array_Push,{{"value","10"}});
    add(A::Array_Insert,{{"index",0},{"value","2"}});
    add(A::Array_Sort,{{"numeric",true}});
    add(A::Array_Get,{{"index",1},{"var","ten"}});
    add(A::NamedData_Create);
    add(A::NamedData_Set,{{"key","я"},{"value","%ten%"}});
    add(A::NamedData_ToJSON,{{"var","json"}});
    add(A::NamedData_FromJSON,{{"name","other"},{"value","%json%"}});
    add(A::NamedData_Get,{{"name","other"},{"key","я"},{"var","saved"}});
    add(A::String_Reverse,{{"value","A😀Б"},{"var","reverse"}});
    add(A::SetClipboard,{{"text","data"}});
    add(A::WaitClipboardText,{{"var","clip"}});
    add(A::InputPara,{{"value","fallback"},{"var","input"}});
    add(A::XLS_Create);
    add(A::XLS_AddSheet,{{"sheet","Лист 2"}});
    add(A::XLS_SetRow,{{"row",2}});
    add(A::XLS_DelRow,{{"row",1}});
    add(A::XLS_GetCell,{{"col",2},{"var","cell"}});
    add(A::XLS_SetCell,{{"sheet","Лист 2"},{"col",27},{"value"," А & Б "}});
#ifdef OPENAMK_ZIP
    add(A::XLS_Save,{{"path","test.xlsx"}});
    add(A::XLS_Open,{{"path","test.xlsx"},{"book","fresh"}});
    add(A::XLS_GetCell,{{"book","fresh"},{"sheet","Лист 2"},{"col",27},{"var","read"}});
#endif
    add(A::CreateDialog,{{"title","Test"}});
    add(A::CreateEdit,{{"id","text"},{"value","поле"},{"var","typed"}});
    add(A::CreateButton,{{"id","save"},{"value","OK"}});
    add(A::RunModalWindow,{{"var","choice"}});
    add(A::EndWindow);
    add(A::DateTimeFromString,{{"value","2024-02-29 12:34:56"},{"var","stamp"}});
    add(A::DateTimeGetDay,{{"value","%stamp%"},{"var","day"}});
    add(A::CreateRect,{{"width",22}});
    add(A::Rect_SetHeight,{{"value",77}});
    add(A::Rect_GetHeight,{{"var","rh"}});
    add(A::CharToNumber,{{"value","😀"},{"var","emoji"}});
    add(A::NumberToChar,{{"value","%emoji%"},{"var","symbol"}});
    add(A::DateTime,{{"year",2024},{"month",2},{"day",29},{"hour",15},{"minute",32},{"second",16},{"var","stamp"}});
    add(A::DateTimeGetHour,{{"value","%stamp%"},{"var","hh"}});
    add(A::GetScriptArgCount,{{"var","argc"}});
    add(A::GetScriptArg,{{"index",1},{"var","arg1"}});
    ScriptEngine engine(createDryRunPlatform());
    engine.setScriptArgument(R"(["one","two words"])");
    auto res=engine.executeSync(s);
    if(!res.success)std::cerr<<res.errorMessage.toStdString()<<std::endl;
    CHECK(res.finalVariables.value("choice")=="save" && res.finalVariables.value("typed")=="поле");
    CHECK(res.finalVariables.value("day")=="29" && res.finalVariables.value("rh")=="77");
    CHECK(res.finalVariables.value("hh")=="15" && res.finalVariables.value("argc")=="2" && res.finalVariables.value("arg1")=="two words");
    CHECK(res.finalVariables.value("symbol")=="😀");
    CHECK(res.success && res.finalVariables.value("saved")=="10");
    CHECK(res.finalVariables.value("cell")=="10" && res.finalVariables.value("reverse")=="Б😀A");
    CHECK(res.finalVariables.value("clip")=="data" && res.finalVariables.value("input")=="fallback");
#ifdef OPENAMK_ZIP
    CHECK(res.finalVariables.value("read")==" А & Б ");
    if(argc==3) {
        Workbook book;
        QString error;
        QFile file(app.arguments()[1]),out(app.arguments()[2]);
        CHECK(file.open(QIODevice::ReadOnly));
        CHECK(book.read(file.readAll(),error));
        CHECK(book.sheets.value("Лист").value(qMakePair(2,27))=="Тест & 123");
        CHECK(out.open(QIODevice::WriteOnly));
        auto bytes=book.write(error);
        CHECK(!bytes.isEmpty() && out.write(bytes)==bytes.size());
    }
#endif
    s.actions.clear();
    auto mock=createDryRunPlatform();
    mock.isDryRun=false; // SQLite in RAM with mock devices.
    ScriptEngine sql(mock);
    add(A::RunCommand,{{"command",QString("\"%1\" --echo-test").arg(app.applicationFilePath())},{"var","stdoutText"}});
#ifdef Q_OS_WIN
    add(A::CreateObject,{{"object","d"},{"progId","Scripting.Dictionary"}});
    add(A::OleSetProperty,{{"object","d"},{"member","CompareMode"},{"params","[1]"}});
    add(A::OleInvoke,{{"object","d"},{"member","Add"},{"params",R"(["Name","Тест"])" }});
    add(A::OleGetProperty,{{"object","d"},{"member","Count"},{"var","itemsCount"}});
    add(A::OleGetProperty,{{"object","d"},{"member","Item"},{"params",R"(["name"])"},{"var","comResult"}});
    add(A::OleInvoke,{{"object","d"},{"member","Keys"},{"var","dictKeys"}});
    add(A::OleInvoke,{{"object","d"},{"member","Add"},{"params",R"(["list",[1,true,"abc"]])"}});
    add(A::OleGetProperty,{{"object","d"},{"member","Item"},{"params",R"(["list"])"},{"var","arrayResult"}});
    add(A::CreateObject,{{"object","child"},{"progId","Scripting.Dictionary"}});
    add(A::OleInvoke,{{"object","d"},{"member","Add"},{"params",R"(["child",{"object":"child"}])"}});
    add(A::OleRelease,{{"object","child"}});
    add(A::OleGetProperty,{{"object","d"},{"member","Item"},{"params",R"(["child"])"},{"var","nested"}});
    add(A::OleGetProperty,{{"object","nested"},{"member","Count"},{"var","nestedCount"}});
    add(A::OleRelease,{{"object","d"}});
#endif
    add(A::Database_ConnectSQLite,{{"path",":memory:"}});
    add(A::Database_Execute,{{"sql","CREATE TABLE list(id INTEGER, value TEXT)"}});
    add(A::Database_Execute,{{"sql","INSERT INTO list VALUES(1,'тест'),(2,'б')"}});
    add(A::Database_Execute,{{"sql","SELECT * FROM list ORDER BY id"}});
    add(A::Database_RecordSetGetFieldCount,{{"var","cols"}});
    add(A::Database_GetField,{{"column","value"},{"var","first"}});
    add(A::Database_RecordSetMoveNext);
    add(A::Database_GetField,{{"column","0"},{"var","second"}});
    add(A::Database_RecordSetMoveNext);
    add(A::Database_RecordSetEOF,{{"var","end"}});
    add(A::Database_Close);
    res=sql.executeSync(s);
    if(!res.success)std::cerr<<res.errorMessage.toStdString()<<std::endl;
#ifdef Q_OS_WIN
    CHECK(res.finalVariables.value("dictKeys")==R"(["Name"])" && res.finalVariables.value("arrayResult")==R"([1,true,"abc"])" && res.finalVariables.value("nestedCount")=="0");
    CHECK(res.finalVariables.value("itemsCount")=="1" && res.finalVariables.value("comResult")=="Тест");
#endif
    CHECK(res.finalVariables.value("stdoutText")=="echoOK");
    CHECK(res.success && res.finalVariables.value("cols")=="2");
    CHECK(res.finalVariables.value("first")=="тест" && res.finalVariables.value("second")=="2");
    CHECK(res.finalVariables.value("end")=="1");
    return 0;
}
