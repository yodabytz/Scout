#pragma once

#include <QString>

class QAction;
class QTextEdit;

void installMacComposerSpelling(QTextEdit *editor, QAction *checkAction, const QString &draftPrefix = {});
