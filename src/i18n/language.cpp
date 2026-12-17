#include "language.h"
#include <QCoreApplication>
#include <QSettings>

QString ScoutLanguage::resolve(const QString &preference, const QStringList &systemLanguages)
{
    const QStringList supported{QStringLiteral("en"), QStringLiteral("it"), QStringLiteral("es"), QStringLiteral("de")};
    const auto code = [](QString locale) { return locale.replace('_', '-').section('-', 0, 0).toLower(); };
    if (!preference.isEmpty() && preference != QStringLiteral("system")) {
        const auto requested = code(preference);
        return supported.contains(requested) ? requested : QStringLiteral("en");
    }
    for (const auto &locale : systemLanguages) {
        const auto requested = code(locale);
        if (supported.contains(requested)) return requested;
    }
    return QStringLiteral("en");
}

QString ScoutLanguage::preference()
{
    return QSettings().value(QStringLiteral("interface/language"), QStringLiteral("system")).toString();
}

bool ScoutLanguage::install(const QString &preference)
{
    Q_INIT_RESOURCE(translations);
    QCoreApplication::removeTranslator(&m_scout);
    QCoreApplication::removeTranslator(&m_qt);
    m_language = resolve(preference);
    if (m_language == QStringLiteral("en")) return true;
    if (!m_scout.load(QStringLiteral(":/i18n/scout_%1.qm").arg(m_language))) {
        m_language = QStringLiteral("en");
        return false;
    }
    if (m_qt.load(QStringLiteral(":/i18n/qtbase_%1.qm").arg(m_language)))
        QCoreApplication::installTranslator(&m_qt);
    QCoreApplication::installTranslator(&m_scout);
    return true;
}
