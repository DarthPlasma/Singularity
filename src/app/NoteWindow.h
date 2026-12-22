// A text note of the project: what is typed goes straight into the project.
#pragma once

#include <QPlainTextEdit>

class Project;

class NoteWindow : public QPlainTextEdit {
    Q_OBJECT
public:
    NoteWindow(Project* p, quint64 id, QWidget* parent = nullptr);
    quint64 noteId() const { return id_; }

private:
    quint64 id_;
};
