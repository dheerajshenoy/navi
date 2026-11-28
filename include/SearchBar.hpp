#pragma once

#include <QWidget>

class QLineEdit;

class SearchBar : public QWidget
{
    Q_OBJECT
public:
    SearchBar(QWidget *parent = nullptr);

signals:
    void searchTextChanged(const QString &text);
    void searchAccepted();  // Enter
    void searchCancelled(); // Esc

private:
    void initUI();
    void initConnections();

    QLineEdit *m_searchInput = nullptr;
};
