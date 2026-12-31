#include "core/Engine.hpp"
#include "core/PlatformDryRun.hpp"
#include "core/Workbook.hpp"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <functional>
#include <iostream>
#ifdef Q_OS_WIN
#include <windows.h>
#undef CreateDialog
#undef LoadImage
#endif
using namespace openamk;
using A=ActionType;
#define CHECK(v) do{if(!(v)){std::cerr<<"failed line "<<__LINE__<<std::endl;return 1;}}while(false)

// Minimal loopback HTTP endpoint for HttpGet regression tests. The response is
// driven by the same event loop that HttpGet has to service, so no external
// network access is needed. An empty responder keeps the connection open
// without sending anything (used for stop/timeout/deadline checks).
class LocalHttpServer {
public:
    using Responder=std::function<QByteArray(const QByteArray&)>;

    LocalHttpServer() {
        QObject::connect(&m_server,&QTcpServer::newConnection,&m_server,[this]{
            while(QTcpSocket* sock=m_server.nextPendingConnection()) {
                QObject::connect(sock,&QTcpSocket::disconnected,sock,&QObject::deleteLater);
                QObject::connect(sock,&QTcpSocket::readyRead,sock,
                                 [this,sock,request=QByteArray(),handled=false]() mutable {
                    request.append(sock->readAll());
                    if(handled || !request.contains("\r\n\r\n")) return;
                    handled=true;
                    if(m_onRequest) m_onRequest(request);
                    if(!m_responder) return;
                    const QByteArray response=m_responder(request);
                    if(response.isEmpty()) return;
                    if(m_delayMs>0) {
                        QTimer::singleShot(m_delayMs,sock,[sock,response]{
                            if(sock->state()!=QAbstractSocket::ConnectedState) return;
                            sock->write(response);sock->flush();sock->disconnectFromHost();
                        });
                    } else {
                        sock->write(response);sock->flush();sock->disconnectFromHost();
                    }
                });
            }
        });
    }
    bool listen() { return m_server.listen(QHostAddress::LocalHost,0); }
    QString url(const QString& path=QStringLiteral("/")) const {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(path);
    }
    void setResponder(Responder responder) { m_responder=std::move(responder); }
    void setOnRequest(std::function<void(const QByteArray&)> callback) { m_onRequest=std::move(callback); }
    void setDelayMs(int ms) { m_delayMs=ms; }

private:
    QTcpServer m_server;
    Responder m_responder;
    std::function<void(const QByteArray&)> m_onRequest;
    int m_delayMs=0;
};

static QByteArray httpOk(const QByteArray& body) {
    return "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: "
        + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
}

class CountingHotkeyService final : public IGlobalHotkeyService {
public:
    void setCallback(HotkeyCallback) override {}
    bool registerHotkey(int,const QString&) override { return true; }
    void unregisterHotkey(int) override {}
    void unregisterAll() override {}
    void poll() override { ++polls; }
    int polls=0;
};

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
    ScriptEngine dataEngine(createDryRunPlatform());
    dataEngine.setScriptArgument(R"(["one","two words"])");
    auto res=dataEngine.executeSync(s);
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

    // ---- HttpGet must wait through the engine service loop ----
    // The local QTcpServer is serviced by processEvents() inside
    // ScriptEngine::waitInterval(), so these tests fail if HttpGet goes back to
    // a nested QEventLoop that bypasses hotkey polling and pause handling.
    auto httpPlatform=createDryRunPlatform();
    httpPlatform.isDryRun=false;
    auto makeHttpGet=[&](const QString& url,int timeoutMs) {
        Script hs;
        Action ha;
        ha.type=A::HttpGet;
        ha.params={{"url",url},{"timeoutMs",timeoutMs},{"var","body"}};
        ha.delayMs=0;
        hs.actions.append(ha);
        return hs;
    };
    // Successful GET: UTF-8 body and output variable are preserved.
    {
        LocalHttpServer server;
        CHECK(server.listen());
        const QString payload=QStringLiteral("привет, HTTP");
        server.setResponder([&](const QByteArray&){ return httpOk(payload.toUtf8()); });
        ScriptEngine engine(httpPlatform);
        const auto r=engine.executeSync(makeHttpGet(server.url("/hello"),5000));
        if(!r.success)std::cerr<<r.errorMessage.toStdString()<<std::endl;
        CHECK(r.success);
        CHECK(r.finalVariables.value("body")==payload);
    }
    // Redirect policy is preserved: a 302 to another safe local URL is followed.
    {
        LocalHttpServer server;
        CHECK(server.listen());
        server.setResponder([&](const QByteArray& request){
            if(request.startsWith("GET /redirect ")) {
                return QByteArray("HTTP/1.1 302 Found\r\nLocation: "+server.url("/final").toLatin1()+
                                  "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            }
            if(request.startsWith("GET /final ")) return httpOk("redirected");
            return httpOk("unexpected");
        });
        ScriptEngine engine(httpPlatform);
        const auto r=engine.executeSync(makeHttpGet(server.url("/redirect"),5000));
        if(!r.success)std::cerr<<r.errorMessage.toStdString()<<std::endl;
        CHECK(r.success && r.finalVariables.value("body")=="redirected");
    }
    // The 8 MiB limit still rejects an oversized response.
    {
        LocalHttpServer server;
        CHECK(server.listen());
        const QByteArray big(8*1024*1024+1,'x');
        server.setResponder([&](const QByteArray&){ return httpOk(big); });
        ScriptEngine engine(httpPlatform);
        const auto r=engine.executeSync(makeHttpGet(server.url("/big"),15000));
        CHECK(!r.success);
        CHECK(r.errorMessage.contains("8 MiB"));
        CHECK(!r.finalVariables.contains("body"));
    }
    // Hotkeys must be polled while HttpGet waits for the response.
    {
        LocalHttpServer server;
        CHECK(server.listen());
        server.setDelayMs(150);
        server.setResponder([](const QByteArray&){ return httpOk("polled"); });
        auto platform=httpPlatform;
        auto hotkeys=std::make_shared<CountingHotkeyService>();
        platform.hotkeys=hotkeys;
        int pollsAtRequest=-1;
        server.setOnRequest([&](const QByteArray&){ pollsAtRequest=hotkeys->polls; });
        ScriptEngine engine(platform);
        const auto r=engine.executeSync(makeHttpGet(server.url("/poll"),5000));
        if(!r.success)std::cerr<<r.errorMessage.toStdString()<<std::endl;
        CHECK(r.success && r.finalVariables.value("body")=="polled");
        CHECK(pollsAtRequest>=0);
        CHECK(hotkeys->polls>pollsAtRequest);
    }
    // Stop during an in-flight request aborts promptly without an error result.
    {
        LocalHttpServer server;
        CHECK(server.listen());
        server.setResponder([](const QByteArray&){ return QByteArray(); });
        ScriptEngine engine(httpPlatform);
        QTimer::singleShot(150,&engine,[&engine]{ engine.stop(); });
        QElapsedTimer elapsed; elapsed.start();
        const auto r=engine.executeSync(makeHttpGet(server.url("/hang"),10000));
        CHECK(elapsed.elapsed()<4000);
        CHECK(r.success);
        CHECK(!r.finalVariables.contains("body"));
    }
    // Pause blocks completion through waitInterval(): the action must not publish
    // its output while the engine is paused, and it resumes after unpausing.
    {
        LocalHttpServer server;
        CHECK(server.listen());
        server.setDelayMs(60);
        server.setResponder([](const QByteArray&){ return httpOk("paused"); });
        ScriptEngine engine(httpPlatform);
        int pausedObservations=0;
        bool sawBodyWhilePaused=false;
        server.setOnRequest([&](const QByteArray&){
            engine.setPaused(true);
            // The observer is due before the unpause timer, so it still sees the
            // paused state even if the event loop is momentarily delayed.
            QTimer::singleShot(150,&engine,[&engine,&pausedObservations,&sawBodyWhilePaused]{
                if(engine.state()==EngineState::Paused) {
                    ++pausedObservations;
                    sawBodyWhilePaused=engine.variables().contains("body");
                }
            });
            QTimer::singleShot(500,&engine,[&engine]{ engine.setPaused(false); });
        });
        QElapsedTimer elapsed; elapsed.start();
        const auto r=engine.executeSync(makeHttpGet(server.url("/paused"),5000));
        if(!r.success)std::cerr<<r.errorMessage.toStdString()<<std::endl;
        CHECK(pausedObservations==1);
        CHECK(!sawBodyWhilePaused);
        CHECK(r.success && r.finalVariables.value("body")=="paused");
        CHECK(elapsed.elapsed()>=450);
    }
    // The request timeout still aborts a silent server.
    {
        LocalHttpServer server;
        CHECK(server.listen());
        server.setResponder([](const QByteArray&){ return QByteArray(); });
        ScriptEngine engine(httpPlatform);
        QElapsedTimer elapsed; elapsed.start();
        const auto r=engine.executeSync(makeHttpGet(server.url("/timeout"),200));
        CHECK(!r.success);
        CHECK(r.errorMessage.startsWith("HTTP GET failed"));
        CHECK(elapsed.elapsed()<4000);
    }
    // The playback deadline is honored while the request is in flight.
    {
        LocalHttpServer server;
        CHECK(server.listen());
        server.setResponder([](const QByteArray&){ return QByteArray(); });
        ScriptEngine engine(httpPlatform);
        PlayOptions options;
        options.repeatSeconds=1;
        QElapsedTimer elapsed; elapsed.start();
        const auto r=engine.executeSync(makeHttpGet(server.url("/deadline"),10000),options);
        CHECK(elapsed.elapsed()>=900 && elapsed.elapsed()<4000);
        CHECK(r.success);
        CHECK(!r.finalVariables.contains("body"));
    }

    // Wave 3 (H16 / M-21): Namespace-prefixed XLSX Workbook::read skipping empty styled cells,
    // DateTime blank hour/minute/second, and LoadImage dry-run isolation
    {
        // DateTime with blank hour/minute/second -> 00:00:00
        Script dtScript;
        Action dtAct;
        dtAct.type = A::DateTime;
        dtAct.params = {{"year","2025"},{"month","3"},{"day","14"},{"hour",""},{"minute",""},{"second",""},{"var","ts"}};
        Action dtHr;
        dtHr.type = A::DateTimeGetHour;
        dtHr.params = {{"value","%ts%"},{"var","h"}};
        dtScript.actions = {dtAct, dtHr};
        ScriptEngine dtEng(createDryRunPlatform());
        const auto dtRes = dtEng.executeSync(dtScript);
        CHECK(dtRes.success && dtRes.finalVariables.value("h") == "0");

        // LoadImage dry-run isolation
        Script imgScript;
        Action ld; ld.type = A::LoadImage; ld.params = {{"name","x"},{"path","nonexistent_disk_file.png"}};
        imgScript.actions = {ld};
        CHECK(!dtEng.executeSync(imgScript).success);

#ifdef OPENAMK_ZIP
        // Build a stored ZIP in memory with x:-prefixed OOXML parts and trailing styled empty cell
        auto buildStoredZip = [](const QList<QPair<QByteArray, QByteArray>>& files) -> QByteArray {
            auto put16 = [](QByteArray& b, quint16 v) {
                b.append(char(v & 0xFF)); b.append(char((v >> 8) & 0xFF));
            };
            auto put32 = [](QByteArray& b, quint32 v) {
                b.append(char(v & 0xFF)); b.append(char((v >> 8) & 0xFF));
                b.append(char((v >> 16) & 0xFF)); b.append(char((v >> 24) & 0xFF));
            };
            auto crc32 = [](const QByteArray& data) -> quint32 {
                quint32 c = 0xFFFFFFFFu;
                for (unsigned char ch : data) {
                    c ^= ch;
                    for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                }
                return c ^ 0xFFFFFFFFu;
            };
            QByteArray zip, cd;
            for (const auto& [name, data] : files) {
                const quint32 off = quint32(zip.size());
                const quint32 crc = crc32(data);
                put32(zip, 0x04034b50u); put16(zip, 20); put16(zip, 0); put16(zip, 0);
                put16(zip, 0); put16(zip, 0); put32(zip, crc);
                put32(zip, quint32(data.size())); put32(zip, quint32(data.size()));
                put16(zip, quint16(name.size())); put16(zip, 0);
                zip.append(name); zip.append(data);

                put32(cd, 0x02014b50u); put16(cd, 20); put16(cd, 20); put16(cd, 0); put16(cd, 0);
                put16(cd, 0); put16(cd, 0); put32(cd, crc);
                put32(cd, quint32(data.size())); put32(cd, quint32(data.size()));
                put16(cd, quint16(name.size())); put16(cd, 0); put16(cd, 0); put16(cd, 0); put16(cd, 0);
                put32(cd, 0); put32(cd, off);
                cd.append(name);
            }
            const quint32 cdOff = quint32(zip.size());
            zip.append(cd);
            put32(zip, 0x06054b50u); put16(zip, 0); put16(zip, 0);
            put16(zip, quint16(files.size())); put16(zip, quint16(files.size()));
            put32(zip, quint32(cd.size())); put32(zip, cdOff); put16(zip, 0);
            return zip;
        };
        const QByteArray nsXlsx = buildStoredZip({
            {"xl/_rels/workbook.xml.rels",
             R"(<?xml version="1.0" encoding="UTF-8"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/>
</Relationships>)"},
            {"xl/workbook.xml",
             R"(<?xml version="1.0" encoding="UTF-8"?>
<x:workbook xmlns:x="http://schemas.openxmlformats.org/spreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">
  <x:sheets><x:sheet name="Data" sheetId="1" r:id="rId1"/></x:sheets>
</x:workbook>)"},
            {"xl/sharedStrings.xml",
             R"(<?xml version="1.0" encoding="UTF-8"?>
<x:sst xmlns:x="http://schemas.openxmlformats.org/spreadsheetml/2006/main" count="1" uniqueCount="1">
  <x:si><x:t>HelloNS</x:t></x:si>
</x:sst>)"},
            {"xl/worksheets/sheet1.xml",
             R"(<?xml version="1.0" encoding="UTF-8"?>
<x:worksheet xmlns:x="http://schemas.openxmlformats.org/spreadsheetml/2006/main">
  <x:sheetData>
    <x:row r="1">
      <x:c r="A1" t="s"><x:v>0</x:v></x:c>
      <x:c r="B1"><x:v>42</x:v></x:c>
      <x:c r="C1" s="1"/>
    </x:row>
  </x:sheetData>
</x:worksheet>)"}
        });
        Workbook nsBook;
        QString nsErr;
        CHECK(nsBook.read(nsXlsx, nsErr));
        CHECK(nsBook.sheets.contains("Data"));
        CHECK(nsBook.sheets["Data"].value(qMakePair(1, 1)) == "HelloNS");
        CHECK(nsBook.sheets["Data"].value(qMakePair(1, 2)) == "42");
        CHECK(!nsBook.sheets["Data"].contains(qMakePair(1, 3)));
#endif
    }

    // Wave 4: Parameterized SQL binds (injection-safe) & resolveScriptPath baseDir resolution
    {
        QTemporaryDir w4Tmp;
        CHECK(w4Tmp.isValid());
        {
            QFile rf(w4Tmp.filePath(QStringLiteral("rel_probe.txt")));
            CHECK(rf.open(QIODevice::WriteOnly));
            rf.write("hello");
        }
        auto w4Plat = createDryRunPlatform();
        w4Plat.isDryRun = false;
        ScriptEngine w4Eng(w4Plat);
        w4Eng.setBaseDirectory(w4Tmp.path());
        const QString evilPayload = QStringLiteral("'; DROP TABLE items; --");
        Script sqlBindScript;
        auto addW4 = [&](A t, QVariantMap p = {}) {
            Action a; a.type = t; a.params = std::move(p); a.delayMs = 0; sqlBindScript.actions.append(a);
        };
        addW4(A::IsFileExist, {{"path", "rel_probe.txt"}, {"var", "relFound"}});
        addW4(A::Database_ConnectSQLite, {{"path", "rel_test.db"}});
        addW4(A::Database_Execute, {{"sql", "CREATE TABLE items(id INTEGER, name TEXT)"}});
        addW4(A::Database_Execute, {{"sql", "INSERT INTO items VALUES(?, ?)"},
                                    {"binds", QVariantList{1, evilPayload}}});
        addW4(A::Database_Execute, {{"sql", "SELECT name FROM items WHERE id = ?"},
                                    {"binds", QStringLiteral("[1]")}});
        addW4(A::Database_GetField, {{"column", "name"}, {"var", "gotName"}});
        addW4(A::Database_Close);
        const auto w4Res = w4Eng.executeSync(sqlBindScript);
        if (!w4Res.success) std::cerr << w4Res.errorMessage.toStdString() << std::endl;
        CHECK(w4Res.success);
        CHECK(w4Res.finalVariables.value("relFound") == "1");
        CHECK(w4Res.finalVariables.value("gotName") == evilPayload);
        CHECK(QFile::exists(w4Tmp.filePath(QStringLiteral("rel_test.db"))));
    }
    return 0;
}
