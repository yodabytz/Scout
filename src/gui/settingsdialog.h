#pragma once

#include <QDialog>
#include <QMap>
#include <QVariantMap>
#include <QSet>
#include <QNetworkProxy>

class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QCheckBox;
class QComboBox;
class QListWidget;
class QStackedWidget;
class QPushButton;
class QTableWidget;

class SettingsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(QWidget *parent = nullptr);
    QString host() const;
    quint16 port() const;
    bool tls() const;
    QString username() const;
    QString password() const;
    QString proxyType() const;
    QString proxyHost() const;
    quint16 proxyPort() const;
    QString fromAddress() const;
    QString realName() const;
    QString organization() const;
    QString signature() const;
    QString xface() const;
    bool connectOnStartup() const;
    QString profileName() const;
    static QString serverDisplayName(const QString &server);
    static QString postingProfileForServer(const QString &server);

    void reject() override;

signals:
    void managePluginsRequested();

protected:
    void accept() override;

private:
    void selectServer(const QString &name);
    void selectIdentity(const QString &name);
    void captureServer();
    void captureIdentity();
    void refreshSelectors();
    void newEntry(bool server);
    void addNamedEntry(bool server, const QString &name);
    void addRootBadger();
    void deleteIdentity();
    QStringList m_servers, m_identities;
    QString m_server, m_identity, m_activeServer;
    QMap<QString, QString> m_assignments, m_serverLabels;
    QMap<QString, QVariantMap> m_serverEdits, m_identityEdits;
    QSet<QString> m_deletedServers, m_deletedIdentities;
    QComboBox *m_assignedProfile;
    QPushButton *m_deleteIdentity;

    QListWidget *m_sections;
    QStackedWidget *m_pages;
    QListWidget *m_savedProfiles;
    QComboBox *m_editProfile;
    QComboBox *m_profileTheme;
    QComboBox *m_profilePublicKey;
    QComboBox *m_language;
    QPushButton *m_addProfile;
    QPushButton *m_removeProfile;
    QLineEdit *m_host;
    QSpinBox *m_port;
    QCheckBox *m_tls;
    QLineEdit *m_user;
    QLineEdit *m_password;
    QComboBox *m_proxyType;
    QLineEdit *m_proxyHost;
    QSpinBox *m_proxyPort;
    QLineEdit *m_from;
    QLineEdit *m_realName;
    QLineEdit *m_organization;
    QPlainTextEdit *m_signature;
    QPlainTextEdit *m_replyIntroduction;
    QLineEdit *m_xface;
    QCheckBox *m_connectOnStartup;
    QTableWidget *m_customHeaders;
    bool m_saving = false;
    QCheckBox *m_syncCrossposts;
    QLineEdit *m_pgpFingerprint;
    QCheckBox *m_includePgpKey;
    QCheckBox *m_readerLetters;
    QCheckBox *m_threadArticles;
    QCheckBox *m_rememberBranches;
    QCheckBox *m_showPgpKeys;
    QCheckBox *m_spellCheckEnabled;
    QLineEdit *m_dictionaryPath;
};
