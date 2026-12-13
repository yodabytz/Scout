#include "settingsdialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QComboBox>

SettingsDialog::SettingsDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Scout Settings"));
    resize(760, 500);
    m_host = new QLineEdit(this); m_host->setPlaceholderText(tr("news.example.com"));
    m_port = new QSpinBox(this); m_port->setRange(1, 65535); m_port->setValue(563);
    m_tls = new QCheckBox(tr("Use TLS"), this); m_tls->setChecked(true);
    m_user = new QLineEdit(this);
    m_password = new QLineEdit(this); m_password->setEchoMode(QLineEdit::Password);
    m_proxyType = new QComboBox(this); m_proxyType->addItem(tr("No proxy"), QStringLiteral("none")); m_proxyType->addItem(tr("SOCKS5"), QStringLiteral("socks5")); m_proxyType->addItem(tr("HTTP CONNECT"), QStringLiteral("http"));
    m_proxyHost = new QLineEdit(this); m_proxyPort = new QSpinBox(this); m_proxyPort->setRange(1, 65535); m_proxyPort->setValue(1080);
    m_profileName = new QLineEdit(this); m_profileName->setPlaceholderText(tr("Personal, work, or provider name"));
    m_from = new QLineEdit(this); m_realName = new QLineEdit(this); m_organization = new QLineEdit(this); m_signature = new QLineEdit(this); m_signature->setPlaceholderText(tr("Optional signature text")); m_xface = new QLineEdit(this); m_xface->setPlaceholderText(tr("Optional encoded X-Face value")); m_connectOnStartup = new QCheckBox(tr("Connect and retrieve headers on Scout startup"), this);
    auto *serverForm = new QFormLayout;
    serverForm->addRow(tr("Server:"), m_host); serverForm->addRow(tr("Port:"), m_port);
    serverForm->addRow(QString(), m_tls); serverForm->addRow(tr("Username:"), m_user); serverForm->addRow(tr("Password:"), m_password);
    auto *proxy = new QGroupBox(tr("Proxy"), this); auto *proxyForm = new QFormLayout(proxy);
    proxyForm->addRow(tr("Type:"), m_proxyType); proxyForm->addRow(tr("Host:"), m_proxyHost); proxyForm->addRow(tr("Port:"), m_proxyPort);
    auto *serverPage = new QWidget(this); auto *serverPageLayout = new QHBoxLayout(serverPage);
    auto *savedPanel = new QWidget(serverPage); auto *savedLayout = new QVBoxLayout(savedPanel); savedLayout->setContentsMargins(0, 0, 8, 0);
    savedLayout->addWidget(new QLabel(tr("Saved servers"), savedPanel));
    m_savedProfiles = new QListWidget(savedPanel); m_savedProfiles->setMinimumWidth(180); m_savedProfiles->setToolTip(tr("Select a saved server and profile")); savedLayout->addWidget(m_savedProfiles, 1);
    auto *profileButtons = new QHBoxLayout; m_addProfile = new QPushButton(tr("New"), savedPanel); m_removeProfile = new QPushButton(tr("Remove"), savedPanel); profileButtons->addWidget(m_addProfile); profileButtons->addWidget(m_removeProfile); savedLayout->addLayout(profileButtons);
    auto *serverEditor = new QWidget(serverPage); auto *serverEditorLayout = new QVBoxLayout(serverEditor); serverEditorLayout->setContentsMargins(0, 0, 0, 0); serverEditorLayout->addWidget(new QLabel(tr("Connection details"), serverEditor)); serverEditorLayout->addLayout(serverForm); serverEditorLayout->addWidget(proxy); serverEditorLayout->addStretch();
    serverPageLayout->addWidget(savedPanel); serverPageLayout->addWidget(serverEditor, 1);

    auto *profilePage = new QWidget(this); auto *profileForm = new QFormLayout(profilePage);
    profileForm->addRow(tr("Profile name:"), m_profileName);
    profileForm->addRow(tr("From address:"), m_from); profileForm->addRow(tr("Real name:"), m_realName); profileForm->addRow(tr("Organization:"), m_organization); profileForm->addRow(tr("Signature:"), m_signature); profileForm->addRow(tr("X-Face:"), m_xface);
    profileForm->addRow(new QLabel(tr("These identity values are used when posting or replying from the selected server profile."), profilePage));
    auto *readingPage = new QWidget(this); auto *readingLayout = new QVBoxLayout(readingPage); readingLayout->addWidget(new QLabel(tr("Reading"), readingPage)); readingLayout->addWidget(new QLabel(tr("Header retrieval, threading and article appearance can be adjusted from the main View menu and toolbar."), readingPage)); readingLayout->addWidget(m_connectOnStartup); readingLayout->addStretch();
    auto *lookPage = new QWidget(this); auto *lookLayout = new QVBoxLayout(lookPage); lookLayout->addWidget(new QLabel(tr("Look & Feel"), lookPage)); lookLayout->addWidget(new QLabel(tr("Use View → Customize Theme to change fonts, quote colors, header colors and light/dark appearance."), lookPage)); lookLayout->addStretch();
    auto *postingPage = new QWidget(this); auto *postingLayout = new QVBoxLayout(postingPage); postingLayout->addWidget(new QLabel(tr("Posting"), postingPage)); postingLayout->addWidget(new QLabel(tr("Posting identities and server selection are managed on the Profiles and Servers pages."), postingPage)); postingLayout->addStretch();
    auto *advancedPage = new QWidget(this); auto *advancedLayout = new QVBoxLayout(advancedPage); advancedLayout->addWidget(new QLabel(tr("Advanced"), advancedPage)); advancedLayout->addWidget(new QLabel(tr("Connection diagnostics are available from Help → Open Log Folder."), advancedPage)); advancedLayout->addStretch();

    m_sections = new QListWidget(this); m_sections->addItems({tr("Servers"), tr("Profiles"), tr("Reading"), tr("Look & Feel"), tr("Posting"), tr("Advanced")}); m_sections->setFixedWidth(125); m_sections->setCurrentRow(0);
    m_pages = new QStackedWidget(this); m_pages->addWidget(serverPage); m_pages->addWidget(profilePage); m_pages->addWidget(readingPage); m_pages->addWidget(lookPage); m_pages->addWidget(postingPage); m_pages->addWidget(advancedPage);
    connect(m_sections, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *content = new QHBoxLayout; content->addWidget(m_sections); content->addWidget(m_pages, 1);
    auto *layout = new QVBoxLayout(this); layout->addLayout(content, 1); layout->addWidget(buttons);
    QSettings settings; const QString active = settings.value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString();
    refreshProfileList(); loadProfile(active);
    connect(m_savedProfiles, &QListWidget::currentTextChanged, this, [this](const QString &name) { if (name.isEmpty() || name == activeProfileName()) return; saveProfile(activeProfileName()); loadProfile(name); });
    connect(m_addProfile, &QPushButton::clicked, this, [this] { bool ok = false; const QString name = QInputDialog::getText(this, tr("New server profile"), tr("Profile name:"), QLineEdit::Normal, tr("New Server"), &ok).trimmed(); if (!ok || name.isEmpty()) return; saveProfile(activeProfileName()); QSettings settings; auto names = settings.value(QStringLiteral("profileNames"), QStringList{QStringLiteral("Default")}).toStringList(); if (!names.contains(name)) names << name; settings.setValue(QStringLiteral("profileNames"), names); settings.sync(); loadProfile(name); QSignalBlocker blocker(m_savedProfiles); refreshProfileList(); const auto matches = m_savedProfiles->findItems(name, Qt::MatchExactly); if (!matches.isEmpty()) m_savedProfiles->setCurrentItem(matches.first()); });
    connect(m_removeProfile, &QPushButton::clicked, this, [this] { const auto name = activeProfileName(); if (name.isEmpty() || name == QStringLiteral("Default")) return; QSettings settings; settings.remove(QStringLiteral("profiles/%1").arg(name)); auto names = settings.value(QStringLiteral("profileNames")).toStringList(); names.removeAll(name); settings.setValue(QStringLiteral("profileNames"), names); settings.sync(); refreshProfileList(); loadProfile(names.value(0, QStringLiteral("Default"))); });

    if (m_host->text().isEmpty()) {
        const auto legacyPath = QStandardPaths::writableLocation(QStandardPaths::HomeLocation) + QStringLiteral("/.config/usenet_tor/config.ini");
        QSettings legacy(legacyPath, QSettings::IniFormat);
        if (!legacy.value(QStringLiteral("nntp/host")).toString().isEmpty()) {
            m_host->setText(legacy.value(QStringLiteral("nntp/host")).toString());
            m_port->setValue(legacy.value(QStringLiteral("nntp/port"), 563).toInt());
            m_tls->setChecked(legacy.value(QStringLiteral("nntp/tls"), true).toBool());
            m_user->setText(legacy.value(QStringLiteral("nntp/username")).toString());
            m_password->setText(legacy.value(QStringLiteral("nntp/password")).toString());
            m_proxyHost->setText(legacy.value(QStringLiteral("proxy/host")).toString());
            m_proxyPort->setValue(legacy.value(QStringLiteral("proxy/port"), 1080).toInt());
            m_from->setText(legacy.value(QStringLiteral("identity/from")).toString());
            m_realName->setText(legacy.value(QStringLiteral("identity/real_name")).toString());
            m_organization->setText(legacy.value(QStringLiteral("identity/organization")).toString());
            const auto legacyProxy = legacy.value(QStringLiteral("proxy/type"), QStringLiteral("none")).toString();
            m_proxyType->setCurrentIndex(m_proxyType->findData(legacyProxy));
        }
    }
}

QString SettingsDialog::host() const { return m_host->text().trimmed(); }
quint16 SettingsDialog::port() const { return static_cast<quint16>(m_port->value()); }
bool SettingsDialog::tls() const { return m_tls->isChecked(); }
QString SettingsDialog::username() const { return m_user->text(); }
QString SettingsDialog::password() const { return m_password->text(); }
QString SettingsDialog::proxyType() const { return m_proxyType->currentData().toString(); }
QString SettingsDialog::proxyHost() const { return m_proxyHost->text().trimmed(); }
quint16 SettingsDialog::proxyPort() const { return static_cast<quint16>(m_proxyPort->value()); }
QString SettingsDialog::fromAddress() const { return m_from->text().trimmed(); }
QString SettingsDialog::realName() const { return m_realName->text().trimmed(); }
QString SettingsDialog::organization() const { return m_organization->text().trimmed(); }
QString SettingsDialog::signature() const { return m_signature->text(); }
QString SettingsDialog::xface() const { return m_xface->text().trimmed(); }
bool SettingsDialog::connectOnStartup() const { return m_connectOnStartup->isChecked(); }
QString SettingsDialog::profileName() const { return m_profileName->text().trimmed().isEmpty() ? QStringLiteral("Default") : m_profileName->text().trimmed(); }

void SettingsDialog::accept()
{
    const QString name = profileName(); saveProfile(name); QSettings settings; QStringList names = settings.value(QStringLiteral("profileNames")).toStringList(); if (!names.contains(name)) names << name; settings.setValue(QStringLiteral("profileNames"), names); settings.setValue(QStringLiteral("activeProfile"), name); settings.sync();
    QDialog::accept();
}

QString SettingsDialog::activeProfileName() const { return m_profileName->text().trimmed().isEmpty() ? QStringLiteral("Default") : m_profileName->text().trimmed(); }

void SettingsDialog::loadProfile(const QString &name)
{
    QSettings settings; const QString prefix = QStringLiteral("profiles/%1/").arg(name);
    auto value = [&](const QString &key, const QVariant &fallback = {}) { return settings.contains(prefix + key) ? settings.value(prefix + key) : settings.value(key, fallback); };
    m_profileName->setText(name); m_host->setText(value(QStringLiteral("server/host")).toString()); m_port->setValue(value(QStringLiteral("server/port"), 563).toInt()); m_tls->setChecked(value(QStringLiteral("server/tls"), true).toBool()); m_user->setText(value(QStringLiteral("server/username")).toString()); m_password->setText(value(QStringLiteral("server/password")).toString()); m_proxyHost->setText(value(QStringLiteral("proxy/host")).toString()); m_proxyPort->setValue(value(QStringLiteral("proxy/port"), 1080).toInt()); m_from->setText(value(QStringLiteral("profile/from")).toString()); m_realName->setText(value(QStringLiteral("profile/realName")).toString()); m_organization->setText(value(QStringLiteral("profile/organization")).toString()); m_signature->setText(value(QStringLiteral("profile/signature")).toString()); m_xface->setText(value(QStringLiteral("profile/xface")).toString()); m_connectOnStartup->setChecked(value(QStringLiteral("server/connectOnStartup"), false).toBool()); m_proxyType->setCurrentIndex(m_proxyType->findData(value(QStringLiteral("proxy/type"), QStringLiteral("none")).toString()));
}

void SettingsDialog::saveProfile(const QString &name)
{
    if (name.trimmed().isEmpty()) return;
    QSettings settings; const QString prefix = QStringLiteral("profiles/%1/").arg(name.trimmed()); settings.setValue(prefix + QStringLiteral("server/host"), host()); settings.setValue(prefix + QStringLiteral("server/port"), port()); settings.setValue(prefix + QStringLiteral("server/tls"), tls()); settings.setValue(prefix + QStringLiteral("server/username"), username());
    // A password editor may be intentionally left blank while changing other
    // settings. Do not silently erase an existing credential in that case.
    if (!password().isEmpty() || !settings.contains(prefix + QStringLiteral("server/password"))) settings.setValue(prefix + QStringLiteral("server/password"), password());
    settings.setValue(prefix + QStringLiteral("proxy/type"), proxyType()); settings.setValue(prefix + QStringLiteral("proxy/host"), proxyHost()); settings.setValue(prefix + QStringLiteral("proxy/port"), proxyPort()); settings.setValue(prefix + QStringLiteral("profile/from"), fromAddress()); settings.setValue(prefix + QStringLiteral("profile/realName"), realName()); settings.setValue(prefix + QStringLiteral("profile/organization"), organization()); settings.setValue(prefix + QStringLiteral("profile/signature"), signature()); settings.setValue(prefix + QStringLiteral("profile/xface"), xface()); settings.setValue(prefix + QStringLiteral("server/connectOnStartup"), connectOnStartup());
}

void SettingsDialog::refreshProfileList()
{
    QSettings settings; auto names = settings.value(QStringLiteral("profileNames"), QStringList{QStringLiteral("Default")}).toStringList(); if (names.isEmpty()) names << QStringLiteral("Default"); m_savedProfiles->clear(); m_savedProfiles->addItems(names); const auto active = settings.value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString(); const auto matches = m_savedProfiles->findItems(active, Qt::MatchExactly); if (!matches.isEmpty()) m_savedProfiles->setCurrentItem(matches.first());
}
