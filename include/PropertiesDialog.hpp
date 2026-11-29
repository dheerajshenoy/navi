#pragma once

#include <QDialog>

class QFormLayout;

class PropertiesDialog : public QDialog
{
public:
    PropertiesDialog(const QString &path, QWidget *parent = nullptr);

private:
    void initUI();
    void initConnections();

    const QString m_path;
    QFormLayout *m_formLayout = nullptr;
};
