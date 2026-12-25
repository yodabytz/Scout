#pragma once

#include <QString>

class QAction;
class QTextEdit;

void installComposerSpelling(QTextEdit *editor, QAction *checkAction, const QString &draftPrefix = {});
