#include "core/Workbook.hpp"
#include <QBuffer>
#include <QDomDocument>
#include <QRegularExpression>
#include <QXmlStreamWriter>
#include <QDir>
#if defined(OPENAMK_ZIP)
#include <private/qzipreader_p.h>
#include <private/qzipwriter_p.h>
#endif

namespace openamk {
bool Workbook::add(const QString& name) {
    if(name.trimmed().isEmpty() || name.size()>31 || name.contains(QRegularExpression(R"([\\/:*?\[\]])"))
        || order.contains(name,Qt::CaseInsensitive)) return false;
    order.append(name);
    sheets.insert(name,Sheet{});
    return true;
}
namespace {
QString letters(int c) {
    QString text;
    while(c>0) { --c; text.prepend(QChar('A'+c%26)); c/=26; }
    return text;
}
constexpr auto mainNS="http://schemas.openxmlformats.org/spreadsheetml/2006/main";
constexpr auto relNS="http://schemas.openxmlformats.org/officeDocument/2006/relationships";
constexpr auto pkgNS="http://schemas.openxmlformats.org/package/2006/relationships";
}

bool Workbook::read(QByteArray bytes,QString& error) {
#if defined(OPENAMK_ZIP)
    error="Invalid or unsupported XLSX workbook";
    QBuffer device(&bytes);
    device.open(QIODevice::ReadOnly);
    QZipReader archive(&device);
    qint64 total=0;
    for(const auto& part:archive.fileInfoList()) {
        if(part.size<0 || part.size>32*1024*1024 || (total+=part.size)>64*1024*1024) return false;
    }
    auto xml=[&](const QString& name) {
        QDomDocument doc;
        const auto data=archive.fileData(name);
        if(data.isEmpty() || data.contains("<!DOCTYPE") || !doc.setContent(data)) return QDomDocument{};
        return doc;
    };
    QMap<QString,QString> paths;
    auto relDoc=xml("xl/_rels/workbook.xml.rels");
    auto rel=relDoc.elementsByTagName("Relationship");
    for(int i=0;i<rel.size();++i) {
        auto n=rel.at(i).toElement();
        auto path=n.attribute("Target");
        paths[n.attribute("Id")]=QDir::cleanPath(path.startsWith('/')?path.mid(1):"xl/"+path);
    }
    QStringList strings;
    auto sharedDoc=xml("xl/sharedStrings.xml");
    auto shared=sharedDoc.elementsByTagName("si");
    for(int i=0;i<shared.size();++i) strings.append(shared.at(i).toElement().text());
    Workbook result;
    auto tabsDoc=xml("xl/workbook.xml");
    auto tabs=tabsDoc.elementsByTagName("sheet");
    if(tabs.isEmpty())return false;
    const QRegularExpression ref("^([A-Z]{1,3})([1-9][0-9]{0,6})$");
    for(int i=0;i<tabs.size();++i) {
        auto n=tabs.at(i).toElement();
        const auto name=n.attribute("name");
        if(!result.add(name))return false;
        auto tab=xml(paths.value(n.attribute("r:id")));
        if(tab.documentElement().tagName()!="worksheet")return false;
        auto cells=tab.elementsByTagName("c");
        auto& sheet=result.sheets[name];
        for(int j=0;j<cells.size();++j) {
            auto c=cells.at(j).toElement();
            auto m=ref.match(c.attribute("r"));
            if(!m.hasMatch())return false;
            int column=0;
            for(QChar ch:m.captured(1)) column=column*26+ch.unicode()-64;
            int row=m.captured(2).toInt();
            if(column>16384 || row>1048576)return false;
            auto type=c.attribute("t");
            QString value=c.firstChildElement(type=="inlineStr"?"is":"v").text();
            if(type=="s") {
                bool ok=false;
                int index=value.toInt(&ok);
                if(!ok || index<0 || index>=strings.size())return false;
                value=strings.at(index);
            }
            sheet.insert({row,column},value);
        }
    }
    *this=std::move(result);
    error.clear();
    return true;
#else
    Q_UNUSED(bytes)
    error="XLSX support requires Qt 6.8+ Core private headers";
    return false;
#endif
}
QByteArray Workbook::write(QString& error) const {
#if defined(OPENAMK_ZIP)
    if(order.empty()){error="No sheets";return {};}
    QByteArray bytes;
    QBuffer device(&bytes);
    device.open(QIODevice::WriteOnly);
    QZipWriter archive(&device);
    auto part=[&](const QString& path,const QString& root,const QString& ns,auto fill) {
        QByteArray data;
        QXmlStreamWriter x(&data);
        x.writeStartDocument();
        x.writeStartElement(root);x.writeDefaultNamespace(ns);
        fill(x);
        x.writeEndDocument();
        archive.addFile(path,data);
    };
    part("[Content_Types].xml","Types","http://schemas.openxmlformats.org/package/2006/content-types",[&](auto& x){
        x.writeEmptyElement("Default");x.writeAttribute("Extension","rels");
        x.writeAttribute("ContentType","application/vnd.openxmlformats-package.relationships+xml");
        auto declare=[&](QString path,QString subtype) {
            x.writeEmptyElement("Override");x.writeAttribute("PartName",path);
            x.writeAttribute("ContentType","application/vnd.openxmlformats-officedocument.spreadsheetml."+subtype+"+xml");
        };
        declare("/xl/workbook.xml","sheet.main");
        for(int i=1;i<=order.size();++i)declare(QString("/xl/worksheets/sheet%1.xml").arg(i),"worksheet");
    });
    auto link=[](auto& x,int i,QString path,QString type) {
        x.writeEmptyElement("Relationship");
        x.writeAttribute("Id","rId"+QString::number(i));x.writeAttribute("Target",path);
        x.writeAttribute("Type",QString::fromLatin1(relNS)+"/"+type);
    };
    part("_rels/.rels","Relationships",pkgNS,[&](auto& x){link(x,1,"xl/workbook.xml","officeDocument");});
    part("xl/_rels/workbook.xml.rels","Relationships",pkgNS,[&](auto& x){
        for(int i=1;i<=order.size();++i)link(x,i,QString("worksheets/sheet%1.xml").arg(i),"worksheet");
    });
    part("xl/workbook.xml","workbook",mainNS,[&](auto& x){
        x.writeNamespace(relNS,"r");
        x.writeStartElement("sheets");
        for(int i=0;i<order.size();++i) {
            auto id=QString::number(i+1);
            x.writeEmptyElement("sheet");x.writeAttribute("name",order.at(i));
            x.writeAttribute("sheetId",id);x.writeAttribute("r:id","rId"+id);
        }
    });
    for(int i=0;i<order.size();++i) {
        part(QString("xl/worksheets/sheet%1.xml").arg(i+1),"worksheet",mainNS,[&](auto& x){
            x.writeStartElement("sheetData");
            int row=0;
            const auto& sheet=sheets.constFind(order.at(i)).value();
            for(auto it=sheet.cbegin();it!=sheet.cend();++it) {
                if(it.key().first!=row) {
                    if(row) x.writeEndElement();
                    row=it.key().first;
                    x.writeStartElement("row");x.writeAttribute("r",QString::number(row));
                }
                x.writeStartElement("c");x.writeAttribute("r",letters(it.key().second)+QString::number(row));
                x.writeAttribute("t","inlineStr");
                x.writeStartElement("is");x.writeStartElement("t");x.writeAttribute("xml:space","preserve");
                x.writeCharacters(it.value());
                x.writeEndElement();x.writeEndElement();x.writeEndElement();
            }
        });
    }
    archive.close();
    if(archive.status()!=QZipWriter::NoError){error="Cannot encode XLSX";return {};}
    error.clear();
    return bytes;
#else
    error="XLSX support requires Qt 6.8+ Core private headers";
    return {};
#endif
}
}
