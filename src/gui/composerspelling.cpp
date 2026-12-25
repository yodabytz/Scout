#include "composerspelling.h"

#ifdef Q_OS_MACOS
#import <AppKit/AppKit.h>
#endif
#include <QStringConverter>
#include <QCoreApplication>
#include <hunspell/hunspell.h>

#include <QAction>
#include <QCache>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextEdit>
#include <QTextLayout>
#include <QTextStream>
#include <memory>

namespace {
const QString learnedWordsKey = QStringLiteral("writing/personalWords");

QString personalWordKey(QString word)
{
    return word.normalized(QString::NormalizationForm_C).replace(QChar(0x2019), QChar(0x27)).toCaseFolded();
}

class ComposerSpelling final : public QSyntaxHighlighter
{
public:
    explicit ComposerSpelling(QTextEdit *editor, const QString &path, const QString &draftPrefix)
        : QSyntaxHighlighter(editor->document()), edit(editor),
          ignoredWordsKey(draftPrefix.isEmpty() ? QString() : draftPrefix + "ignoredWords")
    {
        QSettings settings;
        QStringList words = settings.value(learnedWordsKey).toStringList();
        if (!ignoredWordsKey.isEmpty())
            words += settings.value(ignoredWordsKey).toStringList();
        for (const auto &word : words) acceptedWords.insert(personalWordKey(word));
        auto openPair = [this](const QString &dictionary) {
            const QFileInfo dic(dictionary);
            const QString aff = dic.path() + '/' + dic.completeBaseName() + ".aff";
            if (!dic.isReadable() || !QFileInfo(aff).isReadable()) return false;
            engine.reset(Hunspell_create(QFile::encodeName(aff), QFile::encodeName(dictionary)));
            if (!engine) return false;
            charset = Hunspell_get_dic_encoding(engine.get());
            return true;
        };
        if (!path.isEmpty() && !openPair(path)) {
            QFile file(path);
            if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                QTextStream stream(&file);
                while (!stream.atEnd()) {
                    const QString word = stream.readLine().section('/', 0, 0).trimmed();
                    if (!word.isEmpty()) extraWords.insert(word.toCaseFolded());
                }
            }
        }
#ifndef Q_OS_MACOS
        if (!engine) {
            const auto base = QCoreApplication::applicationDirPath();
            if (!openPair(base + "/dictionaries/en_US-large.dic"))
                openPair(base + "/../share/scout/dictionaries/en_US-large.dic");
        }
#endif
        edit->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(edit, &QTextEdit::customContextMenuRequested, this, [this](QPoint point) {
            showMenu(edit->cursorForPosition(point), point);
        });
    }

    ~ComposerSpelling() override
    {
#ifdef Q_OS_MACOS
        if (tag) [[NSSpellChecker sharedSpellChecker] closeSpellDocumentWithTag:tag];
#endif
    }

    void review()
    {
        rehighlight();
        const auto selection = edit->textCursor();
        const int start = selection.hasSelection() ? selection.selectionStart() : 0;
        const int end = selection.hasSelection() ? selection.selectionEnd() : document()->characterCount();
        for (auto block = document()->findBlock(start); block.isValid() && block.position() < end; block = block.next()) {
            for (const auto &range : block.layout()->formats()) {
                const int pos = block.position() + range.start;
                if (!range.format.boolProperty(QTextFormat::UserProperty) || pos < start || pos + range.length > end) continue;
                QTextCursor cursor(block);
                cursor.setPosition(pos);
                cursor.setPosition(pos + range.length, QTextCursor::KeepAnchor);
                edit->setTextCursor(cursor);
                edit->ensureCursorVisible();
                showMenu(cursor, edit->cursorRect(cursor).bottomLeft());
                return;
            }
        }
        QMessageBox::information(edit, QObject::tr("Spell Check"), QObject::tr("No possible spelling errors found."));
    }

protected:
    void highlightBlock(const QString &text) override
    {
        const bool signature = previousBlockState() == 1 || text == "-- ";
        setCurrentBlockState(signature ? 1 : 0);
        if (signature || text.trimmed().startsWith('>')) return;
        // Match addresses and links as whole tokens so their components aren't marked.
        static const QRegularExpression tokens(QStringLiteral(
            R"((?:\b(?:https?://|www\.)\S+)|(?:[\w.+%-]+@[\w.-]+)|([\p{L}][\p{L}\p{M}]*(?:['’][\p{L}][\p{L}\p{M}]*)*))"),
            QRegularExpression::UseUnicodePropertiesOption | QRegularExpression::CaseInsensitiveOption);
        auto matches = tokens.globalMatch(text);
        while (matches.hasNext()) {
            const auto token = matches.next();
            QString word = token.captured(1);
            if (word.isEmpty() || word.size() > 120) continue;
            word = word.normalized(QString::NormalizationForm_C).replace(QChar(0x2019), QChar(0x27));
            if (!acceptedWords.isEmpty() && acceptedWords.contains(word.toCaseFolded())) continue;
            const bool *known = cache.object(word);
            const bool correct = known ? *known : accepts(word);
            if (!known) cache.insert(word, new bool(correct));
            if (!correct) {
                QTextCharFormat mark;
                mark.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
                mark.setUnderlineColor(Qt::red);
                mark.setProperty(QTextFormat::UserProperty, true);
                setFormat(token.capturedStart(1), token.capturedLength(1), mark);
            }
        }
    }

private:
    bool accepts(const QString &word)
    {
        if (extraWords.contains(word.toCaseFolded())) return true;
        if (engine) {
            QStringEncoder encoder(charset.constData());
            if (!encoder.isValid()) return false;
            const QByteArray encoded = encoder(word);
            return !encoder.hasError() && Hunspell_spell(engine.get(), encoded);
        }
#ifdef Q_OS_MACOS
        if (!tag) tag = [NSSpellChecker uniqueSpellDocumentTag];
        auto *checker = [NSSpellChecker sharedSpellChecker];
        const auto miss = [checker checkSpellingOfString:word.toNSString() startingAt:0
            language:[checker language] wrap:NO inSpellDocumentWithTag:tag wordCount:nullptr];
        return miss.length == 0;
#else
        return true;
#endif
    }

    QStringList guesses(QString word)
    {
        word = word.normalized(QString::NormalizationForm_C).replace(QChar(0x2019), QChar(0x27));
        QStringList result;
        if (engine) {
            QStringEncoder encoder(charset.constData());
            if (!encoder.isValid()) return result;
            const QByteArray encoded = encoder(word);
            if (encoder.hasError()) return result;
            char **list = nullptr;
            const int count = Hunspell_suggest(engine.get(), &list, encoded);
            for (int i = 0; i < count && i < 8; ++i) {
                QStringDecoder decoder(charset.constData());
                const QString guess = decoder(QByteArrayView(list[i]));
                if (!decoder.hasError()) result.append(guess);
            }
            Hunspell_free_list(engine.get(), &list, count);
        }
#ifdef Q_OS_MACOS
        else {
            auto *checker = [NSSpellChecker sharedSpellChecker];
            for (NSString *guess in [checker guessesForWordRange:NSMakeRange(0, word.size())
                        inString:word.toNSString() language:[checker language] inSpellDocumentWithTag:tag]) {
                result.append(QString::fromNSString(guess));
                if (result.size() == 8) break;
            }
        }
#endif
        return result;
    }

    void acceptWord(const QString &word, const QString &key)
    {
        if (!key.isEmpty()) {
            QSettings settings;
            auto words = settings.value(key).toStringList();
            if (!words.contains(word)) {
                words.append(word);
                settings.setValue(key, words);
                settings.sync();
                if (settings.status() != QSettings::NoError) {
                    QMessageBox::warning(edit, QObject::tr("Spell Check"), QObject::tr("Scout could not save this word."));
                    return;
                }
            }
        }
        acceptedWords.insert(personalWordKey(word));
        rehighlight();
    }

    void showMenu(QTextCursor cursor, QPoint point)
    {
        auto *menu = edit->createStandardContextMenu(point);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        const auto block = cursor.block();
        const int at = cursor.hasSelection() ? cursor.selectionStart() : cursor.position();
        for (const auto &range : block.layout()->formats()) {
            const int start = block.position() + range.start;
            if (!range.format.boolProperty(QTextFormat::UserProperty) || at < start || at >= start + range.length) continue;
            cursor.setPosition(start);
            cursor.setPosition(start + range.length, QTextCursor::KeepAnchor);
            const auto original = cursor.selectedText();
            auto *before = menu->actions().value(0);
            const auto suggestions = guesses(original);
            if (suggestions.isEmpty()) {
                auto *empty = new QAction(QObject::tr("No spelling suggestions"), menu);
                empty->setEnabled(false);
                menu->insertAction(before, empty);
            }
            for (const auto &word : suggestions) {
                auto *action = new QAction(word, menu);
                menu->insertAction(before, action);
                connect(action, &QAction::triggered, this, [this, cursor, original, word]() mutable {
                    if (cursor.selectedText() != original) return;
                    cursor.insertText(word);
                    edit->setTextCursor(cursor);
                });
            }
            menu->insertSeparator(before);
            auto *learn = new QAction(QObject::tr("Learn Word"), menu);
            menu->insertAction(before, learn);
            connect(learn, &QAction::triggered, this, [this, original] { acceptWord(original, learnedWordsKey); });
            auto *ignore = new QAction(QObject::tr("Ignore for This Draft"), menu);
            menu->insertAction(before, ignore);
            connect(ignore, &QAction::triggered, this, [this, original] { acceptWord(original, ignoredWordsKey); });
            menu->insertSeparator(before);
            break;
        }
        menu->popup(edit->viewport()->mapToGlobal(point));
    }

    QTextEdit *edit;
    std::unique_ptr<Hunhandle, decltype(&Hunspell_destroy)> engine{nullptr, Hunspell_destroy};
    QByteArray charset;
#ifdef Q_OS_MACOS
    NSInteger tag = 0;
#endif
    QString ignoredWordsKey;
    QSet<QString> acceptedWords;
    QSet<QString> extraWords;
    QCache<QString, bool> cache{4096};
};
} // namespace

void installComposerSpelling(QTextEdit *editor, QAction *checkAction, const QString &draftPrefix)
{
    QSettings settings;
    if (!settings.value("writing/spellCheckEnabled", true).toBool()) {
        QObject::connect(checkAction, &QAction::triggered, editor, [editor] {
            QMessageBox::information(editor, QObject::tr("Spell Checking Disabled"),
                QObject::tr("Enable offline spell checking in Server → Configure → Writing."));
        });
        return;
    }
    auto *spelling = new ComposerSpelling(editor, settings.value("writing/dictionaryPath").toString(), draftPrefix);
    QObject::connect(checkAction, &QAction::triggered, spelling, &ComposerSpelling::review);
}
