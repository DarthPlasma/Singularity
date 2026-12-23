// File > Report in PDF: what goes in the report and in which order, with the
// pages as they will be.
#pragma once

#include <QDialog>
#include <QTimer>
#include <memory>

#include "app/PdfReport.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;

class PdfReportDialog : public QDialog {
    Q_OBJECT
public:
    explicit PdfReportDialog(MainWindow& mw);
    void done(int result) override;  // the choices stay in the project
    const pdf::Spec& spec() const { return spec_; }
    int pages();  // of now
    void add(const pdf::Item& item);  // after the current one
    void select(int row);
    void removeCurrent();
    void moveCurrent(int by);
    bool exportTo(const QString& path, QString* err);

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    MainWindow& mw_;
    Project* project_;
    pdf::Spec spec_;
    pdf::Sources sources_;
    std::unique_ptr<pdf::Document> document_;
    QTimer refresh_;
    bool loading_ = false;
    int page_ = 0;

    QLineEdit *title_, *author_, *caption_;
    QCheckBox *date_, *landscape_, *table_, *open_;
    QComboBox *paper_, *width_;
    QTreeWidget* there_;
    QListWidget *list_, *parts_;
    QPlainTextEdit* text_;
    QSpinBox *rows_, *digits_;
    QWidget* options_;
    QPushButton *up_, *down_, *remove_, *export_, *back_, *next_;
    QLabel *sheet_, *number_, *hint_;
    QScrollArea* scroll_;

    void fillThere();
    void fillList();
    void addChosen();
    void load();  // the options of the current item
    void changed();
    void rebuild();
    void showPage(int page);
    void askAndExport();
    pdf::Item* current();
    QString label(const pdf::Item& i) const;
};
