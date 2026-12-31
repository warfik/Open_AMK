#include "core/Workbook.hpp"
#include <QBuffer>
#include <QRegularExpression>
#include <QXmlStreamReader>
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

bool parseSharedStringsXml(const QByteArray& data, QStringList& outStrings) {
    if (data.isEmpty()) return true;
    if (data.contains("<!DOCTYPE")) return false;
    QXmlStreamReader xr(data);
    while (!xr.atEnd()) {
        xr.readNext();
        if (xr.isStartElement() && xr.name() == QLatin1String("si")) {
            QString text;
            int depth = 1;
            while (!xr.atEnd() && depth > 0) {
                xr.readNext();
                if (xr.isStartElement()) {
                    ++depth;
                    if (xr.name() == QLatin1String("t")) {
                        text += xr.readElementText();
                        --depth;
                    } else if (xr.name() == QLatin1String("rPh")) {
                        xr.skipCurrentElement();
                        --depth;
                    }
                } else if (xr.isEndElement()) {
                    --depth;
                }
            }
            outStrings.append(text);
        }
    }
    return !xr.hasError();
}

bool parseRelsXml(const QByteArray& data, QMap<QString, QString>& outPaths) {
    if (data.isEmpty() || data.contains("<!DOCTYPE")) return false;
    QXmlStreamReader xr(data);
    while (!xr.atEnd()) {
        xr.readNext();
        if (xr.isStartElement() && xr.name() == QLatin1String("Relationship")) {
            const auto attrs = xr.attributes();
            const QString id = attrs.value(QLatin1String("Id")).toString();
            const QString target = attrs.value(QLatin1String("Target")).toString();
            if (!id.isEmpty() && !target.isEmpty()) {
                outPaths[id] = QDir::cleanPath(target.startsWith(QLatin1Char('/'))
                                                   ? target.mid(1)
                                                   : (QStringLiteral("xl/") + target));
            }
        }
    }
    return !xr.hasError();
}

bool parseWorkbookSheetsXml(const QByteArray& data, QVector<QPair<QString, QString>>& outTabs) {
    if (data.isEmpty() || data.contains("<!DOCTYPE")) return false;
    QXmlStreamReader xr(data);
    while (!xr.atEnd()) {
        xr.readNext();
        if (xr.isStartElement() && xr.name() == QLatin1String("sheet")) {
            const auto attrs = xr.attributes();
            const QString name = attrs.value(QLatin1String("name")).toString();
            QString rId = attrs.value(QLatin1String(relNS), QLatin1String("id")).toString();
            if (rId.isEmpty()) {
                for (const auto& a : attrs) {
                    if (a.name() == QLatin1String("id")) {
                        rId = a.value().toString();
                        break;
                    }
                }
            }
            outTabs.append({name, rId});
        }
    }
    return !xr.hasError() && !outTabs.isEmpty();
}

bool parseWorksheetXml(const QByteArray& data, const QStringList& sharedStrings, Workbook::Sheet& sheet) {
    if (data.isEmpty() || data.contains("<!DOCTYPE")) return false;
    static const QRegularExpression refRe(QStringLiteral("^([A-Z]{1,3})([1-9][0-9]{0,6})$"));
    QXmlStreamReader xr(data);
    bool foundWorksheet = false;
    int currentRow = 0;
    int currentCol = 0;
    while (!xr.atEnd()) {
        xr.readNext();
        if (!xr.isStartElement()) continue;
        if (!foundWorksheet) {
            if (xr.name() != QLatin1String("worksheet")) return false;
            foundWorksheet = true;
            continue;
        }
        if (xr.name() == QLatin1String("row")) {
            const QString rAttr = xr.attributes().value(QLatin1String("r")).toString();
            bool rOk = false;
            const int parsedRow = rAttr.toInt(&rOk);
            currentRow = (rOk && parsedRow >= 1) ? parsedRow : (currentRow + 1);
            currentCol = 0;
            continue;
        }
        if (xr.name() == QLatin1String("c")) {
            const auto attrs = xr.attributes();
            const QString cellRef = attrs.value(QLatin1String("r")).toString();
            int row = currentRow;
            int col = currentCol + 1;
            if (!cellRef.isEmpty()) {
                const auto m = refRe.match(cellRef);
                if (!m.hasMatch()) return false;
                col = 0;
                for (QChar ch : m.captured(1)) col = col * 26 + ch.unicode() - 64;
                row = m.captured(2).toInt();
            }
            if (col < 1 || col > 16384 || row < 1 || row > 1048576) return false;
            currentRow = row;
            currentCol = col;
            const QString type = attrs.value(QLatin1String("t")).toString();

            bool hasV = false;
            bool hasIs = false;
            bool hasF = false;
            QString vText;
            QString isText;
            int depth = 1;
            while (!xr.atEnd() && depth > 0) {
                xr.readNext();
                if (xr.isStartElement()) {
                    ++depth;
                    if (depth == 2 && xr.name() == QLatin1String("v")) {
                        hasV = true;
                        vText = xr.readElementText();
                        --depth;
                    } else if (depth == 2 && xr.name() == QLatin1String("f")) {
                        hasF = true;
                        xr.skipCurrentElement();
                        --depth;
                    } else if (depth == 2 && xr.name() == QLatin1String("is")) {
                        hasIs = true;
                        int isDepth = 1;
                        while (!xr.atEnd() && isDepth > 0) {
                            xr.readNext();
                            if (xr.isStartElement()) {
                                ++isDepth;
                                if (xr.name() == QLatin1String("t")) {
                                    isText += xr.readElementText();
                                    --isDepth;
                                } else if (xr.name() == QLatin1String("rPh")) {
                                    xr.skipCurrentElement();
                                    --isDepth;
                                }
                            } else if (xr.isEndElement()) {
                                --isDepth;
                            }
                        }
                        --depth;
                    }
                } else if (xr.isEndElement()) {
                    --depth;
                }
            }
            if (xr.hasError()) return false;
            // Skip styled/empty placeholder cells that carry no value, inline string, or formula.
            if (!hasV && !hasIs && !hasF) continue;
            QString value = (type == QLatin1String("inlineStr")) ? isText : vText;
            if (type == QLatin1String("s")) {
                if (!hasV) continue;
                bool ok = false;
                const int idx = value.toInt(&ok);
                if (!ok || idx < 0 || idx >= sharedStrings.size()) return false;
                value = sharedStrings.at(idx);
            }
            sheet.insert({row, col}, value);
        }
    }
    return foundWorksheet && !xr.hasError();
}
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
    QMap<QString,QString> paths;
    if (!parseRelsXml(archive.fileData(QStringLiteral("xl/_rels/workbook.xml.rels")), paths)) return false;

    QStringList strings;
    const QByteArray sharedData = archive.fileData(QStringLiteral("xl/sharedStrings.xml"));
    if (!sharedData.isEmpty() && !parseSharedStringsXml(sharedData, strings)) return false;

    QVector<QPair<QString, QString>> tabs;
    if (!parseWorkbookSheetsXml(archive.fileData(QStringLiteral("xl/workbook.xml")), tabs)) return false;

    Workbook result;
    for (const auto& [name, rId] : tabs) {
        if (!result.add(name)) return false;
        const QString sheetPath = paths.value(rId);
        if (sheetPath.isEmpty()) return false;
        if (!parseWorksheetXml(archive.fileData(sheetPath), strings, result.sheets[name])) return false;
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
