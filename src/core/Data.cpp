#include "core/Engine.hpp"
#include "core/Automation.hpp"
#include "core/Expression.hpp"
#include "core/Vision.hpp"
#include "core/WinExtras.hpp"
#include <QMimeData>
#include <QDir>
#include <QImageReader>
#include <QJsonArray>
#include <QPainter>
#include "core/Workbook.hpp"
#include <QClipboard>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#if defined(Q_OS_WIN)
extern "C" __declspec(dllimport) int __stdcall PlaySoundW(const wchar_t*, void*, unsigned long);
#elif defined(Q_OS_LINUX)
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QSqlRecord>
#include <algorithm>
#include <cmath>

namespace openamk {
using A=ActionType;
struct Connection {
    QString id=QUuid::createUuid().toString();
    QSqlQuery query{QSqlDatabase{}};
    bool row=false;
    ~Connection() {
        query=QSqlQuery(QSqlDatabase{});
        if(QSqlDatabase::contains(id)) QSqlDatabase::removeDatabase(id);
    }
};
struct ProcessSlot {
    uint64_t handle = 0;
    QByteArray mockMem;
    uint64_t mockBase = 0x00400000ULL;
    ~ProcessSlot() { winextras::closeProcessHandle(handle); }
};
struct DataContext {
    std::unique_ptr<Automation> automation;
    QSet<QString> simulatedObjects;
    QString html;
    QMap<QString,QVariantMap> forms;
    QSet<QString> activeForms;
    QString currentControl,currentForm,currentMessage;
    bool useDefault=false;
    QSet<QString> closing;
    QMap<QString,QMap<QString,int>> rectangles;
    QMap<QString,Workbook> books;
    QMap<QString,QJsonObject> maps;
    QMap<QString,QImage> images;
    QImage mockClipboardImage;
    QMap<QString,std::shared_ptr<Connection>> connections;
    QMap<QString,std::shared_ptr<ProcessSlot>> processes;
    QMap<QString,QString> solvers;
    QMap<QString,QByteArray> binData;
};
bool ScriptEngine::executeData(const Action& a,QString& detail) {
    if(!m_data)m_data=std::make_shared<DataContext>();
    auto& context=*m_data;
    const auto t=a.type;
    const auto& p=a.params;
    const auto dry=m_platform.isDryRun;
    auto val=[&](const char* key,QString fallback={}) {return expandVariables(p.value(key,fallback).toString());};
    auto fail=[&](QString why) {detail=why;return false;};
    auto output=[&](const QString& value) {
        const auto var=p.value("var").toString().trimmed();
        if(var.isEmpty())return fail("Missing result variable");
        setVariable(var,value);return true;
    };
    auto count=[&](qsizetype n){return output(QString::number(n));};
    const auto value=val("value"),name=val("name","items"),path=val("path");
    if(t==A::GetLastBmpRegionX)return count(m_lastBmpRegion.x());
    if(t==A::GetLastBmpRegionY)return count(m_lastBmpRegion.y());
    if(t==A::GetLastBmpRegionWidth)return count(m_lastBmpRegion.width());
    if(t==A::GetLastBmpRegionHeight)return count(m_lastBmpRegion.height());
    if(t==A::IsFileExist)return count(dry?m_mockFiles.contains(path):QFileInfo(path).isFile());
    if(t==A::GetScriptArgCount || t==A::GetScriptArg){
        QStringList args;
        const auto doc=QJsonDocument::fromJson(m_scriptArgument.toUtf8());
        if(doc.isArray()){
            for(const auto item:doc.array()){
                if(!item.isString())return fail("Expected an array of strings");
                args.append(item.toString());
            }
        }else if(!m_scriptArgument.isEmpty())args.append(m_scriptArgument);
        if(t==A::GetScriptArgCount)return count(args.size());
        bool ok=false;
        int i=val("index","0").toInt(&ok);
        if(!ok || i<0 || i>=args.size())return fail("Script argument index out of range");
        return output(args[i]);
    }
    if(t==A::MessageBoxEx){
        bool ok=false;
        int style=val("style","0x40040").toInt(&ok,0);
        if(!ok || style<0 || (style&15)>6 || (style&240)>64 || (style&~0xC007F))return fail("Unsupported message style");
        int timeout=val("timeoutMs","0").toInt(&ok);
        if(!ok || timeout<0 || timeout>86400000)return fail("Invalid message timeout");
        if(dry)return count(0);
        if(!m_formHandler)return fail("MessageBoxEx requires the editor");
        auto result=m_formHandler({{"messageBox",true},{"style",style},{"title",val("title")},{"text",value},{"timeoutMs",timeout}},{});
        return result?output(result->value("button").toString()):fail("Message box unavailable");
    }
    if(t==A::InvokeDefaultHandler){
        if(context.currentForm.isEmpty() || val("form")!=context.currentForm || val("message").toUpper()!=context.currentMessage)
            return fail("Expected the current form and message");
        context.useDefault=true;
        return count(0);
    }
    if(t==A::ExitScript){
        m_returnValue=p.value("literalText").toBool()?p.value("value").toString():value;
        releaseInputs();
        setState(EngineState::Completed);
        return true;
    }
    if(t>=A::CreateObject && t<=A::OleRelease){
        const auto obj=val("object","obj").trimmed();
        if(obj.isEmpty())return fail("Missing COM object name");
        if(!dry && !context.automation)context.automation=std::make_unique<Automation>();
        if(t==A::CreateObject){
            const auto cls=val("progId").trimmed();
            if(cls.isEmpty())return fail("Missing ProgID");
            if(dry){context.simulatedObjects.insert(obj);return true;}
            return context.automation->create(obj,cls,detail);
        }
        if(t==A::OleRelease)
            return (dry?context.simulatedObjects.remove(obj):context.automation->release(obj)) || fail("Unknown COM object");
        QString flag=t==A::OleGetProperty?"get":t==A::OleSetProperty?"put":val("flag","method").toLower();
        if(flag=="1")flag="method";
        if(flag=="2")flag="get";
        if(flag=="4")flag="put";
        if(flag=="8")flag="putref";
        if(flag=="3")flag="auto";
        if(flag!="method" && flag!="get" && flag!="put" && flag!="putref" && flag!="auto")
            return fail("Expected method, get, put, putref or auto");
        auto doc=QJsonDocument::fromJson(p.value("params","[]").toString().toUtf8());
        if(!doc.isArray() || doc.array().size()>64 || ((flag=="put" || flag=="putref") && doc.array().isEmpty()))
            return fail("Expected a JSON array of up to 64 COM arguments");
        QJsonArray args;
        for(auto item:doc.array()){
            if(item.isObject()){
                auto tag=item.toObject();
                if(tag.size()!=1)return fail("Invalid COM argument");
                if(tag.value("object").isString()){
                    auto ref=expandVariables(tag.value("object").toString());
                    if(ref.isEmpty() || (dry && !context.simulatedObjects.contains(ref)))return fail("Unknown COM reference");
                    tag["object"]=ref;
                }else if(!tag.value("missing").toBool() && !tag.value("empty").toBool())return fail("Unknown COM argument tag");
                args.append(tag);
            }else if(item.isArray()){
                auto array=item.toArray();
                if(array.size()>65536)return fail("COM array too large");
                QJsonArray expanded;
                for(auto v:array){
                    if(v.isObject() || v.isArray())return fail("Expected flat COM array");
                    expanded.append(v.isString()?QJsonValue(expandVariables(v.toString())):v);
                }
                args.append(expanded);
            }else if(item.isString())args.append(expandVariables(item.toString()));
            else args.append(item);
        }
        auto member=val("member").trimmed();
        auto dest=p.value("var").toString().trimmed();
        if(member.isEmpty() || (flag=="get" && dest.isEmpty()))return fail("Missing COM member or result variable");
        QString result;
        if(dry){
            if(!context.simulatedObjects.contains(obj))return fail("Unknown COM object");
            detail="Simulated only. COM not invoked";
        }else if(!context.automation->invoke(obj,member,flag,args,dest,result,detail))return false;
        if(!dest.isEmpty())return output(result);
        return true;
    }
    if(t==A::GetCurrentDirectory)return output(m_baseDir.isEmpty()?QDir::currentPath():m_baseDir);
    if(t==A::GetCurrentDateTime || t==A::Tomorrow || t==A::Yesterday)
        return output(QDateTime::currentDateTime().addDays(t==A::Tomorrow?1:(t==A::Yesterday?-1:0)).toString(Qt::ISODate));
    if(t==A::GetCurrentRepeat)return count(m_iteration);
    if(t==A::GetCurrentLoopIndex){
        if(m_loopStack.isEmpty())return count(0);
        const auto& loop=m_loopStack.last();
        if(!loop.items.isEmpty())return count(loop.iterationsDone);
        return loop.isWhile?count(loop.iterationsDone+1):output(QString::number(loop.current,'g',15));
    }
    if(t==A::GetTickCount){QElapsedTimer clock;clock.start();return output(QString::number(clock.msecsSinceReference()));}
    if(t==A::GetMousePositionX || t==A::GetMousePositionY){
        if(!m_platform.input)return fail("Input unavailable");
        auto pos=m_platform.input->cursorPos();
        return count(t==A::GetMousePositionX?pos.x():pos.y());
    }
    if(t==A::ListWindows){
        if(!m_platform.windows)return fail("Windows unavailable");
        QStringList titles;
        for(const auto& w:m_platform.windows->listWindows())if(w.visible)titles.append(w.title);
        return output(titles.join("\n"));
    }
    if(t==A::GetFileCreationTime || t==A::GetFileLastModifyTime){
        if(dry)return output({});
        QFileInfo file(path);
        auto date=t==A::GetFileCreationTime?file.birthTime():file.lastModified();
        return date.isValid()?output(date.toString(Qt::ISODate)):fail("File timestamp unavailable");
    }
    if(t==A::SetFileCreationTime || t==A::SetFileLastModifyTime){
        QDateTime dt=QDateTime::fromString(value.trimmed(),Qt::ISODate);
        if(!dt.isValid()) dt=QDateTime::fromString(value.trimmed(),QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        if(!dt.isValid())return fail("Invalid date/time (expected ISO 8601 or yyyy-MM-dd HH:mm:ss)");
        if(dry) return true;
        QString filePath=path.trimmed();
        if(filePath.isEmpty())return fail("File path required");
        if(!m_baseDir.isEmpty() && QFileInfo(filePath).isRelative()) filePath=QDir(m_baseDir).filePath(filePath);
        QFile f(filePath);
        if(!f.exists())return fail("File not found: "+filePath);
        if(!f.open(QIODevice::ReadWrite | QIODevice::ExistingOnly))return fail("Cannot open file: "+f.errorString());
        const bool ok=f.setFileTime(dt,t==A::SetFileCreationTime?QFileDevice::FileBirthTime:QFileDevice::FileModificationTime);
        f.close();
        return ok || fail("Setting file timestamp is not supported on this filesystem");
    }
    if(t==A::GetImageWidth || t==A::GetImageHeight){
        if(context.images.contains(path)){
            const auto& im=context.images[path];
            return count(t==A::GetImageWidth?im.width():im.height());
        }
        if(dry)return count(0);
        auto size=QImageReader(path).size();
        if(!size.isValid())return fail("Invalid or missing image");
        return count(t==A::GetImageWidth?size.width():size.height());
    }
    if(t==A::GetClipboardHtml || t==A::SetClipboardHtml){
        if(dry){
            if(t==A::GetClipboardHtml)return output(context.html);
            context.html=value;return true;
        }
        auto* clipboard=QGuiApplication::clipboard();
        if(!clipboard)return fail("Clipboard unavailable");
        if(t==A::GetClipboardHtml)return output(clipboard->mimeData()?clipboard->mimeData()->html():QString());
        auto* mime=new QMimeData;mime->setHtml(value);clipboard->setMimeData(mime);return true;
    }
    if(t>=A::TimeSpanDays && t<=A::TimeSpanSeconds){
        bool ok=false;auto ms=value.toLongLong(&ok);
        if(!ok)return fail("Expected milliseconds");
        auto unit=t==A::TimeSpanDays?86400000:t==A::TimeSpanHours?3600000:t==A::TimeSpanMinutes?60000:1000;
        return output(QString::number(ms/unit));
    }
    if(t==A::EndWindow && !context.forms.contains(val("form","dialog")))return true;
    if(t==A::GetDlgCtrlID)return output(context.currentControl);
    if((t>=A::SetWindowCommandHandler && t<=A::SetWindowColors) || t==A::EnableControl){
        const auto form=val("form","dialog"),id=val("id");
        if(!context.forms.contains(form))return fail("Unknown form");
        auto& root=context.forms[form];
        if(t==A::SetWindowCommandHandler || t==A::SetWindowMessageHandler){
            const auto key=t==A::SetWindowCommandHandler?"command:"+id:val("message").toUpper();
            if(path.isEmpty() || key.isEmpty() || key=="command:")return fail("Handler and event required");
            auto handlers=root.value("handlers").toMap();
            handlers[key]=path;
            root["handlers"]=handlers;
            return true;
        }
        auto list=root.value("controls").toList();
        for(int i=0;i<list.size();++i){
            auto c=list[i].toMap();
            if(c["id"]!=id)continue;
            if(t==A::GetWindowText)return output(c["value"].toString());
            if(t==A::SetWindowText)c["value"]=value;
            if(t==A::EnableControl)c["enabled"]=val("visible","1").toInt()!=0;
            if(t==A::ShowControl)c["visible"]=val("visible","1").toInt()!=0;
            if(t==A::SetFocusControl)root["focus"]=id;
            if(t==A::SetWindowColors){
                for(auto key:{"foreground","background"}){
                    QColor color(val(key));
                    if(!color.isValid())return fail("Invalid control color");
                    c[key]=color.name();
                }
            }
            if(t==A::SetWindowPos || t==A::SetWindowSize){
                bool pos=t==A::SetWindowPos;
                for(auto key:{pos?"x":"width",pos?"y":"height"}){
                    bool ok=false;int v=val(key).toInt(&ok);
                    if(!ok || v<(pos?0:1) || v>8192)return fail("Invalid control geometry");
                    c[key]=v;
                }
            }
            list[i]=c;root["controls"]=list;
            return true;
        }
        return fail("Unknown control ID: "+id);
    }
    if(t>=A::CreateWindow && t<=A::EndWindow){
        const auto form=val("form","dialog");
        if(form.isEmpty())return fail("Missing form name");
        const bool parent=t==A::CreateWindow || t==A::CreateDialog;
        if(!parent && !context.forms.contains(form))return fail("Unknown form");
        if(t==A::EndWindow){
            if(context.activeForms.contains(form))context.closing.insert(form);
            else context.forms.remove(form);
            return true;
        }
        if(context.activeForms.contains(form))return fail("Form already active");
        if(t==A::RunModalWindow){
            auto spec=context.forms.value(form);
            QVariantMap values;
            QString selected;
            for(const auto& item:spec.value("controls").toList()){
                auto c=item.toMap();
                if(c["type"]=="CreateEdit")values[c["var"].toString()]=c["value"];
                if(c["type"]=="CreateButton" && selected.isEmpty())selected=c["id"].toString();
            }
            if(!dry){
                if(!m_formHandler)return fail("RunModalWindow needs the editor");
                bool handlerError=false;
                FormDispatch dispatch=[&](const QString& event,const QString& id,const QVariantMap& fields,const QString& data)->QVariantMap{
                    if(handlerError || m_stopRequested.load())return {{"abort",true}};
                    if(!context.forms.contains(form))return {{"close",true}};
                    auto current=context.forms.value(form);
                    const auto handlers=current.value("handlers").toMap();
                    auto file=handlers.value(event).toString();
                    if(event=="WM_COMMAND" && handlers.contains("command:"+id))
                        file=handlers.value("command:"+id).toString();
                    if(file.isEmpty())return {};
                    auto controls=current.value("controls").toList();
                    for(auto& item:controls){
                        auto control=item.toMap();
                        const auto var=control.value("var").toString();
                        if(!var.isEmpty() && fields.contains(var)){
                            control["value"]=fields.value(var);
                            item=control;
                            setVariable(var,fields.value(var).toString());
                        }
                    }
                    current["controls"]=controls;
                    current.remove("focus");
                    context.forms[form]=current;
                    const auto oldForm=context.currentForm,oldMessage=context.currentMessage;
                    const bool oldDefault=context.useDefault;
                    context.currentForm=form;
                    context.currentMessage=event;
                    context.useDefault=false;
                    auto old=context.currentControl;
                    context.currentControl=id;
                    setVariable("Window",form);
                    setVariable("WParam",id);
                    setVariable("LParam",data);
                    setVariable("WindowMessage",event);
                    setVariable("ControlID",id);
                    setVariable("MessageValue",data);
                    bool ok=runSubscript(file,id,{},false,detail);
                    const bool useDefault=context.useDefault;
                    context.useDefault=oldDefault;
                    context.currentForm=oldForm;
                    context.currentMessage=oldMessage;
                    context.currentControl=old;
                    if(!ok){handlerError=true;return {{"abort",true}};}
                    if(!context.forms.contains(form))return {{"close",true}};
                    if(context.closing.contains(form))return {{"close",true}};
                    auto refreshed=context.forms.value(form);
                    refreshed["useDefault"]=useDefault;
                    return refreshed;
                };
                context.activeForms.insert(form);
                auto result=m_formHandler(spec,dispatch);
                context.activeForms.remove(form);
                if(context.closing.remove(form))context.forms.remove(form);
                if(handlerError)return false;
                if(!result)return fail("Dialog cancelled");
                selected=result->value("button").toString();
                values=result->value("fields").toMap();
            }
            if(context.forms.contains(form)){
                auto list=context.forms.value(form).value("controls").toList();
                for(auto& item:list){
                    auto c=item.toMap();auto k=c.value("var").toString();
                    if(!k.isEmpty() && values.contains(k)){c["value"]=values[k];item=c;}
                }
                context.forms[form]["controls"]=list;
            }
            for(auto it=values.cbegin();it!=values.cend();++it)setVariable(it.key(),it.value().toString());
            return output(selected.isEmpty()?"OK":selected);
        }
        QVariantMap spec;
        for(auto key:{"x","y","width","height"}){
            bool ok=false;
            const auto v=val(key,key[0]=='w'?(parent?"400":"140"):key[0]=='h'?(parent?"240":"28"):"12").toInt(&ok);
            if(!ok || v<0 || v>8192 || ((key[0]=='w'||key[0]=='h') && v<1))return fail("Invalid control geometry");
            spec[key]=v;
        }
        spec["type"]=actionTypeToString(t);
        if(parent){
            spec["title"]=val("title",form);
            context.forms[form]=spec;return true;
        }
        auto& root=context.forms[form];
        auto list=root.value("controls").toList();
        if(list.size()>=256)return fail("Too many controls");
        auto id=val("id");
        if(id.isEmpty())return fail("Missing control ID");
        for(const auto& it:list)if(it.toMap().value("id")==id)return fail("Duplicate control ID");
        spec["id"]=id;spec["value"]=value;spec["path"]=path;
        if(t==A::CreateEdit){
            auto var=p.value("var").toString();
            if(!QRegularExpression("^[A-Za-z0-9_]+$").match(var).hasMatch())return fail("Invalid field variable");
            spec["var"]=var;
        }
        list.append(spec);
        root["controls"]=list;
        return true;
    }
    if(t>=A::DateTime && t<=A::DayOfWeek){
        auto date=QDateTime::currentDateTime();
        if(t==A::DateTime && !val("year").isEmpty()){
            int parts[6]={};
            int i=0;
            for(auto key:{"year","month","day","hour","minute","second"}){
                bool ok=false;
                parts[i++]=val(key,"0").toInt(&ok);
                if(!ok)return fail("Expected numeric date/time component");
            }
            date=QDateTime(QDate(parts[0],parts[1],parts[2]),QTime(parts[3],parts[4],parts[5]));
        }
        if(t==A::DateTimeFromString){
            date=QDateTime::fromString(value,val("format","yyyy-MM-dd HH:mm:ss"));
            if(!date.isValid() && !p.contains("format"))date=QDateTime::fromString(value,Qt::ISODate);
        }
        else if(t!=A::DateTime && !value.isEmpty())date=QDateTime::fromString(value,Qt::ISODate);
        if(!date.isValid())return fail("Invalid date or time");
        if(t==A::DateTimeGetYear)return count(date.date().year());
        if(t==A::DateTimeGetMonth)return count(date.date().month());
        if(t==A::DateTimeGetDay)return count(date.date().day());
        if(t==A::DayOfWeek)return count(date.date().dayOfWeek());
        if(t==A::DateTimeGetHour)return count(date.time().hour());
        if(t==A::DateTimeGetMinute)return count(date.time().minute());
        if(t==A::DateTimeGetSecond)return count(date.time().second());
        return output(date.toString(Qt::ISODate));
    }
    if(t>=A::CreateRect && t<=A::Rect_SetHeight){
        if(t==A::CreateRect){
            QMap<QString,int> rect;
            for(auto k:{"x","y","width","height"}){
                bool ok=false;int v=val(k,"0").toInt(&ok);
                if(!ok || (v<0 && (k[0]=='w' || k[0]=='h')))return fail("Invalid rectangle");
                rect[k]=v;
            }
            context.rectangles[name]=rect;return true;
        }
        if(!context.rectangles.contains(name))return fail("Unknown rectangle");
        auto key=actionTypeToString(t).mid(8).toLower();
        auto& rect=context.rectangles[name];
        if(t<=A::Rect_GetHeight)return count(rect.value(key));
        bool ok=false;int v=value.toInt(&ok);
        if(!ok || (v<0 && (key=="width" || key=="height")))return fail("Invalid rectangle dimension");
        rect[key]=v;return true;
    }
    if(t==A::CharToNumber){
        auto chars=value.toStdU32String();
        return chars.empty()?fail("Expected a character"):count(chars.front());
    }
    if(t==A::NumberToChar){
        bool ok=false;char32_t code=value.toUInt(&ok);
        if(!ok || code>0x10ffff || (code>=0xd800 && code<=0xdfff))return fail("Invalid Unicode character");
        return output(QString::fromUcs4(&code,1));
    }
    if(t==A::CompareString){int cmp=value.compare(val("search"));return count((cmp>0)-(cmp<0));}
    if(t==A::Array_Print)return output(m_arrays.value(name).join("\n"));
    if(t==A::GetFileSize){
        if(dry)return m_mockFiles.contains(path)?count(m_mockFiles.value(path).toUtf8().size()):fail("File not simulated");
        QFileInfo info(path);return info.isFile()?count(info.size()):fail("File not found");
    }
    if(t==A::GetScriptArgument)return output(m_scriptArgument);
    if(t==A::GetWindowTitle)return m_platform.windows && output(m_platform.windows->foregroundWindowTitle());
    if(t==A::GetScreenWidth || t==A::GetScreenHeight){
        if(!m_platform.screen)return fail("Screen unavailable");
        auto area=m_platform.screen->virtualScreenGeometry();
        return count(t==A::GetScreenWidth?area.width():area.height());
    }
    if(t>=A::Array_Create && t<=A::Array_Sort) {
        if(name.isEmpty())return fail("Array name is empty");
        auto& list=m_arrays[name];
        bool ok=false;
        int i=val("index","0").toInt(&ok);
        if(t==A::Array_Create || t==A::Array_Clear)list.clear();
        else if(t==A::Array_GetSize)return count(list.size());
        else if(t==A::Array_Pop) {
            if(list.empty())return fail("Empty array");
            if(!output(list.last()))return false;
            list.removeLast();
        } else if(t==A::Array_Push)list.append(value);
        else if(t==A::Array_Sort) {
            bool numeric=p.value("numeric").toBool(),desc=p.value("descending").toBool();
            if(numeric) for(const auto& item:list) {
                if(!std::isfinite(item.toDouble(&ok)) || !ok)return fail("Not a numeric array");
            }
            std::stable_sort(list.begin(),list.end(),[&](const QString& l,const QString& r){
                if(numeric)return desc?l.toDouble()>r.toDouble():l.toDouble()<r.toDouble();
                return desc?l>r:l<r;
            });
        } else {
            if(!ok || i<0 || i>list.size() || (i==list.size() && t!=A::Array_Insert))return fail("Index out of range");
            if(t==A::Array_Set)list[i]=value;
            if(t==A::Array_Get)return output(list.at(i));
            if(t==A::Array_Insert)list.insert(i,value);
            if(t==A::Array_Remove)list.removeAt(i);
        }
        setVariable(name+"_len",QString::number(list.size()));return true;
    }
    if(t>=A::NamedData_Create && t<=A::NamedData_FromJSON) {
        auto& map=context.maps[name];
        const QString key=val("key");
        if(t==A::NamedData_FromJSON) {
            auto doc=QJsonDocument::fromJson(value.toUtf8());
            if(!doc.isObject())return fail("Expected a JSON object");
            map=doc.object();
        } else if(t==A::NamedData_ToJSON)return output(QString::fromUtf8(QJsonDocument(map).toJson(QJsonDocument::Compact)));
        else if(t==A::NamedData_Set)map.insert(key,value);
        else if(t==A::NamedData_Get) {
            auto v=map.value(key);
            if(v.isUndefined())return fail("Unknown key");
            if(v.isObject() || v.isArray())return output(QString::fromUtf8(QJsonDocument::fromVariant(v.toVariant()).toJson(QJsonDocument::Compact)));
            return output(v.toVariant().toString());
        } else if(t==A::NamedData_GetSize)return count(map.size());
        else if(t==A::NamedData_HasKey)return count(map.contains(key));
        else if(t==A::NamedData_Remove)map.remove(key);
        else if(t==A::NamedData_GetNames) {
            const auto dest=val("array","keys");
            m_arrays[dest]=map.keys();setVariable(dest+"_len",QString::number(map.size()));
        } else map={};
        return true;
    }
    if(t>=A::Database_Connect && t<=A::Database_Close) {
        const auto key=val("db","db");
        if(t==A::Database_Close){context.connections.remove(key);return true;}
        if(t<=A::Database_ConnectSQLite) {
            auto c=std::make_shared<Connection>();
            if(!dry) {
                const bool sqlite=t==A::Database_ConnectSQLite;
                auto db=QSqlDatabase::addDatabase(sqlite?"QSQLITE":"QODBC",c->id);
                db.setDatabaseName(sqlite?path:val("dsn"));
                if(db.databaseName().isEmpty() || !db.open())return fail(db.lastError().text());
            }
            context.connections.insert(key,c);return true;
        }
        auto c=context.connections.value(key);
        if(!c)return fail("Database is not connected");
        if(dry) {
            detail="[dry] SQL skipped";
            if(t==A::Database_GetField)return output("");
            if(t==A::Database_RecordSetEOF || t==A::Database_RecordSetGetFieldCount)return count(t==A::Database_RecordSetEOF);
            return true;
        }
        if(t==A::Database_Execute) {
            c->query=QSqlQuery(QSqlDatabase::database(c->id));
            c->row=false;
            c->query.setForwardOnly(true);
            if(!c->query.exec(val("sql")))return fail(c->query.lastError().text());
            c->row=c->query.isSelect() && c->query.next();
        } else if(t==A::Database_RecordSetEOF)return count(!c->row);
        else if(t==A::Database_RecordSetMoveNext)c->row=c->query.next();
        else if(t==A::Database_RecordSetGetFieldCount)return count(c->query.record().count());
        else {
            bool ok=false;
            auto col=val("column","0");
            int i=col.toInt(&ok);
            if(!ok)i=c->query.record().indexOf(col);
            if(!c->row || i<0 || i>=c->query.record().count())return fail("No current row or field");
            return output(c->query.value(i).toString());
        }
        return !c->query.lastError().isValid() || fail(c->query.lastError().text());
    }
    if(t>=A::XLS_Open && t<=A::XLS_SheetColumnCount) {
        const auto id=val("book","book"),tab=val("sheet","Sheet1");
        if(t==A::XLS_Open || t==A::XLS_Save) {
            if(!path.endsWith(".xlsx",Qt::CaseInsensitive))return fail("Expected .xlsx");
            if(t==A::XLS_Open) {
                QByteArray bytes;
                if(dry)bytes=m_mockFiles.value(path).toLatin1();
                else {
                    QFile f(path);
                    if(!f.open(QIODevice::ReadOnly) || f.size()>64*1024*1024)return fail("Cannot open workbook");
                    bytes=f.readAll();
                }
                Workbook book;
                if(!book.read(bytes,detail))return false;
                context.books[id]=book;return true;
            }
            auto bytes=context.books.value(id).write(detail);
            if(bytes.isEmpty())return false;
            const bool replace=p.value("overwrite").toBool();
            if(dry){
                if(!replace && m_mockFiles.contains(path))return fail("File exists");
                m_mockFiles[path]=QString::fromLatin1(bytes);return true;
            }
            if(!replace) {
                QFile f(path);
                if(!f.open(QIODevice::WriteOnly|QIODevice::NewOnly))return fail(f.errorString());
                if(f.write(bytes)!=bytes.size() || !f.flush()){f.remove();return fail("Write failed");}
                return true;
            }
            QSaveFile f(path);
            if(!f.open(QIODevice::WriteOnly) || f.write(bytes)!=bytes.size() || !f.commit())return fail(f.errorString());
            return true;
        }
        if(t==A::XLS_Create) {
            Workbook fresh;
            if(!fresh.add(tab))return fail("Invalid sheet name");
            context.books[id]=fresh;return true;
        }
        if(!context.books.contains(id))return fail("Unknown workbook");
        auto& book=context.books[id];
        if(t==A::XLS_AddSheet)return book.add(tab) || fail("Invalid or duplicate sheet");
        const auto sheetName=tab.isEmpty()?book.order.first():tab;
        if(!book.sheets.contains(sheetName))return fail("Unknown sheet");
        if(t==A::XLS_DelSheet) {
            if(book.order.size()==1)return fail("Cannot delete the last sheet");
            book.order.removeAll(sheetName);book.sheets.remove(sheetName);return true;
        }
        auto& sheet=book.sheets[sheetName];
        int r=val("row","1").toInt(),c=val("col","1").toInt();
        if(r<1 || r>1048576 || c<1 || c>16384)return fail("Invalid cell");
        if(t==A::XLS_GetCell)return output(sheet.value({r,c}));
        if(t==A::XLS_SetCell){sheet.insert({r,c},value);return true;}
        bool byRow=t==A::XLS_DelRow || t==A::XLS_GetRow || t==A::XLS_SetRow;
        if(t==A::XLS_DelRow || t==A::XLS_DelColumn) {
            Workbook::Sheet next;
            for(auto it=sheet.cbegin();it!=sheet.cend();++it) {
                auto pos=it.key();
                int& axis=byRow?pos.first:pos.second;
                if(axis==(byRow?r:c))continue;
                if(axis>(byRow?r:c))--axis;
                next.insert(pos,it.value());
            }
            sheet=std::move(next);return true;
        }
        auto pos=[&](int i){return byRow?qMakePair(r,i):qMakePair(i,c);};
        if(t==A::XLS_SetRow || t==A::XLS_SetColumn) {
            if(!m_arrays.contains(name) || m_arrays.value(name).size()>(byRow?16384:1048576))return fail("Missing or oversized array");
            int i=0;
            for(const auto& item:std::as_const(m_arrays[name]))sheet.insert(pos(++i),item);
            return true;
        }
        int rows=0,cols=0;
        for(auto it=sheet.cbegin();it!=sheet.cend();++it) {
            rows=qMax(rows,it.key().first);cols=qMax(cols,it.key().second);
        }
        if(t==A::XLS_SheetRowCount)return count(rows);
        if(t==A::XLS_SheetColumnCount)return count(cols);
        QStringList items;
        for(int i=1;i<=(byRow?cols:rows);++i) items.append(sheet.value(pos(i)));
        m_arrays[name]=items;setVariable(name+"_len",QString::number(items.size()));return true;
    }
    if(t==A::InputPara) {
        if(dry)return output(value);
        if(!m_inputHandler)return fail("InputPara requires the interactive editor");
        auto answer=m_inputHandler(val("prompt"),value);
        return answer?output(*answer):fail("Input cancelled");
    }
    if(t==A::HttpGet) {
        const QString urlStr=val("url").trimmed();
        const QUrl url(urlStr);
        if(!url.isValid() || (url.scheme().compare("http",Qt::CaseInsensitive)!=0 &&
            url.scheme().compare("https",Qt::CaseInsensitive)!=0) || url.host().isEmpty())
            return fail("HttpGet requires a valid http:// or https:// URL");
        bool ok=false;
        const int timeout=val("timeoutMs","15000").toInt(&ok);
        if(!ok || timeout<100 || timeout>300000)return fail("Invalid HTTP timeout (100..300000 ms)");
        if(dry)return output(m_mockFiles.value(urlStr));
        QNetworkAccessManager nam;
        QNetworkRequest req(url);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
        req.setTransferTimeout(timeout);
        req.setHeader(QNetworkRequest::UserAgentHeader,QStringLiteral("OpenAMK/" OPENAMK_VERSION));
        QNetworkReply* reply=nam.get(req);
        constexpr qint64 kMaxBytes=8LL*1024*1024;
        QByteArray body;
        bool tooLarge=false;
        bool interrupted=false;
        // Drain whatever Qt has buffered and enforce the cap immediately. This is
        // also called from readyRead so that a response arriving while playback
        // is paused cannot grow the reply buffer without bound.
        const auto drain=[&]{
            if(tooLarge) return;
            const QByteArray chunk=reply->readAll();
            if(chunk.isEmpty()) return;
            if(body.size()+chunk.size()>kMaxBytes) { tooLarge=true; return; }
            body.append(chunk);
        };
        // The reply owns this connection, and it is disconnected explicitly
        // before the captured locals go out of scope.
        QObject::connect(reply,&QNetworkReply::readyRead,reply,[&]{
            drain();
            if(tooLarge) reply->abort();
        });
        // Wait through the engine service loop rather than a nested QEventLoop:
        // waitInterval() polls hotkeys, honors pause and playback deadline, and
        // stops promptly without busy-spinning. The transfer timeout remains
        // enforced by QNetworkRequest::setTransferTimeout().
        while(!reply->isFinished() && !tooLarge) {
            drain();
            if(tooLarge) break;
            if(!waitInterval(25)) { interrupted=true; break; }
        }
        QObject::disconnect(reply,&QNetworkReply::readyRead,nullptr,nullptr);
        const auto err=reply->error();
        const QString errStr=reply->errorString();
        // A reply can finish without a final readyRead, so drain once more and
        // apply the same cap to those bytes.
        if(!tooLarge) drain();
        if(!reply->isFinished()) reply->abort();
        reply->deleteLater();
        if(interrupted || m_stopRequested.load() || playbackExpired())return false;
        if(tooLarge)return fail("HTTP response exceeded 8 MiB limit");
        if(err!=QNetworkReply::NoError)return fail("HTTP GET failed: "+errStr);
        return output(QString::fromUtf8(body));
    }
    if(t==A::ConfirmBox || t==A::InputBox || t==A::InputBoxMultiLine || t==A::InputNumber || t==A::SelectList) {
        const QString title=val("title","OpenAMK");
        const QString prompt=val("prompt");
        if(t==A::SelectList) {
            const QString rawItems=val("items").trimmed();
            QStringList list;
            const auto doc=QJsonDocument::fromJson(rawItems.toUtf8());
            if(doc.isArray()) {
                for(const auto item:doc.array()) if(!item.toString().isEmpty()) list.append(item.toString());
            } else {
                const QChar sep=rawItems.contains('\n')?QChar('\n'):(rawItems.contains(';')?QChar(';'):QChar(','));
                for(const auto& part:rawItems.split(sep,Qt::SkipEmptyParts)) {
                    const auto trimmed=part.trimmed();
                    if(!trimmed.isEmpty()) list.append(trimmed);
                }
            }
            if(list.isEmpty())return fail("SelectList requires at least one item");
            if(dry)return output(!value.isEmpty() && list.contains(value)?value:list.first());
            if(!m_formHandler)return fail("SelectList requires the interactive editor");
            auto res=m_formHandler({{"dialogKind","select"},{"title",title},{"prompt",prompt},{"items",list},{"value",value}},{});
            if(!res || !res->value("accepted").toBool())return fail("Selection cancelled");
            return output(res->value("value").toString());
        }
        if(t==A::ConfirmBox) {
            if(dry)return output("1");
            if(!m_formHandler)return fail("ConfirmBox requires the interactive editor");
            auto res=m_formHandler({{"dialogKind","confirm"},{"title",title},{"prompt",prompt}},{});
            return res?output(res->value("value").toString()):fail("Dialog unavailable");
        }
        if(t==A::InputNumber) {
            const QString def=value.isEmpty()?QStringLiteral("0"):value;
            if(dry)return output(def);
            if(!m_formHandler)return fail("InputNumber requires the interactive editor");
            auto res=m_formHandler({{"dialogKind","number"},{"title",title},{"prompt",prompt},{"value",def}},{});
            if(!res || !res->value("accepted").toBool())return fail("Input cancelled");
            return output(res->value("value").toString());
        }
        if(dry)return output(value);
        if(!m_formHandler)return fail("Input dialog requires the interactive editor");
        auto res=m_formHandler({{"dialogKind",t==A::InputBoxMultiLine?"multiline":"input"},
                                {"title",title},{"prompt",prompt},{"value",value}},{});
        if(!res || !res->value("accepted").toBool())return fail("Input cancelled");
        return output(res->value("value").toString());
    }
    if(t==A::PlayRandomScript) {
        const QString rawPaths=val("paths").trimmed();
        QStringList candidates;
        const auto doc=QJsonDocument::fromJson(rawPaths.toUtf8());
        if(doc.isArray()) {
            for(const auto item:doc.array()) {
                const auto s=item.toString().trimmed();
                if(!s.isEmpty()) candidates.append(s);
            }
        } else {
            const QChar sep=rawPaths.contains('\n')?QChar('\n'):QChar(';');
            for(const auto& part:rawPaths.split(sep,Qt::SkipEmptyParts)) {
                const auto s=part.trimmed();
                if(!s.isEmpty()) candidates.append(s);
            }
        }
        if(candidates.isEmpty())return fail("PlayRandomScript requires at least one script path");
        const int pick=QRandomGenerator::global()->bounded(candidates.size());
        return runSubscript(candidates.at(pick),val("argument"),p.value("var").toString().trimmed(),
                            m_debugMode && m_stepIntoRequested,detail);
    }
    if(t==A::MD5) {
        return output(QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(),QCryptographicHash::Md5).toHex()));
    }
    if(t==A::StringFormat) {
        const QString fmt=val("format");
        const QString rawParams=val("params","[]").trimmed();
        QStringList args;
        const auto doc=QJsonDocument::fromJson(rawParams.toUtf8());
        if(doc.isArray()) {
            for(const auto item:doc.array()) {
                if(item.isString()) args.append(item.toString());
                else if(item.isDouble()) args.append(QString::number(item.toDouble(),'g',15));
                else if(item.isBool()) args.append(item.toBool()?"true":"false");
                else if(item.isNull()) args.append(QString());
                else if(item.isArray()) args.append(QString::fromUtf8(QJsonDocument(item.toArray()).toJson(QJsonDocument::Compact)));
                else args.append(QString::fromUtf8(QJsonDocument(item.isObject()?item.toObject():QJsonObject{}).toJson(QJsonDocument::Compact)));
            }
        } else if(!rawParams.isEmpty()) {
            args.append(rawParams);
        }
        QString result;
        result.reserve(fmt.size()+32);
        int seqIdx=0;
        for(qsizetype i=0;i<fmt.size();++i) {
            const QChar ch=fmt.at(i);
            if(ch=='{' && i+2<fmt.size()) {
                const qsizetype close=fmt.indexOf('}',i+1);
                if(close>i+1) {
                    bool ok=false;
                    const int idx=fmt.mid(i+1,close-i-1).toInt(&ok);
                    if(ok && idx>=0 && idx<args.size()) {
                        result.append(args.at(idx));
                        i=close;
                        continue;
                    }
                }
            }
            if(ch=='%' && i+1<fmt.size()) {
                const QChar nxt=fmt.at(i+1);
                if(nxt=='%') { result.append('%'); ++i; continue; }
                if(nxt.isDigit() && nxt>'0') {
                    qsizetype end=i+1;
                    while(end<fmt.size() && fmt.at(end).isDigit()) ++end;
                    const int idx=fmt.mid(i+1,end-i-1).toInt()-1;
                    if(idx>=0 && idx<args.size()) {
                        result.append(args.at(idx));
                        i=end-1;
                        continue;
                    }
                }
                static const QRegularExpression pf(QStringLiteral("^%(?:\\.(\\d+))?([sdif])"));
                const auto m=pf.match(fmt.mid(i));
                if(m.hasMatch() && seqIdx<args.size()) {
                    const QString aVal=args.at(seqIdx++);
                    const QString spec=m.captured(2);
                    if(spec=="s") result.append(aVal);
                    else if(spec=="d" || spec=="i") result.append(QString::number(qRound64(aVal.toDouble())));
                    else {
                        const int prec=m.captured(1).isEmpty()?6:std::clamp(m.captured(1).toInt(),0,12);
                        result.append(QString::number(aVal.toDouble(),'f',prec));
                    }
                    i+=m.capturedLength()-1;
                    continue;
                }
            }
            result.append(ch);
        }
        return output(result);
    }
    if(t==A::PlaySound) {
        QString soundPath=path.trimmed();
        if(soundPath.isEmpty())return fail("PlaySound requires a file path");
        if(!m_baseDir.isEmpty() && QFileInfo(soundPath).isRelative()) {
            const QString cand=QDir(m_baseDir).filePath(soundPath);
            if(QFileInfo::exists(cand) || (dry && m_mockFiles.contains(cand))) soundPath=cand;
        }
        if(dry) return true;
        if(!QFileInfo::exists(soundPath))return fail("Sound file not found: "+soundPath);
#if defined(Q_OS_WIN)
        const std::wstring w=QDir::toNativeSeparators(soundPath).toStdWString();
        constexpr unsigned long kFlags=0x00020000UL|0x0001UL|0x0002UL; // SND_FILENAME | SND_ASYNC | SND_NODEFAULT
        if(!PlaySoundW(w.c_str(),nullptr,kFlags))
            return fail("Failed to play sound file");
        return true;
#elif defined(Q_OS_MACOS)
        return QProcess::startDetached(QStringLiteral("afplay"),{soundPath}) || fail("Failed to start afplay");
#else
        QString player=QStandardPaths::findExecutable(QStringLiteral("paplay"));
        if(player.isEmpty()) player=QStandardPaths::findExecutable(QStringLiteral("aplay"));
        if(player.isEmpty()) return fail("No audio player (paplay/aplay) found");
        return QProcess::startDetached(player,{soundPath}) || fail("Failed to start audio player");
#endif
    }
    if(t==A::TaskKill) {
        const QString proc=name.trimmed();
        static const QRegularExpression safeProc(QStringLiteral("^[A-Za-z0-9._ -]{1,128}$"));
        if(!safeProc.match(proc).hasMatch() || proc=="." || proc=="..")
            return fail("Invalid process name");
        if(dry) return true;
#if defined(Q_OS_WIN)
        const int code=QProcess::execute(QStringLiteral("taskkill"),{QStringLiteral("/IM"),proc,QStringLiteral("/F")});
        return code==0 || fail(QStringLiteral("taskkill failed (exit %1)").arg(code));
#elif defined(Q_OS_LINUX)
        // pkill -x compares against /proc/<pid>/comm, which the kernel truncates
        // to 15 characters, so process names longer than that can never match.
        // Scan /proc and compare the untruncated process identity instead:
        // comm (exact), executable basename, or argv[0] basename.
        const auto baseName=[](QString value) {
            value=value.trimmed();
            while(value.size()>1 && value.endsWith(QLatin1Char('/'))) value.chop(1);
            const int slash=value.lastIndexOf(QLatin1Char('/'));
            return slash>=0?value.mid(slash+1):value;
        };
        const qint64 self=static_cast<qint64>(::getpid());
        const QByteArray wanted=proc.toUtf8();
        QList<qint64> victims;
        const QStringList entries=QDir(QStringLiteral("/proc")).entryList(QDir::Dirs|QDir::NoDotAndDotDot);
        for(const QString& entry : entries) {
            bool isPid=false;
            const qint64 pid=entry.toLongLong(&isPid);
            if(!isPid || pid<=1 || pid==self) continue;
            const QString base=QStringLiteral("/proc/")+entry;
            bool matched=false;
            QFile commFile(base+QStringLiteral("/comm"));
            if(commFile.open(QIODevice::ReadOnly)) {
                QByteArray comm=commFile.readAll();
                while(comm.endsWith('\n')) comm.chop(1);
                matched=comm==wanted;
            }
            if(!matched) {
                QString exe=QFile::symLinkTarget(base+QStringLiteral("/exe"));
                const QString deletedSuffix=QStringLiteral(" (deleted)");
                if(exe.endsWith(deletedSuffix)) exe.chop(deletedSuffix.size());
                if(!exe.isEmpty()) matched=baseName(exe)==proc;
            }
            if(!matched) {
                QFile cmdline(base+QStringLiteral("/cmdline"));
                if(cmdline.open(QIODevice::ReadOnly)) {
                    const QByteArray raw=cmdline.readAll();
                    const int nul=raw.indexOf('\0');
                    const QString argv0=QString::fromLocal8Bit(nul>=0?raw.left(nul):raw);
                    if(!argv0.isEmpty()) matched=baseName(argv0)==proc;
                }
            }
            if(matched) victims.append(pid);
        }
        if(victims.isEmpty()) return fail(QStringLiteral("No matching process found: %1").arg(proc));
        bool signalled=false,denied=false;
        for(const qint64 pid : victims) {
            if(::kill(static_cast<pid_t>(pid),SIGTERM)==0) signalled=true;
            else if(errno==EPERM) denied=true;
        }
        if(!signalled) {
            if(denied) return fail(QStringLiteral("Permission denied while terminating %1").arg(proc));
            return fail(QStringLiteral("Process ended before it could be terminated: %1").arg(proc));
        }
        return true;
#else
        const int code=QProcess::execute(QStringLiteral("pkill"),{QStringLiteral("-x"),proc});
        return code==0 || fail(QStringLiteral("pkill failed (exit %1)").arg(code));
#endif
    }
    if(t==A::LoadImage) {
        const QString imgName=name.trimmed();
        if(imgName.isEmpty())return fail("Missing image name");
        QString filePath=path.trimmed();
        if(filePath.isEmpty())return fail("LoadImage requires a file path");
        if(!m_baseDir.isEmpty() && QFileInfo(filePath).isRelative()) {
            const QString cand=QDir(m_baseDir).filePath(filePath);
            if(QFileInfo::exists(cand)) filePath=cand;
        }
        QImageReader reader(filePath);
        const QSize sz=reader.size();
        if(!sz.isValid() || sz.width()<=0 || sz.height()<=0 || qint64(sz.width())*sz.height()>64LL*1024*1024)
            return fail("Invalid or oversized image file");
        QImage img=reader.read();
        if(img.isNull())return fail("Failed to load image: "+reader.errorString());
        context.images.insert(imgName,img.convertToFormat(QImage::Format_ARGB32));
        return true;
    }
    if(t==A::CreateImage) {
        const QString imgName=name.trimmed();
        if(imgName.isEmpty())return fail("Missing image name");
        bool wOk=false,hOk=false;
        const int w=val("width","100").toInt(&wOk), h=val("height","100").toInt(&hOk);
        if(!wOk || !hOk || w<=0 || h<=0 || w>8192 || h>8192)return fail("Invalid image dimensions (1..8192)");
        const QString bgStr=val("background","#ffffff").trimmed();
        const QColor bg=bgStr.compare("transparent",Qt::CaseInsensitive)==0?QColor(Qt::transparent):QColor(bgStr);
        if(!bg.isValid())return fail("Invalid background color");
        QImage img(w,h,QImage::Format_ARGB32);
        img.fill(bg);
        context.images.insert(imgName,std::move(img));
        return true;
    }
    if(t==A::CopyImage) {
        const QString srcName=val("src").trimmed(), dstName=val("dest").trimmed();
        if(!context.images.contains(srcName))return fail("Unknown source image: "+srcName);
        if(dstName.isEmpty())return fail("Missing destination image name");
        bool xOk=false,yOk=false;
        const int dx=val("x","0").toInt(&xOk), dy=val("y","0").toInt(&yOk);
        if(!xOk || !yOk)return fail("Invalid copy coordinates");
        const QImage srcImg=context.images.value(srcName);
        if(!context.images.contains(dstName)) {
            if(dx==0 && dy==0) {
                context.images.insert(dstName,srcImg.copy());
                return true;
            }
            return fail("Unknown destination image: "+dstName);
        }
        QImage dstImg=context.images.value(dstName).convertToFormat(QImage::Format_ARGB32);
        QPainter painter(&dstImg);
        painter.drawImage(dx,dy,srcImg);
        painter.end();
        context.images.insert(dstName,std::move(dstImg));
        return true;
    }
    if(t==A::GetSubImage) {
        const QString srcName=val("src").trimmed(), dstName=val("dest").trimmed();
        if(!context.images.contains(srcName))return fail("Unknown source image: "+srcName);
        if(dstName.isEmpty())return fail("Missing destination image name");
        bool xOk=false,yOk=false,wOk=false,hOk=false;
        const int sx=val("x","0").toInt(&xOk), sy=val("y","0").toInt(&yOk);
        const int sw=val("width","32").toInt(&wOk), sh=val("height","32").toInt(&hOk);
        if(!xOk || !yOk || !wOk || !hOk || sw<=0 || sh<=0)return fail("Invalid sub-image rectangle");
        const QImage& srcImg=context.images[srcName];
        const QRect area=QRect(sx,sy,sw,sh).intersected(srcImg.rect());
        if(area.isEmpty())return fail("Sub-image rectangle is outside source bounds");
        context.images.insert(dstName,srcImg.copy(area));
        return true;
    }
    if(t==A::SaveImage) {
        const QString imgName=name.trimmed();
        if(!context.images.contains(imgName))return fail("Unknown image: "+imgName);
        QString filePath=path.trimmed();
        if(filePath.isEmpty())return fail("SaveImage requires an output file path");
        if(!m_baseDir.isEmpty() && QFileInfo(filePath).isRelative()) filePath=QDir(m_baseDir).filePath(filePath);
        const bool overwrite=p.value("overwrite").toBool();
        if(dry) {
            if(!overwrite && m_mockFiles.contains(filePath))return fail("Image file already exists");
            m_mockFiles.insert(filePath,QStringLiteral("<image:%1x%2>").arg(context.images[imgName].width()).arg(context.images[imgName].height()));
            return true;
        }
        if(!overwrite && QFileInfo::exists(filePath))return fail("Image file already exists (enable overwrite to replace)");
        const QFileInfo fi(filePath);
        if(!QDir().mkpath(fi.absolutePath()))return fail("Cannot create output directory");
        if(!context.images[imgName].save(filePath))return fail("Failed to save image to "+filePath);
        return true;
    }
    if(t==A::GetClipboardImage) {
        const QString imgName=name.trimmed();
        if(imgName.isEmpty())return fail("Missing image name");
        if(dry) {
            if(context.mockClipboardImage.isNull())return fail("Clipboard does not contain an image");
            context.images.insert(imgName,context.mockClipboardImage.copy());
            return true;
        }
        auto* cb=QGuiApplication::clipboard();
        if(!cb)return fail("Clipboard unavailable");
        const QImage img=cb->image();
        if(img.isNull())return fail("Clipboard does not contain an image");
        context.images.insert(imgName,img.convertToFormat(QImage::Format_ARGB32));
        return true;
    }
    if(t==A::SetClipboardImage) {
        const QString imgName=name.trimmed();
        if(!context.images.contains(imgName))return fail("Unknown image: "+imgName);
        if(dry) {
            context.mockClipboardImage=context.images.value(imgName).copy();
            return true;
        }
        auto* cb=QGuiApplication::clipboard();
        if(!cb)return fail("Clipboard unavailable");
        cb->setImage(context.images.value(imgName));
        return true;
    }
    if(t==A::CaptureWindow) {
        const QString imgName=name.trimmed(), winTitle=val("title").trimmed();
        if(imgName.isEmpty() || winTitle.isEmpty())return fail("CaptureWindow requires title and image name");
        if(!m_platform.windows || !m_platform.screen)return fail("Window or screen backend unavailable");
        const uint64_t handle=windowTarget(a,winTitle);
        if(!handle)return fail("Window not found: "+winTitle);
        QRect geom;
        for(const auto& w:m_platform.windows->listWindows()) {
            if(w.handle==handle){ geom=w.geometry; break; }
        }
        if(geom.isEmpty())return fail("Window geometry is empty");
        const QImage cap=m_platform.screen->capture(geom);
        if(cap.isNull())return fail("Failed to capture window");
        context.images.insert(imgName,cap.convertToFormat(QImage::Format_ARGB32));
        return true;
    }
    if(t==A::OpenProcess || t==A::CloseProcess || t==A::GetModuleBaseAddress ||
       t==A::ReadProcessMemoryInt || t==A::ReadProcessMemoryByte ||
       t==A::WriteProcessMemoryInt || t==A::WriteProcessMemoryByte) {
        const QString slotName=val("proc","proc").trimmed();
        if(slotName.isEmpty())return fail("Missing process variable name");
        if(t==A::OpenProcess) {
            const QString target=name.trimmed();
            if(target.isEmpty())return fail("OpenProcess requires process name or PID");
            auto slot=std::make_shared<ProcessSlot>();
            if(dry) {
                slot->mockMem=QByteArray(65536,'\0');
                context.processes.insert(slotName,std::move(slot));
                return true;
            }
            QString err;
            slot->handle=winextras::openProcessByNameOrPid(target,&err);
            if(!slot->handle)return fail(err);
            context.processes.insert(slotName,std::move(slot));
            return true;
        }
        if(t==A::CloseProcess) {
            return context.processes.remove(slotName)>0 || fail("Unknown process handle: "+slotName);
        }
        auto slot=context.processes.value(slotName);
        if(!slot)return fail("Unknown process handle: "+slotName);
        if(t==A::GetModuleBaseAddress) {
            if(dry)return output(QString::number(slot->mockBase));
            QString err;
            const auto base=winextras::getModuleBaseAddress(slot->handle,val("module"),&err);
            return base?output(QString::number(*base)):fail(err);
        }
        bool addrOk=false;
        const quint64 addr=val("address").trimmed().toULongLong(&addrOk,0);
        if(!addrOk)return fail("Invalid memory address");
        if(dry) {
            if(addr<slot->mockBase || addr-slot->mockBase>=static_cast<quint64>(slot->mockMem.size()))
                return fail("Mock memory address out of bounds");
            const qsizetype off=static_cast<qsizetype>(addr-slot->mockBase);
            if(t==A::ReadProcessMemoryByte) return count(static_cast<unsigned char>(slot->mockMem.at(off)));
            if(t==A::WriteProcessMemoryByte) {
                bool ok=false; const int b=value.trimmed().toInt(&ok,0);
                if(!ok || b<0 || b>255)return fail("Byte value must be 0..255");
                slot->mockMem[off]=static_cast<char>(b);
                return true;
            }
            if(off+4>slot->mockMem.size())return fail("Mock memory int out of bounds");
            if(t==A::ReadProcessMemoryInt) {
                int32_t v=0; std::memcpy(&v,slot->mockMem.constData()+off,4);
                return output(QString::number(v));
            }
            bool ok=false; const int32_t v=static_cast<int32_t>(value.trimmed().toLongLong(&ok,0));
            if(!ok)return fail("Invalid integer value");
            std::memcpy(slot->mockMem.data()+off,&v,4);
            return true;
        }
        QString err;
        if(t==A::ReadProcessMemoryInt) {
            const auto v=winextras::readProcessInt(slot->handle,addr,&err);
            return v?output(QString::number(*v)):fail(err);
        }
        if(t==A::ReadProcessMemoryByte) {
            const auto v=winextras::readProcessByte(slot->handle,addr,&err);
            return v?count(*v):fail(err);
        }
        if(t==A::WriteProcessMemoryInt) {
            bool ok=false; const int32_t v=static_cast<int32_t>(value.trimmed().toLongLong(&ok,0));
            if(!ok)return fail("Invalid integer value");
            return winextras::writeProcessInt(slot->handle,addr,v,&err) || fail(err);
        }
        bool ok=false; const int b=value.trimmed().toInt(&ok,0);
        if(!ok || b<0 || b>255)return fail("Byte value must be 0..255");
        return winextras::writeProcessByte(slot->handle,addr,static_cast<uint8_t>(b),&err) || fail(err);
    }
    if(t==A::CreateSolver) {
        const QString sName=name.trimmed(), eq=val("equation").trimmed();
        if(sName.isEmpty() || eq.isEmpty())return fail("CreateSolver requires name and equation");
        context.solvers.insert(sName,eq);
        return true;
    }
    if(t==A::Solve) {
        const QString sName=name.trimmed();
        if(!context.solvers.contains(sName))return fail("Unknown solver: "+sName);
        const QString eq=context.solvers.value(sName);
        QString expr=eq;
        const qsizetype eqPos=eq.indexOf('=');
        if(eqPos>=0) expr=QStringLiteral("(%1)-(%2)").arg(eq.left(eqPos),eq.mid(eqPos+1));
        static const QRegularExpression xTok(QStringLiteral("\\b[xX]\\b"));
        auto evalAt=[&](double x)->std::optional<double>{
            QString sub=expr;
            sub.replace(xTok,QStringLiteral("(%1)").arg(QString::number(x,'g',17)));
            return ExpressionEvaluator::evaluate(sub);
        };
        auto refineBracket=[&](double lo,double hi,double flo)->std::optional<double>{
            for(int iter=0;iter<90;++iter) {
                const double mid=0.5*(lo+hi);
                const auto fmid=evalAt(mid);
                if(!fmid)return std::nullopt;
                if(std::abs(*fmid)<1e-12)return mid;
                if(std::abs(hi-lo)<1e-12)return (std::abs(*fmid)<1e-6)?std::optional<double>(mid):std::nullopt;
                if((flo<0 && *fmid<0) || (flo>0 && *fmid>0)){ lo=mid; flo=*fmid; }
                else { hi=mid; }
            }
            const double mid=0.5*(lo+hi);
            const auto fmid=evalAt(mid);
            return (fmid && std::abs(*fmid)<1e-6)?std::optional<double>(mid):std::nullopt;
        };
        std::optional<double> root;
        // 1) Fast exact/bracketed scan across fine and wide ranges
        QVector<double> grid;
        for(int i=-200;i<=200;++i) grid.append(i*0.5);
        for(double mag : {200.0,1000.0,10000.0,100000.0,1000000.0}) { grid.prepend(-mag); grid.append(mag); }
        std::sort(grid.begin(),grid.end());
        std::optional<double> prevX,prevF;
        for(double x : grid) {
            const auto fx=evalAt(x);
            if(!fx) continue;
            if(std::abs(*fx)<1e-11){ root=x; break; }
            if(prevF && ((*prevF<0 && *fx>0) || (*prevF>0 && *fx<0))) {
                root=refineBracket(*prevX,x,*prevF);
                if(root) break;
            }
            prevX=x; prevF=*fx;
        }
        // 2) Newton-Raphson fallback for tangent/even-multiplicity roots like (x-3)^2=0
        if(!root) {
            for(double x0 : {0.0, 1.0, -1.0, 5.0, -5.0, 20.0}) {
                double x=x0;
                for(int iter=0;iter<80;++iter) {
                    const auto fx=evalAt(x);
                    if(!fx) break;
                    if(std::abs(*fx)<1e-9){ root=x; break; }
                    const double h=std::max(1e-6,std::abs(x)*1e-6);
                    const auto f1=evalAt(x+h), f2=evalAt(x-h);
                    if(!f1 || !f2) break;
                    const double df=(*f1-*f2)/(2.0*h);
                    if(std::abs(df)<1e-14) break;
                    const double next=x-(*fx)/df;
                    if(!std::isfinite(next)) break;
                    x=next;
                }
                if(root) break;
            }
        }
        if(!root)return fail("No real solution found for equation: "+eq);
        if(std::abs(*root)<1e-11) *root=0.0;
        const double rounded=std::round(*root);
        if(std::abs(*root-rounded)<1e-9) {
            const auto chk=evalAt(rounded);
            if(chk && std::abs(*chk)<1e-9) *root=rounded;
        }
        return output(ExpressionEvaluator::formatNumber(*root));
    }
    if(t==A::BinData_FromText || t==A::BinData_GetSize || t==A::BinData_GetByte ||
       t==A::BinData_SetByte || t==A::BinData_ToHex) {
        const QString bName=name.trimmed();
        if(bName.isEmpty())return fail("Missing BinData name");
        if(t==A::BinData_FromText) {
            QString hex=value;
            hex.remove(QStringLiteral("0x"),Qt::CaseInsensitive);
            hex.remove(QRegularExpression(QStringLiteral("[\\s:,-]+")));
            if(hex.size()%2!=0 || !QRegularExpression(QStringLiteral("^[0-9a-fA-F]*$")).match(hex).hasMatch())
                return fail("Invalid hex data");
            context.binData.insert(bName,QByteArray::fromHex(hex.toLatin1()));
            return true;
        }
        if(!context.binData.contains(bName))return fail("Unknown BinData: "+bName);
        auto& bytes=context.binData[bName];
        if(t==A::BinData_GetSize)return count(bytes.size());
        if(t==A::BinData_ToHex) {
            const QByteArray hex=bytes.toHex(' ').toUpper();
            return output(QString::fromLatin1(hex));
        }
        bool idxOk=false;
        const int idx=val("index","0").toInt(&idxOk);
        if(!idxOk || idx<0 || idx>=bytes.size())return fail("BinData index out of range");
        if(t==A::BinData_GetByte)return count(static_cast<unsigned char>(bytes.at(idx)));
        bool valOk=false;
        const int bv=value.trimmed().toInt(&valOk,0);
        if(!valOk || bv<0 || bv>255)return fail("Byte value must be 0..255");
        bytes[idx]=static_cast<char>(bv);
        return true;
    }
    if(t==A::GetCPUID) {
        return output(dry?QStringLiteral("DryRunCPU-00000000"):winextras::getCpuId());
    }
    if(t==A::SendMessage) {
        const QString winTitle=val("title").trimmed();
        const QString msgStr=val("message").trimmed();
        static const QMap<QString,uint32_t> wmMap={
            {"WM_CLOSE",0x0010},{"WM_DESTROY",0x0002},{"WM_SETTEXT",0x000C},{"WM_KEYDOWN",0x0100},
            {"WM_KEYUP",0x0101},{"WM_CHAR",0x0102},{"WM_COMMAND",0x0111},{"WM_SYSCOMMAND",0x0112},
            {"WM_HSCROLL",0x0114},{"WM_VSCROLL",0x0115},{"WM_LBUTTONDOWN",0x0201},{"WM_LBUTTONUP",0x0202},
            {"WM_LBUTTONDBLCLK",0x0203},{"WM_RBUTTONDOWN",0x0204},{"WM_RBUTTONUP",0x0205},
            {"WM_RBUTTONDBLCLK",0x0206},{"WM_MBUTTONDOWN",0x0207},{"WM_MBUTTONUP",0x0208},
            {"WM_MBUTTONDBLCLK",0x0209},{"WM_MOUSEWHEEL",0x020A}
        };
        uint32_t msgId=0;
        if(wmMap.contains(msgStr.toUpper())) msgId=wmMap.value(msgStr.toUpper());
        else {
            bool ok=false; msgId=msgStr.toUInt(&ok,0);
            if(!ok)return fail("Unknown or invalid window message: "+msgStr);
        }
        bool wOk=false,lOk=false;
        const quint64 wp=val("wParam","0").trimmed().toULongLong(&wOk,0);
        const qint64 lp=val("lParam","0").trimmed().toLongLong(&lOk,0);
        if(!wOk || !lOk)return fail("Invalid wParam or lParam");
        if(dry)return output("0");
        if(!m_platform.windows)return fail("Window backend unavailable");
        bool isHwnd=false;
        uint64_t hwnd=winTitle.toULongLong(&isHwnd,0);
        if(!isHwnd || hwnd==0) hwnd=windowTarget(a,winTitle);
        if(!hwnd)return fail("Window not found: "+winTitle);
        QString err;
        const auto res=winextras::sendWindowMessage(hwnd,msgId,wp,lp,&err);
        return res?output(QString::number(*res)):fail(err);
    }
    if(t==A::WindowFromPoint) {
        bool xOk=false,yOk=false;
        const int px=val("x","0").toInt(&xOk), py=val("y","0").toInt(&yOk);
        if(!xOk || !yOk)return fail("Invalid screen coordinates");
        if(dry)return output(QStringLiteral("DryRun Mock Window"));
        QString err;
        const auto title=winextras::windowTitleFromPoint(px,py,&err);
        return title?output(*title):fail(err);
    }
    if(t==A::MoveWindowToCenter || t==A::AlignLeft || t==A::AlignRight ||
       t==A::AlignTop || t==A::AlignBottom || t==A::AlignHMid || t==A::AlignVMid) {
        if(!m_platform.windows || !m_platform.screen)return fail("Window or screen backend unavailable");
        const QString winTitle=val("title").trimmed();
        const uint64_t handle=windowTarget(a,winTitle);
        if(!handle)return fail("Window not found: "+winTitle);
        QRect geom;
        for(const auto& w:m_platform.windows->listWindows()) if(w.handle==handle){ geom=w.geometry; break; }
        if(geom.isEmpty())return fail("Window geometry is empty");
        QRect refRect=m_platform.screen->virtualScreenGeometry();
        if(t!=A::MoveWindowToCenter) {
            const QString refTitle=val("reference").trimmed();
            if(!refTitle.isEmpty()) {
                const uint64_t refHandle=windowTarget(a,refTitle);
                if(!refHandle)return fail("Reference window not found: "+refTitle);
                for(const auto& w:m_platform.windows->listWindows()) if(w.handle==refHandle){ refRect=w.geometry; break; }
            }
        }
        const int offset=t==A::MoveWindowToCenter?0:val("value","0").toInt();
        QRect next=geom;
        if(t==A::MoveWindowToCenter) {
            next.moveTo(refRect.x()+(refRect.width()-geom.width())/2, refRect.y()+(refRect.height()-geom.height())/2);
        } else if(t==A::AlignLeft) next.moveLeft(refRect.left()+offset);
        else if(t==A::AlignRight) next.moveRight(refRect.right()+offset);
        else if(t==A::AlignTop) next.moveTop(refRect.top()+offset);
        else if(t==A::AlignBottom) next.moveBottom(refRect.bottom()+offset);
        else if(t==A::AlignHMid) next.moveLeft(refRect.x()+(refRect.width()-geom.width())/2+offset);
        else if(t==A::AlignVMid) next.moveTop(refRect.y()+(refRect.height()-geom.height())/2+offset);
        return m_platform.windows->moveResizeWindow(handle,next) || fail("Failed to move window");
    }
    if(t==A::WaitClipboardText) {
        bool tOk=false;
        const int timeout=val("timeoutMs","5000").trimmed().toInt(&tOk);
        if(!tOk || timeout<0 || timeout>86400000)return fail("Invalid timeout");
        if(dry)return output(m_mockClipboard);
        auto* cb=QGuiApplication::clipboard();
        if(!cb)return fail("Clipboard unavailable");
        auto previous=cb->text();
        auto start=activeTimeMs();
        while(cb->text()==previous){
            if(timeout && activeTimeMs()-start>=timeout)return fail("Clipboard timeout");
            if(!waitInterval(30))return false;
        }
        return output(cb->text());
    }
    if(t==A::ReverseFindSubString)return count(value.lastIndexOf(val("search")));
    if(t==A::StringGetChar || t==A::StringSetChar) {
        auto u=value.toStdU32String();
        bool ok=false;
        const int idx=val("index","0").toInt(&ok);
        if(!ok || idx<0 || size_t(idx)>=u.size())return fail("Character index out of range");
        if(t==A::StringGetChar) {
            const char32_t cp=u[size_t(idx)];
            return output(QString::fromUcs4(&cp,1));
        }
        const auto rep=val("char").toStdU32String();
        if(rep.empty())return fail("Replacement character is empty");
        u[size_t(idx)]=rep[0];
        return output(QString::fromStdU32String(u));
    }
    if(t==A::StringToNumber) {
        const QString s=value.trimmed();
        bool ok=false;
        if(s.startsWith(QStringLiteral("0x"),Qt::CaseInsensitive)) {
            const qint64 iv=s.toLongLong(&ok,16);
            if(ok)return output(QString::number(iv));
        } else {
            const double dv=s.toDouble(&ok);
            if(ok && std::isfinite(dv))return output(ExpressionEvaluator::formatNumber(dv));
        }
        return output(val("fallback","0"));
    }
    if(t==A::NamedData_Print) {
        if(!context.maps.contains(name))return fail("Unknown NamedData: "+name);
        const auto obj=context.maps.value(name);
        QStringList keys=obj.keys();
        keys.sort(Qt::CaseSensitive);
        QStringList lines;
        for(const auto& k:keys) {
            const QJsonValue v=obj.value(k);
            QString sv;
            if(v.isObject()) sv=QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
            else if(v.isArray()) sv=QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact));
            else if(!v.isNull() && !v.isUndefined()) sv=v.toVariant().toString();
            lines<<QStringLiteral("%1=%2").arg(k,sv);
        }
        return output(lines.join(QLatin1Char('\n')));
    }
    if(t==A::IsDir) {
        const QString clean=QDir::cleanPath(QDir::fromNativeSeparators(path));
        if(dry) {
            bool found=false;
            for(auto it=m_mockFiles.cbegin();it!=m_mockFiles.cend();++it) {
                const QString k=QDir::cleanPath(QDir::fromNativeSeparators(it.key()));
                if(k.startsWith(clean+QLatin1Char('/'))){ found=true; break; }
            }
            return count(found?1:0);
        }
        return count(QFileInfo(path).isDir()?1:0);
    }
    if(t==A::CreateLog) {
        QString filePath=path.trimmed();
        if(filePath.isEmpty())return fail("CreateLog requires a file path");
        if(!m_baseDir.isEmpty() && QFileInfo(filePath).isRelative()) filePath=QDir(m_baseDir).filePath(filePath);
        const QString line=QStringLiteral("[%1] %2\n").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),value);
        if(dry) {
            m_mockFiles[filePath]+=line;
            return true;
        }
        const QFileInfo fi(filePath);
        if(!QDir().mkpath(fi.absolutePath()))return fail("Cannot create log directory");
        QFile f(filePath);
        const QByteArray bytes=line.toUtf8();
        if(!f.open(QIODevice::WriteOnly|QIODevice::Append) || f.write(bytes)!=bytes.size() || !f.flush())
            return fail(f.errorString());
        return true;
    }
    if(t==A::ShutdownComputer || t==A::RebootComputer || t==A::LogoffComputer) {
        const bool immediate=p.value("immediate").toBool() || val("immediate").trimmed()=="1" || val("immediate").trimmed().compare("true",Qt::CaseInsensitive)==0;
        const int sec=std::clamp(val("timeoutSec","0").toInt(),0,86400);
        if(dry) {
            detail=QStringLiteral("[dry] %1 (immediate=%2, timeout=%3s)").arg(actionTypeToString(t),immediate?"1":"0",QString::number(sec));
            return true;
        }
#if defined(Q_OS_WIN)
        QStringList args;
        if(t==A::LogoffComputer) args<<QStringLiteral("/l");
        else {
            args<<(t==A::ShutdownComputer?QStringLiteral("/s"):QStringLiteral("/r"));
            args<<QStringLiteral("/t")<<QString::number(immediate?0:sec);
            if(immediate) args<<QStringLiteral("/f");
        }
        return QProcess::startDetached(QStringLiteral("shutdown"),args) || fail("Failed to invoke shutdown command");
#elif defined(Q_OS_MACOS)
        const QString actCmd=(t==A::ShutdownComputer)?QStringLiteral("shut down"):(t==A::RebootComputer?QStringLiteral("restart"):QStringLiteral("log out"));
        return QProcess::startDetached(QStringLiteral("osascript"),{QStringLiteral("-e"),QStringLiteral("tell application \"System Events\" to ")+actCmd})
            || fail("Failed to invoke osascript power action");
#else
        if(t==A::LogoffComputer) {
            const QString user=qEnvironmentVariable("USER");
            return QProcess::startDetached(QStringLiteral("loginctl"),{QStringLiteral("terminate-user"),user}) || fail("Failed to log off");
        }
        const QString cmd=(t==A::ShutdownComputer)?QStringLiteral("poweroff"):QStringLiteral("reboot");
        return QProcess::startDetached(QStringLiteral("systemctl"),{cmd}) || fail("Failed to invoke systemctl "+cmd);
#endif
    }
    if(t==A::GetClientWidth || t==A::GetClientHeight) {
        const QString target=val("form").trimmed();
        if(context.forms.contains(target)) {
            const auto& f=context.forms[target];
            return count(f.value(t==A::GetClientWidth?"width":"height").toInt());
        }
        if(m_platform.windows) {
            const uint64_t h=windowTarget(a,target);
            if(h) {
                for(const auto& w:m_platform.windows->listWindows()) {
                    if(w.handle==h) return count(t==A::GetClientWidth?w.geometry.width():w.geometry.height());
                }
            }
        }
        return fail("Window or form not found: "+target);
    }
    if(t==A::GetRectInParent) {
        const QString formName=val("form").trimmed(), ctrlId=val("id").trimmed(), rectName=name.trimmed();
        if(rectName.isEmpty())return fail("Missing rectangle name");
        if(!context.forms.contains(formName))return fail("Unknown form: "+formName);
        const auto controls=context.forms[formName].value("controls").toList();
        for(const auto& item:controls) {
            const auto c=item.toMap();
            if(c.value("id").toString()==ctrlId) {
                context.rectangles[rectName]={{"x",c.value("x").toInt()},{"y",c.value("y").toInt()},
                                              {"width",c.value("width").toInt()},{"height",c.value("height").toInt()}};
                return true;
            }
        }
        return fail("Control not found: "+ctrlId);
    }
    if(t==A::FindScreenImages) {
        const QString srcName=name.trimmed();
        const QString arrX=val("arrayX","foundX").trimmed(), arrY=val("arrayY","foundY").trimmed();
        if(srcName.isEmpty() || arrX.isEmpty() || arrY.isEmpty())return fail("FindScreenImages requires image name and X/Y array names");
        if(!m_platform.screen)return fail("Screen backend unavailable");
        QImage tpl;
        if(context.images.contains(srcName)) tpl=context.images.value(srcName);
        else {
            QString fp=srcName;
            if(!m_baseDir.isEmpty() && QFileInfo(fp).isRelative()) {
                const QString cand=QDir(m_baseDir).filePath(fp);
                if(QFileInfo::exists(cand)) fp=cand;
            }
            tpl.load(fp);
        }
        if(tpl.isNull())return fail("Template image not found or invalid: "+srcName);
        TemplateSearchParams sp;
        sp.minSimilarity=std::clamp(val("similarity","90").toDouble(),1.0,100.0)/100.0;
        const bool parkCursor=!m_options.backgroundMode && m_options.moveCursorTopLeftOnSearch;
        const auto matches=VisionEngine::findAllOnScreen(m_platform,tpl,sp,parkCursor,false,64,
                                                         [this]{ return serviceEvents(); });
        if(m_stopRequested.load() || m_state==EngineState::Completed)return false;
        QStringList xs, ys;
        for(const auto& m:matches) {
            xs<<QString::number(m.center.x());
            ys<<QString::number(m.center.y());
        }
        if(!matches.isEmpty()) m_lastBmpRegion=QRect(matches.first().topLeft,matches.first().matchSize);
        m_arrays.insert(arrX,xs);
        m_arrays.insert(arrY,ys);
        setVariable(arrX+QStringLiteral("_len"),QString::number(xs.size()));
        setVariable(arrY+QStringLiteral("_len"),QString::number(ys.size()));
        return count(matches.size());
    }
    if(t==A::EnableScreenMonitor) {
        if(!m_platform.screen)return fail("Screen backend unavailable");
        bool xOk=false, yOk=false, wOk=false, hOk=false, tOk=false, thOk=false;
        const int rx=val("x","0").trimmed().toInt(&xOk);
        const int ry=val("y","0").trimmed().toInt(&yOk);
        const int rw=val("width","0").trimmed().toInt(&wOk);
        const int rh=val("height","0").trimmed().toInt(&hOk);
        const int rawTimeout=val("timeoutMs","5000").trimmed().toInt(&tOk);
        const double rawThreshold=val("threshold","1.0").trimmed().toDouble(&thOk);
        if(!xOk || !yOk || !wOk || !hOk || rw<0 || rh<0)return fail("Invalid screen monitor region");
        if(!tOk || rawTimeout<0 || rawTimeout>86400000)return fail("Invalid timeout");
        if(!thOk || !std::isfinite(rawThreshold))return fail("Invalid screen monitor threshold");
        const int timeout=rawTimeout;
        const double threshold=std::clamp(rawThreshold,0.01,100.0);
        const QRect region=(rw>0 && rh>0)?QRect(rx,ry,rw,rh):m_platform.screen->virtualScreenGeometry();
        const QImage base=m_platform.screen->capture(region).convertToFormat(QImage::Format_ARGB32);
        if(base.isNull())return fail("Failed to capture initial screen region");
        auto diffPercent=[](const QImage& a,const QImage& b)->double {
            if(a.size()!=b.size() || a.isNull())return 100.0;
            const int w=a.width(), h=a.height();
            const qint64 total=qint64(w)*h;
            if(total<=0)return 0.0;
            qint64 changed=0;
            for(int y=0;y<h;++y) {
                const auto* pa=reinterpret_cast<const QRgb*>(a.constScanLine(y));
                const auto* pb=reinterpret_cast<const QRgb*>(b.constScanLine(y));
                for(int x=0;x<w;++x) {
                    const int dr=std::abs(qRed(pa[x])-qRed(pb[x]));
                    const int dg=std::abs(qGreen(pa[x])-qGreen(pb[x]));
                    const int db=std::abs(qBlue(pa[x])-qBlue(pb[x]));
                    if(dr>15 || dg>15 || db>15) ++changed;
                }
            }
            return (100.0*double(changed))/double(total);
        };
        const qint64 start=activeTimeMs();
        while(true) {
            if(dry) {
                const QImage next=m_platform.screen->capture(region).convertToFormat(QImage::Format_ARGB32);
                if(next.isNull())return fail("Failed to capture screen region");
                return output(diffPercent(base,next)>=threshold?QStringLiteral("1"):QStringLiteral("0"));
            }
            if(!waitInterval(80))return false;
            const QImage cur=m_platform.screen->capture(region).convertToFormat(QImage::Format_ARGB32);
            if(cur.isNull())return fail("Failed to capture screen region");
            if(diffPercent(base,cur)>=threshold)return output(QStringLiteral("1"));
            if(timeout>0 && activeTimeMs()-start>=timeout)return output(QStringLiteral("0"));
        }
    }
    if(t==A::Alias) {
        const QString aliasName=name.trimmed();
        if(aliasName.isEmpty())return fail("Alias requires a variable name");
        setVariable(aliasName,value);
        return true;
    }
    if(t==A::SetScriptOptions) {
        const QString spStr=val("speedPercent").trimmed();
        if(!spStr.isEmpty()) {
            bool ok=false; const int sp=spStr.toInt(&ok);
            if(!ok || sp<10 || sp>1000)return fail("speedPercent must be 10..1000");
            m_options.speedPercent=sp;
        }
        const QString seStr=val("stopOnError").trimmed().toLower();
        if(seStr=="1" || seStr=="true") m_options.stopOnError=true;
        else if(seStr=="0" || seStr=="false") m_options.stopOnError=false;
        const QString mcStr=val("moveCursorTopLeft").trimmed().toLower();
        if(mcStr=="1" || mcStr=="true") m_options.moveCursorTopLeftOnSearch=true;
        else if(mcStr=="0" || mcStr=="false") m_options.moveCursorTopLeftOnSearch=false;
        return true;
    }
    if(t==A::String_Trim)return output(value.trimmed());
    if(t==A::String_IndexOf)return count(value.indexOf(val("search")));
    auto unicode=value.toStdU32String();
    if(t==A::String_Reverse)std::reverse(unicode.begin(),unicode.end());
    else {
        const int n=val("length","1").toInt();
        if(n<0)return fail("Negative length");
        if(size_t(n)<unicode.size()) unicode=unicode.substr(t==A::String_Left?0:unicode.size()-n,n);
    }
    return output(QString::fromStdU32String(unicode));
}
}
