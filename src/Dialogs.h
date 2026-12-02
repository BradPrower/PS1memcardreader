#pragma once
#include <QDialog>
#include "MemoryCard.h"

class QComboBox; class QLineEdit; class QToolButton; class QWidget;

class HeaderDialog : public QDialog {
    Q_OBJECT
public:
    HeaderDialog(const SaveSlot &s, QWidget *parent = nullptr);
    QString regionCode() const;
    QString product() const;
    QString identifier() const;
private:
    QComboBox *m_region; QLineEdit *m_product, *m_ident;
};

class IconEditorDialog : public QDialog {
    Q_OBJECT
public:
    IconEditorDialog(const SaveSlot &s, QWidget *parent = nullptr);
    QVector<quint16> palette() const { return m_pal; }
    QVector<QByteArray> frames() const { return m_frames; }
private:
    void refreshSwatches();
    QVector<quint16> m_pal;
    QVector<QByteArray> m_frames;
    int m_frame = 0, m_color = 1;
    QWidget *m_grid = nullptr;
    QToolButton *m_sw[16] = {};
};
