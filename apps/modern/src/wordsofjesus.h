#pragma once

#include <QWidget>
#include <QString>

class QLabel;
class QPushButton;
class QToolButton;
class ScriptureEngine;

struct JesusExcerpt {
    QString book;
    int chapter = 0;
    int first = 0;
    int last = 0;
    QString text;

    QString citation() const;
    QString wordingFrom(ScriptureEngine &engine) const;
    static QString translation() { return QStringLiteral("engwebp"); }
};

class WordsOfJesus : public QWidget {
    Q_OBJECT

    ScriptureEngine &engine;
    QLabel *quotation;
    QPushButton *reference;
    QToolButton *refresh;
    JesusExcerpt current;
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void fitQuotation();
    void displayExcerpt(const JesusExcerpt &excerpt);

signals:
    void excerptChanged();
    void quotationGeometryChanged();

public:
    explicit WordsOfJesus(ScriptureEngine &engine);
    const JesusExcerpt &excerpt() const { return current; }
    void selectNext();
    void restoreSelection();
    void setQuotationText(const QString &text);
    QPushButton *referenceButton() const { return reference; }
    QToolButton *refreshButton() const { return refresh; }
    QLabel *quotationLabel() const { return quotation; }
};
