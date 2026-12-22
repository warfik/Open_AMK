#pragma once

#include "core/Types.hpp"
#include <QObject>
#include <QString>

namespace openamk {

namespace detail {
const char* lookupExtraKey(const char* key, Language lang);
const char* lookupExtraInline(const char* en, Language lang);
} // namespace detail

class Localization : public QObject {
    Q_OBJECT
public:
    static Localization& instance();
    static Language detectSystemLanguage();
    static Language resolveSystemLanguage(const QStringList& uiLanguages, const QString& localeName);

    Language currentLanguage() const { return m_lang; }
    bool usesSystemLanguage() const { return m_followSystem; }
    void setLanguage(Language lang, bool persist = true);
    void setFollowSystemLanguage(bool persist = true);
    void loadFromSettings();
    void applyCliOverride(const QString& langCode);
    bool hasPersistedLanguage() const;

    // Key-based lookup with fallback to English and then raw key
    QString trKey(const char* key) const;
    // Inline lookup used by T(en, ru, de) with translations for all supported languages
    QString trInline(const char* en, const char* ru, const char* de) const;

signals:
    void languageChanged(openamk::Language newLang);

private:
    explicit Localization(QObject* parent = nullptr);
    Language m_lang = Language::En;
    bool m_followSystem = true;
};

inline QString L(const char* key) {
    return Localization::instance().trKey(key);
}

inline QString T(const char* en, const char* ru, const char* de) {
    return Localization::instance().trInline(en, ru, de);
}

} // namespace openamk
