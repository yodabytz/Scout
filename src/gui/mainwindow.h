#pragma once

#include "core/article.h"
#include "core/scoring.h"
#include "binaries/decoder.h"

#include <QMainWindow>
#include <QHash>
#include <QFile>
#include <QBrush>
#include <QSettings>
#include <QThreadPool>
#include <QSet>
#include <QVariantMap>
#include <functional>

class QStackedWidget;
class QMenu;
class QTabBar;
class QTreeWidget;
class QTreeWidgetItem;
class QTableWidget;
class QTextBrowser;
class QLabel;
class QSplitter;
class QCloseEvent;
class QLineEdit;
class QComboBox;
class QProgressBar;
class QToolButton;
class QLabel;
class PluginHost;
class Database;
class NntpClient;
class SubscriptionWorker;
class SettingsDialog;
class QTimer;
class QAction;

class MainWindow final : public QMainWindow {
    Q_OBJECT
    friend class RefreshTest;
    friend class PluginHost;
    class PluginHost *m_plugins = nullptr;
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

signals:
    void watchedHeadersChanged();
    void postingHistoryChanged();

private slots:
    void configureServer();
    void listGroups();
    void handleGroups(const QStringList &groups);
    void handleHeaders(const QString &group, const QVector<ArticleHeader> &headers);
    void handleArticle(const Article &article);
    void selectGroup(QTreeWidgetItem *item, int column);
    void selectArticle(QTreeWidgetItem *item, int column);
    void showError(const QString &message);
    void applyFilter();
    void fetchSelectedArticle();
    void saveDecodedAttachment();
    void showTasks();
    void connectServer();
    void toggleAllHeaders();
    void filterGroups(const QString &text);
    void subscribeSelectedGroup();
    void unsubscribeSelectedGroup();
    void populateGroupChunk();
    void replyByEmail();
    void newPost();
    void followUpToGroup();
    void markGroupRead();
    void retrieveAllGroupHeaders();
    void loadOlderArticles();
    void sampleRecentHeaders();
    void editDateFilter();
    void jumpToMessageId();
    void openMessageId(const QString &messageId, bool forceRefresh = false,const QString &sourceGroup = {});
    void navigateBack();
    void navigateForward();
    void getNewSelectedGroupHeaders();
    void showHelpCenter(bool openKeyboardReference = false);
    void connectOnStartup();
    void refreshSubscribedHeaders();
    void handleConnected();
    void applyTheme(bool dark);
    void customizeTheme();
    void chooseTheme();
    void configureScoring();
    void activateServerWorkspace();
    void switchProfile(const QString &profile);
    void openLogFolder();
    void finishDirectArticle(const Article &article);
    void nextUnreadArticle();
    void ignoreSelectedSubthread();
    void pageArticleDown();
    void pageArticleUp();

private:
    QMenu *createMenus();
    ArticleHeader watchSelection() const;
    void toggleWatch(const ArticleHeader &header, bool branch);
    void showWatchedThreads();
    QString scopeForProfile(const QString &profile) const;
    void saveWindowPreferences();
    void transferWorkspace(bool restoring);
    void addReaderTab();
    void closeReaderTab(int index);
    void captureReaderTab();
    void activateReaderTab(int index);
    void renderCachedTabList(const QVariantMap &tab);
    void saveReaderSession();
    void loadReaderSession();
    void updateReaderTabTitle();
    QTabBar *m_readerTabs = nullptr;
    int m_activeReaderTab = -1;
    QString m_readerScope;
    bool m_restoringListPosition = false;
    quint64 m_tabVisit = 0;
    void startConnection(const SettingsDialog &dialog, bool requestDirectory = false);
    void renderArticle();
    void renderArticleInto(const Article &article, QLabel *heading, QTextBrowser *reader, QLabel *face = nullptr);
    void refreshSavedFolders();
    void closeFolderReader();
    void importArchive(const QString &folder);
    void importArchiveFiles(const QString &folder,const QStringList &paths);
    void updateReaderShortcuts();
    QHash<QString,qint64> m_directoryCounts;
    QString m_countPrefix;
    void paintServerCount(QTreeWidgetItem *row, const QString &group);
    void updateServerCount(const QString &group, qint64 count);
    QStackedWidget *m_readingArea = nullptr;
    QWidget *m_folderPage = nullptr;
    QString chooseSaveFolder(const QString &scope);
    void saveOpenedArticle();
    QAction *m_saveOpenedAction = nullptr;
    QString m_openedSourceGroup;
    void editFolderRouting(const QString &folder);
    void openSavedFolder(const QString &folder);
    QTreeWidget *m_savedFolders = nullptr;
    void updateThreadMarker(QTreeWidgetItem *item);
    void changeBranch(QTreeWidgetItem *item, bool open, bool whole = false);
    void restoreBranches();
    void revealArticleRow(QTreeWidgetItem *item);
    void prepareOffline(const QString &group, qint64 threadArticle = -1);
    void expandThreadFully(QTreeWidgetItem *item);
    void markArticleRead(int row);
    void setStatus(const QString &message);
    void requestNextSubscribedHeader();
    void cancelSubscriptionWorkers();
    QStringList subscribedGroups() const;
    QList<SubscriptionWorker *> m_subscriptionWorkers;
    quint64 m_subscriptionGeneration = 0;
    int m_pendingLanes = 0, m_cachedGroups = 0;
    QStringList m_retryGroups;
    QStringList m_groupSource;
    QSet<QString> m_subscribedRows, m_newRows;
    QBrush m_groupTextBrush, m_groupCountBrush, m_serverCountBrush;
    QHash<QString, QTreeWidgetItem *> m_groupRows;
    QSettings m_settings;
    QString m_appliedTheme = QStringLiteral("Default");
    QStringList directoryCache(const QString &key) const;
    void migrateDirectoryCaches();
    QThreadPool m_countPool;
    quint64 m_countSerial = 0;
    QHash<QString, quint64> m_countRequests;
    void composePost(const QString &initialGroup, const QString &initialSubject, const QString &initialBody,
                     const QString &replyToMessageId = {}, const QString &replyToReferences = {},
                     bool restoreDraftDestination = true, const QStringList &originalGroups = {},
                     const QString &requestedFollowup = {});
    QString groupLabel(const QString &group) const;
    void prepareExplicitHeaderRetrieval(const QString &group);
    QString replyIntroduction() const;
    QString profileSettingKey(const QString &key) const;
    QString serverSettingKey(const QString &key) const;
    QString serverScopeId() const;
    QString databaseGroup(const QString &group) const;
    bool isSubscribed(const QString &group) const;
    void setGroupSubscribed(QTreeWidgetItem *item, bool subscribed);
    void updateGroupSubscriptionUi(QTreeWidgetItem *item);
    void refreshGroupRow(const QString &group);
    void receiveHeaders(const QString &group, const QVector<ArticleHeader> &headers, bool dateSample);
    void applyHeaders(const QString &group, const QVector<ArticleHeader> &headers, bool alreadyCached, bool cacheOnly = false, bool dateSample = false);
    void pruneSubscriptionsToDirectory();
    void loadScoreRules();
    void persistScoreRules();
    void refreshArticleScores();
    void requestNextBinaryPart();
    void finishBinaryDownload();
    QTreeWidget *m_groups;
    QTreeWidget *m_articles;
    QTextBrowser *m_reader;
    QLabel *m_status;
    QLabel *m_articleCounts;
    QLineEdit *m_filter;
    QDate m_filterFrom, m_filterThrough;
    QAction *m_dateFilterAction = nullptr;
    QComboBox *m_viewFilter;
    QTableWidget *m_tasks;
    QLineEdit *m_groupSearch;
    QTimer *m_groupSearchTimer;
    QComboBox *m_groupView;
    void refreshServerSwitcher();
    QComboBox *m_profileSwitcher;
    QProgressBar *m_activity;
    QToolButton *m_headerToggle;
    QLabel *m_articleMeta;
    QLabel *m_articleFace = nullptr;
    QSplitter *m_articleSplitter;
    QSplitter *m_mainSplitter;
    QStringList m_allGroups;
    int m_groupInsertIndex = 0;
    int m_groupSearchGeneration = 0;
    quint64 m_articleRenderGeneration = 0;
    Database *m_database;
    NntpClient *m_client;
    QString m_currentGroup;
    QString m_displayedGroup;
    QVector<ArticleHeader> eligibleHeaders(const QString &group, const QVector<ArticleHeader> &headers) const;
    QString m_beforeDateGroup;
    int m_beforeDateMode = 0;
    bool m_restoreDateSnapshot = false;
    QVector<ArticleHeader> m_beforeDateHeaders;
    struct HiddenCounts { qsizetype killfile; qsizetype filters; };
    HiddenCounts m_beforeDateHidden{};
    HiddenCounts m_listHidden{};
    void renderHeaderList(const QString &group, const QVector<ArticleHeader> &candidates,
                          std::function<void(bool)> onFinished = {}, HiddenCounts hidden = {0, 0});
    quint64 m_filterRenderGeneration = 0;
    QVector<ArticleHeader> m_unfilteredHeaders;
    QVector<ArticleHeader> m_currentHeaders;
    Article m_currentArticle;
    bool m_showAllHeaders = false;
    int m_pendingArticleRow = -1;
    QStringList m_headerRefreshQueue;
    int m_headerRefreshIndex = 0;
    bool m_refreshingSubscriptions = false;
    bool m_subscriptionClickInProgress = false;
    bool m_threadArticles = true;
    QString articleSortPrefix() const;
    void loadArticleSort();
    bool m_rememberBranches = false;
    QVariantMap m_branchStates;

    bool m_userSelectedGroup = false;
    bool m_recentSampleOnly = false;
    bool m_applyRulesToCurrentView = false;
    qint64 m_lastServerLow = 0;
    qint64 m_lastServerHigh = 0;
    int m_articleSortColumn = 5;
    Qt::SortOrder m_articleSortOrder = Qt::DescendingOrder;
    QVector<ScoreRule> m_scoreRules;
    bool m_binaryQueueActive = false;
    QVector<ArticleHeader> m_binaryHeaders;
    QVector<BinaryPart> m_binaryParts;
    int m_binaryQueueIndex = 0;
    int m_binaryRetryCount = 0;
    QString m_binaryGroup;
    QHash<QString, QAction *> m_themeIconActions;
    QString m_pendingMessageId;
    QString m_pendingDirectGroup;
    QString m_pendingDraftPrefix;
    QFile m_uploadFile;
    QByteArray m_uploadArticle;
    QString m_uploadId;
    qint64 m_uploadSize = 0;
    QDateTime m_uploadModified;
    int m_uploadPart = 0;
    int m_uploadTotal = 0;
    qint64 m_postHistoryId = 0;
    void submitPost(const QByteArray &article);
    void showPostingHistory();
    void postNextFilePart();
    struct NavigationEntry { QString group; QString messageId; };
    QVector<NavigationEntry> m_backHistory;
    QVector<NavigationEntry> m_forwardHistory;
    bool m_restoringNavigation = false;
};
