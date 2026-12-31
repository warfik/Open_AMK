#pragma once

#include "core/Automation.hpp"
#include "core/WinExtras.hpp"
#include "core/Workbook.hpp"
#include <QByteArray>
#include <QImage>
#include <QJsonObject>
#include <QMap>
#include <QNetworkAccessManager>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QUuid>
#include <QVariantMap>
#include <cstdint>
#include <memory>

namespace openamk {

struct Connection {
    QString id = QUuid::createUuid().toString();
    QSqlQuery query{QSqlDatabase{}};
    bool row = false;
    ~Connection() {
        query = QSqlQuery(QSqlDatabase{});
        if (QSqlDatabase::contains(id)) QSqlDatabase::removeDatabase(id);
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
    std::unique_ptr<QNetworkAccessManager> networkManager;
    QSet<QString> simulatedObjects;
    QString html;
    QMap<QString, QVariantMap> forms;
    QSet<QString> activeForms;
    QString currentControl, currentForm, currentMessage;
    bool useDefault = false;
    QSet<QString> closing;
    QMap<QString, QMap<QString, int>> rectangles;
    QMap<QString, Workbook> books;
    QMap<QString, QJsonObject> maps;
    QMap<QString, QImage> images;
    QImage mockClipboardImage;
    QMap<QString, std::shared_ptr<Connection>> connections;
    QMap<QString, std::shared_ptr<ProcessSlot>> processes;
    QMap<QString, QString> solvers;
    QMap<QString, QByteArray> binData;

    QNetworkAccessManager& nam() {
        if (!networkManager) networkManager = std::make_unique<QNetworkAccessManager>();
        return *networkManager;
    }
};

} // namespace openamk
