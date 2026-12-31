#include "core/ScriptIO.hpp"
#include "core/Vision.hpp"
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtEndian>
#include <bit>
#include <cmath>

namespace openamk {
namespace {
using A=ActionType;
using Fields=QMap<QByteArray,QByteArray>;
void require(bool ok, const QString& why="Invalid AMK data") {
    if (!ok) throw why;
}
QByteArray le(quint32 v) {
    QByteArray b(4,0); qToLittleEndian(v,b.data()); return b;
}
quint32 u32(const QByteArray& data,qsizetype pos=0) {
    require(pos>=0 && pos<=data.size()-4);
    return qFromLittleEndian<quint32>(data.constData()+pos);
}
QByteArray block(QByteArray tag,const QByteArray& data) {
    require(tag.size()<=4);
    return tag.leftJustified(4,0)+le(quint32(data.size()))+data;
}
QByteArray field(const QByteArray& tag,int n) {return block(tag,le(n));}
QByteArray wide(const QString& text) {
    QByteArray result((text.size()+1)*2,0);
    qToLittleEndian<quint16>(text.utf16(),text.size(),result.data());
    return result;
}
QString decode(const QByteArray& data) {
    require(data.size()%2==0 && data.size()<=1048576);
    QString text(data.size()/2,Qt::Uninitialized);
    qFromLittleEndian<quint16>(data.constData(),text.size(),text.data());
    if (text.endsWith(QChar::Null)) text.chop(1);
    require(!text.contains(QChar::Null));
    return text;
}
struct Reader {
    const QByteArray& data;
    qsizetype pos=0;
    bool more() const {return pos<data.size();}
    QByteArray read(QByteArray& key) {
        require(pos>=0 && data.size()-pos>=8);
        auto n=u32(data,pos+4);
        key=data.mid(pos,4);
        pos+=8;
        require(quint64(n)<=quint64(data.size()-pos));
        auto val=data.mid(pos,qsizetype(n));
        pos+=qsizetype(n);
        return val;
    }
};
Fields fields(const QByteArray& b) {
    Reader reader{b};
    Fields values;
    while(reader.more()) {
        QByteArray key;
        auto data=reader.read(key);
        while(key.endsWith('\0')) key.chop(1);
        require(!values.contains(key) && values.size()<100);
        values.insert(key,data);
    }
    return values;
}
int number(const Fields& f,const QByteArray& k) {
    require(f.value(k).size()==4);
    return int(u32(f.value(k)));
}
int coordinate(const QByteArray& b) {
    auto f=fields(b);
    auto n=f.value("MUN");
    require(f.size()==3 && number(f,"EPYT")==257 && !number(f,"GLFN") && n.size()==8,
        "Expected an AMK numeric coordinate");
    double v=std::bit_cast<double>(qFromLittleEndian<quint64>(n.constData()));
    require(std::isfinite(v) && v>=INT_MIN && v<=INT_MAX && std::trunc(v)==v);
    return int(v);
}
QByteArray encodeCoordinate(const QVariant& value) {
    bool ok=false;
    const int v=value.toString().toInt(&ok);
    require(ok,"AMK coordinates must be constant integers");
    QByteArray bytes(8,0);
    qToLittleEndian(std::bit_cast<quint64>(double(v)),bytes.data());
    return field("EPYT",257)+field("GLFN",0)+block("MUN",bytes);
}
QByteArray bitmap(const QByteArray& bytes) {
    auto f=fields(bytes);
    int w=number(f,"W"),h=number(f,"H");
    require(w>0 && h>0 && w<=8192 && h<=8192 && number(f,"PB")==32 &&
            qint64(w)*h*4==f.value("XIP").size(),"Unsupported AMK bitmap");
    const auto pixels=f.value("XIP");
    QImage img(reinterpret_cast<const uchar*>(pixels.constData()),w,h,w*4,QImage::Format_ARGB32);
    auto png=VisionEngine::encodePng(img);
    require(!png.isEmpty());
    return png;
}
QString keyName(int v) {
    if ((v>=65 && v<=90) || (v>=48 && v<=57)) return QString(QChar(v));
    if (v>=96 && v<=105) return QString("Num%1").arg(v-96);
    if (v>=112 && v<=135) return QString("F%1").arg(v-111);
    static const QMap<int,QString> names={{8,"Backspace"},{9,"Tab"},{13,"Enter"},{16,"Shift"},
        {17,"Ctrl"},{18,"Alt"},{27,"Esc"},{32,"Space"},{37,"Left"},{38,"Up"},{39,"Right"},
        {40,"Down"},{46,"Delete"},{109,"Num-"},{160,"LShift"},{161,"RShift"},{190,"."}};
    return names.value(v);
}
// Revision 109 stores calls as a typed expression with indexed argument blocks.
QByteArray argKey(int index){return le(0x41000000u+index);}
QString variableName(QString name){
    static const QRegularExpression names("^[A-Za-z0-9_]+$");
    require(names.match(name).hasMatch(),"Unsupported AMK variable name");
    return name;
}
// # marks integer parameters. Text and integer arguments may reference a variable.
const QMap<A,QStringList> resultSignatures={
    {A::DateTime,{"#year","#month","#day","#hour","#minute","#second"}},
    {A::DateTimeFromString,{"value"}},{A::DateTimeGetYear,{"value"}},{A::DateTimeGetMonth,{"value"}},
    {A::DateTimeGetDay,{"value"}},{A::DateTimeGetHour,{"value"}},{A::DateTimeGetMinute,{"value"}},
    {A::DateTimeGetSecond,{"value"}},{A::DayOfWeek,{"value"}},
    {A::Tomorrow,{}},{A::Yesterday,{}},
    {A::TimeSpanDays,{"value"}},{A::TimeSpanHours,{"value"}},{A::TimeSpanMinutes,{"value"}},{A::TimeSpanSeconds,{"value"}},
    {A::GetLastBmpRegionX,{}},{A::GetLastBmpRegionY,{}},{A::GetLastBmpRegionWidth,{}},{A::GetLastBmpRegionHeight,{}},
    {A::GetScriptArgCount,{}},{A::GetScriptArg,{"#index"}},{A::IsFileExist,{"path"}},{A::GetFileSize,{"path"}},
    {A::GetFileCreationTime,{"path"}},{A::GetFileLastModifyTime,{"path"}},
    {A::GetImageWidth,{"path"}},{A::GetImageHeight,{"path"}},
    {A::GetWindowTitle,{}},{A::GetScreenWidth,{}},{A::GetScreenHeight,{}},{A::ListWindows,{}},
    {A::MessageBoxEx,{"value","title","#timeoutMs","#style"}},
    {A::ConfirmBox,{"prompt","title"}},{A::InputBox,{"prompt","value","title"}},
    {A::InputBoxMultiLine,{"prompt","value","title"}},{A::InputNumber,{"prompt","value","title"}},
    {A::SelectList,{"prompt","items","value","title"}},{A::InputPara,{"prompt","value"}},
    {A::HttpGet,{"url","#timeoutMs"}},{A::MD5,{"value"}},
    {A::WaitClipboardText,{"#timeoutMs"}},
    {A::String_Trim,{"value"}},{A::String_Reverse,{"value"}},{A::String_IndexOf,{"value","search"}},
    {A::String_Left,{"value","#length"}},{A::String_Right,{"value","#length"}},{A::StringFormat,{"format","params"}},
    {A::NumberToChar,{"#value"}},{A::CharToNumber,{"value"}},{A::CompareString,{"value","search"}},
    {A::Array_GetSize,{"name"}},{A::Array_Get,{"name","#index"}},{A::Array_Pop,{"name"}},{A::Array_Print,{"name"}},
    {A::NamedData_Get,{"name","key"}},{A::NamedData_GetSize,{"name"}},{A::NamedData_HasKey,{"name","key"}},{A::NamedData_ToJSON,{"name"}},
    {A::GetModuleBaseAddress,{"proc","module"}},{A::ReadProcessMemoryInt,{"proc","address"}},{A::ReadProcessMemoryByte,{"proc","address"}},
    {A::Solve,{"name"}},{A::BinData_GetSize,{"name"}},{A::BinData_GetByte,{"name","#index"}},{A::BinData_ToHex,{"name"}},
    {A::GetCPUID,{}},{A::SendMessage,{"title","message","wParam","lParam"}},{A::WindowFromPoint,{"#x","#y"}},
    {A::ReverseFindSubString,{"value","search"}},{A::StringGetChar,{"value","#index"}},{A::StringSetChar,{"value","#index","char"}},
    {A::StringToNumber,{"value","fallback"}},{A::NamedData_Print,{"name"}},{A::IsDir,{"path"}},
    {A::GetClientWidth,{"form"}},{A::GetClientHeight,{"form"}},
    {A::FindScreenImages,{"name","arrayX","arrayY","#similarity"}},
    {A::EnableScreenMonitor,{"#x","#y","#width","#height","#timeoutMs","threshold"}}
};
const QMap<A,QStringList> statementSignatures={
    {A::CopyFile,{"src","dst"}},{A::DeleteFile,{"path"}},{A::SetClipboardHtml,{"value"}},
    {A::PlaySound,{"path"}},{A::TaskKill,{"name"}},{A::OpenWebsite,{"url"}},{A::OpenFileOrProgram,{"path"}},{A::Beep,{}},
    {A::CallScript,{"path","argument"}},{A::PlayRandomScript,{"paths","argument"}},
    {A::Array_Create,{"name"}},{A::Array_Push,{"name","value"}},{A::Array_Set,{"name","#index","value"}},
    {A::Array_Insert,{"name","#index","value"}},{A::Array_Remove,{"name","#index"}},{A::Array_Clear,{"name"}},
    {A::NamedData_Create,{"name"}},{A::NamedData_Set,{"name","key","value"}},{A::NamedData_Remove,{"name","key"}},
    {A::NamedData_Clear,{"name"}},{A::NamedData_FromJSON,{"name","value"}},
    {A::LoadImage,{"name","path"}},{A::CreateImage,{"name","#width","#height","background"}},
    {A::CopyImage,{"src","dest","#x","#y"}},{A::GetSubImage,{"src","dest","#x","#y","#width","#height"}},
    {A::SaveImage,{"name","path"}},{A::GetClipboardImage,{"name"}},{A::SetClipboardImage,{"name"}},
    {A::CaptureWindow,{"title","name"}},
    {A::SetFileCreationTime,{"path","value"}},{A::SetFileLastModifyTime,{"path","value"}},
    {A::OpenProcess,{"proc","name"}},{A::CloseProcess,{"proc"}},
    {A::WriteProcessMemoryInt,{"proc","address","value"}},{A::WriteProcessMemoryByte,{"proc","address","value"}},
    {A::CreateSolver,{"name","equation"}},
    {A::BinData_FromText,{"name","value"}},{A::BinData_SetByte,{"name","#index","value"}},
    {A::MoveWindowToCenter,{"title"}},
    {A::AlignLeft,{"title","reference","#value"}},{A::AlignRight,{"title","reference","#value"}},
    {A::AlignTop,{"title","reference","#value"}},{A::AlignBottom,{"title","reference","#value"}},
    {A::AlignHMid,{"title","reference","#value"}},{A::AlignVMid,{"title","reference","#value"}},
    {A::CreateLog,{"path","value"}},
    {A::ShutdownComputer,{"#immediate","#timeoutSec"}},{A::RebootComputer,{"#immediate","#timeoutSec"}},{A::LogoffComputer,{"#immediate","#timeoutSec"}},
    {A::GetRectInParent,{"form","id","name"}},
    {A::Alias,{"name","value"}},
    {A::SetScriptOptions,{"speedPercent","stopOnError","moveCursorTopLeft"}}
};
void checkText(const QString& text,const QString& step){
    static const QRegularExpression pctVarRe(QStringLiteral("%[A-Za-z_][A-Za-z0-9_]*%"));
    require(!text.contains(QChar::Null) && !text.contains(QStringLiteral("${")) &&
            !pctVarRe.match(text).hasMatch() && text.size()<524288,step+" unsupported literal");
}
bool readArguments(const Fields& f,const QMap<A,QStringList>& table,Action& a,const QString& step){
    const auto fn=decode(f.value("NUF"));
    for(auto it=table.cbegin();it!=table.cend();++it){
        if(actionTypeToString(it.key())!=fn && !(it.key()==A::GetLastBmpRegionWidth && fn=="GetLastBmpRegionWdith"))continue;
        a.type=it.key();
        const auto& keys=it.value();
        require(f.size()==3+keys.size(),step+" wrong parameter count "+fn);
        for(int i=0;i<keys.size();++i){
            const auto arg=f.value(argKey(i));
            const auto expr=fields(arg);
            const int type=number(expr,"EPYT");
            const auto k=keys[i];
            const bool numeric=k.startsWith('#');
            const auto key=numeric?k.mid(1):k;
            if(type==256){
                const auto ref=decode(expr.value("RAV"));
                require(expr.size()==2 && ref.startsWith('$'),step+" invalid reference");
                a.params[key]="%"+variableName(ref.mid(1))+"%";
            }else if(numeric)a.params[key]=QString::number(coordinate(arg));
            else{
                require(type==258 && expr.size()==2 && expr.contains("TXET"),step+" expected text");
                auto text=decode(expr.value("TXET"));
                checkText(text,step);
                a.params[key]=text;
            }
        }
        return true;
    }
    return false;
}
QByteArray writeArguments(const Action& a,const QStringList& keys,const QString& step){
    QByteArray result;
    if(a.type==A::DateTimeFromString)require(a.params.value("format","yyyy-MM-dd HH:mm:ss")=="yyyy-MM-dd HH:mm:ss",step+" custom date format");
    if(a.type==A::SaveImage)require(!a.params.value("overwrite").toBool(),step+" SaveImage overwrite unsupported");
    if(a.type==A::OpenFileOrProgram)require(!a.params.value("waitUntilClose").toBool(),step+" waitUntilClose unsupported");
    if(a.type==A::CallScript || a.type==A::PlayRandomScript)
        require(a.params.value("var").toString().trimmed().isEmpty(),step+" return variable unsupported");
    for(int i=0;i<keys.size();++i){
        auto k=keys[i];
        const bool numeric=k.startsWith('#');
        if(numeric)k.remove(0,1);
        const bool optionalArg=(k=="argument" && (a.type==A::CallScript || a.type==A::PlayRandomScript));
        const bool optionalPowerImmediate=(k=="immediate" && (a.type==A::ShutdownComputer || a.type==A::RebootComputer || a.type==A::LogoffComputer));
        const bool optionalDatePart=(a.type==A::DateTime && (k=="year" || k=="month" || k=="day" || k=="hour" || k=="minute" || k=="second"));
        if(!optionalArg && !optionalPowerImmediate && !optionalDatePart)require(a.params.contains(k),step+" missing "+k);
        const QVariant rawVar=a.params.value(k);
        QString val=rawVar.toString();
        if(numeric){
            if(rawVar.typeId()==QMetaType::Bool){
                val=rawVar.toBool()?QStringLiteral("1"):QStringLiteral("0");
            }else if(val.trimmed().compare(QStringLiteral("true"),Qt::CaseInsensitive)==0){
                val=QStringLiteral("1");
            }else if(val.trimmed().compare(QStringLiteral("false"),Qt::CaseInsensitive)==0){
                val=QStringLiteral("0");
            }else if(val.trimmed().isEmpty() && (optionalPowerImmediate || optionalDatePart)){
                val=QStringLiteral("0");
            }
        }
        QByteArray encoded;
        if(val.startsWith('%') && val.endsWith('%') && val.size()>2)
            encoded=field("EPYT",256)+block("RAV",wide("$"+variableName(val.mid(1,val.size()-2))));
        else if(numeric){
            if(k=="style" && val.startsWith("0x",Qt::CaseInsensitive)){
                bool ok=false;val=QString::number(val.toInt(&ok,16));require(ok,step+" invalid style");
            }
            encoded=encodeCoordinate(val);
        }else{
            checkText(val,step);
            encoded=field("EPYT",258)+block("TXET",wide(val));
        }
        result+=block(argKey(i),encoded);
    }
    return result;
}
void parseAssignment(const QByteArray& bytes,Action& a,const QString& step){
    auto expression=fields(bytes);
    require(number(expression,"EPYT")==2050 && expression.size()==3,step+" unsupported assignment");
    auto lhs=fields(expression.value("RAV"));
    auto raw=decode(lhs.value("RAV"));
    require(lhs.size()==2 && number(lhs,"EPYT")==256 && raw.startsWith('$'),step+" invalid variable");
    auto var=variableName(raw.mid(1));
    auto rhs=fields(expression.value("LAV"));
    int kind=number(rhs,"EPYT");
    if(kind==2049){
        auto fn=decode(rhs.value("NUF"));
        require(!number(rhs,"TSIL"),step+" unsupported function flags");
        if(fn=="CreateObject"){
            auto arg=fields(rhs.value(argKey(0)));
            require(rhs.size()==4 && arg.size()==2 && number(arg,"EPYT")==258,step+" expected ProgID");
            a.type=A::CreateObject;
            a.params={{"object",var},{"progId",decode(arg.value("TXET"))}};
            return;
        }
        if(readArguments(rhs,resultSignatures,a,step)){a.params["var"]=var;return;}
        require(rhs.size()==3,step+" unsupported call "+fn);
        for(auto type:{A::GetCurrentDateTime,A::GetMousePositionX,A::GetMousePositionY,A::GetCurrentRepeat,
                       A::GetCurrentLoopIndex,A::GetTickCount,A::GetCurrentDirectory,A::GetClipboardHtml,A::GetClipboard}){
            if(fn==(type==A::GetClipboard?QString("GetClipboardText"):actionTypeToString(type))){
                a.type=type;a.params["var"]=var;return;
            }
        }
        require(false,step+" unsupported result "+fn);
    }
    a.type=A::SetVariable;
    a.params={{"var",var},{"literalText",true},{"legacyKind",kind}};
    if(kind==257){
        auto data=rhs.value("MUN");
        require(rhs.size()==3 && !number(rhs,"GLFN") && data.size()==8);
        auto n=std::bit_cast<double>(qFromLittleEndian<quint64>(data.constData()));
        require(std::isfinite(n));a.params["value"]=QString::number(n,'g',17);
    }else if(kind==258 && rhs.size()==2 && rhs.contains("TXET"))a.params["value"]=decode(rhs.value("TXET"));
    else if(kind==2052 && rhs.size()==2)a.params["value"]=number(rhs,"LOOB")?"1":"0";
    else require(false,step+" unsupported expression");
}
bool assignmentType(A t){
    return resultSignatures.contains(t) || t==A::SetVariable || t==A::CreateObject || t==A::GetCurrentDateTime || t==A::GetMousePositionX ||
           t==A::GetMousePositionY || t==A::GetCurrentRepeat || t==A::GetCurrentLoopIndex || t==A::GetTickCount ||
           t==A::GetCurrentDirectory || t==A::GetClipboardHtml || t==A::GetClipboard;
}
QByteArray encodeAssignment(const Action& a,const QString& step){
    auto p=a.params;
    auto name=variableName(p.value(a.type==A::CreateObject?"object":"var").toString());
    auto lhs=field("EPYT",256)+block("RAV",wide("$"+name));
    QByteArray rhs;
    if(a.type==A::SetVariable){
        auto value=p.value("value").toString();
        require(!value.contains(QChar::Null) && value.size()<524288 &&
            (p.value("literalText").toBool() || (!value.contains('$') && value.count('%')<2)),step+" expected constant");
        int kind=p.value("legacyKind",258).toInt();
        rhs=field("EPYT",kind);
        if(kind==257){
            bool ok=false;double d=value.toDouble(&ok);
            require(ok && std::isfinite(d),step+" invalid number");
            QByteArray num(8,0);
            qToLittleEndian(std::bit_cast<quint64>(d),num.data());
            rhs+=field("GLFN",0)+block("MUN",num);
        }else if(kind==2052){
            require(value=="1" || value=="0",step+" invalid boolean");rhs+=field("LOOB",value=="1");
        }else{
            require(kind==258);rhs+=block("TXET",wide(value));
        }
    }else{
        auto fn=a.type==A::GetClipboard?QString("GetClipboardText"):actionTypeToString(a.type);
        // The AMK 109 function picker serializes the misspelled name verbatim.
        if(a.type==A::GetLastBmpRegionWidth)fn="GetLastBmpRegionWdith";
        rhs=field("EPYT",2049)+block("NUF",wide(fn))+field("TSIL",0);
        if(resultSignatures.contains(a.type))rhs+=writeArguments(a,resultSignatures.value(a.type),step);
        if(a.type==A::CreateObject){
            auto prog=p.value("progId").toString();
            require(!prog.isEmpty() && !prog.contains('$') && !prog.contains('%') && !prog.contains(QChar::Null));
            rhs+=block(argKey(0),field("EPYT",258)+block("TXET",wide(prog)));
        }
    }
    return field("EPYT",2050)+block("RAV",lhs)+block("LAV",rhs);
}
void parseCall(const QByteArray& bytes,Action& a,const QString& step){
    const auto call=fields(bytes);
    const auto fn=decode(call.value("NUF"));
    require(number(call,"EPYT")==2049 && !number(call,"TSIL"),step+" unsupported expression");
    if(readArguments(call,statementSignatures,a,step))return;
    const bool type=fn=="TypeText";
    require(type || fn=="MessageBox" || fn=="SetClipboardText",step+" unsupported function "+fn);
    require(call.size()==(type?5:4),step+" invalid argument count");
    auto text=fields(call.value(argKey(0)));
    require(text.size()==2 && number(text,"EPYT")==258 && text.contains("TXET"),step+" expected literal string");
    a.params["text"]=decode(text.value("TXET"));
    a.params["literalText"]=true;
    if(type){
        auto flag=fields(call.value(argKey(1)));
        require(flag.size()==2 && number(flag,"EPYT")==2052,step+" expected boolean");
        int paste=number(flag,"LOOB");
        require(paste==0 || paste==1,step+" invalid boolean");
        a.type=paste?A::PasteText:A::TypeText;
    }else a.type=fn=="MessageBox"?A::MessageBox:A::SetClipboard;
}
QByteArray encodeCall(const Action& a,const QString& step){
    const auto& p=a.params;
    if(statementSignatures.contains(a.type))
        return field("EPYT",2049)+block("NUF",wide(actionTypeToString(a.type)))+field("TSIL",0)
            +writeArguments(a,statementSignatures.value(a.type),step);
    const auto value=p.value("text").toString();
    require(!value.contains(QChar::Null) && value.size()<524288 && !p.value("timeoutMs").toInt() &&
        p.value("windowTitle").toString().isEmpty() && p.value("childPath").toString().isEmpty(),step+" unsupported call options");
    require(p.value("literalText").toBool() || (!value.contains("${") && value.count('%')<2),
        step+" export requires literal text");
    const bool type=a.type==A::TypeText || a.type==A::PasteText;
    const auto fn=type?"TypeText":a.type==A::MessageBox?"MessageBox":"SetClipboardText";
    auto bytes=field("EPYT",2049)+block("NUF",wide(fn))+field("TSIL",0);
    bytes+=block(argKey(0),field("EPYT",258)+block("TXET",wide(value)));
    if(type)bytes+=block(argKey(1),field("EPYT",2052)+field("LOOB",a.type==A::PasteText));
    return bytes;
}
void parse(Reader& reader, Script& script,int depth) {
    require(depth<32);
    int idx=0,branch=0;
    while(reader.more()) {
        QByteArray recordKey;
        auto data=reader.read(recordKey);
        require(u32(recordKey)==0x49000000u+idx++ && script.actions.size()<100000);
        auto f=fields(data);
        int type=number(f,"EPYT");
        Action a;
        a.delayMs=number(f,"YLD");
        a.enabled=!number(f,"SID");
        a.comment=decode(f.value("EMAN"));
        require(a.delayMs>=0 && a.delayMs<=86400000);
        const auto step=QString("AMK #%1 (type %2)").arg(script.actions.size()+1).arg(type);
        for(auto k=f.cbegin();k!=f.cend();++k) {
            const auto key=k.key();
            const bool extra=type==2 && key.size()==4 && key.back()>='1' && key.back()<='9'
                && (key.startsWith("BMP") || key.startsWith("SML") || key.startsWith("CMT"));
            const auto allowed=QByteArray("EPYT EMAN YLD SID BUS").split(' ');
            require(extra || allowed.contains(key)
                || ((type==27 || type==28) && key=="LTIT")
                || (type==29 && QByteArray("RPPA LTIT TUOT TNUT TIWS FI").split(' ').contains(key))
                || (type==24 && (key=="TIAW" || key=="DNAR"))
                || (type==26 && key=="lbL")
                || (type==42 && key=="EDOC")
                || (type==43 && key=="TMC")
                || (type==8 && QByteArray("PTPL OT EMIT").split(' ').contains(key))
                || (type==2 && QByteArray("NPMB LMS TMC TUOT ODF ODT FI MTA TNUT").split(' ').contains(key))
                || ((type==33 || type==34) && key=="EDOC")
                || (type==12 && (key=="SOPX" || key=="SOPY"))
                || (type==4 && (key=="SFOX" || key=="SFOY"))
                || (type==5 && (key=="NTBM" || key=="TKLC"))
                || (type==14 && (key=="TVE" || key=="LRCS"))
                || (type==19 && QByteArray("CER LER DPS").split(' ').contains(key)),step+" unknown field "+QString::fromLatin1(key));
        }
        if(branch) require(type==branch,step+" incomplete IF");
        if(type>=27 && type<=29){
            const auto title=decode(f.value("LTIT"));
            require(!title.trimmed().isEmpty(),step+" missing window title");
            a.params={{"title",title},{"exactTitle",true}};
            if(type==29){
                const auto unit=decode(f.value("TNUT"));
                const int timeout=number(f,"TUOT");
                const int scale=unit=="sec"?1000:unit=="ms"?1:unit=="min"?60000:0;
                require(scale && timeout>=-1 && qint64(timeout)*scale<=INT_MAX,step+" unsupported timeout");
                a.params["timeoutMs"]=timeout<0?0:timeout*scale;
                a.params["neverTimeout"]=timeout<0;
                a.params["legacyUnit"]=unit;
                a.params["disappear"]=!number(f,"RPPA");
                a.params["activate"]=number(f,"TIWS")!=0;
                a.type=number(f,"FI")?A::IfWindowExists:A::WaitForWindow;
                if(a.type==A::IfWindowExists)branch=6;
            }else a.type=type==27?A::CloseWindow:A::SwitchToWindow;
        }else if(type==24){
            auto wait=f.value("TIAW");
            require(wait.size()==8 && u32(wait,4)==0 && u32(wait)<=INT_MAX,step+" invalid wait");
            a.type=A::Delay;
            a.params={{"ms",int(u32(wait))},{"afterMs",a.delayMs},{"randomDelay",number(f,"DNAR")!=0}};
            a.delayMs=int(u32(wait));
        }else if(type==25 || type==26){
            a.type=type==25?A::Label:A::Goto;
            const auto name=type==25?a.comment:decode(f.value("lbL"));
            require(!name.trimmed().isEmpty(),step+" empty label");
            a.params["name"]=name;
            if(type==25)a.comment.clear();
        }else if(type==41)a.type=A::StopScript;
        else if(type==42){
            a.type=A::ExitScript;
            if(f.contains("EDOC")){
                auto expr=fields(f.value("EDOC"));
                if(number(expr,"EPYT")==257){
                    a.params["value"]=QString::number(coordinate(f.value("EDOC")));
                    a.params["legacyNumber"]=true;
                }else{
                    require(number(expr,"EPYT")==258 && expr.size()==2 && expr.contains("TXET"),step+" unsupported return");
                    a.params["value"]=decode(expr.value("TXET"));
                    a.params["literalText"]=true;
                }
            }
        }else if(type==43){
            a.type=A::Comment;
            require(f.contains("TMC"),step+" missing comment");
            if(!a.comment.isEmpty())a.params["legacyName"]=a.comment;
            a.comment=decode(f.value("TMC"));
        }else if(type==8){
            int end=number(f,"OT");
            require(!number(f,"PTPL") && end>0,step+" unsupported For loop");
            a.type=A::ForLoop;
            a.params={{"start",1},{"end",end},{"step",1},{"var","i"},{"legacyTime",decode(f.value("EMIT"))}};
            branch=9;
        }else if(type==9){
            require(branch==9,step+" unmatched Next");
            a.type=A::EndFor;branch=0;
        }else if(type==10 || type==11){
            a.type=type==10?A::ContinueLoop:A::ExitLoop;
        }else if(type==33)parseAssignment(f.value("EDOC"),a,step);
        else if(type==34)parseCall(f.value("EDOC"),a,step);
        else if(type==12 || type==4) {
            a.type=type==12?A::MouseMove:A::MouseMoveRelative;
            a.params[type==12?"x":"dx"]=coordinate(f.value(type==12?"SOPX":"SFOX"));
            a.params[type==12?"y":"dy"]=coordinate(f.value(type==12?"SOPY":"SFOY"));
        } else if(type==5) {
            const int btn=number(f,"NTBM"), dbl=number(f,"TKLC");
            require(btn>=0 && btn<=2 && (dbl==0 || dbl==1),step+" invalid click");
            a.type=dbl?A::MouseDoubleClick:A::MouseClick;
            a.params["button"]=btn==0?"left":btn==2?"right":"middle";
        } else if(type==14) {
            int event=number(f,"TVE"),amount=number(f,"LRCS");
            require(event>=1 && event<=8 && amount>=0,step+" invalid mouse event");
            if(event>=7){
                require(amount>0,step+" empty scroll");
                a.type=A::MouseScroll;
                a.params["delta"]=event==7?-amount:amount;
            }else{
                a.type=event%2?A::MouseDown:A::MouseUp;
                a.params["button"]=event<=2?"left":event<=4?"right":"middle";
                a.params["legacyScroll"]=amount;
            }
        } else if(type==2) {
            const bool condition=number(f,"FI")!=0;
            a.type=condition?A::IfPictureExists:A::SearchPicture;
            const auto unit=decode(f.value("TNUT")),onMiss=decode(f.value("ODT"));
            const auto action=decode(f.value("ODF"));
            const int mta=number(f,"MTA");
            const int scale=unit=="sec"?1000:unit=="ms"?1:unit=="min"?60000:0;
            const bool validAction=action=="move click" || (!condition && (action=="move" || action=="move rclick" || action=="move dclick"));
            require(scale && (onMiss=="continue" || onMiss=="stop tip") && validAction && (mta==0 || mta==1),
                step+" unsupported search mode");
            const int rawTimeout=number(f,"TUOT");
            require(rawTimeout>=-1 && (rawTimeout<0 || qint64(rawTimeout)*scale<=86400000));
            const qint64 timeout=rawTimeout<0?0:qint64(rawTimeout)*scale;
            auto png=bitmap(f.value("NPMB"));
            auto id="amk_"+a.id;
            script.embeddedImages.insert(id,png);
            const int score=number(f,"LMS");
            require(score>0 && score<=100);
            const bool clickFound=!condition && action!="move";
            a.params={{"imageId",id},{"similarity",score},{"timeoutMs",int(timeout)},
                      {"onNotFound",onMiss=="continue"?"continue":"stop"},{"clickOnFound",clickFound},
                      {"conditionClick",condition},{"moveCursorTopLeft",mta!=0},{"legacyUnit",unit},
                      {"legacyPixelMatch",true}};
            if(rawTimeout<0) a.params["neverTimeout"]=true;
            if(!condition && action=="move") a.params["moveOnFound"]=true;
            if(!condition && action=="move rclick") a.params["button"]="right";
            if(!condition && action=="move dclick") a.params["doubleClick"]=true;
            QVariantList variants;
            for(int i=1;i<=9;++i) {
                auto suffix=QByteArray::number(i);
                if(!f.contains("BMP"+suffix)) continue;
                int similarity=number(f,"SML"+suffix);
                require(similarity>0 && similarity<=100);
                variants.append(QVariantMap{{"png",QString::fromLatin1(bitmap(f.value("BMP"+suffix)).toBase64())},
                                            {"similarity",similarity}});
            }
            if(!variants.isEmpty()) a.params["variants"]=variants;
            if(condition) branch=6;
        } else if(type==6 || type==7) {
            require(type==branch,step+" unexpected branch");
            a.type=type==6?A::Else:A::EndIf;
            branch=type==6?7:0;
        } else if(type==19) {
            a.type=A::PlayRecord;
            const auto dataRec=f.value("CER"),speed=f.value("DPS");
            require(dataRec.size()%12==0 && dataRec.size()<=6000000 && speed.size()==8);
            double rate=std::bit_cast<double>(qFromLittleEndian<quint64>(speed.constData()));
            require(rate>=10 && rate<=1000);
            a.params={{"mode",number(f,"LER")?"relative":"fixed"},{"speedPercent",qRound(rate)}};
            qint64 wait=0;
            for(int i=0;i<dataRec.size();i+=12) {
                auto header=u32(dataRec,i);
                int kind=header&65535;
                if(kind==10) {wait+=u32(dataRec,i+8);continue;}
                require(kind==8 || kind==9,step+" unsupported recorded event");
                RecordedEvent ev;
                ev.type=kind==8?RecordedEventType::KeyDown:RecordedEventType::KeyUp;
                ev.keyCode=header>>16;
                ev.keyName=keyName(ev.keyCode);
                require(!ev.keyName.isEmpty(),step+" unsupported key");
                ev.delayMs=wait; wait=0;
                a.recordedEvents.append(ev);
            }
            require(!wait && !a.recordedEvents.empty(),step+" incomplete recording");
        } else require(false,step+" unsupported action");
        script.actions.append(a);
        if(f.contains("BUS")) {
            require(a.type==A::IfPictureExists || a.type==A::IfWindowExists || a.type==A::Else || a.type==A::ForLoop);
            const auto sub=f.value("BUS");
            Reader child{sub};
            parse(child,script,depth+1);
        }
    }
    require(!branch,"Incomplete AMK condition");
}
}
bool ScriptIO::readLegacy(const QByteArray& bytes,Script& out,QString* error) {
    try {
        Reader reader{bytes};
        QByteArray key;
        auto header=reader.read(key);
        require(key==QByteArray("SMA\0",4) && header.startsWith("Automatic Mouse and Keyboard Script File"));
        auto version=reader.read(key);
        require(key==QByteArray("REV\0",4) && u32(version)==109,"Only AMK revision 109 is supported");
        Script script;
        parse(reader,script,0);
        out=std::move(script);
        return true;
    } catch (const QString& why) {
        if(error) *error=why;
        return false;
    }
}

namespace {
QByteArray encodeBitmap(const QByteArray& png) {
    auto im=VisionEngine::decodePng(png).convertToFormat(QImage::Format_ARGB32);
    require(!im.isNull() && im.width()<=8192 && im.height()<=8192 && im.sizeInBytes()<=64*1024*1024);
    return field("W",im.width())+field("H",im.height())+field("PB",32)
        +block("XIP",QByteArray(reinterpret_cast<const char*>(im.constBits()),im.sizeInBytes()));
}
QByteArray encodeSteps(const Script& script,int& index,int depth) {
    require(depth<32);
    QByteArray result;
    int ordinal=0;
    bool expectEnd=false,expectNext=false;
    while(index<script.actions.size()) {
        const auto& a=script.actions.at(index);
        if(depth && !expectEnd && !expectNext && (a.type==A::Else || a.type==A::EndIf || a.type==A::EndFor)) break;
        ++index;
        const QString step=QString("AMK 109 #%1: %2").arg(index).arg(actionTypeToString(a.type));
        const auto& p=a.params;
        const bool condition=a.type==A::IfPictureExists || a.type==A::IfWindowExists;
        const int type=a.type==A::CloseWindow?27:a.type==A::SwitchToWindow?28:
            a.type==A::WaitForWindow || a.type==A::IfWindowExists?29:condition || a.type==A::SearchPicture ? 2 : a.type==A::Else ? 6 :
            a.type==A::EndIf ? 7 : a.type==A::PlayRecord ? 19 :
            a.type==A::Delay?24:a.type==A::Label?25:a.type==A::Goto?26:
            a.type==A::StopScript?41:a.type==A::ExitScript?42:a.type==A::Comment?43:a.type==A::ForLoop?8:a.type==A::EndFor?9:
            a.type==A::ContinueLoop?10:a.type==A::ExitLoop?11:
            assignmentType(a.type)?33:
            a.type==A::TypeText || a.type==A::PasteText || a.type==A::SetClipboard || a.type==A::MessageBox || statementSignatures.contains(a.type) ? 34 :
            a.type==A::MouseMove?12:a.type==A::MouseMoveRelative?4:
            a.type==A::MouseClick || a.type==A::MouseDoubleClick ? 5 :
            a.type==A::MouseScroll || a.type==A::MouseUp || a.type==A::MouseDown ? 14 : 0;
        require(type && !a.breakpoint && (expectNext==(type==9)) && a.delayMs>=0 && (!expectEnd || type==6 || type==7),step+" unsupported");
        auto data=field("EPYT",type);
        const auto label=type==25?p.value("name").toString():type==43?p.value("legacyName").toString():a.comment;
        if(!label.isEmpty()) data+=block("EMAN",wide(label));
        const auto delay=type==24?p.value("afterMs",0).toInt():a.delayMs;
        require(delay>=0 && delay<=86400000,step+" invalid delay");
        data+=field("YLD",delay)+field("SID",!a.enabled);
        if(type>=27 && type<=29){
            const auto title=p.value("title").toString();
            require(!title.trimmed().isEmpty() && !title.contains(QChar::Null) && !title.contains('$') && title.count('%')<2 &&
                (p.value("exactTitle").toBool() || title.contains('*') || title.contains('?')),step+" use exact title or wildcard");
            if(type==29)data+=field("RPPA",!p.value("disappear").toBool());
            data+=block("LTIT",wide(title));
            if(type==29){
                bool ok=false;
                const auto ms=p.value("timeoutMs",condition?0:5000).toString().toInt(&ok);
                require(ok && ms>=0,step+" invalid timeout");
                auto unit=p.value("legacyUnit","sec").toString();
                int multiplier=unit=="min"?60000:unit=="sec"?1000:1;
                if(ms%multiplier || multiplier==1){multiplier=1;unit="ms";}
                data+=field("TUOT",p.value("neverTimeout").toBool()?-1:ms/multiplier)+block("TNUT",wide(unit))
                    +field("TIWS",p.value("activate").toBool())+field("FI",condition);
            }
        }else if(type==24){
            bool ok=false;int ms=p.value("ms",a.delayMs).toString().toInt(&ok);
            require(ok && ms>=0,step+" invalid wait");
            data+=block("TIAW",le(ms)+le(0))+field("DNAR",p.value("randomDelay").toBool());
        }else if(type==25 || type==26){
            auto name=p.value("name").toString();
            require(!name.trimmed().isEmpty() && (type!=25 || a.comment.isEmpty()),step+" invalid label");
            if(type==26)data+=block("lbL",wide(name));
        }else if(type==41 || type==42){
            if(type==42){
                const auto val=p.value("value").toString();
                if(p.value("legacyNumber").toBool())data+=block("EDOC",encodeCoordinate(val));
                else if(!val.isEmpty() || p.value("literalText").toBool()){
                    require(p.value("literalText").toBool() || (!val.contains('$') && !val.contains('%')),step+" expected literal return");
                    data+=block("EDOC",field("EPYT",258)+block("TXET",wide(val)));
                }
            }
        }else if(type==43)data+=block("TMC",wide(a.comment));
        else if(type==8){
            bool ok=false;
            int end=p.value("end",5).toString().toInt(&ok);
            require(ok && end>0 && p.value("start",1).toString()=="1" && p.value("step",1).toString()=="1"
                && p.value("var","i")=="i" && p.value("loopMode","range")=="range",step+" only fixed loops supported");
            data+=field("PTPL",0)+field("OT",end)+block("EMIT",wide(p.value("legacyTime","1 hour").toString()));
            auto body=encodeSteps(script,index,depth+1);
            if(!body.isEmpty())data+=block("BUS",body);
            expectNext=true;
        }else if(type==9)expectNext=false;
        else if(type==10 || type==11)require(depth>0,step+" outside loop");
        else if(type==33)data+=block("EDOC",encodeAssignment(a,step));
        else if(type==34)data+=block("EDOC",encodeCall(a,step));
        else if(type==4 || type==12){
            data+=block(type==12?"SOPX":"SFOX",encodeCoordinate(p.value(type==12?"x":"dx")))
                 +block(type==12?"SOPY":"SFOY",encodeCoordinate(p.value(type==12?"y":"dy")));
        } else if(type==5 || type==14) {
            for(auto key:{"x","y","windowTitle","childPath"})
                require(p.value(key).toString().isEmpty(),step+" unsupported target");
            const auto button=p.value("button","left").toString();
            require(button=="left" || button=="right" || button=="middle",step+" invalid button");
            if(type==5){
                data+=field("NTBM",button=="left"?0:button=="right"?2:1)+field("TKLC",a.type==A::MouseDoubleClick);
            } else if(a.type==A::MouseScroll){
                bool ok=false;
                const auto delta=p.value("delta",-120).toLongLong(&ok);
                require(ok && delta && delta>=-2147483647 && delta<=2147483647,step+" invalid scroll");
                data+=field("TVE",delta<0?7:8)+field("LRCS",int(qAbs(delta)));
            } else {
                const int event=button=="left"?1:button=="right"?3:5;
                data+=field("TVE",event+(a.type==A::MouseUp))+field("LRCS",p.value("legacyScroll",100).toInt());
            }
        } else if(type==2) {
            for(auto k:{"rotation360","circularMask","multiScaleHiDpi","onlyMoving","useTransparentColor"})
                require(!p.value(k).toBool(),step+" unsupported "+k);
            for(auto k:{"trackMs","offsetX","offsetY","roiW","roiH"}) require(!p.value(k).toInt(),step+" unsupported "+k);
            for(auto k:{"varX","varY","varCount","varAngle"}) require(p.value(k).toString().isEmpty(),step+" unsupported "+k);
            const auto btn=p.value("button","left").toString();
            const bool dbl=p.value("doubleClick").toBool();
            const bool moveOnly=!condition && !p.value("clickOnFound",true).toBool() && p.value("moveOnFound").toBool();
            const bool validBtn=(btn=="left") || (!condition && btn=="right" && !dbl && !moveOnly);
            require(p.value("neighborMode","none")=="none" && p.value("matchIndex",1).toInt()==1 && validBtn &&
                    !(condition && dbl) &&
                    (condition ? p.value("conditionClick").toBool() : (p.value("clickOnFound",true).toBool() || moveOnly)),
                    step+" unsupported mode");
            const QString foundAction=moveOnly?QStringLiteral("move"):dbl?QStringLiteral("move dclick"):
                btn=="right"?QStringLiteral("move rclick"):QStringLiteral("move click");
            data+=block("NPMB",encodeBitmap(script.embeddedImages.value(p.value("imageId").toString())))
                +field("LMS",p.value("similarity",90).toInt())+block("TMC",wide(""));
            int n=0;
            for(const auto& item:p.value("variants").toList()) {
                require(++n<=9);
                auto v=item.toMap();
                auto suffix=QByteArray::number(n);
                data+=block("BMP"+suffix,encodeBitmap(QByteArray::fromBase64(v.value("png").toString().toLatin1())))
                    +field("SML"+suffix,v.value("similarity",95).toInt())+block("CMT"+suffix,wide(""));
            }
            const bool never=p.value("neverTimeout").toBool();
            bool msOk=false;
            const int ms=p.value("timeoutMs",3000).toString().trimmed().toInt(&msOk);
            require(never || (msOk && ms>=0 && ms<=86400000),step+" invalid timeout");
            auto unit=p.value("legacyUnit","sec").toString();
            if(unit!="ms" && unit!="sec" && unit!="min") unit=QStringLiteral("sec");
            int multiplier=unit=="min"?60000:unit=="sec"?1000:1;
            if(!never && (ms%multiplier || (multiplier==1 && unit!="ms"))){
                if(ms%1000==0 && unit!="ms"){multiplier=1000;unit="sec";}
                else{multiplier=1;unit="ms";}
            }
            data+=field("TUOT",never?-1:ms/multiplier)+block("ODF",wide(foundAction))
                +block("ODT",wide(p.value("onNotFound")=="stop"?"stop tip":"continue"))
                +field("FI",condition)+field("MTA",p.value("moveCursorTopLeft",true).toBool()?1:0)+block("TNUT",wide(unit));
        } else if(type==19) {
            QByteArray events;
            for(const auto& ev:a.recordedEvents) {
                require(ev.type==RecordedEventType::KeyDown || ev.type==RecordedEventType::KeyUp,step+" unsupported event");
                int code=ev.keyCode;
                if(code<=0 || code>255 || keyName(code)!=ev.keyName) {
                    for(code=1;code<=255;++code) if(keyName(code)==ev.keyName) break;
                }
                require(code<=255 && !ev.keyName.isEmpty() && ev.delayMs>=0 && ev.delayMs<=86400000,step+" unsupported key");
                if(ev.delayMs) events+=le(10|(633<<16))+le(0)+le(quint32(ev.delayMs));
                events+=le((ev.type==RecordedEventType::KeyDown?8:9)|(code<<16))+le(0)+le(0);
            }
            QByteArray speed(8,0);
            qToLittleEndian(std::bit_cast<quint64>(p.value("speedPercent",100).toDouble()),speed.data());
            data+=block("CER",events)+field("LER",p.value("mode")=="relative")+block("DPS",speed);
        } else require(expectEnd,step+" unmatched branch");
        if(condition || type==6) {
            const auto body=encodeSteps(script,index,depth+1);
            if(!body.isEmpty()) data+=block("BUS",body);
            require(index<script.actions.size(),step+" missing EndIf");
            if(type==6) require(script.actions.at(index).type==A::EndIf,step+" duplicate Else");
            if(condition && script.actions.at(index).type==A::EndIf) {
                result+=block(le(0x49000000+ordinal++),data);
                data=field("EPYT",6)+field("YLD",0)+field("SID",0);
            }
            expectEnd=true;
        } else if(type==7) expectEnd=false;
        result+=block(le(0x49000000+ordinal++),data);
        require(result.size()<=128*1024*1024);
    }
    require(!expectEnd && !expectNext);
    return result;
}
}
bool ScriptIO::writeLegacy(const QString& path,const Script& script,QString* error) {
    try {
        require(!script.actions.isEmpty(),"Empty script");
        int idx=0;
        auto bytes=block("SMA",QByteArray("Automatic Mouse and Keyboard Script File, http://www.robot-soft.com")+char(0))
            +field("REV",109)+encodeSteps(script,idx,0);
        Script check;
        if(!readLegacy(bytes,check,error)) return false;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit()) {
            if(error) *error=file.errorString();
            return false;
        }
        return true;
    } catch (const QString& why) {
        if(error) *error=why;
        return false;
    }
}
} // namespace openamk
