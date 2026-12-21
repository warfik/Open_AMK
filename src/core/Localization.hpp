#pragma once

#include "core/Types.hpp"
#include <QObject>
#include <QString>

namespace openamk {

class Localization : public QObject {
    Q_OBJECT
public:
    static Localization& instance();

    Language currentLanguage() const { return m_lang; }
    void setLanguage(Language lang, bool persist = true);
    void loadFromSettings();
    void applyCliOverride(const QString& langCode);
    bool hasPersistedLanguage() const;

    // Key-based lookup with fallback to English and then raw key
    QString trKey(const char* key) const;

signals:
    void languageChanged(openamk::Language newLang);

private:
    explicit Localization(QObject* parent = nullptr);
    Language m_lang = Language::En;
};

inline QString L(const char* key) {
    return Localization::instance().trKey(key);
}

inline QString T(const char* en, const char* ru, const char* de) {
    const auto lang = Localization::instance().currentLanguage();
    return QString::fromUtf8(lang == Language::Ru ? ru : lang == Language::De ? de : en);
}

} // namespace openamk
