#include "emojipicker.h"

#include <QAbstractListModel>
#include <QApplication>
#include <QLocale>
#include <QSignalBlocker>
#include <QDialog>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPainter>
#include <QPixmapCache>
#include <QSettings>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include <algorithm>

namespace {
struct Emoji {
    QString group, glyph, name, keywords;
    int tile;
};

const QList<Emoji> &catalog()
{
    static const QList<Emoji> entries = [] {
        QList<Emoji> items;
        QFile file(QStringLiteral(":/emoji/catalog.tsv"));
        if (!file.open(QIODevice::ReadOnly)) return items;
        while (!file.atEnd()) {
            const auto fields = QString::fromUtf8(file.readLine()).trimmed().split('\t');
            if (fields.size() == 5)
                items.append({fields[0], fields[1], fields[2], fields[2] + ' ' + fields[3] + ' ' + fields[1], fields[4].toInt()});
        }
        return items;
    }();
    return entries;
}

QPixmap artwork(int tile)
{
    if (tile < 0) return {};
    const auto path = QStringLiteral(":/emoji/page-%1.png").arg(tile / 256);
    QPixmap page;
    if (!QPixmapCache::find(path, &page)) {
        page.load(path);
        QPixmapCache::insert(path, page);
    }
    return page.copy((tile % 16) * 48, ((tile % 256) / 16) * 48, 48, 48);
}

class GridModel final : public QAbstractListModel {
public:
    using QAbstractListModel::QAbstractListModel;
    QList<int> rows;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override {
        if (!index.isValid() || index.row() >= rows.size()) return {};
        const auto &e = catalog().at(rows.at(index.row()));
        switch (role) {
        case Qt::DisplayRole: case Qt::AccessibleTextRole: case Qt::ToolTipRole: return e.name;
        case Qt::UserRole: return e.glyph;
        case Qt::UserRole + 1: return e.tile;
        default: return {};
        }
    }
    void filter(const QString &group, const QString &query, const QStringList &recent) {
        const auto words = query.simplified().split(' ', Qt::SkipEmptyParts);
        beginResetModel();
        rows.clear();
        for (int i = 0; i < catalog().size(); ++i) {
            const auto &e = catalog().at(i);
            if (group == "recent" ? !recent.contains(e.glyph) : !group.isEmpty() && e.group != group) continue;
            if (std::all_of(words.begin(), words.end(), [&](const QString &w) { return e.keywords.contains(w, Qt::CaseInsensitive); }))
                rows.append(i);
        }
        if (group == "recent") std::sort(rows.begin(), rows.end(), [&](int a, int b) {
            return recent.indexOf(catalog().at(a).glyph) < recent.indexOf(catalog().at(b).glyph);
        });
        endResetModel();
    }
};

class TileDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {54, 54}; }
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool selected = opt.state.testFlag(QStyle::State_Selected);
        if (selected || opt.state.testFlag(QStyle::State_MouseOver)) {
            auto accent = opt.palette.color(QPalette::Highlight);
            auto fill = accent;
            fill.setAlpha(selected ? 62 : 34);
            p->setPen(selected ? QPen(accent, 1) : QPen(Qt::NoPen));
            p->setBrush(fill);
            p->drawRoundedRect(opt.rect.adjusted(3,3,-3,-3), 10, 10);
        }
        const auto image = artwork(index.data(Qt::UserRole + 1).toInt());
        if (!image.isNull()) {
            QRect target(0,0,32,32);
            target.moveCenter(opt.rect.center());
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            p->drawPixmap(target, image);
        } else {
            auto font = opt.font;
            font.setPixelSize(28);
            p->setFont(font);
            p->setPen(opt.palette.color(QPalette::Text));
            p->drawText(opt.rect, Qt::AlignCenter, index.data(Qt::UserRole).toString());
        }
        p->restore();
    }
};
}

QString chooseEmoji(QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setObjectName("emojiPicker");
    dialog.setWindowTitle(QObject::tr("Insert Emoji"));
    dialog.resize(720, 510);
    auto *outer = new QVBoxLayout(&dialog);
    outer->setContentsMargins(16, 14, 16, 12);
    outer->setSpacing(10);
    auto *search = new QLineEdit;
    search->setObjectName("emojiSearch");
    search->setPlaceholderText(QObject::tr("Search emoji by name or keyword…"));
    search->setAccessibleName(QObject::tr("Search all emoji"));
    search->setClearButtonEnabled(true);
    auto searchPalette = search->palette();
    auto hint = searchPalette.color(QPalette::Text);
    hint.setAlpha(175);
    searchPalette.setColor(QPalette::PlaceholderText, hint);
    search->setPalette(searchPalette);
    outer->addWidget(search);

    auto *middle = new QHBoxLayout;
    outer->addLayout(middle, 1);
    middle->setSpacing(14);
    auto *rail = new QListWidget;
    rail->setObjectName("emojiCategories");
    rail->setAccessibleName(QObject::tr("Emoji categories"));
    rail->setIconSize({19,19});
    rail->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    middle->addWidget(rail);

    auto *content = new QVBoxLayout;
    middle->addLayout(content, 1);
    auto *head = new QHBoxLayout;
    content->addLayout(head);
    auto *title = new QLabel;
    auto titleFont = title->font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() + 2);
    title->setFont(titleFont);
    head->addWidget(title);
    head->addStretch();
    auto *count = new QLabel;
    head->addWidget(count);

    auto *grid = new QListView;
    grid->setObjectName("emojiGrid");
    grid->setAccessibleName(QObject::tr("Emoji"));
    grid->setViewMode(QListView::IconMode);
    grid->setFlow(QListView::LeftToRight);
    grid->setWrapping(true);
    grid->setMovement(QListView::Static);
    grid->setResizeMode(QListView::Adjust);
    grid->setGridSize({54,54});
    grid->setUniformItemSizes(true);
    grid->setMouseTracking(true);
    grid->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    grid->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    auto *model = new GridModel(grid);
    grid->setModel(model);
    grid->setItemDelegate(new TileDelegate(grid));
    content->addWidget(grid, 1);
    auto *empty = new QLabel(QObject::tr("No matching emoji"));
    empty->setAlignment(Qt::AlignCenter);
    content->addWidget(empty, 1);

    auto *footer = new QHBoxLayout;
    outer->addLayout(footer);
    auto *preview = new QLabel;
    preview->setFixedSize(30,30);
    footer->addWidget(preview);
    auto *name = new QLabel;
    name->setWordWrap(true);
    footer->addWidget(name, 1);
    footer->addWidget(new QLabel(QObject::tr("↵  Insert")));
    dialog.setStyleSheet(QStringLiteral(
        "QLineEdit#emojiSearch { padding: 8px 12px; border: 1px solid palette(mid); border-radius: 9px; }"
        "QLineEdit#emojiSearch:focus { border-color: palette(highlight); }"
        "QListWidget#emojiCategories { background: palette(window); border: none; outline: none; }"
        "QListWidget#emojiCategories::item { padding: 3px 8px; margin: 1px; border-radius: 6px; }"
        "QListWidget#emojiCategories::item:selected { background: palette(highlight); color: palette(highlighted-text); }"
        "QListView#emojiGrid { background: palette(base); border: 1px solid palette(mid); border-radius: 10px; padding: 4px; }"));

    QSettings settings;
    auto recent = settings.value("writing/recentEmoji").toStringList();
    auto addCategory = [&](const QString &label, const QString &key, const QString &symbol) {
        auto *item = new QListWidgetItem(label, rail);
        item->setData(Qt::UserRole, key);
        const auto &entries = catalog();
        const auto it = std::find_if(entries.begin(), entries.end(), [&](const Emoji &e) { return e.glyph == symbol; });
        if (it != entries.end()) item->setIcon(QIcon(artwork(it->tile)));
    };
    addCategory(QObject::tr("All emoji"), {}, QStringLiteral("🌈"));
    addCategory(QObject::tr("Recently used"), "recent", QStringLiteral("🕓"));
    QString lastGroup;
    for (const auto &e : catalog()) {
        if (e.group == lastGroup) continue;
        lastGroup = e.group;
        addCategory(e.group == "Component" ? QObject::tr("Skin & hair") : e.group, e.group, e.glyph);
    }

    rail->setFixedWidth(qMax(174, rail->sizeHintForColumn(0) + rail->style()->pixelMetric(QStyle::PM_ScrollBarExtent) + 10));

    auto showPreview = [&](const QModelIndex &index) {
        preview->clear();
        name->setText(index.data().toString());
        if (!index.isValid()) return;
        const auto image = artwork(index.data(Qt::UserRole + 1).toInt());
        if (image.isNull()) preview->setText(index.data(Qt::UserRole).toString());
        else preview->setPixmap(image.scaled(28,28,Qt::KeepAspectRatio,Qt::SmoothTransformation));
    };
    auto refresh = [&] {
        const auto *category = rail->currentItem();
        model->filter(category->data(Qt::UserRole).toString(), search->text(), recent);
        title->setText(search->text().isEmpty() ? category->text() : QObject::tr("Search results"));
        count->setText(QLocale().toString(model->rowCount()));
        grid->setVisible(model->rowCount() > 0);
        empty->setVisible(model->rowCount() == 0);
        empty->setText(category->data(Qt::UserRole) == "recent" ? QObject::tr("Emoji you insert will appear here.") : QObject::tr("No matching emoji"));
        grid->setCurrentIndex(model->index(0));
        grid->scrollToTop();
        showPreview(grid->currentIndex());
    };
    QString chosen;
    auto insert = [&](const QModelIndex &index) {
        if (!index.isValid()) return;
        chosen = index.data(Qt::UserRole).toString();
        recent.removeAll(chosen);
        recent.prepend(chosen);
        settings.setValue("writing/recentEmoji", recent.mid(0,32));
        dialog.accept();
    };
    QObject::connect(rail, &QListWidget::currentRowChanged, &dialog, [&] {
        QSignalBlocker block(search);
        search->clear();
        refresh();
    });
    QObject::connect(search, &QLineEdit::textChanged, &dialog, [&] {
        if (!search->text().isEmpty()) {
            QSignalBlocker block(rail);
            rail->setCurrentRow(0);
        }
        refresh();
    });
    QObject::connect(grid->selectionModel(), &QItemSelectionModel::currentChanged, &dialog, showPreview);
    QObject::connect(grid,&QListView::entered,&dialog,showPreview);
    QObject::connect(grid,&QListView::clicked,&dialog,insert);
    QObject::connect(grid,&QListView::activated,&dialog,insert);
    QObject::connect(search,&QLineEdit::returnPressed,&dialog,[&]{ insert(grid->currentIndex()); });
    auto *down = new QShortcut(QKeySequence(Qt::Key_Down), search);
    down->setContext(Qt::WidgetShortcut);
    QObject::connect(down,&QShortcut::activated,grid,[grid]{ grid->setFocus(); });
    for (const auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto *confirm = new QShortcut(QKeySequence(key), grid);
        confirm->setContext(Qt::WidgetShortcut);
        QObject::connect(confirm, &QShortcut::activated, &dialog, [&] { insert(grid->currentIndex()); });
    }
    rail->setCurrentRow(0);
    search->setFocus();
    dialog.exec();
    return chosen;
}
