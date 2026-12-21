#pragma once
#include <QString>
#include <QJsonArray>
#include <memory>

namespace openamk {
// Object references are local to the current script execution and its sub-scripts.
class Automation {
public:
    Automation();
    ~Automation();
    bool create(const QString& name,const QString& progId,QString& error);
    bool release(const QString& name);
    bool invoke(const QString& name,const QString& member,const QString& flag,const QJsonArray& args,
                const QString& resultName,QString& value,QString& error);
private:
    struct State;
    std::unique_ptr<State> state;
};
}
