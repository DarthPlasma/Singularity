// Graphic editor of equivalent circuits (port of IMPeDANCE circuit_editor.py):
// click to select, + Serie / + Parallelo / Sostituisci / Elimina / Rinomina.
#pragma once

#include <QWidget>
#include <memory>
#include <vector>

class QComboBox;
class QLabel;

class CircuitEditor : public QWidget {
    Q_OBJECT
public:
    explicit CircuitEditor(QWidget* parent = nullptr);
    void setCircuit(const QString& text);  // no signal
    QString text() const;

signals:
    void circuitChanged(const QString& text);

public:
    struct Node {
        enum Kind { El, Ser, Par } kind = El;
        QString name;
        std::vector<std::unique_ptr<Node>> children;
        QRectF rect;
        QString toString() const;
        std::unique_ptr<Node> clone() const;
    };

private:
    class View;
    View* view_;
    QComboBox* type_;
    QLabel* info_;
    std::unique_ptr<Node> root_;
    Node* selected_ = nullptr;
    std::vector<QString> history_;

    Node* parentOf(Node* n) const;
    void replace(Node* old, std::unique_ptr<Node> neu);
    std::unique_ptr<Node> newLeaf() const;
    void normalize();
    void commit();
    void pushHistory();
    void add(Node::Kind kind);
    void replaceSelected();
    void deleteSelected();
    void selectParent();
    void rename(Node* n);
    void undo();
    void clear();
    void updateInfo();
    friend class View;
};
