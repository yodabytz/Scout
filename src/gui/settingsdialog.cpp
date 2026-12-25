#include "themesettings.h"
#include "settingsdialog.h"
#include "nntp/nntpclient.h"
#include <QDesktopServices>
#include <QMenu>
#include <QUrl>
#include "core/article.h"
#include <QScrollArea>
#include <QAction>
#include <QUuid>
#include <QThread>
#include <memory>
#include <algorithm>
#include "i18n/language.h"
#include <QMessageBox>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QFontDatabase>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QComboBox>
#include <QHeaderView>
#include <QTableWidget>
#include <QFileDialog>

SettingsDialog::SettingsDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Scout Settings"));
    resize(1040, 650);
    m_host = new QLineEdit(this); m_host->setPlaceholderText(tr("news.example.com"));
    m_port = new QSpinBox(this); m_port->setRange(1, 65535); m_port->setValue(563);
    m_tls = new QCheckBox(tr("Use TLS"), this); m_tls->setChecked(true);
    m_user = new QLineEdit(this);
    m_password = new QLineEdit(this); m_password->setEchoMode(QLineEdit::Password);
    m_proxyType = new QComboBox(this); m_proxyType->addItem(tr("No proxy"), QStringLiteral("none")); m_proxyType->addItem(tr("SOCKS5"), QStringLiteral("socks5")); m_proxyType->addItem(tr("HTTP CONNECT"), QStringLiteral("http"));
    m_proxyHost = new QLineEdit(this); m_proxyPort = new QSpinBox(this); m_proxyPort->setRange(1, 65535); m_proxyPort->setValue(1080);
    m_from = new QLineEdit(this); m_realName = new QLineEdit(this); m_organization = new QLineEdit(this); m_signature = new QPlainTextEdit(this);
    m_signature->setObjectName(QStringLiteral("profileSignature"));
    m_signature->setPlaceholderText(tr("Optional signature text. Press Enter for a new line."));
    m_signature->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_signature->setFixedHeight(110);
    m_signature->setTabChangesFocus(true); m_xface = new QLineEdit(this); m_xface->setPlaceholderText(tr("Optional encoded X-Face value")); m_connectOnStartup = new QCheckBox(tr("Connect and retrieve headers on Scout startup"), this);
    // macOS defaults to centered, non-growing form fields. Use the full pane.
    const auto expandForm = [](QFormLayout *form) {
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    };
    auto *serverForm = new QFormLayout;
    expandForm(serverForm);
    serverForm->addRow(tr("Server:"), m_host); serverForm->addRow(tr("Port:"), m_port);
    serverForm->addRow(QString(), m_tls); serverForm->addRow(tr("Username:"), m_user); serverForm->addRow(tr("Password:"), m_password);
    m_assignedProfile = new QComboBox(this);
    m_assignedProfile->setObjectName("serverPostingProfile");
    serverForm->addRow(tr("Posting profile:"), m_assignedProfile);
    auto *proxy = new QGroupBox(tr("Proxy"), this); auto *proxyForm = new QFormLayout(proxy); expandForm(proxyForm);
    proxyForm->addRow(tr("Type:"), m_proxyType); proxyForm->addRow(tr("Host:"), m_proxyHost); proxyForm->addRow(tr("Port:"), m_proxyPort);
    auto *serverPage = new QWidget(this); auto *serverPageLayout = new QHBoxLayout(serverPage);
    auto *savedPanel = new QWidget(serverPage); savedPanel->setMaximumWidth(220); auto *savedLayout = new QVBoxLayout(savedPanel); savedLayout->setContentsMargins(0, 0, 8, 0);
    savedLayout->addWidget(new QLabel(tr("Saved servers"), savedPanel));
    m_savedProfiles = new QListWidget(savedPanel); m_savedProfiles->setMinimumWidth(180); m_savedProfiles->setObjectName("savedServers"); m_savedProfiles->setToolTip(tr("Double-click a server name to rename it")); savedLayout->addWidget(m_savedProfiles, 1);
    m_savedProfiles->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_savedProfiles->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_savedProfiles->addAction(tr("Rename server"), this, [this] {
        if (auto *item = m_savedProfiles->currentItem()) m_savedProfiles->editItem(item);
    });
    auto *profileButtons = new QHBoxLayout; m_addProfile = new QPushButton(tr("New"), savedPanel); m_removeProfile = new QPushButton(tr("Delete…"), savedPanel); m_removeProfile->setObjectName("deleteServer"); profileButtons->addWidget(m_addProfile); profileButtons->addWidget(m_removeProfile); savedLayout->addLayout(profileButtons);
    auto *serverEditor = new QWidget(serverPage); auto *serverEditorLayout = new QVBoxLayout(serverEditor); serverEditorLayout->setContentsMargins(0, 0, 0, 0); serverEditorLayout->addWidget(new QLabel(tr("Connection details"), serverEditor)); serverEditorLayout->addLayout(serverForm); serverEditorLayout->addWidget(proxy); serverEditorLayout->addStretch();
    serverPageLayout->addWidget(savedPanel); serverPageLayout->addWidget(serverEditor, 1);

    auto *profilePage = new QWidget(this); auto *profilePageLayout = new QVBoxLayout(profilePage); auto *profileForm = new QFormLayout; expandForm(profileForm);
    m_editProfile = new QComboBox(profilePage);
    m_editProfile->setObjectName(QStringLiteral("editProfileSelector"));
    m_editProfile->setToolTip(tr("Choose the profile to edit without switching the active server"));
    profileForm->addRow(tr("Profile:"), m_editProfile);
    auto *identityButtons = new QHBoxLayout;
    auto *addIdentity = new QPushButton(tr("New profile"), profilePage);
    m_deleteIdentity = new QPushButton(tr("Delete profile…"), profilePage);
    m_deleteIdentity->setObjectName("deletePostingProfile");
    identityButtons->addWidget(addIdentity);
    identityButtons->addWidget(m_deleteIdentity);
    identityButtons->addStretch();
    profileForm->addRow(QString(), identityButtons);
    m_profileTheme = new QComboBox(profilePage);
    m_profileTheme->setObjectName("postingProfileTheme");
    m_profileTheme->addItem(tr("Use Scout’s theme"), QString());
    QSettings themeSettings;
    for (const auto &theme : ScoutThemes::installedThemeNames(themeSettings))
        m_profileTheme->addItem(theme, theme);
    profileForm->addRow(tr("Theme:"), m_profileTheme);
    profileForm->addRow(tr("From address:"), m_from); profileForm->addRow(tr("Real name:"), m_realName); profileForm->addRow(tr("Organization:"), m_organization); profileForm->addRow(tr("Signature:"), m_signature); profileForm->addRow(tr("X-Face:"), m_xface);
    m_pgpFingerprint = new QLineEdit(profilePage);
    m_pgpFingerprint->setPlaceholderText(tr("Optional · match From address when blank"));
    profileForm->addRow(tr("OpenPGP key fingerprint:"), m_pgpFingerprint);
    m_profilePublicKey = new QComboBox(profilePage);
    m_profilePublicKey->setObjectName("profilePublicKeyInPosts");
    m_profilePublicKey->addItem(tr("Use Writing default"), QString());
    m_profilePublicKey->addItem(tr("Include my public key"), "include");
    m_profilePublicKey->addItem(tr("Leave my public key out"), "omit");
    profileForm->addRow(tr("Public key in posts:"), m_profilePublicKey);
    m_replyIntroduction = new QPlainTextEdit(profilePage);
    m_replyIntroduction->setObjectName(QStringLiteral("replyIntroduction"));
    m_replyIntroduction->setTabChangesFocus(true);
    m_replyIntroduction->setFixedHeight(76);
    m_replyIntroduction->setPlaceholderText(tr("Leave blank to omit the reply introduction."));
    profileForm->addRow(tr("Reply introduction:"), m_replyIntroduction);
    auto *introHelp = new QLabel(tr("Use {name}, {author} (name and address), {email}, {subject}, {message-id}, {date}, {time}, or {timezone}. Date codes: %d day, %m month, %Y year, %y short year; %H hour, %I 12-hour, %M minute, %S second, %p AM/PM, %z UTC offset; %a/%A weekday, %b/%B month name. %% gives a percent sign. Dates use the original article’s time and timezone. Blank disables the introduction."), profilePage);
    introHelp->setWordWrap(true);
    profileForm->addRow(QString(), introHelp);
    auto *introPreview = new QLabel(tr("No reply introduction"), profilePage);
    introPreview->setObjectName(QStringLiteral("replyIntroductionPreview"));
    introPreview->setTextFormat(Qt::PlainText);
    introPreview->setWordWrap(true);
    introPreview->setTextInteractionFlags(Qt::TextSelectableByMouse);
    profileForm->addRow(tr("Example:"), introPreview);
    connect(m_replyIntroduction, &QPlainTextEdit::textChanged, this, [this, introPreview] {
        ArticleHeader sample;
        sample.author = QStringLiteral("Alex Example <alex@example.org>");
        sample.subject = tr("An example discussion");
        sample.messageId = QStringLiteral("<example@example.org>");
        sample.date = QDateTime::fromString(QStringLiteral("2026-12-18T14:05:09+00:00"), Qt::ISODate);
        const auto text = formatReplyIntroduction(m_replyIntroduction->toPlainText(), sample);
        introPreview->setText(text.trimmed().isEmpty() ? tr("No reply introduction") : text);
    });
    auto *resetIntro = new QPushButton(tr("Reset introduction"), profilePage);
    connect(resetIntro, &QPushButton::clicked, this, [this] { m_replyIntroduction->setPlainText(defaultReplyIntroduction()); });
    profileForm->addRow(QString(), resetIntro);
    profilePageLayout->addLayout(profileForm);
    profilePageLayout->addWidget(new QLabel(tr("These identity values are used when posting or replying from the selected server profile."), profilePage));
    auto *customHeadersBox = new QGroupBox(tr("Custom outgoing headers"), profilePage);
    customHeadersBox->setToolTip(tr("These headers belong only to the selected posting profile and are added to new posts."));
    auto *customHeadersLayout = new QVBoxLayout(customHeadersBox);
    m_customHeaders = new QTableWidget(customHeadersBox);
    m_customHeaders->setColumnCount(2);
    m_customHeaders->setHorizontalHeaderLabels({tr("Header name"), tr("Value")});
    m_customHeaders->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_customHeaders->horizontalHeader()->setStretchLastSection(true);
    m_customHeaders->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_customHeaders->setSelectionMode(QAbstractItemView::SingleSelection);
    m_customHeaders->setMinimumHeight(120);
    auto *customHeaderButtons = new QHBoxLayout;
    auto *addCustomHeader = new QPushButton(tr("Add header"), customHeadersBox);
    auto *removeCustomHeader = new QPushButton(tr("Remove selected"), customHeadersBox);
    customHeaderButtons->addWidget(addCustomHeader); customHeaderButtons->addWidget(removeCustomHeader); customHeaderButtons->addStretch(1);
    customHeadersLayout->addWidget(m_customHeaders); customHeadersLayout->addLayout(customHeaderButtons);
    profilePageLayout->addWidget(customHeadersBox, 1);
    connect(addCustomHeader, &QPushButton::clicked, this, [this] {
        const int row = m_customHeaders->rowCount();
        m_customHeaders->insertRow(row);
        m_customHeaders->setItem(row, 0, new QTableWidgetItem(QStringLiteral("X-")));
        m_customHeaders->setItem(row, 1, new QTableWidgetItem);
        m_customHeaders->setCurrentCell(row, 0);
        m_customHeaders->editItem(m_customHeaders->item(row, 0));
    });
    connect(removeCustomHeader, &QPushButton::clicked, this, [this] {
        if (m_customHeaders->currentRow() >= 0) m_customHeaders->removeRow(m_customHeaders->currentRow());
    });
    auto *readingPage = new QWidget(this); auto *readingLayout = new QVBoxLayout(readingPage); readingLayout->addWidget(new QLabel(tr("Reading"), readingPage)); readingLayout->addWidget(m_connectOnStartup);
    m_syncCrossposts = new QCheckBox(tr("Synchronize read state for cross-posted articles"), readingPage);
    m_syncCrossposts->setToolTip(tr("Reading a cross-posted article in one subscribed group marks the same Message-ID read in your other subscribed groups."));
    m_syncCrossposts->setChecked(QSettings().value(QStringLiteral("reading/synchronizeCrosspostReadState"), true).toBool());
    readingLayout->addWidget(m_syncCrossposts);
    m_readerLetters = new QCheckBox(tr("Enable single-letter reader shortcuts (N: next unread, J: next unread thread)"),readingPage);
    readingLayout->addWidget(m_readerLetters);
    m_threadArticles = new QCheckBox(tr("Group articles into threads"), readingPage);
    m_threadArticles->setObjectName("threadArticles");
    m_threadArticles->setChecked(QSettings().value("reading/threadArticles", true).toBool());
    m_threadArticles->setToolTip(tr("Turn off to list each article separately by date."));
    readingLayout->addWidget(m_threadArticles);
    m_rememberBranches = new QCheckBox(tr("Remember collapsed branches"), readingPage);
    m_rememberBranches->setChecked(QSettings().value("reading/rememberBranches", false).toBool());
    readingLayout->addWidget(m_rememberBranches);
    m_rememberBranches->setEnabled(m_threadArticles->isChecked());
    connect(m_threadArticles, &QCheckBox::toggled, m_rememberBranches, &QWidget::setEnabled);
    m_showPgpKeys = new QCheckBox(tr("Show OpenPGP public key blocks in articles"), readingPage);
    readingLayout->addWidget(m_showPgpKeys);
    readingLayout->addStretch();
    auto *lookPage = new QWidget(this); auto *lookLayout = new QVBoxLayout(lookPage); lookLayout->addWidget(new QLabel(tr("Look & Feel"), lookPage)); lookLayout->addWidget(new QLabel(tr("Use View → Customize Theme to change fonts, quote colors, header colors and light/dark appearance."), lookPage)); lookLayout->addStretch();
    auto *postingPage = new QWidget(this); auto *postingLayout = new QVBoxLayout(postingPage); postingLayout->addWidget(new QLabel(tr("Posting"), postingPage)); postingLayout->addWidget(new QLabel(tr("Posting identities and server selection are managed on the Profiles and Servers pages."), postingPage)); postingLayout->addStretch();
    auto *writingPage = new QWidget(this); auto *writingLayout = new QVBoxLayout(writingPage);
    writingLayout->addWidget(new QLabel(tr("Writing Assistance"), writingPage));
    m_spellCheckEnabled = new QCheckBox(tr("Enable offline spell checking in the composer"), writingPage);
    m_dictionaryPath = new QLineEdit(writingPage);
#ifdef Q_OS_MACOS
    m_dictionaryPath->setPlaceholderText(tr("Use macOS spelling, or choose a Hunspell dictionary"));
    m_dictionaryPath->setToolTip(tr("For Hunspell suggestions and word forms, keep the matching .aff file beside the .dic file."));
#else
    m_dictionaryPath->setPlaceholderText(tr("Optional Hunspell .dic file; Scout also checks common system locations"));
#endif
    auto *browseDictionary = new QPushButton(tr("Choose dictionary…"), writingPage);
    auto *dictionaryRow = new QHBoxLayout; dictionaryRow->addWidget(m_dictionaryPath, 1); dictionaryRow->addWidget(browseDictionary);
    writingLayout->addWidget(m_spellCheckEnabled); writingLayout->addWidget(new QLabel(tr("Dictionary:"), writingPage)); writingLayout->addLayout(dictionaryRow);
    writingLayout->addWidget(new QLabel(tr("Scout checks locally and never uploads draft text for spellchecking."), writingPage));
    connect(browseDictionary, &QPushButton::clicked, this, [this] { const auto path = QFileDialog::getOpenFileName(this, tr("Choose Hunspell dictionary"), {}, tr("Dictionary files (*.dic);;All files (*)")); if (!path.isEmpty()) m_dictionaryPath->setText(path); });
    m_includePgpKey = new QCheckBox(tr("Include my OpenPGP public key by default when posting"), writingPage);
    m_includePgpKey->setToolTip(tr("Publishes your public certificate, including its user IDs."));
    writingLayout->addWidget(m_includePgpKey);
    writingLayout->addStretch();
    auto *advancedPage = new QWidget(this); auto *advancedLayout = new QVBoxLayout(advancedPage); advancedLayout->addWidget(new QLabel(tr("Advanced"), advancedPage)); advancedLayout->addWidget(new QLabel(tr("Connection diagnostics are available from Help → Open Log Folder."), advancedPage)); advancedLayout->addStretch();

    auto *languagePage = new QWidget(this);
    auto *languageLayout = new QVBoxLayout(languagePage);
    auto *languageForm = new QFormLayout;
    expandForm(languageForm);
    m_language = new QComboBox(languagePage);
    m_language->setObjectName(QStringLiteral("interfaceLanguage"));
    m_language->addItem(tr("Use system language"), QStringLiteral("system"));
    m_language->addItem(QStringLiteral("English"), QStringLiteral("en"));
    m_language->addItem(QStringLiteral("Italiano"), QStringLiteral("it"));
    m_language->addItem(QStringLiteral("Español"), QStringLiteral("es"));
    m_language->addItem(QStringLiteral("Deutsch"), QStringLiteral("de"));
    const int languageIndex = m_language->findData(ScoutLanguage::preference());
    m_language->setCurrentIndex(languageIndex < 0 ? 0 : languageIndex);
    languageForm->addRow(tr("Interface language:"), m_language);
    languageLayout->addLayout(languageForm);
    auto *languageHelp = new QLabel(tr("Changes take effect after restarting Scout. This changes the interface, not posts, profiles, or spelling dictionaries. Missing translations use English."), languagePage);
    languageHelp->setWordWrap(true);
    languageLayout->addWidget(languageHelp);
    languageLayout->addStretch();

    m_sections = new QListWidget(this); m_sections->addItems({tr("Servers"), tr("Profiles"), tr("Reading"), tr("Look & Feel"), tr("Posting"), tr("Writing"), tr("Language"), tr("Advanced")});  m_sections->setMinimumWidth(145); m_sections->setMaximumWidth(200); m_sections->setCurrentRow(0);
    m_pages = new QStackedWidget(this); m_pages->addWidget(serverPage); m_pages->addWidget([&] { auto *scroll = new QScrollArea(this); scroll->setWidgetResizable(true); scroll->setFrameShape(QFrame::NoFrame); scroll->setWidget(profilePage); return scroll; }()); m_pages->addWidget(readingPage); m_pages->addWidget(lookPage); m_pages->addWidget(postingPage); m_pages->addWidget(writingPage); m_pages->addWidget(languagePage); m_pages->addWidget(advancedPage);
    auto *pluginPage = new QWidget(this);
    auto *pluginLayout = new QVBoxLayout(pluginPage);
    auto *manage = new QPushButton(tr("Manage Plugins…"), pluginPage);
    pluginLayout->addWidget(manage); pluginLayout->addStretch();
    connect(manage, &QPushButton::clicked, this, &SettingsDialog::managePluginsRequested);
    m_sections->addItem(tr("Plugins")); m_pages->addWidget(pluginPage);
    connect(m_sections, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *content = new QHBoxLayout; content->addWidget(m_sections); content->addWidget(m_pages, 1);
    auto *layout = new QVBoxLayout(this); layout->addLayout(content, 1); layout->addWidget(buttons);
    for (auto *label : findChildren<QLabel *>()) {
        if (label->text().size() > 80) {
            label->setWordWrap(true);
            label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        }
    }
    QSettings settings;
    m_readerLetters->setChecked(settings.value("reading/letterShortcuts",true).toBool());
    m_showPgpKeys->setChecked(settings.value("reading/showPgpKeys", false).toBool());
    m_includePgpKey->setChecked(settings.value("writing/includePgpKey", false).toBool());
    m_spellCheckEnabled->setChecked(settings.value(QStringLiteral("writing/spellCheckEnabled"), true).toBool()); m_dictionaryPath->setText(settings.value(QStringLiteral("writing/dictionaryPath")).toString()); const QString active = settings.value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString();
    m_servers = settings.value("profileNames", QStringList{"Default"}).toStringList();
    m_activeServer = m_servers.contains(active) ? active : m_servers.value(0);
    m_identities = settings.value("postingProfileNames", m_servers).toStringList();
    if (m_identities.isEmpty()) m_identities << "Default";
    for (const QString &server : m_servers) {
        m_serverLabels.insert(server, serverDisplayName(server));
        const QString identity = postingProfileForServer(server);
        m_assignments[server] = m_identities.contains(identity) ? identity : m_identities.first();
    }
    selectServer(m_activeServer);
    connect(m_savedProfiles, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0) selectServer(m_servers.value(row));
    });
    connect(m_savedProfiles, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        const auto id = m_servers.value(m_savedProfiles->row(item));
        const auto name = item->text().trimmed();
        const auto previous = m_serverLabels.value(id);
        const bool duplicate = std::any_of(m_servers.cbegin(), m_servers.cend(), [&](const QString &other) {
            return other != id && m_serverLabels.value(other).compare(name, Qt::CaseInsensitive) == 0;
        });
        QSignalBlocker block(m_savedProfiles);
        if (name.isEmpty() || duplicate) {
            item->setText(previous);
            QMessageBox::warning(this, tr("Rename server"), tr("Enter a unique, nonempty server name."));
            return;
        }
        m_serverLabels[id] = name;
        item->setText(name);
    });
    connect(m_editProfile, &QComboBox::currentTextChanged, this, &SettingsDialog::selectIdentity);
    connect(m_assignedProfile, &QComboBox::currentTextChanged, this, [this](const QString &name) {
        m_assignments[m_server] = name;
        selectIdentity(name);
    });
    connect(addIdentity, &QPushButton::clicked, this, [this] { newEntry(false); });
    connect(m_deleteIdentity, &QPushButton::clicked, this, &SettingsDialog::deleteIdentity);
    auto *newServerMenu = new QMenu(m_addProfile);
    newServerMenu->addAction(tr("Other news server…"), this, [this] { newEntry(true); });
    newServerMenu->addAction(tr("RootBadger…"), this, &SettingsDialog::addRootBadger);
    m_addProfile->setMenu(newServerMenu);
    connect(m_removeProfile, &QPushButton::clicked, this, [this] {
        if (m_server.isEmpty() || QMessageBox::question(this, tr("Delete server"),
            tr("Delete the saved connection and login for %1? Posting profiles and downloaded articles will be kept.").arg(m_serverLabels.value(m_server)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        const QString removed = m_server;
        m_servers.removeAll(removed);
        m_deletedServers.insert(removed);
        m_assignments.remove(removed);
        m_serverLabels.remove(removed);
        if (removed == m_activeServer) m_activeServer = m_servers.value(0);
        selectServer(m_activeServer);
        m_serverEdits.remove(removed);
    });

    if (m_host->text().isEmpty() && !settings.contains("postingProfileNames")) {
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
QString SettingsDialog::signature() const { return m_signature->toPlainText(); }
QString SettingsDialog::xface() const { return m_xface->text().trimmed(); }
bool SettingsDialog::connectOnStartup() const { return m_connectOnStartup->isChecked(); }
QString SettingsDialog::profileName() const { return m_identity; }

QString SettingsDialog::serverDisplayName(const QString &server)
{
    return QSettings().value("profiles/" + server + "/displayName", server).toString();
}

QString SettingsDialog::postingProfileForServer(const QString &server)
{
    return QSettings().value("profiles/" + server + "/postingIdentity", server).toString();
}

void SettingsDialog::accept()
{
    if (m_saving) return;
    captureServer();
    captureIdentity();
    const auto language = m_language->currentData().toString();
    const bool languageChanged = language != ScoutLanguage::preference();
    const QVariantMap preferences{
        {"activeProfile", m_activeServer}, {"profileNames", m_servers},
        {"postingProfileNames", m_identities}, {"interface/language", language},
        {"writing/includePgpKey", m_includePgpKey->isChecked()},
        {"reading/letterShortcuts",m_readerLetters->isChecked()},
        {"reading/threadArticles",m_threadArticles->isChecked()},
        {"reading/rememberBranches",m_rememberBranches->isChecked()},
        {"reading/showPgpKeys", m_showPgpKeys->isChecked()},
        {"writing/spellCheckEnabled", m_spellCheckEnabled->isChecked()},
        {"writing/dictionaryPath", m_dictionaryPath->text().trimmed()},
        {"reading/synchronizeCrosspostReadState", m_syncCrossposts->isChecked()}
    };
    auto status = std::make_shared<QSettings::Status>(QSettings::NoError);
    auto *worker = QThread::create([preferences, servers = m_servers, assignments = m_assignments, labels = m_serverLabels,
                                    deletedServers = m_deletedServers, deletedIdentities = m_deletedIdentities,
                                    serverEdits = m_serverEdits, identityEdits = m_identityEdits, status] {
        QSettings settings;
        const auto put = [&](const QString &key, const QVariant &value) {
            if (settings.value(key) != value) settings.setValue(key, value);
        };
        for (auto it = preferences.cbegin(); it != preferences.cend(); ++it)
            put(it.key(), it.value());
        // Migrate legacy shared connection fields before removing a saved login.
        if (!deletedServers.isEmpty()) {
            for (const QString &group : {"server", "proxy"}) {
                settings.beginGroup(group);
                const QStringList keys = settings.childKeys();
                settings.endGroup();
                for (const QString &field : keys) {
                    const QString key = group + "/" + field;
                    for (const QString &server : servers) {
                        const QString scoped = "profiles/" + server + "/" + key;
                        if (!deletedServers.contains(server) && !settings.contains(scoped))
                            put(scoped, settings.value(key));
                    }
                    settings.remove(key);
                }
            }
        }
        for (const QString &name : deletedServers) {
            const QString prefix = "profiles/" + name + "/";
            for (const QString &key : {"server", "proxy", "postingIdentity", "displayName"}) settings.remove(prefix + key);
        }
        for (const QString &name : deletedIdentities) settings.remove("profiles/" + name + "/profile");
        for (const QString &name : servers) {
            const QString prefix = "profiles/" + name + "/";
            if (labels.value(name) != name) put(prefix + "displayName", labels.value(name));
            else settings.remove(prefix + "displayName");
            put(prefix + "postingIdentity", assignments.value(name));
            const auto edits = serverEdits.value(name);
            for (auto it = edits.begin(); it != edits.end(); ++it) put(prefix + it.key(), it.value());
        }
        for (auto identity = identityEdits.cbegin(); identity != identityEdits.cend(); ++identity) {
            const QString prefix = "profiles/" + identity.key() + "/profile/";
            const int oldCount = settings.value(prefix + "customHeaders/size").toInt();
            const int count = identity->value("customHeaders/size").toInt();
            for (int row = oldCount; row > count; --row)
                settings.remove(prefix + QStringLiteral("customHeaders/%1").arg(row));
            for (auto field = identity->cbegin(); field != identity->cend(); ++field)
                put(prefix + field.key(), field.value());
        }
        settings.sync();
        *status = settings.status();
    });
    m_saving = true;
    setEnabled(false);
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    connect(worker, &QThread::finished, this, [this, status, languageChanged] {
        m_saving = false;
        setEnabled(true);
        if (*status != QSettings::NoError) {
            QMessageBox::warning(this, tr("Settings"), tr("Scout could not save your settings. Check that your preferences folder is writable and try again."));
            return;
        }
        if (languageChanged) QMessageBox::information(this, tr("Language saved"), tr("Restart Scout to use the selected language. Your profiles and messages are unchanged."));
        QDialog::accept();
    });
    worker->start();
}

void SettingsDialog::reject()
{
    if (!m_saving) QDialog::reject();
}


void SettingsDialog::captureServer()
{
    if (m_server.isEmpty()) return;
    auto &data = m_serverEdits[m_server];
    data = {{"server/host", host()}, {"server/port", port()}, {"server/tls", tls()},
            {"server/username", username()}, {"server/connectOnStartup", connectOnStartup()},
            {"proxy/type", proxyType()}, {"proxy/host", proxyHost()}, {"proxy/port", proxyPort()}};
    if (!password().isEmpty()) data.insert("server/password", password());
}

void SettingsDialog::captureIdentity()
{
    if (m_identity.isEmpty()) return;
    auto &data = m_identityEdits[m_identity];
    data = {{"from", fromAddress()}, {"realName", realName()}, {"organization", organization()},
            {"signature", signature()}, {"replyIntroduction", m_replyIntroduction->toPlainText()}, {"xface", xface()}};
    data["publicKeyInPosts"] = m_profilePublicKey->currentData().toString();
    data["themeName"] = m_profileTheme->currentData().toString();
    data["pgpFingerprint"] = m_pgpFingerprint->text().trimmed();
    int count = 0;
    for (int row = 0; row < m_customHeaders->rowCount(); ++row) {
        const auto *name = m_customHeaders->item(row, 0);
        if (!name || name->text().trimmed().isEmpty()) continue;
        const QString prefix = QString("customHeaders/%1/").arg(++count);
        data[prefix + "name"] = name->text().trimmed();
        const auto *value = m_customHeaders->item(row, 1);
        data[prefix + "value"] = value ? value->text() : QString();
    }
    data["customHeaders/size"] = count;
}

void SettingsDialog::selectServer(const QString &name)
{
    if (!name.isEmpty() && name == m_server) return;
    captureServer();
    m_server = name;
    QSettings settings;
    const QString prefix = "profiles/" + name + "/";
    const auto data = m_serverEdits.value(name);
    auto value = [&](const QString &key, const QVariant &fallback = {}) {
        if (data.contains(key)) return data.value(key);
        if (name.isEmpty() || m_deletedServers.contains(name)) return fallback;
        return settings.value(prefix + key, settings.value(key, fallback));
    };
    m_host->setText(value("server/host").toString());
    m_port->setValue(value("server/port", 563).toInt());
    m_tls->setChecked(value("server/tls", true).toBool());
    m_user->setText(value("server/username").toString());
    m_password->setText(value("server/password").toString());
    m_proxyHost->setText(value("proxy/host").toString());
    m_proxyPort->setValue(value("proxy/port", 1080).toInt());
    m_proxyType->setCurrentIndex(m_proxyType->findData(value("proxy/type", "none")));
    m_connectOnStartup->setChecked(value("server/connectOnStartup", false).toBool());
    selectIdentity(m_assignments.value(name, m_identities.first()));
    refreshSelectors();
}

void SettingsDialog::selectIdentity(const QString &name)
{
    if (name.isEmpty() || name == m_identity) return;
    captureIdentity();
    m_identity = name;
    QSettings settings;
    const QString prefix = "profiles/" + name + "/profile/";
    const auto data = m_identityEdits.value(name);
    auto value = [&](const QString &key, const QVariant &fallback = {}) {
        if (m_identityEdits.contains(name)) return data.value(key, fallback);
        if (m_deletedIdentities.contains(name)) return fallback;
        return settings.value(prefix + key, settings.value("profile/" + key, fallback));
    };
    m_profilePublicKey->setCurrentIndex(qMax(0, m_profilePublicKey->findData(value("publicKeyInPosts").toString())));
    m_profileTheme->setCurrentIndex(qMax(0, m_profileTheme->findData(value("themeName").toString())));
    m_from->setText(value("from").toString());
    m_realName->setText(value("realName").toString());
    m_organization->setText(value("organization").toString());
    m_signature->setPlainText(value("signature").toString());
    m_xface->setText(value("xface").toString());
    m_pgpFingerprint->setText(value("pgpFingerprint").toString());
    m_replyIntroduction->setPlainText(value("replyIntroduction", defaultReplyIntroduction()).toString());
    m_customHeaders->setRowCount(0);
    const int count = value("customHeaders/size").toInt();
    for (int row = 0; row < count; ++row) {
        m_customHeaders->insertRow(row);
        const QString key = QString("customHeaders/%1/").arg(row + 1);
        m_customHeaders->setItem(row, 0, new QTableWidgetItem(value(key + "name").toString()));
        m_customHeaders->setItem(row, 1, new QTableWidgetItem(value(key + "value").toString()));
    }
    refreshSelectors();
}

void SettingsDialog::refreshSelectors()
{
    QSignalBlocker serverBlock(m_savedProfiles), profileBlock(m_editProfile), assignmentBlock(m_assignedProfile);
    if (m_savedProfiles->count() != m_servers.size()) {
        m_savedProfiles->clear();
        for (const auto &server : m_servers) {
            auto *item = new QListWidgetItem(m_serverLabels.value(server), m_savedProfiles);
            item->setFlags(item->flags() | Qt::ItemIsEditable);
        }
    }
    m_savedProfiles->setCurrentRow(m_servers.indexOf(m_server));
    m_removeProfile->setEnabled(!m_server.isEmpty());
    m_assignedProfile->parentWidget()->setEnabled(!m_server.isEmpty());
    if (m_editProfile->count() != m_identities.size() || m_editProfile->findText(m_identity) < 0) {
        m_editProfile->clear();
        m_editProfile->addItems(m_identities);
        m_assignedProfile->clear();
        m_assignedProfile->addItems(m_identities);
    }
    m_editProfile->setCurrentText(m_identity);
    m_assignedProfile->setCurrentText(m_assignments.value(m_server));
    m_deleteIdentity->setEnabled(m_identities.size() > 1);
    m_deleteIdentity->setToolTip(m_identities.size() > 1 ? QString() : tr("Create another profile before deleting the last one."));
}

void SettingsDialog::newEntry(bool server)
{
    bool ok = false;
    const QString title = server ? tr("New server") : tr("New profile");
    const QString name = QInputDialog::getText(this, title, tr("Name:"), QLineEdit::Normal, {}, &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    auto &names = server ? m_servers : m_identities;
    if (name.contains('/') || name.contains('\\') || (server ? m_serverLabels.values() : names).contains(name, Qt::CaseInsensitive)) {
        QMessageBox::warning(this, title, tr("Choose a unique name without slashes."));
        return;
    }
    addNamedEntry(server, name);
}

void SettingsDialog::addNamedEntry(bool server, const QString &name)
{
    auto &names = server ? m_servers : m_identities;
    const auto id = server && names.contains(name, Qt::CaseInsensitive)
        ? QUuid::createUuid().toString(QUuid::WithoutBraces) : name;
    names << id;
    if (server) {
        m_serverLabels[id] = name;
        if (m_activeServer.isEmpty()) m_activeServer = id;
        m_assignments[id] = m_identity;
        m_serverEdits[id] = {{"server/password", QString()}};
        m_deletedServers.insert(id);
        selectServer(id);
    } else {
        m_identityEdits.insert(name, {});
        selectIdentity(name);
    }
}

void SettingsDialog::addRootBadger()
{
    QDialog setup(this);
    setup.setWindowTitle(tr("Add RootBadger"));
    auto *layout = new QVBoxLayout(&setup);
    auto *instructions = new QLabel(tr("Create and verify your RootBadger account in your browser. "
                                       "In Account & security, create a newsreader password and enter it below."), &setup);
    instructions->setWordWrap(true);
    layout->addWidget(instructions);
    auto *create = new QPushButton(tr("Create account…"), &setup);
    layout->addWidget(create, 0, Qt::AlignLeft);
    auto *form = new QFormLayout;
    layout->addLayout(form);
    auto *user = new QLineEdit(&setup);
    auto *secret = new QLineEdit(&setup);
    secret->setEchoMode(QLineEdit::Password);
    form->addRow(tr("Username:"), user);
    form->addRow(tr("Newsreader password:"), secret);
    auto *identity = new QComboBox(&setup);
    identity->addItems(m_identities);
    identity->setCurrentText(m_identity);
    form->addRow(tr("Posting profile:"), identity);
    auto *startup = new QCheckBox(tr("Connect on startup"), &setup);
    form->addRow(QString(), startup);
    auto *status = new QLabel(&setup);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &setup);
    auto *signIn = buttons->addButton(tr("Sign in"), QDialogButtonBox::AcceptRole);
    signIn->setEnabled(false);
    layout->addWidget(buttons);
    connect(create, &QPushButton::clicked, &setup, [&] {
        if (!QDesktopServices::openUrl(QUrl(QStringLiteral("https://rootbadger.com/join"))))
            status->setText(tr("Open https://rootbadger.com/join in your browser to create an account."));
    });
    const QString host = QStringLiteral("news.rootbadger.com");
    const QString proxy = proxyType();
    const QString proxyAddress = proxyHost();
    const auto proxyNumber = proxyPort();
    const auto networkProxy = proxy == "socks5" ? QNetworkProxy::Socks5Proxy :
                              proxy == "http" ? QNetworkProxy::HttpProxy : QNetworkProxy::NoProxy;
    auto update = [&] {
        signIn->setEnabled(!user->text().trimmed().isEmpty() && !secret->text().isEmpty());
    };
    connect(user, &QLineEdit::textChanged, &setup, update);
    connect(secret, &QLineEdit::textChanged, &setup, update);
    connect(buttons, &QDialogButtonBox::rejected, &setup, &QDialog::reject);
    connect(signIn, &QPushButton::clicked, &setup, [&] {
        signIn->setEnabled(false);
        user->setEnabled(false);
        secret->setEnabled(false);
        status->setText(tr("Checking newsreader login…"));
        auto *client = new NntpClient(&setup);
        connect(client, &NntpClient::connected, &setup, &QDialog::accept);
        connect(client, &NntpClient::errorOccurred, &setup, [&, client] {
            client->disconnect(&setup);
            client->deleteLater();
            status->setText(tr("Sign-in failed. Check the connection, username, and newsreader password."));
            user->setEnabled(true);
            secret->setEnabled(true);
            update();
        });
        client->connectToServer(host, 563, user->text().trimmed(), secret->text(), true,
                                networkProxy, proxyAddress, proxyNumber);
    });
    if (setup.exec() != QDialog::Accepted) return;
    QString name = QStringLiteral("RootBadger");
    for (int suffix = 2; m_serverLabels.values().contains(name, Qt::CaseInsensitive); ++suffix)
        name = QStringLiteral("RootBadger (%1)").arg(suffix);
    addNamedEntry(true, name);
    m_host->setText(host);
    m_port->setValue(563);
    m_tls->setChecked(true);
    m_user->setText(user->text().trimmed());
    m_password->setText(secret->text());
    m_assignedProfile->setCurrentText(identity->currentText());
    m_connectOnStartup->setChecked(startup->isChecked());
    m_proxyType->setCurrentIndex(m_proxyType->findData(proxy));
    m_proxyHost->setText(proxyAddress);
    m_proxyPort->setValue(proxyNumber);
}

void SettingsDialog::deleteIdentity()
{
    const QString removed = m_identity;
    QStringList remaining = m_identities;
    remaining.removeAll(removed);
    if (remaining.isEmpty()) return;
    QString replacement = remaining.first();
    QStringList affected, serverLabels;
    for (const QString &server : m_servers) {
        if (m_assignments.value(server) == removed) {
            affected << server;
            serverLabels << m_serverLabels.value(server);
        }
    }
    if (!affected.isEmpty()) {
        bool ok = false;
        replacement = QInputDialog::getItem(this, tr("Delete posting profile"),
            tr("Delete %1 and use which profile for %2?").arg(removed, serverLabels.join(", ")),
            remaining, 0, false, &ok);
        if (!ok) return;
    } else if (QMessageBox::question(this, tr("Delete posting profile"),
               tr("Delete the posting profile %1?").arg(removed)) != QMessageBox::Yes) return;
    for (const QString &server : affected) m_assignments[server] = replacement;
    m_identities = remaining;
    m_deletedIdentities.insert(removed);
    selectIdentity(replacement);
    m_identityEdits.remove(removed);
}
