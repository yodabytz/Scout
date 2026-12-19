#pragma once

#include "core/article.h"
#include "core/scoring.h"
#include "binaries/decoder.h"

#include <QMainWindow>
#include <QHash>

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
class Database;
class NntpClient;
class SettingsDialog;
class QTimer;
class QAction;

class MainWindow final : public QMainWindow {
    Q_OBJECT
    friend class RefreshTest;
public:
    explicit MainWindow(QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *event) override;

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
    void catchUpGroup();
    void retrieveAllGroupHeaders();
    void loadOlderArticles();
    void sampleRecentHeaders();
    void jumpToMessageId();
    void openMessageId(const QString &messageId, bool forceRefresh = false);
    void navigateBack();
    void navigateForward();
    void getNewSelectedGroupHeaders();
    void showHelpCenter();
    void connectOnStartup();
    void refreshSubscribedHeaders();
    void handleConnected();
    void applyTheme(bool dark);
    void customizeTheme();
    void chooseTheme();
    void configureScoring();
    void switchProfile(const QString &profile);
    void openLogFolder();
    void finishDirectArticle(const Article &article);
    void nextUnreadArticle();
    void ignoreSelectedSubthread();
    void pageArticleDown();
    void pageArticleUp();

private:
    void createMenus();
    void startConnection(const SettingsDialog &dialog);
    void renderArticle();
    void updateThreadMarker(QTreeWidgetItem *item);
    void expandThreadFully(QTreeWidgetItem *item);
    void markArticleRead(int row);
    void setStatus(const QString &message);
    void requestNextSubscribedHeader();
    void composePost(const QString &initialGroup, const QString &initialSubject, const QString &initialBody,
                     const QString &replyToMessageId = {}, const QString &replyToReferences = {},
                     bool restoreDraftDestination = true);
    QString groupLabel(const QString &group) const;
    void prepareExplicitHeaderRetrieval(const QString &group);
    QString replyIntroduction() const;
    QString profileSettingKey(const QString &key) const;
    QString serverSettingKey(const QString &key) const;
    QString serverScopeId() const;
    QString databaseGroup(const QString &group) const;
    bool isSubscribed(const QString &group) const;
    void updateGroupSubscriptionUi(QTreeWidgetItem *item);
    void refreshGroupRow(const QString &group);
    void applyHeaders(const QString &group, const QVector<ArticleHeader> &headers, bool alreadyCached, bool cacheOnly = false);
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
    QLineEdit *m_filter;
    QComboBox *m_viewFilter;
    QTableWidget *m_tasks;
    QLineEdit *m_groupSearch;
    QTimer *m_groupSearchTimer;
    QComboBox *m_groupView;
    QComboBox *m_profileSwitcher;
    QProgressBar *m_activity;
    QToolButton *m_headerToggle;
    QLabel *m_articleMeta;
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
    QVector<ArticleHeader> m_currentHeaders;
    Article m_currentArticle;
    bool m_showAllHeaders = false;
    int m_pendingArticleRow = -1;
    QStringList m_headerRefreshQueue;
    int m_headerRefreshIndex = 0;
    bool m_refreshingSubscriptions = false;
    bool m_directoryRefreshOnConnect = false;
    bool m_subscriptionClickInProgress = false;
    bool m_expandingThread = false;
    bool m_userSelectedGroup = false;
    bool m_recentSampleOnly = false;
    bool m_applyRulesToCurrentView = false;
    qint64 m_lastServerLow = 0;
    qint64 m_lastServerHigh = 0;
    int m_articleSortColumn = 5;
    Qt::SortOrder m_articleSortOrder = Qt::DescendingOrder;
    QVector<ScoreRule> m_scoreRules;
    bool m_binaryQueueActive = false;
    QVector<qint64> m_binaryArticleNumbers;
    QVector<BinaryPart> m_binaryParts;
    int m_binaryQueueIndex = 0;
    int m_binaryRetryCount = 0;
    QString m_binaryGroup;
    QHash<QString, QAction *> m_themeIconActions;
    QString m_pendingMessageId;
    QString m_pendingDirectGroup;
    QString m_pendingDraftPrefix;
    struct NavigationEntry { QString group; QString messageId; };
    QVector<NavigationEntry> m_backHistory;
    QVector<NavigationEntry> m_forwardHistory;
    bool m_restoringNavigation = false;
};
