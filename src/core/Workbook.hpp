#pragma once
#include <QMap>
#include <QStringList>
namespace openamk {
struct Workbook {
    using Position=QPair<int,int>;
    using Sheet=QMap<Position,QString>;
    QStringList order;
    QMap<QString,Sheet> sheets;
    bool add(const QString& name);
    bool read(QByteArray bytes,QString& error);
    QByteArray write(QString& error) const;
};
}
