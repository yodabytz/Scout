#pragma once
#include <QLocale>
#include <QString>
#include <QTranslator>

class ScoutLanguage {
public:
    static QString resolve(const QString &preference, const QStringList &systemLanguages = QLocale::system().uiLanguages());
    static QString preference();
    bool install(const QString &preference);
    QString language() const { return m_language; }
private:
    QTranslator m_qt;
    QTranslator m_scout;
    QString m_language = QStringLiteral("en");
};
