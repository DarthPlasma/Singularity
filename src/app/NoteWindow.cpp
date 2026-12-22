#include "app/NoteWindow.h"

#include "app/Lang.h"
#include "app/Project.h"

NoteWindow::NoteWindow(Project* p, quint64 id, QWidget* parent) : QPlainTextEdit(parent), id_(id) {
    if (const NoteSpec* n = p->note(id)) setPlainText(n->text);
    setPlaceholderText(tx("Scrivi qui: il testo è salvato nel progetto."));
    setFrameShape(QFrame::NoFrame);
    document()->setDocumentMargin(10);
    connect(this, &QPlainTextEdit::textChanged, this, [this, p] {
        NoteSpec* n = p->note(id_);
        if (!n || n->text == toPlainText()) return;
        n->text = toPlainText();
        p->setModified();
    });
}
