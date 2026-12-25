#pragma once

#include <QJsonObject>
#include <QStringList>

class QWidget;

struct RouteDraft {
    QString groups, subject, body, settingsPrefix;
    QStringList identityMarkers;
    QString proxyType, proxyHost;
    int proxyPort = 0;
};

struct RouteReceipt {
    bool accepted = false;
    QString messageId;
};

RouteReceipt reviewPostingRoute(QWidget *parent, const QJsonObject &manifest, const RouteDraft &draft);
