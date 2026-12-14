#include "mainwindow.h"

#include "nntp/nntpclient.h"
#include "settingsdialog.h"
#include "storage/database.h"
#include "core/threading.h"
#include "binaries/decoder.h"

#include <QApplication>
#include <QDir>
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
#include <QComboBox>
#include <QCloseEvent>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDockWidget>
#include <QProgressBar>
#include <QDialogButtonBox>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QPainter>
#include <QSettings>
#include <QSignalBlocker>
#include <QShortcut>
#include <QTimer>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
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
#include <QLoggingCategory>
#include <QRegularExpression>
#include <algorithm>

Q_LOGGING_CATEGORY(scoutUiLog, "scout.ui")

namespace {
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
        if (i + 2 < source.size() && source.at(i + 1) == '\n') { i += 1; continue; }
        if (i + 2 < source.size()) {
            bool ok = false;
            const int value = QByteArray(source.constData() + i + 1, 2).toInt(&ok, 16);
            if (ok) { result.append(static_cast<char>(value)); i += 2; continue; }
        }
        result.append('=');
    }
    return result;
}

static QByteArray mimeHeader(const QByteArray &headers, const QByteArray &name)
{
    const auto lines = headers.split('\n');
    QByteArray current;
    for (const auto &raw : lines) {
        const auto line = raw.trimmed();
        if ((line.startsWith(' ') || line.startsWith('\t')) && !current.isEmpty()) { current += ' ' + line; continue; }
        const int colon = line.indexOf(':');
        if (colon < 1) continue;
        current = line;
        if (line.left(colon).compare(name, Qt::CaseInsensitive) == 0) return line.mid(colon + 1).trimmed();
    }
    return {};
}

static QByteArray decodeMimeTransfer(const QByteArray &payload, const QByteArray &encoding)
{
    if (encoding.trimmed().compare("base64", Qt::CaseInsensitive) == 0) return QByteArray::fromBase64(payload);
    if (encoding.trimmed().compare("quoted-printable", Qt::CaseInsensitive) == 0) return decodeQuotedPrintable(payload);
    return payload;
}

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
        fields[currentName] = rawLine.mid(colon + 1).trimmed();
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
        } else {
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
        } else if (typeHeader.trimmed().toLower().startsWith("text/plain")) {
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

class ArticleTreeWidget final : public QTreeWidget {
public:
    using QTreeWidget::QTreeWidget;

protected:
    void drawBranches(QPainter *painter, const QRect &rect, const QModelIndex &index) const override
    {
        // Keep the native expander for conversation roots, but leave reply
        // rows visually clean. Their child state remains expandable because
        // this only suppresses painting, not the model's branch state.
        if (index.parent().isValid()) return;
        QTreeWidget::drawBranches(painter, rect, index);
    }
};

class ThreadTreeDelegate final : public QStyledItemDelegate {
public:
    explicit ThreadTreeDelegate(QTreeWidget *tree) : QStyledItemDelegate(tree), m_tree(tree) {}

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (!index.isValid() || index.column() != 0) return;
        const int depth = index.data(Qt::UserRole + 2).toInt();
        const int indentation = m_tree->indentation();
        QStyleOptionViewItem contentOption(option);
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
        const bool dark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
        QPen pen(dark ? QColor(QStringLiteral("#7891a8")) : QColor(QStringLiteral("#657789")));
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

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), m_database(new Database(this)), m_client(new NntpClient(this))
{
    setWindowTitle(tr("Scout Newsreader")); resize(1200, 760);
    QString error;
    const auto dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    if (!m_database->open(dataDir + "/scout.sqlite", &error)) QMessageBox::critical(this, tr("Database Error"), error);
    loadScoreRules();

    m_groups = new QTreeWidget; m_groups->setColumnCount(2); m_groups->setHeaderLabels({tr("Newsgroups"), tr("Unread")}); m_groups->setMinimumWidth(250); m_groups->setUniformRowHeights(true); m_groups->header()->setStretchLastSection(false); m_groups->setColumnWidth(0, 205); m_groups->setColumnWidth(1, 55);
    m_groupSearch = new QLineEdit; m_groupSearch->setPlaceholderText(tr("Search all groups…")); m_groupSearch->setClearButtonEnabled(true);
    m_groupView = new QComboBox; m_groupView->addItems({tr("All groups"), tr("Subscriptions only")});
    auto *groupPane = new QWidget; auto *groupLayout = new QVBoxLayout(groupPane); groupLayout->setContentsMargins(0, 0, 0, 0); groupLayout->addWidget(m_groupView); groupLayout->addWidget(m_groupSearch); groupLayout->addWidget(m_groups);
    m_articles = new ArticleTreeWidget; m_articles->setColumnCount(6); m_articles->setHeaderLabels({tr("Subject"), tr("Thread"), tr("Score"), tr("Author"), tr("Lines"), tr("Date")}); m_articles->setUniformRowHeights(true); m_articles->setIndentation(18); m_articles->setRootIsDecorated(true); m_articles->setItemsExpandable(true); m_articles->setExpandsOnDoubleClick(false); m_articles->setAlternatingRowColors(true); m_articles->setMinimumHeight(260);
    m_articles->setSelectionBehavior(QAbstractItemView::SelectRows); m_articles->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_articles->header()->setStretchLastSection(false); m_articles->header()->setSectionsMovable(true); m_articles->header()->setCascadingSectionResizes(false);
    m_articles->header()->setSectionsClickable(true);
    for (int column = 0; column < m_articles->columnCount(); ++column) m_articles->header()->setSectionResizeMode(column, QHeaderView::Interactive);
    m_articles->setColumnWidth(0, 430); m_articles->setColumnWidth(1, 68); m_articles->setColumnWidth(2, 48); m_articles->setColumnWidth(3, 150); m_articles->setColumnWidth(4, 52); m_articles->setColumnWidth(5, 128);
    m_articleSortColumn = QSettings().value(QStringLiteral("articles/sortColumn"), 5).toInt();
    m_articleSortOrder = static_cast<Qt::SortOrder>(QSettings().value(QStringLiteral("articles/sortOrder"), static_cast<int>(Qt::DescendingOrder)).toInt());
    if (m_articleSortColumn < 0 || m_articleSortColumn >= m_articles->columnCount()) m_articleSortColumn = 5;
    if (m_articleSortOrder != Qt::AscendingOrder && m_articleSortOrder != Qt::DescendingOrder) m_articleSortOrder = Qt::DescendingOrder;
    m_articles->header()->setSortIndicator(m_articleSortColumn, m_articleSortOrder); m_articles->header()->setSortIndicatorShown(true);
    m_articles->setItemDelegateForColumn(0, new ThreadTreeDelegate(m_articles));
    m_reader = new QTextBrowser; m_reader->setOpenExternalLinks(false); m_reader->setOpenLinks(false); m_reader->setFontFamily(QStringLiteral("Menlo")); m_reader->setFrameShape(QFrame::NoFrame);
    connect(m_reader, &QTextBrowser::anchorClicked, this, [](const QUrl &url) {
        qCInfo(scoutUiLog) << "Opening article link" << url;
        QDesktopServices::openUrl(url);
    });
    auto *articleHeader = new QWidget; articleHeader->setObjectName(QStringLiteral("articleHeader")); auto *articleHeaderLayout = new QHBoxLayout(articleHeader); articleHeaderLayout->setContentsMargins(10, 6, 8, 6); articleHeaderLayout->setSpacing(8);
    m_articleMeta = new QLabel(tr("Select an article to read")); m_articleMeta->setObjectName(QStringLiteral("articleMeta"));
    m_headerToggle = new QToolButton; m_headerToggle->setObjectName(QStringLiteral("headerToggle")); m_headerToggle->setText(tr("Headers")); m_headerToggle->setToolTip(tr("Show basic or all article headers")); m_headerToggle->setCheckable(true); m_headerToggle->setAutoRaise(true);
    articleHeaderLayout->addWidget(m_articleMeta, 1); articleHeaderLayout->addWidget(m_headerToggle);
    auto *articlePane = new QWidget; auto *articleLayout = new QVBoxLayout(articlePane); articleLayout->setContentsMargins(0, 0, 0, 0); articleLayout->setSpacing(0); articleLayout->addWidget(articleHeader); articleLayout->addWidget(m_reader);
    m_articleSplitter = new QSplitter(Qt::Vertical); m_articleSplitter->addWidget(m_articles); m_articleSplitter->addWidget(articlePane); m_articleSplitter->setStretchFactor(1, 2);
    m_mainSplitter = new QSplitter; m_mainSplitter->addWidget(groupPane); m_mainSplitter->addWidget(m_articleSplitter); m_mainSplitter->setStretchFactor(1, 1);
    setCentralWidget(m_mainSplitter);
    m_status = new QLabel(tr("Configure a server to begin.")); statusBar()->addWidget(m_status, 1);
    m_activity = new QProgressBar; m_activity->setRange(0, 1); m_activity->setValue(0); m_activity->setTextVisible(false); m_activity->setFixedWidth(130); statusBar()->addPermanentWidget(m_activity);
    createMenus();
    auto *toolbar = addToolBar(tr("Reading")); toolbar->setMovable(true); toolbar->setFloatable(false); toolbar->setIconSize(QSize(20, 20)); toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly); toolbar->setContentsMargins(2, 1, 2, 1);
    toolbar->setObjectName(QStringLiteral("ReadingToolbar"));
    m_profileSwitcher = new QComboBox(toolbar); m_profileSwitcher->setToolTip(tr("Active server and identity profile")); QStringList profiles = QSettings().value(QStringLiteral("profileNames"), QStringList{QStringLiteral("Default")}).toStringList(); if (profiles.isEmpty()) profiles << QStringLiteral("Default"); m_profileSwitcher->addItems(profiles); m_profileSwitcher->setCurrentText(QSettings().value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString()); toolbar->addWidget(m_profileSwitcher); connect(m_profileSwitcher, &QComboBox::currentTextChanged, this, &MainWindow::switchProfile); toolbar->addSeparator();
    auto addTool = [toolbar, this](QStyle::StandardPixmap icon, const QString &text, auto slot) {
        auto *action = toolbar->addAction(style()->standardIcon(icon), text, this, slot); action->setToolTip(text); return action;
    };
    auto addAssetTool = [toolbar, this](const QString &asset, const QString &text, auto slot) { auto *action = toolbar->addAction(QIcon(QStringLiteral(":/icons/assets/icons/%1.png").arg(asset)), text, this, slot); action->setToolTip(text); return action; };
    addAssetTool(QStringLiteral("connect"), tr("Connect"), &MainWindow::connectServer);
    addAssetTool(QStringLiteral("settings"), tr("Configure"), &MainWindow::configureServer);
    addAssetTool(QStringLiteral("download"), tr("Refresh Subscribed Headers"), &MainWindow::refreshSubscribedHeaders);
    addAssetTool(QStringLiteral("refetch"), tr("Fetch/Refresh Selected Body"), &MainWindow::fetchSelectedArticle);
    addAssetTool(QStringLiteral("compose"), tr("New Post"), &MainWindow::newPost);
    addAssetTool(QStringLiteral("reply"), tr("Follow Up to Newsgroup"), &MainWindow::followUpToGroup);
    addAssetTool(QStringLiteral("post"), tr("Reply by Email"), &MainWindow::replyByEmail);
    addAssetTool(QStringLiteral("tasks"), tr("Tasks"), &MainWindow::showTasks);
    toolbar->addSeparator();
    m_viewFilter = new QComboBox(toolbar); m_viewFilter->setToolTip(tr("Limit the article list")); m_viewFilter->addItems({tr("All articles"), tr("Unread"), tr("Cached"), tr("Attachments")}); toolbar->addWidget(m_viewFilter);
    m_filter = new QLineEdit(toolbar); m_filter->setPlaceholderText(tr("Filter subject or author…")); m_filter->setClearButtonEnabled(true); m_filter->setMaximumWidth(280); toolbar->addWidget(m_filter);
    connect(m_filter, &QLineEdit::textChanged, this, &MainWindow::applyFilter); connect(m_viewFilter, &QComboBox::currentTextChanged, this, &MainWindow::applyFilter);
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
        if (!item || column != 0 || item->checkState(0) != Qt::Checked || isSubscribed(item->data(0, Qt::UserRole).toString())) return;
        m_subscriptionClickInProgress = true;
        // The checkbox change and the item's click arrive in the same event
        // turn.  Do not leave this guard armed for a quarter second: a fast
        // click on a subscribed group could then be swallowed, making Scout
        // appear connected while never issuing GROUP/XOVER.
        QTimer::singleShot(0, this, [this] { m_subscriptionClickInProgress = false; });
        const auto group = item->data(0, Qt::UserRole).toString();
        QSettings().setValue(serverSettingKey(QStringLiteral("subscriptions/%1").arg(group)), true);
        updateGroupSubscriptionUi(item);
        item->setText(0, groupLabel(group));
        setStatus(tr("Subscribed to %1").arg(group));
    });
    auto *getShortcut = new QShortcut(QKeySequence(QStringLiteral("g")), this); getShortcut->setContext(Qt::WidgetWithChildrenShortcut); connect(getShortcut, &QShortcut::activated, this, [this] { if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return; getNewSelectedGroupHeaders(); });
    auto *catchUpShortcut = new QShortcut(QKeySequence(QStringLiteral("c")), this); catchUpShortcut->setContext(Qt::WidgetWithChildrenShortcut); connect(catchUpShortcut, &QShortcut::activated, this, [this] { if (qobject_cast<QLineEdit *>(qApp->focusWidget()) || qobject_cast<QTextEdit *>(qApp->focusWidget())) return; markGroupRead(); });
    m_groupSearchTimer = new QTimer(this);
    m_groupSearchTimer->setSingleShot(true);
    m_groupSearchTimer->setInterval(180);
    connect(m_groupSearchTimer, &QTimer::timeout, this, [this] { filterGroups(m_groupSearch->text()); });
    connect(m_groupSearch, &QLineEdit::textChanged, this, [this] { m_groupSearchTimer->start(); });
    connect(m_groupView, &QComboBox::currentTextChanged, this, [this] { filterGroups(m_groupSearch->text()); });
    connect(m_articles, &QTreeWidget::itemClicked, this, &MainWindow::selectArticle);
    connect(m_articles, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item, int) {
        // Enter/Return opens the selected article; arrow keys continue to
        // move selection without fetching anything.
        selectArticle(item, 2);
    });
    connect(m_articles->header(), &QHeaderView::sectionClicked, this, [this](int column) {
        if (m_articleSortColumn == column) m_articleSortOrder = m_articleSortOrder == Qt::AscendingOrder ? Qt::DescendingOrder : Qt::AscendingOrder;
        else { m_articleSortColumn = column; m_articleSortOrder = Qt::AscendingOrder; }
        m_articles->header()->setSortIndicator(m_articleSortColumn, m_articleSortOrder);
        m_articles->sortItems(m_articleSortColumn, m_articleSortOrder);
        setStatus(tr("Sorted by %1 (%2).")
                      .arg(m_articles->headerItem()->text(column), m_articleSortOrder == Qt::AscendingOrder ? tr("ascending") : tr("descending")));
        QSettings settings; settings.setValue(QStringLiteral("articles/sortColumn"), m_articleSortColumn); settings.setValue(QStringLiteral("articles/sortOrder"), static_cast<int>(m_articleSortOrder)); settings.sync();
    });
    connect(m_articles, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem *item) {
        if (!item) return;
        if (m_expandingThread) return;
        m_expandingThread = true;
        qCInfo(scoutUiLog) << "Thread expansion requested" << item->text(0)
                           << "children" << item->childCount()
                           << "root" << !item->parent();
        if (!item->parent()) {
            const int row = item->data(0, Qt::UserRole).toInt();
            if (row >= 0 && row < m_currentHeaders.size()) QSettings().setValue(QStringLiteral("threads.v7/%1/%2").arg(m_currentGroup, m_currentHeaders.at(row).messageId), true);
        }
        {
            QSignalBlocker blocker(m_articles);
            // Pan expands the complete descendant branch when a row is
            // opened. Do the same even if a platform style emits expansion
            // for a nested item; the visible indicator remains root-only.
            expandThreadFully(item);
        }
        updateThreadMarker(item);
        for (int i = 0; i < item->childCount(); ++i) updateThreadMarker(item->child(i));
        m_expandingThread = false;
    });
    connect(m_articles, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem *item) {
        if (!item->parent()) {
            const int row = item->data(0, Qt::UserRole).toInt();
            if (row >= 0 && row < m_currentHeaders.size()) QSettings().setValue(QStringLiteral("threads.v7/%1/%2").arg(m_currentGroup, m_currentHeaders.at(row).messageId), false);
        }
        updateThreadMarker(item);
    });
    connect(m_client, &NntpClient::groupsReceived, this, &MainWindow::handleGroups);
    connect(m_client, &NntpClient::headersReceived, this, &MainWindow::handleHeaders);
    connect(m_client, &NntpClient::articleReceived, this, &MainWindow::handleArticle);
    connect(m_client, &NntpClient::groupRange, this, [this](const QString &group, qint64 low, qint64 high) {
        if (group == m_currentGroup) { m_lastServerLow = low; m_lastServerHigh = high; }
    });
    connect(m_client, &NntpClient::postSucceeded, this, [this] { setStatus(tr("Post accepted by the server.")); m_activity->setRange(0, 1); m_activity->setValue(1); });
    connect(m_client, &NntpClient::connected, this, &MainWindow::handleConnected);
    connect(m_client, &NntpClient::errorOccurred, this, &MainWindow::showError);
    m_tasks = new QTableWidget; m_tasks->setColumnCount(3); m_tasks->setHorizontalHeaderLabels({tr("Task"), tr("State"), tr("Details")}); m_tasks->horizontalHeader()->setStretchLastSection(true); m_tasks->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto *dock = new QDockWidget(tr("Task Manager"), this); dock->setObjectName(QStringLiteral("TaskManagerDock")); dock->setWidget(m_tasks); addDockWidget(Qt::BottomDockWidgetArea, dock); dock->hide();
    m_groups->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_groups->addAction(tr("Subscribe to Selected Group"), this, &MainWindow::subscribeSelectedGroup);
    m_groups->addAction(tr("Unsubscribe from Selected Group"), this, &MainWindow::unsubscribeSelectedGroup);
    auto *groupSeparator = m_groups->addAction(QString()); groupSeparator->setSeparator(true);
    m_groups->addAction(tr("Mark Group Read"), this, &MainWindow::markGroupRead);
    m_groups->addAction(tr("Catch Up Group"), this, &MainWindow::catchUpGroup);
    m_groups->addAction(tr("Retrieve Headers for Group…"), this, &MainWindow::retrieveAllGroupHeaders);
    m_articles->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_articles, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        auto *item = m_articles->itemAt(position);
        if (!item) return;
        m_articles->setCurrentItem(item);
        const int row = item->data(0, Qt::UserRole).toInt();
        if (row < 0 || row >= m_currentHeaders.size()) return;
        const auto header = m_currentHeaders.at(row);
        QMenu menu(this);
        menu.addAction(tr("Fetch/Refresh Body"), this, &MainWindow::fetchSelectedArticle);
        menu.addAction(tr("Mark Read"), this, [this, row] { markArticleRead(row); });
        menu.addAction(tr("Reply by Email"), this, &MainWindow::replyByEmail);
        menu.addSeparator();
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
            refreshArticleScores();
            setStatus(tr("Killfile rule saved; current articles remain visible until the next refresh."));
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
    if (saved.contains(QStringLiteral("layout/mainSplitter"))) m_mainSplitter->restoreState(saved.value(QStringLiteral("layout/mainSplitter")).toByteArray());
    if (saved.contains(QStringLiteral("layout/articleSplitter.v2"))) m_articleSplitter->restoreState(saved.value(QStringLiteral("layout/articleSplitter.v2")).toByteArray());
    else m_articleSplitter->setSizes({380, 380});
    m_filter->setText(saved.value(QStringLiteral("reading/filter")).toString());
    m_viewFilter->setCurrentIndex(saved.value(QStringLiteral("reading/viewFilter"), 0).toInt());
    m_groupView->setCurrentIndex(saved.value(QStringLiteral("reading/groupView"), 0).toInt());
    QSettings profileSettings;
    const auto scopedSubscriptionPrefix = serverSettingKey(QStringLiteral("subscriptions/"));
    bool hasScopedSubscriptions = false;
    for (const auto &key : profileSettings.allKeys()) {
        if (key.startsWith(scopedSubscriptionPrefix)) { hasScopedSubscriptions = true; break; }
    }
    if (!hasScopedSubscriptions) {
        // Migrate subscriptions created before profiles existed into the active profile.
        for (const auto &key : profileSettings.allKeys()) {
            if (!key.startsWith(QStringLiteral("subscriptions/"))) continue;
            const auto group = key.mid(QStringLiteral("subscriptions/").size());
            profileSettings.setValue(scopedSubscriptionPrefix + group, profileSettings.value(key));
        }
        profileSettings.sync();
    }
    m_allGroups = saved.value(serverSettingKey(QStringLiteral("groupDirectory"))).toStringList();
    pruneSubscriptionsToDirectory();
    filterGroups(m_groupSearch->text());
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/state"), saveState());
    settings.setValue(QStringLiteral("articles/headerState"), m_articles->header()->saveState());
    settings.setValue(QStringLiteral("articles/sortColumn"), m_articleSortColumn);
    settings.setValue(QStringLiteral("articles/sortOrder"), static_cast<int>(m_articleSortOrder));
    settings.setValue(QStringLiteral("layout/mainSplitter"), m_mainSplitter->saveState());
    settings.setValue(QStringLiteral("layout/articleSplitter.v2"), m_articleSplitter->saveState());
    settings.setValue(QStringLiteral("reading/filter"), m_filter->text());
    settings.setValue(QStringLiteral("reading/viewFilter"), m_viewFilter->currentIndex());
    settings.setValue(QStringLiteral("reading/groupView"), m_groupView->currentIndex());
    settings.sync();
    QMainWindow::closeEvent(event);
}

void MainWindow::createMenus()
{
    auto *server = menuBar()->addMenu(tr("Server"));
    server->addAction(tr("Connect"), this, &MainWindow::connectServer, QKeySequence("Ctrl+K"));
    server->addAction(tr("Configure…"), this, &MainWindow::configureServer);
    server->addAction(tr("Refresh Subscribed Headers"), this, &MainWindow::refreshSubscribedHeaders);
    server->addAction(tr("Get Newsgroup Directory"), this, &MainWindow::listGroups);
    server->addSeparator(); server->addAction(tr("Quit"), qApp, &QApplication::quit, QKeySequence::Quit);
    auto *view = menuBar()->addMenu(tr("View")); view->addAction(tr("Zoom Article"), [this] { m_articles->setVisible(!m_articles->isVisible()); }); view->addAction(tr("Task Manager"), this, &MainWindow::showTasks); view->addAction(tr("Customize Theme…"), this, &MainWindow::customizeTheme); view->addAction(tr("Scoring Rules…"), this, &MainWindow::configureScoring);
    auto *darkMode = view->addAction(tr("Dark Mode")); darkMode->setCheckable(true); darkMode->setChecked(QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool()); connect(darkMode, &QAction::toggled, this, &MainWindow::applyTheme);
    auto *article = menuBar()->addMenu(tr("Article")); article->addAction(tr("Fetch/Refresh Selected Body"), this, &MainWindow::fetchSelectedArticle); article->addAction(tr("Save Decoded Binary…"), this, &MainWindow::saveDecodedAttachment); article->addAction(tr("Reply by Email"), this, &MainWindow::replyByEmail); auto *headersAction = article->addAction(tr("Show All Headers")); headersAction->setCheckable(true); connect(headersAction, &QAction::toggled, this, [this](bool checked) { if (m_showAllHeaders != checked) toggleAllHeaders(); }); article->addAction(tr("Mark Read"), [this] { if (auto *item = m_articles->currentItem()) markArticleRead(item->data(0, Qt::UserRole).toInt()); });
    auto *post = menuBar()->addMenu(tr("Post")); post->addAction(tr("New Post…"), this, &MainWindow::newPost); post->addAction(tr("Follow Up to Newsgroup"), this, &MainWindow::followUpToGroup); post->addAction(tr("Reply by Email"), this, &MainWindow::replyByEmail);
    auto *help = menuBar()->addMenu(tr("Help")); help->addAction(tr("Scout Help Center…"), this, &MainWindow::showHelpCenter); help->addAction(tr("Open Log Folder"), this, &MainWindow::openLogFolder); help->addAction(tr("About Scout"), this, [this] { QMessageBox::about(this, tr("About Scout"), tr("Scout is a modern, portable Usenet reader inspired by Forte Agent and Pan.")); });
    applyTheme(darkMode->isChecked());
}

void MainWindow::configureServer()
{
    SettingsDialog dialog(this);
    if (dialog.exec() == QDialog::Accepted) {
        startConnection(dialog);
    }
}

void MainWindow::connectServer()
{
    SettingsDialog dialog(this);
    if (dialog.host().isEmpty()) { configureServer(); return; }
    startConnection(dialog);
}

void MainWindow::connectOnStartup()
{
    SettingsDialog dialog(this);
    if (dialog.connectOnStartup() && !dialog.host().isEmpty()) startConnection(dialog);
}

void MainWindow::switchProfile(const QString &profile)
{
    if (profile.isEmpty() || profile == QSettings().value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString()) return;
    QSettings().setValue(QStringLiteral("activeProfile"), profile);
    m_refreshingSubscriptions = false;
    m_directoryRefreshOnConnect = false;
    m_headerRefreshQueue.clear();
    m_currentGroup.clear();
    m_currentHeaders.clear();
    m_currentArticle = {};
    m_articles->clear();
    m_allGroups = QSettings().value(serverSettingKey(QStringLiteral("groupDirectory"))).toStringList();
    pruneSubscriptionsToDirectory();
    filterGroups(m_groupSearch->text());
    SettingsDialog dialog(this);
    if (!dialog.host().isEmpty()) { setStatus(tr("Switching to %1…").arg(profile)); startConnection(dialog); }
}

void MainWindow::startConnection(const SettingsDialog &dialog)
{
    if (dialog.proxyType() != QStringLiteral("none") && dialog.proxyHost().isEmpty()) { QMessageBox::warning(this, tr("Proxy Configuration"), tr("Choose a proxy host or select No proxy.")); return; }
    const QString proxyLabel = dialog.proxyType() == QStringLiteral("none") ? tr("direct") : QStringLiteral("%1 %2:%3").arg(dialog.proxyType().toUpper(), dialog.proxyHost()).arg(dialog.proxyPort());
    setStatus(tr("Connecting to %1 via %2…").arg(dialog.host(), proxyLabel));
    auto proxyType = QNetworkProxy::NoProxy;
    if (dialog.proxyType() == QStringLiteral("socks5")) proxyType = QNetworkProxy::Socks5Proxy;
    else if (dialog.proxyType() == QStringLiteral("http")) proxyType = QNetworkProxy::HttpProxy;
    m_client->connectToServer(dialog.host(), dialog.port(), dialog.username(), dialog.password(), dialog.tls(), proxyType, dialog.proxyHost(), dialog.proxyPort());
}

void MainWindow::openLogFolder()
{
    const auto logDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(logDir);
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(logDir))) setStatus(tr("Log folder: %1").arg(logDir));
}

void MainWindow::listGroups() { m_refreshingSubscriptions = false; m_directoryRefreshOnConnect = false; m_headerRefreshQueue.clear(); m_activity->setRange(0, 0); setStatus(tr("Retrieving newsgroups…")); m_client->listGroups(); }

void MainWindow::handleConnected()
{
    const auto settings = QSettings();
    if (!settings.contains(serverSettingKey(QStringLiteral("groupDirectory")))) {
        m_directoryRefreshOnConnect = true;
        m_activity->setRange(0, 0);
        setStatus(tr("Connected. Loading the newsgroup directory for this server…"));
        m_client->listGroups();
        return;
    }
    refreshSubscribedHeaders();
}

void MainWindow::refreshSubscribedHeaders()
{
    m_headerRefreshQueue.clear();
    const auto settings = QSettings();
    const auto subscriptionPrefix = serverSettingKey(QStringLiteral("subscriptions/"));
    QStringList subscribed;
    for (const auto &key : settings.allKeys()) {
        if (!key.startsWith(subscriptionPrefix) || !settings.value(key).toBool()) continue;
        const auto group = key.mid(subscriptionPrefix.size());
        if (!group.isEmpty()) subscribed << group;
    }
    subscribed.removeDuplicates();

    // Follow the visible server directory order. QSettings::allKeys() is
    // alphabetical and can make refresh appear random to the user. Keep
    // subscriptions that are not currently in the directory at the end so
    // a transient LIST failure does not make them disappear from refresh.
    for (const auto &group : m_allGroups) {
        if (subscribed.contains(group)) m_headerRefreshQueue << group;
    }
    QStringList undisplayed;
    for (const auto &group : subscribed) {
        if (!m_headerRefreshQueue.contains(group)) undisplayed << group;
    }
    std::sort(undisplayed.begin(), undisplayed.end(), [](const QString &left, const QString &right) { return left.localeAwareCompare(right) < 0; });
    m_headerRefreshQueue.append(undisplayed);
    m_headerRefreshIndex = 0;
    m_refreshingSubscriptions = true;
    if (m_allGroups.isEmpty()) {
        m_allGroups = m_headerRefreshQueue;
        filterGroups(m_groupSearch->text());
    }
    if (m_headerRefreshQueue.isEmpty()) {
        m_refreshingSubscriptions = false;
        m_activity->setRange(0, 1); m_activity->setValue(1);
        setStatus(tr("Connected. No subscribed groups; use Server → Get Newsgroup Directory to find groups."));
        return;
    }
    m_activity->setRange(0, m_headerRefreshQueue.size()); m_activity->setValue(0);
    setStatus(tr("Refreshing headers for %1 subscribed groups…").arg(m_headerRefreshQueue.size()));
    requestNextSubscribedHeader();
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
    const qint64 highWater = QSettings().value(serverSettingKey(QStringLiteral("highWater/%1").arg(group)), 0).toLongLong();
    qint64 first = highWater > 0 ? highWater + 1 : 0;
    if (first == 0) m_client->getHeaders(group, 0, 100);
    else m_client->getHeaders(group, first, 0);
}

void MainWindow::handleGroups(const QStringList &groups)
{
    m_allGroups = groups;
    QSettings settings; settings.setValue(serverSettingKey(QStringLiteral("groupDirectory")), groups);
    pruneSubscriptionsToDirectory();
    // The searchable directory is already persisted in the server-scoped
    // QSettings cache above. Avoid inserting tens of thousands of rows on the
    // GUI thread every time a server sends LIST ACTIVE.
    m_groupInsertIndex = 0;
    m_groups->clear();
    filterGroups(m_groupSearch->text());
    m_activity->setRange(0, 1); m_activity->setValue(1);
    setStatus(tr("Loaded %1 newsgroups. Search the list and subscribe to groups.").arg(groups.size()));
    if (m_directoryRefreshOnConnect) {
        m_directoryRefreshOnConnect = false;
        refreshSubscribedHeaders();
    }
}

void MainWindow::filterGroups(const QString &text)
{
    m_groups->clear(); m_groupInsertIndex = 0;
    const auto needle = text.trimmed();
    const bool searchAllGroups = !needle.isEmpty();
    for (int i = 0; i < m_allGroups.size(); ++i) {
        m_groupInsertIndex = i + 1;
        const auto &group = m_allGroups.at(i);
        if (m_groupView->currentIndex() == 1 && !searchAllGroups && !isSubscribed(group)) continue;
        if (needle.isEmpty() || group.contains(needle, Qt::CaseInsensitive)) {
            auto *item = new QTreeWidgetItem({groupLabel(group)}); item->setData(0, Qt::UserRole, group); updateGroupSubscriptionUi(item);
            m_groups->addTopLevelItem(item);
            if (m_groups->topLevelItemCount() >= 500) break;
        }
    }
    if (m_groupInsertIndex < m_allGroups.size()) QTimer::singleShot(0, this, &MainWindow::populateGroupChunk);
}

void MainWindow::populateGroupChunk()
{
    const auto needle = m_groupSearch->text().trimmed();
    const bool searchAllGroups = !needle.isEmpty();
    int added = 0;
    for (int i = m_groupInsertIndex; i < m_allGroups.size() && added < 500; ++i) {
        m_groupInsertIndex = i + 1;
        const auto &group = m_allGroups.at(i);
        if (m_groupView->currentIndex() == 1 && !searchAllGroups && !isSubscribed(group)) continue;
        if (!needle.isEmpty() && !group.contains(needle, Qt::CaseInsensitive)) continue;
        auto *item = new QTreeWidgetItem({groupLabel(group)}); item->setData(0, Qt::UserRole, group); updateGroupSubscriptionUi(item); m_groups->addTopLevelItem(item); ++added;
    }
    if (m_groupInsertIndex < m_allGroups.size()) QTimer::singleShot(0, this, &MainWindow::populateGroupChunk);
}

void MainWindow::subscribeSelectedGroup()
{
    auto *item = m_groups->currentItem(); if (!item) return; const auto group = item->data(0, Qt::UserRole).toString();
    QSettings().setValue(serverSettingKey(QStringLiteral("subscriptions/%1").arg(group)), true); item->setText(0, groupLabel(group)); updateGroupSubscriptionUi(item); setStatus(tr("Subscribed to %1").arg(group));
}

void MainWindow::unsubscribeSelectedGroup()
{
    auto *item = m_groups->currentItem(); if (!item) return; const auto group = item->data(0, Qt::UserRole).toString();
    QSettings().setValue(serverSettingKey(QStringLiteral("subscriptions/%1").arg(group)), false); item->setText(0, groupLabel(group)); updateGroupSubscriptionUi(item); setStatus(tr("Unsubscribed from %1").arg(group));
}

void MainWindow::updateGroupSubscriptionUi(QTreeWidgetItem *item)
{
    if (!item) return;
    const auto group = item->data(0, Qt::UserRole).toString();
    const bool subscribed = isSubscribed(group);
    auto flags = item->flags();
    if (subscribed) flags &= ~Qt::ItemIsUserCheckable;
    else flags |= Qt::ItemIsUserCheckable;
    item->setFlags(flags);
    if (!subscribed) item->setCheckState(0, Qt::Unchecked);
    item->setText(0, groupLabel(group));
    const int unread = subscribed ? m_database->unreadCount(databaseGroup(group)) : 0;
    item->setText(1, unread > 0 ? QString::number(unread) : QString());
    item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
    const bool dark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
    item->setForeground(1, dark ? QColor(QStringLiteral("#f2b84b")) : QColor(QStringLiteral("#a45a00")));
    auto groupFont = item->font(0); groupFont.setBold(subscribed); item->setFont(0, groupFont);
}

void MainWindow::selectGroup(QTreeWidgetItem *item, int)
{
    m_refreshingSubscriptions = false;
    m_headerRefreshQueue.clear();
    m_userSelectedGroup = true;
    m_recentSampleOnly = false;
    m_currentGroup = item->data(0, Qt::UserRole).toString(); m_activity->setRange(0, 0); setStatus(tr("Retrieving new headers for %1…").arg(m_currentGroup));
    qCInfo(scoutUiLog) << "Selecting group from UI" << m_currentGroup;
    // Group navigation is unread-first: the count in the group pane is the
    // number of rows the user should see immediately.
    if (m_viewFilter) m_viewFilter->setCurrentIndex(m_database->unreadCount(databaseGroup(m_currentGroup)) > 0 ? 1 : 0);
    const qint64 highWater = QSettings().value(serverSettingKey(QStringLiteral("highWater/%1").arg(m_currentGroup)), 0).toLongLong();
    if (highWater == 0) {
        bool ok = false; const int count = QInputDialog::getInt(this, tr("Initial Header Retrieval"), tr("How many recent headers should Scout retrieve?"), 100, 1, 1000000, 1, &ok);
        if (!ok) return;
        m_client->getHeaders(m_currentGroup, 0, count);
    } else m_client->getHeaders(m_currentGroup, highWater + 1, 0);
}

void MainWindow::handleHeaders(const QString &group, const QVector<ArticleHeader> &headers)
{
    const bool displayGroup = m_userSelectedGroup && group == m_currentGroup;
    QSettings settings;
    const auto recentPromptKey = serverSettingKey(QStringLiteral("promptRecent/%1").arg(group));
    const bool hasCachedHeaders = !m_database->headers(databaseGroup(group)).isEmpty();
    const int cachedUnread = m_database->unreadCount(databaseGroup(group));
    const bool userInitiatedRefresh = !m_refreshingSubscriptions;
    const bool noNewWithUnread = displayGroup && userInitiatedRefresh && headers.isEmpty() && cachedUnread > 0;
    const bool noNewAfterRead = displayGroup && userInitiatedRefresh && headers.isEmpty() && hasCachedHeaders
        && cachedUnread == 0;
    const bool noNewNormal = displayGroup && userInitiatedRefresh && headers.isEmpty() && !noNewAfterRead && !noNewWithUnread;
    if (noNewWithUnread && m_viewFilter) m_viewFilter->setCurrentIndex(1);
    if (noNewAfterRead) {
        const qint64 available = (m_lastServerHigh >= m_lastServerLow && m_lastServerLow > 0)
            ? m_lastServerHigh - m_lastServerLow + 1 : 0;
        const QString warning = available > 1000
            ? tr("There are %1 articles available on the server.\nHow many recent articles should Scout retrieve?").arg(available)
            : tr("There are no new articles in %1.\nHow many recent articles should Scout retrieve?").arg(group);
        const int suggestedCount = available > 0
            ? static_cast<int>(qMin<qint64>(available, 300)) : 100;
        bool ok = false;
        const int count = QInputDialog::getInt(
            this, tr("No New Articles"),
            warning,
            suggestedCount, 1, 1000000, 1, &ok);
        if (ok) {
            m_recentSampleOnly = true;
            if (m_viewFilter) m_viewFilter->setCurrentIndex(0);
            m_activity->setRange(0, 0);
            setStatus(tr("Retrieving %1 recent articles for %2…").arg(count).arg(group));
            m_client->getHeaders(group, 0, count);
            return;
        }
        // The user explicitly declined to sample older articles. Do not fall
        // through to the database cache here: that would immediately put all
        // previously-read headers back on screen and make Cancel appear to
        // have done the opposite of what it says.
        m_recentSampleOnly = false;
        m_currentHeaders.clear();
        m_currentArticle = {};
        m_pendingArticleRow = -1;
        m_articles->clear();
        if (m_reader) m_reader->clear();
        if (m_articleMeta) m_articleMeta->setText(tr("No new articles loaded"));
        setStatus(tr("No new articles in %1.").arg(group));
        return;
    }
    QVector<ArticleHeader> merged = (displayGroup && m_recentSampleOnly)
        ? headers : m_database->headers(databaseGroup(group));
    for (const auto &incoming : headers) {
        if (displayGroup && m_recentSampleOnly) break;
        bool replaced = false;
        for (auto &existing : merged) if (existing.number == incoming.number) { existing = incoming; replaced = true; break; }
        if (!replaced) merged.append(incoming);
    }
    std::sort(merged.begin(), merged.end(), [](const ArticleHeader &left, const ArticleHeader &right) { return left.number > right.number; });
    int killedCount = 0;
    QSet<QString> ignoredSubthreads;
    auto referencesContain = [](const QString &references, const QSet<QString> &ids) {
        const auto tokens = references.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        for (const auto &token : tokens) if (ids.contains(token)) return true;
        return false;
    };
    QVector<ArticleHeader> ruleVisible;
    ruleVisible.reserve(merged.size());
    // Collect branch roots before filtering. Headers are displayed newest-first,
    // so a descendant can arrive before the article whose rule hides its branch.
    for (const auto &candidate : merged) {
        const auto result = evaluateArticleRules(candidate, group, candidate.fields, {}, m_scoreRules);
        if (result.ignoreSubthread && !candidate.messageId.isEmpty()) ignoredSubthreads.insert(candidate.messageId);
    }
    for (const auto &candidate : merged) {
        const auto result = evaluateArticleRules(candidate, group, candidate.fields, {}, m_scoreRules);
        const bool isIgnoredDescendant = referencesContain(candidate.references, ignoredSubthreads);
        if (result.killed || isIgnoredDescendant || result.ignoreSubthread) {
            ++killedCount;
            continue;
        }
        ruleVisible.append(candidate);
    }
    merged = ruleVisible;
    qint64 highWater = QSettings().value(serverSettingKey(QStringLiteral("highWater/%1").arg(group)), 0).toLongLong();
    for (const auto &header : headers) highWater = qMax(highWater, header.number);
    if (highWater > 0) QSettings().setValue(serverSettingKey(QStringLiteral("highWater/%1").arg(group)), highWater);
    // Persist only the server's new/updated overview rows. The database
    // upsert preserves local read flags and cached article bodies.
    m_database->saveHeaders(databaseGroup(group), headers);
    auto finishSubscriptionRefresh = [&] {
        if (m_refreshingSubscriptions && m_headerRefreshIndex < m_headerRefreshQueue.size() && m_headerRefreshQueue.at(m_headerRefreshIndex) == group) {
            ++m_headerRefreshIndex;
            m_activity->setValue(m_headerRefreshIndex);
            requestNextSubscribedHeader();
        }
    };
    if (!displayGroup) {
        filterGroups(m_groupSearch->text());
        setStatus(tr("Cached %1 new headers for %2.").arg(headers.size()).arg(group));
        finishSubscriptionRefresh();
        return;
    }
    m_recentSampleOnly = false;
    if (displayGroup && !headers.isEmpty()) settings.setValue(recentPromptKey, false);
    filterGroups(m_groupSearch->text());
    m_articles->setUpdatesEnabled(false);
    m_articles->clear(); m_articles->setColumnCount(6); m_articles->setHeaderLabels({tr("Subject"), tr("Thread"), tr("Score"), tr("Author"), tr("Lines"), tr("Date")});
    const QVector<ArticleHeader> displayedHeaders = (displayGroup && m_viewFilter && m_viewFilter->currentIndex() == 1)
        ? [&] { QVector<ArticleHeader> unread; for (const auto &article : merged) if (!article.read) unread.append(article); return unread; }()
        : merged;
    m_currentHeaders = displayedHeaders;
    const auto tree = buildThreadTree(displayedHeaders);
    int rootCount = 0;
    for (const auto &node : tree) if (node.parent < 0) ++rootCount;
    qCInfo(scoutUiLog) << "Rendering group" << group << "fetched" << headers.size()
                       << "merged" << merged.size() << "tree" << tree.size()
                       << "roots" << rootCount;
    std::function<int(int)> descendantCount = [&](int index) {
        int count = 0;
        for (const auto child : tree.at(index).children) count += 1 + descendantCount(child);
        return count;
    };
    std::function<void(int, QTreeWidgetItem *, const QVector<bool> &, bool)> addNode = [&](int index, QTreeWidgetItem *parentItem, const QVector<bool> &ancestorFlags, bool isRoot) {
        const auto &node = tree.at(index); const auto &a = node.article;
        auto *item = isRoot ? new QTreeWidgetItem(m_articles) : new QTreeWidgetItem(parentItem);
        item->setData(0, Qt::UserRole, index); item->setData(0, Qt::UserRole + 2, node.depth);
        item->setData(0, Qt::UserRole + 5, false);
        item->setData(0, Qt::UserRole + 6, node.parent);
        QString flagText; for (const bool flag : ancestorFlags) flagText += flag ? QLatin1Char('1') : QLatin1Char('0');
        item->setData(0, Qt::UserRole + 3, flagText);
        bool lastChild = false;
        if (node.parent >= 0 && !tree.at(node.parent).children.isEmpty()) lastChild = tree.at(node.parent).children.constLast() == index;
        item->setData(0, Qt::UserRole + 4, lastChild);
        item->setText(0, a.subject);
        const int replies = descendantCount(index);
        item->setData(0, Qt::UserRole + 1, replies);
        item->setText(2, QString::number(evaluateArticleRules(a, group, a.fields, {}, m_scoreRules).score)); item->setText(3, a.author); item->setText(4, QString::number(a.lines)); item->setText(5, a.date.toString(QStringLiteral("yy/MM/dd HH:mm")));
        item->setTextAlignment(1, Qt::AlignCenter); item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter); item->setTextAlignment(4, Qt::AlignRight | Qt::AlignVCenter);
        const bool dark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
        const QColor unreadColor = dark ? QColor(QStringLiteral("#e5f1ff")) : QColor(QStringLiteral("#124f8d"));
        const QColor readColor = dark ? QColor(QStringLiteral("#a7b3bf")) : QColor(QStringLiteral("#6b7885"));
        const QColor branchColor = dark ? QColor(QStringLiteral("#91b8dc")) : QColor(QStringLiteral("#356f9f"));
        item->setForeground(0, a.read ? readColor : unreadColor); item->setForeground(1, a.read ? readColor : branchColor); item->setForeground(2, a.read ? readColor : branchColor);
        if (isRoot) { auto font = item->font(0); font.setBold(true); item->setFont(0, font); }
        QVector<bool> childFlags = ancestorFlags;
        if (!isRoot) childFlags.append(lastChild);
        // Preserve the actual parent/child relationship in the widget. Passing
        // rootItem here flattened every descendant under the root, so the
        // thread appeared as a straight list even though the model had depth.
        for (const auto child : node.children) addNode(child, item, childFlags, false);
    };
    for (int i = 0; i < tree.size(); ++i) if (tree.at(i).parent < 0) addNode(i, nullptr, {}, true);
    for (int i = 0; i < m_articles->topLevelItemCount(); ++i) {
        auto *root = m_articles->topLevelItem(i);
        std::function<void(QTreeWidgetItem *)> prepare = [&](QTreeWidgetItem *node) {
            for (int child = 0; child < node->childCount(); ++child) prepare(node->child(child));
            node->setExpanded(false);
            // Keep the expansion affordance on the top-level conversation
            // only. Reply rows remain visually quiet while the root controls
            // opening the complete thread.
            // Expansion is controlled from the Thread column. Native tree
            // indicators are intentionally suppressed so no reply row grows
            // a distracting down-arrow glyph.
            node->setChildIndicatorPolicy(node->childCount() > 0
                                              ? QTreeWidgetItem::ShowIndicator
                                              : QTreeWidgetItem::DontShowIndicator);
        };
        prepare(root);
        // Rebuilding a group is a new reading snapshot. Never reopen a saved
        // branch implicitly: this was making refreshes appear half-expanded
        // and made it impossible to tell which thread the user opened.
        root->setExpanded(false);
    }
    for (int i = 0; i < m_articles->topLevelItemCount(); ++i) updateThreadMarker(m_articles->topLevelItem(i));
    // Reapply the header-selected order after rebuilding the article tree.
    // QTreeWidget sorts sibling sets while retaining each parent/child link.
    m_articles->sortItems(m_articleSortColumn, m_articleSortOrder);
    m_articles->setUpdatesEnabled(true);
    if (noNewWithUnread) setStatus(tr("No new articles; showing %1 unread cached articles in %2.").arg(cachedUnread).arg(group));
    else if (noNewNormal) setStatus(tr("No new articles in %1.").arg(group));
    else setStatus(tr("Retrieved %1 headers; showing %2 cached headers in %3 (%4 killfile matches hidden).")
                       .arg(headers.size()).arg(merged.size()).arg(group).arg(killedCount));
    m_activity->setRange(0, 1); m_activity->setValue(1);
    m_tasks->insertRow(m_tasks->rowCount()); m_tasks->setItem(m_tasks->rowCount()-1, 0, new QTableWidgetItem(tr("Headers: %1").arg(group))); m_tasks->setItem(m_tasks->rowCount()-1, 1, new QTableWidgetItem(tr("Complete"))); m_tasks->setItem(m_tasks->rowCount()-1, 2, new QTableWidgetItem(tr("%1 articles").arg(headers.size())));
    applyFilter();
    int widgetRows = 0;
    int hiddenRows = 0;
    std::function<void(QTreeWidgetItem *)> countRows = [&](QTreeWidgetItem *item) {
        if (!item) return;
        ++widgetRows;
        if (item->isHidden()) ++hiddenRows;
        for (int child = 0; child < item->childCount(); ++child) countRows(item->child(child));
    };
    for (int i = 0; i < m_articles->topLevelItemCount(); ++i) countRows(m_articles->topLevelItem(i));
    qCInfo(scoutUiLog) << "Thread render verification" << "modelRows" << merged.size()
                       << "widgetRows" << widgetRows << "hiddenRows" << hiddenRows
                       << "roots" << m_articles->topLevelItemCount();
    finishSubscriptionRefresh();
}

void MainWindow::selectArticle(QTreeWidgetItem *item, int column)
{
    if (!item) return;
    // The Subject column always selects/loads the article.  Expansion belongs
    // to the dedicated Thread column/native tree indicator so a root article
    // with replies can still be opened reliably.
    if (item->childCount() > 0 && column == 1) {
        const bool shouldExpand = !item->isExpanded();
        qCInfo(scoutUiLog) << "Thread column toggled" << item->text(0)
                           << "children" << item->childCount()
                           << "expand" << shouldExpand;
        {
            QSignalBlocker blocker(m_articles);
            item->setExpanded(shouldExpand);
            if (shouldExpand && !item->parent()) expandThreadFully(item);
        }
        const int row = item->data(0, Qt::UserRole).toInt();
        if (row >= 0 && row < m_currentHeaders.size()) QSettings().setValue(QStringLiteral("threads.v7/%1/%2").arg(m_currentGroup, m_currentHeaders.at(row).messageId), shouldExpand);
        updateThreadMarker(item);
        return;
    }
    const int row = item->data(0, Qt::UserRole).toInt();
    if (row < 0 || row >= m_currentHeaders.size()) return;
    m_pendingArticleRow = row;
    const auto &header = m_currentHeaders.at(row);
    const auto cached = m_database->body(header.messageId);
    if (!cached.isEmpty()) { m_currentArticle = {}; m_currentArticle.header = header; m_currentArticle.body = cached; renderArticle(); markArticleRead(row); return; }
    setStatus(tr("Retrieving article %1…").arg(header.number)); m_client->getArticle(m_currentGroup, header.number);
}

void MainWindow::updateThreadMarker(QTreeWidgetItem *item)
{
    if (!item) return;
    const int descendants = item->data(0, Qt::UserRole + 1).toInt();
    QString marker;
    QColor color;
    const bool dark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
    if (item->parent()) {
        // Reply rows are articles, not sub-thread counters. Only the root
        // row displays the total thread count.
        marker.clear();
        color = dark ? QColor(QStringLiteral("#91b8dc")) : QColor(QStringLiteral("#356f9f"));
    } else if (descendants > 0) {
        marker = QString::number(descendants + 1);
        color = dark ? QColor(QStringLiteral("#c3e88d")) : QColor(QStringLiteral("#176b35"));
    } else if (item->parent()) {
        marker.clear();
        color = dark ? QColor(QStringLiteral("#91b8dc")) : QColor(QStringLiteral("#356f9f"));
    } else {
        const int row = item->data(0, Qt::UserRole).toInt();
        const bool read = row >= 0 && row < m_currentHeaders.size() && m_currentHeaders.at(row).read;
        marker = read ? QStringLiteral("✉") : QStringLiteral("●");
        color = read ? (dark ? QColor(QStringLiteral("#a7b3bf")) : QColor(QStringLiteral("#6b7885"))) : (dark ? QColor(QStringLiteral("#e5f1ff")) : QColor(QStringLiteral("#124f8d")));
    }
    item->setText(1, marker); item->setForeground(1, color); item->setTextAlignment(1, Qt::AlignCenter);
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
        expandThreadFully(child);
    }
    // Reassert the state after descendants have been processed. This keeps
    // the complete branch visible on Qt styles that recalculate expansion
    // when child-indicator policies change.
    item->setExpanded(true);
}

void MainWindow::handleArticle(const Article &article)
{
    if (m_binaryQueueActive) {
        if (!article.header.messageId.isEmpty()) m_database->saveBody(article.header.messageId, article.body);
        BinaryPart part = article.body.contains("=ybegin") ? decodeYenc(article.body) : decodeUuencode(article.body);
        if (!part.valid) {
            const qint64 failedNumber = (m_binaryQueueIndex > 0 && m_binaryQueueIndex - 1 < m_binaryArticleNumbers.size())
                ? m_binaryArticleNumbers.at(m_binaryQueueIndex - 1) : 0;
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
        m_binaryParts.append(part);
        ++m_binaryQueueIndex;
        requestNextBinaryPart();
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
    m_currentArticle = loaded; renderArticle();
    if (!loaded.header.messageId.isEmpty()) m_database->saveBody(loaded.header.messageId, loaded.body);
    if (m_pendingArticleRow >= 0) markArticleRead(m_pendingArticleRow);
    setStatus(tr("Article loaded."));
    m_activity->setRange(0, 1); m_activity->setValue(1);
    m_tasks->insertRow(m_tasks->rowCount()); m_tasks->setItem(m_tasks->rowCount()-1, 0, new QTableWidgetItem(tr("Article body"))); m_tasks->setItem(m_tasks->rowCount()-1, 1, new QTableWidgetItem(tr("Complete"))); m_tasks->setItem(m_tasks->rowCount()-1, 2, new QTableWidgetItem(loaded.header.subject));
}

void MainWindow::markArticleRead(int row)
{
    if (row < 0 || row >= m_currentHeaders.size() || m_currentHeaders[row].read) return;
    m_currentHeaders[row].read = true;
    m_database->saveHeaders(databaseGroup(m_currentGroup), m_currentHeaders);
    for (int i = 0; i < m_groups->topLevelItemCount(); ++i) {
        auto *groupItem = m_groups->topLevelItem(i);
        if (groupItem->data(0, Qt::UserRole).toString() == m_currentGroup) {
            updateGroupSubscriptionUi(groupItem);
            break;
        }
    }
    std::function<void(QTreeWidgetItem *)> update = [&](QTreeWidgetItem *item) {
        if (item->data(0, Qt::UserRole).toInt() == row) {
            const bool dark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
            item->setForeground(0, dark ? QColor(QStringLiteral("#a7b3bf")) : QColor(QStringLiteral("#6b7885")));
            item->setForeground(2, dark ? QColor(QStringLiteral("#a7b3bf")) : QColor(QStringLiteral("#6b7885")));
            updateThreadMarker(item);
            return;
        }
        for (int child = 0; child < item->childCount(); ++child) update(item->child(child));
    };
    for (int i = 0; i < m_articles->topLevelItemCount(); ++i) update(m_articles->topLevelItem(i));
    // A group opens in Unread mode so reopening it does not resurrect the
    // read backlog. While the user is actively reading, however, the rows
    // already on screen must remain visible and gray after they are read.
    // Switch this session's view to All; selecting the group again resets it
    // to Unread in selectGroup().
    if (m_viewFilter && m_viewFilter->currentIndex() == 1) m_viewFilter->setCurrentIndex(0);
    applyFilter();
}

void MainWindow::showError(const QString &message)
{
    if (m_binaryQueueActive) {
        qCWarning(scoutUiLog) << "Binary download aborted" << message;
        m_binaryQueueActive = false;
        m_binaryArticleNumbers.clear();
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
    m_refreshingSubscriptions = false; m_directoryRefreshOnConnect = false; m_headerRefreshQueue.clear(); m_activity->setRange(0, 1); m_activity->setValue(0); setStatus(tr("Error: %1").arg(message));
}
void MainWindow::setStatus(const QString &message) { m_status->setText(message); }

QString MainWindow::groupLabel(const QString &group) const
{
    return group;
}

QString MainWindow::profileSettingKey(const QString &key) const
{
    const auto profile = QSettings().value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString();
    return QStringLiteral("profiles/%1/%2").arg(profile, key);
}

QString MainWindow::serverScopeId() const
{
    const QSettings settings;
    const auto profile = settings.value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString();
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
    if (m_allGroups.isEmpty()) return;
    QSettings settings; const auto prefix = serverSettingKey(QStringLiteral("subscriptions/"));
    for (const auto &key : settings.allKeys()) {
        if (!key.startsWith(prefix)) continue;
        if (!m_allGroups.contains(key.mid(prefix.size()))) settings.remove(key);
    }
    settings.sync();
}

void MainWindow::toggleAllHeaders()
{
    m_showAllHeaders = !m_showAllHeaders;
    if (m_headerToggle) { QSignalBlocker blocker(m_headerToggle); m_headerToggle->setChecked(m_showAllHeaders); m_headerToggle->setText(m_showAllHeaders ? tr("Basic headers") : tr("Headers")); }
    renderArticle();
}

void MainWindow::renderArticle()
{
    const bool dark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
    const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
    const QString themeName = QSettings().value(QStringLiteral("appearance/themeName"), QStringLiteral("Default")).toString();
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
    const QString bodyBackground = themeColor(QStringLiteral("bodyBackground"), dark ? QColor(QStringLiteral("#252b32")) : QColor(Qt::white));
    QStringList headerLines;
    if (m_showAllHeaders && !m_currentArticle.rawHeaders.isEmpty()) {
        headerLines = m_currentArticle.rawHeaders;
    } else if (!m_currentArticle.header.subject.isEmpty()) {
        headerLines << QStringLiteral("Subject: ") + m_currentArticle.header.subject;
        headerLines << QStringLiteral("From: ") + m_currentArticle.header.author;
        if (m_currentArticle.header.messageId.size()) headerLines << QStringLiteral("Message-ID: ") + m_currentArticle.header.messageId;
        if (m_currentArticle.header.references.size()) headerLines << QStringLiteral("References: ") + m_currentArticle.header.references;
    }
    if (m_articleMeta) {
        m_articleMeta->setText(m_currentArticle.header.subject.isEmpty() ? tr("Select an article to read") : QStringLiteral("%1  ·  %2  ·  %3").arg(m_currentArticle.header.subject, m_currentArticle.header.author, m_currentArticle.header.date.toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
    }
    const QSettings appearanceSettings;
    const QString fontFamily = appearanceSettings.value(QStringLiteral("appearance/themes/%1/fontFamily").arg(themeName), appearanceSettings.value(QStringLiteral("appearance/fontFamily"), QFontDatabase::systemFont(QFontDatabase::GeneralFont).family())).toString();
    const QString quoteFontFamily = appearanceSettings.value(QStringLiteral("appearance/themes/%1/quoteFontFamily").arg(themeName), appearanceSettings.value(QStringLiteral("appearance/quoteFontFamily"), QStringLiteral("Menlo"))).toString();
    QString html = QStringLiteral("<html><body style=\"color:%1; background:%2; font-family:'%3','Apple Color Emoji','Segoe UI Emoji',sans-serif; font-size:12px; margin:0; padding:0;\">").arg(textColor, bodyBackground, fontFamily);
    if (!headerLines.isEmpty()) {
        html += QStringLiteral("<div style=\"background:transparent; color:%1; font-weight:600; padding:0;\">").arg(headerColor);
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
                valueHtml = QStringLiteral("<span style=\"color:%1;\">%2</span>").arg(headerValueColor, value.toHtmlEscaped());
            }
            html += QStringLiteral("<div><span style=\"color:%1; font-weight:600;\">%2</span> %3</div>")
                .arg(headerLabelColor, label, valueHtml);
        }
        html += QStringLiteral("</div><br><br>");
    }
    const bool encodedBinary = m_currentArticle.body.contains("=ybegin") || m_currentArticle.body.contains("begin ");
    if (encodedBinary) {
        BinaryPart part = m_currentArticle.body.contains("=ybegin") ? decodeYenc(m_currentArticle.body) : decodeUuencode(m_currentArticle.body);
        const QString name = part.filename.toHtmlEscaped();
        const QString details = part.valid
            ? tr("Encoded binary attachment: %1 (%2 bytes)").arg(name).arg(part.data.size())
            : tr("Encoded binary attachment (decode required before saving)");
        html += QStringLiteral("<div style=\"margin:12px 0; padding:12px; border:1px solid #7891a8;\"><b>%1</b><br>%2<br><br>Use Article → Save Decoded Binary… to save it.</div></body></html>").arg(tr("Binary attachment"), details);
        m_reader->setHtml(html);
        return;
    }
    const MimeDisplay mimeDisplay = parseMimeDisplay(m_currentArticle);
    html += QStringLiteral("<div style=\"white-space:pre-wrap; margin:0; padding:0; line-height:100%;\">");
    const QStringList defaults = dark ? QStringList{QStringLiteral("#8ab4f8"), QStringLiteral("#8acb9b"), QStringLiteral("#d0a6e8"), QStringLiteral("#f0c674")} : QStringList{QStringLiteral("#2868a6"), QStringLiteral("#347a4c"), QStringLiteral("#76529a"), QStringLiteral("#9a5d25")};
    QStringList quoteColors; for (int color = 0; color < defaults.size(); ++color) quoteColors << themeColor(QStringLiteral("quote%1").arg(color + 1), QColor(defaults.at(color)));
    auto appendText = [&](const QByteArray &bytes) {
        const auto bodyLines = QString::fromUtf8(bytes).split(QLatin1Char('\n'));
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
            if (quoteDepth > 0) html += QStringLiteral("<span style=\"color:%1; font-family:'%2'; line-height:100%;\">%3</span>").arg(quoteColors.at(qMin(quoteDepth - 1, quoteColors.size() - 1)), quoteFontFamily, escaped);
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
        appendText(m_currentArticle.body);
    }
    html += QStringLiteral("</div></body></html>");
    m_reader->setHtml(html);
}

void MainWindow::applyTheme(bool dark)
{
    QSettings().setValue(QStringLiteral("appearance/darkMode"), dark);
    QPalette palette;
    if (dark) {
        palette.setColor(QPalette::Window, QColor(QStringLiteral("#20252b"))); palette.setColor(QPalette::Base, QColor(QStringLiteral("#252b32"))); palette.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#2b323a"))); palette.setColor(QPalette::Text, QColor(QStringLiteral("#e7edf3"))); palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#e7edf3"))); palette.setColor(QPalette::Button, QColor(QStringLiteral("#303841"))); palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#e7edf3"))); palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#315d86"))); palette.setColor(QPalette::HighlightedText, Qt::white);
    } else {
        palette.setColor(QPalette::Window, QColor(QStringLiteral("#f2f4f7"))); palette.setColor(QPalette::Base, QColor(Qt::white)); palette.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#f5f7fa"))); palette.setColor(QPalette::Text, QColor(QStringLiteral("#23313d"))); palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#23313d"))); palette.setColor(QPalette::Button, QColor(QStringLiteral("#e8edf2"))); palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#23313d"))); palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#cfe3f7"))); palette.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#17232e")));
    }
    qApp->setPalette(palette);
    QString style = QStringLiteral("QMainWindow, QToolBar { background: %1; } QToolBar { border: 0; spacing: 2px; padding: 3px 5px; } QToolButton { min-width: 26px; min-height: 24px; padding: 2px 6px; } QHeaderView::section { padding: 4px 7px; font-weight: 600; color: %4; background: %5; border: 0; border-right: 1px solid %2; border-bottom: 2px solid %2; } QTreeWidget { border: 0; outline: 0; show-decoration-selected: 1; } QTreeWidget::item { border-bottom: 1px solid %7; padding: 2px 0; } QWidget#articleHeader { background: %6; border-bottom: 2px solid %2; min-height: 28px; } QLabel#articleMeta { color: %3; font-weight: 600; } QToolButton#headerToggle { color: %3; } QStatusBar { background: %8; color: %9; } QStatusBar QLabel { color: %9; } QStatusBar::item { border: 0; } QSplitter::handle { background: %2; }").arg(dark ? QStringLiteral("#20252b") : QStringLiteral("#f2f4f7"), dark ? QStringLiteral("#3a444e") : QStringLiteral("#d7dee6"), dark ? QStringLiteral("#c4d6e8") : QStringLiteral("#46627b"), dark ? QStringLiteral("#d8e5f0") : QStringLiteral("#364858"), dark ? QStringLiteral("#303943") : QStringLiteral("#e5e9ee"), dark ? QStringLiteral("#303943") : QStringLiteral("#e5e9ee"), dark ? QStringLiteral("#414b55") : QStringLiteral("#d8dee5"), dark ? QStringLiteral("#303943") : QStringLiteral("#e3e8ee"), dark ? QStringLiteral("#d8e5f0") : QStringLiteral("#243444"));
    style += dark
        ? QStringLiteral(" QMenuBar { background: #20252b; color: #e7edf3; } QMenuBar::item { background: transparent; color: #e7edf3; padding: 4px 8px; } QMenuBar::item:selected { background: #3a444e; } QMenu { background: #252b32; color: #e7edf3; border: 1px solid #3a444e; } QMenu::item { background: transparent; color: #e7edf3; padding: 5px 24px 5px 10px; } QMenu::item:selected { background: #315d86; color: #ffffff; } QToolButton { color: #e7edf3; } QComboBox, QComboBox QAbstractItemView { background: #303841; color: #e7edf3; selection-background-color: #315d86; selection-color: #ffffff; } QTextBrowser, QTextEdit, QLineEdit { background: #252b32; color: #e7edf3; selection-background-color: #315d86; selection-color: #ffffff; }")
        : QStringLiteral(" QMenuBar { background: #f2f4f7; color: #23313d; } QMenuBar::item { color: #23313d; padding: 4px 8px; } QMenuBar::item:selected { background: #d7dee6; } QMenu { background: #ffffff; color: #23313d; border: 1px solid #d7dee6; } QMenu::item { color: #23313d; padding: 5px 24px 5px 10px; } QMenu::item:selected { background: #cfe3f7; color: #17232e; } QToolButton { color: #23313d; } QComboBox, QComboBox QAbstractItemView { background: #ffffff; color: #23313d; selection-background-color: #cfe3f7; selection-color: #17232e; } QTextBrowser, QTextEdit, QLineEdit { background: #ffffff; color: #23313d; selection-background-color: #cfe3f7; selection-color: #17232e; }");
    setStyleSheet(style);
    if (!m_currentGroup.isEmpty()) handleHeaders(m_currentGroup, m_currentHeaders); else renderArticle();
}

void MainWindow::customizeTheme()
{
    QDialog dialog(this); dialog.setWindowTitle(tr("Customize Theme"));
    auto *form = new QFormLayout(&dialog);
    auto *theme = new QComboBox(&dialog);
    QSettings settings;
    QStringList themeNames = settings.value(QStringLiteral("appearance/themeNames"), QStringList{QStringLiteral("Default")}).toStringList();
    if (!themeNames.contains(QStringLiteral("Default"))) themeNames.prepend(QStringLiteral("Default"));
    theme->addItems(themeNames);
    theme->setCurrentText(settings.value(QStringLiteral("appearance/themeName"), QStringLiteral("Default")).toString());
    auto *newTheme = new QPushButton(tr("New Theme…"), &dialog);
    auto *themeRow = new QWidget(&dialog); auto *themeLayout = new QHBoxLayout(themeRow); themeLayout->setContentsMargins(0, 0, 0, 0); themeLayout->addWidget(theme, 1); themeLayout->addWidget(newTheme);
    form->addRow(tr("Theme:"), themeRow);
    auto *font = new QFontComboBox(&dialog); font->setCurrentFont(QFont(QSettings().value(QStringLiteral("appearance/fontFamily"), QFontDatabase::systemFont(QFontDatabase::GeneralFont).family()).toString())); form->addRow(tr("Reading font:"), font);
    auto *quoteFont = new QFontComboBox(&dialog); quoteFont->setCurrentFont(QFont(QSettings().value(QStringLiteral("appearance/quoteFontFamily"), QStringLiteral("Menlo")).toString())); form->addRow(tr("Quoted text font:"), quoteFont);
    const QString mode = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool() ? QStringLiteral("dark") : QStringLiteral("light");
    const QStringList names{QStringLiteral("bodyText"), QStringLiteral("bodyBackground"), QStringLiteral("headerText"), QStringLiteral("headerLabel"), QStringLiteral("headerValue"), QStringLiteral("headerEmail"), QStringLiteral("quote1"), QStringLiteral("quote2"), QStringLiteral("quote3"), QStringLiteral("quote4")};
    const QStringList labels{tr("Body text:"), tr("Body background:"), tr("Header text:"), tr("Header labels:"), tr("Header values:"), tr("Email addresses:"), tr("Quote level 1:"), tr("Quote level 2:"), tr("Quote level 3:"), tr("Quote level 4:")};
    const QStringList defaultColors = mode == QStringLiteral("dark")
        ? QStringList{QStringLiteral("#e7edf3"), QStringLiteral("#252b32"), QStringLiteral("#9fc1df"), QStringLiteral("#8ea8bd"), QStringLiteral("#d6e3ee"), QStringLiteral("#9fc8ec"), QStringLiteral("#8ab4f8"), QStringLiteral("#8acb9b"), QStringLiteral("#d0a6e8"), QStringLiteral("#f0c674")}
        : QStringList{QStringLiteral("#23313d"), QStringLiteral("#ffffff"), QStringLiteral("#36506a"), QStringLiteral("#5a7183"), QStringLiteral("#283c4b"), QStringLiteral("#3d6f9b"), QStringLiteral("#2868a6"), QStringLiteral("#347a4c"), QStringLiteral("#76529a"), QStringLiteral("#9a5d25")};
    const auto defaultFont = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
    QVector<QPushButton *> buttons;
    auto loadTheme = [&, theme, font, quoteFont] {
        const QString selected = theme->currentText();
        for (int i = 0; i < names.size(); ++i) {
            const QString key = QStringLiteral("appearance/themes/%1/%2/%3").arg(selected, mode, names.at(i));
            const QString legacy = QStringLiteral("appearance/%1/%2").arg(mode, names.at(i));
            const QColor color = selected == QStringLiteral("Default")
                ? QColor(defaultColors.at(i))
                : (settings.contains(key) ? settings.value(key).value<QColor>() : settings.value(legacy, QColor(defaultColors.at(i))).value<QColor>());
            buttons.at(i)->setText(color.name()); buttons.at(i)->setStyleSheet(QStringLiteral("background:%1;").arg(color.name())); buttons.at(i)->setProperty("themeColor", color);
        }
        font->setCurrentFont(QFont(selected == QStringLiteral("Default") ? defaultFont : settings.value(QStringLiteral("appearance/themes/%1/fontFamily").arg(selected), settings.value(QStringLiteral("appearance/fontFamily"), defaultFont)).toString()));
        quoteFont->setCurrentFont(QFont(selected == QStringLiteral("Default") ? QStringLiteral("Menlo") : settings.value(QStringLiteral("appearance/themes/%1/quoteFontFamily").arg(selected), settings.value(QStringLiteral("appearance/quoteFontFamily"), QStringLiteral("Menlo"))).toString()));
    };
    for (int i = 0; i < names.size(); ++i) {
        auto *button = new QPushButton(&dialog); button->setText(QSettings().value(QStringLiteral("appearance/%1/%2").arg(mode, names.at(i)), QColor(Qt::black)).value<QColor>().name());
        auto updateButton = [button](const QColor &color) { if (color.isValid()) { button->setText(color.name()); button->setStyleSheet(QStringLiteral("background:%1;").arg(color.name())); button->setProperty("themeColor", color); } };
        updateButton(QSettings().value(QStringLiteral("appearance/%1/%2").arg(mode, names.at(i)), QColor(Qt::black)).value<QColor>());
        connect(button, &QPushButton::clicked, &dialog, [button, updateButton] { updateButton(QColorDialog::getColor(button->property("themeColor").value<QColor>(), button)); });
        form->addRow(labels.at(i), button); buttons << button;
    }
    loadTheme();
    connect(theme, &QComboBox::currentTextChanged, &dialog, [loadTheme] { loadTheme(); });
    connect(newTheme, &QPushButton::clicked, &dialog, [&] {
        bool ok = false; const QString name = QInputDialog::getText(&dialog, tr("New Theme"), tr("Theme name:"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (ok && !name.isEmpty() && !themeNames.contains(name)) { themeNames << name; theme->addItem(name); theme->setCurrentText(name); }
    });
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog); form->addRow(box); connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept); connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    const QString selectedTheme = theme->currentText();
    settings.setValue(QStringLiteral("appearance/themeNames"), themeNames);
    settings.setValue(QStringLiteral("appearance/themeName"), selectedTheme);
    if (selectedTheme == QStringLiteral("Default")) {
        // Remove values written by the old editable-default behavior.
        settings.remove(QStringLiteral("appearance/themes/Default"));
    } else {
        settings.setValue(QStringLiteral("appearance/themes/%1/fontFamily").arg(selectedTheme), font->currentFont().family());
        settings.setValue(QStringLiteral("appearance/themes/%1/quoteFontFamily").arg(selectedTheme), quoteFont->currentFont().family());
        for (int i = 0; i < names.size(); ++i) settings.setValue(QStringLiteral("appearance/themes/%1/%2/%3").arg(selectedTheme, mode, names.at(i)), buttons.at(i)->property("themeColor"));
    }
    settings.sync(); applyTheme(settings.value(QStringLiteral("appearance/darkMode"), false).toBool()); renderArticle();
    if (!m_currentGroup.isEmpty()) handleHeaders(m_currentGroup, m_currentHeaders);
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

void MainWindow::applyFilter()
{
    const auto needle = m_filter ? m_filter->text().trimmed() : QString();
    const auto mode = m_viewFilter ? m_viewFilter->currentText() : QString();
    std::function<bool(QTreeWidgetItem *)> filterItem = [&](QTreeWidgetItem *item) {
        const int row = item->data(0, Qt::UserRole).toInt();
        const auto &header = m_currentHeaders.value(row);
        const bool textMatch = needle.isEmpty() || header.subject.contains(needle, Qt::CaseInsensitive) || header.author.contains(needle, Qt::CaseInsensitive);
        const bool modeMatch = mode == tr("All articles") || (mode == tr("Unread") && !header.read) || (mode == tr("Cached") && !m_database->body(header.messageId).isEmpty());
        bool descendantMatch = false;
        for (int i = 0; i < item->childCount(); ++i) descendantMatch = filterItem(item->child(i)) || descendantMatch;
        // Keep read ancestors visible as structural context when an unread
        // descendant matches; otherwise Qt hides the entire child branch.
        const bool visible = (textMatch && modeMatch) || descendantMatch;
        item->setHidden(!visible);
        return visible;
    };
    for (int i = 0; i < m_articles->topLevelItemCount(); ++i) filterItem(m_articles->topLevelItem(i));
}

void MainWindow::fetchSelectedArticle()
{
    auto *item = m_articles->currentItem();
    if (!item) return;
    const int row = item->data(0, Qt::UserRole).toInt();
    if (row < 0 || row >= m_currentHeaders.size()) return;
    m_pendingArticleRow = row;
    const auto &header = m_currentHeaders.at(row);
    setStatus(tr("Refreshing article %1…").arg(header.number));
    m_client->getArticle(m_currentGroup, header.number);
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

    BinaryPart part;
    if (m_currentArticle.body.contains("=ybegin")) part = decodeYenc(m_currentArticle.body);
    else if (m_currentArticle.body.contains("begin ")) part = decodeUuencode(m_currentArticle.body);
    else {
        QMessageBox::information(this, tr("No Decoded Binary"), tr("This article does not contain a complete yEnc or uuencoded attachment."));
        return;
    }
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
        for (const auto &header : m_currentHeaders) if (normalize(header.subject).compare(baseSubject, Qt::CaseInsensitive) == 0) candidates.append(header);
        if (candidates.size() < part.total) {
            QMessageBox::warning(this, tr("Incomplete Binary Set"), tr("This file has %1 parts, but only %2 matching articles are currently loaded. Retrieve more headers before downloading it.").arg(part.total).arg(candidates.size()));
            return;
        }
        std::sort(candidates.begin(), candidates.end(), [](const ArticleHeader &left, const ArticleHeader &right) { return left.number < right.number; });
        m_binaryQueueActive = true; m_binaryGroup = m_currentGroup; m_binaryArticleNumbers.clear(); m_binaryParts.clear(); m_binaryQueueIndex = 0;
        for (const auto &header : candidates) if (header.number != m_currentArticle.header.number) m_binaryArticleNumbers.append(header.number);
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
    if (m_binaryQueueIndex >= m_binaryArticleNumbers.size()) {
        finishBinaryDownload();
        return;
    }
    const qint64 number = m_binaryArticleNumbers.at(m_binaryQueueIndex);
    setStatus(tr("Downloading binary part %1 of %2…").arg(m_binaryParts.size() + 1).arg(m_binaryParts.size() + m_binaryArticleNumbers.size()));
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
    if (filename.isEmpty()) filename = QStringLiteral("attachment.bin");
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
    auto headers = group == m_currentGroup ? m_currentHeaders : m_database->headers(databaseGroup(group));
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
    updateGroupSubscriptionUi(item);
    if (group == m_currentGroup) {
        // Keep the current rows on screen and recolor them as read. Re-entering
        // the group later will use the unread-only opening view.
        std::function<void(QTreeWidgetItem *)> gray = [&](QTreeWidgetItem *row) {
            const int index = row->data(0, Qt::UserRole).toInt();
            if (index >= 0 && index < m_currentHeaders.size()) {
                const bool dark = QSettings().value(QStringLiteral("appearance/darkMode"), false).toBool();
                const QColor color = dark ? QColor(QStringLiteral("#a7b3bf")) : QColor(QStringLiteral("#6b7885"));
                row->setForeground(0, color); row->setForeground(1, color); row->setForeground(2, color);
            }
            for (int child = 0; child < row->childCount(); ++child) gray(row->child(child));
        };
        for (int i = 0; i < m_articles->topLevelItemCount(); ++i) gray(m_articles->topLevelItem(i));
    }
    setStatus(tr("Marked %1 cached articles read in %2.").arg(headers.size()).arg(group));
}

void MainWindow::catchUpGroup()
{
    auto *item = m_groups->currentItem(); if (!item) return;
    const auto group = item->data(0, Qt::UserRole).toString();
    // Catch Up intentionally changes local read state for the cached range. The next
    // header refresh establishes the server high-water mark without downloading old bodies.
    markGroupRead();
    setStatus(tr("Caught up %1. New headers will be retrieved on the next refresh.").arg(group));
}

void MainWindow::getNewSelectedGroupHeaders()
{
    auto *item = m_groups->currentItem();
    if (!item) return;
    selectGroup(item, 0);
}

void MainWindow::retrieveAllGroupHeaders()
{
    auto *item = m_groups->currentItem(); if (!item) return;
    const auto group = item->data(0, Qt::UserRole).toString();
    bool ok = false;
    const int count = QInputDialog::getInt(this, tr("Retrieve Group Headers"), tr("Number of recent headers to retrieve (0 = all):"), 200, 0, 1000000, 100, &ok);
    if (!ok) return;
    m_userSelectedGroup = true; m_currentGroup = group; m_activity->setRange(0, 0); setStatus(tr("Retrieving headers for %1…").arg(group));
    if (count == 0) m_client->getHeaders(group, 1, 0);
    else m_client->getHeaders(group, 0, count);
}

void MainWindow::showHelpCenter()
{
    QDialog dialog(this); dialog.setWindowTitle(tr("Scout Help Center")); dialog.resize(700, 520);
    auto *help = new QTextBrowser(&dialog); help->setOpenExternalLinks(true);
    help->setHtml(tr("<h2>Scout Help Center</h2>"
                     "<p><b>Quick start</b></p>"
                     "<ol><li>Choose a server profile from the toolbar.</li>"
                     "<li>Use Server → Get Newsgroup Directory to find groups.</li>"
                     "<li>Search the group list, check a group to subscribe, then select it.</li>"
                     "<li>Use Refresh Subscribed Headers to retrieve new headers.</li>"
                     "<li>Select an article and use New Post, Follow Up, or Reply by Email.</li></ol>"
                     "<p><b>Reading</b><br>Click Date to switch newest/oldest order. Click a root thread’s reply count to expand it. Use the Headers button above the article to switch between basic and original headers.</p>"
                     "<p><b>Group actions</b><br>Right-click a group for Subscribe, Unsubscribe, Mark Group Read, and Catch Up Group.</p>"
                     "<p><b>Diagnostics</b><br>Help → Open Log Folder contains NNTP, TLS, database and UI diagnostics.</p>"
                     "<p><b>Version</b><br>Scout %1</p>").arg(QCoreApplication::applicationVersion()));
    auto *updates = new QPushButton(tr("Check for Updates…"), &dialog); updates->setToolTip(tr("Open Scout's release page"));
    connect(updates, &QPushButton::clicked, &dialog, [] { QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/yodabytz/Scout/releases/latest"))); });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog); connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto *layout = new QVBoxLayout(&dialog); layout->addWidget(help); layout->addWidget(updates); layout->addWidget(buttons); dialog.exec();
}

void MainWindow::newPost()
{
    composePost(m_currentGroup, {}, {});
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
    const auto subject = m_currentArticle.header.subject.startsWith(QStringLiteral("Re:"), Qt::CaseInsensitive) ? m_currentArticle.header.subject : QStringLiteral("Re: ") + m_currentArticle.header.subject;
    const auto quoted = quoteText(QString::fromUtf8(m_currentArticle.body));
    composePost(m_currentGroup, subject, quoted, m_currentArticle.header.messageId, m_currentArticle.header.references);
}

void MainWindow::composePost(const QString &initialGroup, const QString &initialSubject, const QString &initialBody,
                             const QString &replyToMessageId, const QString &replyToReferences)
{
    QDialog dialog(this); dialog.setWindowTitle(tr("Compose Usenet Post")); dialog.resize(760, 600);
    auto *group = new QLineEdit(&dialog); group->setText(initialGroup); group->setPlaceholderText(tr("target.group"));
    auto *subject = new QLineEdit(&dialog); subject->setText(initialSubject); subject->setPlaceholderText(tr("Subject"));
    auto *body = new QTextEdit(&dialog); body->setAcceptRichText(false); body->setPlainText(initialBody); body->setPlaceholderText(tr("Write your plain-text post…"));
    const auto profile = QSettings().value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString();
    const auto profilePrefix = QStringLiteral("profiles/%1/").arg(profile); const auto identity = QSettings().value(profilePrefix + QStringLiteral("profile/realName")).toString().trimmed() + QStringLiteral(" <") + QSettings().value(profilePrefix + QStringLiteral("profile/from")).toString().trimmed() + QStringLiteral(">");
    auto *details = new QGroupBox(tr("Post details"), &dialog); auto *form = new QFormLayout(details); form->addRow(tr("Newsgroup:"), group); form->addRow(tr("Subject:"), subject); form->addRow(tr("Posting as:"), new QLabel(identity, details));
    auto *message = new QGroupBox(tr("Message"), &dialog); auto *messageLayout = new QVBoxLayout(message); messageLayout->addWidget(body);
    auto *count = new QLabel(message); count->setAlignment(Qt::AlignRight); messageLayout->addWidget(count); connect(body, &QTextEdit::textChanged, &dialog, [body, count] { count->setText(QObject::tr("%1 characters").arg(body->toPlainText().size())); }); count->setText(tr("%1 characters").arg(body->toPlainText().size()));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Ok, &dialog); buttons->button(QDialogButtonBox::Ok)->setText(tr("Post"));
    auto *layout = new QVBoxLayout(&dialog); layout->setContentsMargins(14, 14, 14, 14); layout->setSpacing(10); layout->addWidget(details); layout->addWidget(message, 1); layout->addWidget(buttons); connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject); connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto destination = group->text().trimmed(); const auto title = subject->text().trimmed();
    if (destination.isEmpty() || title.isEmpty()) { QMessageBox::warning(this, tr("Cannot Post"), tr("A newsgroup and subject are required.")); return; }
    const auto prefix = QStringLiteral("profiles/%1/").arg(profile); const auto address = QSettings().value(prefix + QStringLiteral("profile/from")).toString().trimmed(); const auto realName = QSettings().value(prefix + QStringLiteral("profile/realName")).toString().trimmed();
    if (address.isEmpty()) { QMessageBox::warning(this, tr("Cannot Post"), tr("Configure a From address in Server → Configure → Profiles first.")); return; }
    const auto from = realName.isEmpty() ? address : QStringLiteral("%1 <%2>").arg(realName, address);
    QString bodyText = body->toPlainText();
    const auto signature = QSettings().value(prefix + QStringLiteral("profile/signature")).toString();
    if (!signature.trimmed().isEmpty()) { if (!bodyText.isEmpty() && !bodyText.endsWith(QLatin1Char('\n'))) bodyText += QLatin1Char('\n'); bodyText += QStringLiteral("\n-- \n") + signature; }
    QStringList lines = bodyText.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n')).split(QLatin1Char('\n'));
    for (auto &line : lines) if (line.startsWith(QLatin1Char('.'))) line.prepend(QLatin1Char('.'));
    const auto payload = lines.join(QStringLiteral("\r\n")).toUtf8();
    const auto xface = QSettings().value(prefix + QStringLiteral("profile/xface")).toString().trimmed();
    QByteArray article; article += "From: " + from.toUtf8() + "\r\n"; article += "Newsgroups: " + destination.toUtf8() + "\r\n"; article += "Subject: " + title.toUtf8() + "\r\n"; article += "Date: " + QDateTime::currentDateTimeUtc().toString(Qt::RFC2822Date).toUtf8() + "\r\n";
    if (!replyToMessageId.trimmed().isEmpty()) {
        QStringList references;
        for (const auto &reference : replyToReferences.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts)) if (reference.startsWith(QLatin1Char('<')) && reference.endsWith(QLatin1Char('>'))) references << reference;
        if (!references.contains(replyToMessageId.trimmed())) references << replyToMessageId.trimmed();
        article += "References: " + references.join(QLatin1Char(' ')).toUtf8() + "\r\n";
        article += "In-Reply-To: " + replyToMessageId.trimmed().toUtf8() + "\r\n";
        article += "Followup-To: " + destination.toUtf8() + "\r\n";
        qCInfo(scoutUiLog) << "Posting follow-up" << title << "group" << destination << "messageId" << replyToMessageId << "references" << references.join(QLatin1Char(' '));
    }
    // Do not invent a client-domain Message-ID. The posting server owns the
    // final globally unique ID; RootBadger uses it to index and thread posts.
    if (!xface.isEmpty()) article += "X-Face: " + xface.toUtf8() + "\r\n"; article += "User-Agent: Scout\r\n\r\n"; article += payload; article += "\r\n";
    m_activity->setRange(0, 0); setStatus(tr("Posting to %1…").arg(destination)); m_client->post(article);
}

void MainWindow::replyByEmail()
{
    const auto &article = m_currentArticle.header;
    QString recipient = article.author;
    const int left = recipient.indexOf(QLatin1Char('<'));
    const int right = recipient.indexOf(QLatin1Char('>'), left + 1);
    if (left >= 0 && right > left) recipient = recipient.mid(left + 1, right - left - 1);
    if (recipient.isEmpty() || !recipient.contains(QLatin1Char('@'))) recipient.clear();
    QString quoted = QString::fromUtf8(m_currentArticle.body).split(QLatin1Char('\n')).replaceInStrings(QRegularExpression(QStringLiteral("^")), QStringLiteral("> ")).join(QLatin1Char('\n'));
    QUrl url(QStringLiteral("mailto:") + recipient);
    QUrlQuery query; query.addQueryItem(QStringLiteral("subject"), article.subject.startsWith(QStringLiteral("Re:"), Qt::CaseInsensitive) ? article.subject : QStringLiteral("Re: ") + article.subject); query.addQueryItem(QStringLiteral("body"), quoted);
    url.setQuery(query);
    if (!QDesktopServices::openUrl(url)) setStatus(tr("No email application is configured."));
}
