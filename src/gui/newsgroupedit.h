#pragma once

#include <QAbstractItemView>
#include <QCompleter>
#include <QLineEdit>
#include <QSet>
#include <QStringListModel>
#include <QTimer>
#include <algorithm>

// Completes the comma-separated destination at the cursor, not the whole header.
class NewsgroupEdit : public QLineEdit {
public:
    explicit NewsgroupEdit(QStringList groups, QWidget *parent = nullptr)
        : QLineEdit(parent), m_groups(std::move(groups)),
          m_model(new QStringListModel(this)), m_completion(new QCompleter(m_model, this))
    {
        m_groups.removeDuplicates();
        std::sort(m_groups.begin(), m_groups.end(), [](const QString &a, const QString &b) {
            return a.compare(b, Qt::CaseInsensitive) < 0;
        });
        m_completion->setWidget(this);
        m_completion->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
        m_completion->setMaxVisibleItems(5);
        connect(this, &QLineEdit::cursorPositionChanged, this, [this] {
            m_completion->popup()->hide();
        });
        m_suggestTimer.setSingleShot(true);
        connect(this, &QLineEdit::textEdited, this, [this] { m_suggestTimer.start(0); });
        connect(&m_suggestTimer, &QTimer::timeout, this, [this] {
            if (hasFocus()) suggest();
        });
        connect(m_completion, qOverload<const QString &>(&QCompleter::activated), this,
                [this](const QString &choice) {
            const auto range = tokenRange();
            const auto token = text().mid(range.first, range.second - range.first);
            int leading = 0;
            while (leading < token.size() && token.at(leading).isSpace()) ++leading;
            int trailing = token.size();
            while (trailing > leading && token.at(trailing - 1).isSpace()) --trailing;
            setSelection(range.first + leading, trailing - leading);
            insert(choice); // Keep QLineEdit undo history and draft-save signals.
            m_suggestTimer.stop();
            m_completion->popup()->hide();
        });
    }
private:
    QPair<int, int> tokenRange() const {
        const int cursor = cursorPosition();
        const int start = cursor == 0 ? 0 : text().lastIndexOf(QLatin1Char(','), cursor - 1) + 1;
        const int end = text().indexOf(QLatin1Char(','), cursor);
        return {start, end < 0 ? int(text().size()) : end};
    }
    void suggest() {
        const auto range = tokenRange();
        const QString prefix = text().mid(range.first, cursorPosition() - range.first).trimmed();
        if (prefix.isEmpty() || hasSelectedText()) { m_completion->popup()->hide(); return; }
        QSet<QString> selected;
        const auto others = (text().left(range.first) + text().mid(range.second)).split(QLatin1Char(','));
        for (const auto &group : others) selected.insert(group.trimmed().toLower());
        QStringList matches;
        for (const auto &group : m_groups) {
            if (group.startsWith(prefix, Qt::CaseInsensitive) && !selected.contains(group.toLower())) {
                matches.append(group);
                if (matches.size() == 5) break;
            }
        }
        m_model->setStringList(matches);
        if (matches.isEmpty()) { m_completion->popup()->hide(); return; }
        m_completion->setCompletionPrefix({});
        m_completion->complete();
    }
    QTimer m_suggestTimer;
    QStringList m_groups;
    QStringListModel *m_model;
    QCompleter *m_completion;
};
