#include "threading.h"

#include <QRegularExpression>
#include <algorithm>
#include <functional>

static QStringList messageIds(const QString &references)
{
    static const QRegularExpression expression(QStringLiteral("<[^>]+>"));
    QStringList ids;
    auto match = expression.globalMatch(references);
    while (match.hasNext()) ids << match.next().captured(0);
    return ids;
}

QVector<ThreadNode> buildThreadTree(const QVector<ArticleHeader> &articles)
{
    QVector<ThreadNode> nodes;
    QHash<QString, int> byId;
    for (const auto &article : articles) {
        const int index = nodes.size(); nodes.push_back({article, {}, -1, 0});
        if (!article.messageId.isEmpty() && !byId.contains(article.messageId)) byId.insert(article.messageId, index);
    }
    for (int i = 0; i < nodes.size(); ++i) {
        const auto refs = messageIds(nodes[i].article.references);
        for (auto it = refs.crbegin(); it != refs.crend(); ++it) {
            const auto parent = byId.value(*it, -1);
            if (parent < 0 || parent == i) continue;
            bool cycle = false;
            for (int ancestor = parent; ancestor >= 0; ancestor = nodes[ancestor].parent) {
                if (ancestor == i) { cycle = true; break; }
            }
            if (!cycle) { nodes[i].parent = parent; nodes[parent].children.append(i); break; }
        }
    }
    for (auto &node : nodes) {
        std::stable_sort(node.children.begin(), node.children.end(), [&](int left, int right) {
            const auto &a = nodes[left].article;
            const auto &b = nodes[right].article;
            if (a.date.isValid() && b.date.isValid() && a.date != b.date) return a.date < b.date;
            return a.number < b.number;
        });
    }
    std::function<void(int, int)> setDepth = [&](int index, int level) {
        nodes[index].depth = level;
        for (const auto child : nodes[index].children) setDepth(child, level + 1);
    };
    for (int i = 0; i < nodes.size(); ++i) if (nodes[i].parent < 0) setDepth(i, 0);
    return nodes;
}
