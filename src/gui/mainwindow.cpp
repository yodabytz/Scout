#include "themesettings.h"
#include "openpgp.h"
#include "xface/xface.h"
#include "plugins/pluginhost.h"
#include "plugins/postingroute.h"
#include "composerspelling.h"
#include "emojipicker.h"
#include "mainwindow.h"
#include "scout_version.h"

#include "nntp/nntpclient.h"
#include "nntp/subscriptionworker.h"
#include "settingsdialog.h"
#include "newsgroupedit.h"
#include "storage/database.h"
#include "storage/transfer.h"
#include <QStackedWidget>
#include <QDropEvent>
#include <QThread>
#include <QFutureWatcher>
#include <QPromise>
#include <QThreadPool>
#include <QProgressDialog>
#include "core/threading.h"
#include "binaries/decoder.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QScrollBar>
#include <memory>
#include <QDir>
#include <QDirIterator>
#include <QDateTime>
#include <QColorDialog>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QInputDialog>
#include <QToolBar>
#include <QToolButton>
#include <QLineEdit>
#include <QListView>
#include <QComboBox>
#include <QCloseEvent>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDockWidget>
#include <QProgressBar>
#include <QProcess>
#include <QTemporaryDir>
#include <QTabWidget>
#include <QPlainTextEdit>
#include <QDialogButtonBox>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QDateEdit>
#include <QGroupBox>
#include <QPainter>
#include <QSettings>
#include <QSignalBlocker>
#include <QShortcut>
#include <QTabBar>
#include <QVariantAnimation>
#include <QTreeWidgetItemIterator>
#include <QTimer>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QMouseEvent>
#include <QPointer>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTextEdit>
#include <QTreeWidget>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>
#include <QPushButton>
#include <QSpinBox>
#include <QCheckBox>
#include <QRadioButton>
#include <QListWidget>
#include <QTabWidget>
#include <QToolBar>
#include <QLoggingCategory>
#include <QEventLoop>
#include <QRegularExpression>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>

Q_LOGGING_CATEGORY(scoutUiLog, "scout.ui")

namespace {

constexpr int maxIconHoverGrowth = 10;

// Animate only the icon artwork so neighboring toolbar controls stay still.
class ToolbarIconHover final : public QObject {
public:
    explicit ToolbarIconHover(QToolButton *button) : QObject(button), motion(this) {
        button->setAttribute(Qt::WA_Hover);
        motion.setStartValue(0.0);
        motion.setEndValue(1.0);
        motion.setEasingCurve(QEasingCurve::InOutSine);
        connect(&motion, &QVariantAnimation::valueChanged, button, [button] { button->update(); });
    }

    void setGrowth(int pixels, QToolButton *button) {
        if (growth == pixels) return;
        growth = pixels;
        motion.stop();
        motion.setDuration(150 + qRound(175.0 * qMax(0, growth - 2) / (maxIconHoverGrowth - 2)));
        motion.setCurrentTime(growth && button->underMouse() ? motion.duration() : 0);
        button->update();
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override {
        auto *button = static_cast<QToolButton *>(object);
        if (!growth) return false;
        switch (event->type()) {
        case QEvent::Enter:
        case QEvent::HoverEnter:
        case QEvent::Leave:
        case QEvent::HoverLeave: {
            const bool entering = event->type() == QEvent::Enter || event->type() == QEvent::HoverEnter;
            motion.setDirection(entering ? QAbstractAnimation::Forward : QAbstractAnimation::Backward);
            if (motion.state() == QAbstractAnimation::Stopped &&
                motion.currentTime() != (entering ? motion.duration() : 0)) motion.start();
            return false;
        }
        default:
            break;
        }
        const qreal progress = motion.currentValue().toReal();
        const qreal amount = growth * progress;
        if (event->type() != QEvent::Paint || amount <= 0 ||
            !button->isEnabled() || button->toolButtonStyle() != Qt::ToolButtonIconOnly) return false;

        QStyleOptionToolButton option;
        option.initFrom(button);
        option.subControls = QStyle::SC_ToolButton;
        option.activeSubControls = QStyle::SC_ToolButton;
        option.state |= QStyle::State_AutoRaise;
        option.state |= button->isDown() ? QStyle::State_Sunken : QStyle::State_Raised;
        option.toolButtonStyle = Qt::ToolButtonIconOnly;
        option.iconSize = button->iconSize();
        QPainter painter(button);
        button->style()->drawComplexControl(QStyle::CC_ToolButton, &option, &painter, button);
        const QPixmap icon = button->icon().pixmap(option.iconSize + QSize(growth, growth), button->devicePixelRatioF(),
                                                  QIcon::Active, button->isChecked() ? QIcon::On : QIcon::Off);
        if (!icon.isNull()) {
            QSizeF drawn = icon.size();
            drawn.scale(QSizeF(option.iconSize) + QSizeF(amount, amount), Qt::KeepAspectRatio);
            QRectF bounds(QPointF(), drawn);
            // Reserve clearance at full size so the icon never dips back down as it grows.
            const qreal clearance = qMax(0, button->height() - option.iconSize.height() - growth) / 2.0;
            const qreal lift = progress * qMin(growth / 2.0, clearance);
            bounds.moveCenter(QRectF(button->rect()).center() - QPointF(0, lift));
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawPixmap(bounds, icon, QRectF(icon.rect()));
        }
        return true;
    }

private:
    QVariantAnimation motion;
    int growth = 0;
};

class ColumnHeaderRule final : public QFrame {
public:
    using QFrame::QFrame;

protected:
    bool event(QEvent *event) override {
        const bool handled = QFrame::event(event);
        if (event->type() == QEvent::Show || event->type() == QEvent::ScreenChangeInternal)
            setFixedHeight(devicePixelRatioF() >= 2 ? 1 : 2);
        return handled;
    }
};
bool safeThemeName(const QString &name)
{
    return !name.isEmpty() && name != QStringLiteral(".") && name != QStringLiteral("..")
        && !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\'))
        && !name.contains(QChar::Null) && !name.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f]")));
}

bool safeThemeRelativePath(const QString &path)
{
    if (path.isEmpty() || QDir::isAbsolutePath(path) || path.contains(QChar::Null)) return false;
    auto normalized = path;
    const auto parts = normalized.replace(QLatin1Char('\\'), QLatin1Char('/')).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const auto &part : parts) if (part == QStringLiteral(".") || part == QStringLiteral("..")) return false;
    return !parts.isEmpty();
}

QString stripQuotedSignature(const QString &body)
{
    QString normalized = body;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const auto lines = normalized.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        if (lines.at(i) == QStringLiteral("-- ")) {
            QStringList kept = lines.mid(0, i);
            while (!kept.isEmpty() && kept.last().trimmed().isEmpty()) kept.removeLast();
            return kept.join(QLatin1Char('\n'));
        }
    }
    return normalized;
}

QColor readArticleColor(const QColor &bodyText, bool dark)
{
    // Read rows should be visibly de-emphasized without inheriting a theme's
    // hue (which made some dark green and purple themes look unreadable).
    // Use a neutral gray with enough contrast for the active surface.
    const int lightness = dark ? 62 : 48;
    return QColor::fromHsl(0, 0, lightness * 255 / 100);
}

QString linkifyEscapedText(const QString &escaped)
{
    static const QRegularExpression urlPattern(
        QStringLiteral("((?:https?|ftp|mailto|news):[^\\s<>\\\"]+|www\\.[^\\s<>\\\"]+)")
    );
    QString result;
    result.reserve(escaped.size() + 64);
    int cursor = 0;
    auto matches = urlPattern.globalMatch(escaped);
    while (matches.hasNext()) {
        const auto match = matches.next();
        result += escaped.mid(cursor, match.capturedStart() - cursor);
        QString visible = match.captured(1);
        while (!visible.isEmpty() && QStringLiteral(".,;:!?)]}").contains(visible.back())) visible.chop(1);
        if (visible.isEmpty()) {
            result += match.captured(1);
        } else {
            const QString href = visible.startsWith(QStringLiteral("www."), Qt::CaseInsensitive)
                ? QStringLiteral("https://") + visible
                : visible;
            result += QStringLiteral("<a href=\"%1\" style=\"color:#4d9fe6; text-decoration:underline;\">%2</a>")
                .arg(href, visible);
            result += match.captured(1).mid(visible.size());
        }
        cursor = match.capturedEnd();
    }
    result += escaped.mid(cursor);
    return result;
}

QString linkifyMessageIds(const QString &value, const QString &linkColor)
{
    const auto escaped = value.toHtmlEscaped();
    static const QRegularExpression expression(QStringLiteral("&lt;[^&<>\\s]+@[^&<>\\s]+&gt;"));
    QString result;
    int cursor = 0;
    auto matches = expression.globalMatch(escaped);
    while (matches.hasNext()) {
        const auto match = matches.next();
        result += escaped.mid(cursor, match.capturedStart() - cursor);
        const auto visible = match.captured(0);
        QString id = visible;
        id.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
        id.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
        id.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
        const auto href = QStringLiteral("scout-messageid:%1").arg(QString::fromLatin1(QUrl::toPercentEncoding(id)));
        result += QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:underline; cursor:pointer;\">%3</a>")
            .arg(href, linkColor, visible);
        cursor = match.capturedEnd();
    }
    result += escaped.mid(cursor);
    return result;
}

struct InlineImagePart {
    QString mimeType;
    QByteArray data;
};

struct MimeBlock {
    bool image = false;
    QString mimeType;
    QByteArray data;
};

struct MimeDisplay {
    QByteArray text;
    QVector<InlineImagePart> images;
    QVector<MimeBlock> blocks;
    bool parsed = false;
};

static QByteArray decodeQuotedPrintable(const QByteArray &source)
{
    QByteArray result;
    for (int i = 0; i < source.size(); ++i) {
        if (source.at(i) != '=') { result.append(source.at(i)); continue; }
        if (i + 2 < source.size() && source.at(i + 1) == '\r' && source.at(i + 2) == '\n') { i += 2; continue; }
        if (i + 1 < source.size() && source.at(i + 1) == '\n') { i += 1; continue; }
        if (i + 2 < source.size()) {
            bool ok = false;
            const int value = QByteArray(source.constData() + i + 1, 2).toInt(&ok, 16);
            if (ok) { result.append(static_cast<char>(value)); i += 2; continue; }
        }
        result.append('=');
    }
    return result;
}

// Some posters paste MIME header encoded-words directly into plain-text bodies.
static QString readableBodyText(const QByteArray &body)
{
    const QString input = QString::fromUtf8(body);
    if (!input.contains(QStringLiteral("=?utf-8?"), Qt::CaseInsensitive)) return input;
    static const QRegularExpression word(
        QStringLiteral(R"(=\?utf-8\?(?:B\?([A-Za-z0-9+/]+={0,2})|Q\?((?:=[0-9A-F]{2}|[!-<>@-~])+))\?=)"),
        QRegularExpression::CaseInsensitiveOption);
    auto matches = word.globalMatch(input);
    QString output;
    qsizetype cursor = 0;
    while (matches.hasNext()) {
        const auto match = matches.next();
        QByteArray decoded;
        if (match.capturedStart(1) >= 0) {
            const auto result = QByteArray::fromBase64Encoding(match.captured(1).toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            if (!result) continue;
            decoded = result.decoded;
        } else {
            decoded = decodeQuotedPrintable(match.captured(2).toLatin1().replace('_', ' '));
        }
        if (!decoded.isValidUtf8() || std::any_of(decoded.cbegin(), decoded.cend(),
                [](unsigned char c) { return c < 32 || c == 127; })) continue;
        output += QStringView(input).mid(cursor, match.capturedStart() - cursor);
        output += QString::fromUtf8(decoded);
        cursor = match.capturedEnd();
    }
    if (!cursor) return input;
    output += QStringView(input).mid(cursor);
    return output;
}

class ArticleFaceLabel final : public QLabel {
public:
    // Only request horizontal space. The title and Headers button set the height.
    QSize sizeHint() const override { return QSize(48 + contentsMargins().right(),0); }
    QSize minimumSizeHint() const override { return QSize(0,0); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const QPixmap image = pixmap();
        if (image.isNull()) return;
        const QRect area = contentsRect();
        const int side = qMin(48,qMin(area.width(),area.height()));
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(QRect(area.right()-side+1,area.center().y()-(side-1)/2,side,side),image,image.rect());
    }
};

static QLabel *articleFaceLabel(QHBoxLayout *header)
{
    auto *face = new ArticleFaceLabel;
    face->setObjectName("articleXFace");
    face->setAccessibleName(QObject::tr("Author’s X-Face"));
    face->setToolTip(QObject::tr("Author’s X-Face"));
    face->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Ignored);
    face->hide();
    header->addWidget(face);
    return face;
}

static QByteArray mimeHeader(const QByteArray &headers, const QByteArray &name)
{
    QByteArray value;
    bool found = false;
    for (const auto &line : headers.split('\n')) {
        if (line.startsWith(' ') || line.startsWith('\t')) {
            if (found) value += ' ' + line.trimmed();
            continue;
        }
        if (found) break;
        const auto colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).compare(name, Qt::CaseInsensitive) == 0) {
            found = true;
            value = line.mid(colon + 1).trimmed();
        }
    }
    return value.trimmed();
}

static QByteArray decodeMimeTransfer(const QByteArray &payload, const QByteArray &encoding)
{
    if (encoding.trimmed().compare("base64", Qt::CaseInsensitive) == 0) return QByteArray::fromBase64(payload);
    if (encoding.trimmed().compare("quoted-printable", Qt::CaseInsensitive) == 0) return decodeQuotedPrintable(payload);
    return payload;
}

class FolderTree final : public QTreeWidget {
public:
    std::function<void(QString,QString)> moveFolder;
protected:
    void dropEvent(QDropEvent *event) override {
        if (event->source() != this || !currentItem()) return;
        auto *target = itemAt(event->position().toPoint());
        const auto source = currentItem()->data(0,Qt::UserRole).toString();
        if (source.isEmpty()) return;
        const auto destination = target ? target->data(0,Qt::UserRole).toString() : QString();
        event->ignore(); // The database owns the move. Qt must not delete source rows after the drag.
        QTimer::singleShot(0,this,[this,source,destination]{ moveFolder(source,destination); });
    }
};

static QMap<QString, QString> normalizedArticleFields(const QStringList &rawHeaders)
{
    QMap<QString, QString> fields;
    QString currentName;
    for (const auto &rawLine : rawHeaders) {
        const QString line = rawLine.trimmed();
        if ((rawLine.startsWith(QLatin1Char(' ')) || rawLine.startsWith(QLatin1Char('\t'))) && !currentName.isEmpty()) {
            fields[currentName] += QLatin1Char(' ') + line;
            continue;
        }
        const int colon = rawLine.indexOf(QLatin1Char(':'));
        if (colon <= 0) {
            currentName.clear();
            continue;
        }
        currentName = rawLine.left(colon).trimmed().toLower();
        fields[currentName] = decodeHeaderValue(rawLine.mid(colon + 1).trimmed().toUtf8());
    }
    return fields;
}

static QString mimeBaseType(const QByteArray &value)
{
    const QByteArray trimmed = value.trimmed();
    const int separator = trimmed.indexOf(';');
    return QString::fromLatin1((separator >= 0 ? trimmed.left(separator) : trimmed)).trimmed();
}

static MimeDisplay parseMimeDisplay(const Article &article)
{
    MimeDisplay display;
    const QByteArray topHeaders = article.rawHeaders.join(QStringLiteral("\r\n")).toUtf8();
    const QByteArray contentType = mimeHeader(topHeaders, "Content-Type");
    const QByteArray transfer = mimeHeader(topHeaders, "Content-Transfer-Encoding");
    const QByteArray decodedBody = decodeMimeTransfer(article.body, transfer);
    const auto type = contentType.trimmed().toLower();
    if (!type.startsWith("multipart/")) {
        if (type.startsWith("image/")) {
            QImage image = QImage::fromData(decodedBody);
            if (!image.isNull() && decodedBody.size() <= 16 * 1024 * 1024) {
                const auto mimeType = mimeBaseType(type);
                display.images.append(InlineImagePart{mimeType, decodedBody});
                display.blocks.append(MimeBlock{true, mimeType, decodedBody});
            }
            display.parsed = !display.images.isEmpty();
        } else if (type.isEmpty() || type.startsWith("text/") || (mimeBaseType(type) == "application/pgp-keys" && decodedBody.startsWith("-----BEGIN PGP PUBLIC KEY BLOCK-----"))) {
            display.parsed = true;
            display.text = decodedBody;
            display.blocks.append(MimeBlock{false, {}, decodedBody});
        }
        return display;
    }
    const auto boundaryMatch = QRegularExpression(QStringLiteral("boundary\\s*=\\s*(?:\\\"([^\\\"]+)\\\"|([^;\\s]+))"), QRegularExpression::CaseInsensitiveOption).match(QString::fromLatin1(contentType));
    if (!boundaryMatch.hasMatch()) { display.text = article.body; return display; }
    const QByteArray boundary = (boundaryMatch.captured(1).isEmpty() ? boundaryMatch.captured(2) : boundaryMatch.captured(1)).toUtf8();
    const auto parts = article.body.split('\n');
    QByteArray part;
    auto consumePart = [&display](const QByteArray &rawPart) {
        QByteArray item = rawPart;
        while (item.startsWith("\r") || item.startsWith("\n")) item.remove(0, 1);
        const int separator = item.indexOf("\r\n\r\n") >= 0 ? item.indexOf("\r\n\r\n") : item.indexOf("\n\n");
        if (separator < 0) return;
        const int separatorLength = item.indexOf("\r\n\r\n") == separator ? 4 : 2;
        const QByteArray headers = item.left(separator);
        QByteArray payload = item.mid(separator + separatorLength);
        while (payload.endsWith('\n') || payload.endsWith('\r')) payload.chop(1);
        const QByteArray typeHeader = mimeHeader(headers, "Content-Type");
        const QByteArray decoded = decodeMimeTransfer(payload, mimeHeader(headers, "Content-Transfer-Encoding"));
        if (typeHeader.trimmed().toLower().startsWith("image/")) {
            if (decoded.size() <= 16 * 1024 * 1024 && display.images.size() < 20 && !QImage::fromData(decoded).isNull()) {
                const auto mimeType = mimeBaseType(typeHeader);
                display.images.append(InlineImagePart{mimeType, decoded});
                display.blocks.append(MimeBlock{true, mimeType, decoded});
            }
        } else if (typeHeader.trimmed().toLower().startsWith("text/plain") ||
                   (mimeBaseType(typeHeader).toLower() == "application/pgp-keys" && decoded.startsWith("-----BEGIN PGP PUBLIC KEY BLOCK-----"))) {
            display.text += decoded;
            if (!display.text.endsWith('\n')) display.text += '\n';
            display.blocks.append(MimeBlock{false, {}, decoded});
        }
    };
    const QByteArray marker = "--" + boundary;
    for (const auto &line : parts) {
        if (line.trimmed().startsWith(marker)) { if (!part.isEmpty()) consumePart(part); part.clear(); if (line.trimmed().endsWith("--")) break; }
        else part += line + '\n';
    }
    if (!part.isEmpty()) consumePart(part);
    display.parsed = !display.images.isEmpty() || !display.text.isEmpty();
    if (!display.parsed) display.text = article.body;
    return display;
}

// Branch roles belong to a single rendered view. Only valid Message-IDs are persisted.
static constexpr int foldedRole = Qt::UserRole + 20;
static constexpr int unreadInsideRole = Qt::UserRole + 21;
static constexpr int eligibleUnreadRole = Qt::UserRole + 22;

class ArticleTreeWidget final : public QTreeWidget {
public:
    using QTreeWidget::QTreeWidget;

protected:
    void drawRow(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem rowOption(option);
        if (!(option.state & QStyle::State_Selected)) {
            const QSettings settings;
            const QString themeName = property("scoutTheme").toString();
            const bool dark = settings.value(QStringLiteral("appearance/darkMode"), false).toBool();
            const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
            auto themeColor = [&](const QString &name, const QColor &fallback) {
                const QVariant value = settings.value(QStringLiteral("appearance/themes/%1/%2/%3").arg(themeName, mode, name));
                const QColor color = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
                return color.isValid() ? color : fallback;
            };
            const QColor body = themeName == QStringLiteral("Default")
                ? (dark ? QColor(QStringLiteral("#252b32")) : QColor(Qt::white))
                : themeColor(QStringLiteral("bodyBackground"), dark ? QColor(QStringLiteral("#252b32")) : QColor(Qt::white));
            const QColor alternate = themeName == QStringLiteral("Default")
                ? (dark ? QColor(QStringLiteral("#2b323a")) : QColor(QStringLiteral("#f5f7fa")))
                : themeColor(QStringLiteral("alternateBackground"), body.darker(dark ? 112 : 106));
            const auto *item = itemFromIndex(index);
            const int stripe = item ? item->data(0, Qt::UserRole + 11).toInt() : index.row();
            const QColor rowColor = (stripe % 2) == 0 ? alternate : body;
            rowOption.backgroundBrush = rowColor;
            rowOption.palette.setBrush(QPalette::Base, rowColor);
            rowOption.palette.setBrush(QPalette::AlternateBase, rowColor);
        }
        QTreeWidget::drawRow(painter, rowOption, index);
    }

    void drawBranches(QPainter *painter, const QRect &rect, const QModelIndex &index) const override
    {
        // Keep the native expander for conversation roots, but leave reply
        // rows visually clean. Their child state remains expandable because
        // this only suppresses painting, not the model's branch state.
        if (index.parent().isValid() && !property("rememberBranches").toBool()) return;
        QTreeWidget::drawBranches(painter, rect, index);
    }
};

class ArticleTreeItem final : public QTreeWidgetItem {
public:
    using QTreeWidgetItem::QTreeWidgetItem;

    bool operator<(const QTreeWidgetItem &other) const override
    {
        const int column = treeWidget() ? treeWidget()->sortColumn() : 0;
        if (column == 5) {
            const auto left = data(0, Qt::UserRole + 10).toLongLong();
            const auto right = other.data(0, Qt::UserRole + 10).toLongLong();
            if (left != right) return left < right;
        }
        return QTreeWidgetItem::operator<(other);
    }
};

class ThreadTreeDelegate final : public QStyledItemDelegate {
public:
    explicit ThreadTreeDelegate(QTreeWidget *tree) : QStyledItemDelegate(tree), m_tree(tree) {}

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (!index.isValid()) return;
        QStyleOptionViewItem themedOption(option);
        const QSettings stripeSettings;
        const QString stripeThemeName = m_tree->property("scoutTheme").toString();
        if (!(option.state & QStyle::State_Selected)) {
            const bool dark = stripeSettings.value(QStringLiteral("appearance/darkMode"), false).toBool();
            const QString stripeMode = dark ? QStringLiteral("dark") : QStringLiteral("light");
            auto color = [&](const QString &name, const QColor &fallback) {
                const QVariant value = stripeSettings.value(QStringLiteral("appearance/themes/%1/%2/%3").arg(stripeThemeName, stripeMode, name));
                const QColor parsed = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
                return parsed.isValid() ? parsed : fallback;
            };
            const QColor body = stripeThemeName == QStringLiteral("Default")
                ? (dark ? QColor(QStringLiteral("#252b32")) : QColor(Qt::white))
                : color(QStringLiteral("bodyBackground"), dark ? QColor(QStringLiteral("#252b32")) : QColor(Qt::white));
            const QColor alternate = stripeThemeName == QStringLiteral("Default")
                ? (dark ? QColor(QStringLiteral("#2b323a")) : QColor(QStringLiteral("#f5f7fa")))
                : color(QStringLiteral("alternateBackground"), body.darker(dark ? 112 : 106));
            const auto *item = m_tree->itemFromIndex(index);
            const int stripe = item ? item->data(0, Qt::UserRole + 11).toInt() : index.row();
            const QColor rowColor = (stripe % 2) == 0 ? alternate : body;
            themedOption.backgroundBrush = rowColor;
            themedOption.palette.setBrush(QPalette::Base, rowColor);
            themedOption.palette.setBrush(QPalette::AlternateBase, rowColor);
        }
        if (index.column() == 1 && (index.data().toString() == QStringLiteral("○") || index.data().toString() == QStringLiteral("●"))) {
            // Paint the status ourselves: symbol fonts can turn an envelope
            // into a missing-glyph box or an ambiguous emoji on some systems.
            QStyleOptionViewItem markerOption(themedOption);
            initStyleOption(&markerOption, index);
            const bool unread = markerOption.text == QStringLiteral("●");
            markerOption.text.clear();
            m_tree->style()->drawControl(QStyle::CE_ItemViewItem, &markerOption, painter, m_tree);
            const QColor ink = markerOption.palette.color((option.state & QStyle::State_Selected)
                ? QPalette::HighlightedText : QPalette::Text);
            const qreal diameter = qBound(7.0, option.fontMetrics.height() * 0.5, 11.0);
            const QPointF center = QRectF(option.rect).center();
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(QPen(ink, 1.4));
            painter->setBrush(unread ? QBrush(ink) : QBrush(Qt::NoBrush));
            painter->drawEllipse(QRectF(center.x() - diameter / 2, center.y() - diameter / 2, diameter, diameter));
            painter->restore();
            return;
        }
        if (index.column() != 0) {
            QStyledItemDelegate::paint(painter, themedOption, index);
            return;
        }
        const int depth = index.data(Qt::UserRole + 2).toInt();
        const int indentation = m_tree->indentation();
        QStyleOptionViewItem contentOption(themedOption);
        QStyledItemDelegate::paint(painter, contentOption, index);
        if (depth <= 0) return;
        const QRect textRect = QApplication::style()->subElementRect(QStyle::SE_ItemViewItemText, &contentOption, m_tree);
        // With real nested QTreeWidgetItems, Qt has already applied the
        // indentation to option.rect. Back out the current depth to locate
        // the shared branch origin, then connect to the actual text edge.
        const int treeOrigin = textRect.left() - (depth * indentation);
        const int subjectLeft = textRect.left();
        const int top = contentOption.rect.top();
        const int middle = contentOption.rect.center().y();
        const int bottom = contentOption.rect.bottom();
        QSettings settings;
        const bool dark = settings.value(QStringLiteral("appearance/darkMode"), false).toBool();
        const QString themeName = stripeThemeName;
        const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
        const QVariant borderValue = settings.value(QStringLiteral("appearance/themes/%1/%2/border").arg(themeName, mode));
        QColor border = borderValue.canConvert<QColor>() ? borderValue.value<QColor>() : QColor(borderValue.toString());
        if (themeName == QStringLiteral("Default") || !border.isValid()) border = dark ? QColor(QStringLiteral("#7891a8")) : QColor(QStringLiteral("#657789"));
        QPen pen(border);
        pen.setWidth(1);
        painter->save();
        painter->setPen(pen);

        const auto ancestorFlags = index.data(Qt::UserRole + 3).toString();
        for (int level = 0; level < depth - 1; ++level) {
            if (level < ancestorFlags.size() && ancestorFlags.at(level) == QLatin1Char('0')) {
                const int x = treeOrigin + (level * indentation) + indentation / 2;
                painter->drawLine(x, top, x, bottom);
            }
        }
        const bool lastChild = index.data(Qt::UserRole + 4).toBool();
        const int x = treeOrigin + ((depth - 1) * indentation) + indentation / 2;
        painter->drawLine(x, top, x, lastChild ? middle : bottom);
        painter->drawLine(x, middle, subjectLeft - 2, middle);
        painter->restore();
    }

private:
    QTreeWidget *m_tree;
};
}

namespace {
class LinkPreviewBrowser final : public QTextBrowser {
public:
    LinkPreviewBrowser(QStatusBar *bar, QWidget *parent = nullptr) : QTextBrowser(parent), m_bar(bar) {
        viewport()->setMouseTracking(true);
        connect(this, &QTextEdit::textChanged, this, [this] { clearPreview(); });
    }

protected:
    void mouseMoveEvent(QMouseEvent *event) override {
        QTextBrowser::mouseMoveEvent(event);
        const QString anchor = anchorAt(event->position().toPoint());
        if (anchor.isEmpty()) { clearPreview(); return; }
        const auto url = source().resolved(QUrl(anchor));
        m_preview = url.toString(QUrl::FullyEncoded | QUrl::RemovePassword);
        if (m_bar && m_bar->currentMessage() != m_preview) m_bar->showMessage(m_preview);
    }
    bool viewportEvent(QEvent *event) override {
        if (event->type() == QEvent::Leave || event->type() == QEvent::Hide) clearPreview();
        return QTextBrowser::viewportEvent(event);
    }

private:
    void clearPreview() {
        if (m_bar && !m_preview.isEmpty() && m_bar->currentMessage() == m_preview) m_bar->clearMessage();
        m_preview.clear();
    }
    QPointer<QStatusBar> m_bar;
    QString m_preview;
};

QStatusBar *dialogLinkStatus(QWidget *parent)
{
    auto *bar = new QStatusBar(parent);
    bar->setSizeGripEnabled(false);
    return bar;
}

class ServerRowDelegate final : public QStyledItemDelegate {
public:
    explicit ServerRowDelegate(QComboBox *combo) : QStyledItemDelegate(combo), m_combo(combo) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override {
        return {228, option.fontMetrics.height() * 2 + 15};
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool highlighted = option.state.testFlag(QStyle::State_Selected);
        const auto &palette = option.palette;
        const QColor ink = palette.color(highlighted ? QPalette::HighlightedText : QPalette::Text);
        const QRect row = option.rect.adjusted(3, 2, -3, -2);
        if (highlighted) {
            p->setPen(Qt::NoPen);
            p->setBrush(palette.highlight());
            p->drawRoundedRect(row, 6, 6);
        }
        const int mid = row.center().y();
        const QRect name(row.left() + 12, row.top() + 2, row.width() - 45, mid - row.top());
        auto font = option.font;
        font.setWeight(QFont::DemiBold);
        p->setFont(font);
        p->setPen(ink);
        p->drawText(name, Qt::AlignLeft | Qt::AlignBottom,
                    p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, name.width()));
        font = option.font;
        if (font.pointSizeF() > 0) font.setPointSizeF(qMax(9.0, font.pointSizeF() - 1));
        p->setFont(font);
        QColor secondary = ink;
        secondary.setAlpha(210);
        p->setPen(secondary);
        const QRect detail(name.left(), mid + 2, name.width(), row.bottom() - mid - 2);
        p->drawText(detail, Qt::AlignLeft | Qt::AlignTop,
                    p->fontMetrics().elidedText(index.data(Qt::AccessibleDescriptionRole).toString(), Qt::ElideRight, detail.width()));
        if (index.row() == m_combo->currentIndex()) {
            p->setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const qreal x = row.right() - 16;
            const QPointF check[] = {{x - 4, qreal(mid)}, {x - 1, mid + 3.}, {x + 5, mid - 4.}};
            p->drawPolyline(check, 3);
        }
        p->restore();
    }
private:
    QComboBox *m_combo;
};

class ToolbarSwitcher final : public QComboBox {
public:
    enum Kind { Server, ArticleView };
    ToolbarSwitcher(Kind kind, QWidget *parent) : QComboBox(parent), m_kind(kind) {
        setObjectName(kind == Server ? "serverSwitcher" : "articleViewSwitcher");
        setAccessibleName(kind == Server ? tr("Switch server") : tr("Article view"));
        setToolTip(kind == Server ? tr("Switch server and use its assigned posting profile") : tr("Limit the article list"));
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        auto *list = new QListView(this);
        list->setUniformItemSizes(true);
        list->setMinimumWidth(kind == Server ? 244 : 154);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setView(list);
        if (kind == Server) setItemDelegate(new ServerRowDelegate(this));
        setStyleSheet(QStringLiteral("QComboBox { combobox-popup: 0; }"
            "QComboBox#articleViewSwitcher QAbstractItemView::item { min-height: 26px; padding: 1px 8px; }"
            "QComboBox QAbstractItemView { background: palette(base); border: 1px solid palette(mid); padding: 3px; outline: none; }"));
    }

    QSize sizeHint() const override {
        return {qBound(140, QComboBox::sizeHint().width() + 44, 236), qMax(32, fontMetrics().height() + 13)};
    }
    QSize minimumSizeHint() const override { return {128, sizeHint().height()}; }

    void showPopup() override {
        for (int i = 0; m_kind == Server && i < count(); ++i) {
            const auto name = itemText(i);
            const auto identity = tr("Posting profile: %1").arg(SettingsDialog::postingProfileForServer(itemData(i).toString()));
            setItemData(i, identity, Qt::AccessibleDescriptionRole);
            setItemData(i, name + '\n' + identity, Qt::ToolTipRole);
        }
        QComboBox::showPopup();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto colors = palette();
        const QColor ink = colors.color(QPalette::Text);
        const bool open = view()->isVisible();
        const bool focus = hasFocus() || open;
        const QRectF field = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
        p.setPen(QPen(colors.color(focus ? QPalette::Highlight : QPalette::Mid), focus ? 2 : 1));
        p.setBrush(colors.base());
        p.drawRoundedRect(field, 8, 8);
        const qreal cy = field.center().y();
        const QRectF tile(8, cy - 10, 22, 20);
        QColor accent = colors.color(QPalette::Highlight);
        accent.setAlpha(underMouse() || focus ? 66 : 38);
        p.setBrush(accent);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(tile, 4, 4);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 1.3));
        if (m_kind == Server) {
            for (int i = 0; i < 2; ++i) {
                const QRectF rack(12.5, cy - 5.5 + i * 6.5, 13, 4.5);
                p.drawRoundedRect(rack, 1.4, 1.4);
                p.drawPoint(QPointF(22.5, rack.center().y()));
            }
        } else {
            p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap));
            for (int i = 0; i < 3; ++i)
                p.drawLine(QPointF(13 + i * 2, cy - 4 + i * 4), QPointF(25 - i * 2, cy - 4 + i * 4));
        }
        auto labelFont = font();
        labelFont.setWeight(QFont::DemiBold);
        p.setFont(labelFont);
        const QRect label = rect().adjusted(37, 0, -27, 0);
        p.drawText(label, Qt::AlignLeft | Qt::AlignVCenter,
                   p.fontMetrics().elidedText(currentText(), Qt::ElideRight, label.width()));
        const qreal x = width() - 15;
        const qreal direction = open ? -1 : 1;
        p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPointF arrow[] = {{x - 3.5, cy - direction * 1.5}, {x, cy + direction * 2}, {x + 3.5, cy - direction * 1.5}};
        p.drawPolyline(arrow, 3);
    }
private:
    Kind m_kind;
};

class ToolbarSearch final : public QLineEdit {
public:
    explicit ToolbarSearch(QWidget *parent) : QLineEdit(parent) {
        setObjectName("articleSearch");
        setAccessibleName(tr("Filter subject or author"));
        setPlaceholderText(tr("Filter subject or author…"));
        setClearButtonEnabled(true);
        setTextMargins(23, 0, 2, 0);
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        QLineEdit::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(palette().color(hasFocus() ? QPalette::Highlight : QPalette::Text),
                            1.5, Qt::SolidLine, Qt::RoundCap));
        const qreal y = height() / 2.0 - 1;
        painter.drawEllipse(QPointF(14, y - 1), 4.5, 4.5);
        painter.drawLine(QPointF(17.5, y + 2.5), QPointF(21, y + 6));
    }
};
}

class GroupScopeComboBox : public QComboBox {
protected:
    void paintEvent(QPaintEvent *event) override {
        QComboBox::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(palette().color(QPalette::Text), 1.6));
        const qreal x = width() - 15;
        const qreal y = height() / 2.0;
        const QPointF points[] = {{x - 5, y - 2.5}, {x, y + 2.5}, {x + 5, y - 2.5}};
        painter.drawPolyline(points, 3);
    }
};

static void addPgpVerification(QTextBrowser *reader, QBoxLayout *layout)
{
    auto *button = new QToolButton;
    button->setText(QObject::tr("Verify OpenPGP signature…"));
    button->hide();
    layout->addWidget(button, 0, Qt::AlignLeft);
    reader->setProperty("pgpVerifyButton", QVariant::fromValue(button));
    QObject::connect(button, &QToolButton::clicked, reader, [reader] {
        QByteArray verified;
        const auto message = OpenPgp::verify(reader, reader->property("pgpSignedBody").toByteArray(), &verified);
        QMessageBox result(QMessageBox::Information, QObject::tr("OpenPGP signature"), message, QMessageBox::Ok, reader);
        result.setTextFormat(Qt::PlainText);
        if (!verified.isEmpty()) result.setDetailedText(QString::fromUtf8(verified));
        result.exec();
    });
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), m_database(new Database(this)), m_client(new NntpClient(this))
{
    setWindowTitle(tr("Scout Newsreader")); resize(1200, 760);
    QString error;
    const auto dataDir = ScoutTransfer::dataDirectory();
    QDir().mkpath(dataDir);
    if (!m_database->open(dataDir + "/scout.sqlite", &error)) QMessageBox::critical(this, tr("Database Error"), error);
    migrateDirectoryCaches();
    m_countPool.setMaxThreadCount(1);
    loadScoreRules();

    m_groups = new QTreeWidget; m_groups->setObjectName(QStringLiteral("groupsView")); m_groups->setColumnCount(3); m_groups->setHeaderLabels({tr("Newsgroups"), tr("Unread"),tr("Server")}); m_groups->header()->setSectionResizeMode(2,QHeaderView::ResizeToContents); m_groups->headerItem()->setToolTip(2,tr("Last GROUP count reported by the server. A ~ indicates an estimate from the directory article-number range, which can include gaps.")); m_groups->setMinimumWidth(250); m_groups->setUniformRowHeights(true); m_groups->header()->setObjectName(QStringLiteral("groupsHeader")); m_groups->header()->setStretchLastSection(false); m_groups->header()->setSectionResizeMode(0, QHeaderView::Stretch); m_groups->header()->setSectionResizeMode(1, QHeaderView::Fixed); m_groups->setColumnWidth(0, 205); m_groups->setColumnWidth(1, 65);
    m_groupSearch = new QLineEdit;
    m_groupSearch->setObjectName(QStringLiteral("groupSearch"));
    m_groupSearch->setPlaceholderText(tr("Search groups…"));
    m_groupSearch->setAccessibleName(tr("Search groups"));
    m_groupSearch->setClearButtonEnabled(true);
    m_groupSearch->setMinimumHeight(36);
    m_groupSearch->setTextMargins(6, 2, 6, 2);
    m_groupView = new GroupScopeComboBox;
    m_groupView->setObjectName(QStringLiteral("groupScope"));
    m_groupView->addItems({tr("All groups"), tr("Subscriptions only")});
    auto *serverColumn = new QAction(tr("Show Server Count"), m_groups->header());
    serverColumn->setObjectName("showServerCount");
    serverColumn->setCheckable(true);
    m_groups->header()->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_groups->header()->addAction(serverColumn);
    auto columnKey = [this] {
        return m_groupView->currentIndex() == 1 ? QStringLiteral("reading/serverCountSubscriptions")
                                                : QStringLiteral("reading/serverCountDirectory");
    };
    auto restoreColumn = [this,serverColumn,columnKey] {
        const QSignalBlocker block(serverColumn);
        const bool visible = m_settings.value(columnKey(),m_groupView->currentIndex()==0).toBool();
        serverColumn->setChecked(visible);
        m_groups->setColumnHidden(2,!visible);
    };
    connect(m_groupView,&QComboBox::currentIndexChanged,this,restoreColumn);
    connect(serverColumn,&QAction::toggled,this,[this,columnKey](bool visible) {
        m_settings.setValue(columnKey(),visible);
        m_groups->setColumnHidden(2,!visible);
    });
    m_groupView->setMinimumHeight(34);
    auto *scopeOptions = new QListView(m_groupView);
    scopeOptions->setSpacing(2);
    m_groupView->setView(scopeOptions);
    auto *groupPane = new QWidget;
    groupPane->setObjectName(QStringLiteral("groupPane"));
    groupPane->setAttribute(Qt::WA_StyledBackground, true);
    groupPane->setAutoFillBackground(true);
    auto *groupLayout = new QVBoxLayout(groupPane);
    groupLayout->setContentsMargins(0, 0, 0, 0);
    groupLayout->setSpacing(0);
    auto *groupControls = new QWidget(groupPane);
    groupControls->setObjectName(QStringLiteral("groupControls"));
    groupControls->setAttribute(Qt::WA_StyledBackground, true);
    groupControls->setAutoFillBackground(true);
    auto *controlsLayout = new QVBoxLayout(groupControls);
    controlsLayout->setContentsMargins(12, 12, 12, 12);
    controlsLayout->setSpacing(8);
    auto *searchLabel = new QLabel(tr("Search groups"), groupControls);
    auto searchFont = searchLabel->font(); searchFont.setBold(true); searchLabel->setFont(searchFont);
    searchLabel->setObjectName(QStringLiteral("groupSearchLabel"));
    searchLabel->setBuddy(m_groupSearch);
    controlsLayout->addWidget(searchLabel);
    controlsLayout->addWidget(m_groupSearch);
    controlsLayout->addSpacing(4);
    controlsLayout->addWidget(m_groupView);
    groupLayout->addWidget(groupControls);
    auto *groupHeaderDivider = new QFrame(groupPane);
    groupHeaderDivider->setObjectName(QStringLiteral("groupHeaderDivider"));
    groupHeaderDivider->setAttribute(Qt::WA_StyledBackground, true);
    groupHeaderDivider->setAutoFillBackground(true);
    groupHeaderDivider->setFixedHeight(2);
    groupLayout->addWidget(groupHeaderDivider);
    groupLayout->addWidget(m_groups, 1);
    auto *folderTree = new FolderTree;
    m_savedFolders = folderTree;
    folderTree->setDragDropMode(QAbstractItemView::InternalMove);
    folderTree->setDragDropOverwriteMode(true);
    folderTree->moveFolder = [this](const QString &path, const QString &parent) {
        for (const auto &folder : m_database->folderTree(serverScopeId())) {
            if (folder.path != path) continue;
            if (m_database->relocateFolder(serverScopeId(), path, parent, folder.name)) {
                closeFolderReader();
                refreshSavedFolders();
            } else setStatus(tr("Cannot move the folder to that location."));
            break;
        }
    };
    m_savedFolders->setObjectName(QStringLiteral("savedFolderList"));
    m_savedFolders->setHeaderLabels({tr("Saved Articles"),tr("Unread")});
    m_savedFolders->header()->setSectionResizeMode(0,QHeaderView::Stretch);
    m_savedFolders->header()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
    m_savedFolders->setRootIsDecorated(true);
    m_savedFolders->setMinimumHeight(88);
    m_savedFolders->setAccessibleName(tr("Saved Articles"));
    m_savedFolders->setToolTip(tr("Open a local folder of saved articles"));
    groupLayout->addWidget(m_savedFolders, 1);
    m_savedFolders->hide();
    auto *listMenu = new QMenu(groupPane);
    auto switchList = [this, searchLabel](bool folders) {
        if (folders == !m_savedFolders->isHidden()) return;
        auto *previous = folders ? m_groups : m_savedFolders;
        auto *next = folders ? m_savedFolders : m_groups;
        previous->setProperty("listSearchText", m_groupSearch->text());
        if (!folders) closeFolderReader();
        m_groups->setVisible(!folders);
        m_savedFolders->setVisible(folders);
        m_groupView->setEnabled(!folders);
        searchLabel->setText(folders ? tr("Search folders") : tr("Search groups"));
        m_groupSearch->setAccessibleName(searchLabel->text());
        m_groupSearch->setPlaceholderText(folders ? tr("Search folders…") : tr("Search groups…"));
        m_groupSearch->setText(next->property("listSearchText").toString());
        if (folders) refreshSavedFolders();
        (folders ? m_savedFolders : m_groups)->setFocus();
    };
    for (auto *tree : {m_groups, m_savedFolders}) {
        const bool folders = tree == m_savedFolders;
        const QString name = folders ? tr("Saved Articles") : tr("Newsgroups");
        listMenu->addAction(name, this, [switchList, folders] { switchList(folders); });
        tree->headerItem()->setText(0, name + QStringLiteral(" ▾"));
        tree->headerItem()->setToolTip(0, tr("Choose which list to show"));
        tree->header()->setSectionsClickable(true);
        connect(tree->header(), &QHeaderView::sectionClicked, this, [tree, listMenu](int section) {
            if (section == 0) listMenu->popup(tree->header()->mapToGlobal(QPoint(0, tree->header()->height())));
        });
    }
    listMenu->addAction(tr("Watched Threads…"), this, &MainWindow::showWatchedThreads);
    auto createFolder = [this, switchList](const QString &parent) {
        bool ok = false;
        const auto label = parent.isEmpty() ? tr("Folder name:") : tr("Subfolder name in %1:").arg(parent);
        const QString name = QInputDialog::getText(this, tr("Create Folder"), label, QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        if (!m_database->createFolder(serverScopeId(), parent, name)) {
            QMessageBox::warning(this, tr("Create Folder"), tr("Could not create this folder. Check whether its name is already in use."));
            return;
        }
        switchList(true);
        m_groupSearch->clear();
        refreshSavedFolders();
        const auto path = parent.isEmpty() ? name : parent + QStringLiteral(" / ") + name;
        auto matches = m_savedFolders->findItems(name, Qt::MatchExactly | Qt::MatchRecursive);
        for (auto *row : matches) {
            if (row->data(0, Qt::UserRole).toString() != path) continue;
            for (auto *p = row->parent(); p; p = p->parent()) p->setExpanded(true);
            m_savedFolders->setCurrentItem(row);
            m_savedFolders->scrollToItem(row);
            break;
        }
    };
    listMenu->addSeparator();
    listMenu->addAction(tr("New Folder…"), this, [createFolder] { createFolder({}); });
    m_savedFolders->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_savedFolders, &QTreeWidget::customContextMenuRequested, this, [this, createFolder](QPoint pos) {
        QMenu menu(this);
        menu.addAction(tr("New Folder…"), this, [createFolder] { createFolder({}); });
        auto *row = m_savedFolders->itemAt(pos);
        if (row && row->data(0, Qt::UserRole).isValid()) {
            const QString path = row->data(0, Qt::UserRole).toString();
            menu.addAction(tr("Import Articles…"), this, [this,path] { importArchive(path); });
            menu.addAction(tr("Rename Folder…"), this, [this,path,row] {
                bool ok = false;
                const auto name = QInputDialog::getText(this,tr("Rename Folder"),tr("Name"),QLineEdit::Normal,row->text(0),&ok);
                if (!ok) return;
                const auto parent = row->parent() ? row->parent()->data(0,Qt::UserRole).toString() : QString();
                if (m_database->relocateFolder(serverScopeId(),path,parent,name)) {
                    closeFolderReader();
                    refreshSavedFolders();
                } else setStatus(tr("Could not rename the folder. Check the name and destination."));
            });
            menu.addAction(tr("Routing Rules…"), this, [this, path] { editFolderRouting(path); });
            menu.addAction(tr("New Subfolder…"), this, [createFolder, path] { createFolder(path); });
        }
        menu.exec(m_savedFolders->viewport()->mapToGlobal(pos));
    });
    for (bool expanded : {false,true}) {
        connect(m_savedFolders, expanded ? &QTreeWidget::itemExpanded : &QTreeWidget::itemCollapsed,
                this,[expanded](QTreeWidgetItem *item) {
            item->setText(1,item->data(1, expanded ? Qt::UserRole : Qt::UserRole+1).toString());
        });
    }
    refreshSavedFolders();
    auto openFolder = [this](QTreeWidgetItem *row) {
        if (row && row->data(0, Qt::UserRole).isValid()) openSavedFolder(row->data(0, Qt::UserRole).toString());
    };
    connect(m_savedFolders, &QTreeWidget::itemClicked, this, openFolder);
    QWidget::setTabOrder(m_groupSearch, m_groupView);
    QWidget::setTabOrder(m_groupView, m_groups);
    m_articles = new ArticleTreeWidget; m_articles->setObjectName(QStringLiteral("articlesView")); m_articles->setColumnCount(6); m_articles->setHeaderLabels({tr("Subject"), tr("Thread"), tr("Score"), tr("Author"), tr("Lines"), tr("Date")}); m_articles->setUniformRowHeights(true); m_articles->setIndentation(18); m_articles->setRootIsDecorated(true); m_articles->setItemsExpandable(true); m_articles->setExpandsOnDoubleClick(false); m_articles->setAlternatingRowColors(true); m_articles->setMinimumHeight(260);
    m_articles->setSelectionBehavior(QAbstractItemView::SelectRows); m_articles->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_articles->header()->setObjectName(QStringLiteral("articlesHeader")); m_articles->header()->setStretchLastSection(true); m_articles->header()->setSectionsMovable(true); m_articles->header()->setCascadingSectionResizes(false);
    for (int column = 0; column < m_articles->columnCount(); ++column) m_articles->header()->setSectionResizeMode(column, QHeaderView::Interactive);
    m_articles->setColumnWidth(0, 430); m_articles->setColumnWidth(1, 68); m_articles->setColumnWidth(2, 48); m_articles->setColumnWidth(3, 150); m_articles->setColumnWidth(4, 52); m_articles->setColumnWidth(5, 128);
    m_threadArticles = m_settings.value("reading/threadArticles", true).toBool();
    m_articles->setRootIsDecorated(m_threadArticles);
    loadArticleSort();
    m_articles->setItemDelegate(new ThreadTreeDelegate(m_articles));
    m_reader = new LinkPreviewBrowser(statusBar()); m_reader->setOpenExternalLinks(false); m_reader->setOpenLinks(false); m_reader->setLineWrapMode(QTextEdit::WidgetWidth); m_reader->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); m_reader->setFontFamily(QStringLiteral("Menlo")); m_reader->setFrameShape(QFrame::NoFrame);
    m_reader->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_reader, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        if (url.scheme() == QStringLiteral("scout-messageid")) {
            const auto encoded = url.toString(QUrl::FullyEncoded).mid(QStringLiteral("scout-messageid:").size());
            openMessageId(QUrl::fromPercentEncoding(encoded.toUtf8()));
            return;
        }
        qCInfo(scoutUiLog) << "Opening article link" << url;
        QDesktopServices::openUrl(url);
    });
    connect(m_reader, &QTextBrowser::customContextMenuRequested, this, [this](const QPoint &position) {
        const auto anchor = m_reader->anchorAt(position);
        QMenu menu(this);
        menu.addAction(m_saveOpenedAction);
        if (!anchor.startsWith(QStringLiteral("scout-messageid:"))) {
            menu.exec(m_reader->viewport()->mapToGlobal(position));
            return;
        }
        const auto encoded = anchor.mid(QStringLiteral("scout-messageid:").size());
        const auto messageId = QUrl::fromPercentEncoding(encoded.toUtf8());
        menu.addSeparator();
        menu.addAction(tr("Open Article"), this, [this, messageId] { openMessageId(messageId); });
        menu.addAction(tr("Retrieve Article Again"), this, [this, messageId] { openMessageId(messageId, true); });
        menu.addSeparator();
        menu.addAction(tr("Copy Message-ID"), this, [messageId] { QApplication::clipboard()->setText(messageId); });
        menu.exec(m_reader->viewport()->mapToGlobal(position));
    });
    auto *articleHeader = new QWidget; articleHeader->setObjectName(QStringLiteral("articleHeader")); articleHeader->setAttribute(Qt::WA_StyledBackground, true); articleHeader->setAutoFillBackground(true); articleHeader->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred); auto *articleHeaderLayout = new QHBoxLayout(articleHeader); articleHeaderLayout->setContentsMargins(0, 0, 0, 0); articleHeaderLayout->setSpacing(0);
    m_articleMeta = new QLabel(tr("Select an article to read")); m_articleMeta->setObjectName(QStringLiteral("articleMeta")); m_articleMeta->setMinimumWidth(0); m_articleMeta->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_headerToggle = new QToolButton; m_headerToggle->setObjectName(QStringLiteral("headerToggle")); m_headerToggle->setText(tr("Headers")); m_headerToggle->setToolTip(tr("Show basic or all article headers")); m_headerToggle->setCheckable(true); m_headerToggle->setAutoRaise(true);
    m_headerToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_headerToggle->setIconSize(QSize(12, 12));
    m_headerToggle->setArrowType(Qt::DownArrow);
    m_headerToggle->setFocusPolicy(Qt::StrongFocus);
    m_headerToggle->setCursor(Qt::PointingHandCursor);
    connect(m_headerToggle, &QToolButton::toggled, this, [this](bool expanded) {
        m_headerToggle->setArrowType(expanded ? Qt::UpArrow : Qt::DownArrow);
    });
    articleHeaderLayout->addWidget(m_articleMeta, 1);
    m_articleFace = articleFaceLabel(articleHeaderLayout);
    m_articleFace->setContentsMargins(0,0,12,0);
    auto *buttonArea = new QFrame(articleHeader);
    buttonArea->setObjectName(QStringLiteral("headerButtonArea"));
    auto *buttonLayout = new QHBoxLayout(buttonArea);
    buttonLayout->setContentsMargins(4, 3, 8, 3);
    buttonLayout->addWidget(m_headerToggle, 0, Qt::AlignVCenter);
    articleHeaderLayout->addWidget(buttonArea);
    auto *articlePane = new QWidget; articlePane->setObjectName(QStringLiteral("articlePane")); articlePane->setAttribute(Qt::WA_StyledBackground, true); articlePane->setAutoFillBackground(true); auto *articleLayout = new QVBoxLayout(articlePane); articleLayout->setContentsMargins(0, 0, 0, 0); articleLayout->setSpacing(0); articleLayout->addWidget(articleHeader);
    auto *articleHeaderRule = new QFrame(articlePane);
    articleHeaderRule->setObjectName(QStringLiteral("articleHeaderRule"));
    articleHeaderRule->setFixedHeight(2);
    articleLayout->addWidget(articleHeaderRule);
    addPgpVerification(m_reader, articleLayout);
    articleLayout->addWidget(m_reader);
    auto *articleListPane = new QWidget;
    auto *listLayout = new QVBoxLayout(articleListPane);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->setSpacing(0);
    m_readerTabs = new QTabBar(articleListPane);
    m_readerTabs->setAccessibleName(tr("Reader tabs"));
    m_readerTabs->setDocumentMode(true);
    m_readerTabs->setExpanding(false);
    m_readerTabs->setTabsClosable(true);
    m_readerTabs->setAutoHide(true);
    listLayout->addWidget(m_readerTabs);
    auto *headerLine = new ColumnHeaderRule(articleListPane);
    headerLine->setObjectName(QStringLiteral("articleColumnTopLine"));
    headerLine->setFixedHeight(2);
    listLayout->addWidget(headerLine);
    listLayout->addWidget(m_articles);
    m_articleSplitter = new QSplitter(Qt::Vertical); m_articleSplitter->addWidget(articleListPane); m_articleSplitter->addWidget(articlePane); m_articleSplitter->setStretchFactor(1, 2);
    auto *groupSidebar = new QWidget;
    auto *sidebarLayout = new QHBoxLayout(groupSidebar);
    sidebarLayout->setContentsMargins(0, 0, 0, 0);
    sidebarLayout->setSpacing(0);
    sidebarLayout->addWidget(groupPane, 1);
    auto *sidebarDivider = new QFrame(groupSidebar);
    sidebarDivider->setObjectName(QStringLiteral("groupSidebarDivider"));
    sidebarDivider->setAttribute(Qt::WA_StyledBackground, true);
    sidebarDivider->setAutoFillBackground(true);
    sidebarDivider->setFixedWidth(2);
    sidebarLayout->addWidget(sidebarDivider);
    m_mainSplitter = new QSplitter; m_mainSplitter->addWidget(groupSidebar); m_readingArea = new QStackedWidget; m_readingArea->addWidget(m_articleSplitter); m_mainSplitter->addWidget(m_readingArea); m_mainSplitter->setStretchFactor(1, 1);
    setCentralWidget(m_mainSplitter);
    // Keep keyboard navigation predictable across platforms: Tab moves from
    // the group list to the article list, then the reader, then back to the
    // group search field instead of wandering through splitter internals.
    QWidget::setTabOrder(m_groups, m_articles);
    QWidget::setTabOrder(m_articles, m_reader);
    QWidget::setTabOrder(m_reader, m_groupSearch);
    statusBar()->setObjectName(QStringLiteral("scoutStatusBar")); m_status = new QLabel(tr("Configure a server to begin.")); statusBar()->addWidget(m_status, 1);
    m_articleCounts = new QLabel;
    statusBar()->addPermanentWidget(m_articleCounts);
    m_articleCounts->hide();
    m_activity = new QProgressBar; m_activity->setRange(0, 1); m_activity->setValue(0); m_activity->setTextVisible(false); m_activity->setFixedWidth(130); statusBar()->addPermanentWidget(m_activity);
    [[maybe_unused]] auto *articleMenu = createMenus();
    auto *toolbar = addToolBar(tr("Reading")); toolbar->setMovable(false); toolbar->setFloatable(false); toolbar->setIconSize(QSize(18, 18)); toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly); toolbar->setContentsMargins(2, 1, 2, 1); toolbar->setMinimumHeight(32);
    toolbar->setObjectName(QStringLiteral("ReadingToolbar"));
    m_profileSwitcher = new ToolbarSwitcher(ToolbarSwitcher::Server, toolbar);
    refreshServerSwitcher();
    toolbar->addWidget(m_profileSwitcher);
    connect(m_profileSwitcher, &QComboBox::currentIndexChanged, this, [this](int index) {
        switchProfile(m_profileSwitcher->itemData(index).toString());
    });
    auto addTool = [toolbar, this](QStyle::StandardPixmap icon, const QString &text, auto slot) {
        auto *action = toolbar->addAction(style()->standardIcon(icon), text, this, slot); action->setToolTip(text); return action;
    };
    auto addAssetTool = [toolbar, this](const QString &asset, const QString &text, auto slot) { auto *action = toolbar->addAction(QIcon(QStringLiteral(":/icons/assets/icons/%1.png").arg(asset)), text, this, slot); action->setToolTip(text); m_themeIconActions.insert(asset, action); return action; };
    addAssetTool(QStringLiteral("connect"), tr("Connect"), &MainWindow::connectServer);
    addAssetTool(QStringLiteral("settings"), tr("Configure"), &MainWindow::configureServer);
    addAssetTool(QStringLiteral("download"), tr("Refresh Subscribed Headers"), &MainWindow::refreshSubscribedHeaders);
    addAssetTool(QStringLiteral("refetch"), tr("Fetch/Refresh Selected Body"), &MainWindow::fetchSelectedArticle);
    addAssetTool(QStringLiteral("compose"), tr("New Post"), &MainWindow::newPost);
    addAssetTool(QStringLiteral("reply"), tr("Follow Up to Newsgroup"), &MainWindow::followUpToGroup);
    addAssetTool(QStringLiteral("post"), tr("Reply by Email"), &MainWindow::replyByEmail);
    addAssetTool(QStringLiteral("tasks"), tr("Tasks"), &MainWindow::showTasks);
    auto *filterToolbar = addToolBar(tr("Article Filters")); filterToolbar->setMovable(true); filterToolbar->setFloatable(false); filterToolbar->setContentsMargins(2, 1, 2, 1); filterToolbar->setMinimumHeight(30);
    filterToolbar->setObjectName("ArticleFilterToolbar");
    m_viewFilter = new ToolbarSwitcher(ToolbarSwitcher::ArticleView, filterToolbar);
    m_viewFilter->addItems({tr("All articles"), tr("Unread"), tr("Cached"), tr("Attachments")});
    filterToolbar->addWidget(m_viewFilter);
    m_filter = new ToolbarSearch(filterToolbar);
    m_filter->setFixedHeight(m_viewFilter->sizeHint().height());
    m_filter->setMinimumWidth(220);
    m_filter->setMaximumWidth(360);
    filterToolbar->addWidget(m_filter);
    connect(m_filter, &QLineEdit::textChanged, this, &MainWindow::applyFilter); connect(m_viewFilter, &QComboBox::currentIndexChanged, this, [this](int index) {
        // Unread-only renders may omit read rows entirely. A visibility toggle
        // cannot recover them: rebuild All/Cached from the local cache.
        if (index != 1 && m_userSelectedGroup && !m_currentGroup.isEmpty()) {
            m_recentSampleOnly = false;
            applyHeaders(m_currentGroup, {}, true);
        } else applyFilter();
    });
    connect(m_headerToggle, &QToolButton::clicked, this, &MainWindow::toggleAllHeaders);
    connect(m_groups, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int column) {
        // Checking a group subscribes it; it must not also open the group or
        // trigger the initial header-count prompt.
        if (m_subscriptionClickInProgress) {
            m_subscriptionClickInProgress = false;
            return;
        }
        selectGroup(item, column);
    });
    connect(m_groups, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int column) {
        if (!item || column != 0 || !(item->flags() & Qt::ItemIsUserCheckable)) return;
        const auto group = item->data(0, Qt::UserRole).toString();
        const bool subscribed = isSubscribed(group);
        const bool checked = item->checkState(0) == Qt::Checked;
        if ((checked && subscribed) || (!checked && !subscribed)) return;
        m_subscriptionClickInProgress = true;
        // Qt can deliver itemChanged before itemClicked. Keep the guard long
        // enough for that second signal to arrive; otherwise checking a box
        // falls through to selectGroup(), which starts GROUP/XOVER and the
        // initial header prompt. A normal later row click clears the guard in
        // the itemClicked handler.
        QTimer::singleShot(350, this, [this] { m_subscriptionClickInProgress = false; });
        setGroupSubscribed(item, checked);
    });
    // Scope single-key theme selection to browsing widgets. A window-wide
    // shortcut would consume T before an editor can insert the character.
    for (QWidget *view : {static_cast<QWidget *>(m_groups), static_cast<QWidget *>(m_articles), static_cast<QWidget *>(m_reader)}) {
        auto *themeShortcut = new QShortcut(QKeySequence(Qt::Key_T), view);
        themeShortcut->setWhatsThis(tr("Switch theme from the group list, article list or reading pane."));
        themeShortcut->setContext(Qt::WidgetShortcut);
        themeShortcut->setAutoRepeat(false);
        connect(themeShortcut, &QShortcut::activated, this, &MainWindow::chooseTheme);
    }
    for (QWidget *pane : QList<QWidget *>{m_articles, m_reader}) {
        auto *watch = new QShortcut(QKeySequence(Qt::Key_W), pane);
        watch->setContext(Qt::WidgetWithChildrenShortcut);
        watch->setAutoRepeat(false);
        watch->setWhatsThis(tr("Watch or stop watching the selected thread."));
        connect(watch, &QShortcut::activated, this, [this] { toggleWatch(watchSelection(), false); });
    }
    for (QWidget *view : QList<QWidget *>{m_articles,m_reader}) {
        auto *shortcut = new QShortcut(QKeySequence(Qt::Key_J),view);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        shortcut->setWhatsThis(tr("Open the next unread thread."));
        connect(shortcut,&QShortcut::activated,this,[this] {
            auto *current = m_articles->currentItem();
            while (current && current->parent()) current = current->parent();
            const int start = m_articles->indexOfTopLevelItem(current);
            const int count = m_articles->topLevelItemCount();
            for (int offset=1; offset<=count; ++offset) {
                auto *root = m_articles->topLevelItem((start+offset)%count);
                if (root == current || root->isHidden()) continue;
                for (QTreeWidgetItemIterator it(root); *it; ++it) {
                    auto *item = *it;
                    if (item != root && !item->parent()) break;
                    const int index = item->data(0,Qt::UserRole).toInt();
                    if (!item->isHidden() && index>=0 && index<m_currentHeaders.size() && !m_currentHeaders[index].read) {
                        m_articles->setCurrentItem(item);
                        m_articles->scrollToItem(item);
                        selectArticle(item,0);
                        return;
                    }
                }
            }
            setStatus(tr("No other unread threads."));
        });
    }
    auto *getShortcut = new QShortcut(QKeySequence(QStringLiteral("g")), this);
    getShortcut->setWhatsThis(tr("Get new headers for the selected group.")); getShortcut->setContext(Qt::WidgetWithChildrenShortcut); connect(getShortcut, &QShortcut::activated, this, [this] { if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return; getNewSelectedGroupHeaders(); });
    auto *catchUpShortcut = new QShortcut(QKeySequence(QStringLiteral("c")), this);
    catchUpShortcut->setWhatsThis(tr("Mark the selected group read (catch up).")); catchUpShortcut->setContext(Qt::WidgetWithChildrenShortcut); connect(catchUpShortcut, &QShortcut::activated, this, [this] { if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return; markGroupRead(); });
    auto *killfileShortcut = new QShortcut(QKeySequence(QStringLiteral("k")), this);
    killfileShortcut->setWhatsThis(tr("Open scoring and killfile rules.")); killfileShortcut->setContext(Qt::WidgetWithChildrenShortcut); connect(killfileShortcut, &QShortcut::activated, this, [this] { if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return; configureScoring(); });
    auto *replyShortcut = new QShortcut(QKeySequence(QStringLiteral("r")), this);
    replyShortcut->setWhatsThis(tr("Follow up to the group with a public reply.")); replyShortcut->setContext(Qt::WidgetWithChildrenShortcut); connect(replyShortcut, &QShortcut::activated, this, [this] { if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return; followUpToGroup(); });
    auto *nextUnreadShortcut = new QShortcut(QKeySequence(QStringLiteral("n")), this);
    nextUnreadShortcut->setWhatsThis(tr("Open the next visible unread article, wrapping to the first unread article at the end.")); nextUnreadShortcut->setContext(Qt::WidgetWithChildrenShortcut); nextUnreadShortcut->setAutoRepeat(false); connect(nextUnreadShortcut, &QShortcut::activated, this, [this] { if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return; nextUnreadArticle(); });
    auto *ignoreSubthreadShortcut = new QShortcut(QKeySequence(QStringLiteral("i")), this);
    ignoreSubthreadShortcut->setWhatsThis(tr("Ignore the selected subthread on the next refresh. Edit the rule in Scoring Rules.")); ignoreSubthreadShortcut->setContext(Qt::WidgetWithChildrenShortcut); ignoreSubthreadShortcut->setAutoRepeat(false); connect(ignoreSubthreadShortcut, &QShortcut::activated, this, [this] { if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return; ignoreSelectedSubthread(); });
    auto *pageDownShortcut = new QShortcut(QKeySequence(Qt::Key_Space), this);
    pageDownShortcut->setWhatsThis(tr("Page down in the article. At the bottom, open the next unread article.")); pageDownShortcut->setContext(Qt::WidgetWithChildrenShortcut); pageDownShortcut->setAutoRepeat(false); connect(pageDownShortcut, &QShortcut::activated, this, [this] { if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return; pageArticleDown(); });
    connect(qApp, &QApplication::focusChanged, pageDownShortcut, [pageDownShortcut](QWidget *, QWidget *focus) {
        // Let focused buttons and text editors receive their normal Space key.
        pageDownShortcut->setEnabled(!qobject_cast<QAbstractButton *>(focus)
                                     && !qobject_cast<QLineEdit *>(focus)
                                     && !qobject_cast<QTextEdit *>(focus)
                                     && !qobject_cast<QPlainTextEdit *>(focus));
    });
    auto *pageUpShortcut = new QShortcut(QKeySequence(QStringLiteral("b")), this);
    pageUpShortcut->setWhatsThis(tr("Page up in the article.")); pageUpShortcut->setContext(Qt::WidgetWithChildrenShortcut); pageUpShortcut->setAutoRepeat(false); connect(pageUpShortcut, &QShortcut::activated, this, [this] { if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return; pageArticleUp(); });
    updateReaderShortcuts();
    const auto openCurrentArticle = [this, openFolder] {
        if (m_savedFolders->hasFocus()) { openFolder(m_savedFolders->currentItem()); return; }
        if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return;
        if (m_articles && m_articles->hasFocus() && m_articles->currentItem()) selectArticle(m_articles->currentItem(), 2);
    };
    auto *returnShortcut = new QShortcut(QKeySequence(Qt::Key_Return), this);
    returnShortcut->setWhatsThis(tr("Open the selected article or saved folder.")); returnShortcut->setContext(Qt::WidgetWithChildrenShortcut); connect(returnShortcut, &QShortcut::activated, this, openCurrentArticle);
    auto *enterShortcut = new QShortcut(QKeySequence(Qt::Key_Enter), this);
    enterShortcut->setWhatsThis(tr("Open the selected article or saved folder.")); enterShortcut->setContext(Qt::WidgetWithChildrenShortcut); connect(enterShortcut, &QShortcut::activated, this, openCurrentArticle);
    m_groupSearchTimer = new QTimer(this);
    m_groupSearchTimer->setSingleShot(true);
    m_groupSearchTimer->setInterval(300);
    connect(m_groupSearchTimer, &QTimer::timeout, this, [this] { filterGroups(m_groupSearch->text()); });
    connect(m_groupSearch, &QLineEdit::textChanged, this, [this] {
        if (!m_savedFolders->isHidden()) refreshSavedFolders();
        else m_groupSearchTimer->start();
    });
    connect(m_groupView, &QComboBox::currentTextChanged, this, [this] { filterGroups(m_groupSearch->text()); });
    connect(m_articles, &QTreeWidget::itemClicked, this, &MainWindow::selectArticle);
    connect(m_articles, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item, int) {
        // Enter/Return opens the selected article; arrow keys continue to
        // move selection without fetching anything.
        selectArticle(item, 2);
    });
    connect(m_articles, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem *item) {
        changeBranch(item, true);
    });
    connect(m_articles, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem *item) {
        changeBranch(item, false);
    });
    connect(m_client,&NntpClient::directoryCounts,this,[this](const QHash<QString,qint64> &counts) {
        m_directoryCounts = counts;
        QStringList cache;
        cache.reserve(counts.size());
        for (auto it=counts.cbegin(); it!=counts.cend(); ++it)
            cache << it.key() + QLatin1Char(' ') + QString::number(it.value());
        m_database->saveDirectoryCache(serverSettingKey("directoryCounts"),cache);
        QSignalBlocker block(m_groups);
        for (auto it=m_groupRows.cbegin(); it!=m_groupRows.cend(); ++it)
            paintServerCount(it.value(),it.key());
    });
    connect(m_client,&NntpClient::groupCount,this,&MainWindow::updateServerCount);
    connect(m_client, &NntpClient::groupsReceived, this, &MainWindow::handleGroups);
    connect(m_client, &NntpClient::dateSampleReceived, this, [this](const QString &group, const QVector<ArticleHeader> &rows) { receiveHeaders(group, rows, true); });
    connect(m_client, &NntpClient::headersReceived, this, &MainWindow::handleHeaders);
    connect(m_client, &NntpClient::articleReceived, this, &MainWindow::handleArticle);
    connect(m_client, &NntpClient::groupRange, this, [this](const QString &group, qint64 low, qint64 high) {
        if (group == m_currentGroup) { m_lastServerLow = low; m_lastServerHigh = high; }

    });
    connect(m_client, &NntpClient::statusMessage, this, &MainWindow::setStatus);
    connect(m_client, &NntpClient::postFailed, this, [this](const QString &reason,bool uncertain) {
        const bool recorded = !m_postHistoryId || m_database->updatePost(m_postHistoryId,uncertain ? "unknown" : "failed",reason);
        m_postHistoryId = 0;
        emit postingHistoryChanged();
        if (!m_pendingDraftPrefix.isEmpty()) {
            m_settings.setValue(m_pendingDraftPrefix+"checkDelivery",uncertain);
            m_settings.sync();
        }
        m_uploadFile.close();
        m_pendingDraftPrefix.clear();
        setStatus((uncertain ? tr("Delivery unknown. Check Outbox and Sent before retrying. ") : tr("Post failed. Draft kept. "))
                  + reason + (recorded ? QString() : tr(" Could not update the posting history.")));
        m_activity->setRange(0, 1); m_activity->setValue(0);
    });
    connect(m_client, &NntpClient::postSucceeded, this, [this](const QString &serverId) {
        const bool recorded = !m_postHistoryId || m_database->updatePost(m_postHistoryId,"accepted",{},serverId);
        m_postHistoryId = 0;
        emit postingHistoryChanged();
        if (m_uploadFile.isOpen()) {
            m_settings.remove(m_pendingDraftPrefix + "checkDelivery");
            m_settings.setValue(m_pendingDraftPrefix + "confirmedParts", m_uploadPart);
            m_settings.sync();
            if (m_uploadPart < m_uploadTotal) {
                ++m_uploadPart;
                postNextFilePart();
                return;
            }
            m_uploadFile.close();
        }
        if (!m_pendingDraftPrefix.isEmpty()) {
            QSettings settings;
            settings.remove(m_pendingDraftPrefix);
            settings.sync();
            m_pendingDraftPrefix.clear();
        }
        setStatus(recorded ? tr("Sent — accepted by the server. See Outbox and Sent.") : tr("Accepted by the server. Could not update the posting history.")); m_activity->setRange(0, 1); m_activity->setValue(1);
    });
    connect(m_client, &NntpClient::connected, this, &MainWindow::handleConnected);
    connect(m_client, &NntpClient::errorOccurred, this, &MainWindow::showError);
    m_tasks = new QTableWidget; m_tasks->setColumnCount(3); m_tasks->setHorizontalHeaderLabels({tr("Task"), tr("State"), tr("Details")}); m_tasks->horizontalHeader()->setStretchLastSection(true); m_tasks->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto *dock = new QDockWidget(tr("Task Manager"), this); dock->setObjectName(QStringLiteral("TaskManagerDock")); dock->setWidget(m_tasks); addDockWidget(Qt::BottomDockWidgetArea, dock); dock->hide();
    m_plugins = new PluginHost(this, articleMenu);
    m_groups->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_groups->addAction(tr("Subscribe to Selected Group"), this, &MainWindow::subscribeSelectedGroup);
    m_groups->addAction(tr("Unsubscribe from Selected Group"), this, &MainWindow::unsubscribeSelectedGroup);
    auto *groupSeparator = m_groups->addAction(QString()); groupSeparator->setSeparator(true);
    m_groups->addAction(tr("Make Unread Articles Available Offline"), this, [this] {
        if (auto *item = m_groups->currentItem()) prepareOffline(item->data(0, Qt::UserRole).toString());
    });
    m_groups->addAction(tr("Mark Group Read"), this, &MainWindow::markGroupRead);
    m_groups->addAction(tr("Sample Recent Headers…"), this, &MainWindow::sampleRecentHeaders);
    m_groups->addAction(tr("Open Group in New Tab"), this, [this] {
        auto *item = m_groups->currentItem();
        if (!item) return;
        const QString group = item->data(0, Qt::UserRole).toString();
        addReaderTab();
        for (int i = 0; i < m_groups->topLevelItemCount(); ++i) {
            auto *row = m_groups->topLevelItem(i);
            if (row->data(0, Qt::UserRole).toString() == group) {
                m_groups->setCurrentItem(row);
                selectGroup(row, 0);
                break;
            }
        }
    });
    m_groups->addAction(tr("Get All Headers…"), this, &MainWindow::retrieveAllGroupHeaders);
    m_articles->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_articles, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        auto *item = m_articles->itemAt(position);
        if (!item) return;
        m_articles->setCurrentItem(item);
        const int row = item->data(0, Qt::UserRole).toInt();
        if (row < 0 || row >= m_currentHeaders.size()) return;
        const auto header = m_currentHeaders.at(row);
        QMenu menu(this);
        m_plugins->addCommands(&menu);
        if (m_rememberBranches) {
            const QPersistentModelIndex index = m_articles->indexFromItem(item);
            menu.addAction(tr("Expand Whole Thread"), this, [this, index] {
                if (index.isValid()) changeBranch(m_articles->itemFromIndex(index), true, true);
            });
        }
        const QString sourceGroup = m_displayedGroup;
        if (header.number > 0) menu.addAction(tr("Make Thread Available Offline"), this,
            [this, sourceGroup, header] { prepareOffline(sourceGroup, header.number); });
        const QString scope = serverScopeId();
        const auto watches = m_settings.value("reading/watchedThreads").toMap();
        const auto refs = extractMessageIds(header.references);
        const auto root = refs.value(0, header.messageId);
        if (isValidMessageId(header.messageId)) {
            menu.addAction(watches.contains(root) ? tr("Stop Watching Thread") : tr("Watch Thread"),
                           this, [this, header] { toggleWatch(header, false); });
            if (root != header.messageId)
                menu.addAction(watches.contains(header.messageId) ? tr("Stop Watching Branch") : tr("Watch This Branch"),
                               this, [this, header] { toggleWatch(header, true); });
        }
        menu.addAction(tr("Open Article in New Tab"), this, [this, header, sourceGroup] {
            int index = m_readerTabs->addTab(sourceGroup);
            m_readerTabs->setTabData(index, QVariantMap{{"group", sourceGroup}, {"source", sourceGroup},
                                                       {"article", header.messageId}, {"selected", header.messageId}});
            m_readerTabs->setCurrentIndex(index);
            if (m_currentArticle.body.isEmpty()) openMessageId(header.messageId, true);
        });
        menu.addAction(tr("Save to Folder…"), this, [this, header, sourceGroup, scope] {
            const QString folder = chooseSaveFolder(scope);
            if (folder.isEmpty()) return;
            if (!m_database->fileCachedArticle(scope, folder, sourceGroup, header)) {
                QMessageBox::information(this, tr("Article could not be saved"),
                                         tr("Open the article to download its body, then choose Save to Folder again."));
                return;
            }
            refreshSavedFolders();
            setStatus(tr("Saved to %1.").arg(folder));
        });
        menu.addAction(tr("Fetch/Refresh Body"), this, &MainWindow::fetchSelectedArticle);
        menu.addAction(tr("Mark Read"), this, [this, row] { markArticleRead(row); });
        menu.addAction(tr("Reply by Email"), this, &MainWindow::replyByEmail);
        menu.addSeparator();
        auto addQuickKill = [this, header, &menu](ScoreRule::Field field, const QString &pattern, const QString &label, const QString &scope) {
            auto *action = new QAction(label, this);
            connect(action, &QAction::triggered, this, [this, header, field, pattern, scope] {
                if (pattern.trimmed().isEmpty()) return;
                ScoreRule rule; rule.field = field; rule.pattern = pattern; rule.matchMode = ScoreRule::Contains; rule.action = ScoreRule::Kill; rule.groupScope = scope;
                m_scoreRules.append(rule); persistScoreRules(); m_applyRulesToCurrentView = true; refreshArticleScores(); applyFilter();
                setStatus(tr("Killfile rule saved and applied to the current view for %1.").arg(field == ScoreRule::Author ? tr("this author") : tr("this subject")));
            });
            menu.addAction(action);
        };
        QString authorPattern = header.author;
        const int authorLeft = authorPattern.indexOf(QLatin1Char('<'));
        const int authorRight = authorPattern.indexOf(QLatin1Char('>'), authorLeft + 1);
        if (authorLeft >= 0 && authorRight > authorLeft) authorPattern = authorPattern.mid(authorLeft + 1, authorRight - authorLeft - 1).trimmed();
        addQuickKill(ScoreRule::Author, authorPattern, tr("Killfile this author globally"), {});
        addQuickKill(ScoreRule::Author, authorPattern, tr("Killfile this author in %1").arg(m_currentGroup), m_currentGroup);
        addQuickKill(ScoreRule::Subject, header.subject, tr("Killfile this subject globally"), {});
        addQuickKill(ScoreRule::Subject, header.subject, tr("Killfile this subject in %1").arg(m_currentGroup), m_currentGroup);
        auto *kill = menu.addAction(tr("Create Killfile Rule…"));
        connect(kill, &QAction::triggered, this, [this, header] {
            QDialog dialog(this);
            dialog.setWindowTitle(tr("Create Killfile Rule"));
            dialog.resize(620, 260);
            auto *form = new QFormLayout(&dialog);
            auto *field = new QComboBox(&dialog);
            field->addItem(tr("Subject"), QVariant::fromValue(static_cast<int>(ScoreRule::Subject)));
            field->addItem(tr("Author / From"), QVariant::fromValue(static_cast<int>(ScoreRule::Author)));
            field->addItem(tr("Group"), QVariant::fromValue(static_cast<int>(ScoreRule::Group)));
            field->addItem(tr("Message-ID"), QVariant::fromValue(static_cast<int>(ScoreRule::MessageId)));
            field->addItem(tr("Specific header"), QVariant::fromValue(static_cast<int>(ScoreRule::Header)));
            QMap<QString, QString> values;
            values.insert(tr("Subject"), header.subject);
            values.insert(tr("From"), header.author);
            values.insert(tr("Newsgroups"), m_currentGroup);
            values.insert(tr("Message-ID"), header.messageId);
            for (auto it = header.fields.cbegin(); it != header.fields.cend(); ++it) values.insert(it.key(), it.value());
            for (auto it = values.cbegin(); it != values.cend(); ++it) {
                if (it.value().trimmed().isEmpty()) continue;
                field->addItem(tr("Header: %1").arg(it.key()), QVariant::fromValue(static_cast<int>(ScoreRule::Header)));
                field->setItemData(field->count() - 1, it.key(), Qt::UserRole + 1);
                field->setItemData(field->count() - 1, it.value(), Qt::UserRole + 2);
            }
            form->addRow(tr("Match field:"), field);
            auto *headerName = new QLineEdit(&dialog);
            form->addRow(tr("Header name:"), headerName);
            auto *pattern = new QLineEdit(&dialog);
            form->addRow(tr("Value or pattern:"), pattern);
            auto *copy = new QPushButton(tr("Copy current value"), &dialog);
            form->addRow(QString(), copy);
            auto *mode = new QComboBox(&dialog);
            mode->addItem(tr("Contains"), ScoreRule::Contains); mode->addItem(tr("Exact"), ScoreRule::Exact);
            mode->addItem(tr("Wildcard (use * and ?)"), ScoreRule::Wildcard); mode->addItem(tr("Regular expression"), ScoreRule::RegularExpression);
            mode->setCurrentIndex(2);
            form->addRow(tr("Matching:"), mode);
            auto *scope = new QComboBox(&dialog);
            scope->addItem(tr("Global — all groups"), QString());
            scope->addItem(tr("Only %1").arg(m_currentGroup), m_currentGroup);
            form->addRow(tr("Scope:"), scope);
            auto *applyNow = new QCheckBox(tr("Apply now — hide matching articles immediately"), &dialog); applyNow->setChecked(true); form->addRow(QString(), applyNow);
            auto updateValue = [field, headerName, pattern] {
                const int index = field->currentIndex();
                const int kind = field->currentData().toInt();
                headerName->setText(kind == ScoreRule::Header ? field->itemData(index, Qt::UserRole + 1).toString() : QString());
                pattern->setText(field->itemData(index, Qt::UserRole + 2).toString());
            };
            connect(field, &QComboBox::currentIndexChanged, &dialog, updateValue);
            connect(copy, &QPushButton::clicked, &dialog, [pattern] { QApplication::clipboard()->setText(pattern->text()); });
            updateValue();
            auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
            form->addRow(buttons);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            if (dialog.exec() != QDialog::Accepted || pattern->text().trimmed().isEmpty()) return;
            ScoreRule rule;
            rule.field = static_cast<ScoreRule::Field>(field->currentData().toInt());
            rule.headerName = headerName->text().trimmed();
            rule.pattern = pattern->text();
            rule.matchMode = static_cast<ScoreRule::MatchMode>(mode->currentData().toInt());
            rule.action = ScoreRule::Kill;
            rule.groupScope = scope->currentData().toString();
            m_scoreRules.append(rule);
            persistScoreRules();
            if (applyNow->isChecked()) m_applyRulesToCurrentView = true;
            refreshArticleScores();
            if (applyNow->isChecked()) applyFilter();
            setStatus(applyNow->isChecked() ? tr("Killfile rule saved and applied now.") : tr("Killfile rule saved; it will apply on the next refresh."));
        });
        auto *ignore = menu.addAction(tr("Ignore this subthread"));
        connect(ignore, &QAction::triggered, this, [this, header] {
            if (header.messageId.isEmpty()) return;
            ScoreRule rule;
            rule.field = ScoreRule::MessageId;
            rule.pattern = header.messageId;
            rule.matchMode = ScoreRule::Exact;
            rule.action = ScoreRule::IgnoreSubthread;
            m_scoreRules.append(rule);
            persistScoreRules();
            setStatus(tr("Subthread ignore rule added; current articles remain visible until the next refresh."));
        });
        menu.exec(m_articles->viewport()->mapToGlobal(position));
    });
    QTimer::singleShot(0, this, &MainWindow::connectOnStartup);
    const QSettings saved;
    if (saved.contains(QStringLiteral("window/geometry"))) restoreGeometry(saved.value(QStringLiteral("window/geometry")).toByteArray());
    if (saved.contains(QStringLiteral("window/state"))) restoreState(saved.value(QStringLiteral("window/state")).toByteArray());
    if (saved.contains(QStringLiteral("articles/headerState"))) m_articles->header()->restoreState(saved.value(QStringLiteral("articles/headerState")).toByteArray());
    // Restore column geometry first. Old layouts can also contain stale sort flags.
    auto *columnHeader = m_articles->header();
    columnHeader->setSectionsClickable(true);
    columnHeader->setSortIndicatorClearable(false);
    columnHeader->setSortIndicator(m_articleSortColumn, m_articleSortOrder);
    m_articles->setSortingEnabled(true);
    connect(columnHeader, &QHeaderView::sortIndicatorChanged, this, [this](int column, Qt::SortOrder order) {
        m_articleSortColumn = column;
        m_articleSortOrder = order;
        m_settings.setValue(articleSortPrefix() + "sortColumn", column);
        m_settings.setValue(articleSortPrefix() + "sortOrder", static_cast<int>(order));
        setStatus(tr("Sorted by %1 (%2).").arg(m_articles->headerItem()->text(column),
                  order == Qt::AscendingOrder ? tr("ascending") : tr("descending")));
    });
    // The final Date column is the window anchor.  Saved header states can
    // contain an older Interactive mode, so restore the intended invariant
    // after loading user settings.
    m_articles->header()->setSectionResizeMode(5, QHeaderView::Stretch);
    m_groups->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_groups->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_groups->setColumnWidth(1, qMax(65, m_groups->columnWidth(1)));
    if (saved.contains(QStringLiteral("layout/mainSplitter"))) m_mainSplitter->restoreState(saved.value(QStringLiteral("layout/mainSplitter")).toByteArray());
    if (saved.contains(QStringLiteral("layout/articleSplitter.v2"))) m_articleSplitter->restoreState(saved.value(QStringLiteral("layout/articleSplitter.v2")).toByteArray());
    else m_articleSplitter->setSizes({380, 380});
    m_filter->setText(saved.value(QStringLiteral("reading/filter")).toString());
    m_viewFilter->setCurrentIndex(saved.value(QStringLiteral("reading/viewFilter"), 0).toInt());
    QSettings profileSettings;
    const auto scopedSubscriptionPrefix = serverSettingKey(QStringLiteral("subscriptions/"));
    if (!profileSettings.contains("postingProfileNames")) {
        profileSettings.beginGroup(scopedSubscriptionPrefix);
        const bool needsMigration = profileSettings.allKeys().isEmpty();
        profileSettings.endGroup();
        if (needsMigration) {
            profileSettings.beginGroup("subscriptions");
            const auto oldKeys = profileSettings.allKeys();
            profileSettings.endGroup();
            for (const auto &key : oldKeys)
                profileSettings.setValue(scopedSubscriptionPrefix + key, profileSettings.value("subscriptions/" + key));
        }
    }
    {
        QSignalBlocker block(m_groupView);
        m_groupView->setCurrentIndex(saved.value("reading/groupView", 0).toInt());
        restoreColumn();
    }
    m_countPrefix = serverSettingKey("reportedCounts/");
    m_directoryCounts.clear();
    for (const auto &line : directoryCache(serverSettingKey("directoryCounts"))) {
        const auto sep = line.lastIndexOf(' ');
        if (sep > 0) m_directoryCounts.insert(line.left(sep),line.mid(sep+1).toLongLong());
    }
    m_allGroups = directoryCache(serverSettingKey("groupDirectory"));
    if (m_allGroups.isEmpty()) {
        // The directory cache is persisted independently of the live NNTP
        // connection. Reconstruct the visible list from the local database
        // when an older profile has no QSettings directory entry yet.
        const auto prefix = serverScopeId() + QLatin1Char(':');
        for (const auto &cached : m_database->cachedGroups()) {
            if (cached.startsWith(prefix)) m_allGroups.append(cached.mid(prefix.size()));
        }
    }
    m_allGroups.removeDuplicates();
    pruneSubscriptionsToDirectory();
    filterGroups(m_groupSearch->text());
    // Toolbar actions must exist before their theme icons are assigned.
    applyTheme(saved.value(QStringLiteral("appearance/darkMode"), false).toBool());
    connect(m_readerTabs, &QTabBar::currentChanged, this, &MainWindow::activateReaderTab);
    connect(m_readerTabs, &QTabBar::tabCloseRequested, this, &MainWindow::closeReaderTab);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &MainWindow::saveReaderSession);
    loadReaderSession();
}

void MainWindow::updateReaderTabTitle()
{
    if (m_activeReaderTab < 0) return;
    const QString title = !m_currentArticle.header.subject.isEmpty() && m_currentGroup == m_openedSourceGroup
        ? m_currentArticle.header.subject : m_currentGroup;
    m_readerTabs->setTabText(m_activeReaderTab, title.isEmpty() ? tr("New tab") : title);
    m_readerTabs->setTabToolTip(m_activeReaderTab, m_currentGroup + QLatin1Char('\n') + m_currentArticle.header.subject);
}

void MainWindow::captureReaderTab()
{
    if (m_activeReaderTab < 0) return;
    QVariantMap tab = m_readerTabs->tabData(m_activeReaderTab).toMap();
    tab["title"] = m_readerTabs->tabText(m_activeReaderTab);
    tab["group"] = m_currentGroup;
    tab["beforeDateGroup"] = m_beforeDateGroup;
    tab["beforeDateMode"] = m_beforeDateMode;
    if (!m_pendingMessageId.isEmpty()) tab["pending"] = m_pendingMessageId;
    else if (m_pendingArticleRow >= 0 && m_displayedGroup == m_currentGroup)
        tab["pending"] = m_currentHeaders.value(m_pendingArticleRow).messageId;
    else tab.remove("pending");
    tab["source"] = m_openedSourceGroup;
    tab["article"] = m_currentArticle.header.messageId;
    tab["readerScroll"] = m_reader->verticalScrollBar()->value();
    tab["filter"] = m_filter->text();
    tab["mode"] = m_viewFilter->currentIndex();
    tab["from"] = m_filterFrom;
    tab["through"] = m_filterThrough;
    tab["headers"] = m_showAllHeaders;
    if (!m_restoringListPosition) {
        auto *selected = m_articles->currentItem();
        tab["selected"] = selected && m_displayedGroup == m_currentGroup
            ? m_currentHeaders.value(selected->data(0, Qt::UserRole).toInt()).messageId : QString();
        tab["listScroll"] = m_articles->verticalScrollBar()->value();
        QStringList expanded;
        for (QTreeWidgetItemIterator it(m_articles); *it; ++it)
            if ((*it)->isExpanded()) expanded << m_currentHeaders.value((*it)->data(0, Qt::UserRole).toInt()).messageId;
        tab["expanded"] = expanded;
    }
    auto history = [](const QVector<NavigationEntry> &entries) {
        QVariantList result;
        for (const auto &entry : entries) result.append(QVariantMap{{"group", entry.group}, {"article", entry.messageId}});
        return result;
    };
    tab["back"] = history(m_backHistory);
    tab["forward"] = history(m_forwardHistory);
    m_readerTabs->setTabData(m_activeReaderTab, tab);
}

void MainWindow::activateReaderTab(int index)
{
    if (index < 0 || index == m_activeReaderTab) return;
    captureReaderTab();
    m_activeReaderTab = index;
    const auto tab = m_readerTabs->tabData(index).toMap();
    if (tab.contains("openWatched")) {
        auto saved = tab;
        saved.remove("openWatched");
        m_readerTabs->setTabData(index, saved);
    }
    const auto visit = ++m_tabVisit;
    ++m_articleRenderGeneration;
    m_pendingArticleRow = -1;
    m_pendingMessageId.clear();
    m_pendingDirectGroup.clear();
    m_recentSampleOnly = false;
    m_restoreDateSnapshot = false;
    m_beforeDateGroup = tab.value("beforeDateGroup").toString();
    m_beforeDateMode = tab.value("beforeDateMode").toInt();
    m_beforeDateHeaders.clear();
    m_displayedGroup.clear();
    m_currentHeaders.clear();
    m_unfilteredHeaders.clear();
    m_articles->clear();
    m_listHidden = {};
    m_articleCounts->hide();
    m_currentGroup = tab.value("group").toString();
    m_userSelectedGroup = !m_currentGroup.isEmpty();
    m_restoringListPosition = m_userSelectedGroup;
    {
        QSignalBlocker mode(m_viewFilter), filter(m_filter);
        m_viewFilter->setCurrentIndex(tab.value("mode", 0).toInt());
        m_filter->setText(tab.value("filter").toString());
    }
    m_filterFrom = tab.value("from").toDate();
    m_filterThrough = tab.value("through").toDate();
    m_dateFilterAction->setText(m_filterFrom.isValid()
        ? tr("Filter by Posting Date (%1 through %2)…").arg(m_filterFrom.toString(Qt::ISODate), m_filterThrough.toString(Qt::ISODate))
        : tr("Filter by Posting Date…"));
    auto restoreHistory = [](const QVariant &value) {
        QVector<NavigationEntry> entries;
        for (const auto &item : value.toList()) {
            const auto entry = item.toMap();
            entries.append({entry.value("group").toString(), entry.value("article").toString()});
        }
        return entries;
    };
    m_backHistory = restoreHistory(tab.value("back"));
    m_forwardHistory = restoreHistory(tab.value("forward"));
    m_showAllHeaders = tab.value("headers").toBool();
    m_headerToggle->setChecked(m_showAllHeaders);
    m_groups->setCurrentItem(nullptr);
    if (auto *row = m_groupRows.value(m_currentGroup)) m_groups->setCurrentItem(row);
    m_openedSourceGroup = tab.value("source", m_currentGroup).toString();
    m_currentArticle = {};
    QString id = tab.value("pending").toString();
    if (id.isEmpty()) id = tab.value("article").toString();
    if (id != tab.value("article").toString()) m_openedSourceGroup = m_currentGroup;
    if (isValidMessageId(id)) {
        QString group;
        Article cached;
        if (m_database->articleByMessageId(id, &cached, &group, databaseGroup(m_openedSourceGroup))) {
            cached.header.fields = normalizedArticleFields(cached.rawHeaders);
            m_currentArticle = cached;
        }
    }
    renderArticle();
    const int scroll = tab.value("readerScroll").toInt();
    m_reader->verticalScrollBar()->setValue(scroll);
    QTimer::singleShot(0, this, [this, visit, scroll, id] {
        if (visit == m_tabVisit && m_currentArticle.header.messageId == id)
            m_reader->verticalScrollBar()->setValue(scroll);
    });
    if (!m_userSelectedGroup) {
        m_articles->setEnabled(true);
        setStatus(tr("Select a newsgroup."));
        return;
    }
    renderCachedTabList(tab);
}

void MainWindow::renderCachedTabList(const QVariantMap &tab)
{
    const auto visit = m_tabVisit;
    auto rows = m_database->headers(databaseGroup(m_currentGroup));
    if (m_currentArticle.header.number == 0 && !m_currentArticle.header.messageId.isEmpty() &&
        m_openedSourceGroup == m_currentGroup)
        rows.append(m_currentArticle.header);
    if (tab.contains("sample")) {
        const auto ids = tab.value("sample").toStringList();
        const QSet<QString> keep(ids.begin(), ids.end());
        rows.removeIf([&](const ArticleHeader &header) { return !keep.contains(header.messageId); });
    }
    auto eligible = eligibleHeaders(m_currentGroup, rows);
    const auto ruleVisibleCount = eligible.size();
    if (!m_rememberBranches && m_viewFilter->currentIndex() == 1)
        eligible.removeIf([](const ArticleHeader &header) { return header.read; });
    const auto selected = tab.value("selected").toString();
    const auto expanded = tab.value("expanded").toStringList();
    const QSet<QString> expandedIds(expanded.begin(), expanded.end());
    renderHeaderList(m_currentGroup, eligible, [this, visit, selected, expandedIds, tab](bool canceled) {
        if (visit != m_tabVisit) return;
        m_restoringListPosition = false;
        if (canceled) return;
        QSignalBlocker block(m_articles);
        for (QTreeWidgetItemIterator it(m_articles); *it; ++it) {
            auto *item = *it;
            const auto id = m_currentHeaders.value(item->data(0, Qt::UserRole).toInt()).messageId;
            if (!m_rememberBranches && expandedIds.contains(id)) { item->setExpanded(true); updateThreadMarker(item); }
            if (!selected.isEmpty() && id == selected) {
                if (m_rememberBranches) revealArticleRow(item);
                m_articles->setCurrentItem(item);
            }
        }
        m_articles->verticalScrollBar()->setValue(tab.value("listScroll").toInt());
        setStatus(tr("Reading %1").arg(m_currentGroup));
        if (tab.value("openWatched").toBool()) {
            auto *item = m_articles->currentItem();
            if (!item || m_currentHeaders.value(item->data(0, Qt::UserRole).toInt()).messageId != selected) {
                setStatus(tr("This watched article is hidden by the current rules or is no longer cached."));
                return;
            }
            for (auto *parent = item->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
            m_articles->scrollToItem(item);
            const auto &header = m_currentHeaders.at(item->data(0, Qt::UserRole).toInt());
            Article cached;
            if (!m_client->isConnected() && !m_client->isConnecting() &&
                !m_database->cachedBody(databaseGroup(m_currentGroup), header, &cached)) {
                SettingsDialog connection(this);
                if (connection.host().isEmpty()) { setStatus(tr("Configure the source server to retrieve this article.")); return; }
                startConnection(connection);
            }
            selectArticle(item, 0);
        }
    }, {rows.size() - ruleVisibleCount, ruleVisibleCount - eligible.size()});
}

void MainWindow::addReaderTab()
{
    closeFolderReader();
    const int index = m_readerTabs->addTab(tr("New tab"));
    m_readerTabs->setCurrentIndex(index);
}

void MainWindow::closeReaderTab(int index)
{
    if (index < 0) return;
    if (m_readerTabs->count() == 1) { close(); return; }
    captureReaderTab();
    const bool closingActive = index == m_activeReaderTab;
    QSignalBlocker blocked(m_readerTabs);
    m_readerTabs->removeTab(index);
    if (closingActive) {
        m_activeReaderTab = -1;
        activateReaderTab(m_readerTabs->currentIndex());
    } else m_activeReaderTab = m_readerTabs->currentIndex();
}

void MainWindow::saveReaderSession()
{
    if (m_readerScope.isEmpty()) return;
    captureReaderTab();
    QVariantList tabs;
    for (int i = 0; i < m_readerTabs->count(); ++i) tabs.append(m_readerTabs->tabData(i).toMap());
    QSettings settings;
    settings.setValue("readerSessions/" + m_readerScope,
                      QVariantMap{{"tabs", tabs}, {"active", m_activeReaderTab}});
    settings.sync();
}

void MainWindow::loadReaderSession()
{
    QSignalBlocker blocked(m_readerTabs);
    m_readerScope = serverScopeId();
    const auto session = QSettings().value("readerSessions/" + m_readerScope).toMap();
    m_activeReaderTab = -1;
    while (m_readerTabs->count()) m_readerTabs->removeTab(0);
    const auto tabs = session.value("tabs").toList();
    for (const auto &value : tabs) {
        const auto data = value.toMap();
        const auto name = data.value("title", data.value("group")).toString();
        int index = m_readerTabs->addTab(name.isEmpty() ? tr("New tab") : name);
        m_readerTabs->setTabData(index, data);
    }
    if (tabs.isEmpty()) {
        m_readerTabs->addTab(tr("New tab"));
        m_readerTabs->setTabData(0, QVariantMap{{"mode", m_viewFilter->currentIndex()}, {"filter", m_filter->text()}});
    }
    const int index = qBound(0, session.value("active").toInt(), m_readerTabs->count() - 1);
    m_readerTabs->setCurrentIndex(index);
    activateReaderTab(index);
}

void MainWindow::saveWindowPreferences()
{
    saveReaderSession();
    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/state"), saveState());
    settings.setValue(QStringLiteral("articles/headerState"), m_articles->header()->saveState());
    settings.setValue(articleSortPrefix() + "sortColumn", m_articleSortColumn);
    settings.setValue(articleSortPrefix() + "sortOrder", static_cast<int>(m_articleSortOrder));
    settings.setValue(QStringLiteral("layout/mainSplitter"), m_mainSplitter->saveState());
    settings.setValue(QStringLiteral("layout/articleSplitter.v2"), m_articleSplitter->saveState());
    settings.setValue(QStringLiteral("reading/filter"), m_filter->text());
    settings.setValue(QStringLiteral("reading/viewFilter"), m_viewFilter->currentIndex());
    settings.setValue(QStringLiteral("reading/groupView"), m_groupView->currentIndex());
    settings.sync();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveWindowPreferences();
    QMainWindow::closeEvent(event);
}

void MainWindow::transferWorkspace(bool restoring)
{
    const QString title = restoring ? tr("Restore Settings and Library") : tr("Export Settings and Library");
    const QString filter = tr("Scout backup (*.scout-backup)");
    QFileDialog picker(this, title);
    picker.setNameFilter(filter);
    picker.setAcceptMode(restoring ? QFileDialog::AcceptOpen : QFileDialog::AcceptSave);
    picker.setFileMode(restoring ? QFileDialog::ExistingFile : QFileDialog::AnyFile);
    picker.setDefaultSuffix(QStringLiteral("scout-backup"));
    if (!restoring) picker.selectFile(QStringLiteral("Scout-%1.scout-backup").arg(QDate::currentDate().toString(Qt::ISODate)));
    if (picker.exec() != QDialog::Accepted || picker.selectedFiles().isEmpty()) return;
    const QString path = picker.selectedFiles().first();

    QDialog prompt(this);
    prompt.setWindowTitle(title);
    auto *form = new QFormLayout(&prompt);
    auto *description = new QLabel(restoring
        ? tr("Replace this installation’s settings and library with the backup. Scout will close after validating the file. Reopen it to use the restored workspace.")
        : tr("Include all profiles and settings, saved passwords, themes, tabs, folders and downloaded articles. Keep the passphrase to restore this file."), &prompt);
    description->setWordWrap(true);
    form->addRow(description);
    auto *password = new QLineEdit(&prompt);
    password->setEchoMode(QLineEdit::Password);
    form->addRow(tr("Backup passphrase"), password);
    auto *confirm = new QLineEdit(&prompt);
    confirm->setEchoMode(QLineEdit::Password);
    if (!restoring) form->addRow(tr("Confirm passphrase"), confirm);
    else confirm->hide();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &prompt);
    auto *ok = buttons->button(QDialogButtonBox::Ok);
    ok->setText(restoring ? tr("Restore and Close") : tr("Export"));
    ok->setEnabled(false);
    auto validate = [=] { ok->setEnabled(!password->text().isEmpty() && (restoring || password->text() == confirm->text())); };
    connect(password, &QLineEdit::textChanged, &prompt, validate);
    connect(confirm, &QLineEdit::textChanged, &prompt, validate);
    connect(buttons, &QDialogButtonBox::accepted, &prompt, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &prompt, &QDialog::reject);
    form->addRow(buttons);
    if (prompt.exec() != QDialog::Accepted) return;

    saveWindowPreferences();
    const QString passphrase = password->text();
    const auto appDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const auto sourceDirectory = ScoutTransfer::dataDirectory();
    QString error;
    QProgressDialog progress(restoring ? tr("Validating and preparing the restored workspace…") : tr("Exporting preferences, artwork and library…"), {}, 0, 0, this);
    progress.setWindowTitle(title);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setCancelButton(nullptr);
    progress.setMinimumDuration(0);
    auto worker = std::unique_ptr<QThread>(QThread::create([&] {
        if (restoring) {
            ScoutTransfer::stageRestore(path, passphrase, appDirectory, &error);
        } else {
            QSettings settings;
            Database db;
            if (!db.open(QDir(sourceDirectory).filePath("scout.sqlite"))) error = tr("Cannot open the library.");
            else ScoutTransfer::writeBackup(path, passphrase, settings, db, sourceDirectory, &error);
        }
    }));
    connect(worker.get(), &QThread::finished, &progress, &QDialog::accept);
    worker->start();
    progress.exec();
    worker->wait();
    if (!error.isEmpty()) { QMessageBox::warning(this, title, error); return; }
    if (restoring) {
        QMessageBox::information(this, title, tr("Backup validated. Reopen Scout to use your restored settings and library."));
        qApp->quit();
    } else setStatus(tr("Settings and library exported to %1.").arg(QFileInfo(path).fileName()));
}

QMenu *MainWindow::createMenus()
{
    auto *server = menuBar()->addMenu(tr("Server"));
    server->addAction(tr("Connect"), this, &MainWindow::connectServer, QKeySequence("Ctrl+K"));
    auto *preferences = new QAction(tr("Settings…"), server);
    preferences->setMenuRole(QAction::PreferencesRole);
    preferences->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
    connect(preferences, &QAction::triggered, this, &MainWindow::configureServer);
    server->addAction(preferences);
    server->addAction(tr("Configure…"), this, &MainWindow::configureServer);
    server->addAction(tr("Refresh Subscribed Headers"), this, &MainWindow::refreshSubscribedHeaders);
    server->addAction(tr("Get New Headers"), this, &MainWindow::getNewSelectedGroupHeaders);
    server->addAction(tr("Retrieve Headers…"), this, &MainWindow::sampleRecentHeaders);
    server->addAction(tr("Find Article by Message-ID on Server…"), this, &MainWindow::jumpToMessageId);
    server->addAction(tr("Get Newsgroup Directory"), this, &MainWindow::listGroups);
    server->addSeparator();
    server->addAction(tr("Export Settings and Library…"), this, [this] { transferWorkspace(false); });
    server->addAction(tr("Restore Settings and Library…"), this, [this] { transferWorkspace(true); });
    server->addSeparator(); server->addAction(tr("Quit"), qApp, &QApplication::quit, QKeySequence::Quit);
    auto *edit = menuBar()->addMenu(tr("Edit"));
    edit->addAction(tr("Back"), this, &MainWindow::navigateBack, QKeySequence(Qt::ALT | Qt::Key_Left));
    edit->addAction(tr("Forward"), this, &MainWindow::navigateForward, QKeySequence(Qt::ALT | Qt::Key_Right));
    edit->addSeparator();
    auto *jumpToMessageIdAction = edit->addAction(tr("Jump to Message-ID…"), this, &MainWindow::jumpToMessageId, QKeySequence(Qt::CTRL | Qt::Key_J));
    auto *view = menuBar()->addMenu(tr("View"));
    view->addAction(tr("New Reader Tab"), this, &MainWindow::addReaderTab, QKeySequence::AddTab);
    view->addAction(tr("Close Reader Tab"), this, [this] { closeReaderTab(m_activeReaderTab); }, QKeySequence::Close);
    view->addAction(tr("Next Reader Tab"), this, [this] {
        m_readerTabs->setCurrentIndex((m_activeReaderTab + 1) % m_readerTabs->count());
    }, QKeySequence::NextChild);
    m_dateFilterAction = view->addAction(tr("Filter by Posting Date…"), this, &MainWindow::editDateFilter);
    view->addAction(tr("Zoom Article"), [this] {
        auto *list = m_folderPage ? m_folderPage->findChild<QTreeWidget *>("articlesView") : m_articles;
        if (list) list->setVisible(list->isHidden());
    }); view->addAction(tr("Task Manager"), this, &MainWindow::showTasks); view->addAction(tr("Customize Theme…"), this, &MainWindow::customizeTheme); view->addAction(tr("Scoring Rules…"), this, &MainWindow::configureScoring);
    auto *switchTheme = view->addAction(tr("Switch Theme…") + QStringLiteral("\tT"), this, &MainWindow::chooseTheme);
    switchTheme->setObjectName(QStringLiteral("switchThemeAction"));
    auto *darkMode = view->addAction(tr("Dark Mode"));
    darkMode->setCheckable(true);
    darkMode->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+L")));
    darkMode->setAutoRepeat(false);
    darkMode->setChecked(QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool());
    connect(darkMode, &QAction::toggled, this, &MainWindow::applyTheme);
    auto *article = menuBar()->addMenu(tr("Article")); article->setObjectName("articleCommands"); article->addAction(tr("Fetch/Refresh Selected Body"), this, &MainWindow::fetchSelectedArticle); article->addAction(tr("Save Decoded Binary…"), this, &MainWindow::saveDecodedAttachment); article->addAction(tr("Reply by Email"), this, &MainWindow::replyByEmail); article->addAction(jumpToMessageIdAction); auto *headersAction = article->addAction(tr("Show All Headers")); headersAction->setCheckable(true); connect(m_headerToggle, &QToolButton::toggled, headersAction, &QAction::setChecked); connect(headersAction, &QAction::triggered, this, [this](bool checked) { if (m_showAllHeaders != checked) toggleAllHeaders(); }); article->addAction(tr("Mark Read"), [this] { if (auto *item = m_articles->currentItem()) markArticleRead(item->data(0, Qt::UserRole).toInt()); });
    auto *watchAction = article->addAction(tr("Watch Thread"), this, [this] { toggleWatch(watchSelection(), false); });
    connect(article, &QMenu::aboutToShow, this, [this, watchAction] {
        const auto header = watchSelection();
        const auto root = extractMessageIds(header.references).value(0, header.messageId);
        watchAction->setEnabled(isValidMessageId(header.messageId));
        watchAction->setText(m_settings.value("reading/watchedThreads").toMap().contains(root)
                             ? tr("Stop Watching Thread") : tr("Watch Thread"));
    });
    auto *history = view->addAction(tr("Outbox and Sent…"),this,&MainWindow::showPostingHistory);
    view->addAction(tr("Watched Threads…"), this, &MainWindow::showWatchedThreads);
    auto *post = menuBar()->addMenu(tr("Post")); post->setObjectName("postCommands"); post->addAction(history); post->addAction(tr("New Post…"), this, &MainWindow::newPost); post->addAction(tr("Follow Up to Newsgroup"), this, &MainWindow::followUpToGroup); post->addAction(tr("Reply by Email"), this, &MainWindow::replyByEmail);
    m_saveOpenedAction = article->addAction(tr("Save Open Article to Folder…"), this, &MainWindow::saveOpenedArticle);
    m_saveOpenedAction->setEnabled(false);
    auto *help = menuBar()->addMenu(tr("Help")); help->addAction(tr("Scout Help Center…"), this, [this] { showHelpCenter(); }); help->addAction(tr("Keyboard Shortcuts…"), this, [this] { showHelpCenter(true); }); help->addAction(tr("Open Log Folder"), this, &MainWindow::openLogFolder); help->addAction(tr("About Scout"), this, [this] {
        QMessageBox::about(this, tr("About Scout"), tr("<h3>Scout Newsreader</h3><p>Version %1</p><p>A modern, portable Usenet reader inspired by Forté Agent and Pan.</p>").arg(QCoreApplication::applicationVersion()));
    });
    return article;
}

void MainWindow::refreshServerSwitcher()
{
    QSignalBlocker block(m_profileSwitcher);
    m_profileSwitcher->clear();
    for (const auto &id : m_settings.value("profileNames", QStringList{"Default"}).toStringList())
        m_profileSwitcher->addItem(SettingsDialog::serverDisplayName(id), id);
    m_profileSwitcher->setCurrentIndex(m_profileSwitcher->findData(m_settings.value("activeProfile", "Default")));
}

QString MainWindow::articleSortPrefix() const
{
    return m_threadArticles ? QStringLiteral("articles/") : QStringLiteral("articles/flat/");
}

void MainWindow::loadArticleSort()
{
    m_articleSortColumn = QSettings().value(articleSortPrefix() + "sortColumn", 5).toInt();
    m_articleSortOrder = static_cast<Qt::SortOrder>(QSettings().value(articleSortPrefix() + "sortOrder", static_cast<int>(Qt::DescendingOrder)).toInt());
    if (m_articleSortColumn < 0 || m_articleSortColumn >= m_articles->columnCount()) m_articleSortColumn = 5;
    if (m_articleSortOrder != Qt::AscendingOrder && m_articleSortOrder != Qt::DescendingOrder) m_articleSortOrder = Qt::DescendingOrder;
}

void MainWindow::updateReaderShortcuts()
{
    const bool threaded = m_settings.value("reading/threadArticles", true).toBool();
    if (threaded != m_threadArticles) {
        m_threadArticles = threaded;
        m_articles->setRootIsDecorated(threaded);
        loadArticleSort();
        m_articles->sortItems(m_articleSortColumn, m_articleSortOrder);
        if (!m_currentGroup.isEmpty() && m_currentGroup == m_displayedGroup &&
            m_articleRenderGeneration == m_filterRenderGeneration) {
            auto hidden = m_listHidden;
            if (m_filterFrom.isValid()) hidden.filters -= m_unfilteredHeaders.size() - m_currentHeaders.size();
            renderHeaderList(m_currentGroup, m_unfilteredHeaders, [](bool) {}, hidden);
        }
    }
    const bool remember = threaded && m_settings.value("reading/rememberBranches", false).toBool();
    if (remember != m_rememberBranches) {
        m_rememberBranches = remember;
        m_articles->setProperty("rememberBranches", remember);
        restoreBranches();
        applyFilter();
    }
    const bool enabled = m_settings.value("reading/letterShortcuts",true).toBool();
    for (const auto id : {"articleCommands","postCommands"})
        if (auto *menu = findChild<QMenu *>(id)) menu->menuAction()->setEnabled(!m_folderPage);
    for (const auto id : {"compose","refetch","reply","post"})
        if (auto *action = m_themeIconActions.value(id)) action->setEnabled(!m_folderPage);
    if (auto *toolbar = findChild<QToolBar *>("ArticleFilterToolbar")) toolbar->setEnabled(!m_folderPage);
    for (auto *shortcut : findChildren<QShortcut *>()) {
        const auto key = shortcut->key();
        if (key.count()==1 && key[0].keyboardModifiers()==Qt::NoModifier &&
            key[0].key()>=Qt::Key_A && key[0].key()<=Qt::Key_Z)
            shortcut->setEnabled(enabled && !m_folderPage);
    }
}

void MainWindow::configureServer()
{
    const auto previousScope = serverScopeId();
    SettingsDialog dialog(this);
    connect(&dialog, &SettingsDialog::managePluginsRequested, &dialog, [this,&dialog] { m_plugins->manage(&dialog); });
    if (dialog.exec() == QDialog::Accepted) {
        updateReaderShortcuts();
        refreshServerSwitcher();
        if (previousScope != serverScopeId()) { saveReaderSession(); activateServerWorkspace(); }
        else if (m_appliedTheme != ScoutThemes::current(m_settings))
            applyTheme(m_settings.value("appearance/darkMode", false).toBool());
        renderArticle();
        setStatus(tr("Settings saved"));
    }
}

void MainWindow::connectServer()
{
    SettingsDialog dialog(this);
    if (dialog.host().isEmpty()) { configureServer(); return; }
    startConnection(dialog, m_allGroups.isEmpty());
}

void MainWindow::connectOnStartup()
{
    SettingsDialog dialog(this);
    if (dialog.connectOnStartup() && !dialog.host().isEmpty()) startConnection(dialog, m_allGroups.isEmpty());
}

void MainWindow::switchProfile(const QString &profile)
{
    if (profile.isEmpty() || profile == QSettings().value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString()) return;
    saveReaderSession();
    QSettings().setValue(QStringLiteral("activeProfile"), profile);
    activateServerWorkspace();
}

void MainWindow::activateServerWorkspace()
{
    closeFolderReader();
    cancelSubscriptionWorkers();
    m_client->disconnectFromServer();
    ++m_articleRenderGeneration;
    ++m_filterRenderGeneration;
    m_binaryQueueActive = false;
    m_binaryHeaders.clear();
    m_binaryParts.clear();
    m_backHistory.clear();
    m_forwardHistory.clear();
    m_lastServerLow = m_lastServerHigh = 0;
    m_activity->setRange(0, 1);
    m_activity->setValue(0);
    m_pendingMessageId.clear();
    m_pendingDirectGroup.clear();
    m_pendingDraftPrefix.clear();
    m_pendingArticleRow = -1;
    refreshSavedFolders();
    m_refreshingSubscriptions = false;
    m_headerRefreshQueue.clear();
    m_currentGroup.clear();
    m_unfilteredHeaders.clear();
    m_currentHeaders.clear();
    m_currentArticle = {};
    m_articles->clear();
    m_listHidden = {};
    m_articleCounts->hide();
    m_countPrefix = serverSettingKey("reportedCounts/");
    m_directoryCounts.clear();
    for (const auto &line : directoryCache(serverSettingKey("directoryCounts"))) {
        const auto sep = line.lastIndexOf(' ');
        if (sep > 0) m_directoryCounts.insert(line.left(sep),line.mid(sep+1).toLongLong());
    }
    m_allGroups = directoryCache(serverSettingKey("groupDirectory"));
    if (m_appliedTheme != ScoutThemes::current(m_settings))
        applyTheme(m_settings.value("appearance/darkMode", false).toBool());
    pruneSubscriptionsToDirectory();
    filterGroups(m_groupSearch->text());
    loadReaderSession();
    SettingsDialog dialog(this);
    if (!dialog.host().isEmpty()) { setStatus(tr("Switching to %1…").arg(m_profileSwitcher->currentText())); startConnection(dialog, m_allGroups.isEmpty()); }
}

void MainWindow::startConnection(const SettingsDialog &dialog, bool requestDirectory)
{
    if (dialog.proxyType() != QStringLiteral("none") && dialog.proxyHost().isEmpty()) { QMessageBox::warning(this, tr("Proxy Configuration"), tr("Choose a proxy host or select No proxy.")); return; }
    const QString proxyLabel = dialog.proxyType() == QStringLiteral("none") ? tr("direct") : QStringLiteral("%1 %2:%3").arg(dialog.proxyType().toUpper(), dialog.proxyHost()).arg(dialog.proxyPort());
    const auto profile = QSettings().value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString();
    qCInfo(scoutUiLog) << "Starting connection" << "profile" << profile << "host" << dialog.host() << "port" << dialog.port() << "TLS" << dialog.tls();
    setStatus(tr("Connecting profile %1 to %2 via %3…").arg(SettingsDialog::serverDisplayName(profile), dialog.host(), proxyLabel));
    auto proxyType = QNetworkProxy::NoProxy;
    if (dialog.proxyType() == QStringLiteral("socks5")) proxyType = QNetworkProxy::Socks5Proxy;
    else if (dialog.proxyType() == QStringLiteral("http")) proxyType = QNetworkProxy::HttpProxy;
    m_client->connectToServer(dialog.host(), dialog.port(), dialog.username(), dialog.password(), dialog.tls(), proxyType, dialog.proxyHost(), dialog.proxyPort());
    if (requestDirectory) m_client->listGroups();
}

void MainWindow::openLogFolder()
{
    const auto logDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(logDir);
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(logDir))) setStatus(tr("Log folder: %1").arg(logDir));
}

void MainWindow::listGroups()
{
    if (!m_client->connectionFactory()) {
        SettingsDialog dialog(this);
        if (dialog.host().isEmpty()) { configureServer(); return; }
        startConnection(dialog, true);
    } else {
        m_client->listGroups();
    }
    m_activity->setRange(0, 0);
    setStatus(tr("Retrieving newsgroups…"));
}

MainWindow::~MainWindow()
{
    delete m_plugins;
    m_plugins = nullptr;
    m_client->disconnect(this);
    m_client->disconnectFromServer();
    cancelSubscriptionWorkers();
    for (auto *worker : m_subscriptionWorkers) worker->wait();
    m_countPool.clear();
    m_countPool.waitForDone();
}

void MainWindow::cancelSubscriptionWorkers()
{
    ++m_subscriptionGeneration;
    for (auto *worker : m_subscriptionWorkers) {
        worker->requestInterruption();
        worker->quit();
    }
    m_pendingLanes = 0;
    m_retryGroups.clear();
}

QStringList MainWindow::subscribedGroups() const
{
    QSettings settings;
    settings.beginGroup(serverSettingKey("subscriptions"));
    QStringList result;
    for (const QString &name : settings.allKeys())
        if (settings.value(name).toBool()) result.append(name);
    return result;
}

void MainWindow::handleConnected()
{
    refreshSubscribedHeaders();
}

void MainWindow::refreshSubscribedHeaders()
{
    if (m_pendingLanes || m_refreshingSubscriptions) return;
    const auto groups = subscribedGroups();
    if (groups.isEmpty()) { setStatus(tr("No subscribed groups to refresh.")); return; }
    const auto connector = m_client->connectionFactory();
    if (!connector) {
        SettingsDialog dialog(this);
        if (dialog.host().isEmpty()) configureServer();
        else startConnection(dialog);
        return;
    }
    m_activity->setRange(0, groups.size());
    m_activity->setValue(0);
    setStatus(tr("Refreshing headers for %1 subscribed groups…").arg(groups.size()));
    const auto generation = ++m_subscriptionGeneration;
    const QString scope = serverScopeId();
    const QString waterPrefix = serverSettingKey("highWater/");
    const QSettings settings;
    m_cachedGroups = 0;
    m_pendingLanes = qMin(2, int(groups.size()));
    for (int lane = 0; lane < m_pendingLanes; ++lane) {
        auto *worker = new SubscriptionWorker;
        worker->setParent(this);
        worker->connectClient = connector;
        worker->databasePath = m_database->path();
        worker->scope = scope;
        for (qsizetype i = lane; i < groups.size(); i += m_pendingLanes)
            worker->groups.append({groups.at(i), settings.value(waterPrefix + groups.at(i)).toLongLong()});
        m_subscriptionWorkers.append(worker);
        connect(worker,&SubscriptionWorker::groupCount,this,[this,generation](const QString &group,qint64 count) {
            if (generation == m_subscriptionGeneration) updateServerCount(group,count);
        });
        connect(worker, &SubscriptionWorker::cached, this, [this, generation, waterPrefix](const QString &group, qint64 high, bool changed) {
            if (generation != m_subscriptionGeneration) return;
            QSettings settings;
            const QString key = waterPrefix + group;
            if (high > settings.value(key).toLongLong()) settings.setValue(key, high);
            refreshGroupRow(group);
            if (changed) emit watchedHeadersChanged();
            if (changed && group == m_currentGroup && m_activeReaderTab >= 0 && !m_recentSampleOnly &&
                !m_readerTabs->tabData(m_activeReaderTab).toMap().contains("sample")) {
                captureReaderTab();
                renderCachedTabList(m_readerTabs->tabData(m_activeReaderTab).toMap());
            }
            m_activity->setValue(++m_cachedGroups);
        });
        connect(worker, &QThread::finished, this, [this, worker, generation] {
            worker->wait();
            m_subscriptionWorkers.removeOne(worker);
            worker->deleteLater();
            if (generation != m_subscriptionGeneration) return;
            for (qsizetype i = worker->completed; i < worker->groups.size(); ++i)
                m_retryGroups.append(worker->groups.at(i).name);
            if (--m_pendingLanes) return;
            if (m_retryGroups.isEmpty()) { setStatus(tr("Finished refreshing subscribed groups.")); return; }
            // Single-connection providers still work through the existing interactive connection.
            m_headerRefreshQueue.swap(m_retryGroups);
            m_retryGroups.clear();
            m_headerRefreshIndex = 0;
            m_refreshingSubscriptions = true;
            m_activity->setRange(0, m_headerRefreshQueue.size());
            requestNextSubscribedHeader();
        });
        worker->start();
    }
}

void MainWindow::requestNextSubscribedHeader()
{
    if (!m_refreshingSubscriptions || m_headerRefreshIndex >= m_headerRefreshQueue.size()) {
        if (m_refreshingSubscriptions) {
            m_refreshingSubscriptions = false;
            m_activity->setRange(0, 1); m_activity->setValue(1);
            setStatus(tr("Finished refreshing subscribed groups."));
        }
        return;
    }
    const auto group = m_headerRefreshQueue.at(m_headerRefreshIndex);
    setStatus(tr("Refreshing headers for %1 (%2/%3)…").arg(group).arg(m_headerRefreshIndex + 1).arg(m_headerRefreshQueue.size()));
    const QString key = serverSettingKey(QStringLiteral("highWater/%1").arg(group));
    qint64 highWater = QSettings().value(key).toLongLong();
    if (!highWater) {
        highWater = m_database->lastArticleNumber(databaseGroup(group));
        if (highWater > 0) QSettings().setValue(key, highWater);
    }
    qint64 first = highWater > 0 ? highWater + 1 : 0;
    if (first == 0) m_client->getHeaders(group, 0, 300);
    else m_client->getHeaders(group, first, 0);
}

void MainWindow::migrateDirectoryCaches()
{
    // Old installations and restored backups can have several providers'
    // complete directories in the preferences file. Remove each legacy value
    // only after SQLite commits its copy.
    static const QRegularExpression directoryKey("^(?:(?:profiles|servers)/.+/)?(?:groupDirectory|knownGroupDirectory)$");
    bool migrated = false;
    for (const QString &key : m_settings.allKeys()) {
        if (!directoryKey.match(key).hasMatch()) continue;
        if (m_database->saveDirectoryCache(key, m_settings.value(key).toStringList())) {
            m_settings.remove(key);
            migrated = true;
        }
    }
    if (migrated) m_settings.sync();
}

QStringList MainWindow::directoryCache(const QString &key) const
{
    if (m_settings.contains(key)) return m_settings.value(key).toStringList();
    return m_database->directoryCache(key);
}

void MainWindow::handleGroups(const QStringList &groups)
{
    QSettings settings;
    const auto previous = directoryCache(serverSettingKey("knownGroupDirectory"));
    const QSet<QString> known(previous.cbegin(), previous.cend());
    QStringList ordered;
    for (const auto &group : groups) if (known.contains(group)) ordered << group;
    for (const auto &group : groups) if (!known.contains(group)) ordered << group;
    const bool directoryChanged = m_allGroups != ordered;
    m_allGroups = ordered;
    const QString prefix = serverSettingKey(QString());
    const bool savedDirectory = !directoryChanged || m_database->saveDirectoryCache(prefix + "groupDirectory", ordered);
    const bool savedKnown = previous == groups || m_database->saveDirectoryCache(prefix + "knownGroupDirectory", groups);
    if (!savedDirectory || !savedKnown) qCWarning(scoutUiLog) << "Could not persist the newsgroup directory";

    if (!known.isEmpty()) for (const auto &group : groups)
        if (!known.contains(group)) settings.setValue(prefix + "newGroup/" + group, true);
    pruneSubscriptionsToDirectory();
    // A directory response does not change the subscriptions-only list.
    if ((directoryChanged && (m_groupView->currentIndex() == 0 || !m_groupSearch->text().isEmpty())) || m_groups->topLevelItemCount() == 0) filterGroups(m_groupSearch->text());
    if (m_pendingLanes || m_refreshingSubscriptions) return;
    m_activity->setRange(0, 1); m_activity->setValue(1);
    setStatus(tr("Loaded %1 newsgroups. Search the list and subscribe to groups.").arg(groups.size()));

}

void MainWindow::filterGroups(const QString &text)
{
    const auto subscriptions = subscribedGroups();
    m_subscribedRows = QSet<QString>(subscriptions.cbegin(), subscriptions.cend());
    const bool subscriptionsOnly = m_groupView->currentIndex() == 1 && text.trimmed().isEmpty();
    if (subscriptionsOnly) m_groupSource = subscriptions;
    else if (text.trimmed().isEmpty() && !m_subscribedRows.isEmpty()) {
        m_groupSource.clear();
        m_groupSource.reserve(m_allGroups.size());
        for (const auto &name : m_allGroups) if (m_subscribedRows.contains(name)) m_groupSource << name;
        for (const auto &name : m_allGroups) if (!m_subscribedRows.contains(name)) m_groupSource << name;
    } else m_groupSource = m_allGroups;
    QSettings settings;
    settings.beginGroup(serverSettingKey("newGroup"));
    m_newRows.clear();
    if (!subscriptionsOnly) {
        for (const auto &name : settings.allKeys())
            if (settings.value(name).toBool()) m_newRows.insert(name);
    }
    m_countPool.clear();
    m_countRequests.clear();
    m_groupRows.clear();
    ++m_groupSearchGeneration;
    m_groups->clear();
    m_groupInsertIndex = 0;
    const int generation = m_groupSearchGeneration;
    if (!m_subscribedRows.isEmpty() && text.trimmed().isEmpty()) { populateGroupChunk(); return; }
    // Never scan or create thousands of widgets in the textChanged handler.
    // Chunking keeps typing, repainting, and cancellation responsive even for
    // very large LIST ACTIVE directories.
    QTimer::singleShot(0, this, [this, generation] {
        if (generation == m_groupSearchGeneration) populateGroupChunk();
    });
}

void MainWindow::populateGroupChunk()
{
    const auto needle = m_groupSearch->text().trimmed();
    int added = 0;
    int scanned = 0;
    QElapsedTimer budget; budget.start();
    for (int i = m_groupInsertIndex; i < m_groupSource.size() && added < 150 && scanned < 500 && budget.elapsed() < 5; ++i) {
        ++scanned;
        m_groupInsertIndex = i + 1;
        const auto &group = m_groupSource.at(i);
        if (!needle.isEmpty() && !group.contains(needle, Qt::CaseInsensitive)) continue;
        auto *item = new QTreeWidgetItem; item->setData(0, Qt::UserRole, group); updateGroupSubscriptionUi(item); m_groups->addTopLevelItem(item); m_groupRows.insert(group, item); if (group == m_currentGroup) { m_groups->setCurrentItem(item); item->setSelected(true); } ++added;
    }
    if (m_groupInsertIndex < m_groupSource.size()) {
        const int generation = m_groupSearchGeneration;
        QTimer::singleShot(5, this, [this, generation] {
            if (generation == m_groupSearchGeneration) populateGroupChunk();
        });
    }
}

void MainWindow::subscribeSelectedGroup()
{
    setGroupSubscribed(m_groups->currentItem(), true);
}

void MainWindow::unsubscribeSelectedGroup()
{
    setGroupSubscribed(m_groups->currentItem(), false);
}

void MainWindow::setGroupSubscribed(QTreeWidgetItem *item, bool subscribed)
{
    if (!item) return;
    const auto group = item->data(0, Qt::UserRole).toString();
    QSettings settings;
    settings.setValue(serverSettingKey(QStringLiteral("subscriptions/%1").arg(group)), subscribed);
    if (subscribed) {
        m_subscribedRows.insert(group);
        m_newRows.remove(group);
        settings.remove(serverSettingKey(QStringLiteral("newGroup/%1").arg(group)));
    } else {
        m_subscribedRows.remove(group);
        m_countRequests.remove(group);
    }
    setStatus(subscribed ? tr("Subscribed to %1").arg(group) : tr("Unsubscribed from %1").arg(group));
    if (!subscribed && m_groupView->currentIndex() == 1 && m_groupSearch->text().trimmed().isEmpty()) {
        // A checkbox signal can run inside the tree's mouse handler. Hide the
        // row now and release it after Qt finishes processing that event.
        const QPersistentModelIndex index(m_groups->indexFromItem(item));
        m_groupRows.remove(group);
        item->setHidden(true);
        QTimer::singleShot(0, this, [this, index] {
            if (index.isValid()) delete m_groups->itemFromIndex(index);
        });
    } else {
        updateGroupSubscriptionUi(item);
    }
}

void MainWindow::updateGroupSubscriptionUi(QTreeWidgetItem *item)
{
    if (!item) return;
    // Updating a row can change its check state.  QTreeWidget emits
    // itemChanged synchronously for that change; the subscription handler can
    // remove an unsubscribed row from the subscriptions-only view.  Block the
    // signal while repainting the row so this function never continues with a
    // QTreeWidgetItem that its own update just deleted.
    QSignalBlocker blockGroups(m_groups);
    const auto group = item->data(0, Qt::UserRole).toString();
    const bool subscribed = m_subscribedRows.contains(group);
    auto flags = item->flags();
    if (subscribed) flags &= ~Qt::ItemIsUserCheckable;
    else flags |= Qt::ItemIsUserCheckable;
    item->setFlags(flags);
    if (subscribed) item->setData(0, Qt::CheckStateRole, QVariant());
    else item->setCheckState(0, Qt::Unchecked);
    item->setText(0, !subscribed && m_newRows.contains(group) ? group + " *" : group);
    int unread = 0;
    const bool filterUnread = std::any_of(m_scoreRules.cbegin(), m_scoreRules.cend(), [](const ScoreRule &rule) {
        return rule.action == ScoreRule::Kill || rule.action == ScoreRule::IgnoreSubthread;
    });
    if (subscribed && !filterUnread) unread = m_database->unreadCount(databaseGroup(group));
    if (subscribed && filterUnread) {
        const auto request = ++m_countSerial;
        m_countRequests[group] = request;
        m_countPool.start([this, request, group, scoped = databaseGroup(group), path = m_database->path(), rules = m_scoreRules] {
            Database db;
            if (!db.connectFile(path, true)) return;
            const auto cached = db.headers(scoped);
            QSet<QString> ignored;
            QStringList unreadReferences;
            for (const auto &header : cached) {
                const auto result = evaluateArticleRules(header, group, header.fields, {}, rules);
                if (result.ignoreSubthread && !header.messageId.isEmpty()) ignored.insert(header.messageId);
                if (!header.read && !result.killed && !result.ignoreSubthread) unreadReferences << header.references;
            }
            int count = unreadReferences.size();
            if (!ignored.isEmpty()) {
                static const QRegularExpression separator(QStringLiteral("\\s+"));
                for (const auto &references : unreadReferences) {
                    const auto ids = references.split(separator, Qt::SkipEmptyParts);
                    if (std::any_of(ids.begin(), ids.end(), [&](const QString &id) { return ignored.contains(id); })) --count;
                }
            }
            QMetaObject::invokeMethod(this, [this, request, group, count] {
                if (m_countRequests.value(group) != request || !m_subscribedRows.contains(group)) return;
                QSignalBlocker block(m_groups);
                if (auto *row = m_groupRows.value(group)) row->setText(1, count ? QString::number(count) : QString());
            }, Qt::QueuedConnection);
        });
    } else {
        m_countRequests.remove(group);
        item->setText(1, unread > 0 ? QString::number(unread) : QString());
    }
    paintServerCount(item,group);
    item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
    item->setForeground(0, m_groupTextBrush);
    item->setForeground(1, m_groupCountBrush);
    auto groupFont = item->font(0); groupFont.setBold(subscribed); item->setFont(0, groupFont);
}

void MainWindow::paintServerCount(QTreeWidgetItem *row, const QString &group)
{
    const auto reported = m_settings.value(m_countPrefix+group);
    QString value, tooltip;
    if (reported.isValid()) {
        value = reported.toString();
        tooltip = tr("Server count: %1 articles (last reported)").arg(value);
    } else if (m_directoryCounts.contains(group)) {
        const auto estimate = m_directoryCounts.value(group);
        value = QStringLiteral("~%1").arg(estimate);
        tooltip = tr("Server estimate: %1 articles (directory range)").arg(estimate);
    } else {
        tooltip = tr("Server count unavailable");
    }
    row->setText(2,value);
    row->setTextAlignment(2,Qt::AlignRight | Qt::AlignVCenter);
    row->setForeground(2,m_serverCountBrush);
    for (int column=0; column<3; ++column) row->setToolTip(column,tooltip);
}

void MainWindow::updateServerCount(const QString &group, qint64 count)
{
    m_settings.setValue(m_countPrefix + group,count);
    if (auto *row = m_groupRows.value(group)) {
        QSignalBlocker block(m_groups);
        paintServerCount(row,group);
    }
}

void MainWindow::refreshGroupRow(const QString &group)
{
    updateGroupSubscriptionUi(m_groupRows.value(group));
}

void MainWindow::selectGroup(QTreeWidgetItem *item, int)
{
    closeFolderReader();
    ++m_articleRenderGeneration;
    m_pendingArticleRow = -1;
    m_refreshingSubscriptions = false;
    m_headerRefreshQueue.clear();
    m_userSelectedGroup = true;
    m_recentSampleOnly = false;
    m_currentGroup = item->data(0, Qt::UserRole).toString();
    m_restoringListPosition = false;
    updateReaderTabTitle();
    if (m_displayedGroup != m_currentGroup) m_articleCounts->hide();
    m_articles->setEnabled(m_displayedGroup == m_currentGroup);
    m_activity->setRange(0, 0); setStatus(tr("Retrieving new headers for %1…").arg(m_currentGroup));
    qCInfo(scoutUiLog) << "Selecting group from UI" << m_currentGroup;
    // Group navigation is unread-first: the count in the group pane is the
    // number of rows the user should see immediately.
    const bool onlyNew = QSettings().value(serverSettingKey(QStringLiteral("onlyNew/%1").arg(m_currentGroup)), false).toBool();
    const bool noUnread = m_database->unreadCount(databaseGroup(m_currentGroup)) == 0;
    if (m_viewFilter) m_viewFilter->setCurrentIndex((onlyNew || !noUnread) ? 1 : 0);
    qint64 highWater = QSettings().value(serverSettingKey(QStringLiteral("highWater/%1").arg(m_currentGroup)), 0).toLongLong();
    // The saved cursor is authoritative. A manually sampled article can have
    // a much higher article number and must not advance normal Get New
    // Headers past unseen articles. Only initialize the cursor from cache
    // when no retrieval record exists at all.
    if (highWater == 0) {
        highWater = m_database->lastArticleNumber(databaseGroup(m_currentGroup));
        if (highWater > 0) QSettings().setValue(serverSettingKey(QStringLiteral("highWater/%1").arg(m_currentGroup)), highWater);
    }
    // Replace any stale full-list view immediately. The network request below
    // is asynchronous; leaving the old rows visible here made a group with a
    // small unread count appear to contain every recently cached article.
    // applyHeaders uses the unread view filter selected above, so this keeps
    // the visible list consistent with the group-pane count while refreshing.
    applyHeaders(m_currentGroup, {}, true, true);
    // A group selection is also a valid way to begin a session. Previously a
    // request was queued while disconnected, but no connection was started,
    // leaving the UI apparently stuck until the user found Server -> Connect.
    if (!m_client->isConnected() && !m_client->isConnecting()) {
        SettingsDialog connection(this);
        if (connection.host().isEmpty()) {
            configureServer();
            if (!m_client->isConnected() && !m_client->isConnecting()) {
                setStatus(tr("Configure a server before retrieving %1.").arg(m_currentGroup));
                return;
            }
        } else {
            startConnection(connection);
        }
    }
    if (highWater == 0) m_client->getHeaders(m_currentGroup, 0, 300);
    else m_client->getHeaders(m_currentGroup, highWater + 1, 0);

}

void MainWindow::handleHeaders(const QString &group, const QVector<ArticleHeader> &headers)
{
    receiveHeaders(group, headers, false);
}

void MainWindow::receiveHeaders(const QString &group, const QVector<ArticleHeader> &headers, bool dateSample)
{
    if (headers.size() <= 128) { applyHeaders(group, headers, false, false, dateSample); return; }
    const auto scope = serverSettingKey(QString());
    const auto cacheGroup = databaseGroup(group);
    auto offset = std::make_shared<qsizetype>(0);
    auto *pump = new QTimer(this);
    pump->setInterval(0);
    connect(pump, &QTimer::timeout, this, [this, pump, offset, scope, cacheGroup, group, headers, dateSample] {
        if (scope != serverSettingKey(QString())) { pump->stop(); pump->deleteLater(); return; }
        const auto batch = headers.mid(*offset, 128);
        if (!m_database->saveHeaders(cacheGroup, batch)) {
            pump->stop(); pump->deleteLater(); showError(tr("Database Error")); return;
        }
        *offset += batch.size();
        if (*offset < headers.size()) return;
        pump->stop(); pump->deleteLater();
        applyHeaders(group, headers, true, false, dateSample);
    });
    pump->start();
}

void MainWindow::applyHeaders(const QString &group, const QVector<ArticleHeader> &headers, bool alreadyCached, bool cacheOnly, bool dateSample)
{
    if (!headers.isEmpty()) emit watchedHeadersChanged();
    const bool displayGroup = m_userSelectedGroup && group == m_currentGroup;
    QSettings settings;
    const auto recentPromptKey = serverSettingKey(QStringLiteral("promptRecent/%1").arg(group));
    // Background refresh does not need to load, sort, score or thread the
    // entire cached group. Store only the arriving overview rows.
    if (!displayGroup) {
        if (!alreadyCached && !m_database->saveHeaders(databaseGroup(group), headers)) {
            showError(tr("Database Error"));
            return;
        }
        qint64 highWater = settings.value(serverSettingKey(QStringLiteral("highWater/%1").arg(group)), 0).toLongLong();
        for (const auto &header : headers) highWater = qMax(highWater, header.number);
        if (highWater > 0 && (!dateSample || settings.value(QStringLiteral("reading/updateRetrievalRecord"), true).toBool())) settings.setValue(serverSettingKey(QStringLiteral("highWater/%1").arg(group)), highWater);
        refreshGroupRow(group);
        setStatus(tr("Cached %1 new headers for %2.").arg(headers.size()).arg(group));
        if (m_refreshingSubscriptions && m_headerRefreshIndex < m_headerRefreshQueue.size() && m_headerRefreshQueue.at(m_headerRefreshIndex) == group) {
            ++m_headerRefreshIndex;
            m_activity->setValue(m_headerRefreshIndex);
            QTimer::singleShot(0, this, &MainWindow::requestNextSubscribedHeader);
        }
        return;
    }
    m_restoreDateSnapshot = false;
    const auto cachedHeaders = m_database->headers(databaseGroup(group));
    const bool noNewNormal = headers.isEmpty() && !dateSample;
    QVector<ArticleHeader> merged = (displayGroup && (m_recentSampleOnly || dateSample))
        ? headers : cachedHeaders;
    if (displayGroup && (m_recentSampleOnly || dateSample)) {
        QHash<qint64, bool> localRead;
        for (const auto &cached : cachedHeaders) localRead.insert(cached.number, cached.read);
        for (auto &header : merged) if (localRead.contains(header.number)) header.read = localRead.value(header.number);
    }
    QHash<qint64, int> mergedPositions;
    mergedPositions.reserve(merged.size() + headers.size());
    for (int index = 0; index < merged.size(); ++index) mergedPositions.insert(merged.at(index).number, index);
    for (const auto &incoming : headers) {
        if (displayGroup && (m_recentSampleOnly || dateSample)) break;
        const auto position = mergedPositions.constFind(incoming.number);
        if (position != mergedPositions.cend()) {
            auto &existing = merged[*position];
            const bool locallyRead = existing.read;
            existing = incoming;
            // Read/unread is local state. Overview responses do not carry it,
            // so never let a refresh turn an already-read article unread.
            existing.read = locallyRead;
        } else {
            mergedPositions.insert(incoming.number, merged.size());
            merged.append(incoming);
        }
    }
    std::sort(merged.begin(), merged.end(), [](const ArticleHeader &left, const ArticleHeader &right) { return left.number > right.number; });
    qint64 highWater = QSettings().value(serverSettingKey(QStringLiteral("highWater/%1").arg(group)), 0).toLongLong();
    for (const auto &header : headers) highWater = qMax(highWater, header.number);
    const bool updateRetrievalRecord = settings.value(QStringLiteral("reading/updateRetrievalRecord"), true).toBool();
    // Persist only the server's new/updated overview rows. The database
    // upsert preserves local read flags and cached article bodies.
    if (!alreadyCached && !m_database->saveHeaders(databaseGroup(group), headers)) { showError(tr("Database Error")); return; }
    if (highWater > 0 && (!(m_recentSampleOnly || dateSample) || updateRetrievalRecord)) QSettings().setValue(serverSettingKey(QStringLiteral("highWater/%1").arg(group)), highWater);
    auto finishSubscriptionRefresh = [this, group] {
        if (m_refreshingSubscriptions && m_headerRefreshIndex < m_headerRefreshQueue.size() && m_headerRefreshQueue.at(m_headerRefreshIndex) == group) {
            ++m_headerRefreshIndex;
            m_activity->setValue(m_headerRefreshIndex);
            QTimer::singleShot(0, this, &MainWindow::requestNextSubscribedHeader);
        }
    };
    if (m_activeReaderTab >= 0) {
        auto tab = m_readerTabs->tabData(m_activeReaderTab).toMap();
        if (m_recentSampleOnly || dateSample) {
            QStringList ids;
            for (const auto &header : merged) ids.append(header.messageId);
            tab["sample"] = ids;
        } else tab.remove("sample");
        m_readerTabs->setTabData(m_activeReaderTab, tab);
    }
    const auto total = merged.size();
    merged = eligibleHeaders(group, merged);
    const auto killedCount = total - merged.size();
    m_recentSampleOnly = false;
    if (displayGroup && !headers.isEmpty()) settings.setValue(recentPromptKey, false);
    refreshGroupRow(group);
    const QVector<ArticleHeader> displayedHeaders = (!m_rememberBranches && displayGroup && m_viewFilter && m_viewFilter->currentIndex() == 1)
        ? [&] { QVector<ArticleHeader> unread; for (const auto &article : merged) if (!article.read) unread.append(article); return unread; }()
        : merged;
    renderHeaderList(group, displayedHeaders, [=, this, receivedCount = headers.size()](bool canceled) {
        if (canceled) { finishSubscriptionRefresh(); return; }
        if (cacheOnly) {
            m_activity->setRange(0, 0);
            setStatus(tr("Retrieving new headers for %1…").arg(group));
            return;
        }
        if (noNewNormal) setStatus(tr("No new articles in %1.").arg(group));
        else setStatus(tr("Retrieved %1 headers for %2.").arg(receivedCount).arg(group));
        m_activity->setRange(0, 1); m_activity->setValue(1);
        m_tasks->insertRow(m_tasks->rowCount());
        m_tasks->setItem(m_tasks->rowCount()-1, 0, new QTableWidgetItem(tr("Headers: %1").arg(group)));
        m_tasks->setItem(m_tasks->rowCount()-1, 1, new QTableWidgetItem(tr("Complete")));
        m_tasks->setItem(m_tasks->rowCount()-1, 2, new QTableWidgetItem(tr("%1 received · %2").arg(receivedCount).arg(m_articleCounts->text())));
        finishSubscriptionRefresh();
    }, {killedCount, merged.size() - displayedHeaders.size()});
}

QVector<ArticleHeader> MainWindow::eligibleHeaders(const QString &group, const QVector<ArticleHeader> &headers) const
{
    if (m_scoreRules.isEmpty()) return headers;
    QSet<QString> ignoredSubthreads;
    auto referencesContain = [](const QString &references, const QSet<QString> &ids) {
        const auto tokens = references.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        for (const auto &token : tokens) if (ids.contains(token)) return true;
        return false;
    };
    QVector<ArticleHeader> ruleVisible;
    ruleVisible.reserve(headers.size());
    // Collect branch roots before filtering. Headers are displayed newest-first,
    // so a descendant can arrive before the article whose rule hides its branch.
    for (const auto &candidate : headers) {
        const auto result = evaluateArticleRules(candidate, group, candidate.fields, {}, m_scoreRules);
        if (result.ignoreSubthread && !candidate.messageId.isEmpty()) ignoredSubthreads.insert(candidate.messageId);
    }
    for (const auto &candidate : headers) {
        const auto result = evaluateArticleRules(candidate, group, candidate.fields, {}, m_scoreRules);
        const bool isIgnoredDescendant = !ignoredSubthreads.isEmpty() && referencesContain(candidate.references, ignoredSubthreads);
        if (result.killed || isIgnoredDescendant || result.ignoreSubthread) {
            continue;
        }
        ruleVisible.append(candidate);
    }
    return ruleVisible;
}

void MainWindow::renderHeaderList(const QString &group, const QVector<ArticleHeader> &candidates,
                                 std::function<void(bool)> onFinished, HiddenCounts hidden)
{
    const auto from = m_filterFrom;
    const auto through = m_filterThrough;
    QVector<ArticleHeader> displayedHeaders = candidates;
    if (from.isValid()) {
        displayedHeaders.removeIf([&](const ArticleHeader &header) {
            const QDate day = header.date.toLocalTime().date();
            return !day.isValid() || day < from || day > through;
        });
    }
    const bool threaded = m_threadArticles;
    QVector<ThreadNode> tree;
    if (threaded) {
        tree = buildThreadTree(displayedHeaders);
    } else {
        tree.reserve(displayedHeaders.size());
        for (const auto &article : displayedHeaders) tree.append(ThreadNode{article, {}});
    }
    QSettings settings;
    QVector<int> descendantCounts(tree.size(), 0);
    QVector<int> traversal;
    traversal.reserve(tree.size());
    for (int i = 0; i < tree.size(); ++i) if (tree.at(i).parent < 0) traversal.append(i);
    for (int pos = 0; pos < traversal.size(); ++pos)
        for (int child : tree.at(traversal.at(pos)).children) traversal.append(child);
    for (auto it = traversal.crbegin(); it != traversal.crend(); ++it) {
        const int parent = tree.at(*it).parent;
        if (parent >= 0) descendantCounts[parent] += 1 + descendantCounts[*it];
    }
    const bool dark = settings.value(QStringLiteral("appearance/darkMode"), false).toBool();
    const QString themeName = m_appliedTheme;
    const auto themeColor = [&](const QString &name, const QColor &fallback) {
        const auto value = settings.value(QStringLiteral("appearance/themes/%1/%2/%3").arg(themeName, dark ? QStringLiteral("dark") : QStringLiteral("light"), name));
        const QColor color = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
        return themeName != QStringLiteral("Default") && color.isValid() ? color : fallback;
    };
    const QColor unreadColor = themeColor(QStringLiteral("bodyText"), dark ? QColor(QStringLiteral("#e5f1ff")) : QColor(QStringLiteral("#124f8d")));
    const QColor readColor = unreadColor.darker(dark ? 145 : 125);
    const QColor branchColor = themeColor(QStringLiteral("headerEmail"), dark ? QColor(QStringLiteral("#91b8dc")) : QColor(QStringLiteral("#356f9f")));
    const QColor countColor = themeColor(QStringLiteral("headerText"), dark ? QColor(QStringLiteral("#c3e88d")) : QColor(QStringLiteral("#176b35")));
    struct PendingRows {
        QList<QTreeWidgetItem *> roots;
        QVector<QTreeWidgetItem *> items;
        int next = 0;
        ~PendingRows() { qDeleteAll(roots); }
    };
    auto pending = std::make_shared<PendingRows>();
    pending->items.resize(tree.size());
    const auto generation = ++m_articleRenderGeneration;
    const auto scope = serverSettingKey(QString());
    auto addNode = [this, pending, tree, group, descendantCounts, unreadColor, readColor, branchColor, countColor](int index) {
        const auto &node = tree.at(index); const auto &a = node.article;
        const bool isRoot = node.parent < 0;
        auto *parentItem = isRoot ? nullptr : pending->items.at(node.parent);
        auto *item = isRoot ? new ArticleTreeItem() : new ArticleTreeItem(parentItem);
        if (isRoot) pending->roots.append(item);
        pending->items[index] = item;
        QString flagText;
        if (parentItem) {
            flagText = parentItem->data(0, Qt::UserRole + 3).toString();
            if (parentItem->parent()) flagText += parentItem->data(0, Qt::UserRole + 4).toBool() ? QLatin1Char('1') : QLatin1Char('0');
        }
        item->setData(0, Qt::UserRole, index); item->setData(0, Qt::UserRole + 2, node.depth);
        item->setData(0, Qt::UserRole + 5, false);
        item->setData(0, Qt::UserRole + 6, node.parent);
        item->setData(0, Qt::UserRole + 11, pending->next);
        item->setData(0, Qt::UserRole + 3, flagText);
        bool lastChild = false;
        if (node.parent >= 0 && !tree.at(node.parent).children.isEmpty()) lastChild = tree.at(node.parent).children.constLast() == index;
        item->setData(0, Qt::UserRole + 4, lastChild);
        item->setText(0, a.subject);
        item->setData(0, Qt::UserRole + 10, a.date.isValid() ? a.date.toMSecsSinceEpoch() : 0);
        const int replies = descendantCounts.at(index);
        item->setData(0, Qt::UserRole + 1, replies);
        // Row backgrounds are painted by ThreadTreeDelegate. Do not store a
        // per-cell brush here: Qt styles can let that brush override the
        // delegate palette differently on macOS and Windows.
        for (int column = 0; column < m_articles->columnCount(); ++column) item->setBackground(column, QBrush());
        item->setText(2, QString::number(evaluateArticleRules(a, group, a.fields, {}, m_scoreRules).score)); item->setText(3, a.author); item->setText(4, QString::number(a.lines)); item->setText(5, a.date.toLocalTime().toString(QStringLiteral("yy/MM/dd HH:mm")));
        item->setTextAlignment(1, Qt::AlignCenter); item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter); item->setTextAlignment(4, Qt::AlignRight | Qt::AlignVCenter);
        // Native macOS styles can retain a dark Text role for columns with
        // no foreground brush. Apply the theme to metadata as well as Subject.
        for (int column = 0; column < m_articles->columnCount(); ++column)
            item->setForeground(column, a.read ? readColor : unreadColor);
        item->setForeground(1, a.read ? readColor : branchColor); item->setForeground(2, a.read ? readColor : branchColor);
        if (isRoot) {
            item->setText(1, replies > 0 ? QString::number(replies + 1) : (a.read ? QStringLiteral("○") : QStringLiteral("●")));
            item->setForeground(1, replies > 0 ? countColor : (a.read ? readColor : unreadColor));
        }
        if (isRoot) {
            auto font = item->font(0);
            // Read roots must look read just like replies. Thread structure is
            // conveyed by indentation/connectors and the reply count, not by
            // keeping a read subject bold forever.
            font.setBold(!a.read);
            item->setFont(0, font);
        }
    };
    auto *pump = new QTimer(this);
    pump->setInterval(0);
    connect(pump, &QTimer::timeout, this, [this, pump, pending, addNode, traversal, displayedHeaders, generation, scope, group,
                                         candidates, from, through, threaded, onFinished, readColor, branchColor, hidden] {
        if (generation != m_articleRenderGeneration || scope != serverSettingKey(QString()) || group != m_currentGroup) {
            pump->stop(); pump->deleteLater();
            if (onFinished && scope == serverSettingKey(QString())) onFinished(true);
            return;
        }
        if (threaded != m_threadArticles || from != m_filterFrom || through != m_filterThrough) {
            pump->stop(); pump->deleteLater();
            renderHeaderList(group, candidates, onFinished, hidden);
            return;
        }
        QElapsedTimer budget; budget.start();
        int rows = 0;
        while (pending->next < traversal.size() && rows++ < 128 && budget.elapsed() < 5) {
            addNode(traversal.at(pending->next++));
        }
        if (pending->next < traversal.size()) return;
        pump->stop(); pump->deleteLater();
        // Build off-screen, then swap once. Never expose an empty or partially
        // rebuilt article list, and never process nested input while mutating it.
        const bool sameGroup = m_displayedGroup == group;
        const int scroll = m_articles->verticalScrollBar()->value();
        QString selectedId, pendingId;
        QSet<qint64> readDuringRefresh;
        if (sameGroup) {
            if (auto *selected = m_articles->currentItem()) selectedId = m_currentHeaders.value(selected->data(0, Qt::UserRole).toInt()).messageId;
            if (m_pendingArticleRow >= 0) pendingId = m_currentHeaders.value(m_pendingArticleRow).messageId;
            for (const auto &header : m_currentHeaders) if (header.read) readDuringRefresh.insert(header.number);
        }
        m_articles->setUpdatesEnabled(false);
        QSignalBlocker blockedSignals(m_articles);
        m_articles->clear();
        m_currentHeaders = displayedHeaders;
        m_displayedGroup = group;
        m_pendingArticleRow = -1;
        QTreeWidgetItem *selected = nullptr;
        for (int index = 0; index < pending->items.size(); ++index) {
            auto *item = pending->items.at(index);
            auto &header = m_currentHeaders[index];
            if (header.number > 0 && readDuringRefresh.contains(header.number)) {
                header.read = true;
                for (int column = 0; column < m_articles->columnCount(); ++column)
                    if (column != 1) item->setForeground(column, readColor);
                if (!item->parent() && item->childCount() == 0) { item->setText(1, QStringLiteral("✉")); item->setForeground(1, readColor); }
            }
            if (!pendingId.isEmpty() && header.messageId == pendingId) m_pendingArticleRow = index;
            if (!selectedId.isEmpty() && header.messageId == selectedId) selected = item;
            item->setExpanded(false);
            item->setChildIndicatorPolicy(item->childCount() > 0 ? QTreeWidgetItem::ShowIndicator : QTreeWidgetItem::DontShowIndicator);
        }
        m_articles->addTopLevelItems(pending->roots);
        pending->roots.clear(); // The widget now owns these items.
        int stripe = 0;
        std::function<void(QTreeWidgetItem *)> renumber = [&](QTreeWidgetItem *item) {
            item->setData(0, Qt::UserRole + 11, stripe++);
            for (int child = 0; child < item->childCount(); ++child) renumber(item->child(child));
        };
        for (int root = 0; root < m_articles->topLevelItemCount(); ++root) renumber(m_articles->topLevelItem(root));
        restoreBranches();
        m_listHidden = hidden;
        m_listHidden.filters += candidates.size() - displayedHeaders.size();
        applyFilter();
        if (selected) {
            if (m_rememberBranches)
                for (auto *p = selected->parent(); p; p = p->parent())
                    if (!p->isExpanded()) selected = p;
            m_articles->setCurrentItem(selected);
        }
        if (sameGroup) m_articles->verticalScrollBar()->setValue(scroll);
        m_articles->setEnabled(true);
        m_articles->setUpdatesEnabled(true);
        m_unfilteredHeaders = candidates;
        if (!readDuringRefresh.isEmpty()) {
            for (auto &header : m_unfilteredHeaders)
                if (header.number > 0 && readDuringRefresh.contains(header.number)) header.read = true;
        }
        if (from.isValid() && !m_currentArticle.header.messageId.isEmpty()) {
            const auto isOpen = [this](const ArticleHeader &header) { return header.messageId == m_currentArticle.header.messageId; };
            if (std::any_of(candidates.cbegin(), candidates.cend(), isOpen) &&
                std::none_of(displayedHeaders.cbegin(), displayedHeaders.cend(), isOpen)) {
                m_currentArticle = {};
                renderArticle();
            }
        }
        m_filterRenderGeneration = generation;
        if (onFinished) onFinished(false);
        if (m_filterFrom.isValid() && candidates.isEmpty())
            setStatus(tr("No articles available to filter in %1. Check the group’s downloaded headers and view filters.").arg(group));
        else if (m_filterFrom.isValid())
            setStatus(tr("Posting date %1 through %2: %3 of %4 articles match.")
                .arg(m_filterFrom.toString(Qt::ISODate), m_filterThrough.toString(Qt::ISODate))
                .arg(displayedHeaders.size()).arg(candidates.size()));
        else if (!onFinished) setStatus(tr("Date filter cleared. %1 articles in the list.").arg(candidates.size()));
    });
    pump->start();
}

void MainWindow::selectArticle(QTreeWidgetItem *item, int column)
{
    if (!item || m_displayedGroup != m_currentGroup) return;
    // The Subject column always selects/loads the article.  Expansion belongs
    // to the dedicated Thread column/native tree indicator so a root article
    // with replies can still be opened reliably.
    if (item->childCount() > 0 && column == 1) {
        const bool shouldExpand = !item->isExpanded();
        qCInfo(scoutUiLog) << "Thread column toggled" << item->text(0)
                           << "children" << item->childCount()
                           << "expand" << shouldExpand;
        changeBranch(item, shouldExpand);
        return;
    }
    const int row = item->data(0, Qt::UserRole).toInt();
    if (row < 0 || row >= m_currentHeaders.size()) return;
    m_pendingArticleRow = row;
    const auto &header = m_currentHeaders.at(row);
    Article cached;
    const bool connected = m_client->isConnected() || m_client->isConnecting();
    if (m_database->cachedBody(databaseGroup(m_currentGroup), header, &cached)) {
        if (connected && cached.rawHeaders.isEmpty() && header.number > 0) {
            setStatus(tr("Refreshing full headers for article %1…").arg(header.number));
            m_client->getArticle(m_currentGroup, header.number);
            return;
        }
        cached.header.fields = normalizedArticleFields(cached.rawHeaders);
        m_currentArticle = cached;
        m_openedSourceGroup = m_currentGroup;
        m_pendingArticleRow = -1;
        renderArticle();
        markArticleRead(row);
        return;
    }
    if (!connected) {
        m_currentArticle = {};
        renderArticle();
        m_articleMeta->setText(header.subject);
        m_reader->setPlainText(tr("Available when online"));
        if (!m_client->connectionFactory()) {
            setStatus(tr("Available when online"));
            return;
        }
    }
    setStatus(tr("Retrieving article %1…").arg(header.number));
    m_client->getArticle(m_currentGroup, header.number);
}

void MainWindow::prepareOffline(const QString &group, qint64 threadArticle)
{
    if (group.isEmpty()) return;
    if (auto *running = findChild<QProgressDialog *>("offlineProgress")) {
        running->show();
        running->raise();
        return;
    }
    const QString scoped = databaseGroup(group);
    const auto headers = m_database->headers(scoped);
    QSet<qint64> members;
    if (threadArticle >= 0) {
        const auto tree = buildThreadTree(headers);
        for (int i = 0; i < tree.size(); ++i) {
            if (tree[i].article.number != threadArticle) continue;
            int root = i;
            while (tree[root].parent >= 0) root = tree[root].parent;
            QVector<int> pending{root};
            while (!pending.isEmpty()) {
                const auto &node = tree.at(pending.takeLast());
                members.insert(node.article.number);
                pending += node.children;
            }
            break;
        }
    }
    struct Batch {
        QVector<ArticleHeader> missing;
        int cached = 0, skipped = 0, failed = 0, next = 0;
        bool done = false;
    };
    auto batch = std::make_shared<Batch>();
    const auto cached = m_database->cachedBodyNumbers(scoped);
    static const QRegularExpression binarySubject(QStringLiteral(
        R"((?:\byEnc\b.*(?:\(\d+/\d+\)|\[\d+/\d+\])|\byEnc\s*$|\buuencoded\b))"), QRegularExpression::CaseInsensitiveOption);
    for (const auto &h : eligibleHeaders(group, headers)) {
        if (threadArticle < 0 ? h.read : !members.contains(h.number)) continue;
        if (binarySubject.match(h.subject).hasMatch()) { ++batch->skipped; continue; }
        if (cached.contains(h.number)) ++batch->cached;
        else batch->missing.append(h);
    }
    const auto summary = [this, batch, group](const QString &state) {
        return tr("%1 — %2 · %3 cached, %4 binaries skipped, %5 unavailable")
            .arg(state, group).arg(batch->cached).arg(batch->skipped).arg(batch->failed);
    };
    if (batch->missing.isEmpty()) {
        setStatus(summary(batch->cached ? tr("Ready offline") : tr("No eligible articles")));
        return;
    }
    const auto connector = m_client->connectionFactory();
    auto *progress = new QProgressDialog(tr("Connecting to prepare %1…").arg(group), tr("Cancel"), 0,
                                         batch->missing.size(), this);
    progress->setObjectName("offlineProgress");
    progress->setWindowTitle(tr("Make Available Offline"));
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->show();
    auto *client = new NntpClient(progress);
    const int task = m_tasks->rowCount();
    m_tasks->insertRow(task);
    m_tasks->setItem(task, 0, new QTableWidgetItem(tr("Offline reading")));
    m_tasks->setItem(task, 1, new QTableWidgetItem(tr("Downloading")));
    m_tasks->setItem(task, 2, new QTableWidgetItem(group));
    const auto finish = [this, batch, client, progress, summary, task](const QString &state) {
        if (batch->done) return;
        batch->done = true;
        client->disconnect(progress);
        client->disconnectFromServer();
        const auto message = summary(state);
        m_tasks->item(task, 1)->setText(state);
        m_tasks->item(task, 2)->setText(message);
        setStatus(message);
        progress->hide();
        progress->deleteLater();
    };
    const auto next = [this, client, progress, batch, group, finish] {
        if (batch->done) return;
        progress->setValue(batch->next);
        if (batch->next == batch->missing.size()) {
            finish(batch->failed ? tr("Incomplete") : batch->cached ? tr("Ready offline") : tr("No eligible articles"));
            return;
        }
        progress->setLabelText(tr("%1 · Article %2 of %3").arg(group).arg(batch->next + 1).arg(batch->missing.size()));
        const auto &header = batch->missing.at(batch->next);
        if (isValidMessageId(header.messageId)) client->getArticleByMessageId(group, header.messageId);
        else client->getArticle(group, header.number);
    };
    connect(progress, &QProgressDialog::canceled, progress, [this, finish] { finish(tr("Canceled")); });
    connect(client, &NntpClient::connected, progress, next, Qt::SingleShotConnection);
    connect(client, &NntpClient::articleReceived, progress, [this, batch, scoped, next](const Article &a) {
        if (batch->done || batch->next >= batch->missing.size()) return;
        const auto &expected = batch->missing.at(batch->next++);
        const QByteArray raw = a.rawHeaders.join("\n").toUtf8();
        const auto type = mimeBaseType(mimeHeader(raw, "Content-Type")).toLower();
        const auto disposition = mimeHeader(raw, "Content-Disposition").toLower();
        if (a.header.messageId != expected.messageId && !expected.messageId.isEmpty()) ++batch->failed;
        else if ((!type.isEmpty() && !type.startsWith("text/") && !type.startsWith("multipart/") && type != "message/rfc822")
                 || disposition.startsWith("attachment") || decodeArticleAttachment(a.body, expected.subject).has_value()
                 || (type.startsWith("multipart/") && a.body.toLower().contains("\ncontent-disposition: attachment"))) ++batch->skipped;
        else if (m_database->saveOfflineArticle(scoped, expected, a)) ++batch->cached;
        else ++batch->failed;
        next();
    });
    connect(client, &NntpClient::errorOccurred, progress, [this, batch, finish, next](const QString &error) {
        if (batch->done) return;
        if (error.startsWith("430") || error.startsWith("423")) {
            ++batch->failed;
            ++batch->next;
            next();
        } else finish(tr("Download stopped: %1").arg(error));
    });
    if (connector) connector(*client);
    else {
        SettingsDialog connection(this);
        if (connection.host().isEmpty()) { finish(tr("Configure the server to download articles")); return; }
        const auto proxy = connection.proxyType() == "http" ? QNetworkProxy::HttpProxy :
                           connection.proxyType() == "socks5" ? QNetworkProxy::Socks5Proxy : QNetworkProxy::NoProxy;
        client->connectToServer(connection.host(), connection.port(), connection.username(), connection.password(),
                                connection.tls(), proxy, connection.proxyHost(), connection.proxyPort());
    }
}

void MainWindow::updateThreadMarker(QTreeWidgetItem *item)
{
    if (!item) return;
    if (m_rememberBranches || item->data(0, unreadInsideRole).isValid()) {
        const auto subject = m_currentHeaders.value(item->data(0, Qt::UserRole).toInt()).subject;
        const int inside = item->data(0, unreadInsideRole).toInt();
        item->setText(0, m_rememberBranches && !item->isExpanded() && item->data(0, foldedRole).toBool()
                          ? tr("%1  ·  %2 unread inside").arg(subject).arg(inside) : subject);
    }
    const int descendants = item->data(0, Qt::UserRole + 1).toInt();
    QString marker;
    QColor color;
    const bool dark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
    const QString themeName = m_appliedTheme;
    auto themeColor = [&](const QString &name, const QColor &fallback) {
        const auto value = QSettings().value(QStringLiteral("appearance/themes/%1/%2/%3").arg(themeName, dark ? QStringLiteral("dark") : QStringLiteral("light"), name));
        const QColor parsed = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
        return themeName != QStringLiteral("Default") && parsed.isValid() ? parsed : fallback;
    };
    const QColor branchColor = themeColor(QStringLiteral("headerEmail"), dark ? QColor(QStringLiteral("#91b8dc")) : QColor(QStringLiteral("#356f9f")));
    if (item->parent()) {
        // Reply rows are articles, not sub-thread counters. Only the root
        // row displays the total thread count.
        marker.clear();
        color = branchColor;
    } else if (descendants > 0) {
        marker = QString::number(descendants + 1);
        color = themeColor(QStringLiteral("headerText"), dark ? QColor(QStringLiteral("#c3e88d")) : QColor(QStringLiteral("#176b35")));
    } else if (item->parent()) {
        marker.clear();
        color = branchColor;
    } else {
        const int row = item->data(0, Qt::UserRole).toInt();
        const bool read = row >= 0 && row < m_currentHeaders.size() && m_currentHeaders.at(row).read;
        marker = read ? QStringLiteral("○") : QStringLiteral("●");
        color = read ? (dark ? QColor(QStringLiteral("#a7b3bf")) : QColor(QStringLiteral("#6b7885"))) : (dark ? QColor(QStringLiteral("#e5f1ff")) : QColor(QStringLiteral("#124f8d")));
    }
    item->setText(1, marker); item->setForeground(1, color); item->setTextAlignment(1, Qt::AlignCenter);
}

void MainWindow::restoreBranches()
{
    if (!m_articles) return;
    QSignalBlocker block(m_articles);
    if (!m_rememberBranches && m_branchStates.isEmpty()) return;
    m_branchStates = m_rememberBranches ? m_settings.value(serverSettingKey("branches/" + m_displayedGroup)).toMap() : QVariantMap{};
    for (QTreeWidgetItemIterator it(m_articles); *it; ++it) {
        auto *item = *it;
        const auto &id = m_currentHeaders.value(item->data(0, Qt::UserRole).toInt()).messageId;
        item->setData(0, foldedRole, m_branchStates.contains(id) && !m_branchStates.value(id).toBool());
        if (item->childCount()) item->setExpanded(false);
    }
    if (m_rememberBranches) {
        for (int i = 0; i < m_articles->topLevelItemCount(); ++i) {
            auto *root = m_articles->topLevelItem(i);
            const auto &id = m_currentHeaders.value(root->data(0, Qt::UserRole).toInt()).messageId;
            if (root->childCount() && m_branchStates.value(id).toBool()) expandThreadFully(root);
        }
    }
}

void MainWindow::changeBranch(QTreeWidgetItem *item, bool open, bool whole)
{
    if (!item || !item->childCount()) return;
    QSignalBlocker block(m_articles);
    if (whole) while (item->parent()) item = item->parent();
    const auto id = m_currentHeaders.value(item->data(0, Qt::UserRole).toInt()).messageId;
    if (m_rememberBranches) {
        if (whole) {
            // Include branches currently omitted by the date or unread filter.
            const auto tree = buildThreadTree(m_database->headers(databaseGroup(m_displayedGroup)));
            QVector<int> pending;
            for (int i = 0; i < tree.size(); ++i) if (tree[i].article.messageId == id) pending << i;
            while (!pending.isEmpty()) {
                const auto &node = tree.at(pending.takeLast());
                m_branchStates.remove(node.article.messageId);
                pending += node.children;
            }
            QVector<QTreeWidgetItem *> visible{item};
            while (!visible.isEmpty()) {
                auto *node = visible.takeLast();
                node->setData(0, foldedRole, false);
                m_branchStates.remove(m_currentHeaders.value(node->data(0, Qt::UserRole).toInt()).messageId);
                updateThreadMarker(node);
                for (int i = 0; i < node->childCount(); ++i) visible << node->child(i);
            }
        }
        item->setData(0, foldedRole, !open);
        if (isValidMessageId(id)) {
            if (open && item->parent()) m_branchStates.remove(id);
            else m_branchStates[id] = open;
        }
        m_settings.setValue(serverSettingKey("branches/" + m_displayedGroup), m_branchStates);
    }
    item->setExpanded(open);
    if (open) expandThreadFully(item);
    updateThreadMarker(item);
}

void MainWindow::revealArticleRow(QTreeWidgetItem *item)
{
    QSignalBlocker block(m_articles);
    for (auto *parent = item->parent(); parent; parent = parent->parent()) {
        parent->setExpanded(true);
        updateThreadMarker(parent);
    }
    m_articles->setCurrentItem(item);
    m_articles->scrollToItem(item);
}

void MainWindow::expandThreadFully(QTreeWidgetItem *item)
{
    if (!item) return;
    item->setExpanded(true);
    for (int i = 0; i < item->childCount(); ++i) {
        auto *child = item->child(i);
        // A child must remain expandable while its descendants are opened.
        // Marking it DontShowIndicator first makes Qt treat the branch as a
        // leaf, which was the root-plus-one/two-row regression.
        if (child->childCount() > 0) child->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        if (m_rememberBranches && child->data(0, foldedRole).toBool()) {
            child->setExpanded(false);
            updateThreadMarker(child);
        } else expandThreadFully(child);
    }
    // Reassert the state after descendants have been processed. This keeps
    // the complete branch visible on Qt styles that recalculate expansion
    // when child-indicator policies change.
    item->setExpanded(true);
}

void MainWindow::handleArticle(const Article &article)
{
    if (m_binaryQueueActive && m_binaryQueueIndex < m_binaryHeaders.size() &&
        article.header.messageId == m_binaryHeaders.at(m_binaryQueueIndex).messageId) {
        const auto decoded = decodeArticleAttachment(article.body, m_binaryHeaders.at(m_binaryQueueIndex).subject);
        BinaryPart part = decoded.value_or(BinaryPart{});
        if (!decoded) part.error = tr("No encoded attachment found in this part.");
        if (!part.valid) {
            const qint64 failedNumber = m_binaryHeaders.at(m_binaryQueueIndex).number;
            if (m_binaryRetryCount < 2 && failedNumber > 0) {
                ++m_binaryRetryCount;
                qCWarning(scoutUiLog) << "Retrying corrupt binary part" << failedNumber << m_binaryRetryCount << part.error;
                setStatus(tr("Retrying corrupt binary part %1 (%2/2)…").arg(failedNumber).arg(m_binaryRetryCount));
                m_client->getArticle(m_binaryGroup, failedNumber);
                return;
            }
            m_binaryQueueActive = false;
            QMessageBox::warning(this, tr("Binary Part Failed"), tr("Article %1 could not be decoded after two retries:\n%2").arg(failedNumber).arg(part.error));
            setStatus(tr("Binary download failed."));
            return;
        }
        m_binaryRetryCount = 0;
        m_database->saveBody(article.header.messageId, article.body);
        m_binaryParts.append(part);
        ++m_binaryQueueIndex;
        requestNextBinaryPart();
        return;
    }
    if (!m_pendingMessageId.isEmpty()) {
        if (article.header.messageId != m_pendingMessageId) { m_database->saveBody(article.header.messageId, article.body); return; }
        finishDirectArticle(article);
        return;
    }
    if (m_displayedGroup != m_currentGroup || m_pendingArticleRow < 0 ||
        m_currentHeaders.value(m_pendingArticleRow).messageId != article.header.messageId) {
        // A late response may belong to a selection the user has left.
        m_database->saveBody(article.header.messageId, article.body);
        return;
    }
    Article loaded = article;
    loaded.header.fields = normalizedArticleFields(loaded.rawHeaders);
    if (m_pendingArticleRow >= 0 && m_pendingArticleRow < m_currentHeaders.size()) {
        // ARTICLE responses do not carry the group article number in the
        // source headers; restore it from the selected overview row so
        // multipart queues can exclude the part already in memory.
        loaded.header.number = m_currentHeaders.at(m_pendingArticleRow).number;
        loaded.header.read = m_currentHeaders.at(m_pendingArticleRow).read;
        // Keep the complete parsed header set attached to the visible row.
        // Context-menu killfile actions must be able to use arbitrary fields
        // from the fetched article, not only the overview columns.
        m_currentHeaders[m_pendingArticleRow].fields = loaded.header.fields;
    }
    m_openedSourceGroup = m_currentGroup;
    m_currentArticle = loaded; renderArticle();
    if (!loaded.header.messageId.isEmpty()) m_database->saveBody(loaded.header.messageId, loaded.body);
    if (loaded.header.number > 0) m_database->saveRawHeaders(databaseGroup(m_currentGroup), loaded.header.number, loaded.rawHeaders);
    if (m_pendingArticleRow >= 0) markArticleRead(m_pendingArticleRow);
    setStatus(m_database->routeArticle(serverScopeId(), m_currentGroup, loaded) ? tr("Article loaded.") : tr("Article loaded, but automatic filing failed."));
    m_activity->setRange(0, 1); m_activity->setValue(1);
    m_tasks->insertRow(m_tasks->rowCount()); m_tasks->setItem(m_tasks->rowCount()-1, 0, new QTableWidgetItem(tr("Article body"))); m_tasks->setItem(m_tasks->rowCount()-1, 1, new QTableWidgetItem(tr("Complete"))); m_tasks->setItem(m_tasks->rowCount()-1, 2, new QTableWidgetItem(loaded.header.subject));
}

void MainWindow::markArticleRead(int row)
{
    if (row < 0 || row >= m_currentHeaders.size() || m_currentHeaders[row].read) return;
    m_currentHeaders[row].read = true;
    const auto &article = m_currentHeaders[row];
    const bool syncCrossposts = QSettings().value(QStringLiteral("reading/synchronizeCrosspostReadState"), true).toBool();
    if (syncCrossposts && isValidMessageId(article.messageId))
        m_database->markMessageIdRead(article.messageId, true);
    else
        m_database->markArticleRead(databaseGroup(m_currentGroup), article.number, true);
    // A Message-ID can belong to several subscribed groups. Refresh every
    // visible group row so cross-post unread counts stay consistent even when
    // the other group has not been opened.
    if (syncCrossposts && isValidMessageId(article.messageId)) {
        const QString prefix = serverScopeId() + ':';
        for (const QString &name : m_database->groupsForMessage(article.messageId))
            if (name.startsWith(prefix)) refreshGroupRow(name.mid(prefix.size()));
    } else refreshGroupRow(m_currentGroup);
    std::function<void(QTreeWidgetItem *)> update = [&](QTreeWidgetItem *item) {
        if (item->data(0, Qt::UserRole).toInt() == row) {
            const bool dark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
            const bool themeDark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
            const QString themeName = m_appliedTheme;
            const QString mode = themeDark ? QStringLiteral("dark") : QStringLiteral("light");
            const QVariant value = QSettings().value(QStringLiteral("appearance/themes/%1/%2/bodyText").arg(themeName, mode));
            const QColor bodyText = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
            const QColor rowText = readArticleColor(bodyText, themeDark);
            for (int column = 0; column < m_articles->columnCount(); ++column) item->setForeground(column, rowText);
            auto font = item->font(0);
            font.setBold(false);
            item->setFont(0, font);
            if (m_rememberBranches && item->data(0, eligibleUnreadRole).toBool()) {
                item->setData(0, eligibleUnreadRole, false);
                for (auto *p = item->parent(); p; p = p->parent()) {
                    p->setData(0, unreadInsideRole, qMax(0, p->data(0, unreadInsideRole).toInt() - 1));
                    updateThreadMarker(p);
                }
            }
            updateThreadMarker(item);
            return;
        }
        for (int child = 0; child < item->childCount(); ++child) update(item->child(child));
    };
    for (int i = 0; i < m_articles->topLevelItemCount(); ++i) update(m_articles->topLevelItem(i));
    // Keep the current rows visible while reading so the article simply turns
    // gray and the group count decreases. Do not switch to All articles here:
    // that used to reveal the entire cached backlog after opening one item.
    // Selecting the group again reconstructs the unread-only view.
}

void MainWindow::nextUnreadArticle()
{
    if (!m_articles || m_displayedGroup != m_currentGroup) return;
    QTreeWidgetItem *current = m_articles->currentItem();
    if (m_rememberBranches) {
        QVector<QTreeWidgetItem *> rows;
        for (QTreeWidgetItemIterator it(m_articles); *it; ++it) rows << *it;
        const int start = rows.indexOf(current);
        QTreeWidgetItem *ordinary = nullptr, *folded = nullptr;
        for (int n = 1; n <= rows.size(); ++n) {
            auto *item = rows.at((start + n) % rows.size());
            if (!item->data(0, eligibleUnreadRole).toBool()) continue;
            bool hidden = false, behindFold = false;
            for (auto *p = item->parent(); p; p = p->parent()) {
                hidden |= !p->isExpanded();
                behindFold |= !p->isExpanded() && p->data(0, foldedRole).toBool();
            }
            if (!hidden) { revealArticleRow(item); selectArticle(item, 0); return; }
            if (behindFold && !folded) folded = item;
            if (!behindFold && !ordinary) ordinary = item;
        }
        if (!ordinary && !folded) { setStatus(tr("No unread articles in this group.")); return; }
        if (!ordinary && QMessageBox::question(this, tr("Next Unread"),
                tr("The remaining unread replies are inside collapsed branches. Reveal the next reply?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        auto *item = ordinary ? ordinary : folded;
        revealArticleRow(item);
        selectArticle(item, 0);
        return;
    }
    bool afterCurrent = current == nullptr;
    QTreeWidgetItemIterator it(m_articles);
    for (; *it; ++it) {
        auto *item = *it;
        if (!afterCurrent) {
            if (item == current) afterCurrent = true;
            continue;
        }
        const int row = item->data(0, Qt::UserRole).toInt();
        if (row >= 0 && row < m_currentHeaders.size() && !m_currentHeaders.at(row).read && !item->isHidden()) {
            m_articles->setCurrentItem(item);
            m_articles->scrollToItem(item, QAbstractItemView::PositionAtCenter);
            selectArticle(item, 0);
            return;
        }
    }
    // If the current row was near the end, wrap to the first unread row.
    for (QTreeWidgetItemIterator restart(m_articles); *restart; ++restart) {
        auto *item = *restart;
        const int row = item->data(0, Qt::UserRole).toInt();
        if (row >= 0 && row < m_currentHeaders.size() && !m_currentHeaders.at(row).read && !item->isHidden()) {
            m_articles->setCurrentItem(item);
            m_articles->scrollToItem(item, QAbstractItemView::PositionAtCenter);
            selectArticle(item, 0);
            return;
        }
    }
    setStatus(tr("No unread articles in this group."));
}

void MainWindow::ignoreSelectedSubthread()
{
    if (!m_articles || m_displayedGroup != m_currentGroup) return;
    auto *item = m_articles->currentItem();
    if (!item) return;
    const int row = item->data(0, Qt::UserRole).toInt();
    if (row < 0 || row >= m_currentHeaders.size()) return;
    const auto messageId = m_currentHeaders.at(row).messageId;
    if (messageId.isEmpty()) return;
    ScoreRule rule;
    rule.field = ScoreRule::MessageId;
    rule.pattern = messageId;
    rule.matchMode = ScoreRule::Exact;
    rule.action = ScoreRule::IgnoreSubthread;
    m_scoreRules.append(rule);
    persistScoreRules();
    setStatus(tr("Subthread ignore rule added; it will apply on the next refresh."));
}

void MainWindow::pageArticleDown()
{
    if (!m_reader || m_displayedGroup != m_currentGroup) return;
    auto *bar = m_reader->verticalScrollBar();
    if (!bar) return;
    if (bar->value() >= bar->maximum()) {
        nextUnreadArticle();
        return;
    }
    bar->setValue(qMin(bar->maximum(), bar->value() + qMax(1, bar->pageStep())));
}

void MainWindow::pageArticleUp()
{
    if (!m_reader || m_displayedGroup != m_currentGroup) return;
    auto *bar = m_reader->verticalScrollBar();
    if (!bar) return;
    bar->setValue(qMax(0, bar->value() - qMax(1, bar->pageStep())));
}

void MainWindow::showError(const QString &message)
{
    if (!m_pendingMessageId.isEmpty()) {
        const auto id = m_pendingMessageId;
        m_pendingMessageId.clear();
        m_pendingDirectGroup.clear();
        m_activity->setRange(0, 1); m_activity->setValue(0);
        setStatus(tr("Article unavailable: %1").arg(id));
        QMessageBox::information(this, tr("Article Unavailable"), tr("The requested article is not available on this news server.\n\nMessage-ID: %1\n\n%2").arg(id, message));
        return;
    }
    if (m_binaryQueueActive) {
        qCWarning(scoutUiLog) << "Binary download aborted" << message;
        m_binaryQueueActive = false;
        m_binaryHeaders.clear();
        m_binaryParts.clear();
        m_binaryQueueIndex = 0;
        m_binaryRetryCount = 0;
        setStatus(tr("Binary download failed: %1").arg(message));
        return;
    }
    if (m_refreshingSubscriptions && m_headerRefreshIndex < m_headerRefreshQueue.size()) {
        const auto failedGroup = m_headerRefreshQueue.at(m_headerRefreshIndex++);
        qCWarning(scoutUiLog) << "Skipping subscribed group after refresh error" << failedGroup << message;
        m_activity->setValue(m_headerRefreshIndex);
        QTimer::singleShot(0, this, &MainWindow::requestNextSubscribedHeader);
        return;
    }
    m_refreshingSubscriptions = false; m_headerRefreshQueue.clear(); m_activity->setRange(0, 1); m_activity->setValue(0); setStatus(tr("Error: %1").arg(message));
}
void MainWindow::setStatus(const QString &message) { m_status->setText(message); }

QString MainWindow::groupLabel(const QString &group) const
{
    const bool isNew = !isSubscribed(group)
        && QSettings().value(serverSettingKey(QStringLiteral("newGroup/%1").arg(group)), false).toBool();
    return isNew ? group + QStringLiteral(" *") : group;
}

QString MainWindow::profileSettingKey(const QString &key) const
{
    const auto profile = m_settings.value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString();
    return QStringLiteral("profiles/%1/%2").arg(profile, key);
}

QString MainWindow::serverScopeId() const
{
    return scopeForProfile(m_settings.value("activeProfile", "Default").toString());
}

QString MainWindow::scopeForProfile(const QString &profile) const
{
    const auto &settings = m_settings;
    const auto prefix = QStringLiteral("profiles/%1/").arg(profile);
    const auto host = settings.value(prefix + QStringLiteral("server/host"), settings.value(QStringLiteral("server/host"))).toString().trimmed().toLower();
    const auto port = settings.value(prefix + QStringLiteral("server/port"), settings.value(QStringLiteral("server/port"), 563)).toInt();
    const auto tls = settings.value(prefix + QStringLiteral("server/tls"), settings.value(QStringLiteral("server/tls"), true)).toBool();
    const auto user = settings.value(prefix + QStringLiteral("server/username"), settings.value(QStringLiteral("server/username"))).toString().trimmed();
    // Profiles are independent workspaces. Include the profile name so two
    // profiles pointed at the same NNTP endpoint cannot share read state or
    // article-number caches accidentally.
    const auto identity = QStringLiteral("%1|%2|%3|%4|%5").arg(profile).arg(host).arg(port).arg(tls ? QStringLiteral("tls") : QStringLiteral("plain")).arg(user);
    return QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex().left(20));
}

QString MainWindow::databaseGroup(const QString &group) const
{
    // NNTP article numbers are meaningful only within one endpoint/group.
    // Keep the visible group name unchanged while isolating cached rows using
    // the same profile/server scope as subscriptions and high-water marks.
    return QStringLiteral("%1:%2").arg(serverScopeId(), group);
}

QString MainWindow::serverSettingKey(const QString &key) const
{
    return profileSettingKey(QStringLiteral("servers/%1/%2").arg(serverScopeId(), key));
}

bool MainWindow::isSubscribed(const QString &group) const
{
    QSettings settings;
    const auto scopedKey = serverSettingKey(QStringLiteral("subscriptions/%1").arg(group));
    if (settings.contains(scopedKey)) return settings.value(scopedKey).toBool();
    return false;
}

void MainWindow::pruneSubscriptionsToDirectory()
{
    // LIST ACTIVE/LIST NEWSGROUPS can be incomplete, filtered, or temporarily
    // unavailable. A directory refresh must never delete a user's durable
    // subscriptions. Keep missing subscribed names visible until the server
    // presents them again.
    const auto subscriptions = subscribedGroups();
    if (subscriptions.isEmpty()) return;
    const QSet<QString> present(m_allGroups.cbegin(), m_allGroups.cend());
    for (const auto &name : subscriptions)
        if (!present.contains(name)) m_allGroups.append(name);
}

void MainWindow::toggleAllHeaders()
{
    m_showAllHeaders = !m_showAllHeaders;
    m_headerToggle->setChecked(m_showAllHeaders);
    renderArticle();
}

void MainWindow::renderArticle()
{
    m_saveOpenedAction->setEnabled(isValidMessageId(m_currentArticle.header.messageId));
    renderArticleInto(m_currentArticle, m_articleMeta, m_reader,m_articleFace);
    if (m_plugins) m_plugins->articleOpened();
    updateReaderTabTitle();
}

QString MainWindow::chooseSaveFolder(const QString &scope)
{
    bool ok = false;
    QStringList names = m_database->savedFolders(scope);
    if (names.isEmpty()) names << tr("Read Later");
    const QString name = QInputDialog::getItem(this, tr("Save Article"), tr("Choose a folder or enter a new name:"),
                                              names, 0, true, &ok).trimmed();
    return ok ? name : QString();
}

void MainWindow::saveOpenedArticle()
{
    const Article article = m_currentArticle;
    if (!isValidMessageId(article.header.messageId)) return;
    const QString scope = serverScopeId();
    const QString group = article.header.fields.value("newsgroups").section(',', 0, 0).trimmed();
    const QString source = group.isEmpty() ? m_openedSourceGroup : group;
    const QString folder = chooseSaveFolder(scope);
    if (folder.isEmpty()) return;
    if (!m_database->fileOpenedArticle(scope, folder, source, article)) {
        QMessageBox::warning(this, tr("Save Article"), tr("Scout could not save this article to the folder."));
        return;
    }
    refreshSavedFolders();
    setStatus(tr("Saved to %1.").arg(folder));
}

void MainWindow::refreshSavedFolders()
{
    const auto selected = m_savedFolders->currentItem() ? m_savedFolders->currentItem()->data(0,Qt::UserRole).toString() : QString();
    QSet<QString> expanded;
    for (QTreeWidgetItemIterator it(m_savedFolders); *it; ++it)
        if ((*it)->isExpanded()) expanded.insert((*it)->data(0, Qt::UserRole).toString());
    m_savedFolders->clear();
    const auto folders = m_database->folderTree(serverScopeId());
    QHash<QString, QTreeWidgetItem *> rows;
    const QString search = m_groupSearch->text().trimmed();
    QHash<QString,int> totals;
    for (auto it = folders.crbegin(); it != folders.crend(); ++it) {
        totals[it->path] += it->unread;
        totals[it->parent] += totals.value(it->path);
    }
    for (const auto &folder : folders) {
        auto *parent = rows.value(folder.parent, m_savedFolders->invisibleRootItem());
        auto *row = new QTreeWidgetItem(parent, {folder.name});
        rows.insert(folder.path, row);
        row->setData(1,Qt::UserRole,folder.unread);
        row->setText(1,QString::number(expanded.contains(folder.path) ? folder.unread : totals.value(folder.path)));
        row->setData(1,Qt::UserRole+1,totals.value(folder.path));
        row->setData(0, Qt::UserRole, folder.path);
        row->setExpanded(expanded.contains(folder.path));
        const bool match = folder.path.contains(search, Qt::CaseInsensitive);
        row->setHidden(!match);
        if (match && !search.isEmpty())
            for (auto *p = row->parent(); p; p = p->parent()) { p->setHidden(false); p->setExpanded(true); }
        row->setIcon(0, style()->standardIcon(QStyle::SP_DirClosedIcon));
        if (folder.path == selected) m_savedFolders->setCurrentItem(row);
    }
    m_savedFolders->sortItems(0, Qt::AscendingOrder);
    if (folders.isEmpty()) {
        auto *hint = new QTreeWidgetItem(m_savedFolders, {tr("Choose New Folder… from the heading")});
        hint->setFlags(Qt::NoItemFlags);
    }
}

void MainWindow::editFolderRouting(const QString &folder)
{
    const QString scope = serverScopeId();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Routing Rules — %1").arg(folder));
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(tr("File downloaded articles here when any rule matches."), &dialog));
    auto *list = new QTreeWidget(&dialog);
    list->setRootIsDecorated(false);
    list->setHeaderLabels({tr("Field"), tr("Contains")});
    layout->addWidget(list);
    auto *form = new QHBoxLayout;
    auto *field = new QComboBox(&dialog);
    field->addItem(tr("Subject"), "subject");
    field->addItem(tr("Author"), "author");
    field->addItem(tr("Source group"), "group");
    auto *pattern = new QLineEdit(&dialog);
    auto *add = new QPushButton(tr("Add rule"), &dialog);
    form->addWidget(field);
    form->addWidget(pattern);
    form->addWidget(add);
    layout->addLayout(form);
    auto refresh = [=, this] {
        list->clear();
        for (const auto &rule : m_database->folderRules(scope, folder)) {
            auto *item = new QTreeWidgetItem(list, {field->itemText(field->findData(rule.field)), rule.pattern});
            item->setData(0, Qt::UserRole, rule.id);
        }
    };
    refresh();
    connect(add, &QPushButton::clicked, &dialog, [&, this] {
        if (!m_database->addFolderRule(scope, folder, field->currentData().toString(), pattern->text())) {
            QMessageBox::warning(&dialog, tr("Routing Rules"), tr("Enter a unique, nonempty rule."));
            return;
        }
        pattern->clear();
        refresh();
    });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto *remove = buttons->addButton(tr("Remove rule"), QDialogButtonBox::ActionRole);
    connect(remove, &QPushButton::clicked, &dialog, [&, this] {
        auto *item = list->currentItem();
        if (item && m_database->removeFolderRule(scope, item->data(0, Qt::UserRole).toLongLong())) refresh();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

void MainWindow::importArchive(const QString &folder)
{
    const auto paths = QFileDialog::getOpenFileNames(this,tr("Import Articles"),{},
        tr("Message archives (*.mbox *.mbx *.eml *.nws);;All files (*)"));
    importArchiveFiles(folder,paths);
}

void MainWindow::importArchiveFiles(const QString &folder,const QStringList &paths)
{
    if (paths.isEmpty()) return;
    const auto scope = serverScopeId();
    const auto dbPath = m_database->path();
    int imported = 0, duplicates = 0, skipped = 0;
    QProgressDialog progress(tr("Importing articles…"),tr("Cancel"),0,0,this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setAutoClose(false);
    auto *worker = QThread::create([&] {
        Database db;
        if (!db.connectFile(dbPath,false)) { skipped = paths.size(); return; }
        auto save = [&](QByteArray &message) {
            if (message.isEmpty()) return;
            message.replace("\r\n","\n");
            const auto end = message.indexOf("\n\n");
            if (end < 1) { ++skipped; return; }
            Article a;
            a.rawHeaders = QString::fromUtf8(message.left(end)).split('\n');
            const auto fields = normalizedArticleFields(a.rawHeaders);
            auto &h = a.header;
            h.messageId = normalizeMessageId(fields.value("message-id"));
            if (!isValidMessageId(h.messageId)) { ++skipped; return; }
            h.subject = fields.value("subject");
            h.author = fields.value("from");
            h.references = fields.value("references");
            h.date = parseArticleDate(fields.value("date"));
            a.body = message.mid(end+2);
            h.bytes = a.body.size();
            h.lines = a.body.count('\n');
            if (db.hasFiledArticle(scope,folder,h.messageId)) { ++duplicates; return; }
            if (db.fileOpenedArticle(scope,folder,fields.value("newsgroups").section(',',0,0),a,true)) {
                ++imported;
            } else ++skipped;
        };
        for (const auto &path : paths) {
            if (QThread::currentThread()->isInterruptionRequested()) break;
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) { ++skipped; continue; }
            const bool mbox = f.peek(5) == "From ";
            QByteArray message;
            constexpr qsizetype limit = 64 * 1024 * 1024;
            bool oversized = false;
            bool lineStart = true;
            while (!f.atEnd() && !QThread::currentThread()->isInterruptionRequested()) {
                auto line = f.readLine(64*1024);
                if (line.isEmpty() && f.error()!=QFile::NoError) { ++skipped; oversized=true; break; }
                const bool start = lineStart;
                lineStart = line.endsWith('\n');
                if (mbox && start && line.startsWith("From ")) {
                    if (!oversized) save(message);
                    message.clear();
                    oversized=false;
                    continue;
                }
                if (oversized) continue;
                if (mbox && start && line.startsWith('>')) {
                    qsizetype n=1;
                    while (n<line.size() && line[n]=='>') ++n;
                    if (QByteArrayView(line).sliced(n).startsWith("From ")) line.remove(0,1);
                }
                if (message.size()+line.size()>limit) { ++skipped; oversized=true; message.clear(); }
                else message += line;
            }
            if (!oversized && !QThread::currentThread()->isInterruptionRequested()) save(message);
        }
    });
    QEventLoop loop;
    connect(worker,&QThread::finished,&loop,&QEventLoop::quit);
    connect(&progress,&QProgressDialog::canceled,worker,&QThread::requestInterruption);
    progress.show();
    worker->start();
    loop.exec();
    worker->wait();
    delete worker;
    progress.close();
    refreshSavedFolders();
    openSavedFolder(folder);
    setStatus(tr("Imported %1 articles, %2 duplicates, %3 unreadable or oversized messages.").arg(imported).arg(duplicates).arg(skipped));
}

void MainWindow::closeFolderReader()
{
    if (!m_folderPage) return;
    m_readingArea->setCurrentWidget(m_articleSplitter);
    m_readingArea->removeWidget(m_folderPage);
    m_folderPage->deleteLater();
    m_folderPage = nullptr;
    updateReaderShortcuts();
}

void MainWindow::openSavedFolder(const QString &folder)
{
    const QString scope = serverScopeId();
    closeFolderReader();
    auto *dialog = new QWidget;
    dialog->setObjectName("savedReader");
    m_folderPage = dialog;
    updateReaderShortcuts();
    m_readingArea->addWidget(dialog);
    m_readingArea->setCurrentWidget(dialog);


    auto *layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(0,0,0,0);
    auto *folderTitle = new QLabel(folder,dialog);
    folderTitle->setTextFormat(Qt::PlainText);
    layout->addWidget(folderTitle);
    auto *split = new QSplitter(Qt::Vertical, dialog);
    auto *list = new QTreeWidget(split);
    list->setHeaderLabels({tr("Subject"), tr("Author"), tr("Source Group")});
    list->setRootIsDecorated(false);
    list->setAlternatingRowColors(true);
    list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    list->setObjectName("articlesView");
    auto *pane = new QWidget(split);
    auto *bodyLayout = new QVBoxLayout(pane);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    pane->setObjectName("articlePane");
    auto *heading = new QLabel(pane);
    heading->setObjectName("articleMeta");
    heading->setTextFormat(Qt::PlainText);
    auto *linkStatus = dialogLinkStatus(dialog);
    auto *reader = new LinkPreviewBrowser(linkStatus, pane);
    reader->setOpenLinks(false);
    connect(reader,&QTextBrowser::anchorClicked,this,[this](const QUrl &url) {
        if (url.scheme()=="scout-messageid") openMessageId(QUrl::fromPercentEncoding(url.toEncoded().mid(QByteArrayLiteral("scout-messageid:").size())));
        else QDesktopServices::openUrl(url);
    });
    auto *header = new QHBoxLayout;
    header->addWidget(heading,1);
    auto *face = articleFaceLabel(header);
    bodyLayout->addLayout(header);
    addPgpVerification(reader, bodyLayout);
    bodyLayout->addWidget(reader);
    layout->addWidget(split);
    for (const auto &row : m_database->filedArticles(scope, folder)) {
        auto *item = new QTreeWidgetItem(list, {row.subject, row.author, row.group});
        item->setData(0, Qt::UserRole, row.id);
        auto font = item->font(0); font.setBold(!row.read); item->setFont(0,font);
    }
    connect(list, &QTreeWidget::currentItemChanged, dialog, [=, this](QTreeWidgetItem *item) {
        Article article;
        if (item && m_database->filedArticle(scope, item->data(0, Qt::UserRole).toLongLong(), &article)) {
            article.header.fields = normalizedArticleFields(article.rawHeaders);
            if (item->font(0).bold() && m_database->markFiledRead(scope,item->data(0,Qt::UserRole).toLongLong())) {
                auto font = item->font(0); font.setBold(false); item->setFont(0,font);
                refreshSavedFolders();
            }
        }
        renderArticleInto(article, heading, reader,face);
    });
    auto *commands = new QHBoxLayout;
    auto *feedback = new QLabel(dialog);
    for (bool move : {false, true}) {
        const QString title = move ? tr("Move to Folder…") : tr("Copy to Folder…");
        auto *button = new QPushButton(title, dialog);
        commands->addWidget(button);
        button->setEnabled(list->topLevelItemCount() > 0);
        connect(list, &QTreeWidget::currentItemChanged, button, [button](QTreeWidgetItem *item) { button->setEnabled(item != nullptr); });
        connect(button, &QPushButton::clicked, dialog, [=, this] {
            auto *item = list->currentItem();
            if (!item) return;
            QStringList destinations = m_database->savedFolders(scope);
            destinations.removeAll(folder);
            if (destinations.isEmpty()) {
                feedback->setText(tr("Create a destination folder first."));
                return;
            }
            bool ok = false;
            const QString to = QInputDialog::getItem(dialog, title, tr("Destination folder"), destinations, 0, false, &ok);
            if (!ok) return;
            if (!m_database->transferFiledArticle(scope, item->data(0, Qt::UserRole).toLongLong(), folder, to, move)) {
                feedback->setText(tr("Could not file the article. Check whether the destination already contains it."));
                return;
            }
            if (move) delete item;
            refreshSavedFolders();
            feedback->setText(move ? tr("Moved to %1.").arg(to) : tr("Copied to %1.").arg(to));
        });
    }
    commands->addStretch();
    layout->addLayout(commands);
    layout->addWidget(feedback);
    layout->addWidget(linkStatus);
    list->setCurrentItem(list->topLevelItem(0));

}

void MainWindow::renderArticleInto(const Article &article, QLabel *heading, QTextBrowser *reader, QLabel *face)
{
    if (face) {
        const auto value = article.rawHeaders.isEmpty() ? article.header.fields.value("x-face").toLatin1()
            : mimeHeader(article.rawHeaders.join("\r\n").toLatin1(),"X-Face");
        const auto image = decodeXFace(value);
        face->setPixmap(QPixmap::fromImage(image));
        face->setVisible(!image.isNull());
    }
    if (auto *button = reader->property("pgpVerifyButton").value<QToolButton *>()) {
        QByteArray signedBody;
        const QByteArray headers = article.rawHeaders.join("\r\n").toUtf8();
        const auto type = mimeBaseType(mimeHeader(headers, "Content-Type")).toLower();
        if (type.isEmpty() || type == "text/plain") {
            const auto decoded = decodeMimeTransfer(article.body, mimeHeader(headers, "Content-Transfer-Encoding"));
            if (OpenPgp::isClearSigned(decoded)) signedBody = decoded;
        }
        reader->setProperty("pgpSignedBody",signedBody);
        button->setVisible(!signedBody.isEmpty());
    }
    const bool dark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
    const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
    const QString themeName = m_appliedTheme;
    auto themeColor = [&](const QString &name, const QColor &fallback) {
        QSettings settings;
        // Default is a built-in theme, not a user-editable theme. Older
        // versions could accidentally write custom values below
        // appearance/themes/Default; ignore those stale values so selecting
        // Default always restores Scout's known-good palette.
        if (themeName == QStringLiteral("Default")) return fallback.name();
        const QString themedKey = QStringLiteral("appearance/themes/%1/%2/%3").arg(themeName, mode, name);
        const QString legacyKey = QStringLiteral("appearance/%1/%2").arg(mode, name);
        const QVariant value = settings.contains(themedKey) ? settings.value(themedKey) : settings.value(legacyKey);
        const QColor color = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
        return (color.isValid() ? color : fallback).name();
    };
    const QString textColor = themeColor(QStringLiteral("bodyText"), dark ? QColor(QStringLiteral("#e7edf3")) : QColor(QStringLiteral("#23313d")));
    const QString headerColor = themeColor(QStringLiteral("headerText"), dark ? QColor(QStringLiteral("#9fc1df")) : QColor(QStringLiteral("#36506a")));
    const QString headerLabelColor = themeColor(QStringLiteral("headerLabel"), dark ? QColor(QStringLiteral("#8ea8bd")) : QColor(QStringLiteral("#5a7183")));
    const QString headerValueColor = themeColor(QStringLiteral("headerValue"), dark ? QColor(QStringLiteral("#d6e3ee")) : QColor(QStringLiteral("#283c4b")));
    const QString headerEmailColor = themeColor(QStringLiteral("headerEmail"), dark ? QColor(QStringLiteral("#9fc8ec")) : QColor(QStringLiteral("#3d6f9b")));
    const QString hyperlinkColor = themeColor(QStringLiteral("hyperlink"), QColor(headerEmailColor));
    const QString bodyBackground = themeColor(QStringLiteral("bodyBackground"), dark ? QColor(QStringLiteral("#252b32")) : QColor(Qt::white));
    QStringList headerLines;
    if (m_showAllHeaders && !article.rawHeaders.isEmpty()) {
        // Unfold only the display copy. The raw source retained in Article is
        // never modified, while folded References/In-Reply-To values become a
        // single readable line whose individual IDs can be linked.
        for (const auto &raw : article.rawHeaders) {
            if ((raw.startsWith(QLatin1Char(' ')) || raw.startsWith(QLatin1Char('\t'))) && !headerLines.isEmpty()) headerLines.last() += QLatin1Char(' ') + raw.trimmed();
            else headerLines.append(raw);
        }
    } else if (m_showAllHeaders && !article.header.fields.isEmpty()) {
        // Cached bodies do not retain the original raw header block. Use the
        // normalized complete field map so the Headers toggle still expands
        // instead of appearing to do nothing after a restart.
        for (auto it = article.header.fields.cbegin(); it != article.header.fields.cend(); ++it)
            headerLines << it.key() + QStringLiteral(": ") + it.value();
    } else if (m_showAllHeaders && !article.header.subject.isEmpty()) {
        headerLines << QStringLiteral("Subject: ") + article.header.subject;
        headerLines << QStringLiteral("From: ") + article.header.author;
        headerLines << QStringLiteral("Date: ") + article.header.date.toString(Qt::RFC2822Date);
        headerLines << QStringLiteral("Message-ID: ") + article.header.messageId;
        headerLines << QStringLiteral("References: ") + article.header.references;
        headerLines << QStringLiteral("Bytes: ") + QString::number(article.header.bytes);
        headerLines << QStringLiteral("Lines: ") + QString::number(article.header.lines);
    } else if (!article.header.subject.isEmpty()) {
        headerLines << QStringLiteral("Subject: ") + article.header.subject;
        headerLines << QStringLiteral("From: ") + article.header.author;
        if (article.header.messageId.size()) headerLines << QStringLiteral("Message-ID: ") + article.header.messageId;
        if (article.header.references.size()) headerLines << QStringLiteral("References: ") + article.header.references;
        if (article.header.fields.contains(QStringLiteral("in-reply-to"))) headerLines << QStringLiteral("In-Reply-To: ") + article.header.fields.value(QStringLiteral("in-reply-to"));
    }
    if (heading) {
        if (article.header.subject.isEmpty()) {
            heading->setText(tr("Select an article to read"));
            heading->setToolTip({});
        } else {
            const QString fullMeta = QStringLiteral("%1  ·  %2  ·  %3").arg(article.header.subject, article.header.author, article.header.date.toString(QStringLiteral("yyyy-MM-dd HH:mm")));
            heading->setText(fullMeta.size() > 280 ? fullMeta.left(277) + QStringLiteral("…") : fullMeta);
            heading->setToolTip(fullMeta);
        }
    }
    const QSettings appearanceSettings;
    const QString fontFamily = appearanceSettings.value(QStringLiteral("appearance/themes/%1/fontFamily").arg(themeName), appearanceSettings.value(QStringLiteral("appearance/fontFamily"), QFontDatabase::systemFont(QFontDatabase::GeneralFont).family())).toString();
    const QString quoteFontFamily = appearanceSettings.value(QStringLiteral("appearance/themes/%1/quoteFontFamily").arg(themeName), appearanceSettings.value(QStringLiteral("appearance/quoteFontFamily"), QStringLiteral("Menlo"))).toString();
    const int fontSize = appearanceSettings.value(QStringLiteral("appearance/themes/%1/fontSize").arg(themeName), appearanceSettings.value(QStringLiteral("appearance/fontSize"), 12)).toInt();
    const int quoteFontSize = appearanceSettings.value(QStringLiteral("appearance/themes/%1/quoteFontSize").arg(themeName), appearanceSettings.value(QStringLiteral("appearance/quoteFontSize"), fontSize)).toInt();
    QString html = QStringLiteral("<html><body style=\"color:%1; background:%2; font-family:'%3','Apple Color Emoji','Segoe UI Emoji',sans-serif; font-size:%4px; margin:0; padding:0; max-width:100%%; overflow-wrap:anywhere; word-break:break-word;\">").arg(textColor, bodyBackground, fontFamily).arg(fontSize);
    if (!headerLines.isEmpty()) {
        html += QStringLiteral("<div style=\"background:transparent; color:%1; font-weight:600; padding:0; max-width:100%%; overflow-wrap:anywhere; word-break:break-word;\">").arg(headerColor);
        static const QRegularExpression addressPattern(QStringLiteral("^(.*?)(\\s*<[^>]+>)$"));
        for (const auto &line : headerLines) {
            const int colon = line.indexOf(QLatin1Char(':'));
            if (colon <= 0) {
                html += QStringLiteral("<div><span style=\"color:%1;\">%2</span></div>").arg(headerValueColor, line.toHtmlEscaped());
                continue;
            }
            const QString label = line.left(colon + 1).toHtmlEscaped();
            const QString value = line.mid(colon + 1).trimmed();
            QString valueHtml;
            const auto match = addressPattern.match(value);
            if (match.hasMatch() && (line.left(colon).compare(QStringLiteral("From"), Qt::CaseInsensitive) == 0
                                     || line.left(colon).compare(QStringLiteral("Reply-To"), Qt::CaseInsensitive) == 0)) {
                valueHtml = QStringLiteral("<span style=\"color:%1;\">%2</span><span style=\"color:%3;\">%4</span>")
                    .arg(headerValueColor, match.captured(1).toHtmlEscaped(), headerEmailColor, match.captured(2).toHtmlEscaped());
            } else {
                const auto fieldName = line.left(colon).trimmed();
                const bool messageIdField = fieldName.compare(QStringLiteral("Message-ID"), Qt::CaseInsensitive) == 0
                    || fieldName.compare(QStringLiteral("References"), Qt::CaseInsensitive) == 0
                    || fieldName.compare(QStringLiteral("In-Reply-To"), Qt::CaseInsensitive) == 0;
                const auto content = messageIdField ? linkifyMessageIds(value, hyperlinkColor) : value.toHtmlEscaped();
                valueHtml = QStringLiteral("<span style=\"color:%1;\">%2</span>").arg(headerValueColor, content);
            }
            html += QStringLiteral("<div><span style=\"color:%1; font-weight:600;\">%2</span> %3</div>")
                .arg(headerLabelColor, label, valueHtml);
        }
        html += QStringLiteral("</div><br><br>");
    }
    const auto attachment = decodeArticleAttachment(article.body, article.header.subject);
    // Keep malformed text examples readable. For a damaged binary payload
    // with non-text control bytes, show the decoder error instead of feeding
    // a potentially large block of encoded bytes to the rich-text renderer.
    if (attachment && (attachment->valid || std::any_of(article.body.cbegin(), article.body.cend(), [](char c) {
            const auto b = static_cast<unsigned char>(c);
            return b < 32 && b != '\t' && b != '\r' && b != '\n' && b != '\f';
        }))) {
        const auto details = attachment->valid
            ? tr("Encoded binary attachment: %1 (%2 bytes)").arg(attachment->filename.toHtmlEscaped()).arg(attachment->data.size())
            : attachment->error.toHtmlEscaped();
        html += QStringLiteral("<div style=\"margin:12px 0; padding:12px; border:1px solid #7891a8;\"><b>%1</b><br>%2<br><br>%3</div></body></html>").arg(tr("Binary attachment"), details, tr("Use Article → Save Decoded Binary… to save it.").toHtmlEscaped());
        reader->setHtml(html);
        return;
    }
    const MimeDisplay mimeDisplay = parseMimeDisplay(article);
    html += QStringLiteral("<div style=\"white-space:pre-wrap; overflow-wrap:anywhere; word-break:break-word; max-width:100%%; margin:0; padding:0; line-height:100%;\">");
    const QStringList defaults = dark ? QStringList{QStringLiteral("#8ab4f8"), QStringLiteral("#8acb9b"), QStringLiteral("#d0a6e8"), QStringLiteral("#f0c674")} : QStringList{QStringLiteral("#2868a6"), QStringLiteral("#347a4c"), QStringLiteral("#76529a"), QStringLiteral("#9a5d25")};
    QStringList quoteColors; for (int color = 0; color < defaults.size(); ++color) quoteColors << themeColor(QStringLiteral("quote%1").arg(color + 1), QColor(defaults.at(color)));
    const bool showKeys = appearanceSettings.value("reading/showPgpKeys", false).toBool();
    auto appendText = [&](const QByteArray &bytes) {
        const auto bodyLines = OpenPgp::displayText(readableBodyText(bytes), showKeys).split(QLatin1Char('\n'));
        for (int lineIndex = 0; lineIndex < bodyLines.size(); ++lineIndex) {
            const auto &line = bodyLines.at(lineIndex);
            int quoteDepth = 0; int position = 0;
            while (position < line.size()) {
                if (line.at(position) == QLatin1Char('>')) { ++quoteDepth; ++position; if (position < line.size() && line.at(position) == QLatin1Char(' ')) ++position; }
                else if (line.at(position).isSpace() && quoteDepth > 0) ++position;
                else break;
            }
            const QString displayLine = quoteDepth > 0 ? QStringLiteral("> ").repeated(quoteDepth) + line.mid(position) : line;
            const QString escaped = linkifyEscapedText(displayLine.toHtmlEscaped());
            if (quoteDepth > 0) html += QStringLiteral("<span style=\"color:%1; font-family:'%2'; font-size:%3px; line-height:100%;\">%4</span>").arg(quoteColors.at(qMin(quoteDepth - 1, quoteColors.size() - 1)), quoteFontFamily).arg(quoteFontSize).arg(escaped);
            else html += escaped;
            if (lineIndex + 1 < bodyLines.size()) html += QStringLiteral("<br>");
        }
    };
    if (mimeDisplay.parsed && !mimeDisplay.blocks.isEmpty()) {
        for (const auto &block : mimeDisplay.blocks) {
            if (block.image) html += QStringLiteral("<div style=\"margin:6px 0;\"><img src=\"data:%1;base64,%2\" style=\"max-width:100%; height:auto;\" /></div>").arg(block.mimeType.toHtmlEscaped(), QString::fromLatin1(block.data.toBase64()));
            else appendText(block.data);
        }
    } else {
        appendText(article.body);
    }
    html += QStringLiteral("</div></body></html>");
    reader->setHtml(html);
}

void MainWindow::applyTheme(bool dark)
{
    // Remove the old stylesheet before assigning palettes, otherwise Qt can
    // resolve the old theme back into child views during a mode switch.
    setStyleSheet(QString());
    QSettings().setValue(QStringLiteral("appearance/darkMode"), dark);
    QPalette palette;
    if (dark) {
        palette.setColor(QPalette::Window, QColor(QStringLiteral("#20252b"))); palette.setColor(QPalette::Base, QColor(QStringLiteral("#252b32"))); palette.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#2b323a"))); palette.setColor(QPalette::Text, QColor(QStringLiteral("#e7edf3"))); palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#e7edf3"))); palette.setColor(QPalette::Button, QColor(QStringLiteral("#303841"))); palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#e7edf3"))); palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#315d86"))); palette.setColor(QPalette::HighlightedText, Qt::white);
    } else {
        palette.setColor(QPalette::Window, QColor(QStringLiteral("#f2f4f7"))); palette.setColor(QPalette::Base, QColor(Qt::white)); palette.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#f5f7fa"))); palette.setColor(QPalette::Text, QColor(QStringLiteral("#23313d"))); palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#23313d"))); palette.setColor(QPalette::Button, QColor(QStringLiteral("#e8edf2"))); palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#23313d"))); palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#cfe3f7"))); palette.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#17232e")));
    }
    qApp->setPalette(palette);
    QString style = QStringLiteral("QMainWindow, QToolBar { background: %1; } QToolBar { border: 0; spacing: 2px; padding: 3px 5px; } QToolButton { min-width: 26px; min-height: 24px; padding: 2px 6px; } QHeaderView::section { padding: 4px 7px; font-weight: 600; color: %4; background: %5; border: 0; border-right: 1px solid %2; border-bottom: 2px solid %2; } QTreeWidget { border: 0; outline: 0; show-decoration-selected: 1; } QTreeWidget::item { border-bottom: 1px solid %7; padding: 2px 0; } QWidget#articleHeader { background: %6; min-height: 28px; } QFrame#articleHeaderRule { background:%2; border:0; } QFrame#headerButtonArea { background:%6; border:0; } QLabel#articleMeta { color: %3; font-weight: 600; } QToolButton#headerToggle { background:%6; color:%4; border:1px solid %2; border-radius:0; padding:3px 9px; } QToolButton#headerToggle:hover, QToolButton#headerToggle:focus { border-color:palette(highlight); } QToolButton#headerToggle:checked, QToolButton#headerToggle:pressed { background:palette(highlight); color:palette(highlighted-text); border-color:palette(highlight); } QStatusBar { background: %8; color: %9; } QStatusBar QLabel { color: %9; } QStatusBar::item { border: 0; } QSplitter::handle { background: %2; }").arg(dark ? QStringLiteral("#20252b") : QStringLiteral("#f2f4f7"), dark ? QStringLiteral("#3a444e") : QStringLiteral("#d7dee6"), dark ? QStringLiteral("#c4d6e8") : QStringLiteral("#46627b"), dark ? QStringLiteral("#d8e5f0") : QStringLiteral("#364858"), dark ? QStringLiteral("#303943") : QStringLiteral("#e5e9ee"), dark ? QStringLiteral("#303943") : QStringLiteral("#e5e9ee"), dark ? QStringLiteral("#414b55") : QStringLiteral("#d8dee5"), dark ? QStringLiteral("#303943") : QStringLiteral("#e3e8ee"), dark ? QStringLiteral("#d8e5f0") : QStringLiteral("#243444"));
    style += dark
        ? QStringLiteral(" QMenuBar { background: #20252b; color: #e7edf3; min-height: 30px; } QMenuBar::item { background: transparent; color: #e7edf3; padding: 6px 10px; } QMenuBar::item:selected { background: #3a444e; } QMenu { background: #252b32; color: #e7edf3; border: 1px solid #3a444e; } QMenu::item { background: transparent; color: #e7edf3; padding: 5px 24px 5px 10px; } QMenu::item:selected { background: #315d86; color: #ffffff; } QToolButton { color: #e7edf3; } QComboBox, QComboBox QAbstractItemView { background: #303841; color: #e7edf3; selection-background-color: #315d86; selection-color: #ffffff; } QTextBrowser, QTextEdit, QLineEdit { background: #252b32; color: #e7edf3; selection-background-color: #315d86; selection-color: #ffffff; }")
        : QStringLiteral(" QMenuBar { background: #f2f4f7; color: #23313d; min-height: 30px; } QMenuBar::item { color: #23313d; padding: 6px 10px; } QMenuBar::item:selected { background: #d7dee6; } QMenu { background: #ffffff; color: #23313d; border: 1px solid #d7dee6; } QMenu::item { color: #23313d; padding: 5px 24px 5px 10px; } QMenu::item:selected { background: #cfe3f7; color: #17232e; } QToolButton { color: #23313d; } QComboBox, QComboBox QAbstractItemView { background: #ffffff; color: #23313d; selection-background-color: #cfe3f7; selection-color: #17232e; } QTextBrowser, QTextEdit, QLineEdit { background: #ffffff; color: #23313d; selection-background-color: #cfe3f7; selection-color: #17232e; }");
    QSettings themeSettings;
    m_appliedTheme = ScoutThemes::current(themeSettings);
    m_articles->setProperty("scoutTheme", m_appliedTheme);
    const QString &themeName = m_appliedTheme;
    // Icon size is a theme preference, but it is bounded so malformed theme
    // files cannot create enormous widgets or negative sizes. Qt's device
    // pixel ratio handles high-DPI scaling after this logical size is set.
    const QString iconSizeKey = QStringLiteral("appearance/themes/%1/iconSize").arg(themeName);
    bool iconSizeOk = false;
    const int requestedIconSize = themeSettings.value(iconSizeKey, 18).toInt(&iconSizeOk);
    const int iconSize = iconSizeOk ? qBound(12, requestedIconSize, 48) : 18;
    const int growth = qBound(0, themeSettings.value(QStringLiteral("appearance/themes/%1/iconHoverGrow").arg(themeName), 0).toInt(), maxIconHoverGrowth);
    if (auto *bar = findChild<QToolBar *>("ReadingToolbar")) {
        for (auto *action : m_themeIconActions) {
            auto *button = qobject_cast<QToolButton *>(bar->widgetForAction(action));
            if (!button) continue;
#ifdef Q_OS_LINUX
            button->setProperty("readingToolbarIcon", true);
#endif
            auto *hover = static_cast<ToolbarIconHover *>(button->findChild<QObject *>("scoutIconHover", Qt::FindDirectChildrenOnly));
            if (!hover) {
                hover = new ToolbarIconHover(button);
                hover->setObjectName("scoutIconHover");
                button->installEventFilter(hover);
            }
            hover->setGrowth(growth, button);
        }
    }
    for (auto *toolBar : findChildren<QToolBar *>()) {
        toolBar->setIconSize(QSize(iconSize, iconSize));
    }
    // Bundled palettes are deterministic. Never allow an older saved Default
    // value to leak into one of them. User-created/imported themes continue to
    // use their saved values and theme-derived fallbacks below.
    const QStringList paletteKeys{QStringLiteral("bodyText"), QStringLiteral("bodyBackground"), QStringLiteral("alternateBackground"), QStringLiteral("headerText"), QStringLiteral("headerLabel"), QStringLiteral("headerValue"), QStringLiteral("headerEmail"), QStringLiteral("quote1"), QStringLiteral("quote2"), QStringLiteral("quote3"), QStringLiteral("quote4"), QStringLiteral("border"), QStringLiteral("selectionText"), QStringLiteral("chromeBackground"), QStringLiteral("chromeText"), QStringLiteral("chromeAccent"), QStringLiteral("chromeBorder")};
    const QHash<QString, QHash<QString, QStringList>> bundledPalettes{
        {QStringLiteral("Agent 95"), {{QStringLiteral("light"), {QStringLiteral("#000000"), QStringLiteral("#ffffff"), QStringLiteral("#f0f0f0"), QStringLiteral("#000080"), QStringLiteral("#000080"), QStringLiteral("#000000"), QStringLiteral("#008000"), QStringLiteral("#000080"), QStringLiteral("#008000"), QStringLiteral("#800000"), QStringLiteral("#800080"), QStringLiteral("#808080"), QStringLiteral("#ffffff"), QStringLiteral("#d6d6d6"), QStringLiteral("#000000"), QStringLiteral("#b8c0c8"), QStringLiteral("#808080")}}, {QStringLiteral("dark"), {QStringLiteral("#e6e6e6"), QStringLiteral("#202020"), QStringLiteral("#292929"), QStringLiteral("#7fbfff"), QStringLiteral("#7fbfff"), QStringLiteral("#e6e6e6"), QStringLiteral("#7fd38a"), QStringLiteral("#7fbfff"), QStringLiteral("#7fd38a"), QStringLiteral("#ff9b8e"), QStringLiteral("#d5a6ff"), QStringLiteral("#707070"), QStringLiteral("#ffffff"), QStringLiteral("#242424"), QStringLiteral("#e6e6e6"), QStringLiteral("#3a3a3a"), QStringLiteral("#707070")}}}},
        {QStringLiteral("Agent 99"), {{QStringLiteral("light"), {QStringLiteral("#000000"), QStringLiteral("#ffffff"), QStringLiteral("#eef1f5"), QStringLiteral("#000080"), QStringLiteral("#000080"), QStringLiteral("#202020"), QStringLiteral("#006000"), QStringLiteral("#000080"), QStringLiteral("#008000"), QStringLiteral("#800000"), QStringLiteral("#800080"), QStringLiteral("#808080"), QStringLiteral("#ffffff"), QStringLiteral("#dbe2ea"), QStringLiteral("#17202a"), QStringLiteral("#b8c7d8"), QStringLiteral("#7b8794")}}, {QStringLiteral("dark"), {QStringLiteral("#e8edf2"), QStringLiteral("#20252b"), QStringLiteral("#293039"), QStringLiteral("#8fc7ff"), QStringLiteral("#8fc7ff"), QStringLiteral("#e8edf2"), QStringLiteral("#8bd69a"), QStringLiteral("#8fc7ff"), QStringLiteral("#8bd69a"), QStringLiteral("#ffad9f"), QStringLiteral("#d7b1ff"), QStringLiteral("#6f7b87"), QStringLiteral("#ffffff"), QStringLiteral("#20252b"), QStringLiteral("#e8edf2"), QStringLiteral("#34404b"), QStringLiteral("#6f7b87")}}}},
        {QStringLiteral("Ember"), {{QStringLiteral("light"), {QStringLiteral("#43291f"), QStringLiteral("#fff8f2"), QStringLiteral("#f8e9de"), QStringLiteral("#b84d16"), QStringLiteral("#8e553d"), QStringLiteral("#623b2b"), QStringLiteral("#a8521d"), QStringLiteral("#a95800"), QStringLiteral("#b64d2e"), QStringLiteral("#9e3e4c"), QStringLiteral("#87452f"), QStringLiteral("#d09a7d"), QStringLiteral("#fff8f2"), QStringLiteral("#f4dfd2"), QStringLiteral("#43291f"), QStringLiteral("#e2b49c"), QStringLiteral("#b8795f")}}, {QStringLiteral("dark"), {QStringLiteral("#f7eadf"), QStringLiteral("#181416"), QStringLiteral("#241b1b"), QStringLiteral("#ff9f43"), QStringLiteral("#c9825e"), QStringLiteral("#f0c7ad"), QStringLiteral("#ffb86b"), QStringLiteral("#ffc15c"), QStringLiteral("#f08a5b"), QStringLiteral("#e06c75"), QStringLiteral("#c47a55"), QStringLiteral("#59322d"), QStringLiteral("#f7eadf"), QStringLiteral("#21191a"), QStringLiteral("#f7eadf"), QStringLiteral("#56302b"), QStringLiteral("#754137")}}}},
        {QStringLiteral("Kiln"), {{QStringLiteral("light"), {QStringLiteral("#272725"), QStringLiteral("#faf9f7"), QStringLiteral("#f2f0ec"), QStringLiteral("#9c3609"), QStringLiteral("#993308"), QStringLiteral("#292927"), QStringLiteral("#783906"), QStringLiteral("#a83b0a"), QStringLiteral("#774607"), QStringLiteral("#555653"), QStringLiteral("#854225"), QStringLiteral("#cecdc8"), QStringLiteral("#171512"), QStringLiteral("#2a2a28"), QStringLiteral("#ffffff"), QStringLiteral("#f66b31"), QStringLiteral("#191917")}}, {QStringLiteral("dark"), {QStringLiteral("#f6f4ef"), QStringLiteral("#222220"), QStringLiteral("#2a2a28"), QStringLiteral("#ff985f"), QStringLiteral("#ff985f"), QStringLiteral("#f6f4ef"), QStringLiteral("#ffc492"), QStringLiteral("#ff9962"), QStringLiteral("#ffd297"), QStringLiteral("#bbbab5"), QStringLiteral("#f4b399"), QStringLiteral("#585853"), QStringLiteral("#171512"), QStringLiteral("#2a2a28"), QStringLiteral("#ffffff"), QStringLiteral("#ff7938"), QStringLiteral("#171715")}}}},
        {QStringLiteral("Tokyo Night Moon"), {{QStringLiteral("light"), {QStringLiteral("#2f3545"), QStringLiteral("#f7f8fc"), QStringLiteral("#edf0f7"), QStringLiteral("#34548a"), QStringLiteral("#68739a"), QStringLiteral("#2f3545"), QStringLiteral("#147d91"), QStringLiteral("#34548a"), QStringLiteral("#587539"), QStringLiteral("#7847a9"), QStringLiteral("#9a5b13"), QStringLiteral("#c6cad8"), QStringLiteral("#ffffff"), QStringLiteral("#e9ecf4"), QStringLiteral("#2f3545"), QStringLiteral("#cbd3e6"), QStringLiteral("#b8bfd1")}}, {QStringLiteral("dark"), {QStringLiteral("#c8d3f5"), QStringLiteral("#222436"), QStringLiteral("#1b1d2b"), QStringLiteral("#82aaff"), QStringLiteral("#828bb8"), QStringLiteral("#c8d3f5"), QStringLiteral("#86e1fc"), QStringLiteral("#82aaff"), QStringLiteral("#c3e88d"), QStringLiteral("#c099ff"), QStringLiteral("#ffc777"), QStringLiteral("#444a73"), QStringLiteral("#ffffff"), QStringLiteral("#1b1d2b"), QStringLiteral("#c8d3f5"), QStringLiteral("#444a73"), QStringLiteral("#444a73")}}}},
        {QStringLiteral("Verdant Paper"), {{QStringLiteral("light"), {QStringLiteral("#26352e"), QStringLiteral("#fffefa"), QStringLiteral("#f3f8f1"), QStringLiteral("#315b46"), QStringLiteral("#527363"), QStringLiteral("#26352e"), QStringLiteral("#39705a"), QStringLiteral("#39705a"), QStringLiteral("#64854b"), QStringLiteral("#587a78"), QStringLiteral("#7a6b45"), QStringLiteral("#c7d8ca"), QStringLiteral("#fffefa"), QStringLiteral("#f4faf2"), QStringLiteral("#26352e"), QStringLiteral("#315b46"), QStringLiteral("#c7d8ca")}}, {QStringLiteral("dark"), {QStringLiteral("#d9e7dc"), QStringLiteral("#202b24"), QStringLiteral("#26352c"), QStringLiteral("#a8d3b4"), QStringLiteral("#88ad94"), QStringLiteral("#d9e7dc"), QStringLiteral("#9bcdb0"), QStringLiteral("#9bcdb0"), QStringLiteral("#b6cf85"), QStringLiteral("#91c5c1"), QStringLiteral("#d0b878"), QStringLiteral("#486453"), QStringLiteral("#202b24"), QStringLiteral("#202b24"), QStringLiteral("#d9e7dc"), QStringLiteral("#a8d3b4"), QStringLiteral("#486453")}}}}
    };
    if (bundledPalettes.contains(themeName)) {
        const auto palette = bundledPalettes.value(themeName);
        for (const auto &modeName : {QStringLiteral("light"), QStringLiteral("dark")}) {
            const auto values = palette.value(modeName);
            for (int i = 0; i < paletteKeys.size(); ++i) themeSettings.setValue(QStringLiteral("appearance/themes/%1/%2/%3").arg(themeName, modeName, paletteKeys.at(i)), QColor(values.at(i)));
        }
        themeSettings.setValue(QStringLiteral("appearance/themes/%1/paletteVersion").arg(themeName), 4);
        themeSettings.sync();
    }
    if (themeName != QStringLiteral("Default")) {
        const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
        auto themeColor = [&](const QString &name, const QString &fallback) {
            const auto value = themeSettings.value(QStringLiteral("appearance/themes/%1/%2/%3").arg(themeName, mode, name));
            const QColor color = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
            return color.isValid() ? color.name() : fallback;
        };
        const QString background = themeColor(QStringLiteral("bodyBackground"), dark ? QStringLiteral("#252b32") : QStringLiteral("#ffffff"));
        const QString foreground = themeColor(QStringLiteral("bodyText"), dark ? QStringLiteral("#e7edf3") : QStringLiteral("#23313d"));
        const QString border = themeColor(QStringLiteral("border"), dark ? QStringLiteral("#444a73") : QStringLiteral("#d7dee6"));
        // Imported themes from before chrome colors were added may not have
        // these keys. Derive every missing chrome value from the active
        // theme's own palette instead of borrowing Scout Default's gray-blue.
        const QString chromeBackground = themeColor(QStringLiteral("chromeBackground"), background);
        const QString chromeText = themeColor(QStringLiteral("chromeText"), foreground);
        const QString chromeAccent = themeColor(QStringLiteral("chromeAccent"), border);
        const QString chromeBorder = themeColor(QStringLiteral("chromeBorder"), border);
        // Older imported themes may not have alternateBackground yet. Derive
        // it from that theme's own surface; never borrow another theme's
        // accent or alternate color.
        const QString alternate = themeColor(QStringLiteral("alternateBackground"), QColor(background).darker(dark ? 112 : 106).name());
        const QString selectionText = themeColor(QStringLiteral("selectionText"), foreground);
        const QColor selectionBackgroundColor(chromeAccent);
        QColor readableSelectionText(selectionText);
        // Imported themes can contain an old or invalid selectionText value.
        // Never allow a dark label on a dark selected row, or a light label on
        // a light selected row. Keep the theme's requested value when it has
        // adequate contrast and repair only the unsafe case at runtime.
        const int backgroundLuma = qGray(selectionBackgroundColor.rgb());
        const int textLuma = qGray(readableSelectionText.rgb());
        if (!readableSelectionText.isValid()
            || qAbs(backgroundLuma - textLuma) < 96) {
            readableSelectionText = backgroundLuma < 128 ? QColor(Qt::white) : QColor(Qt::black);
        }
        const QString readableSelectionTextName = readableSelectionText.name();
        QPalette themedPalette = qApp->palette();
        // Keep native frames, splitters, and scroll-area edges on the same
        // palette as the active theme instead of retaining the prior theme's
        // green-gray platform roles.
        const QColor chromeSurface(chromeBackground);
        const QColor chromeForeground(chromeText);
        const QColor chromeEdge(chromeBorder);
        themedPalette.setColor(QPalette::Window, chromeSurface);
        themedPalette.setColor(QPalette::WindowText, chromeForeground);
        themedPalette.setColor(QPalette::Button, chromeSurface);
        themedPalette.setColor(QPalette::ButtonText, chromeForeground);
        themedPalette.setColor(QPalette::Mid, chromeEdge);
        themedPalette.setColor(QPalette::Dark, chromeEdge.darker(115));
        themedPalette.setColor(QPalette::Shadow, chromeEdge.darker(135));
        themedPalette.setColor(QPalette::Base, QColor(background));
        themedPalette.setColor(QPalette::AlternateBase, QColor(alternate));
        // Editor text belongs to Base; dialog labels belong to Window.
        themedPalette.setColor(QPalette::Text, QColor(foreground));
        themedPalette.setColor(QPalette::Highlight, selectionBackgroundColor);
        themedPalette.setColor(QPalette::HighlightedText, readableSelectionText);
        // Clear view-local styles from the previous theme before installing
        // the new global stylesheet. Otherwise Qt can retain an old border
        // or splitter rule when themes are switched live.
        m_articles->setStyleSheet(QString());
        m_groups->setStyleSheet(QString());
        m_reader->setStyleSheet(QString());
        m_articles->setPalette(themedPalette);
        m_groups->setPalette(themedPalette);
        m_articles->viewport()->setPalette(themedPalette);
        m_groups->viewport()->setPalette(themedPalette);
        m_reader->viewport()->setPalette(themedPalette);
        qApp->setPalette(themedPalette);
        // Do not set QTreeWidget::item color here. Per-row foreground brushes
        // carry read/unread state and a stylesheet color overrides them on
        // several Qt platform styles.
        style += QStringLiteral(" QMainWindow, QToolBar, QMenuBar { background:%1; color:%2; } QMenuBar::item, QMenu, QMenu::item { color:%2; } QMenu { background:%1; border:1px solid %4; } QMenu::item:selected { background:%3; color:%6; } QToolButton, QLabel#articleMeta { color:%2; } QHeaderView::section { background:%1; color:%2; border-color:%4; } QTreeWidget, QTableWidget { background:%7; alternate-background-color:%5; } QTreeWidget::item { border-bottom:1px solid %9; } QTreeWidget::item:selected, QTableWidget::item:selected { background:%3; color:%6; } QComboBox, QComboBox QAbstractItemView, QTextBrowser, QTextEdit, QLineEdit { background:%7; color:%8; selection-background-color:%3; selection-color:%6; } QWidget#articleHeader { background:%1; border-color:%4; } QStatusBar, QStatusBar QLabel { background:%1; color:%2; } QSplitter::handle { background:%4; }").arg(chromeBackground, chromeText, chromeAccent, chromeBorder, alternate, readableSelectionTextName, background, foreground, border);
        const auto buttonSurface = themeColor("headerButtonBackground", chromeBackground);
        const auto buttonAccent = themeColor("headerButtonAccent", chromeAccent);
        const auto readableButtonText = [](const QString &surface, QString text, const QString &fallback) {
            const int luma = qGray(QColor(surface).rgb());
            if (qAbs(luma - qGray(QColor(text).rgb())) < 96) text = fallback;
            if (qAbs(luma - qGray(QColor(text).rgb())) < 96)
                text = luma < 128 ? QStringLiteral("#ffffff") : QStringLiteral("#000000");
            return text;
        };
        style += QStringLiteral(
            " QToolButton#headerToggle { background:%1; color:%2; border:1px solid %3; }"
            " QToolButton#headerToggle:hover, QToolButton#headerToggle:focus { border-color:%4; }"
            " QToolButton#headerToggle:checked, QToolButton#headerToggle:pressed { background:%4; color:%5; border-color:%4; }")
            .arg(buttonSurface, readableButtonText(buttonSurface, themeColor("headerButtonText", chromeText), foreground),
                 themeColor("headerButtonBorder", chromeBorder), buttonAccent,
                 readableButtonText(buttonAccent, themeColor("headerButtonSelectedText", readableSelectionTextName), foreground));
        style += QStringLiteral(" QFrame#headerButtonArea { background:%1; } QLabel#articleMeta { background:%1; color:%2; padding:6px 10px; }")
            .arg(chromeBackground, chromeText);
        // Group navigation can use a dark surface even with a light reader.
        const QString groupBackground = themeColor(QStringLiteral("groupBackground"), background);
        const QString groupText = themeColor(QStringLiteral("groupText"), foreground);
        QPalette groupPalette = themedPalette;
        groupPalette.setColor(QPalette::Base, QColor(groupBackground));
        groupPalette.setColor(QPalette::Text, QColor(groupText));
        groupPalette.setColor(QPalette::Highlight, QColor(chromeAccent));
        m_groups->setPalette(groupPalette);
        m_groups->viewport()->setPalette(groupPalette);
        // Themes with artwork (such as Nautilus) paint these surfaces through
        // border-image. Themes without artwork still need explicit parent
        // backgrounds: on macOS the native palette can otherwise leave the
        // article pane or the area behind the header on the previous light
        // surface even though the reader and list have the correct colors.
        style += QStringLiteral(" QWidget#articlePane { background:%1; } QWidget#articleHeader { background:%2; } QWidget#groupPane { background:%3; } QTreeWidget#groupsView, QTreeWidget#savedFolderList { background:%3; color:%4; selection-background-color:%5; selection-color:%6; } QTreeWidget#groupsView::item, QTreeWidget#savedFolderList::item { border-bottom:0; } QTreeWidget#groupsView::item:selected, QTreeWidget#savedFolderList::item:selected { background:%5; color:%6; } QHeaderView { background:%2; color:%7; }")
            .arg(chromeBackground, chromeBackground, groupBackground, groupText, chromeAccent, readableSelectionTextName, chromeText);
        // Keep the article-side frame visible in light mode. This is the dark
        // vertical divider beside the subject list/reader and the full-width
        // chrome strip behind the empty-reader heading.
        style += QStringLiteral(" QWidget#articlePane { background:%1; } QWidget#articleHeader { background:%1; } QFrame#articleHeaderRule { background:%2; } QFrame#groupSidebarDivider { background:%2; min-width:2px; }")
            .arg(chromeBackground, chromeBorder);
    } else {
        // Explicitly replace view-local palettes and any view-local style
        // state. macOS keeps resolved palette roles on QTreeWidget after a
        // custom theme has been applied; assigning qApp->palette() alone can
        // leave the old body and alternate surfaces visible until restart.
        m_articles->setStyleSheet(QString());
        m_groups->setStyleSheet(QString());
        m_reader->setStyleSheet(QString());
        m_articles->setPalette(palette);
        m_groups->setPalette(palette);
        m_reader->setPalette(palette);
        m_articles->viewport()->setPalette(palette);
        m_groups->viewport()->setPalette(palette);
        m_reader->viewport()->setPalette(palette);
    }
    if (themeName != QStringLiteral("Default")) {
        const auto imagePath = [&](const QString &name) {
            const auto modeName = dark ? QStringLiteral("dark") : QStringLiteral("light");
            const auto modePath = themeSettings.value(QStringLiteral("appearance/themes/%1/images/%2/%3").arg(themeName, modeName, name)).toString();
            const auto path = modePath.isEmpty() ? themeSettings.value(QStringLiteral("appearance/themes/%1/images/%2").arg(themeName, name)).toString() : modePath;
            if (QFileInfo::exists(path)) return path;

            // Recover themes imported by older builds. Those builds copied
            // icon files but left the generic icon setting empty. Search the
            // installed theme asset directory by suffix so existing themes
            // begin working without requiring a reinstall or re-import.
            const auto imageRoot = QDir(ScoutTransfer::dataDirectory())
                .filePath(QStringLiteral("themes/%1/images").arg(themeName));
            QDirIterator assets(imageRoot, QStringList{QStringLiteral("*.png")},
                                QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
            while (assets.hasNext()) {
                const auto candidate = assets.next();
                const auto baseName = QFileInfo(candidate).completeBaseName();
                if (baseName.compare(name, Qt::CaseInsensitive) == 0
                    || baseName.endsWith(QStringLiteral("-") + name, Qt::CaseInsensitive)) {
                    if (candidate.contains(QDir::separator() + modeName + QDir::separator())
                        || !candidate.contains(QDir::separator() + QStringLiteral("light") + QDir::separator())
                           && !candidate.contains(QDir::separator() + QStringLiteral("dark") + QDir::separator()))
                        return candidate;
                }
            }
            return QString();
        };
        const auto toolbarImage = imagePath(QStringLiteral("toolbar"));
        const auto groupImage = imagePath(QStringLiteral("groupPane"));
        const auto articleImage = imagePath(QStringLiteral("articlePane"));
        const auto headerImage = imagePath(QStringLiteral("articleHeader"));
        const auto borderImage = imagePath(QStringLiteral("borders"));
        const auto separatorImage = imagePath(QStringLiteral("separator"));
        const auto groupHeaderImage = imagePath(QStringLiteral("groupHeader"));
        const auto articleListHeaderImage = imagePath(QStringLiteral("articleListHeader"));
        const auto columnLineImage = imagePath(QStringLiteral("articleColumnTopLine"));
        if (!columnLineImage.isEmpty())
            style += QStringLiteral(" QFrame#articleColumnTopLine { border-image: url('%1') 0 0 0 0 repeat stretch; }").arg(columnLineImage);
        const auto statusImage = imagePath(QStringLiteral("statusBar"));
        if (!toolbarImage.isEmpty()) style += QStringLiteral(" QToolBar#ReadingToolbar { border-image: url('%1') 0 0 0 0 stretch stretch; }").arg(toolbarImage);
        // Keep the tree/list surfaces solid so their alternating row painter
        // owns the entire row. Applying a full pane bitmap to a tree leaves
        // dark artwork edges visible at the ends of otherwise light stripes.
        if (!groupImage.isEmpty()) style += QStringLiteral(" QWidget#groupPane { border-image: url('%1') 0 0 0 0 stretch stretch; }").arg(groupImage);
        if (!articleImage.isEmpty()) style += QStringLiteral(" QWidget#articlePane, QTextBrowser { border-image: url('%1') 0 0 0 0 stretch stretch; }").arg(articleImage);
        if (!headerImage.isEmpty()) style += QStringLiteral(" QWidget#articleHeader { border-image: url('%1') 0 0 0 0 stretch stretch; }").arg(headerImage);
        // Header artwork is a horizontal strip. Repeat it across the header
        // instead of stretching the pixels when Subject or another column is
        // resized; this keeps the bevel and highlights visually consistent.
        if (!groupHeaderImage.isEmpty()) style += QStringLiteral(" QHeaderView#groupsHeader { border-image: url('%1') 0 0 0 0 repeat stretch; }").arg(groupHeaderImage);
        if (!articleListHeaderImage.isEmpty()) style += QStringLiteral(" QHeaderView#articlesHeader { border-image: url('%1') 0 0 0 0 repeat stretch; }").arg(articleListHeaderImage);
        style += QStringLiteral(" QHeaderView#articlesHeader { border-top: 0; border-bottom: 1px solid palette(mid); }");
        if (!statusImage.isEmpty()) style += QStringLiteral(" QStatusBar#scoutStatusBar { border-image: url('%1') 0 0 0 0 stretch stretch; }").arg(statusImage);
        if (!borderImage.isEmpty()) style += QStringLiteral(" QMainWindow { border-image: url('%1') 1 1 1 1 stretch stretch; } QHeaderView::section { border-image: none; }").arg(borderImage);
        // Column dividers must never inherit a full-width border image. Use
        // the header's own surface and a native one-pixel divider instead.
        style += QStringLiteral(" QHeaderView::section { border-right: 1px solid palette(mid); }");
        // Keep the separator artwork at its native size. A stylesheet
        // border-image rescales the bevel; background-image does not.
        if (!separatorImage.isEmpty()) style += QStringLiteral(" QSplitter::handle, QSplitter::handle:horizontal, QSplitter::handle:vertical { border: 0; background-color: transparent; background-image: url('%1'); background-repeat: repeat; background-position: center; }").arg(separatorImage);
        for (auto it = m_themeIconActions.cbegin(); it != m_themeIconActions.cend(); ++it) {
            const auto iconPath = imagePath(QStringLiteral("icon-%1").arg(it.key()));
            it.value()->setIcon(iconPath.isEmpty() ? QIcon(QStringLiteral(":/icons/assets/icons/%1.png").arg(it.key())) : QIcon(iconPath));
        }
    } else {
        for (auto it = m_themeIconActions.cbegin(); it != m_themeIconActions.cend(); ++it)
            it.value()->setIcon(QIcon(QStringLiteral(":/icons/assets/icons/%1.png").arg(it.key())));
    }
    // A recessed search well: shaded upper edge and a lower highlight,
    // derived from the active theme rather than a fixed light-only palette.
    const auto searchBase = dark ? qApp->palette().color(QPalette::Base) : QColor(Qt::white);
    const auto searchEdge = qApp->palette().color(QPalette::Window);
    style += QStringLiteral(
        " QLineEdit#groupSearch, QComboBox#groupScope { border: 1px solid %1; border-top-color: %2; border-left-color: %1;"
        " border-bottom-color: %3; border-right-color: %1; border-radius: 0px;"
        " background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %4,stop:0.16 %5,stop:1 %5); }"
        " QComboBox#groupScope { padding: 4px 10px; background: %5; }"
        " QComboBox#groupScope::drop-down { subcontrol-origin: padding; subcontrol-position: top right;"
        " width: 28px; border: none; background: transparent; }"
        " QComboBox#groupScope::down-arrow { image: none; }"
        " QComboBox#groupScope QAbstractItemView { border: 1px solid %1; padding: 4px; outline: none; }"
        " QComboBox#groupScope QAbstractItemView::item { min-height: 28px; padding: 2px 8px; }"
        " QLineEdit#groupSearch:focus, QComboBox#groupScope:focus { border-color: %6; }")
        .arg(searchEdge.darker(120).name(), searchEdge.darker(130).name(),
             searchEdge.lighter(105).name(), searchBase.darker(104).name(), searchBase.name(),
             qApp->palette().color(QPalette::Highlight).name());
    style += QStringLiteral(
        " QWidget#groupControls { background: %1; }"
        " QLabel#groupSearchLabel { background: transparent; color: %2; }"
        " QLineEdit#groupSearch, QComboBox#groupScope { color: %4; }"
        " QComboBox#groupScope QAbstractItemView { background: %3; color: %4; }")
        .arg(searchEdge.name(), qApp->palette().color(QPalette::ButtonText).name(), searchBase.name(),
             dark ? qApp->palette().color(QPalette::Text).name() : QStringLiteral("#14141a"));
    style += QStringLiteral(" QFrame#groupSidebarDivider, QFrame#groupHeaderDivider { background: %1; border: none; }")
        .arg(qApp->palette().color(QPalette::Mid).name());
#ifdef Q_OS_LINUX
    style += QStringLiteral(" QToolButton[readingToolbarIcon=true] { background: transparent; border: 1px solid transparent; }"
                            " QToolButton[readingToolbarIcon=true]:focus, QToolButton[readingToolbarIcon=true]:pressed,"
                            " QToolButton[readingToolbarIcon=true]:checked { border-color: palette(highlight); }");
#endif
    if (growth > 0) {
        style += QStringLiteral(" QToolBar#ReadingToolbar QToolButton { min-width: %1px; min-height: %2px; }")
            .arg(qMax(26, iconSize + growth - 12)).arg(qMax(24, iconSize + growth - 4));
    }
    const int gap = themeSettings.value(QStringLiteral("appearance/themes/%1/iconSpacing").arg(themeName), 2).toInt();
    style += QStringLiteral(" QToolBar#ReadingToolbar { spacing: %1px; }").arg(qBound(0, gap, 48));
    const QColor edge = qApp->palette().color(QPalette::Mid);
    const auto highlight = [](int channel) { return channel + (255 - channel) / 3; };
    const QColor upperEdge(highlight(edge.red()), highlight(edge.green()), highlight(edge.blue()));
    style += QStringLiteral(" QFrame#articleColumnTopLine { border: none; background:"
                            " qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0.499 %1,stop:0.501 %2); }")
                 .arg(upperEdge.name(), edge.darker(135).name());
    const int buttonRadius = qBound(0, themeSettings.value(
        QStringLiteral("appearance/themes/%1/headerButtonRadius").arg(themeName), 5).toInt(), 12);
    style += QStringLiteral(" QToolButton#headerToggle { border-radius:%1px; min-height:20px; padding:2px 8px; }"
                            " QToolButton#headerToggle:focus { border:2px solid palette(highlight); padding:1px 7px; } QToolButton#headerToggle:checked:focus { border-color:palette(highlighted-text); }").arg(buttonRadius);
    style += QStringLiteral(
        " QLineEdit#articleSearch { margin: 1px; border: 1px solid palette(mid); border-radius: 8px;"
        " padding: 0px 3px; } QLineEdit#articleSearch:focus { border-color: palette(highlight); }"
        " QToolBar::handle:horizontal { width: 12px; margin: 8px 0; background: qlineargradient("
        "x1:0,y1:0,x2:1,y2:0,stop:0.42 transparent,stop:0.43 %1,stop:0.55 %1,stop:0.56 transparent); }"
        " QToolBar::handle:vertical { height: 12px; margin: 0 8px; background: qlineargradient("
        "x1:0,y1:0,x2:0,y2:1,stop:0.42 transparent,stop:0.43 %1,stop:0.55 %1,stop:0.56 transparent); }")
        .arg(qApp->palette().color(QPalette::Mid).name());
    setStyleSheet(style);
    const QString listPrefix = QStringLiteral("appearance/themes/%1/").arg(themeName);
    QFont groupListFont;
    const QString family = themeSettings.value(listPrefix + "groupFontFamily").toString();
    if (!family.isEmpty()) groupListFont.setFamily(family);
    const int size = themeSettings.value(listPrefix + "groupFontSize",
                                         themeSettings.value("appearance/groupFontSize")).toInt();
    if (size > 0) groupListFont.setPointSize(qBound(1, size, 72));
    m_groups->setFont(groupListFont);
    m_savedFolders->setFont(groupListFont);
    if (themeName != QStringLiteral("Default")) {
        const QString chromeEdge = qApp->palette().color(QPalette::Mid).name();
        if (auto *divider = findChild<QWidget *>(QStringLiteral("groupSidebarDivider"))) {
            divider->setAttribute(Qt::WA_StyledBackground, true);
            divider->setAutoFillBackground(true);
            divider->setStyleSheet(QStringLiteral("background-color:%1;").arg(chromeEdge));
        }
        if (m_mainSplitter && m_mainSplitter->handle(1)) {
            m_mainSplitter->handle(1)->setAttribute(Qt::WA_StyledBackground, true);
            m_mainSplitter->handle(1)->setAutoFillBackground(true);
            m_mainSplitter->handle(1)->setStyleSheet(QStringLiteral("background-color:%1;").arg(chromeEdge));
        }
    }
    const QString groupPalette = QStringLiteral("appearance/themes/%1/%2/").arg(themeName, dark ? QStringLiteral("dark") : QStringLiteral("light"));
    const auto groupTextValue = QSettings().value(groupPalette + QStringLiteral("groupText"), QSettings().value(groupPalette + QStringLiteral("bodyText")));
    const QColor groupText = groupTextValue.canConvert<QColor>() ? groupTextValue.value<QColor>() : QColor(groupTextValue.toString());
    m_groupTextBrush = themeName != QStringLiteral("Default") && groupText.isValid() ? QBrush(groupText) : QBrush();
    const auto countValue = QSettings().value(groupPalette + QStringLiteral("groupUnread"), QSettings().value(groupPalette + QStringLiteral("headerText")));
    const QColor countColor = countValue.canConvert<QColor>() ? countValue.value<QColor>() : QColor(countValue.toString());
    m_groupCountBrush = themeName != QStringLiteral("Default") && countColor.isValid() ? countColor : (dark ? QColor(QStringLiteral("#f2b84b")) : QColor(QStringLiteral("#a45a00")));
    const QColor ink = m_groupTextBrush.style()==Qt::NoBrush ? m_groups->palette().color(QPalette::Text) : m_groupTextBrush.color();
    const QColor base = m_groups->palette().color(QPalette::Base);
    const QColor muted((4*ink.red()+base.red())/5,(4*ink.green()+base.green())/5,(4*ink.blue()+base.blue())/5);
    const QColor custom = m_settings.value(groupPalette+"groupServerCount").value<QColor>();
    m_serverCountBrush = themeName!="Default" && custom.isValid() ? custom : muted;
    // Existing item brushes and native view palettes can otherwise remain
    // visually stale until the next process launch, most noticeably on the
    // macOS Qt style. Repaint every already-created view after changing a
    // theme, regardless of whether a group is currently selected.
    for (int row = 0; row < m_groups->topLevelItemCount(); ++row)
        updateGroupSubscriptionUi(m_groups->topLevelItem(row));
    // Theme changes are strictly visual. Never call handleHeaders() here:
    // that routine owns retrieval decisions and cache merging. Re-entering it
    // during a live theme change caused some platform builds to look as if
    // they were refreshing or downloading the selected group. Keep the
    // existing article tree and article selection intact and repaint only.
    renderArticle();
    m_groups->viewport()->update();
    m_articles->viewport()->update();
    m_groups->header()->viewport()->update();
    m_articles->header()->viewport()->update();
    m_reader->viewport()->update();
    statusBar()->update();
    qApp->style()->unpolish(this);
    qApp->style()->polish(this);
    ensurePolished();
    // Repaint the existing article items directly as well. This avoids
    // relying on a platform style to re-evaluate alternateBase after a live
    // theme switch, and it also works when there is no current header fetch.
    const QString activeTheme = m_appliedTheme;
    const QString activeMode = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool() ? QStringLiteral("dark") : QStringLiteral("light");
    const auto readThemeColor = [&](const QString &name, const QColor &fallback) {
        const QVariant value = QSettings().value(QStringLiteral("appearance/themes/%1/%2/%3").arg(activeTheme, activeMode, name));
        const QColor color = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
        return color.isValid() ? color : fallback;
    };
    const bool themeDark = activeMode == QStringLiteral("dark");
    const QColor themedText = readThemeColor(QStringLiteral("bodyText"), themeDark ? QColor(QStringLiteral("#e7edf3")) : QColor(QStringLiteral("#23313d")));
    const QColor themedEmail = readThemeColor(QStringLiteral("headerEmail"), activeMode == QStringLiteral("dark") ? QColor(QStringLiteral("#91b8dc")) : QColor(QStringLiteral("#356f9f")));
    std::function<void(QTreeWidgetItem *)> repaintRows = [&](QTreeWidgetItem *item) {
        if (!item) return;
        const int articleIndex = item->data(0, Qt::UserRole).toInt();
        const bool read = articleIndex >= 0 && articleIndex < m_currentHeaders.size() && m_currentHeaders.at(articleIndex).read;
        const QColor rowText = read ? readArticleColor(themedText, themeDark) : themedText;
        item->setForeground(0, rowText);
        item->setForeground(1, read ? rowText : themedEmail);
        item->setForeground(2, read ? rowText : themedEmail);
        item->setForeground(3, rowText);
        item->setForeground(4, rowText);
        item->setForeground(5, rowText);
        for (int column = 0; column < m_articles->columnCount(); ++column) item->setBackground(column, QBrush());
        for (int child = 0; child < item->childCount(); ++child) repaintRows(item->child(child));
    };
    for (int row = 0; row < m_articles->topLevelItemCount(); ++row) repaintRows(m_articles->topLevelItem(row));
    m_articles->viewport()->update();
}

void MainWindow::chooseTheme()
{
    QSettings settings;
    const QString current = ScoutThemes::current(settings);
    const auto names = ScoutThemes::installedThemeNames(settings);

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("themePicker"));
    dialog.setWindowTitle(tr("Switch Theme"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QListWidget(&dialog);
    list->setObjectName(QStringLiteral("themePickerList"));
    list->setAccessibleName(tr("Themes"));
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setSpacing(2);
    for (const auto &name : names) {
        auto *item = new QListWidgetItem(name, list);
        item->setData(Qt::UserRole, name);
        if (name == current) {
            item->setIcon(style()->standardIcon(QStyle::SP_DialogApplyButton));
            item->setToolTip(tr("Current theme"));
            auto font = item->font(); font.setBold(true); item->setFont(font);
            list->setCurrentItem(item);
        }
    }
    layout->addWidget(list);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Apply"));
    buttons->button(QDialogButtonBox::Ok)->setDefault(true);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(list, &QListWidget::itemActivated, &dialog, &QDialog::accept);
    dialog.resize(400, qBound(220, static_cast<int>(names.size()) * 30 + 80, 420));
    list->setFocus();
    if (dialog.exec() != QDialog::Accepted || !list->currentItem()) return;
    const QString selected = list->currentItem()->data(Qt::UserRole).toString();
    if (selected == current) return;
    settings.setValue(ScoutThemes::selectionKey(settings), selected);
    settings.sync();
    applyTheme(settings.value(QStringLiteral("appearance/darkMode"), false).toBool());
}

void MainWindow::customizeTheme()
{
    QDialog dialog(this); dialog.setWindowTitle(tr("Customize Theme"));
    auto *outer = new QVBoxLayout(&dialog);
    auto *tabs = new QTabWidget(&dialog);
    auto *generalPage = new QWidget(tabs); auto *generalForm = new QFormLayout(generalPage);
    auto *colorsPage = new QWidget(tabs); auto *colorsForm = new QFormLayout(colorsPage);
    auto *artworkPage = new QWidget(tabs); auto *artworkForm = new QFormLayout(artworkPage);
    auto *filesPage = new QWidget(tabs); auto *filesForm = new QFormLayout(filesPage);
    tabs->addTab(generalPage, tr("General")); tabs->addTab(colorsPage, tr("Colors"));
    tabs->addTab(artworkPage, tr("Artwork")); tabs->addTab(filesPage, tr("Theme Files"));
    outer->addWidget(tabs);
    auto *theme = new QComboBox(&dialog);
    QSettings settings;
    QStringList themeNames = ScoutThemes::installedThemeNames(settings);
    theme->setObjectName(QStringLiteral("editableThemeSelector"));
    theme->addItems(themeNames);
    theme->setCurrentText(ScoutThemes::current(settings));
    auto *newTheme = new QPushButton(tr("New Theme…"), &dialog);
    auto *themeRow = new QWidget(&dialog); auto *themeLayout = new QHBoxLayout(themeRow); themeLayout->setContentsMargins(0, 0, 0, 0); themeLayout->addWidget(theme, 1); themeLayout->addWidget(newTheme);
    auto *removeTheme = new QPushButton(tr("Remove Theme…"), themeRow);
    removeTheme->setObjectName(QStringLiteral("removeTheme"));
    themeLayout->addWidget(removeTheme);
    const auto updateRemoveButton = [removeTheme](const QString &name) {
        removeTheme->setEnabled(safeThemeName(name) && name.compare("Default", Qt::CaseInsensitive) != 0);
    };
    updateRemoveButton(theme->currentText());
    connect(theme, &QComboBox::currentTextChanged, &dialog, updateRemoveButton);
    connect(removeTheme, &QPushButton::clicked, &dialog, [&] {
        const QString name = theme->currentText();
        if (!safeThemeName(name) || name.compare("Default", Qt::CaseInsensitive) == 0) return;
        const QString active = ScoutThemes::current(settings);
        QString prompt = tr("Remove “%1” and its installed artwork from Scout?").arg(name);
        if (QMessageBox::question(&dialog, tr("Remove Theme"), prompt,
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;

        const QDir root(QDir(ScoutTransfer::dataDirectory()).filePath("themes"));
        const QFileInfo artwork(root.filePath(name));
        const bool sharedDirectory = std::any_of(themeNames.cbegin(), themeNames.cend(), [&](const QString &other) {
            return other != name && safeThemeName(other) && QFileInfo(root.filePath(other)) == artwork;
        });
        if (!sharedDirectory && (artwork.exists() || artwork.isSymLink())) {
            if (QFileInfo(root.absolutePath()).isSymLink() || !QFile::moveToTrash(artwork.absoluteFilePath())) {
                QMessageBox::warning(&dialog, tr("Remove Theme"), tr("Scout could not move the installed artwork to the Trash."));
                return;
            }
        }
        settings.remove("appearance/themes/" + name);
        themeNames.removeAll(name);
        settings.setValue("appearance/themeNames", themeNames);
        if (settings.value("appearance/themeName").toString() == name)
            settings.setValue("appearance/themeName", "Default");
        settings.beginGroup("profiles");
        const auto profiles = settings.childGroups();
        settings.endGroup();
        for (const auto &profile : profiles) {
            const auto key = "profiles/" + profile + "/profile/themeName";
            if (settings.value(key).toString() == name) settings.remove(key);
        }
        settings.sync();
        theme->removeItem(theme->findText(name));
        theme->setCurrentText(ScoutThemes::current(settings));
        if (active == name) applyTheme(settings.value("appearance/darkMode", false).toBool());
    });
    generalForm->addRow(tr("Theme:"), themeRow);
    auto *font = new QFontComboBox(generalPage); font->setCurrentFont(QFont(QSettings().value(QStringLiteral("appearance/fontFamily"), QFontDatabase::systemFont(QFontDatabase::GeneralFont).family()).toString())); generalForm->addRow(tr("Reading font:"), font);
    auto *quoteFont = new QFontComboBox(generalPage); quoteFont->setCurrentFont(QFont(QSettings().value(QStringLiteral("appearance/quoteFontFamily"), QStringLiteral("Menlo")).toString())); generalForm->addRow(tr("Quoted text font:"), quoteFont);
    auto *fontSize = new QSpinBox(generalPage); fontSize->setRange(8, 36); fontSize->setSuffix(tr(" pt")); generalForm->addRow(tr("Reading font size:"), fontSize);
    auto *quoteFontSize = new QSpinBox(generalPage); quoteFontSize->setRange(8, 36); quoteFontSize->setSuffix(tr(" pt")); generalForm->addRow(tr("Quoted text size:"), quoteFontSize);
    auto *defaultGroupSize = new QSpinBox(generalPage);
    defaultGroupSize->setObjectName("defaultGroupSize");
    defaultGroupSize->setRange(0, 72);
    defaultGroupSize->setSpecialValueText(tr("System default"));
    defaultGroupSize->setSuffix(tr(" pt"));
    defaultGroupSize->setValue(settings.value("appearance/groupFontSize").toInt());
    generalForm->addRow(tr("Default group list size:"), defaultGroupSize);
    auto *groupFamily = new QComboBox(generalPage);
    groupFamily->addItem(tr("System font"), QString());
    for (const auto &family : QFontDatabase::families()) groupFamily->addItem(family, family);
    generalForm->addRow(tr("Group list font for this theme:"), groupFamily);
    auto *themeGroupSize = new QSpinBox(generalPage);
    themeGroupSize->setObjectName("themeGroupSize");
    themeGroupSize->setRange(0, 72);
    themeGroupSize->setSpecialValueText(tr("Use default"));
    themeGroupSize->setSuffix(tr(" pt"));
    generalForm->addRow(tr("Group list size for this theme:"), themeGroupSize);
    auto *iconSize = new QSpinBox(generalPage); iconSize->setRange(12, 48); iconSize->setSuffix(tr(" px")); generalForm->addRow(tr("Toolbar and menu icon size:"), iconSize);
    const QString mode = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool() ? QStringLiteral("dark") : QStringLiteral("light");
    QStringList names{QStringLiteral("bodyText"), QStringLiteral("bodyBackground"), QStringLiteral("alternateBackground"), QStringLiteral("headerText"), QStringLiteral("headerLabel"), QStringLiteral("headerValue"), QStringLiteral("headerEmail"), QStringLiteral("quote1"), QStringLiteral("quote2"), QStringLiteral("quote3"), QStringLiteral("quote4"), QStringLiteral("border"), QStringLiteral("selectionText"), QStringLiteral("chromeBackground"), QStringLiteral("chromeText"), QStringLiteral("chromeAccent"), QStringLiteral("chromeBorder")};
    const QStringList buttonPaletteKeys{"headerButtonBackground", "headerButtonText", "headerButtonBorder",
                                        "headerButtonAccent", "headerButtonSelectedText"};
    QStringList labels{tr("Body text:"), tr("Body background:"), tr("Alternate row background:"), tr("Header text:"), tr("Header labels:"), tr("Header values:"), tr("Email addresses:"), tr("Quote level 1:"), tr("Quote level 2:"), tr("Quote level 3:"), tr("Quote level 4:"), tr("Borders:"), tr("Selected text:"), tr("Toolbar and menu background:"), tr("Toolbar and menu text:"), tr("Toolbar selection:"), tr("Toolbar and menu borders:")};
    QStringList defaultColors = mode == QStringLiteral("dark")
        ? QStringList{QStringLiteral("#e7edf3"), QStringLiteral("#252b32"), QStringLiteral("#1b2028"), QStringLiteral("#9fc1df"), QStringLiteral("#8ea8bd"), QStringLiteral("#d6e3ee"), QStringLiteral("#9fc8ec"), QStringLiteral("#8ab4f8"), QStringLiteral("#8acb9b"), QStringLiteral("#d0a6e8"), QStringLiteral("#f0c674"), QStringLiteral("#444a73"), QStringLiteral("#ffffff"), QStringLiteral("#20252b"), QStringLiteral("#e7edf3"), QStringLiteral("#3a444e"), QStringLiteral("#3a444e")}
        : QStringList{QStringLiteral("#23313d"), QStringLiteral("#ffffff"), QStringLiteral("#f5f7fa"), QStringLiteral("#36506a"), QStringLiteral("#5a7183"), QStringLiteral("#283c4b"), QStringLiteral("#3d6f9b"), QStringLiteral("#2868a6"), QStringLiteral("#347a4c"), QStringLiteral("#76529a"), QStringLiteral("#9a5d25"), QStringLiteral("#d7dee6"), QStringLiteral("#ffffff"), QStringLiteral("#f2f4f7"), QStringLiteral("#23313d"), QStringLiteral("#d7dee6"), QStringLiteral("#d7dee6")};
    names << QStringLiteral("groupBackground") << QStringLiteral("groupText") << QStringLiteral("groupUnread") << QStringLiteral("groupServerCount");
    labels << tr("Newsgroup list background:") << tr("Newsgroup list text:") << tr("Newsgroup unread count:") << tr("Server article count:");
    defaultColors << defaultColors.at(1) << defaultColors.at(0) << defaultColors.at(3) << defaultColors.at(4);
    const auto defaultFont = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
    QVector<QPushButton *> buttons;
    auto *iconSpacing = new QSpinBox(generalPage);
    iconSpacing->setRange(0, 48);
    iconSpacing->setSuffix(tr(" px"));
    generalForm->addRow(tr("Toolbar icon spacing:"), iconSpacing);
    auto *headerButtonRadius = new QSpinBox(generalPage);
    headerButtonRadius->setRange(0, 12);
    headerButtonRadius->setSuffix(tr(" px"));
    generalForm->addRow(tr("Headers button corner radius:"), headerButtonRadius);
    auto *hoverGrow = new QSpinBox(generalPage);
    hoverGrow->setRange(0, maxIconHoverGrowth);
    hoverGrow->setSuffix(tr(" px"));
    generalForm->addRow(tr("Toolbar icon growth on hover:"), hoverGrow);
    auto loadTheme = [&, theme, font, quoteFont, fontSize, quoteFontSize, iconSize, iconSpacing] {
        const QString selected = theme->currentText();
        for (int i = 0; i < names.size(); ++i) {
            const QString key = QStringLiteral("appearance/themes/%1/%2/%3").arg(selected, mode, names.at(i));
            const QString legacy = QStringLiteral("appearance/%1/%2").arg(mode, names.at(i));
            const QString fallbackName = names.at(i) == QStringLiteral("groupBackground") ? QStringLiteral("bodyBackground")
                : names.at(i) == QStringLiteral("groupText") ? QStringLiteral("bodyText")
                : names.at(i) == QStringLiteral("groupUnread") ? QStringLiteral("headerText") : names.at(i);
            const QVariant fallbackValue = settings.value(QStringLiteral("appearance/themes/%1/%2/%3").arg(selected, mode, fallbackName), settings.value(legacy));
            auto storedColor = [](const QVariant &value, const QColor &fallback) {
                const QColor color = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
                return color.isValid() ? color : fallback;
            };
            const QColor color = selected == QStringLiteral("Default")
                ? QColor(defaultColors.at(i))
                : (settings.contains(key) ? storedColor(settings.value(key), QColor(defaultColors.at(i)))
                                          : storedColor(fallbackValue, QColor(defaultColors.at(i))));
            buttons.at(i)->setText(color.name()); buttons.at(i)->setStyleSheet(QStringLiteral("background:%1; color:%2;").arg(color.name(), qGray(color.rgb()) < 128 ? QStringLiteral("#ffffff") : QStringLiteral("#000000"))); buttons.at(i)->setProperty("themeColor", color);
        }
        font->setCurrentFont(QFont(selected == QStringLiteral("Default") ? defaultFont : settings.value(QStringLiteral("appearance/themes/%1/fontFamily").arg(selected), settings.value(QStringLiteral("appearance/fontFamily"), defaultFont)).toString()));
        quoteFont->setCurrentFont(QFont(selected == QStringLiteral("Default") ? QStringLiteral("Menlo") : settings.value(QStringLiteral("appearance/themes/%1/quoteFontFamily").arg(selected), settings.value(QStringLiteral("appearance/quoteFontFamily"), QStringLiteral("Menlo"))).toString()));
        fontSize->setValue(selected == QStringLiteral("Default") ? 12 : settings.value(QStringLiteral("appearance/themes/%1/fontSize").arg(selected), settings.value(QStringLiteral("appearance/fontSize"), 12)).toInt());
        quoteFontSize->setValue(selected == QStringLiteral("Default") ? 12 : settings.value(QStringLiteral("appearance/themes/%1/quoteFontSize").arg(selected), settings.value(QStringLiteral("appearance/quoteFontSize"), 12)).toInt());
        const QString listPrefix = QStringLiteral("appearance/themes/%1/").arg(selected);
        const QString family = settings.value(listPrefix + "groupFontFamily").toString();
        if (!family.isEmpty() && groupFamily->findData(family) < 0) groupFamily->addItem(family, family);
        groupFamily->setCurrentIndex(qMax(0, groupFamily->findData(family)));
        themeGroupSize->setValue(settings.value(listPrefix + "groupFontSize").toInt());
        bool iconOk = false;
        const int storedIconSize = settings.value(QStringLiteral("appearance/themes/%1/iconSize").arg(selected), 18).toInt(&iconOk);
        iconSize->setValue(iconOk ? qBound(12, storedIconSize, 48) : 18);
        iconSpacing->setValue(settings.value(QStringLiteral("appearance/themes/%1/iconSpacing").arg(selected), 2).toInt());
        headerButtonRadius->setValue(settings.value(QStringLiteral("appearance/themes/%1/headerButtonRadius").arg(selected), 5).toInt());
        hoverGrow->setValue(settings.value(QStringLiteral("appearance/themes/%1/iconHoverGrow").arg(selected), 0).toInt());
    };
    for (int i = 0; i < names.size(); ++i) {
        auto *button = new QPushButton(&dialog); button->setText(QSettings().value(QStringLiteral("appearance/%1/%2").arg(mode, names.at(i)), QColor(Qt::black)).value<QColor>().name());
        auto updateButton = [button](const QColor &color) { if (color.isValid()) { button->setText(color.name()); button->setStyleSheet(QStringLiteral("background:%1; color:%2;").arg(color.name(), qGray(color.rgb()) < 128 ? QStringLiteral("#ffffff") : QStringLiteral("#000000"))); button->setProperty("themeColor", color); } };
        updateButton(QSettings().value(QStringLiteral("appearance/%1/%2").arg(mode, names.at(i)), QColor(Qt::black)).value<QColor>());
        connect(button, &QPushButton::clicked, &dialog, [button, updateButton, &dialog] {
            QDialog colorDialog(&dialog);
            colorDialog.setWindowTitle(QObject::tr("Theme Color"));
            auto *layout = new QFormLayout(&colorDialog);
            auto *hex = new QLineEdit(button->property("themeColor").value<QColor>().name(), &colorDialog);
            hex->setPlaceholderText(QStringLiteral("#RRGGBB"));
            hex->setToolTip(QObject::tr("Enter a hexadecimal color such as #30241e"));
            auto *picker = new QPushButton(QObject::tr("Choose with Color Picker…"), &colorDialog);
            auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &colorDialog);
            layout->addRow(QObject::tr("Hex color:"), hex); layout->addRow(picker); layout->addRow(buttons);
            QObject::connect(picker, &QPushButton::clicked, &colorDialog, [hex, &colorDialog] {
                const QColor picked = QColorDialog::getColor(QColor(hex->text()), &colorDialog);
                if (picked.isValid()) hex->setText(picked.name());
            });
            QObject::connect(buttons, &QDialogButtonBox::accepted, &colorDialog, [&colorDialog, hex] {
                if (!QColor(hex->text().trimmed()).isValid()) {
                    QMessageBox::warning(&colorDialog, QObject::tr("Invalid Color"), QObject::tr("Enter a valid color such as #30241e."));
                    return;
                }
                colorDialog.accept();
            });
            QObject::connect(buttons, &QDialogButtonBox::rejected, &colorDialog, &QDialog::reject);
            if (colorDialog.exec() == QDialog::Accepted) updateButton(QColor(hex->text().trimmed()));
        });
        colorsForm->addRow(labels.at(i), button); buttons << button;
    }
    const QStringList imageNames{QStringLiteral("toolbar"), QStringLiteral("groupPane"), QStringLiteral("articlePane"), QStringLiteral("articleHeader"), QStringLiteral("groupHeader"), QStringLiteral("articleListHeader"), QStringLiteral("statusBar"), QStringLiteral("borders"), QStringLiteral("separator"), QStringLiteral("icon-connect"), QStringLiteral("icon-settings"), QStringLiteral("icon-download"), QStringLiteral("icon-refetch"), QStringLiteral("icon-compose"), QStringLiteral("icon-reply"), QStringLiteral("icon-post"), QStringLiteral("icon-tasks"), QStringLiteral("articleColumnTopLine")};
    const QStringList imageLabels{tr("Toolbar background:"), tr("Group pane background:"), tr("Article pane background:"), tr("Article header background:"), tr("Group column header:"), tr("Article column header:"), tr("Status bar background:"), tr("Border image:"), tr("Separator image:"), tr("Connect icon:"), tr("Settings icon:"), tr("Fetch icon:"), tr("Refetch icon:"), tr("Compose icon:"), tr("Follow-up icon:"), tr("Email reply icon:"), tr("Tasks icon:"), tr("Article column top line:")};
    QVector<QPushButton *> imageButtons;
    for (int i = 0; i < imageNames.size(); ++i) {
        auto *button = new QPushButton(&dialog);
        const auto path = settings.value(QStringLiteral("appearance/themes/%1/images/%2").arg(theme->currentText(), imageNames.at(i))).toString();
        button->setText(path.isEmpty() ? tr("None") : QFileInfo(path).fileName()); button->setProperty("themeImage", path);
        connect(button, &QPushButton::clicked, &dialog, [button, &dialog] {
            const auto path = QFileDialog::getOpenFileName(&dialog, QObject::tr("Choose Theme Image"), {}, QObject::tr("Images (*.png *.jpg *.jpeg *.bmp *.svg)"));
            if (!path.isEmpty()) { button->setProperty("themeImage", path); button->setText(QFileInfo(path).fileName()); }
        });
        artworkForm->addRow(imageLabels.at(i), button); imageButtons.append(button);
    }
    loadTheme();
    connect(theme, &QComboBox::currentTextChanged, &dialog, [loadTheme, theme, imageNames, imageButtons, &settings] {
        loadTheme();
        const auto selected = theme->currentText();
        for (int i = 0; i < imageButtons.size(); ++i) {
            const auto path = selected == QStringLiteral("Default") ? QString() : settings.value(QStringLiteral("appearance/themes/%1/images/%2").arg(selected, imageNames.at(i))).toString();
            imageButtons.at(i)->setProperty("themeImage", path); imageButtons.at(i)->setText(path.isEmpty() ? QObject::tr("None") : QFileInfo(path).fileName());
        }
    });
    connect(newTheme, &QPushButton::clicked, &dialog, [&] {
        bool ok = false; const QString name = QInputDialog::getText(&dialog, tr("New Theme"), tr("Theme name:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (ok && !name.isEmpty() && !themeNames.contains(name)) { themeNames << name; theme->addItem(name); theme->setCurrentText(name); }
    });
    auto *importTheme = new QPushButton(tr("Install Theme…"), &dialog);
    auto *exportTheme = new QPushButton(tr("Export Theme…"), &dialog);
    auto *themeFileRow = new QWidget(filesPage); auto *themeFileLayout = new QHBoxLayout(themeFileRow); themeFileLayout->setContentsMargins(0, 0, 0, 0); themeFileLayout->addWidget(importTheme); themeFileLayout->addWidget(exportTheme); themeFileLayout->addStretch(); filesForm->addRow(tr("Theme files:"), themeFileRow);
    connect(importTheme, &QPushButton::clicked, &dialog, [&, loadTheme] {
        const auto path = QFileDialog::getOpenFileName(&dialog, tr("Install Theme"), {}, tr("Scout theme packages (*.zip *.scout-theme.zip);;Scout theme files (*.scout-theme.json *.json)"));
        if (path.isEmpty()) return;
        QString themeJsonPath = path;
        QTemporaryDir extracted;
        if (path.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)) {
            if (!extracted.isValid()) { QMessageBox::warning(&dialog, tr("Theme install failed"), tr("Scout could not create a temporary extraction directory.")); return; }
            QProcess unzip;
#ifdef Q_OS_WIN
            unzip.start(QStringLiteral("powershell.exe"), {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-Command"), QStringLiteral("Expand-Archive -LiteralPath '%1' -DestinationPath '%2' -Force").arg(QDir::toNativeSeparators(path), QDir::toNativeSeparators(extracted.path()))});
#else
            unzip.start(QStringLiteral("unzip"), {QStringLiteral("-q"), QStringLiteral("-o"), path, QStringLiteral("-d"), extracted.path()});
#endif
            if (!unzip.waitForFinished(15000) || unzip.exitStatus() != QProcess::NormalExit || unzip.exitCode() != 0) { QMessageBox::warning(&dialog, tr("Theme install failed"), tr("Scout could not extract that theme package.")); return; }
            QDirIterator jsonFiles(extracted.path(), QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
            while (jsonFiles.hasNext()) {
                const auto candidate = jsonFiles.next();
                if (candidate.endsWith(QStringLiteral(".scout-theme.json"), Qt::CaseInsensitive) || candidate.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) { themeJsonPath = candidate; break; }
            }
            if (themeJsonPath == path) { QMessageBox::warning(&dialog, tr("Theme install failed"), tr("That package does not contain a Scout theme JSON file.")); return; }
        }
        QFile file(themeJsonPath);
        if (!file.open(QIODevice::ReadOnly)) { QMessageBox::warning(&dialog, tr("Theme install failed"), tr("Scout could not read that theme file.")); return; }
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(file.readAll(), &error);
        const auto object = document.object();
        const auto name = object.value(QStringLiteral("name")).toString().trimmed();
        if (!document.isObject() || error.error != QJsonParseError::NoError || !safeThemeName(name)) { QMessageBox::warning(&dialog, tr("Theme install failed"), tr("That file is not a valid Scout theme.")); return; }
        if (!themeNames.contains(name)) { themeNames << name; theme->addItem(name); }
        const auto modes = object.value(QStringLiteral("modes")).toObject();
        for (const auto &modeName : {QStringLiteral("light"), QStringLiteral("dark")}) {
            const auto colors = modes.value(modeName).toObject();
            for (const auto &colorName : names + buttonPaletteKeys) {
                const auto value = colors.value(colorName).toString();
                const auto key = QStringLiteral("appearance/themes/%1/%2/%3").arg(name, modeName, colorName);
                if (QColor(value).isValid()) settings.setValue(key, value);
                else if (buttonPaletteKeys.contains(colorName)) settings.remove(key);
            }
        }
        settings.setValue(QStringLiteral("appearance/themes/%1/fontFamily").arg(name), object.value(QStringLiteral("fontFamily")).toString());
        settings.setValue(QStringLiteral("appearance/themes/%1/quoteFontFamily").arg(name), object.value(QStringLiteral("quoteFontFamily")).toString());
        settings.setValue(QStringLiteral("appearance/themes/%1/fontSize").arg(name), object.value(QStringLiteral("fontSize")).toInt(12));
        settings.setValue(QStringLiteral("appearance/themes/%1/quoteFontSize").arg(name), object.value(QStringLiteral("quoteFontSize")).toInt(12));
        settings.setValue(QStringLiteral("appearance/themes/%1/headerButtonRadius").arg(name), qBound(0, object.value(QStringLiteral("headerButtonRadius")).toInt(5), 12));
        const QString listPrefix = QStringLiteral("appearance/themes/%1/").arg(name);
        const QString family = object.value("groupFontFamily").toString().trimmed();
        const int size = object.value("groupFontSize").toInt();
        if (family.isEmpty()) settings.remove(listPrefix + "groupFontFamily");
        else settings.setValue(listPrefix + "groupFontFamily", family);
        if (size > 0) settings.setValue(listPrefix + "groupFontSize", qMin(size, 72));
        else settings.remove(listPrefix + "groupFontSize");
        const int importedIconSize = object.value(QStringLiteral("iconSize")).toInt(
            object.value(QStringLiteral("toolbarIconSize")).toInt(18));
        const int importedIconSpacing = object.value(QStringLiteral("iconSpacing")).toInt(
            object.value(QStringLiteral("toolbarIconSpacing")).toInt(2));
        settings.setValue(QStringLiteral("appearance/themes/%1/iconSize").arg(name), qBound(12, importedIconSize, 48));
        settings.setValue(QStringLiteral("appearance/themes/%1/iconSpacing").arg(name), qBound(0, importedIconSpacing, 48));
        settings.setValue(QStringLiteral("appearance/themes/%1/iconHoverGrow").arg(name), qBound(0, object.value(QStringLiteral("iconHoverGrow")).toInt(), maxIconHoverGrowth));
        const auto importedImages = object.value(QStringLiteral("images")).toObject();
        const QDir packageRoot(QFileInfo(themeJsonPath).absolutePath());
        const auto imageRoot = QDir(ScoutTransfer::dataDirectory()).filePath(QStringLiteral("themes/%1/images").arg(name));
        QDir().mkpath(imageRoot);
        for (const auto &imageName : imageNames) {
            const auto value = importedImages.value(imageName);
            QString storedPath;
            if (value.isObject()) {
                const auto imageObject = value.toObject();
                const auto relativeName = imageObject.value(QStringLiteral("fileName")).toString();
                const auto fileName = QFileInfo(relativeName).fileName();
                const auto data = QByteArray::fromBase64(imageObject.value(QStringLiteral("data")).toString().toLatin1());
                if (!fileName.isEmpty() && safeThemeRelativePath(relativeName) && !data.isEmpty()) {
                    storedPath = QDir(imageRoot).filePath(fileName);
                    QSaveFile imageFile(storedPath);
                    if (imageFile.open(QIODevice::WriteOnly) && imageFile.write(data) == data.size()) imageFile.commit();
                }
                if (storedPath.isEmpty() && extracted.isValid() && safeThemeRelativePath(relativeName)) {
                    const auto source = QDir(packageRoot).filePath(relativeName);
                    if (QFileInfo(source).isFile()) {
                        storedPath = QDir(imageRoot).filePath(fileName);
                        QFile::remove(storedPath); QFile::copy(source, storedPath);
                    }
                }
            } else if (extracted.isValid() && safeThemeRelativePath(value.toString())) {
                const auto source = QDir(packageRoot).filePath(value.toString());
                if (QFileInfo(source).isFile()) {
                    const auto fileName = QFileInfo(source).fileName();
                    storedPath = QDir(imageRoot).filePath(fileName);
                    QFile::remove(storedPath); QFile::copy(source, storedPath);
                }
            }
            if (storedPath.isEmpty() && extracted.isValid()) {
                for (const auto &modeName : {QStringLiteral("light"), QStringLiteral("dark")}) {
                    // Packages may contain a single top-level theme directory
                    // (for example Kiln/light/...) or put light/dark directly
                    // at the archive root. Search recursively so both layouts
                    // work on every platform.
                    QString candidate;
                    QDirIterator assets(packageRoot.absolutePath(),
                                        QStringList{QStringLiteral("*.png")},
                                        QDir::Files | QDir::Readable,
                                        QDirIterator::Subdirectories);
                    while (assets.hasNext()) {
                        const auto found = assets.next();
                        const auto relative = packageRoot.relativeFilePath(found);
                        const auto parts = relative.split(QDir::separator(), Qt::SkipEmptyParts);
                        if (parts.size() >= 2 && parts.at(parts.size() - 2).compare(modeName, Qt::CaseInsensitive) == 0
                            && QFileInfo(found).baseName().compare(imageName, Qt::CaseInsensitive) == 0) {
                            candidate = found;
                            break;
                        }
                    }
                    if (candidate.isEmpty() && imageName == QStringLiteral("separator")) {
                        QDirIterator borders(packageRoot.absolutePath(),
                                             QStringList{QStringLiteral("borders.png")},
                                             QDir::Files | QDir::Readable,
                                             QDirIterator::Subdirectories);
                        while (borders.hasNext()) {
                            const auto found = borders.next();
                            const auto relative = packageRoot.relativeFilePath(found);
                            const auto parts = relative.split(QDir::separator(), Qt::SkipEmptyParts);
                            if (parts.size() >= 2 && parts.at(parts.size() - 2).compare(modeName, Qt::CaseInsensitive) == 0) {
                                candidate = found;
                                break;
                            }
                        }
                    }
                    if (QFileInfo::exists(candidate)) {
                        const auto modeRoot = QDir(imageRoot).filePath(modeName); QDir().mkpath(modeRoot);
                        const auto modeStoredPath = QDir(modeRoot).filePath(QFileInfo(candidate).fileName());
                        QFile::remove(modeStoredPath); QFile::copy(candidate, modeStoredPath);
                        settings.setValue(QStringLiteral("appearance/themes/%1/images/%2/%3").arg(name, modeName, imageName), modeStoredPath);
                        if (storedPath.isEmpty()) storedPath = modeStoredPath;
                    }
                }
            }
            settings.setValue(QStringLiteral("appearance/themes/%1/images/%2").arg(name, imageName), storedPath);
        }
        settings.setValue(QStringLiteral("appearance/themeNames"), themeNames);
        settings.setValue(ScoutThemes::selectionKey(settings), name);
        settings.sync();
        theme->setCurrentText(name);
        loadTheme();
        // Installing a theme is an active operation.  Apply it to the live
        // window immediately instead of waiting for the dialog to close or
        // for the next process launch.  This is especially important on
        // Windows, where the native palette otherwise remains cached by the
        // widgets until a restart.
        applyTheme(settings.value(QStringLiteral("appearance/darkMode"), false).toBool());
        renderArticle();
    });
    connect(exportTheme, &QPushButton::clicked, &dialog, [&, theme, font, quoteFont, fontSize, quoteFontSize, iconSize] {
        const auto name = theme->currentText();
        auto path = QFileDialog::getSaveFileName(&dialog, tr("Export Theme"), name + QStringLiteral(".scout-theme.zip"), tr("Scout theme packages (*.scout-theme.zip)"));
        if (path.isEmpty()) return;
        if (!path.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)) path += QStringLiteral(".scout-theme.zip");
        if (!safeThemeName(name)) { QMessageBox::warning(&dialog, tr("Theme export failed"), tr("The theme name contains unsafe characters.")); return; }
        QJsonObject modes;
        for (const auto &modeName : {QStringLiteral("light"), QStringLiteral("dark")}) {
            QJsonObject colors;
            for (const auto &colorName : names + buttonPaletteKeys) {
                const auto value = settings.value(QStringLiteral("appearance/themes/%1/%2/%3").arg(name, modeName, colorName));
                const QColor color = value.canConvert<QColor>() ? value.value<QColor>() : QColor(value.toString());
                if (color.isValid()) colors.insert(colorName, color.name());
            }
            modes.insert(modeName, colors);
        }
        QJsonObject images;
        QTemporaryDir staging;
        if (!staging.isValid()) { QMessageBox::warning(&dialog, tr("Theme export failed"), tr("Scout could not create a temporary package directory.")); return; }
        const auto assetRoot = QDir(staging.path()).filePath(QStringLiteral("assets"));
        QDir().mkpath(assetRoot);
        for (int i = 0; i < imageNames.size(); ++i) {
            const auto sourcePath = imageButtons.at(i)->property("themeImage").toString();
            QJsonObject image;
            const auto suffix = QFileInfo(sourcePath).suffix().toLower();
            const auto fileName = QStringLiteral("assets/%1.%2").arg(imageNames.at(i), suffix.isEmpty() ? QStringLiteral("png") : suffix);
            QFile imageFile(sourcePath);
            if (!sourcePath.isEmpty() && QFileInfo(sourcePath).isFile() && imageFile.open(QIODevice::ReadOnly)) {
                QFile target(QDir(staging.path()).filePath(fileName));
                if (target.open(QIODevice::WriteOnly) && target.write(imageFile.readAll()) >= 0) {
                    target.close();
                    image.insert(QStringLiteral("fileName"), fileName);
                }
            }
            images.insert(imageNames.at(i), image);
        }
        QJsonObject object; object.insert(QStringLiteral("scoutThemeVersion"), 3); object.insert(QStringLiteral("name"), name); object.insert(QStringLiteral("fontFamily"), font->currentFont().family()); object.insert(QStringLiteral("quoteFontFamily"), quoteFont->currentFont().family()); object.insert(QStringLiteral("fontSize"), fontSize->value()); object.insert(QStringLiteral("quoteFontSize"), quoteFontSize->value()); object.insert(QStringLiteral("iconSize"), iconSize->value()); object.insert(QStringLiteral("modes"), modes); object.insert(QStringLiteral("images"), images);
        if (groupFamily->currentIndex() > 0) object.insert("groupFontFamily", groupFamily->currentData().toString());
        if (themeGroupSize->value()) object.insert("groupFontSize", themeGroupSize->value());
        object.insert(QStringLiteral("headerButtonRadius"), headerButtonRadius->value());
        object.insert(QStringLiteral("iconSpacing"), iconSpacing->value());
        object.insert(QStringLiteral("iconHoverGrow"), hoverGrow->value());
        QFile manifest(QDir(staging.path()).filePath(name + QStringLiteral(".scout-theme.json")));
        QFile readme(QDir(staging.path()).filePath(QStringLiteral("README.txt")));
        if (!manifest.open(QIODevice::WriteOnly) || manifest.write(QJsonDocument(object).toJson(QJsonDocument::Indented)) < 0
            || !readme.open(QIODevice::WriteOnly) || readme.write(QByteArray("Scout theme package\nInstall the .scout-theme.json file and assets together.\n")) < 0) {
            QMessageBox::warning(&dialog, tr("Theme export failed"), tr("Scout could not write that theme package.")); return;
        }
        QProcess archive;
        archive.setWorkingDirectory(staging.path());
#ifdef Q_OS_WIN
        const auto escapedPath = QString(path).replace(QLatin1Char('\''), QStringLiteral("''"));
        archive.start(QStringLiteral("powershell.exe"), {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-Command"), QStringLiteral("Compress-Archive -Path * -DestinationPath '%1' -Force").arg(escapedPath)});
#else
        archive.start(QStringLiteral("zip"), {QStringLiteral("-qr"), path, QStringLiteral(".")});
#endif
        if (!archive.waitForFinished(30000) || archive.exitCode() != 0) QMessageBox::warning(&dialog, tr("Theme export failed"), tr("Scout could not create the ZIP package."));
    });
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog); outer->addWidget(box); connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept); connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.resize(720, 520);
    if (dialog.exec() != QDialog::Accepted) return;
    const QString selectedTheme = theme->currentText();
    settings.setValue(QStringLiteral("appearance/themeNames"), themeNames);
    settings.setValue(ScoutThemes::selectionKey(settings), selectedTheme);
    if (selectedTheme == QStringLiteral("Default")) {
        // Remove values written by the old editable-default behavior.
        settings.remove(QStringLiteral("appearance/themes/Default"));
    } else {
        settings.setValue(QStringLiteral("appearance/themes/%1/fontFamily").arg(selectedTheme), font->currentFont().family());
        settings.setValue(QStringLiteral("appearance/themes/%1/quoteFontFamily").arg(selectedTheme), quoteFont->currentFont().family());
        settings.setValue(QStringLiteral("appearance/themes/%1/fontSize").arg(selectedTheme), fontSize->value());
        settings.setValue(QStringLiteral("appearance/themes/%1/quoteFontSize").arg(selectedTheme), quoteFontSize->value());
        settings.setValue(QStringLiteral("appearance/themes/%1/iconSize").arg(selectedTheme), iconSize->value());
        settings.setValue(QStringLiteral("appearance/themes/%1/headerButtonRadius").arg(selectedTheme), headerButtonRadius->value());
        settings.setValue(QStringLiteral("appearance/themes/%1/iconSpacing").arg(selectedTheme), iconSpacing->value());
        settings.setValue(QStringLiteral("appearance/themes/%1/iconHoverGrow").arg(selectedTheme), hoverGrow->value());
        for (int i = 0; i < names.size(); ++i) settings.setValue(QStringLiteral("appearance/themes/%1/%2/%3").arg(selectedTheme, mode, names.at(i)), buttons.at(i)->property("themeColor"));
        const auto imageRoot = QDir(ScoutTransfer::dataDirectory()).filePath(QStringLiteral("themes/%1/images").arg(selectedTheme));
        QDir().mkpath(imageRoot);
        for (int i = 0; i < imageButtons.size(); ++i) {
            const auto source = imageButtons.at(i)->property("themeImage").toString();
            QString stored = source;
            if (!source.isEmpty() && QFileInfo::exists(source)) {
                const auto destination = QDir(imageRoot).filePath(QFileInfo(source).fileName());
                if (QFileInfo(source).absoluteFilePath() != QFileInfo(destination).absoluteFilePath() && !QFileInfo::exists(destination)) QFile::copy(source, destination);
                if (QFileInfo::exists(destination)) stored = destination;
            }
            settings.setValue(QStringLiteral("appearance/themes/%1/images/%2").arg(selectedTheme, imageNames.at(i)), stored);
        }
    }
    if (defaultGroupSize->value()) settings.setValue("appearance/groupFontSize", defaultGroupSize->value());
    else settings.remove("appearance/groupFontSize");
    const QString listPrefix = QStringLiteral("appearance/themes/%1/").arg(selectedTheme);
    if (groupFamily->currentIndex() > 0) settings.setValue(listPrefix + "groupFontFamily", groupFamily->currentData().toString());
    else settings.remove(listPrefix + "groupFontFamily");
    if (themeGroupSize->value()) settings.setValue(listPrefix + "groupFontSize", themeGroupSize->value());
    else settings.remove(listPrefix + "groupFontSize");
    settings.sync(); applyTheme(settings.value(QStringLiteral("appearance/darkMode"), false).toBool()); renderArticle();
}

void MainWindow::loadScoreRules()
{
    m_scoreRules.clear();
    QSettings settings;
    const int count = settings.beginReadArray(QStringLiteral("scoring/rules"));
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        ScoreRule rule;
        rule.field = static_cast<ScoreRule::Field>(settings.value(QStringLiteral("field"), static_cast<int>(ScoreRule::Subject)).toInt());
        rule.pattern = settings.value(QStringLiteral("pattern")).toString();
        rule.headerName = settings.value(QStringLiteral("headerName")).toString();
        rule.groupScope = settings.value(QStringLiteral("groupScope")).toString();
        rule.points = settings.value(QStringLiteral("points"), 0).toInt();
        rule.matchMode = static_cast<ScoreRule::MatchMode>(settings.value(QStringLiteral("matchMode"), settings.value(QStringLiteral("regex"), false).toBool() ? ScoreRule::RegularExpression : ScoreRule::Contains).toInt());
        rule.action = static_cast<ScoreRule::Action>(settings.value(QStringLiteral("action"), static_cast<int>(ScoreRule::Score)).toInt());
        rule.regularExpression = rule.matchMode == ScoreRule::RegularExpression;
        if (!rule.pattern.isEmpty()) m_scoreRules.append(rule);
    }
    settings.endArray();
}

void MainWindow::refreshArticleScores()
{
    std::function<void(QTreeWidgetItem *)> update = [&](QTreeWidgetItem *item) {
        const int row = item->data(0, Qt::UserRole).toInt();
        if (row >= 0 && row < m_currentHeaders.size()) {
            const auto &header = m_currentHeaders.at(row);
            item->setText(2, QString::number(evaluateArticleRules(header, m_currentGroup, header.fields, {}, m_scoreRules).score));
        }
        for (int child = 0; child < item->childCount(); ++child) update(item->child(child));
    };
    for (int i = 0; i < m_articles->topLevelItemCount(); ++i) update(m_articles->topLevelItem(i));
}

void MainWindow::persistScoreRules()
{
    QSettings settings;
    settings.remove(QStringLiteral("scoring/rules"));
    settings.beginWriteArray(QStringLiteral("scoring/rules"));
    for (int i = 0; i < m_scoreRules.size(); ++i) {
        settings.setArrayIndex(i);
        const auto &rule = m_scoreRules.at(i);
        settings.setValue(QStringLiteral("field"), static_cast<int>(rule.field));
        settings.setValue(QStringLiteral("headerName"), rule.headerName);
        settings.setValue(QStringLiteral("groupScope"), rule.groupScope);
        settings.setValue(QStringLiteral("pattern"), rule.pattern);
        settings.setValue(QStringLiteral("points"), rule.points);
        settings.setValue(QStringLiteral("matchMode"), static_cast<int>(rule.matchMode));
        settings.setValue(QStringLiteral("action"), static_cast<int>(rule.action));
        settings.setValue(QStringLiteral("regex"), rule.matchMode == ScoreRule::RegularExpression);
    }
    settings.endArray();
    settings.sync();
}

void MainWindow::configureScoring()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Scoring Rules"));
    dialog.resize(720, 360);
    auto *layout = new QVBoxLayout(&dialog);
    auto *description = new QLabel(tr("Rules add or subtract points from matching articles. Positive scores can identify wanted discussions; negative scores can de-emphasize noise. Changes apply immediately to the current group."), &dialog);
    description->setWordWrap(true);
    layout->addWidget(description);
    auto *table = new QTableWidget(&dialog);
    table->setColumnCount(7);
    table->setHorizontalHeaderLabels({tr("Field"), tr("Header name"), tr("Pattern"), tr("Match"), tr("Scope"), tr("Action"), tr("Points")});
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);
    layout->addWidget(table, 1);
    auto addRow = [table](const ScoreRule &rule) {
        const int row = table->rowCount();
        table->insertRow(row);
        auto *field = new QComboBox(table);
        field->addItem(QObject::tr("Subject"), static_cast<int>(ScoreRule::Subject));
        field->addItem(QObject::tr("Author"), static_cast<int>(ScoreRule::Author));
        field->addItem(QObject::tr("Group"), static_cast<int>(ScoreRule::Group));
        field->addItem(QObject::tr("Message-ID"), static_cast<int>(ScoreRule::MessageId));
        field->addItem(QObject::tr("Any header"), static_cast<int>(ScoreRule::AnyHeader));
        field->addItem(QObject::tr("Specific header"), static_cast<int>(ScoreRule::Header));
        field->addItem(QObject::tr("Bytes"), static_cast<int>(ScoreRule::Bytes));
        field->addItem(QObject::tr("Lines"), static_cast<int>(ScoreRule::Lines));
        field->addItem(QObject::tr("Body text"), static_cast<int>(ScoreRule::Body));
        field->setCurrentIndex(field->findData(static_cast<int>(rule.field)));
        table->setCellWidget(row, 0, field);
        table->setCellWidget(row, 1, new QLineEdit(rule.headerName, table));
        table->setItem(row, 2, new QTableWidgetItem(rule.pattern));
        auto *mode = new QComboBox(table); mode->addItem(QObject::tr("Contains"), static_cast<int>(ScoreRule::Contains)); mode->addItem(QObject::tr("Exact"), static_cast<int>(ScoreRule::Exact)); mode->addItem(QObject::tr("Wildcard"), static_cast<int>(ScoreRule::Wildcard)); mode->addItem(QObject::tr("Regex"), static_cast<int>(ScoreRule::RegularExpression)); mode->setCurrentIndex(mode->findData(static_cast<int>(rule.regularExpression ? ScoreRule::RegularExpression : rule.matchMode))); table->setCellWidget(row, 3, mode);
        auto *scope = new QComboBox(table); scope->addItem(QObject::tr("Global"), QString()); if (!rule.groupScope.isEmpty()) scope->addItem(rule.groupScope, rule.groupScope); scope->setCurrentIndex(scope->findData(rule.groupScope)); table->setCellWidget(row, 4, scope);
        auto *action = new QComboBox(table); action->addItem(QObject::tr("Score"), static_cast<int>(ScoreRule::Score)); action->addItem(QObject::tr("Killfile: hide"), static_cast<int>(ScoreRule::Kill)); action->addItem(QObject::tr("Ignore subthread"), static_cast<int>(ScoreRule::IgnoreSubthread)); action->addItem(QObject::tr("Mark read"), static_cast<int>(ScoreRule::MarkRead)); action->addItem(QObject::tr("Watch"), static_cast<int>(ScoreRule::Watch)); action->addItem(QObject::tr("Skip body"), static_cast<int>(ScoreRule::SkipBody)); action->addItem(QObject::tr("Protect"), static_cast<int>(ScoreRule::Protect)); action->setCurrentIndex(action->findData(static_cast<int>(rule.action))); table->setCellWidget(row, 5, action);
        table->setItem(row, 6, new QTableWidgetItem(QString::number(rule.points)));
    };
    for (const auto &rule : m_scoreRules) addRow(rule);
    auto *actions = new QHBoxLayout;
    auto *add = new QPushButton(tr("Add Rule"), &dialog);
    auto *remove = new QPushButton(tr("Remove Selected"), &dialog);
    actions->addWidget(add); actions->addWidget(remove); actions->addStretch(); layout->addLayout(actions);
    connect(add, &QPushButton::clicked, &dialog, [addRow] { addRow(ScoreRule{}); });
    connect(remove, &QPushButton::clicked, &dialog, [table] { const auto rows = table->selectionModel()->selectedRows(); if (!rows.isEmpty()) table->removeRow(rows.first().row()); });
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;

    QVector<ScoreRule> rules;
    for (int row = 0; row < table->rowCount(); ++row) {
        auto *field = qobject_cast<QComboBox *>(table->cellWidget(row, 0));
        auto *headerName = qobject_cast<QLineEdit *>(table->cellWidget(row, 1));
        auto *mode = qobject_cast<QComboBox *>(table->cellWidget(row, 3));
        auto *scope = qobject_cast<QComboBox *>(table->cellWidget(row, 4));
        auto *action = qobject_cast<QComboBox *>(table->cellWidget(row, 5));
        bool pointsOk = false;
        const auto pattern = table->item(row, 2) ? table->item(row, 2)->text().trimmed() : QString();
        const int points = table->item(row, 6) ? table->item(row, 6)->text().toInt(&pointsOk) : 0;
        if (!field || pattern.isEmpty() || !pointsOk) continue;
        ScoreRule rule;
        rule.field = static_cast<ScoreRule::Field>(field->currentData().toInt());
        rule.headerName = headerName ? headerName->text().trimmed() : QString();
        rule.groupScope = scope ? scope->currentData().toString() : QString();
        rule.pattern = pattern;
        rule.points = points;
        rule.matchMode = static_cast<ScoreRule::MatchMode>(mode ? mode->currentData().toInt() : static_cast<int>(ScoreRule::Contains));
        rule.regularExpression = rule.matchMode == ScoreRule::RegularExpression;
        rule.action = static_cast<ScoreRule::Action>(action ? action->currentData().toInt() : static_cast<int>(ScoreRule::Score));
        rules.append(rule);
    }
    m_scoreRules = rules;
    persistScoreRules();
    refreshArticleScores();
    setStatus(tr("Saved %1 scoring rules.").arg(m_scoreRules.size()));
}

static QDateEdit *calendarDate(QWidget *parent, QDate value)
{
    auto *editor = new QDateEdit(value, parent);
    editor->setCalendarPopup(true);
    editor->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    return editor;
}

void MainWindow::editDateFilter()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Filter by Posting Date"));
    auto *layout = new QFormLayout(&dialog);
    const QDate today = QDate::currentDate();
    auto *from = calendarDate(&dialog, m_filterFrom.isValid() ? m_filterFrom : today.addDays(-6));
    auto *through = calendarDate(&dialog, m_filterThrough.isValid() ? m_filterThrough : today);
    layout->addRow(tr("From"), from);
    layout->addRow(tr("Through"), through);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto *clear = buttons->addButton(tr("Clear date filter"), QDialogButtonBox::ResetRole);
    layout->addRow(buttons);
    auto validate = [=] { buttons->button(QDialogButtonBox::Ok)->setEnabled(from->date() <= through->date()); };
    connect(from, &QDateEdit::dateChanged, &dialog, validate);
    connect(through, &QDateEdit::dateChanged, &dialog, validate);
    connect(clear, &QPushButton::clicked, &dialog, [&dialog] { dialog.done(2); });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const int result = dialog.exec();
    if (result == QDialog::Rejected) return;
    QString group = m_currentGroup;
    const auto selected = m_groups->selectedItems();
    if (!selected.isEmpty()) group = selected.first()->data(0, Qt::UserRole).toString();
    if (group.isEmpty()) {
        setStatus(tr("Choose a newsgroup to filter its downloaded articles."));
        return;
    }
    const QString scope = databaseGroup(group);
    const bool applying = result == QDialog::Accepted;
    if (applying && (!m_filterFrom.isValid() || m_beforeDateGroup != scope)) {
        m_beforeDateGroup = scope;
        m_beforeDateMode = m_viewFilter->currentIndex();
        m_beforeDateHidden = m_listHidden;
        m_beforeDateHeaders = m_displayedGroup == group ? m_unfilteredHeaders : QVector<ArticleHeader>{};
        m_restoreDateSnapshot = m_displayedGroup == group && m_filterRenderGeneration == m_articleRenderGeneration;
    }
    m_filterFrom = result == QDialog::Accepted ? from->date() : QDate();
    m_filterThrough = result == QDialog::Accepted ? through->date() : QDate();
    m_dateFilterAction->setText(m_filterFrom.isValid()
        ? tr("Filter by Posting Date (%1 through %2)…").arg(m_filterFrom.toString(Qt::ISODate), m_filterThrough.toString(Qt::ISODate))
        : tr("Filter by Posting Date…"));
    m_currentGroup = group;
    m_userSelectedGroup = true;
    QSignalBlocker block(m_viewFilter);
    if (applying) m_viewFilter->setCurrentIndex(0);
    else if (m_beforeDateGroup == scope) m_viewFilter->setCurrentIndex(m_beforeDateMode);
    if (!applying && m_restoreDateSnapshot && m_beforeDateGroup == scope) {
        renderHeaderList(group, m_beforeDateHeaders, {}, m_beforeDateHidden);
    } else {
        auto rows = m_database->headers(scope);
        // A direct Message-ID lookup can be visible before it has a group article number.
        if (group == m_displayedGroup) {
            for (const auto &header : m_unfilteredHeaders)
                if (header.number == 0) rows.append(header);
        }
        const auto eligible = eligibleHeaders(group, rows);
        renderHeaderList(group, eligible, {}, {rows.size() - eligible.size(), 0});
    }
    if (!applying) {
        m_beforeDateGroup.clear();
        m_beforeDateHeaders.clear();
        m_restoreDateSnapshot = false;
    }
}

void MainWindow::applyFilter()
{
    const auto needle = m_filter ? m_filter->text().trimmed() : QString();
    const auto mode = m_viewFilter ? m_viewFilter->currentText() : QString();
    const auto cachedNumbers = mode == tr("Cached") ? m_database->cachedBodyNumbers(databaseGroup(m_displayedGroup)) : QSet<qint64>{};
    auto killed = m_listHidden.killfile;
    auto filtered = m_listHidden.filters;
    qsizetype shown = 0;
    std::function<bool(QTreeWidgetItem *, bool)> filterItem = [&](QTreeWidgetItem *item, bool killedParent) {
        const int row = item->data(0, Qt::UserRole).toInt();
        const auto &header = m_currentHeaders.value(row);
        const bool textMatch = needle.isEmpty() || header.subject.contains(needle, Qt::CaseInsensitive) || header.author.contains(needle, Qt::CaseInsensitive);
        const bool modeMatch = mode == tr("All articles") || (mode == tr("Unread") && !header.read) || (mode == tr("Cached") && cachedNumbers.contains(header.number));
        const bool killedNow = killedParent || (m_applyRulesToCurrentView && evaluateArticleRules(header, m_currentGroup, header.fields, {}, m_scoreRules).killed);
        bool descendantMatch = false;
        for (int i = 0; i < item->childCount(); ++i) descendantMatch = filterItem(item->child(i), killedNow) || descendantMatch;
        // Keep read ancestors visible as structural context when an unread
        // descendant matches; otherwise Qt hides the entire child branch.
        const bool visible = !killedNow && ((textMatch && modeMatch) || descendantMatch);
        if (visible) ++shown;
        else if (killedNow) ++killed;
        else ++filtered;
        if (m_rememberBranches || item->data(0, unreadInsideRole).isValid()) {
            int unread = 0;
            for (int i = 0; i < item->childCount(); ++i) {
                auto *child = item->child(i);
                unread += child->data(0, unreadInsideRole).toInt() + int(child->data(0, eligibleUnreadRole).toBool());
            }
            item->setData(0, eligibleUnreadRole, !killedNow && textMatch && modeMatch && !header.read);
            item->setData(0, unreadInsideRole, unread);
            if (item->childCount()) updateThreadMarker(item);
        }
        item->setHidden(!visible);
        return visible;
    };
    for (int i = 0; i < m_articles->topLevelItemCount(); ++i) filterItem(m_articles->topLevelItem(i), false);
    QStringList counts{tr("%1 shown").arg(shown)};
    if (killed) counts << tr("%1 hidden by killfile").arg(killed);
    if (filtered) counts << tr("%1 hidden by filters").arg(filtered);
    m_articleCounts->setText(counts.join(QStringLiteral(" · ")));
    m_articleCounts->setToolTip(m_displayedGroup);
    m_articleCounts->setVisible(m_displayedGroup == m_currentGroup && !m_currentGroup.isEmpty() && (killed || filtered));
}

void MainWindow::fetchSelectedArticle()
{
    if (m_displayedGroup != m_currentGroup) return;
    auto *item = m_articles->currentItem();
    if (!item) return;
    const int row = item->data(0, Qt::UserRole).toInt();
    if (row < 0 || row >= m_currentHeaders.size()) return;
    m_pendingArticleRow = row;
    const auto &header = m_currentHeaders.at(row);
    setStatus(tr("Refreshing article %1…").arg(header.number));
    m_client->getArticle(m_currentGroup, header.number);
}

void MainWindow::openMessageId(const QString &messageId, bool forceRefresh,const QString &sourceGroup)
{
    closeFolderReader();
    const auto normalized = normalizeMessageId(messageId);
    if (!isValidMessageId(normalized)) {
        QMessageBox::information(this, tr("Invalid Message-ID"), tr("That is not a valid Message-ID."));
        return;
    }
    if (!m_restoringNavigation && !m_currentArticle.header.messageId.isEmpty() && m_currentArticle.header.messageId != normalized) {
        m_backHistory.append({m_currentGroup, m_currentArticle.header.messageId});
        m_forwardHistory.clear();
    }
    if (m_rememberBranches && m_displayedGroup == m_currentGroup) {
        for (QTreeWidgetItemIterator it(m_articles); *it; ++it)
            if (m_currentHeaders.value((*it)->data(0, Qt::UserRole).toInt()).messageId == normalized) {
                revealArticleRow(*it);
                break;
            }
    }
    Article cached;
    QString cachedGroup;
    const bool found = m_database->articleByMessageId(normalized, &cached, &cachedGroup);
    if (cachedGroup.startsWith(serverScopeId() + ':')) cachedGroup.remove(0, serverScopeId().size() + 1);
    if (found && !forceRefresh && !cached.body.isEmpty()) {
        m_currentGroup = cachedGroup.isEmpty() ? m_currentGroup : cachedGroup;
        cached.header.fields = normalizedArticleFields(cached.rawHeaders);
        m_currentArticle = cached;
        m_openedSourceGroup = cachedGroup;
        if (m_openedSourceGroup.startsWith(serverScopeId() + ':'))
            m_openedSourceGroup.remove(0, serverScopeId().size() + 1);
        m_pendingArticleRow = -1;
        renderArticle();
        setStatus(tr("Opened cached article %1.").arg(normalized));
        return;
    }
    m_pendingMessageId = normalized;
    m_pendingDirectGroup = !sourceGroup.isEmpty() ? sourceGroup : cachedGroup.isEmpty() ? m_currentGroup : cachedGroup;
    m_pendingArticleRow = -1;
    if (m_pendingDirectGroup.isEmpty()) {
        QMessageBox::information(this, tr("Article Unavailable"), tr("Select a newsgroup before retrieving a Message-ID."));
        return;
    }
    setStatus(forceRefresh ? tr("Retrieving article again…") : tr("Retrieving referenced article…"));
    m_activity->setRange(0, 0);
    m_client->getArticleByMessageId(m_pendingDirectGroup, normalized);
}

void MainWindow::finishDirectArticle(const Article &article)
{
    const auto id = normalizeMessageId(article.header.messageId.isEmpty() ? m_pendingMessageId : article.header.messageId);
    if (!isValidMessageId(id)) { showError(tr("The server returned an article without a valid Message-ID.")); return; }
    Article loaded = article;
    loaded.header.messageId = id;
    loaded.header.fields = normalizedArticleFields(loaded.rawHeaders);
    m_database->saveDirectArticle(m_pendingDirectGroup, loaded);
    m_database->saveBody(id, loaded.body);
    m_currentGroup = m_pendingDirectGroup;
    // Feed the retrieved overview into the existing merge/thread builder. A
    // direct Message-ID fetch has no trustworthy group article number, so the
    // normal database writer ignores number zero while the in-memory tree can
    // still use the header to reconnect missing ancestors.
    m_userSelectedGroup = true;
    handleHeaders(m_pendingDirectGroup, {loaded.header});
    m_currentArticle = loaded;
    m_openedSourceGroup = m_pendingDirectGroup;
    m_pendingArticleRow = -1;
    m_pendingMessageId.clear();
    m_pendingDirectGroup.clear();
    renderArticle();
    const QString source = loaded.header.fields.value("newsgroups").section(',', 0, 0).trimmed();
    setStatus(m_database->routeArticle(serverScopeId(), source.isEmpty() ? m_openedSourceGroup : source, loaded)
              ? tr("Article retrieved.") : tr("Article retrieved, but automatic filing failed."));
    m_activity->setRange(0, 1); m_activity->setValue(1);
    m_tasks->insertRow(m_tasks->rowCount()); m_tasks->setItem(m_tasks->rowCount() - 1, 0, new QTableWidgetItem(tr("Referenced article"))); m_tasks->setItem(m_tasks->rowCount() - 1, 1, new QTableWidgetItem(tr("Complete"))); m_tasks->setItem(m_tasks->rowCount() - 1, 2, new QTableWidgetItem(id));
}

void MainWindow::jumpToMessageId()
{
    QString selected = m_reader ? m_reader->textCursor().selectedText() : QString();
    const auto selectedIds = extractMessageIds(selected);
    if (!selectedIds.isEmpty()) selected = selectedIds.first();
    bool ok = false;
    const auto input = QInputDialog::getText(this, tr("Jump to Message-ID"), tr("Message-ID:"), QLineEdit::Normal, selected, &ok);
    if (ok) openMessageId(input);
}

void MainWindow::navigateBack()
{
    closeFolderReader();
    if (m_backHistory.isEmpty()) return;
    if (!m_currentArticle.header.messageId.isEmpty()) m_forwardHistory.append({m_currentGroup, m_currentArticle.header.messageId});
    const auto entry = m_backHistory.takeLast();
    m_restoringNavigation = true;
    openMessageId(entry.messageId);
    m_restoringNavigation = false;
}

void MainWindow::navigateForward()
{
    closeFolderReader();
    if (m_forwardHistory.isEmpty()) return;
    if (!m_currentArticle.header.messageId.isEmpty()) m_backHistory.append({m_currentGroup, m_currentArticle.header.messageId});
    const auto entry = m_forwardHistory.takeLast();
    m_restoringNavigation = true;
    openMessageId(entry.messageId);
    m_restoringNavigation = false;
}

void MainWindow::showTasks()
{
    for (auto *dock : findChildren<QDockWidget*>()) if (dock->objectName() == QStringLiteral("TaskManagerDock")) { dock->show(); dock->raise(); }
}

void MainWindow::saveDecodedAttachment()
{
    if (m_currentArticle.body.isEmpty()) {
        QMessageBox::information(this, tr("No Article Body"), tr("Fetch the article body first."));
        return;
    }

    const auto decoded = decodeArticleAttachment(m_currentArticle.body, m_currentArticle.header.subject);
    if (!decoded) {
        QMessageBox::information(this, tr("No Decoded Binary"), tr("This article does not contain a complete yEnc or uuencoded attachment."));
        return;
    }
    const auto &part = *decoded;
    if (!part.valid) {
        QMessageBox::warning(this, tr("Binary Decode Failed"), part.error);
        return;
    }

    if (part.total > 1) {
        const auto normalize = [](QString subject) {
            // Binary subjects often contain an outer archive counter and a
            // final yEnc segment counter, e.g.:
            // (029/637) "51.part028.rar" ... yEnc (42/131)
            // Remove only the final segment marker. Removing every counter
            // incorrectly combines hundreds of unrelated files.
            subject.remove(QRegularExpression(QStringLiteral("\\s*(?:yenc\\s*)?(?:\\[|\\()\\s*\\d+\\s*(?:/|of)\\s*\\d+\\s*(?:\\]|\\))\\s*$"), QRegularExpression::CaseInsensitiveOption));
            subject.remove(QRegularExpression(QStringLiteral("\\s+part\\s*\\d+\\s*(?:of|/)\\s*\\d+\\s*$"), QRegularExpression::CaseInsensitiveOption));
            return subject.simplified();
        };
        const QString baseSubject = normalize(m_currentArticle.header.subject);
        QVector<ArticleHeader> candidates;
        for (const auto &header : m_database->headers(databaseGroup(m_currentGroup))) if (normalize(header.subject).compare(baseSubject, Qt::CaseInsensitive) == 0) candidates.append(header);
        if (candidates.size() < part.total) {
            QMessageBox::warning(this, tr("Incomplete Binary Set"), tr("This file has %1 parts, but only %2 matching articles are downloaded. Retrieve more headers before downloading it.").arg(part.total).arg(candidates.size()));
            return;
        }
        std::sort(candidates.begin(), candidates.end(), [](const ArticleHeader &left, const ArticleHeader &right) { return left.number < right.number; });
        m_binaryQueueActive = true; m_binaryGroup = m_currentGroup; m_binaryHeaders.clear(); m_binaryParts.clear(); m_binaryQueueIndex = 0;
        for (const auto &header : candidates) if (header.messageId != m_currentArticle.header.messageId) m_binaryHeaders.append(header);
        // Keep the already fetched part and avoid downloading it twice.
        m_binaryParts.append(part);
        m_binaryQueueIndex = 0;
        m_binaryRetryCount = 0;
        setStatus(tr("Downloading binary parts (1 of %1)…").arg(part.total));
        requestNextBinaryPart();
        return;
    }

    QString filename = part.filename;
    filename.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\\\"<>|]")), QStringLiteral("_"));
    if (filename.isEmpty() || filename == QStringLiteral(".") || filename == QStringLiteral("..")) filename = QStringLiteral("attachment.bin");
    const auto downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const auto path = QFileDialog::getSaveFileName(this, tr("Save Decoded Binary"), QDir(downloads).filePath(filename), tr("All files (*)"));
    if (path.isEmpty()) return;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(part.data) != part.data.size() || !file.commit()) {
        QMessageBox::warning(this, tr("Save Failed"), tr("Scout could not save the decoded file."));
        return;
    }
    setStatus(tr("Saved %1 (%2 bytes)").arg(QFileInfo(path).fileName()).arg(part.data.size()));
    qCInfo(scoutUiLog) << "Saved decoded binary" << path << part.data.size();
}

void MainWindow::requestNextBinaryPart()
{
    if (!m_binaryQueueActive) return;
    if (m_binaryQueueIndex >= m_binaryHeaders.size()) {
        finishBinaryDownload();
        return;
    }
    const qint64 number = m_binaryHeaders.at(m_binaryQueueIndex).number;
    setStatus(tr("Downloading binary part %1 of %2…").arg(m_binaryParts.size() + 1).arg(m_binaryHeaders.size() + 1));
    m_client->getArticle(m_binaryGroup, number);
}

void MainWindow::finishBinaryDownload()
{
    QString error;
    const QByteArray data = joinBinaryParts(m_binaryParts, &error);
    const int count = m_binaryParts.size();
    m_binaryQueueActive = false;
    if (data.isEmpty()) {
        QMessageBox::warning(this, tr("Binary Join Failed"), error);
        setStatus(tr("Binary download failed."));
        return;
    }
    QString filename = m_binaryParts.first().filename;
    filename.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
    if (filename.isEmpty() || filename == "." || filename == "..") filename = QStringLiteral("attachment.bin");
    const auto path = QFileDialog::getSaveFileName(this, tr("Save Complete Binary"), QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).filePath(filename), tr("All files (*)"));
    if (path.isEmpty()) return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        QMessageBox::warning(this, tr("Save Failed"), tr("Scout could not save the complete binary."));
        return;
    }
    setStatus(tr("Saved complete binary from %1 parts (%2 bytes)").arg(count).arg(data.size()));
    qCInfo(scoutUiLog) << "Saved complete binary" << path << "parts" << count << "bytes" << data.size();
}

void MainWindow::markGroupRead()
{
    auto *item = m_groups->currentItem(); if (!item) return;
    const auto group = item->data(0, Qt::UserRole).toString();
    // The visible pane may be filtered to unread rows, temporarily empty while
    // a refresh is running, or limited to a recent sample. Mark Group Read
    // must operate on the authoritative cached group set, not that UI subset.
    auto headers = m_database->headers(databaseGroup(group));
    if (headers.isEmpty()) { setStatus(tr("No cached headers for %1.").arg(group)); return; }
    for (auto &header : headers) header.read = true;
    // The current article view can intentionally contain only the unread
    // subset. Mark the entire cached group in one database operation so a
    // read count never remains behind for rows that were not visible.
    if (!m_database->markGroupRead(databaseGroup(group))) {
        setStatus(tr("Could not mark %1 read; see the log for details.").arg(group));
        return;
    }
    if (group == m_currentGroup) m_currentHeaders = headers;
    QSettings().setValue(serverSettingKey(QStringLiteral("promptRecent/%1").arg(group)), true);
    QSettings().setValue(serverSettingKey(QStringLiteral("onlyNew/%1").arg(group)), true);
    // The group list can be rebuilt while database/UI work is in progress.
    // Never retain the original QTreeWidgetItem across that work; resolve the
    // current row again by its stable group name before updating its count.
    QTreeWidgetItem *currentItem = nullptr;
    for (int row = 0; row < m_groups->topLevelItemCount(); ++row) {
        auto *candidate = m_groups->topLevelItem(row);
        if (candidate && candidate->data(0, Qt::UserRole).toString() == group) {
            currentItem = candidate;
            break;
        }
    }
    if (currentItem) updateGroupSubscriptionUi(currentItem);
    if (group == m_currentGroup) {
        // Mark Read is an explicit catch-up action: clear the visible backlog
        // immediately. The next refresh repopulates only articles arriving
        // after this point, unless the user explicitly retrieves older headers.
        m_unfilteredHeaders.clear();
        m_currentHeaders.clear();
        m_currentArticle = {};
        m_pendingArticleRow = -1;
        m_articles->clear();
        if (m_articleFace) m_articleFace->hide();
        if (m_reader) m_reader->clear();
        if (m_articleMeta) m_articleMeta->setText(tr("No new articles loaded"));
        if (m_viewFilter) m_viewFilter->setCurrentIndex(1);
        const auto allowed = eligibleHeaders(group, headers).size();
        m_listHidden = {headers.size() - allowed, allowed};
        applyFilter();
    }
    setStatus(tr("Marked %1 cached articles read in %2.").arg(headers.size()).arg(group));
}

void MainWindow::getNewSelectedGroupHeaders()
{
    auto *item = m_groups->currentItem();
    if (!item) return;
    selectGroup(item, 0);
}

void MainWindow::prepareExplicitHeaderRetrieval(const QString &group)
{
    ++m_articleRenderGeneration;
    m_pendingArticleRow = -1;
    m_refreshingSubscriptions = false;
    m_headerRefreshQueue.clear();
    m_userSelectedGroup = true;
    m_currentGroup = group;
    m_recentSampleOnly = false;
    // Explicit retrieval is a one-time revisit operation. It must not change
    // the group's persistent normal view from unread/new-only to all cached
    // articles; doing so caused every old read article to return on later
    // refreshes and restarts.
    if (m_viewFilter) { QSignalBlocker blocked(m_viewFilter); m_viewFilter->setCurrentIndex(0); }
}

void MainWindow::loadOlderArticles()
{
    auto *item = m_groups->currentItem(); if (!item) return;
    const auto group = item->data(0, Qt::UserRole).toString();
    const auto cached = m_database->headers(databaseGroup(group));
    qint64 oldest = 0;
    for (const auto &header : cached) if (header.number > 0 && (oldest == 0 || header.number < oldest)) oldest = header.number;
    if (oldest <= 1) {
        prepareExplicitHeaderRetrieval(group);
        if (oldest == 0) m_client->getHeaders(group, 0, 300);
        else applyHeaders(group, {}, true);
        // Article 1 is the beginning, but read articles in the cache must
        // still become visible when the user asks to revisit older posts.
        return;
    }
    bool ok = false;
    const int count = QInputDialog::getInt(this, tr("Load older articles…"), tr("Number of older headers to retrieve:"), 300, 1, 1000000, 100, &ok);
    if (!ok) return;
    prepareExplicitHeaderRetrieval(group);
    m_activity->setRange(0, 0);
    setStatus(tr("Retrieving headers for %1…").arg(group));
    m_client->getHeaders(group, qMax<qint64>(1, oldest - count), oldest - 1);
}

void MainWindow::retrieveAllGroupHeaders()
{
    auto *item = m_groups->currentItem(); if (!item) return;
    const auto group = item->data(0, Qt::UserRole).toString();
    bool ok = false;
    const int count = QInputDialog::getInt(this, tr("Retrieve Group Headers"), tr("Number of recent headers to retrieve (0 = all):"), 200, 0, 1000000, 100, &ok);
    if (!ok) return;
    prepareExplicitHeaderRetrieval(group);
    m_activity->setRange(0, 0); setStatus(tr("Retrieving headers for %1…").arg(group));
    if (count == 0) m_client->getHeaders(group, 1, 0);
    else m_client->getHeaders(group, 0, count);
}

void MainWindow::sampleRecentHeaders()
{
    auto *item = m_groups->currentItem();
    if (!item) return;
    const auto group = item->data(0, Qt::UserRole).toString();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Sample Recent Headers"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(tr("Retrieve headers for the selected newsgroup:"), &dialog));
    auto *recent = new QRadioButton(tr("Most recent"), &dialog);
    auto *count = new QSpinBox(&dialog); count->setRange(1, 1000000000); count->setValue(QSettings().value(QStringLiteral("reading/sampleCount"), 1000).toInt()); count->setSuffix(tr(" headers"));
    auto *recentRow = new QHBoxLayout; recentRow->addWidget(recent); recentRow->addWidget(count); recentRow->addStretch(); layout->addLayout(recentRow);
    auto *days = new QRadioButton(tr("Headers from the last"), &dialog);
    auto *dayCount = new QSpinBox(&dialog); dayCount->setRange(1, 36500); dayCount->setValue(QSettings().value(QStringLiteral("reading/sampleDays"), 7).toInt()); dayCount->setSuffix(tr(" days"));
    auto *daysRow = new QHBoxLayout; daysRow->addWidget(days); daysRow->addWidget(dayCount); daysRow->addStretch(); layout->addLayout(daysRow);
    auto *range = new QRadioButton(tr("Posting date range"), &dialog);
    const QDate today = QDate::currentDate();
    auto *from = calendarDate(&dialog, today.addDays(-6));
    auto *through = calendarDate(&dialog, today);
    auto *dates = new QHBoxLayout;
    dates->addWidget(range); dates->addWidget(from); dates->addWidget(new QLabel(tr("through"), &dialog)); dates->addWidget(through);
    layout->addLayout(dates);
    auto *all = new QRadioButton(tr("All available headers"), &dialog); layout->addWidget(all);
    auto *updateRecord = new QCheckBox(tr("Update record of headers that have been retrieved"), &dialog); updateRecord->setChecked(QSettings().value(QStringLiteral("reading/updateRetrievalRecord"), true).toBool()); layout->addWidget(updateRecord);
    const auto savedMode = QSettings().value(QStringLiteral("reading/sampleMode"), QStringLiteral("count")).toString();
    recent->setChecked(savedMode == QStringLiteral("count")); days->setChecked(savedMode == QStringLiteral("days")); all->setChecked(savedMode == QStringLiteral("all"));
    range->setChecked(savedMode == QStringLiteral("range"));
    auto updateEnabled = [recent, days, count, dayCount] { count->setEnabled(recent->isChecked()); dayCount->setEnabled(days->isChecked()); };
    connect(recent, &QRadioButton::toggled, &dialog, updateEnabled); connect(days, &QRadioButton::toggled, &dialog, updateEnabled); updateEnabled();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Ok, &dialog); buttons->button(QDialogButtonBox::Ok)->setText(tr("Retrieve")); layout->addWidget(buttons); connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject); connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    auto validate = [=] {
        from->setEnabled(range->isChecked()); through->setEnabled(range->isChecked());
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!range->isChecked() || from->date() <= through->date());
    };
    connect(range, &QRadioButton::toggled, &dialog, validate);
    connect(from, &QDateEdit::dateChanged, &dialog, validate);
    connect(through, &QDateEdit::dateChanged, &dialog, validate);
    validate();
    if (dialog.exec() != QDialog::Accepted) return;
    QSettings settings;
    const QString mode = recent->isChecked() ? QStringLiteral("count") : days->isChecked() ? QStringLiteral("days") : range->isChecked() ? QStringLiteral("range") : QStringLiteral("all");
    settings.setValue(QStringLiteral("reading/sampleMode"), mode); settings.setValue(QStringLiteral("reading/sampleCount"), count->value()); settings.setValue(QStringLiteral("reading/sampleDays"), dayCount->value()); settings.setValue(QStringLiteral("reading/updateRetrievalRecord"), updateRecord->isChecked()); settings.sync();
    prepareExplicitHeaderRetrieval(group); m_recentSampleOnly = recent->isChecked() || all->isChecked(); m_activity->setRange(0, 0);
    if (mode == QStringLiteral("all")) { setStatus(tr("Retrieving all headers for %1…").arg(group)); m_client->getHeaders(group, 1, 0); }
    else if (days->isChecked() || range->isChecked()) {
        const QDate start = range->isChecked() ? from->date() : today.addDays(1 - dayCount->value());
        const QDate end = range->isChecked() ? through->date() : today;
        setStatus(tr("Checking posting dates in %1…").arg(group));
        m_client->sampleHeadersByDate(group, start, end);
    }
    else { setStatus(tr("Retrieving the most recent %1 headers for %2…").arg(count->value()).arg(group)); m_client->getHeaders(group, 0, count->value()); }
}

void MainWindow::showHelpCenter(bool openKeyboardReference)
{
    QDialog dialog(this); dialog.setWindowTitle(tr("Scout Help Center")); dialog.resize(900, 700);
    auto *search = new QLineEdit(&dialog); search->setObjectName(QStringLiteral("helpSearch")); search->setPlaceholderText(tr("Search Help…")); search->setClearButtonEnabled(true);
    auto *linkStatus = dialogLinkStatus(&dialog);
    auto *help = new LinkPreviewBrowser(linkStatus, &dialog); help->setObjectName(QStringLiteral("helpContent")); help->setOpenExternalLinks(true); help->setOpenLinks(true);
    // Menu shortcuts come from the live actions, including platform bindings.
    auto keyRow = [](const QList<QKeySequence> &bindings, const QString &label) {
        QStringList keys;
        for (const auto &binding : bindings) {
            if (!binding.isEmpty()) keys << binding.toString(QKeySequence::NativeText).toHtmlEscaped();
        }
        return keys.isEmpty() ? QString() : QStringLiteral("<tr><td>%1</td><td>%2</td></tr>")
            .arg(keys.join(QStringLiteral(" / ")), label.toHtmlEscaped());
    };
    QString menuRows;
    const auto appendMenu = [&](auto &&visit, QMenu *menu, const QString &path) -> void {
        for (auto *action : menu->actions()) {
            const auto label = action->text().section('\t', 0, 0).remove('&');
            const QString command = path + QStringLiteral(" → ") + label;
            if (action->menu()) visit(visit, action->menu(), command);
            else menuRows += keyRow(action->shortcuts(), command);
        }
    };
    for (auto *action : menuBar()->actions()) {
        if (auto *menu = action->menu()) appendMenu(appendMenu, menu, menu->title().remove('&'));
    }
    QStringList readerRows;
    for (auto *shortcut : findChildren<QShortcut *>()) {
        if (shortcut->whatsThis().isEmpty()) continue;
        const auto row = keyRow(shortcut->keys(), shortcut->whatsThis());
        if (!readerRows.contains(row)) readerRows << row;
    }
    QString helpHtml = tr("<h1>Scout Help Center</h1><p><b>Installed version: %1</b></p>")
        .arg(QCoreApplication::applicationVersion().toHtmlEscaped());
    helpHtml += tr("<p><a href='#keys'>Keyboard commands</a> · <a href='#reading'>Reading</a> · "
        "<a href='#retrieval'>Retrieval</a> · <a href='#posting'>Posting</a> · "
        "<a href='#folders'>Saved articles</a> · <a href='#profiles'>Profiles</a> · "
        "<a href='#themes'>Themes</a> · <a href='#backup'>Backups</a> · <a href='#trouble'>Troubleshooting</a></p>"
        "<h2>Quick start</h2><ol><li>Set up a connection in <b>Server → Configure → Servers</b> and assign its posting profile.</li>"
        "<li>Select the saved server and choose <b>Server → Connect</b>. Use <b>Get Newsgroup Directory</b> to discover groups; search and check groups to subscribe.</li>"
        "<li>Select a group to see cached articles and retrieve new headers. Existing cached read state is preserved. Article bodies download when opened.</li>"
        "<li>Use <b>All</b> to revisit read articles. Use <b>Retrieve Headers…</b> for an explicit recent or date-based sample.</li></ol>"
        "<a name='keys'></a><h2>Keyboard commands</h2>"
        "<p>Use the single-letter reading commands with focus in the group or article list, not while typing in a search box or composer. "
        "Press the letter without Shift. T also works in the reading pane. Space pages the article when focus is in a list; on a focused button, Space activates that button.</p>"
        "<table border='1' cellspacing='0' cellpadding='6' width='100%'><tr><th>Key</th><th>Action</th></tr>"
        "<tr><td>Arrow keys</td><td>Move through the focused list. Left and Right collapse or expand a thread.</td></tr>"
        "<tr><td>Tab / Shift+Tab</td><td>Move focus forward or backward between controls.</td></tr>");
    helpHtml += readerRows.join(QString()) + QStringLiteral("</table>");
    helpHtml += tr(
        "<h3>Menu shortcuts on this computer</h3><p>These bindings are read from Scout’s current menus. On Mac, ⌘ means Command, ⌥ means Option and ⇧ means Shift.</p>"
        "<table border='1' cellspacing='0' cellpadding='6' width='100%'><tr><th>Shortcut</th><th>Command</th></tr>");
    helpHtml += menuRows + QStringLiteral("</table>");
    helpHtml += tr("<h3>Editing text</h3><p>Use these shortcuts in an editable field or in the message body.</p>"
        "<table border='1' cellspacing='0' cellpadding='6' width='100%'><tr><th>Shortcut</th><th>Action</th></tr>");
    for (const auto &[key, label] : QList<QPair<QKeySequence::StandardKey, QString>>{
             {QKeySequence::Cut, tr("Cut selected text")}, {QKeySequence::Copy, tr("Copy selected text")},
             {QKeySequence::Paste, tr("Paste")}, {QKeySequence::SelectAll, tr("Select all text")},
             {QKeySequence::Undo, tr("Undo the last edit")}, {QKeySequence::Redo, tr("Redo the last edit")}}) {
        helpHtml += keyRow(QKeySequence::keyBindings(key), label);
    }
    helpHtml += tr("</table><h3>Search, pickers and dialogs</h3><ul>"
        "<li><b>Help search:</b> type to find the first match. Press Return or Enter to find the next; search wraps at the end.</li>"
        "<li><b>Emoji:</b> search by name or keyword. Down moves into the grid; arrow keys move between tiles; Return or Enter inserts the selection at the cursor. Escape closes the picker.</li>"
        "<li><b>Theme picker:</b> use the arrow keys and Return to choose a theme, or Escape to cancel.</li>"
        "<li><b>Composer:</b> choose a suggested newsgroup with the arrows and Enter. Escape dismisses an open suggestion list or cancels a dialog. Scout keeps a recoverable draft.</li></ul>"
        "<a name='reading'></a><h2>Reading, threads and tabs</h2><p>Scout threads articles by References and In-Reply-To. The Thread column shows "
        "the total articles in a conversation, including its root. A standalone unread article has a filled circle; a read article has a hollow circle. "
        "Click a thread count to expand its replies. Use <b>Headers</b> to expand or collapse the article’s source headers.</p>"
        "<p>Click <b>Date</b> to reverse date sorting. <b>View → Filter by Posting Date…</b> filters cached headers by local calendar dates; clear it to restore the previous view. "
        "Read state is saved locally and shared between cached crossposts with the same Message-ID. Retrieving headers does not mark old articles unread.</p>"
        "<p><b>View → New Reader Tab</b> opens an independent reader. Group and article context menus can open items in a new tab. "
        "Tabs, selected articles, filters and scroll positions are restored after a normal quit. <b>Zoom Article</b> hides or shows the article list.</p>"
        "<a name='retrieval'></a><h2>Subscriptions and retrieval</h2><p>Subscriptions and cached articles are scoped to their saved server. "
        "Hover over a group to see its server count. Right-click the heading and choose Show Server Count to toggle the column independently in All groups and Subscriptions only. By default it appears in All groups. The Server column shows the last count reported by GROUP. A ~ marks an estimate from the server directory, which can include expired articles. Connecting refreshes subscribed headers in the background. Use <b>Get New Headers</b> for the selected group or <b>Refresh Subscribed Headers</b> for all subscriptions. "
        "The normal refresh advances from the saved retrieval position; it is separate from explicitly fetching older headers.</p>"
        "<p><b>Server → Retrieve Headers…</b> can sample a recent number, the last N calendar days, or an inclusive date range. "
        "Date retrieval may scan a large server range and take time. <b>All</b> includes cached read articles; <b>Unread</b> hides them. "
        "In Settings → Reading you can enable or disable single-letter shortcuts. N opens the next unread article and J the next unread thread. Use <b>View → Task Manager</b> for progress. Status counts identify articles hidden by filters or killfiles.</p>"
        "<h2>Scoring and killfiles</h2><p><b>View → Scoring Rules…</b> supports Subject, Author, Group, Message-ID, header, Bytes, Lines and Body rules. "
        "Contains, Exact, Wildcard and Regex matching are case-insensitive. Specific header names omit the colon. Rules can be global or group-specific. "
        "Use this dialog to edit or remove a killfile or ignore-subthread rule. Hiding an article does not delete the server’s copy.</p>"
        "<a name='posting'></a><h2>Posting, replies and attachments</h2><p><b>Post → New Post…</b> creates a public article; <b>Follow Up to Newsgroup</b> preserves threading. "
        "A crosspost reply offers the original destinations or a single group and accounts for Followup-To. <b>Reply by Email</b> uses the configured mail handoff for a private reply.</p>"
        "<p>The Newsgroups field completes from your subscriptions only, including comma-separated crosspost destinations. "
        "Use <b>Emoji</b> to browse 3,972 offline tiles, including skin tones, flags and recently used emoji. Choose <b>Reflow</b> to wrap ordinary prose to 72 columns. <b>Preview</b> renders Markdown locally; <b>Preview source…</b> shows the outgoing article and UTF-8 headers. "
        "Spelling options and dictionaries are in Configure.</p>"
        "<p><b>Attach File…</b> adds one file, posted using yEnc. Files larger than 256 KiB are split into numbered articles. Keep the original file accessible while a draft or retry needs it. "
        "In Settings → Reading, enable <b>Remember collapsed branches</b> to keep folded replies closed after refresh or restart. "
        "Click a branch to reopen it, or right-click and choose <b>Expand Whole Thread</b> to clear every fold in the thread.</p>"
        "<p>Right-click an article and choose <b>Make Thread Available Offline</b>, or right-click a group and choose "
        "<b>Make Unread Articles Available Offline</b>. You can keep reading or cancel while bodies download. "
        "Ready offline means the selected text articles are cached. Open them normally when disconnected.</p><p>"
        "<b>Article → Save Decoded Binary…</b> saves a valid attachment and can fetch multipart segments using cached group headers; retrieve missing headers first if parts cannot be found. If a cached part is damaged, select it and choose <b>Article → Fetch/Refresh Selected Body</b> before retrying.</p>"
        "<p>Scout saves a draft before sending and can reconnect when needed. Confirmed server acceptance clears the draft. Open <b>View → Outbox and Sent</b> for the outgoing source, posting identity, groups, and delivery status. View on Server looks up the article by Message-ID. "
        "If Scout reports uncertain delivery, check the group before retrying to avoid a duplicate.</p>"
        "<a name='folders'></a><h2>Saved articles and routing</h2><p>Right-click an article and choose <b>Save to Folder</b>, or use "
        "<b>Article → Save Open Article to Folder…</b>, including for a Message-ID lookup. Click the sidebar’s Newsgroups heading to switch to <b>Saved Articles</b>. "
        "Select a folder to read it in the main window. Right-click to create a subfolder, rename, or import EML, NWS or mbox articles. Drag a folder onto its new parent or drop in empty space to move it to the root. A collapsed folder includes unread articles from its descendants.</p>"
        "<p>Saved copies retain their body and headers for offline reading. The folder reader can copy or move an article to another folder. "
        "A folder’s <b>Routing Rules…</b> can file downloaded bodies by subject, author or source group. Rules do not retroactively file old articles or file header-only downloads.</p>"
        "<a name='profiles'></a><h2>Servers and posting profiles</h2><p>In <b>Server → Configure</b>, Servers stores connections and assigns each a posting profile. "
        "Profiles edits your posting identity independently of the connected server, including multiline signature and reply introduction. "
        "Deleting a connection retains cached articles and identities. Deleting an assigned profile requires a replacement.</p>"
        "<p>Reply introductions accept {name}, {author}, {email}, {subject}, {message-id}, {date}, {time} and {timezone}. "
        "Date codes include %d (day), %m (month), %Y (year), %y (short year), %H/%I (hour), %M (minute), %S (second), %p (AM/PM), %z (offset), "
        "%a/%A (weekday), %b/%B (month name), and %% (percent). Dates use the original article’s timezone. A blank introduction disables it.</p>"
        "<p>Use the server’s documented host, port and TLS settings; implicit TLS commonly uses port 563. Proxy settings are per connection. "
        "Configure also includes interface language and writing preferences.</p>"
        "<a name='themes'></a><h2>Themes and appearance</h2><p><b>T</b> or <b>View → Switch Theme…</b> opens the theme picker and preserves light/dark mode. "
        "<b>View → Dark Mode</b> switches appearance; its current shortcut is listed above. "
        "<b>Customize Theme…</b> edits colors, fonts, artwork, toolbar size and spacing. Install a theme JSON or theme ZIP; export a self-contained ZIP to share artwork too. "
        "The General page can remove a selected theme. Default remains available.</p>"
        "<a name='backup'></a><h2>Moving or backing up Scout</h2><p><b>Server → Export Settings and Library…</b> creates a passphrase-protected .scout-backup "
        "with preferences, saved credentials, cached and saved articles, tabs, themes and dictionary assets. "
        "Keep the backup and passphrase safe. <b>Restore Settings and Library…</b> validates the backup, then asks you to reopen Scout to use it. "
        "Fonts still depend on those installed on the destination computer.</p>"
        "<a name='trouble'></a><h2>Troubleshooting</h2><ul><li><b>No articles:</b> select All, clear text/date filters and inspect Scoring Rules. "
        "Use Retrieve Headers for older articles; G only requests new headers.</li>"
        "<li><b>Connection or login error:</b> check the selected server, username, saved password, port, TLS and proxy. "
        "Use <b>Help → Open Log Folder</b> and include the exact error and Scout version in a report; do not share passwords.</li>"
        "<li><b>Missing body or binary part:</b> the server may no longer retain it. Refresh the selected body or retrieve the relevant headers before retrying a multipart download.</li>"
        "<li><b>Slow retrieval:</b> watch Task Manager; large date scans and server response times can take longer.</li></ul>");
    help->setHtml(helpHtml);
    if (openKeyboardReference) QTimer::singleShot(0, help, [help] { help->scrollToAnchor(QStringLiteral("keys")); });
    auto *result = new QLabel(&dialog); result->setText(tr("Type to search this guide."));
    connect(search, &QLineEdit::textChanged, &dialog, [help, result](const QString &text) {
        const auto query = text.trimmed();
        if (query.isEmpty()) { result->setText(QObject::tr("Type to search this guide.")); help->moveCursor(QTextCursor::Start); return; }
        help->moveCursor(QTextCursor::Start);
        const bool found = help->find(query);
        result->setText(found ? QObject::tr("Match found") : QObject::tr("No matching help found"));
    });
    connect(search, &QLineEdit::returnPressed, &dialog, [help, search, result] {
        const auto query = search->text().trimmed();
        if (query.isEmpty()) return;
        bool found = help->find(query);
        if (!found) { help->moveCursor(QTextCursor::Start); found = help->find(query); }
        result->setText(found ? QObject::tr("Match found") : QObject::tr("No matching help found"));
    });
    auto *updates = new QPushButton(tr("Check for Updates…"), &dialog); updates->setToolTip(tr("Open Scout's release page"));
    connect(updates, &QPushButton::clicked, &dialog, [] { QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/yodabytz/Scout/releases/latest"))); });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog); connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto *layout = new QVBoxLayout(&dialog); layout->addWidget(search); layout->addWidget(result); layout->addWidget(help); layout->addWidget(updates); layout->addWidget(buttons); layout->addWidget(linkStatus); dialog.exec();
}

void MainWindow::newPost()
{
    composePost(m_currentGroup, {}, {});
}

QString MainWindow::replyIntroduction() const
{
    ArticleHeader article = m_currentArticle.header;
    // Some servers emit Date headers with a non-standard but still
    // parseable spelling.  The overview parser may leave header.date invalid;
    // recover it from the stored raw headers before formatting a reply.
    if (!article.date.isValid()) {
        const auto fields = normalizedArticleFields(m_currentArticle.rawHeaders);
        QString rawDate = article.fields.value(QStringLiteral("date")).trimmed();
        if (rawDate.isEmpty()) rawDate = fields.value(QStringLiteral("date")).trimmed();
        if (rawDate.isEmpty()) {
            for (const auto &line : m_currentArticle.rawHeaders) {
                if (line.startsWith(QStringLiteral("Date:"), Qt::CaseInsensitive)) {
                    rawDate = line.mid(line.indexOf(QLatin1Char(':')) + 1).trimmed();
                    break;
                }
            }
        }
        if (!rawDate.isEmpty()) {
            article.date = parseArticleDate(rawDate);
        }
    }
    const QSettings settings;
    const QString server = settings.value("activeProfile", "Default").toString();
    const QString profileKey = "profiles/" + SettingsDialog::postingProfileForServer(server) + "/profile/replyIntroduction";
    // Keep introductions created by versions that stored the setting at the
    // top level.  A profile-specific value, including an explicitly blank
    // value, always wins over the legacy value.
    const QString pattern = settings.contains(profileKey)
        ? settings.value(profileKey).toString()
        : settings.value(QStringLiteral("profile/replyIntroduction"), defaultReplyIntroduction()).toString();
    const QString introduction = formatReplyIntroduction(pattern, article);
    return introduction.trimmed().isEmpty() ? QString() : introduction + QLatin1Char('\n');
}

void MainWindow::followUpToGroup()
{
    if (m_currentArticle.header.subject.isEmpty() || m_currentGroup.isEmpty()) {
        QMessageBox::information(this, tr("Follow Up"), tr("Select an article before following up to a newsgroup."));
        return;
    }
    if (!m_currentArticle.header.messageId.trimmed().startsWith(QLatin1Char('<')) || !m_currentArticle.header.messageId.trimmed().endsWith(QLatin1Char('>'))) {
        qCWarning(scoutUiLog) << "Cannot follow up: selected article has no valid Message-ID" << m_currentArticle.header.subject;
        QMessageBox::warning(this, tr("Cannot Follow Up"), tr("Scout cannot identify the parent article's Message-ID. Refresh the article headers and try again."));
        return;
    }
    const auto fields = normalizedArticleFields(m_currentArticle.rawHeaders);
    const auto field = [&](const QString &name) {
        return fields.value(name, m_currentArticle.header.fields.value(name));
    };
    const auto parseGroups = [](const QString &value) {
        QStringList groups;
        const QRegularExpression valid(QStringLiteral("^[a-z0-9+_-]+(?:\\.[a-z0-9+_-]+)*$"));
        for (const auto &part : value.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            const auto name = part.trimmed().toLower();
            if (valid.match(name).hasMatch() && !groups.contains(name)) groups.append(name);
        }
        return groups;
    };
    QStringList originalGroups = parseGroups(field(QStringLiteral("newsgroups")));
    if (originalGroups.isEmpty()) originalGroups = parseGroups(m_currentGroup);
    if (originalGroups.isEmpty()) return;
    const QString followup = field(QStringLiteral("followup-to")).trimmed();
    const bool emailRequested = followup.compare(QStringLiteral("poster"), Qt::CaseInsensitive) == 0;
    const auto suggestedGroups = emailRequested ? QStringList() : parseGroups(followup);
    const bool redirected = !suggestedGroups.isEmpty() && suggestedGroups != originalGroups;
    QString destination = originalGroups.join(QLatin1Char(','));
    const bool chooseDestination = originalGroups.size() > 1 || redirected || emailRequested;
    if (chooseDestination) {
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("crosspostReplyDialog"));
        dialog.setWindowTitle(tr("Choose reply destination"));
        auto *layout = new QVBoxLayout(&dialog);
        layout->setSpacing(12);
        auto *intro = new QLabel(tr("Where should this reply go?"), &dialog);
        intro->setWordWrap(true);
        layout->addWidget(intro);
        const auto groupLabel = [&](const QStringList &groups) {
            auto *label = new QLabel(groups.join(QStringLiteral(", ")), &dialog);
            label->setTextFormat(Qt::PlainText);
            label->setWordWrap(true);
            label->setTextInteractionFlags(Qt::TextSelectableByMouse);
            label->setContentsMargins(24, 0, 0, 4);
            layout->addWidget(label);
        };
        QRadioButton *email = nullptr;
        QRadioButton *suggested = nullptr;
        if (emailRequested) {
            email = new QRadioButton(tr("Reply privately by email (author’s request)"), &dialog);
            email->setObjectName(QStringLiteral("replyDestinationEmail"));
            email->setChecked(true);
            layout->addWidget(email);
        } else if (redirected) {
            suggested = new QRadioButton(tr("Use the author’s suggested groups"), &dialog);
            suggested->setObjectName(QStringLiteral("replyDestinationSuggested"));
            suggested->setChecked(true);
            layout->addWidget(suggested);
            groupLabel(suggestedGroups);
        }
        auto *all = new QRadioButton(originalGroups.size() > 1 ? tr("All original groups") : tr("Original group"), &dialog);
        all->setObjectName(QStringLiteral("replyDestinationAll"));
        all->setChecked(!emailRequested && !redirected);
        layout->addWidget(all);
        groupLabel(originalGroups);
        auto *one = new QRadioButton(tr("One group"), &dialog);
        one->setObjectName(QStringLiteral("replyDestinationOne"));
        layout->addWidget(one);
        QStringList choices = originalGroups;
        for (const auto &name : suggestedGroups) if (!choices.contains(name)) choices.append(name);
        auto *groups = new QComboBox(&dialog);
        groups->setObjectName(QStringLiteral("replyDestinationGroup"));
        groups->setAccessibleName(tr("Reply group"));
        groups->setEditable(true);
        groups->setInsertPolicy(QComboBox::NoInsert);
        groups->setToolTip(tr("Enter one or more groups, separated by commas"));
        groups->addItems(choices);
        groups->setCurrentText(m_currentGroup.trimmed().toLower());
        groups->setEnabled(false);
        connect(one, &QRadioButton::toggled, groups, &QWidget::setEnabled);
        layout->addWidget(groups);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        buttons->button(QDialogButtonBox::Ok)->setText(tr("Continue"));
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialog.resize(520, dialog.sizeHint().height());
        if (dialog.exec() != QDialog::Accepted) return;
        if (email && email->isChecked()) { replyByEmail(); return; }
        if (one->isChecked()) destination = groups->currentText().trimmed();
        else if (suggested && suggested->isChecked()) destination = suggestedGroups.join(QLatin1Char(','));
    }
    const auto subject = m_currentArticle.header.subject.startsWith(QStringLiteral("Re:"), Qt::CaseInsensitive) ? m_currentArticle.header.subject : QStringLiteral("Re: ") + m_currentArticle.header.subject;
    const auto quoted = replyIntroduction() + quoteText(stripQuotedSignature(QString::fromUtf8(m_currentArticle.body)));
    composePost(destination, subject, quoted, m_currentArticle.header.messageId, m_currentArticle.header.references, !chooseDestination, originalGroups, followup);
}

void MainWindow::composePost(const QString &initialGroup, const QString &initialSubject, const QString &initialBody,
                             const QString &replyToMessageId, const QString &replyToReferences, bool restoreDraftDestination,
                             const QStringList &originalGroups, const QString &requestedFollowup)
{
    if (!m_pendingDraftPrefix.isEmpty()) {
        setStatus(tr("Waiting for the server to confirm the previous post."));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Compose Usenet Post"));
    dialog.resize(1040, 740);
    auto *group = new NewsgroupEdit(subscribedGroups(), &dialog);
    group->setObjectName(QStringLiteral("composeNewsgroups"));
    group->setText(initialGroup);
    group->setPlaceholderText(tr("target.group"));
    auto *subject = new QLineEdit(&dialog);
    subject->setObjectName(QStringLiteral("composeSubject"));
    subject->setText(initialSubject);
    subject->setPlaceholderText(tr("Subject"));
    auto *body = new QTextEdit(&dialog);
    body->setAcceptRichText(false);
    body->setPlainText(initialBody);
    body->setPlaceholderText(tr("Write your plain-text post…"));
    body->setTabChangesFocus(false);
    body->setLineWrapMode(QTextEdit::FixedColumnWidth);
    body->setLineWrapColumnOrWidth(72);
    QTextOption composerWrap;
    composerWrap.setWrapMode(QTextOption::WordWrap);
    body->document()->setDefaultTextOption(composerWrap);

    QSettings settings;
    const auto profile = settings.value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString();
    const auto prefix = QStringLiteral("profiles/%1/").arg(SettingsDialog::postingProfileForServer(profile));

    // Keep one recoverable draft for this posting context. The timer writes
    // only to QSettings, so a crash or power loss cannot discard the editor.
    const auto draftHash = QCryptographicHash::hash(
        (profile + QLatin1Char('\n') + initialGroup + QLatin1Char('\n')
         + initialSubject + QLatin1Char('\n') + replyToMessageId).toUtf8(),
        QCryptographicHash::Sha256).toHex();
    const auto draftPrefix = QStringLiteral("drafts/%1/").arg(QString::fromLatin1(draftHash));
    auto &draftSettings = m_settings;
    const bool hasDraft = draftSettings.value(draftPrefix + QStringLiteral("hasContent"), false).toBool();
    if (hasDraft) {
        // A recovered draft must not silently undo a destination just chosen
        // in the crosspost prompt. Its subject and body remain recoverable.
        if (restoreDraftDestination)
            group->setText(draftSettings.value(draftPrefix + QStringLiteral("group"), initialGroup).toString());
        subject->setText(draftSettings.value(draftPrefix + QStringLiteral("subject"), initialSubject).toString());
        QString recoveredBody = draftSettings.value(draftPrefix + QStringLiteral("body"), initialBody).toString();
        // Older recovered replies could retain a generated introduction from
        // a previous profile setting (including the invalid "-- at :" form).
        // Refresh only that generated prefix; preserve the user's quoted text
        // and any edits made after it.
        if (!replyToMessageId.isEmpty() && !initialBody.isEmpty() && recoveredBody.startsWith(QStringLiteral("On "))) {
            const int firstQuote = recoveredBody.indexOf(QStringLiteral("> "));
            if (firstQuote > 0) recoveredBody = initialBody + recoveredBody.mid(firstQuote);
        }
        body->setPlainText(recoveredBody);
        dialog.setWindowTitle(tr("Compose Usenet Post — Recovered Draft"));
    }
    QString attachment = draftSettings.value(draftPrefix + "attachment").toString();
    auto *includeKey = new QAction(tr("Include my public key"), &dialog);
    auto *signPost = new QAction(tr("Sign article body"), &dialog);
    includeKey->setCheckable(true); signPost->setCheckable(true);
    const QString keyPreference = prefix + "profile/publicKeyInPosts";
    const auto keyChoice = settings.value(keyPreference).toString();
    const bool inherited = settings.value("writing/includePgpKey", false).toBool();
    const bool legacyOptOut = hasDraft && draftSettings.contains(draftPrefix + "includePgpKey")
        && !draftSettings.value(draftPrefix + "includePgpKey").toBool();
    includeKey->setChecked(keyChoice == "include" || (keyChoice.isEmpty() && inherited && !legacyOptOut));
    includeKey->setToolTip(tr("Remember this choice for the current posting profile."));
    signPost->setChecked(hasDraft && draftSettings.value(draftPrefix+"signPgp", false).toBool());
    QComboBox *followupTarget = nullptr;
    bool draftDirty = !hasDraft;
    auto saveDraft = [&, draftPrefix] {
        if (!draftDirty) return;
        draftDirty = false;
        const QString text = body->toPlainText();
        const bool hasContent = !group->text().trimmed().isEmpty()
            || !subject->text().trimmed().isEmpty()
            || !text.isEmpty() || !attachment.isEmpty();
        if (!hasContent) {
            if (draftSettings.contains(draftPrefix + "hasContent")) draftSettings.remove(draftPrefix);
            return;
        }
        auto &settings = draftSettings;
        settings.setValue(draftPrefix + QStringLiteral("hasContent"), true);
        settings.setValue(draftPrefix + QStringLiteral("group"), group->text());
        settings.setValue(draftPrefix + QStringLiteral("subject"), subject->text());
        settings.setValue(draftPrefix + QStringLiteral("body"), text);
        settings.setValue(draftPrefix + "attachment", attachment);
        if (followupTarget) settings.setValue(draftPrefix + "followupTarget", followupTarget->currentData());
        if (!keyChoice.isEmpty()) settings.remove(draftPrefix + "includePgpKey");
        settings.setValue(draftPrefix+"signPgp",signPost->isChecked());
        settings.setValue(draftPrefix + QStringLiteral("replyTo"), replyToMessageId);
        settings.setValue(draftPrefix + QStringLiteral("updated"), QDateTime::currentDateTimeUtc());
    };

    auto markdownToHtml = [](QString text) {
        text = text.toHtmlEscaped();
        text.replace(QRegularExpression(QStringLiteral("^### (.*)$"), QRegularExpression::MultilineOption), QStringLiteral("<h3>\\1</h3>"));
        text.replace(QRegularExpression(QStringLiteral("^## (.*)$"), QRegularExpression::MultilineOption), QStringLiteral("<h2>\\1</h2>"));
        text.replace(QRegularExpression(QStringLiteral("^# (.*)$"), QRegularExpression::MultilineOption), QStringLiteral("<h1>\\1</h1>"));
        text.replace(QRegularExpression(QStringLiteral("\\*\\*(.+?)\\*\\*")), QStringLiteral("<b>\\1</b>"));
        text.replace(QRegularExpression(QStringLiteral("(?<!\\*)\\*([^*\\n]+)\\*(?!\\*)")), QStringLiteral("<i>\\1</i>"));
        text.replace(QRegularExpression(QStringLiteral("`([^`]+)`")), QStringLiteral("<code>\\1</code>"));
        text.replace(QRegularExpression(QStringLiteral("(https?://[^\\s<]+)")), QStringLiteral("<a href=\"\\1\">\\1</a>"));
        text.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
        return QStringLiteral("<html><body style=\"font-family: sans-serif; line-height:1.35;\">%1</body></html>").arg(text);
    };

    const auto identity = settings.value(prefix + QStringLiteral("profile/realName")).toString().trimmed()
        + QStringLiteral(" <") + settings.value(prefix + QStringLiteral("profile/from")).toString().trimmed() + QStringLiteral(">");

    auto *details = new QGroupBox(tr("Post details"), &dialog);
    auto *form = new QFormLayout(details);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
    group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    subject->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    form->addRow(tr("Newsgroup:"), group);
    form->addRow(tr("Subject:"), subject);
    form->addRow(tr("Posting as:"), new QLabel(identity, details));

    if (!replyToMessageId.isEmpty())
        followupTarget = m_plugins->addFollowupReview(form, group, originalGroups, requestedFollowup,
                                                       draftSettings.value(draftPrefix + "followupTarget").toString());
    auto *message = new QGroupBox(tr("Message"), &dialog);
    auto *messageLayout = new QVBoxLayout(message);
    auto *editorTabs = new QTabWidget(message);
    auto *editorPage = new QWidget(editorTabs);
    auto *editorLayout = new QVBoxLayout(editorPage);
    editorLayout->setContentsMargins(0, 0, 0, 0);
    auto *editorTools = new QToolBar(editorPage);
    editorTools->setIconSize(QSize(16, 16));
    editorTools->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    editorTools->setStyleSheet(QStringLiteral("QToolButton { padding: 3px 7px; margin-right: 2px; min-height: 24px; }"));
    auto addEditorAction = [&editorTools](QStyle::StandardPixmap icon, const QString &label, const QString &tip) {
        auto *action = editorTools->addAction(editorTools->style()->standardIcon(icon), label);
        action->setToolTip(tip);
        return action;
    };
    auto *pgp = new QToolButton(editorTools);
    pgp->setText(tr("OpenPGP")); pgp->setPopupMode(QToolButton::InstantPopup);
    auto *pgpMenu = new QMenu(pgp);
    pgpMenu->addAction(includeKey); pgpMenu->addAction(signPost);
    pgp->setMenu(pgpMenu); editorTools->addWidget(pgp);
    auto *emojiAction = editorTools->addAction(QIcon(QStringLiteral(":/emoji/grinning.png")), tr("Emoji"));
    emojiAction->setObjectName("insertEmoji");
    emojiAction->setToolTip(tr("Insert an emoji at the cursor"));
    auto *wrapAction = addEditorAction(QStyle::SP_ArrowRight, tr("Reflow"), tr("Wrap ordinary prose to 72 columns"));
    auto *spellAction = addEditorAction(QStyle::SP_DialogApplyButton, tr("Spell Check"), tr("Check the selection, or the whole draft when nothing is selected"));
    auto *previewAction = addEditorAction(QStyle::SP_FileDialogDetailedView, tr("Preview"), tr("Preview Markdown without changing the plain-text post"));
    editorLayout->addWidget(editorTools);
    editorLayout->addWidget(body, 1);
    editorTabs->addTab(editorPage, tr("Edit"));
    auto *linkStatus = dialogLinkStatus(&dialog);
    auto *markdownPreview = new LinkPreviewBrowser(linkStatus, editorTabs);
    markdownPreview->setOpenExternalLinks(true);
    editorTabs->addTab(markdownPreview, tr("Markdown Preview"));
    messageLayout->addWidget(editorTabs);
    connect(editorTabs, &QTabWidget::currentChanged, &dialog, [body, markdownPreview, markdownToHtml](int tab) {
        if (tab == 1) markdownPreview->setHtml(markdownToHtml(body->toPlainText()));
    });
    auto *draftTimer = new QTimer(&dialog);
    draftTimer->setSingleShot(true);
    draftTimer->setInterval(750);
    connect(draftTimer, &QTimer::timeout, &dialog, saveDraft);
    auto scheduleDraftSave = [draftTimer, &draftDirty] { draftDirty = true; draftTimer->start(); };
    if (followupTarget) connect(followupTarget, &QComboBox::currentIndexChanged, &dialog, scheduleDraftSave);
    connect(includeKey, &QAction::toggled, &dialog, [&](bool checked) {
        settings.setValue(keyPreference, checked ? QStringLiteral("include") : QStringLiteral("omit"));
        scheduleDraftSave();
    });
    connect(signPost, &QAction::toggled, &dialog, scheduleDraftSave);
    connect(group, &QLineEdit::textChanged, &dialog, scheduleDraftSave);
    connect(subject, &QLineEdit::textChanged, &dialog, scheduleDraftSave);
    connect(body, &QTextEdit::textChanged, &dialog, scheduleDraftSave);
    connect(previewAction, &QAction::triggered, &dialog, [editorTabs] { editorTabs->setCurrentIndex(1); });
    m_plugins->composerOpened(body, editorTools);
    installComposerSpelling(body, spellAction, draftPrefix);
    connect(emojiAction, &QAction::triggered, &dialog, [body, &dialog] {
        const auto emoji = chooseEmoji(&dialog);
        if (!emoji.isEmpty()) body->insertPlainText(emoji);
        body->setFocus();

    });
    connect(wrapAction, &QAction::triggered, &dialog, [body] {
        body->setPlainText(wrapTextAtColumns(body->toPlainText(), 72));
    });
    auto *count = new QLabel(message);
    count->setAlignment(Qt::AlignRight);
    messageLayout->addWidget(count);
    connect(body, &QTextEdit::textChanged, &dialog, [body, count] {
        count->setText(QObject::tr("%1 characters").arg(body->toPlainText().size()));
    });
    count->setText(tr("%1 characters").arg(body->toPlainText().size()));

    const QByteArray textPostId = "<" + QUuid::createUuid().toString(QUuid::WithoutBraces).toLatin1() + "@scout.invalid>";
    auto buildArticle = [&, this](QByteArray *result, QString *error) {
        const auto destination = group->text().trimmed();
        const auto title = subject->text().trimmed();
        const auto address = settings.value(prefix + QStringLiteral("profile/from")).toString().trimmed();
        const auto realName = settings.value(prefix + QStringLiteral("profile/realName")).toString().trimmed();
        if (destination.isEmpty() || title.isEmpty()) {
            *error = tr("A newsgroup and subject are required.");
            return false;
        }
        if (address.isEmpty()) {
            *error = tr("Configure a From address in Server → Configure → Profiles first.");
            return false;
        }

        const QRegularExpression fieldName(QStringLiteral("^[A-Za-z0-9!#$%&'*+\\-.^_`|~]+$"));
        const QSet<QString> generated = {
            QStringLiteral("from"), QStringLiteral("newsgroups"), QStringLiteral("subject"), QStringLiteral("date"),
            QStringLiteral("message-id"), QStringLiteral("references"), QStringLiteral("in-reply-to"),
            QStringLiteral("followup-to"), QStringLiteral("x-face"), QStringLiteral("user-agent"),
            QStringLiteral("mime-version"), QStringLiteral("content-type"), QStringLiteral("content-transfer-encoding"),
            QStringLiteral("path"), QStringLiteral("xref"), QStringLiteral("lines"), QStringLiteral("bytes")
        };
        QSet<QString> names;
        const int customHeaderCount = settings.beginReadArray(prefix + QStringLiteral("profile/customHeaders"));
        for (int i = 0; i < customHeaderCount; ++i) {
            settings.setArrayIndex(i);
            const auto name = settings.value(QStringLiteral("name")).toString().trimmed();
            const auto value = settings.value(QStringLiteral("value")).toString();
            if (!fieldName.match(name).hasMatch()) {
                *error = tr("Header names must contain only valid ASCII field characters: %1").arg(name);
                settings.endArray();
                return false;
            }
            const auto foldedName = name.toLower();
            if (generated.contains(foldedName)) {
                *error = tr("%1 is generated by Scout and cannot be overridden here.").arg(name);
                settings.endArray();
                return false;
            }
            if (names.contains(foldedName)) {
                *error = tr("The custom header %1 appears more than once.").arg(name);
                settings.endArray();
                return false;
            }
            if (value.contains(QRegularExpression(QStringLiteral("[\\r\\n\\0]")))) {
                *error = tr("Header values cannot contain line breaks or NUL characters.");
                settings.endArray();
                return false;
            }
            names.insert(foldedName);
        }
        settings.endArray();

        const auto from = realName.isEmpty() ? address : QStringLiteral("%1 <%2>").arg(realName, address);
        // QTextEdit's fixed-column mode is visual only. Apply the same
        // formatter to the transmitted article so pasted or recovered drafts
        // also wrap at 72 columns, always at whitespace and never mid-word.
        QString bodyText = wrapTextAtColumns(body->toPlainText(), 72);
        const auto signature = settings.value(prefix + QStringLiteral("profile/signature")).toString();
        if (!signature.trimmed().isEmpty()) {
            if (!bodyText.isEmpty() && !bodyText.endsWith(QLatin1Char('\n'))) bodyText += QLatin1Char('\n');
            bodyText += QStringLiteral("\n-- \n") + signature;
        }
        if (includeKey->isChecked() || signPost->isChecked()) {
            if (!attachment.isEmpty()) {
                *error = tr("Inline OpenPGP applies to text posts. Disable the OpenPGP options or remove the binary attachment.");
                return false;
            }
            QByteArray bytes = bodyText.toUtf8();
            if (!OpenPgp::prepare(&dialog, bytes, settings.value(prefix+"profile/pgpFingerprint").toString(),
                                  address, includeKey->isChecked(), signPost->isChecked(), error)) return false;
            bodyText = QString::fromUtf8(bytes);
        }
        QStringList lines = bodyText.replace(QStringLiteral("\r\n"), QStringLiteral("\n"))
            .replace(QLatin1Char('\r'), QLatin1Char('\n')).split(QLatin1Char('\n'));
        for (auto &line : lines) if (line.startsWith(QLatin1Char('.'))) line.prepend(QLatin1Char('.'));

        QByteArray article;
        if (attachment.isEmpty()) article += "Message-ID: " + textPostId + "\r\n";
        article += "From: " + from.toUtf8() + "\r\n";
        article += "Newsgroups: " + destination.toUtf8() + "\r\n";
        article += "Subject: " + title.toUtf8() + "\r\n";
        article += "Date: " + QDateTime::currentDateTimeUtc().toString(Qt::RFC2822Date).toUtf8() + "\r\n";
        if (!replyToMessageId.trimmed().isEmpty()) {
            QStringList references;
            for (const auto &reference : replyToReferences.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
                if (reference.startsWith(QLatin1Char('<')) && reference.endsWith(QLatin1Char('>'))) references << reference;
            if (!references.contains(replyToMessageId.trimmed())) references << replyToMessageId.trimmed();
            article += "References: " + references.join(QLatin1Char(' ')).toUtf8() + "\r\n";
            article += "In-Reply-To: " + replyToMessageId.trimmed().toUtf8() + "\r\n";
            const auto target = followupTarget ? followupTarget->currentData().toString() : QString();
            article += "Followup-To: " + (target.isEmpty() ? destination : target).toUtf8() + "\r\n";
        }
        const auto organization = settings.value(prefix + "profile/organization").toString().trimmed();
        if (organization.contains(QRegularExpression(QStringLiteral("[\\r\\n\\0]")))) {
            *error = tr("Organization must fit on one header line.");
            return false;
        }
        if (!organization.isEmpty() && !names.contains("organization"))
            article += "Organization: " + organization.toUtf8() + "\r\n";
        const auto xface = settings.value(prefix + QStringLiteral("profile/xface")).toString().trimmed();
        if (!xface.isEmpty()) article += "X-Face: " + xface.toUtf8() + "\r\n";
        article += "User-Agent: Scout/" SCOUT_VERSION_STRING "\r\n";
        // NNTP posts are UTF-8 whenever the composer contains non-ASCII text.
        // Declare the encoding explicitly so readers do not guess a legacy
        // charset when displaying accented characters or emoji.
        article += "MIME-Version: 1.0\r\n";
        article += "Content-Type: text/plain; charset=UTF-8\r\n";
        article += "Content-Transfer-Encoding: 8bit\r\n";
        const int headerCount = settings.beginReadArray(prefix + QStringLiteral("profile/customHeaders"));
        for (int i = 0; i < headerCount; ++i) {
            settings.setArrayIndex(i);
            const auto name = settings.value(QStringLiteral("name")).toString().trimmed();
            const auto value = settings.value(QStringLiteral("value")).toString();
            if (!value.isEmpty()) article += name.toUtf8() + ": " + value.toUtf8() + "\r\n";
        }
        settings.endArray();
        article += "\r\n" + lines.join(QStringLiteral("\r\n")).toUtf8() + "\r\n";
        *result = article;
        return true;
    };

    auto *preview = new QPushButton(tr("Preview source…"), &dialog);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Ok, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Post"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(10);
    layout->addWidget(details);
    layout->addWidget(message, 1);
    auto *footer = new QHBoxLayout;
    auto *attach = new QPushButton(tr("Attach File…"), &dialog);
    attach->setObjectName("attachFile");
    auto *attached = new QLabel(&dialog);
    attached->setTextFormat(Qt::PlainText);
    auto *removeAttachment = new QPushButton(tr("Remove"), &dialog);
    auto updateAttachment = [&] {
        attached->setText(QFileInfo(attachment).fileName());
        attached->setToolTip(attachment);
        attached->setVisible(!attachment.isEmpty());
        removeAttachment->setVisible(!attachment.isEmpty());
    };
    connect(attach, &QPushButton::clicked, &dialog, [&] {
        const auto path = QFileDialog::getOpenFileName(&dialog, tr("Attach File"));
        if (path.isEmpty()) return;
        attachment = path;
        if (subject->text().trimmed().isEmpty()) subject->setText(QFileInfo(path).fileName());
        updateAttachment();
        scheduleDraftSave();
    });
    connect(removeAttachment, &QPushButton::clicked, &dialog, [&] {
        attachment.clear();
        updateAttachment();
        scheduleDraftSave();
    });
    updateAttachment();
    footer->addWidget(attach);
    footer->addWidget(attached);
    footer->addWidget(removeAttachment);
    footer->addWidget(preview);
    footer->addStretch(1);
    bool routeAccepted = false;
    auto *routeBox = new QWidget(&dialog);
    auto *routeLayout = new QHBoxLayout(routeBox);
    routeLayout->setContentsMargins(0, 0, 0, 0);
    auto rebuildRoutes = [&] {
        while (auto *child = routeLayout->takeAt(0)) { child->widget()->deleteLater(); delete child; }
        const auto routes = m_plugins->postingRoutes();
        routeBox->setVisible(!routes.isEmpty());
        for (const auto &manifest : routes) {
            const auto routeName = manifest["name"].toString();
            auto *button = new QPushButton(tr("Send via %1…").arg(routeName), routeBox);
            button->setAutoDefault(false);
            button->setObjectName("postingRouteButton");
            routeLayout->addWidget(button);
            connect(button, &QPushButton::clicked, &dialog, [&, manifest, routeName] {
                if (!m_plugins->postingRoutes().contains(manifest)) return;
                if (!attachment.isEmpty()) {
                    QMessageBox::information(&dialog, routeName, tr("Remove the attachment to send a plain-text article via this route."));
                    return;
                }
                saveDraft();
                draftSettings.setValue(draftPrefix + "chosenRoute", routeName);
                draftSettings.sync();
                const auto connectionPrefix = QStringLiteral("profiles/%1/proxy/").arg(profile);
                const auto proxyValue = [&](const QString &key, const QVariant &fallback) {
                    return settings.value(connectionPrefix + key, settings.value("proxy/" + key, fallback));
                };
                RouteDraft draft;
                draft.groups = group->text();
                draft.subject = subject->text();
                draft.body = body->toPlainText();
                if (!replyToMessageId.isEmpty()) {
                    // Remove the regular profile’s generated reply introduction from the
                    // route copy; the quoted content remains visible for review.
                    const auto intro = replyIntroduction();
                    const QString quotedPrefix = intro + "> ";
                    if (!intro.isEmpty() && initialBody.startsWith(quotedPrefix)) {
                        if (draft.body.startsWith(quotedPrefix)) draft.body.remove(0, intro.size());
                        else draft.body.replace("\n" + quotedPrefix, "\n> ");
                    }
                }
                draft.settingsPrefix = draftPrefix;
                for (const auto &field : {"from","realName","signature","pgpFingerprint","xface"})
                    draft.identityMarkers << settings.value(prefix + "profile/" + field).toString().trimmed();
                draft.proxyType = proxyValue("type", "none").toString();
                draft.proxyHost = proxyValue("host", "").toString();
                draft.proxyPort = proxyValue("port", 1080).toInt();
                const auto receipt = reviewPostingRoute(&dialog, manifest, draft);
                if (!receipt.accepted) return;
                routeAccepted = true;
                draftTimer->stop();
                draftSettings.remove(draftPrefix);
                draftSettings.sync();
                const int row = m_tasks->rowCount();
                m_tasks->insertRow(row);
                m_tasks->setItem(row, 0, new QTableWidgetItem(routeName));
                m_tasks->setItem(row, 1, new QTableWidgetItem(tr("Accepted by server")));
                m_tasks->setItem(row, 2, new QTableWidgetItem(group->text() + " " + receipt.messageId));
                setStatus(tr("%1 accepted the article for %2. %3").arg(QUrl(manifest["server"].toString()).host(), group->text(), receipt.messageId));
                dialog.accept();
            });
        }
    };
    rebuildRoutes();
    connect(m_plugins, &PluginHost::pluginsChanged, &dialog, rebuildRoutes);
    footer->addWidget(routeBox);
    footer->addWidget(buttons);
    layout->addLayout(footer);
    layout->addWidget(linkStatus);
    linkStatus->hide();
    connect(editorTabs, &QTabWidget::currentChanged, linkStatus, [linkStatus](int tab) { linkStatus->setVisible(tab == 1); });
    connect(preview, &QPushButton::clicked, &dialog, [&, this] {
        QByteArray article;
        QString error;
        if (!buildArticle(&article, &error)) {
            QMessageBox::warning(&dialog, tr("Cannot preview source"), error);
            return;
        }
        QDialog sourceDialog(&dialog);
        sourceDialog.setWindowTitle(tr("Outgoing article source"));
        sourceDialog.resize(760, 620);
        auto *sourceLayout = new QVBoxLayout(&sourceDialog);
        auto *source = new QPlainTextEdit(&sourceDialog);
        source->setReadOnly(true);
        source->setPlainText(QString::fromUtf8(article));
        if (!attachment.isEmpty()) source->appendPlainText(tr("[Attached file: %1. Posted using yEnc.]").arg(QFileInfo(attachment).fileName()));
        source->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        sourceLayout->addWidget(source);
        auto *close = new QDialogButtonBox(QDialogButtonBox::Close, &sourceDialog);
        sourceLayout->addWidget(close);
        connect(close, &QDialogButtonBox::rejected, &sourceDialog, &QDialog::reject);
        sourceDialog.exec();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(&dialog, &QDialog::rejected, &dialog, saveDraft);
    QByteArray article;
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&, this] {
        const auto lastRoute = draftSettings.value(draftPrefix + "chosenRoute").toString();
        if (!lastRoute.isEmpty() && QMessageBox::question(&dialog, tr("Use your regular posting identity?"),
                tr("This draft was opened in %1. Regular Post uses %2 and your usual headers. Continue with regular posting?")
                    .arg(lastRoute, identity), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        if (draftSettings.contains(draftPrefix + "unconfirmedRoute") &&
            QMessageBox::question(&dialog, tr("Delivery unconfirmed"), tr("A previous copy may already be on the server. Send again?"),
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        QString error;
        if (draftSettings.value(draftPrefix+"checkDelivery").toBool() &&
            QMessageBox::question(&dialog,tr("Send Again?"),tr("The previous attempt may already be on the server. Send again?"),
                                  QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes) return;
        if (!buildArticle(&article, &error)) {
            QMessageBox::warning(&dialog, tr("Cannot post"), error);
            return;
        }
        if (!attachment.isEmpty()) {
            QFile probe(attachment);
            if (!QFileInfo(attachment).isFile() || !probe.open(QIODevice::ReadOnly)) {
                QMessageBox::warning(&dialog, tr("Cannot post"), tr("The attachment cannot be opened. Choose the file again."));
                return;
            }
        }
        dialog.accept();
    });
    if (dialog.exec() != QDialog::Accepted) return;

    if (routeAccepted) return;
    int saved = settings.beginReadArray(prefix + QStringLiteral("profile/customHeaders"));
    settings.endArray();
    qCInfo(scoutUiLog) << "Posting article with" << saved << "custom headers" << group->text().trimmed();
    saveDraft();
    draftSettings.sync();
    if (!m_client->connectionFactory()) {
        SettingsDialog connection(this);
        if (connection.host().isEmpty()) { setStatus(tr("Configure a server before posting. Draft saved.")); return; }
        startConnection(connection);
    }
    if (!attachment.isEmpty()) {
        m_uploadFile.setFileName(attachment);
        if (!m_uploadFile.open(QIODevice::ReadOnly)) {
            setStatus(tr("Cannot open attachment. Draft saved."));
            return;
        }
        m_uploadSize = m_uploadFile.size();
        m_uploadModified = QFileInfo(attachment).lastModified();
        const auto parts = qMax<qint64>(1, m_uploadSize / yencPartSize + (m_uploadSize % yencPartSize != 0));
        if (parts > std::numeric_limits<int>::max()) {
            m_uploadFile.close();
            setStatus(tr("This file has too many parts. Draft saved."));
            return;
        }
        m_uploadTotal = static_cast<int>(parts);
        const QStringList context{attachment, QString::number(m_uploadSize), m_uploadModified.toString(Qt::ISODateWithMs),
                                  group->text(), subject->text(), serverScopeId()};
        if (draftSettings.value(draftPrefix + "uploadContext").toStringList() != context) {
            draftSettings.setValue(draftPrefix + "uploadContext", context);
            draftSettings.setValue(draftPrefix + "uploadId", QUuid::createUuid().toString(QUuid::WithoutBraces));
            draftSettings.setValue(draftPrefix + "confirmedParts", 0);
        }
        m_uploadId = draftSettings.value(draftPrefix + "uploadId").toString();
        m_uploadPart = 1 + qBound(0, draftSettings.value(draftPrefix + "confirmedParts").toInt(), m_uploadTotal - 1);
        m_uploadArticle = article;
        draftSettings.sync();
        m_pendingDraftPrefix = draftPrefix;
        postNextFilePart();
        return;
    }
    m_pendingDraftPrefix = draftPrefix;
    m_activity->setRange(0, 0);
    setStatus((m_client->isConnected() ? tr("Posting to %1…") : tr("Connecting to post to %1…")).arg(group->text().trimmed()));
    submitPost(article);
}

void MainWindow::submitPost(const QByteArray &article)
{
    const auto headers = article.left(article.indexOf("\r\n\r\n"));
    Database::PostRecord post;
    post.scope = serverScopeId();
    post.server = m_settings.value("activeProfile","Default").toString();
    post.identity = QString::fromUtf8(mimeHeader(headers,"From"));
    post.groups = QString::fromUtf8(mimeHeader(headers,"Newsgroups"));
    post.subject = QString::fromUtf8(mimeHeader(headers,"Subject"));
    post.messageId = QString::fromUtf8(mimeHeader(headers,"Message-ID"));
    const QByteArray source = article.endsWith("\r\n") ? article : article + "\r\n";
    m_postHistoryId = m_database->recordPost(post,source);
    if (!m_postHistoryId) {
        m_uploadFile.close();
        m_pendingDraftPrefix.clear();
        m_activity->setRange(0,1);
        m_activity->setValue(0);
        setStatus(tr("Could not save the outgoing article. Draft kept. Nothing sent."));
        return;
    }
    // A crash after writing the body can leave no final response. A recovered
    // draft must ask before resending that attempt.
    if (!m_pendingDraftPrefix.isEmpty()) {
        m_settings.setValue(m_pendingDraftPrefix+"checkDelivery",true);
        m_settings.sync();
    }
    emit postingHistoryChanged();
    m_client->post(source);
}

void MainWindow::showPostingHistory()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Outbox and Sent"));
    dialog.resize(870,560);
    auto *layout = new QVBoxLayout(&dialog);
    auto *split = new QSplitter(Qt::Vertical,&dialog);
    layout->addWidget(split);
    auto *list = new QTreeWidget(split);
    list->setRootIsDecorated(false);
    list->setHeaderLabels({tr("Subject"),tr("Delivery"),tr("Server"),tr("Date")});
    list->header()->setSectionResizeMode(0,QHeaderView::Stretch);
    auto *preview = new QPlainTextEdit(split);
    preview->setReadOnly(true);
    preview->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto *details = new QLabel(&dialog);
    details->setTextFormat(Qt::PlainText);
    details->setWordWrap(true);
    details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(details);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close,&dialog);
    auto *older = buttons->addButton(tr("Show Older"),QDialogButtonBox::ActionRole);
    auto *save = buttons->addButton(tr("Save Outgoing Source…"),QDialogButtonBox::ActionRole);
    auto *view = buttons->addButton(tr("View on Server"),QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QVector<Database::PostRecord> rows;
    auto selected = [&]() -> Database::PostRecord {
        const int index = list->indexOfTopLevelItem(list->currentItem());
        return rows.value(index);
    };
    auto showSelected = [&] {
        const auto row = selected();
        constexpr int previewLimit = 256*1024;
        const auto source = m_database->postSource(row.id,previewLimit+1);
        preview->setPlainText(QString::fromUtf8(source.left(previewLimit)));
        if (source.size()>previewLimit) preview->appendPlainText(tr("[Preview truncated. Save Outgoing Source for the full article.]"));
        details->setText(row.id ? tr("From: %1\nNewsgroups: %2\nMessage-ID: %3").arg(row.identity,row.groups,row.messageId)
                + (row.detail.isEmpty() ? QString() : "\n"+row.detail) : tr("Articles appear here when you send them."));
        save->setEnabled(row.id!=0);
        view->setEnabled(isValidMessageId(row.messageId) && row.id!=m_postHistoryId &&
                         (m_pendingDraftPrefix.isEmpty() || row.scope==serverScopeId()) &&
                         scopeForProfile(row.server)==row.scope &&
                         m_settings.value("profileNames",QStringList{"Default"}).toStringList().contains(row.server));
    };
    auto load = [&](bool append) {
        const auto previous = selected().id;
        QSignalBlocker block(list);
        if (!append) { list->clear(); rows.clear(); }
        const auto page = m_database->postHistory(rows.isEmpty() ? 0 : rows.last().id);
        for (const auto &row : page) {
            rows.append(row);
            QString state = tr("Delivery unknown");
            if (row.state=="accepted") state=tr("Accepted");
            else if (row.state=="failed") state=tr("Not sent");
            else if (row.state=="pending" && row.id==m_postHistoryId) state=tr("Sending");
            auto *item = new QTreeWidgetItem(list,{row.subject,state,SettingsDialog::serverDisplayName(row.server),
                QLocale().toString(QDateTime::fromString(row.created,Qt::ISODate).toLocalTime(),QLocale::ShortFormat)});
            if (row.id==previous) list->setCurrentItem(item);
        }
        older->setEnabled(page.size()==100);
        if (!list->currentItem()) list->setCurrentItem(list->topLevelItem(0));
        showSelected();
    };
    connect(list,&QTreeWidget::currentItemChanged,&dialog,showSelected);
    connect(older,&QPushButton::clicked,&dialog,[&] { load(true); });
    connect(this,&MainWindow::postingHistoryChanged,&dialog,[&] { load(false); },Qt::QueuedConnection);
    connect(save,&QPushButton::clicked,&dialog,[&] {
        const auto row = selected();
        const auto path = QFileDialog::getSaveFileName(&dialog,tr("Save Outgoing Source"),"post.nws",tr("News article (*.nws);;All files (*)"));
        if (path.isEmpty()) return;
        const auto bytes = m_database->postSource(row.id);
        QSaveFile file(path);
        if (bytes.isEmpty() || !file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
            QMessageBox::warning(&dialog,tr("Save Outgoing Source"),tr("Could not save the outgoing source."));
    });
    connect(view,&QPushButton::clicked,&dialog,&QDialog::accept);
    load(false);
    if (dialog.exec()!=QDialog::Accepted) return;
    const auto row = selected();
    if (!isValidMessageId(row.messageId) || scopeForProfile(row.server)!=row.scope) return;
    switchProfile(row.server);
    if (!m_client->connectionFactory()) {
        SettingsDialog connection(this);
        startConnection(connection);
        if (!m_client->connectionFactory()) return;
    }
    openMessageId(row.messageId,true,row.groups.section(',',0,0).trimmed());
}

void MainWindow::postNextFilePart()
{
    const QFileInfo info(m_uploadFile.fileName());
    const qint64 offset = qint64(m_uploadPart - 1) * yencPartSize;
    const qint64 count = qMin(yencPartSize, m_uploadSize - offset);
    QByteArray bytes;
    if (info.size() != m_uploadSize || info.lastModified() != m_uploadModified ||
        !m_uploadFile.seek(offset) || (bytes = m_uploadFile.read(count)).size() != count) {
        m_uploadFile.close();
        m_pendingDraftPrefix.clear();
        setStatus(tr("Attachment changed or could not be read. Posting stopped and the draft was kept."));
        return;
    }
    QString filename = info.fileName();
    filename.replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")), "_");
    QByteArray article = m_uploadArticle;
    const auto subjectEnd = article.indexOf("\r\n", article.indexOf("\r\nSubject: ") + 2);
    article.insert(subjectEnd, " [" + m_uploadId.left(8).toLatin1() + "] \"" + filename.toUtf8() + "\" yEnc (" +
                   QByteArray::number(m_uploadPart) + "/" + QByteArray::number(m_uploadTotal) + ")");
    const auto end = article.indexOf("\r\n\r\n");
    auto headers = article.left(end);
    headers.replace("Content-Type: text/plain; charset=UTF-8", "Content-Type: application/octet-stream");
    headers.replace("Content-Transfer-Encoding: 8bit", "Content-Transfer-Encoding: x-yenc");
    headers += "\r\nMessage-ID: <" + m_uploadId.toLatin1() + "." + QByteArray::number(m_uploadPart) + "@scout.invalid>\r\n\r\n";
    if (m_uploadPart == 1) headers += article.mid(end + 4);
    headers += encodeYencPart(bytes, filename, m_uploadSize, offset, m_uploadPart, m_uploadTotal);
    m_activity->setRange(0, m_uploadTotal);
    m_activity->setValue(m_uploadPart - 1);
    setStatus(tr("Posting %1, part %2 of %3…").arg(filename).arg(m_uploadPart).arg(m_uploadTotal));
    submitPost(headers);
}

void MainWindow::replyByEmail()
{
    const auto &article = m_currentArticle.header;
    const auto fields = normalizedArticleFields(m_currentArticle.rawHeaders);
    QString recipient = fields.value(QStringLiteral("reply-to"),
        m_currentArticle.header.fields.value(QStringLiteral("reply-to"), article.author));
    const int left = recipient.indexOf(QLatin1Char('<'));
    const int right = recipient.indexOf(QLatin1Char('>'), left + 1);
    if (left >= 0 && right > left) recipient = recipient.mid(left + 1, right - left - 1);
    if (recipient.isEmpty() || !recipient.contains(QLatin1Char('@'))) recipient.clear();
    QString quoted = replyIntroduction() + QString::fromUtf8(m_currentArticle.body).split(QLatin1Char('\n')).replaceInStrings(QRegularExpression(QStringLiteral("^")), QStringLiteral("> ")).join(QLatin1Char('\n'));
    QUrl url(QStringLiteral("mailto:") + recipient);
    QUrlQuery query; query.addQueryItem(QStringLiteral("subject"), article.subject.startsWith(QStringLiteral("Re:"), Qt::CaseInsensitive) ? article.subject : QStringLiteral("Re: ") + article.subject); query.addQueryItem(QStringLiteral("body"), quoted);
    url.setQuery(query);
    if (!QDesktopServices::openUrl(url)) setStatus(tr("No email application is configured."));
}

ArticleHeader MainWindow::watchSelection() const
{
    if (m_reader->hasFocus() && isValidMessageId(m_currentArticle.header.messageId))
        return m_currentArticle.header;
    if (const auto *item = m_articles->currentItem(); item && m_articles->isEnabled())
        return m_currentHeaders.value(item->data(0, Qt::UserRole).toInt());
    return m_currentArticle.header;
}

void MainWindow::toggleWatch(const ArticleHeader &header, bool branch)
{
    if (!isValidMessageId(header.messageId)) { setStatus(tr("Select an article to watch its thread.")); return; }
    const auto id = branch ? header.messageId : extractMessageIds(header.references).value(0, header.messageId);
    auto watches = m_settings.value("reading/watchedThreads").toMap();
    const bool removing = watches.remove(id) > 0;
    if (!removing) watches.insert(id, header.subject.isEmpty() ? id : header.subject);
    m_settings.setValue("reading/watchedThreads", watches);
    setStatus(removing ? tr("Stopped watching %1.").arg(header.subject)
                       : tr("Watching %1. Open View → Watched Threads to see replies.").arg(header.subject));
    emit watchedHeadersChanged();
}

void MainWindow::showWatchedThreads()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Watched Threads"));
    dialog.resize(840, 470);
    auto *layout = new QVBoxLayout(&dialog);
    auto *list = new QTreeWidget(&dialog);
    list->setObjectName("watchedThreadList");
    list->setHeaderLabels({tr("Thread / article"), tr("Status"), tr("From"), tr("Group"), tr("Server")});
    list->header()->setStretchLastSection(false);
    list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(list);
    auto *status = new QLabel(&dialog);
    layout->addWidget(status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto *open = buttons->addButton(tr("Open"), QDialogButtonBox::ActionRole);
    auto *remove = buttons->addButton(tr("Stop Watching"), QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QHash<QString,QString> profiles;
    for (int i = 0; i < m_profileSwitcher->count(); ++i) {
        const auto profile = m_profileSwitcher->itemData(i).toString();
        profiles.insert(scopeForProfile(profile), profile);
    }
    auto articleRow = [&]() -> QTreeWidgetItem * {
        auto *item = list->currentItem();
        return item && !item->parent() ? item->child(0) : item;
    };
    auto updateButtons = [&] {
        open->setEnabled(articleRow() != nullptr);
        remove->setEnabled(list->currentItem() != nullptr);
    };
    connect(list, &QTreeWidget::currentItemChanged, &dialog, updateButtons);
    updateButtons();
    QString selectedSource, selectedId;
    auto openSelection = [&] {
        if (auto *row = articleRow()) {
            selectedId = row->data(0, Qt::UserRole).toString();
            selectedSource = row->data(1, Qt::UserRole).toString();
            dialog.accept();
        }
    };
    connect(open, &QPushButton::clicked, &dialog, openSelection);
    connect(list, &QTreeWidget::itemActivated, &dialog, openSelection);
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        auto *row = list->currentItem();
        if (!row) return;
        if (row->parent()) row = row->parent();
        auto watches = m_settings.value("reading/watchedThreads").toMap();
        watches.remove(row->data(0, Qt::UserRole).toString());
        m_settings.setValue("reading/watchedThreads", watches);
        emit watchedHeadersChanged();
    });
    struct Results { QVector<Database::WatchedRow> rows; QString error; };
    QFutureWatcher<Results> worker;
    QTimer refresh;
    refresh.setSingleShot(true);
    refresh.setInterval(180);
    bool dirty = false;
    auto reload = [&] {
        if (worker.isRunning()) { dirty = true; return; }
        dirty = false;
        status->setText(tr("Checking cached headers…"));
        const auto keys = m_settings.value("reading/watchedThreads").toMap().keys();
        const auto scopes = profiles.keys();
        auto promise = std::make_shared<QPromise<Results>>();
        promise->start();
        worker.setFuture(promise->future());
        QThreadPool::globalInstance()->start([promise, path = m_database->path(), keys, scopes] {
            Results result;
            Database db;
            if (!keys.isEmpty() && db.connectFile(path, true, &result.error))
                result.rows = db.watchedArticles(QSet<QString>(keys.begin(), keys.end()),
                                                 QSet<QString>(scopes.begin(), scopes.end()), &result.error);
            promise->addResult(result);
            promise->finish();
        });
    };
    connect(&worker, &QFutureWatcher<Results>::finished, &dialog, [&] {
        if (dirty) { refresh.start(); return; }
        const auto result = worker.result();
        const auto watches = m_settings.value("reading/watchedThreads").toMap();
        auto *selected = list->currentItem();
        const auto selectionId = selected ? selected->data(0, Qt::UserRole).toString() : QString();
        const auto parentId = selected && selected->parent() ? selected->parent()->data(0, Qt::UserRole).toString() : QString();
        list->clear();
        QHash<QString,QTreeWidgetItem *> roots;
        QHash<QString,int> unread;
        QTreeWidgetItem *restore = nullptr;
        QTreeWidgetItem *firstUnread = nullptr;
        for (auto it = watches.begin(); it != watches.end(); ++it) {
            auto *root = new QTreeWidgetItem(list, {it.value().toString()});
            root->setData(0, Qt::UserRole, it.key());
            roots.insert(it.key(), root);
            if (parentId.isEmpty() && selectionId == it.key()) restore = root;
        }
        for (const auto &entry : result.rows) {
            auto *root = roots.value(entry.anchor);
            if (!root) continue;
            const auto profile = profiles.value(entry.source.section(':', 0, 0));
            auto *row = new QTreeWidgetItem(root, {entry.subject, entry.read ? tr("Read") : tr("Unread"),
                    entry.author, entry.source.section(':', 1), SettingsDialog::serverDisplayName(profile)});
            row->setData(0, Qt::UserRole, entry.id);
            row->setData(1, Qt::UserRole, entry.source);
            if (!entry.read) {
                ++unread[entry.anchor];
                auto font = row->font(0); font.setBold(true); row->setFont(0, font);
                if (!firstUnread) firstUnread = row;
            }
            if (entry.anchor == parentId && entry.id == selectionId) restore = row;
        }
        for (auto it = roots.begin(); it != roots.end(); ++it)
            it.value()->setText(1, tr("%1 unread").arg(unread.value(it.key())));
        list->setCurrentItem(restore ? restore : firstUnread ? firstUnread : list->topLevelItem(0));
        if (auto *row = list->currentItem(); row && row->parent()) row->parent()->setExpanded(true);
        updateButtons();
        status->setText(!result.error.isEmpty() ? tr("Could not read the article library. %1").arg(result.error)
            : watches.isEmpty() ? tr("Press W on an article to watch its thread.")
            : tr("Open a thread to read its first unread article. Refresh subscribed headers to retrieve new replies."));
    });
    connect(this, &MainWindow::watchedHeadersChanged, &refresh, [&] { refresh.start(); });
    connect(&refresh, &QTimer::timeout, &dialog, reload);
    reload();
    if (dialog.exec() != QDialog::Accepted || selectedSource.isEmpty()) return;
    const auto profile = profiles.value(selectedSource.section(':', 0, 0));
    const auto group = selectedSource.section(':', 1);
    const auto index = m_profileSwitcher->findData(profile);
    if (index < 0) return;
    m_profileSwitcher->setCurrentIndex(index);
    const int tab = m_readerTabs->addTab(group);
    m_readerTabs->setTabData(tab, QVariantMap{{"group", group}, {"selected", selectedId}, {"openWatched", true}});
    m_readerTabs->setCurrentIndex(tab);
}

QString pluginArticleText(const Article &article)
{
    if (article.body.isEmpty()) return {};
    const auto headers = article.rawHeaders.join("\r\n").toUtf8();
    const auto type = mimeBaseType(mimeHeader(headers, "Content-Type")).toLower();
    if ((!type.isEmpty() && !type.startsWith("text/") && !type.startsWith("multipart/")) ||
        article.body.startsWith("=ybegin ") || article.body.contains("\n=ybegin "))
        return QObject::tr("[Binary attachment omitted]");
    const auto parsed = parseMimeDisplay(article);
    if (!parsed.parsed) return readableBodyText(article.body);
    QStringList parts;
    for (const auto &block : parsed.blocks)
        if (!block.image) parts.append(readableBodyText(block.data));
    return parts.join('\n');
}
