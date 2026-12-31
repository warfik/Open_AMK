#include "core/ScriptIO.hpp"
#include "core/Vision.hpp"
#include "core/TargetFinder.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
using namespace openamk;
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    QTemporaryDir tmp;
    QString error;
    auto path=tmp.filePath("sample.amk");
    Script s;
    Action a;
    a.type=ActionType::IfPictureExists;
    a.comment="Проверка";
    QImage red(10,10,QImage::Format_RGB32), blue=red;
    red.fill(Qt::red);blue.fill(Qt::blue);
    s.embeddedImages["test"]=VisionEngine::encodePng(red);
    QVariantMap variant={{"png",QString::fromLatin1(VisionEngine::encodePng(blue).toBase64())},{"similarity",95}};
    a.params={{"imageId","test"},{"variants",QVariantList{variant}},{"timeoutMs",55},{"conditionClick",true}};
    Action click=a;click.type=ActionType::SearchPicture;
    Action end;end.type=ActionType::EndIf;
    s.actions={a,click,end};
    Script copy;
    if(!ScriptIO::writeLegacy(path,s,&error) || !ScriptIO::loadFromFile(path,copy,&error)
       || copy.actions.size()!=4 || copy.actions.first().comment!=a.comment) {
        std::cerr<<error.toStdString();return 1;
    }
    auto query=TargetQuery::fromParams(copy.actions[0].params);
    if(!locateTarget(blue,blue.rect(),red,{},query).match.found)return 2;
    // AMK pixel-match similarity must reject unrelated gray noise at 60% and prefer the best match over a weaker top-left match.
    {
        QImage magenta(10,10,QImage::Format_ARGB32);
        magenta.fill(QColor(180,60,180));
        QImage noise(40,40,QImage::Format_ARGB32);
        noise.fill(QColor(150,120,150)); // RMSE sim > 80%, but every pixel differs by > 16 on G/R/B
        TargetQuery lq;
        lq.primary.minSimilarity=0.60;
        lq.primary.legacyPixelMatch=true;
        if(locateTarget(noise,noise.rect(),magenta,{},lq).match.found)return 21;
        // Place a 70% match near top-left and a 100% match lower-right: legacyPixelMatch must pick the 100% match.
        for(int y=0;y<10;++y)
            for(int x=0;x<10;++x) {
                if(y<7) noise.setPixelColor(2+x,2+y,QColor(180,60,180));
                noise.setPixelColor(25+x,25+y,QColor(180,60,180));
            }
        auto best=locateTarget(noise,noise.rect(),magenta,{},lq);
        if(!best.match.found || best.match.topLeft!=QPoint(25,25) || best.match.similarity<0.99)return 22;
    }
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly))return 3;
    auto bytes=file.readAll();
    file.close();
    if(ScriptIO::readLegacy(bytes.chopped(1),copy,&error) || copy.actions.size()!=4)return 4;
    s.actions[0].params["conditionClick"]=false;
    if(ScriptIO::writeLegacy(path,s))return 11;
    s.actions[0].params["conditionClick"]=true;
    s.actions[1].params["rotation360"]=true;
    if(ScriptIO::writeLegacy(path,s))return 5;
    Script mouse;
    for(auto button:{"left","middle","right"}){
        for(auto kind:{ActionType::MouseClick,ActionType::MouseDoubleClick,ActionType::MouseDown,ActionType::MouseUp}){
            Action step;step.type=kind;step.params["button"]=button;mouse.actions.append(step);
        }
    }
    Action move;move.type=ActionType::MouseMoveRelative;move.params={{"dx",-25},{"dy",17}};
    mouse.actions.append(move);
    if(!ScriptIO::writeLegacy(path,mouse,&error) || !ScriptIO::loadFromFile(path,copy,&error)
       || copy.actions.size()!=mouse.actions.size() || copy.actions.last().params["dx"]!=-25)return 12;
    for(int i=0;i<12;++i)if(copy.actions[i].type!=mouse.actions[i].type ||
        copy.actions[i].params.value("button")!=mouse.actions[i].params.value("button"))return 13;
    mouse.actions.last().params["dx"]="%value%";
    if(ScriptIO::writeLegacy(path,mouse))return 14;
    Script calls;
    for(auto type:{ActionType::MessageBox,ActionType::SetClipboard,ActionType::TypeText,ActionType::PasteText}){
        Action call;call.type=type;call.params={{"text","Привет %test%"},{"literalText",true}};
        calls.actions.append(call);
    }
    if(!ScriptIO::writeLegacy(path,calls,&error) || !ScriptIO::loadFromFile(path,copy,&error) || copy.actions.size()!=4)return 15;
    for(int i=0;i<4;i++)if(copy.actions[i].type!=calls.actions[i].type || copy.actions[i].params!=calls.actions[i].params)return 16;
    calls.actions[0].params["literalText"]=false;
    if(ScriptIO::writeLegacy(path,calls))return 17;
    Script windows;
    Action wait;
    wait.type=ActionType::IfWindowExists;
    wait.params={{"title","Окно * ?"},{"neverTimeout",true},{"disappear",true}};
    Action delay;
    delay.type=ActionType::Delay;
    delay.params={{"ms",245},{"randomDelay",true},{"afterMs",50}};
    windows.actions={wait,delay,end};
    if(!ScriptIO::writeLegacy(path,windows,&error) || !ScriptIO::loadFromFile(path,copy,&error)
       || copy.actions.size()!=4 || copy.actions[2].type!=ActionType::Else || copy.actions.first().type!=wait.type
       || !copy.actions.first().params.value("neverTimeout").toBool()
       || !copy.actions.first().params.value("disappear").toBool()
       || copy.actions.at(1).params!=delay.params)return 18;
    Script functions;
    auto function=[&](ActionType type,QVariantMap params){
        Action item;item.type=type;item.params=params;functions.actions.append(item);
    };
    function(ActionType::CopyFile,{{"src","a.txt"},{"dst","b.txt"}});
    function(ActionType::DateTime,{{"year","2024"},{"month","2"},{"day","29"},{"hour","10"},{"minute","30"},{"second","0"},{"var","dt"}});
    function(ActionType::DateTimeGetYear,{{"value","%dt%"},{"var","yy"}});
    function(ActionType::GetLastBmpRegionWidth,{{"var","lastWidth"}});
    function(ActionType::GetLastBmpRegionX,{{"var","lastX"}});
    function(ActionType::MessageBoxEx,{{"title","Test"},{"value","%yy%"},{"style","262208"},{"timeoutMs","30"},{"var","button"}});
    function(ActionType::HttpGet,{{"url","https://example.com"},{"timeoutMs","5000"},{"var","body"}});
    function(ActionType::MD5,{{"value","abc"},{"var","digest"}});
    function(ActionType::ConfirmBox,{{"prompt","Proceed?"},{"title","OpenAMK"},{"var","ok"}});
    function(ActionType::SelectList,{{"prompt","Pick"},{"items","A;B;C"},{"value","B"},{"title","List"},{"var","sel"}});
    function(ActionType::PlaySound,{{"path","ding.wav"}});
    function(ActionType::TaskKill,{{"name","demo.exe"}});
    function(ActionType::CreateImage,{{"name","img"},{"width","64"},{"height","32"},{"background","#ffffff"}});
    function(ActionType::CaptureWindow,{{"title","Main"},{"name","shot"}});
    function(ActionType::SetFileCreationTime,{{"path","a.txt"},{"value","2024-05-01 10:00:00"}});
    function(ActionType::SetFileLastModifyTime,{{"path","a.txt"},{"value","2024-05-02 12:00:00"}});
    function(ActionType::PlayRandomScript,{{"paths","a.oamk;b.oamk"},{"argument","arg1"}});
    if(!ScriptIO::writeLegacy(path,functions,&error) || !ScriptIO::loadFromFile(path,copy,&error)
       || copy.actions.size()!=functions.actions.size()){std::cerr<<error.toStdString();return 19;}
    for(int i=0;i<functions.actions.size();++i)
        if(copy.actions[i].type!=functions.actions[i].type || copy.actions[i].params!=functions.actions[i].params)return 20;
    // Extended SearchPicture modes: move-only, double-click, right-click, neverTimeout, moveCursorTopLeft=false
    {
        Script picModes;
        picModes.embeddedImages["test"]=VisionEngine::encodePng(red);
        Action m1; m1.type=ActionType::SearchPicture;
        m1.params={{"imageId","test"},{"similarity",90},{"timeoutMs",0},{"neverTimeout",true},
                   {"clickOnFound",false},{"moveOnFound",true},{"moveCursorTopLeft",false}};
        Action m2; m2.type=ActionType::SearchPicture;
        m2.params={{"imageId","test"},{"similarity",85},{"timeoutMs",120000},{"legacyUnit","min"},
                   {"clickOnFound",true},{"button","right"},{"moveCursorTopLeft",true}};
        Action m3; m3.type=ActionType::SearchPicture;
        m3.params={{"imageId","test"},{"similarity",80},{"timeoutMs",500},{"legacyUnit","ms"},
                   {"clickOnFound",true},{"doubleClick",true},{"moveCursorTopLeft",true}};
        picModes.actions={m1,m2,m3};
        if(!ScriptIO::writeLegacy(path,picModes,&error) || !ScriptIO::loadFromFile(path,copy,&error) || copy.actions.size()!=3)return 23;
        if(!copy.actions[0].params.value("neverTimeout").toBool() || !copy.actions[0].params.value("moveOnFound").toBool()
           || copy.actions[0].params.value("moveCursorTopLeft").toBool())return 24;
        if(copy.actions[1].params.value("button")!="right" || copy.actions[1].params.value("timeoutMs").toInt()!=120000)return 25;
        if(!copy.actions[2].params.value("doubleClick").toBool() || copy.actions[2].params.value("timeoutMs").toInt()!=500)return 26;
    }
    // Malformed AMK block with length > INT_MAX must be rejected safely without signed overflow
    {
        QByteArray bad("AMK ");
        bad.append("\xFF\xFF\xFF\xFF", 4);
        bad.append("1234");
        Script rejected;
        if(ScriptIO::readLegacy(bad, rejected, &error)) return 27;
        QByteArray bad2("AMK ");
        bad2.append("\x01\x00\x00\x80", 4);
        if(ScriptIO::readLegacy(bad2, rejected, &error)) return 28;
    }
    // Wave 3 (H16): GUI-created ShutdownComputer (omitted / bool immediate), blank DateTime year,
    // and StringFormat("%s: %d") / URL "%20" round-trip cleanly to .amk
    {
        Script w3;
        Action sdDefault; sdDefault.type=ActionType::ShutdownComputer; sdDefault.params={{"timeoutSec",0}}; // immediate omitted
        Action sdTrue; sdTrue.type=ActionType::ShutdownComputer; sdTrue.params={{"immediate",true},{"timeoutSec",30}};
        Action sdFalse; sdFalse.type=ActionType::ShutdownComputer; sdFalse.params={{"immediate",false},{"timeoutSec",0}};
        Action dtBlank; dtBlank.type=ActionType::DateTime;
        dtBlank.params={{"year",""},{"month","5"},{"day","1"},{"hour",""},{"minute",""},{"second",""},{"var","dt"}};
        Action fmt; fmt.type=ActionType::StringFormat;
        fmt.params={{"format","%s: %d"},{"params","[\"a\",1]"},{"var","f"}};
        Action urlAct; urlAct.type=ActionType::HttpGet;
        urlAct.params={{"url","https://example.com/a%20b"},{"timeoutMs","5000"},{"var","resp"}};
        w3.actions={sdDefault,sdTrue,sdFalse,dtBlank,fmt,urlAct};
        Script w3Out;
        if(!ScriptIO::writeLegacy(path,w3,&error) || !ScriptIO::loadFromFile(path,w3Out,&error)
           || w3Out.actions.size()!=w3.actions.size()) {
            std::cerr<<"Wave 3 legacy round-trip failed: "<<error.toStdString()<<'\n';
            return 29;
        }
        if(w3Out.actions[4].params.value("format").toString()!="%s: %d") return 30;
        if(w3Out.actions[5].params.value("url").toString()!="https://example.com/a%20b") return 31;
    }
    for(const auto& src:app.arguments().mid(1)) {
        if(!ScriptIO::loadFromFile(src,copy,&error) || !ScriptIO::writeLegacy(path,copy,&error)){
            std::cerr<<error.toStdString();return 6;
        }
        QFile input(src);
        if(!input.open(QIODevice::ReadOnly) || !file.open(QIODevice::ReadOnly))return 7;
        auto original=input.readAll(),saved=file.readAll();
        file.close();
        std::cout<<copy.actions.size()<<" actions, "<<copy.embeddedImages.size()<<" templates, "
                 <<original.size()<<" -> "<<saved.size()<<" bytes, equal: "<<(original==saved)<<"\n";
        if(original!=saved)return 8;
    }
}
