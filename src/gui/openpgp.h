#pragma once
#include <QByteArray>
#include <QString>
class QWidget;
namespace OpenPgp {
QString program();
bool prepare(QWidget *parent, QByteArray &body, const QString &fingerprint, const QString &address,
             bool includeKey, bool sign, QString *error);
QString displayText(QString text, bool showKeys);
bool isClearSigned(const QByteArray &body);
QString verify(QWidget *parent, const QByteArray &body, QByteArray *verifiedText);
}
