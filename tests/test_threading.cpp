#include "core/threading.h"
#include <QtTest>
#include <functional>

class ThreadingTest : public QObject {
    Q_OBJECT
private slots:
    void buildsReferencesTree() {
        ArticleHeader root; root.messageId = "<root@example>";
        ArticleHeader reply; reply.messageId = "<reply@example>"; reply.references = "<root@example>";
        const auto tree = buildThreadTree({root, reply});
        QCOMPARE(tree.size(), 2); QCOMPARE(tree[1].parent, 0); QCOMPARE(tree[1].depth, 1);
    }
    void cascadesRepliesInReplyOrder() {
        ArticleHeader root; root.messageId = "<root@example>"; root.number = 10; root.date = QDateTime::fromString("2026-01-01T10:00:00", Qt::ISODate);
        ArticleHeader child; child.messageId = "<child@example>"; child.references = "<root@example>"; child.number = 12; child.date = QDateTime::fromString("2026-01-01T12:00:00", Qt::ISODate);
        ArticleHeader grandchild; grandchild.messageId = "<grandchild@example>"; grandchild.references = "<root@example> <child@example>"; grandchild.number = 14; grandchild.date = QDateTime::fromString("2026-01-01T14:00:00", Qt::ISODate);
        ArticleHeader sibling; sibling.messageId = "<sibling@example>"; sibling.references = "<root@example>"; sibling.number = 13; sibling.date = QDateTime::fromString("2026-01-01T13:00:00", Qt::ISODate);
        const auto tree = buildThreadTree({grandchild, sibling, root, child});
        QCOMPARE(tree[0].parent, 3); QCOMPARE(tree[1].parent, 2); QCOMPARE(tree[3].parent, 2);
        QCOMPARE(tree[2].children, QVector<int>({3, 1}));
        QCOMPARE(tree[3].children, QVector<int>({0}));
        QCOMPARE(tree[0].depth, 2); QCOMPARE(tree[1].depth, 1);
    }
    void keepsAllRepliesUnderOneRoot() {
        ArticleHeader root; root.messageId = "<root-many@example>"; root.number = 1;
        QVector<ArticleHeader> headers;
        headers.append(root);
        for (int i = 0; i < 15; ++i) {
            ArticleHeader reply; reply.number = i + 2; reply.messageId = QStringLiteral("<reply-%1@example>").arg(i); reply.references = "<root-many@example>"; headers.append(reply);
        }
        const auto tree = buildThreadTree(headers);
        QCOMPARE(tree[0].children.size(), 15);
        for (int i = 1; i <= 15; ++i) QCOMPARE(tree[i].parent, 0);
    }

    void assignsVisualDepthFromParent() {
        ArticleHeader root; root.messageId = "<depth-root@example>";
        ArticleHeader first; first.messageId = "<depth-first@example>"; first.references = "<depth-root@example>";
        ArticleHeader second; second.messageId = "<depth-second@example>"; second.references = "<depth-root@example> <depth-first@example>";
        const auto tree = buildThreadTree({root, first, second});
        QCOMPARE(tree[0].depth, 0);
        QCOMPARE(tree[1].depth, 1);
        QCOMPARE(tree[2].depth, 2);
        QCOMPARE(tree[1].parent, 0);
        QCOMPARE(tree[2].parent, 1);
    }

    void preservesEveryDeepDescendant() {
        QVector<ArticleHeader> headers;
        ArticleHeader root; root.messageId = "<deep-0@example>"; root.number = 1; headers.append(root);
        QString parent = root.messageId;
        for (int i = 1; i < 35; ++i) {
            ArticleHeader reply;
            reply.messageId = QStringLiteral("<deep-%1@example>").arg(i);
            reply.references = parent;
            reply.number = i + 1;
            headers.append(reply);
            parent = reply.messageId;
        }
        const auto tree = buildThreadTree(headers);
        QCOMPARE(tree.size(), 35);
        int descendants = 0;
        std::function<void(int)> count = [&](int index) {
            for (const auto child : tree.at(index).children) { ++descendants; count(child); }
        };
        count(0);
        QCOMPARE(descendants, 34);
        QCOMPARE(tree.at(34).depth, 34);
    }
};
QTEST_MAIN(ThreadingTest)
#include "test_threading.moc"
