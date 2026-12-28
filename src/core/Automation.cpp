#include "core/Automation.hpp"
#include <QMap>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <oleauto.h>
#include <objbase.h>
#include <wrl/client.h>
#endif

namespace openamk {
#ifdef _WIN32
using Dispatch=Microsoft::WRL::ComPtr<IDispatch>;
struct Automation::State {
    HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    QMap<QString,Dispatch> objects;
    ~State(){
        objects.clear();
        if(SUCCEEDED(init))CoUninitialize();
    }
};
namespace {
QString hrMessage(const QString& name,HRESULT hr){
    return QString("COM %1 (HRESULT 0x%2)").arg(name).arg(quint32(hr),8,16,QChar('0'));
}
struct Arguments {
    std::vector<VARIANTARG> values;
    explicit Arguments(size_t count):values(count){for(auto& v:values)VariantInit(&v);}
    ~Arguments(){for(auto& v:values)VariantClear(&v);}
};
struct Result {
    VARIANT value{};
    EXCEPINFO ex{};
    ~Result(){
        VariantClear(&value);
        SysFreeString(ex.bstrSource);SysFreeString(ex.bstrDescription);SysFreeString(ex.bstrHelpFile);
    }
};
QString stringValue(BSTR s){return s?QString::fromWCharArray(s,int(SysStringLen(s))):QString();}
}
bool Automation::create(const QString& name,const QString& progId,QString& error){
    if(FAILED(state->init) && state->init!=RPC_E_CHANGED_MODE){error=hrMessage("init",state->init);return false;}
    if(name.isEmpty() || progId.isEmpty() || progId.contains(QChar::Null)){error="Missing COM object name or ProgID";return false;}
    CLSID cls{};
    auto hr=CLSIDFromProgIDEx(progId.toStdWString().c_str(),&cls);
    Dispatch obj;
    if(SUCCEEDED(hr))hr=CoCreateInstance(cls,nullptr,CLSCTX_INPROC_SERVER|CLSCTX_LOCAL_SERVER,
        IID_IDispatch,reinterpret_cast<void**>(obj.GetAddressOf()));
    if(FAILED(hr)){error=hrMessage(progId,hr);return false;}
    state->objects.insert(name,obj);
    return true;
}
bool Automation::release(const QString& name){return state->objects.remove(name)>0;}
bool Automation::invoke(const QString& name,const QString& member,const QString& flag,const QJsonArray& args,
                        const QString& resultName,QString& value,QString& error){
    auto obj=state->objects.value(name);
    if(!obj || member.isEmpty() || member.contains(QChar::Null)){error="Unknown COM object or empty member";return false;}
    auto method=member.toStdWString();
    LPOLESTR identifier=method.data();
    DISPID id{};
    auto hr=obj->GetIDsOfNames(IID_NULL,&identifier,1,LOCALE_USER_DEFAULT,&id);
    if(FAILED(hr)){error=hrMessage(member,hr);return false;}
    const WORD flags=flag=="get"?DISPATCH_PROPERTYGET:flag=="put"?DISPATCH_PROPERTYPUT:
        flag=="putref"?DISPATCH_PROPERTYPUTREF:flag=="auto"?DISPATCH_METHOD|DISPATCH_PROPERTYGET:DISPATCH_METHOD;
    Arguments arguments(size_t(args.size()));
    auto scalar=[&](VARIANT& v,const QJsonValue& a){
        if(a.isString()){
            auto s=a.toString();v.vt=VT_BSTR;
            v.bstrVal=SysAllocStringLen(reinterpret_cast<const OLECHAR*>(s.utf16()),UINT(s.size()));
            if(!v.bstrVal){error="COM allocation failed";return false;}
        }else if(a.isBool()){
            v.vt=VT_BOOL;v.boolVal=a.toBool()?VARIANT_TRUE:VARIANT_FALSE;
        }else if(a.isDouble()){
            double n=a.toDouble();
            if(std::trunc(n)==n && n>=INT_MIN && n<=INT_MAX){v.vt=VT_I4;v.lVal=LONG(n);}
            else{v.vt=VT_R8;v.dblVal=n;}
        }else if(a.isNull())v.vt=VT_NULL;
        else{error="Expected scalar COM arguments";return false;}
        return true;
    };
    for(qsizetype i=0;i<args.size();++i){
        auto& v=arguments.values[size_t(args.size()-1-i)];
        const auto a=args.at(i);
        if(a.isObject()){
            auto tag=a.toObject();
            if(tag.value("missing").toBool()){v.vt=VT_ERROR;v.scode=DISP_E_PARAMNOTFOUND;}
            else if(!tag.value("empty").toBool()){
                auto ref=state->objects.value(tag.value("object").toString());
                if(!ref){error="Unknown COM reference";return false;}
                v.vt=VT_DISPATCH;v.pdispVal=ref.Get();v.pdispVal->AddRef();
            }
        }else if(a.isArray()){
            const auto list=a.toArray();
            v.parray=SafeArrayCreateVector(VT_VARIANT,0,ULONG(list.size()));
            if(!v.parray){error="COM array allocation failed";return false;}
            v.vt=VT_ARRAY|VT_VARIANT;
            for(LONG j=0;j<list.size();++j){
                Result item;
                if(!scalar(item.value,list.at(j)))return false;
                hr=SafeArrayPutElement(v.parray,&j,&item.value);
                if(FAILED(hr)){error=hrMessage("array argument",hr);return false;}
            }
        }else if(!scalar(v,a))return false;
    }
    DISPID put=DISPID_PROPERTYPUT;
    DISPPARAMS params{};
    params.rgvarg=arguments.values.data();params.cArgs=UINT(args.size());
    if(flags==DISPATCH_PROPERTYPUT || flags==DISPATCH_PROPERTYPUTREF){params.rgdispidNamedArgs=&put;params.cNamedArgs=1;}
    Result result;
    UINT badArgument=0;
    const bool isPut=(flags==DISPATCH_PROPERTYPUT || flags==DISPATCH_PROPERTYPUTREF);
    hr=obj->Invoke(id,IID_NULL,LOCALE_USER_DEFAULT,flags,&params,isPut?nullptr:&result.value,&result.ex,&badArgument);
    if(FAILED(hr)){
        if(result.ex.pfnDeferredFillIn)result.ex.pfnDeferredFillIn(&result.ex);
        error=hrMessage(member,hr)+" "+stringValue(result.ex.bstrDescription);
        if((hr==DISP_E_TYPEMISMATCH || hr==DISP_E_PARAMNOTFOUND) && badArgument<params.cArgs)
            error+=QString(" (argument %1)").arg(params.cArgs-badArgument);
        return false;
    }
    Result indirect;
    if(result.value.vt&VT_BYREF){
        hr=VariantCopyInd(&indirect.value,&result.value);
        if(FAILED(hr)){error=hrMessage("indirect result",hr);return false;}
    }
    auto& v=(result.value.vt&VT_BYREF)?indirect.value:result.value;
    if(v.vt&VT_ARRAY){
        auto* array=v.parray;
        LONG lo=0,hi=-1;
        if(!array || SafeArrayGetDim(array)!=1 || FAILED(SafeArrayGetLBound(array,1,&lo)) ||
            FAILED(SafeArrayGetUBound(array,1,&hi)) || qint64(hi)-lo>=65536){
            error="Expected a one-dimensional COM array of at most 65536 items";return false;
        }
        QJsonArray list;
        const auto base=VARTYPE(v.vt&VT_TYPEMASK);
        for(qint64 index=lo;index<=hi;++index){
            LONG j=LONG(index);
            Result item;
            auto& e=item.value;
            void* ptr=&e;
            if(base!=VT_VARIANT){
                switch(base){
                case VT_BSTR:case VT_BOOL:case VT_I4:case VT_I2:case VT_UI1:case VT_UI4:case VT_R4:case VT_R8:break;
                default:error="Unsupported COM array element type";return false;
                }
                e.vt=base;ptr=&e.lVal;
            }
            hr=SafeArrayGetElement(array,&j,ptr);
            if(FAILED(hr)){error=hrMessage("array result",hr);return false;}
            switch(e.vt){
            case VT_EMPTY:case VT_NULL:list.append(QJsonValue::Null);break;
            case VT_BOOL:list.append(bool(e.boolVal));break;
            case VT_BSTR:list.append(stringValue(e.bstrVal));break;
            case VT_I4:list.append(int(e.lVal));break;
            case VT_UI4:list.append(double(e.ulVal));break;
            case VT_I2:list.append(int(e.iVal));break;
            case VT_UI1:list.append(int(e.bVal));break;
            case VT_R4:list.append(double(e.fltVal));break;
            case VT_R8:list.append(e.dblVal);break;
            default:error="Unsupported COM array item";return false;
            }
        }
        value=QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
        return true;
    }
    if(v.vt==VT_DISPATCH || v.vt==VT_UNKNOWN){
        if(resultName.isEmpty()){value.clear();return true;}
        IUnknown* ref=v.vt==VT_DISPATCH?static_cast<IUnknown*>(v.pdispVal):v.punkVal;
        if(!ref){state->objects.remove(resultName);value.clear();return true;}
        Dispatch nested;
        if(FAILED(ref->QueryInterface(IID_PPV_ARGS(nested.GetAddressOf())))){
            error="Returned object requires a named IDispatch result";return false;
        }
        state->objects.insert(resultName,nested);value=resultName;return true;
    }
    if(v.vt==VT_NULL || v.vt==VT_EMPTY){value.clear();return true;}
    if(v.vt==VT_BOOL){value=v.boolVal?"1":"0";return true;}
    if(v.vt==VT_R8){value=QString::number(v.dblVal,'g',16);return true;}
    if(v.vt==VT_R4){value=QString::number(v.fltVal,'g',8);return true;}
    Result text;
    hr=VariantChangeType(&text.value,&v,VARIANT_NOVALUEPROP,VT_BSTR);
    if(FAILED(hr)){error=hrMessage("unsupported result type",hr);return false;}
    value=stringValue(text.value.bstrVal);return true;
}
#else
struct Automation::State {};
bool Automation::create(const QString&,const QString&,QString& error){error="COM requires Windows";return false;}
bool Automation::release(const QString&){return false;}
bool Automation::invoke(const QString&,const QString&,const QString&,const QJsonArray&,const QString&,QString&,QString& error){
    error="COM requires Windows";return false;
}
#endif
Automation::Automation():state(std::make_unique<State>()){}
Automation::~Automation()=default;
}
