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
    if(!ScriptIO::writeLegacy(path,functions,&error) || !ScriptIO::loadFromFile(path,copy,&error)
       || copy.actions.size()!=functions.actions.size()){std::cerr<<error.toStdString();return 19;}
    for(int i=0;i<functions.actions.size();++i)
        if(copy.actions[i].type!=functions.actions[i].type || copy.actions[i].params!=functions.actions[i].params)return 20;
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
