#include "postingroute.h"
#include "core/article.h"
#include "nntp/nntpclient.h"

#include <QtWidgets>
#include "pluginicon.h"
#include <QNetworkProxy>
#include <QUrl>

namespace {
QString trRoute(const char *text) { return QCoreApplication::translate("PostingRoute", text); }

class RouteMark final : public QWidget {
public:
    explicit RouteMark(QWidget *parent) : QWidget(parent) { setFixedSize(52, 52); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto base = palette().color(QPalette::Highlight);
        QLinearGradient gradient(0, 0, 52, 52);
        gradient.setColorAt(0, base.lighter(124)); gradient.setColorAt(1, base.darker(124));
        p.setBrush(gradient); p.setPen(Qt::NoPen); p.drawRoundedRect(rect(), 14, 14);
        p.setPen(QPen(palette().highlightedText(), 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        QPolygonF plane{{10,24},{41,12},{31,39},{23,30},{19,34},{20,27},{41,12}};
        p.drawPolyline(plane);
        p.drawLine(QPointF(10,24),QPointF(20,27));
    }
};

QLabel *caption(const QString &text, QWidget *parent, bool strong = false)
{
    auto *label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    auto font = label->font();
    if (strong) font.setWeight(QFont::DemiBold);
    label->setFont(font);
    return label;
}

QStringList destinationGroups(const QString &input)
{
    static const QRegularExpression valid(QStringLiteral(R"(^[a-z0-9+_-]+(?:\.[a-z0-9+_-]+)*$)"));
    QStringList groups;
    for (const auto &part : input.split(',')) {
        const auto group = part.trimmed().toLower();
        if (!valid.match(group).hasMatch() || group.startsWith("rb.") || group == "rb") return {};
        if (!groups.contains(group)) groups.append(group);
    }
    return groups;
}
}

RouteReceipt reviewPostingRoute(QWidget *parent, const QJsonObject &manifest, const RouteDraft &draft)
{
    const QString name = manifest["name"].toString();
    const QUrl endpoint(manifest["server"].toString());
    const QString address = endpoint.host() + ":" + QString::number(endpoint.port(563));
    const QString prefix = "plugins/routes/" + manifest["id"].toString() + "/";
    const QString uncertainKey = draft.settingsPrefix + "unconfirmedRoute";
    QSettings settings;
    QDialog dialog(parent);
    dialog.setObjectName("postingRouteReview");
    dialog.setWindowTitle(name);
    dialog.resize(850, 555);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(22, 20, 22, 18);
    layout->setSpacing(15);
    auto *heading = new QHBoxLayout;
    const auto icon = pluginIcon(manifest);
    if (icon.isNull()) {
        heading->addWidget(new RouteMark(&dialog));
    } else {
        auto *logo = new QLabel(&dialog);
        logo->setObjectName("routeLogo");
        logo->setPixmap(icon.pixmap(QSize(52, 52), dialog.devicePixelRatioF()));
        heading->addWidget(logo);
    }
    heading->addSpacing(5);
    auto *titles = new QVBoxLayout;
    auto *title = caption(name, &dialog, true);
    auto titleFont = title->font(); titleFont.setPointSizeF(23); title->setFont(titleFont);
    titles->addWidget(title);
    titles->addWidget(caption(trRoute("Usenet posting  ·  TLS to %1").arg(address), &dialog));
    heading->addLayout(titles, 1);
    layout->addLayout(heading);

    auto *columns = new QHBoxLayout;
    columns->setSpacing(16);
    auto *controls = new QWidget(&dialog);
    controls->setMaximumWidth(285);
    auto *left = new QVBoxLayout(controls);
    left->setContentsMargins(0, 4, 0, 0);
    left->setSpacing(8);
    left->addWidget(caption(trRoute("Posting alias"), controls, true));
    auto *alias = new QLineEdit(settings.value(prefix + "alias").toString(), controls);
    alias->setObjectName("routeAlias"); alias->setAccessibleName(trRoute("Posting alias"));
    const QString defaultFrom = manifest["defaultFrom"].toString();
    alias->setMaxLength(200);
    alias->setPlaceholderText(defaultFrom.isEmpty() ? trRoute("Alias or posting address") : defaultFrom);
    left->addWidget(alias);
    if (!defaultFrom.isEmpty()) {
        if (alias->text().trimmed().isEmpty()) alias->setText(defaultFrom);
        auto *restore = new QPushButton(trRoute("Use %1").arg(defaultFrom.section(" <", 0, 0)), controls);
        restore->setAutoDefault(false);
        left->addWidget(restore);
        QObject::connect(restore, &QPushButton::clicked, alias, [alias, defaultFrom] {
            alias->setText(defaultFrom);
        });
    }
    left->addWidget(caption(defaultFrom.isEmpty() ? trRoute("Use an independent alias or address.") : trRoute("Leave blank to use %1, or enter your own alias or address.").arg(defaultFrom.section(" <", 0, 0)), controls));
    left->addSpacing(10);
    left->addWidget(caption(trRoute("Connection"), controls, true));
    auto *route = new QComboBox(controls);
    route->setObjectName("routeProxy"); route->setAccessibleName(trRoute("Connection"));
    route->addItem(trRoute("Direct connection"), "direct");
    route->addItem(trRoute("Use current server’s proxy"), "inherit");
    route->addItem(trRoute("SOCKS5 proxy"), "socks5");
    route->addItem(trRoute("HTTP CONNECT proxy"), "http");
    const auto saved = settings.value(prefix + "proxy", draft.proxyType == "none" || draft.proxyType.isEmpty() ? "direct" : "inherit").toString();
    route->setCurrentIndex(route->findData(saved));
    left->addWidget(route);
    auto *proxyFields = new QWidget(controls);
    auto *pair = new QHBoxLayout(proxyFields); pair->setContentsMargins(0, 0, 0, 0);
    auto *host = new QLineEdit(settings.value(prefix + "host").toString(), proxyFields);
    host->setPlaceholderText(trRoute("Proxy host")); host->setAccessibleName(trRoute("Proxy host")); host->setObjectName("routeProxyHost");
    auto *port = new QSpinBox(proxyFields); port->setRange(1, 65535);
    port->setValue(settings.value(prefix + "port", 1080).toInt());
    port->setAccessibleName(trRoute("Proxy port")); port->setObjectName("routeProxyPort");
    pair->addWidget(host, 1); pair->addWidget(port);
    left->addWidget(proxyFields);
    auto *routeHint = caption({}, controls);
    left->addWidget(routeHint);
    left->addStretch();
    columns->addWidget(controls, 2);

    auto *card = new QFrame(&dialog); card->setObjectName("routeCard");
    auto *right = new QVBoxLayout(card); right->setContentsMargins(16, 13, 16, 14);
    right->addWidget(caption(trRoute("Outgoing article"), card, true));
    auto *preview = new QPlainTextEdit(card); preview->setObjectName("routeSource");
    preview->setAccessibleName(trRoute("Outgoing article source")); preview->setReadOnly(true);
    auto sourceFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    sourceFont.setPointSizeF(qMax(11.0, dialog.font().pointSizeF()));
    preview->setFont(sourceFont);
    preview->setFrameStyle(QFrame::NoFrame); right->addWidget(preview, 1);
    columns->addWidget(card, 4);
    layout->addLayout(columns, 1);
    auto *status = caption({}, &dialog); status->setObjectName("routeStatus");
    layout->addWidget(status);
    auto *footer = new QHBoxLayout; footer->addStretch();
    auto *back = new QPushButton(trRoute("Back to draft"), &dialog);
    auto *send = new QPushButton(&dialog);
    send->setObjectName("routeSend"); back->setAutoDefault(false); send->setAutoDefault(false);
    footer->addWidget(back); footer->addWidget(send); layout->addLayout(footer);
    const auto edge = dialog.palette().color(QPalette::WindowText);
    const auto surface = dialog.palette().color(QPalette::Base);
    const QColor border((edge.red() + 4 * surface.red()) / 5, (edge.green() + 4 * surface.green()) / 5,
                        (edge.blue() + 4 * surface.blue()) / 5);
    dialog.setStyleSheet(QStringLiteral(
        "QFrame#routeCard{background:palette(base);border:1px solid %1;border-radius:10px;}"
        "QPlainTextEdit#routeSource{background:palette(base);color:palette(text);border:none;}"
        "QDialog#postingRouteReview QLineEdit,QDialog#postingRouteReview QComboBox,QDialog#postingRouteReview QSpinBox{min-height:28px;}"
        "QPushButton#routeSend{background:palette(highlight);color:palette(highlighted-text);border:1px solid palette(highlight);"
        "border-radius:6px;padding:7px 15px;font-weight:600;} QPushButton#routeSend:disabled{background:palette(button);color:palette(mid);border-color:palette(mid);}").arg(border.name()));

    const auto groups = destinationGroups(draft.groups);
    const QString subject = draft.subject.trimmed();
    const QString body = wrapTextAtColumns(draft.body, 72);
    const QString date = QLocale::c().toString(QDateTime::currentDateTimeUtc(), "ddd, dd MMM yyyy HH:mm:ss") + " +0000";
    QString source;
    QString proxyKind, proxyHost;
    int proxyPort = 0;
    bool busy = false;
    RouteReceipt receipt;
    const auto refresh = [&] {
        if (busy) return;
        const QString nick = alias->text().trimmed();
        const QString selected = route->currentData().toString();
        const bool inherit = selected == "inherit";
        const bool custom = selected == "socks5" || selected == "http";
        proxyKind = inherit ? draft.proxyType : selected;
        proxyHost = inherit ? draft.proxyHost : host->text().trimmed();
        proxyPort = inherit ? draft.proxyPort : port->value();
        proxyFields->setVisible(custom);
        routeHint->setText(selected == "direct" ? trRoute("The posting server sees the source IP of this connection.") :
            inherit && proxyHost.isEmpty() ? trRoute("The active server has no configured proxy.") :
            proxyHost.isEmpty() ? trRoute("Enter the proxy host and port.") :
            trRoute("Via %1:%2. A proxy failure stops delivery.").arg(proxyHost).arg(proxyPort));
        const bool usingDefault = !defaultFrom.isEmpty() && (nick.isEmpty() || nick == defaultFrom);
        const QString from = usingDefault ? defaultFrom : nick.contains('@') ? nick : nick + "@invalid.invalid";
        source = "From: " + from + "\nNewsgroups: " + groups.join(',') + "\nSubject: " + subject +
            "\nDate: " + date + "\nMIME-Version: 1.0\nContent-Type: text/plain; charset=UTF-8\nContent-Transfer-Encoding: 8bit\n\n" + body;
        preview->setPlainText(source);
        QString problem;
        static const QRegularExpression aliasPattern(QStringLiteral(R"(^[A-Za-z0-9][A-Za-z0-9_-]{0,47}(?:[.+-][A-Za-z0-9_-]+)*(?:@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)+)?$)"));
        static const QRegularExpression controlsPattern(QStringLiteral("[\\x00-\\x1f\\x7f\\x{2028}\\x{2029}]"));
        if (!usingDefault && !aliasPattern.match(nick).hasMatch()) problem = trRoute("Enter a posting alias or a separate email address.");
        else if (groups.isEmpty() || groups.join(',').size() > 980) problem = trRoute("Enter a public Usenet group in the draft. RootBadger groups use a separate service.");
        else if (subject.isEmpty() || controlsPattern.match(draft.subject).hasMatch() || subject.toUtf8().size() > 980 || body.trimmed().isEmpty())
            problem = trRoute("Return to the draft and enter a single-line subject and message.");
        else if (selected != "direct" && ((proxyKind != "http" && proxyKind != "socks5") || proxyHost.isEmpty() || !proxyPort))
            problem = trRoute("Choose a configured proxy or select Direct connection explicitly.");
        else if (draft.body.contains("-----BEGIN PGP ") || draft.body.contains("\n-- \n") || draft.body.startsWith("-- \n"))
            problem = trRoute("Remove the pasted signature or OpenPGP block from the draft before sending.");
        else for (const auto &marker : draft.identityMarkers) {
            if (!marker.trimmed().isEmpty() && (nick.compare(marker, Qt::CaseInsensitive) == 0 ||
                draft.body.contains(marker, Qt::CaseInsensitive) || subject.contains(marker, Qt::CaseInsensitive))) {
                problem = trRoute("The alias, subject or message contains your regular profile identity or signature. Edit it before sending.");
                break;
            }
        }
        send->setEnabled(problem.isEmpty());
        const auto shortAlias = send->fontMetrics().elidedText(usingDefault ? from.section(" <", 0, 0) : nick, Qt::ElideMiddle, 210);
        send->setText(shortAlias.isEmpty() ? trRoute("Send article") : trRoute("Send as %1").arg(shortAlias));
        send->setMinimumWidth(qMax(152, send->fontMetrics().horizontalAdvance(send->text()) + 52));
        status->setText(!problem.isEmpty() ? problem : settings.contains(uncertainKey)
            ? trRoute("An earlier attempt may have arrived. Check the group before sending again.")
            : trRoute("Review names and quoted text. The posting server may add delivery headers."));
    };
    QObject::connect(alias,&QLineEdit::textChanged,&dialog,refresh);
    QObject::connect(route,&QComboBox::currentIndexChanged,&dialog,refresh);
    QObject::connect(host,&QLineEdit::textChanged,&dialog,refresh);
    QObject::connect(port,&QSpinBox::valueChanged,&dialog,refresh);
    QObject::connect(back,&QPushButton::clicked,&dialog,&QDialog::reject);
    refresh();

    QObject::connect(send, &QPushButton::clicked, &dialog, [&] {
        if (busy || !send->isEnabled()) return;
        if (settings.contains(uncertainKey) && QMessageBox::question(&dialog, trRoute("Send again?"),
                trRoute("The earlier attempt may have arrived. Send another copy?"),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        busy = true; controls->setEnabled(false); send->setEnabled(false);
        status->setText(trRoute("Connecting to %1…").arg(address));
        auto *client = new NntpClient(&dialog);
        auto started = std::make_shared<bool>(false);
        auto *deadline = new QTimer(client);
        deadline->setSingleShot(true);
        const auto failed = [&, client](const QString &message) {
            client->disconnect(&dialog);
            client->deleteLater();
            busy = false; controls->setEnabled(true); refresh();
            status->setText(message);
        };
        QObject::connect(deadline, &QTimer::timeout, &dialog, [started, failed] {
            failed(*started ? trRoute("Delivery unconfirmed. Check the group before retrying.") :
                              trRoute("Connection timed out. Your draft was kept."));
        });
        deadline->start(60000);
        QObject::connect(client, &NntpClient::connected, &dialog, [&, client, started, failed] {
            *started = true;
            settings.setValue(uncertainKey, manifest["id"].toString()); settings.sync();
            if (settings.status() != QSettings::NoError) {
                failed(trRoute("Could not save the draft’s delivery state. Sending stopped.")); return;
            }
            status->setText(trRoute("Sending to %1…").arg(address));
            auto lines = source.split('\n');
            for (auto &line : lines) if (line.startsWith('.')) line.prepend('.');
            client->post(lines.join("\r\n").toUtf8() + "\r\n");
        }, Qt::SingleShotConnection);
        QObject::connect(client, &NntpClient::postSucceeded, &dialog, [&](const QString &id) {
            receipt = {true, id}; settings.remove(uncertainKey); dialog.accept();
        });
        QObject::connect(client, &NntpClient::postFailed, &dialog, [&, failed](const QString &reason, bool uncertain) {
            if (!uncertain) settings.remove(uncertainKey);
            failed(uncertain ? trRoute("Delivery unconfirmed. Check the group before retrying.") : trRoute("Server declined the post: %1").arg(reason));
        });
        QObject::connect(client, &NntpClient::errorOccurred, &dialog, [failed, started](const QString &reason) {
            if (!*started) failed(trRoute("Connection failed. Draft kept. %1").arg(reason));
        });
        const auto proxy = proxyKind == "http" ? QNetworkProxy::HttpProxy :
                           proxyKind == "socks5" ? QNetworkProxy::Socks5Proxy : QNetworkProxy::NoProxy;
        client->connectToServer(endpoint.host(), endpoint.port(563), {}, {}, true, proxy, proxyHost, proxyPort);
    });
    dialog.exec();
    settings.setValue(prefix + "alias", alias->text().trimmed());
    settings.setValue(prefix + "proxy", route->currentData());
    settings.setValue(prefix + "host", host->text().trimmed());
    settings.setValue(prefix + "port", port->value());
    return receipt;
}
