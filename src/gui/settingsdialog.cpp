#include "settingsdialog.h"
#include "core/article.h"
#include <QScrollArea>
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
    m_profileName = new QLineEdit(this); m_profileName->setPlaceholderText(tr("Personal, work, or provider name"));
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
    auto *proxy = new QGroupBox(tr("Proxy"), this); auto *proxyForm = new QFormLayout(proxy); expandForm(proxyForm);
    proxyForm->addRow(tr("Type:"), m_proxyType); proxyForm->addRow(tr("Host:"), m_proxyHost); proxyForm->addRow(tr("Port:"), m_proxyPort);
    auto *serverPage = new QWidget(this); auto *serverPageLayout = new QHBoxLayout(serverPage);
    auto *savedPanel = new QWidget(serverPage); savedPanel->setMaximumWidth(220); auto *savedLayout = new QVBoxLayout(savedPanel); savedLayout->setContentsMargins(0, 0, 8, 0);
    savedLayout->addWidget(new QLabel(tr("Saved servers"), savedPanel));
    m_savedProfiles = new QListWidget(savedPanel); m_savedProfiles->setMinimumWidth(180); m_savedProfiles->setToolTip(tr("Choose a profile to edit without changing the active server")); savedLayout->addWidget(m_savedProfiles, 1);
    auto *profileButtons = new QHBoxLayout; m_addProfile = new QPushButton(tr("New"), savedPanel); m_removeProfile = new QPushButton(tr("Remove"), savedPanel); profileButtons->addWidget(m_addProfile); profileButtons->addWidget(m_removeProfile); savedLayout->addLayout(profileButtons);
    auto *serverEditor = new QWidget(serverPage); auto *serverEditorLayout = new QVBoxLayout(serverEditor); serverEditorLayout->setContentsMargins(0, 0, 0, 0); serverEditorLayout->addWidget(new QLabel(tr("Connection details"), serverEditor)); serverEditorLayout->addLayout(serverForm); serverEditorLayout->addWidget(proxy); serverEditorLayout->addStretch();
    serverPageLayout->addWidget(savedPanel); serverPageLayout->addWidget(serverEditor, 1);

    auto *profilePage = new QWidget(this); auto *profilePageLayout = new QVBoxLayout(profilePage); auto *profileForm = new QFormLayout; expandForm(profileForm);
    m_editProfile = new QComboBox(profilePage);
    m_editProfile->setObjectName(QStringLiteral("editProfileSelector"));
    m_editProfile->setToolTip(tr("Choose the profile to edit without switching the active server"));
    profileForm->addRow(tr("Profile:"), m_editProfile);
    profileForm->addRow(tr("Profile name:"), m_profileName);
    profileForm->addRow(tr("From address:"), m_from); profileForm->addRow(tr("Real name:"), m_realName); profileForm->addRow(tr("Organization:"), m_organization); profileForm->addRow(tr("Signature:"), m_signature); profileForm->addRow(tr("X-Face:"), m_xface);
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
    auto *readingPage = new QWidget(this); auto *readingLayout = new QVBoxLayout(readingPage); readingLayout->addWidget(new QLabel(tr("Reading"), readingPage)); readingLayout->addWidget(new QLabel(tr("Header retrieval, threading and article appearance can be adjusted from the main View menu and toolbar."), readingPage)); readingLayout->addWidget(m_connectOnStartup);
    auto *syncCrossposts = new QCheckBox(tr("Synchronize read state for cross-posted articles"), readingPage);
    syncCrossposts->setToolTip(tr("Reading a cross-posted article in one subscribed group marks the same Message-ID read in your other subscribed groups."));
    syncCrossposts->setChecked(QSettings().value(QStringLiteral("reading/synchronizeCrosspostReadState"), true).toBool());
    readingLayout->addWidget(syncCrossposts);
    connect(this, &QDialog::accepted, this, [syncCrossposts] { QSettings().setValue(QStringLiteral("reading/synchronizeCrosspostReadState"), syncCrossposts->isChecked()); });
    readingLayout->addStretch();
    auto *lookPage = new QWidget(this); auto *lookLayout = new QVBoxLayout(lookPage); lookLayout->addWidget(new QLabel(tr("Look & Feel"), lookPage)); lookLayout->addWidget(new QLabel(tr("Use View → Customize Theme to change fonts, quote colors, header colors and light/dark appearance."), lookPage)); lookLayout->addStretch();
    auto *postingPage = new QWidget(this); auto *postingLayout = new QVBoxLayout(postingPage); postingLayout->addWidget(new QLabel(tr("Posting"), postingPage)); postingLayout->addWidget(new QLabel(tr("Posting identities and server selection are managed on the Profiles and Servers pages."), postingPage)); postingLayout->addStretch();
    auto *writingPage = new QWidget(this); auto *writingLayout = new QVBoxLayout(writingPage);
    writingLayout->addWidget(new QLabel(tr("Writing Assistance"), writingPage));
    m_spellCheckEnabled = new QCheckBox(tr("Enable offline spell checking in the composer"), writingPage);
    m_dictionaryPath = new QLineEdit(writingPage);
    m_dictionaryPath->setPlaceholderText(tr("Optional Hunspell .dic file; Scout also checks common system locations"));
    auto *browseDictionary = new QPushButton(tr("Choose dictionary…"), writingPage);
    auto *dictionaryRow = new QHBoxLayout; dictionaryRow->addWidget(m_dictionaryPath, 1); dictionaryRow->addWidget(browseDictionary);
    writingLayout->addWidget(m_spellCheckEnabled); writingLayout->addWidget(new QLabel(tr("Dictionary:"), writingPage)); writingLayout->addLayout(dictionaryRow);
    writingLayout->addWidget(new QLabel(tr("Scout checks locally and never uploads draft text for spellchecking."), writingPage));
    connect(browseDictionary, &QPushButton::clicked, this, [this] { const auto path = QFileDialog::getOpenFileName(this, tr("Choose Hunspell dictionary"), {}, tr("Dictionary files (*.dic);;All files (*)")); if (!path.isEmpty()) m_dictionaryPath->setText(path); });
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
    QSettings settings; m_spellCheckEnabled->setChecked(settings.value(QStringLiteral("writing/spellCheckEnabled"), true).toBool()); m_dictionaryPath->setText(settings.value(QStringLiteral("writing/dictionaryPath")).toString()); const QString active = settings.value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString();
    refreshProfileList(); loadProfile(active);
    connect(m_editProfile, &QComboBox::currentTextChanged, this, [this](const QString &name) {
        if (name.isEmpty() || name == activeProfileName()) return;
        saveProfile(activeProfileName());
        loadProfile(name);
        QSignalBlocker blocker(m_savedProfiles);
        const auto matches = m_savedProfiles->findItems(name, Qt::MatchExactly);
        if (!matches.isEmpty()) m_savedProfiles->setCurrentItem(matches.first());
    });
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
QString SettingsDialog::signature() const { return m_signature->toPlainText(); }
QString SettingsDialog::xface() const { return m_xface->text().trimmed(); }
bool SettingsDialog::connectOnStartup() const { return m_connectOnStartup->isChecked(); }
QString SettingsDialog::profileName() const { return m_profileName->text().trimmed().isEmpty() ? QStringLiteral("Default") : m_profileName->text().trimmed(); }

void SettingsDialog::accept()
{
    const QString name = profileName(); saveProfile(name); QSettings settings; settings.setValue(QStringLiteral("writing/spellCheckEnabled"), m_spellCheckEnabled->isChecked()); settings.setValue(QStringLiteral("writing/dictionaryPath"), m_dictionaryPath->text().trimmed()); QStringList names = settings.value(QStringLiteral("profileNames")).toStringList(); if (!names.contains(name)) names << name; settings.setValue(QStringLiteral("profileNames"), names); settings.sync();
    const auto selectedLanguage = m_language->currentData().toString();
    const bool languageChanged = selectedLanguage != ScoutLanguage::preference();
    settings.setValue(QStringLiteral("interface/language"), selectedLanguage);
    settings.sync();
    if (languageChanged) QMessageBox::information(this, tr("Language saved"), tr("Restart Scout to use the selected language. Your profiles and messages are unchanged."));
    QDialog::accept();
}

QString SettingsDialog::activeProfileName() const { return m_profileName->text().trimmed().isEmpty() ? QStringLiteral("Default") : m_profileName->text().trimmed(); }

void SettingsDialog::loadProfile(const QString &name)
{
    { QSignalBlocker blocker(m_editProfile); m_editProfile->setCurrentText(name); }

    QSettings settings; const QString prefix = QStringLiteral("profiles/%1/").arg(name);
    auto value = [&](const QString &key, const QVariant &fallback = {}) { return settings.contains(prefix + key) ? settings.value(prefix + key) : settings.value(key, fallback); };
    m_profileName->setText(name); m_host->setText(value(QStringLiteral("server/host")).toString()); m_port->setValue(value(QStringLiteral("server/port"), 563).toInt()); m_tls->setChecked(value(QStringLiteral("server/tls"), true).toBool()); m_user->setText(value(QStringLiteral("server/username")).toString()); m_password->setText(value(QStringLiteral("server/password")).toString()); m_proxyHost->setText(value(QStringLiteral("proxy/host")).toString()); m_proxyPort->setValue(value(QStringLiteral("proxy/port"), 1080).toInt()); m_from->setText(value(QStringLiteral("profile/from")).toString()); m_realName->setText(value(QStringLiteral("profile/realName")).toString()); m_organization->setText(value(QStringLiteral("profile/organization")).toString()); m_signature->setPlainText(value(QStringLiteral("profile/signature")).toString()); m_xface->setText(value(QStringLiteral("profile/xface")).toString()); m_connectOnStartup->setChecked(value(QStringLiteral("server/connectOnStartup"), false).toBool()); m_proxyType->setCurrentIndex(m_proxyType->findData(value(QStringLiteral("proxy/type"), QStringLiteral("none")).toString()));
    m_replyIntroduction->setPlainText(settings.value(prefix + QStringLiteral("profile/replyIntroduction"), defaultReplyIntroduction()).toString());
    m_customHeaders->setRowCount(0);
    const int count = settings.beginReadArray(prefix + QStringLiteral("profile/customHeaders"));
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        const int row = m_customHeaders->rowCount();
        m_customHeaders->insertRow(row);
        m_customHeaders->setItem(row, 0, new QTableWidgetItem(settings.value(QStringLiteral("name")).toString()));
        m_customHeaders->setItem(row, 1, new QTableWidgetItem(settings.value(QStringLiteral("value")).toString()));
    }
    settings.endArray();
}

void SettingsDialog::saveProfile(const QString &name)
{
    if (name.trimmed().isEmpty()) return;
    QSettings settings; const QString prefix = QStringLiteral("profiles/%1/").arg(name.trimmed()); settings.setValue(prefix + QStringLiteral("server/host"), host()); settings.setValue(prefix + QStringLiteral("server/port"), port()); settings.setValue(prefix + QStringLiteral("server/tls"), tls()); settings.setValue(prefix + QStringLiteral("server/username"), username());
    // A password editor may be intentionally left blank while changing other
    // settings. Do not silently erase an existing credential in that case.
    if (!password().isEmpty() || !settings.contains(prefix + QStringLiteral("server/password"))) settings.setValue(prefix + QStringLiteral("server/password"), password());
    settings.setValue(prefix + QStringLiteral("proxy/type"), proxyType()); settings.setValue(prefix + QStringLiteral("proxy/host"), proxyHost()); settings.setValue(prefix + QStringLiteral("proxy/port"), proxyPort()); settings.setValue(prefix + QStringLiteral("profile/from"), fromAddress()); settings.setValue(prefix + QStringLiteral("profile/realName"), realName()); settings.setValue(prefix + QStringLiteral("profile/organization"), organization()); settings.setValue(prefix + QStringLiteral("profile/signature"), signature()); settings.setValue(prefix + QStringLiteral("profile/replyIntroduction"), m_replyIntroduction->toPlainText()); settings.setValue(prefix + QStringLiteral("profile/xface"), xface()); settings.setValue(prefix + QStringLiteral("server/connectOnStartup"), connectOnStartup());
    settings.beginWriteArray(prefix + QStringLiteral("profile/customHeaders"));
    int saved = 0;
    for (int row = 0; row < m_customHeaders->rowCount(); ++row) {
        const auto name = m_customHeaders->item(row, 0) ? m_customHeaders->item(row, 0)->text().trimmed() : QString();
        if (name.isEmpty()) continue;
        settings.setArrayIndex(saved++);
        settings.setValue(QStringLiteral("name"), name);
        settings.setValue(QStringLiteral("value"), m_customHeaders->item(row, 1) ? m_customHeaders->item(row, 1)->text() : QString());
    }
    settings.endArray();
}

void SettingsDialog::refreshProfileList()
{
    QSignalBlocker profileBlocker(m_editProfile);
    QSignalBlocker listBlocker(m_savedProfiles);
    QSettings settings; auto names = settings.value(QStringLiteral("profileNames"), QStringList{QStringLiteral("Default")}).toStringList(); if (names.isEmpty()) names << QStringLiteral("Default");
    m_editProfile->clear(); m_editProfile->addItems(names); m_editProfile->setCurrentText(activeProfileName());
    m_savedProfiles->clear(); m_savedProfiles->addItems(names); const auto active = settings.value(QStringLiteral("activeProfile"), QStringLiteral("Default")).toString(); const auto matches = m_savedProfiles->findItems(active, Qt::MatchExactly); if (!matches.isEmpty()) m_savedProfiles->setCurrentItem(matches.first());
}
