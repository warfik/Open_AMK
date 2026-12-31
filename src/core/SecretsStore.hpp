#pragma once

#include <QString>
#include <QStringList>
#include <cstddef>
#include <optional>

namespace openamk {

void secureZeroMemory(void* ptr, size_t bytes);

class SecretsStore {
public:
    static bool isValidName(const QString& name);
    static QStringList listNames();
    static std::optional<QString> get(const QString& name);
    static bool set(const QString& name, const QString& value, QString* errorOut = nullptr);
    static bool remove(const QString& name);
};

} // namespace openamk
