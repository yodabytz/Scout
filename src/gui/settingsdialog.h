#pragma once

#include <QDialog>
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

protected:
    void accept() override;

private:
    void loadProfile(const QString &name);
    void saveProfile(const QString &name);
    QString activeProfileName() const;
    void refreshProfileList();

    QListWidget *m_sections;
    QStackedWidget *m_pages;
    QListWidget *m_savedProfiles;
    QComboBox *m_editProfile;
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
    QLineEdit *m_profileName;
    QTableWidget *m_customHeaders;
    QCheckBox *m_spellCheckEnabled;
    QLineEdit *m_dictionaryPath;
};
