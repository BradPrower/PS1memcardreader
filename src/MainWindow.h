#pragma once
#include <QMainWindow>
#include <QTreeWidget>
#include "MemoryCard.h"
#include "Ps2Card.h"

class QTabWidget;
class QLabel;
class QAction;

class CardView : public QTreeWidget {
    Q_OBJECT
public:
    explicit CardView(QWidget *parent = nullptr);
    void refresh();
    int selectedBlock() const;
    MemoryCard card;
    QString path;
    bool dirty = false;
};

class Ps2View : public QTreeWidget {
    Q_OBJECT
public:
    explicit Ps2View(QWidget *parent = nullptr);
    void refresh();
    const Ps2Save *selectedSave() const;
    Ps2Card card;
    QString path;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    void openPath(const QString &path);

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    CardView *current() const;
    CardView *addTab(const QString &path);
    void updateTab(CardView *v);
    bool maybeSave(CardView *v);
    bool saveCard(CardView *v, bool forceAs);
    void markDirty(CardView *v);
    void updateActions();
    void showContextMenu(CardView *v, const QPoint &pos);
    int firstBlockOfSelection();

    void newCard();
    void openDialog();
    void closeTab(int index);

    void editHeader();
    void editComment();
    void editIcon();
    void compareWithClip();
    void deleteSave();
    void restoreSave();
    void formatSave();
    void copySave();
    void pasteSave();
    void importSave();
    void exportSave();
    void exportRawSave();
    void showInfo();

    void readAdapter();
    void writeAdapter();
    void adapterDiagnostics();
    void showLog(const QString &title, const QString &text);

    // PS2 (experimental, read-only)
    void openPs2(const QString &path);
    Ps2View *currentPs2() const;
    void showPs2Menu(Ps2View *v, const QPoint &pos);
    void ps2Info();
    void ps2ExportFolder();
    void ps2ExportPsu();

    QTabWidget *m_tabs;
    QLabel *m_clipLabel;
    QByteArray m_clip;
    QAction *aHeader, *aComment, *aPlugin, *aCompare, *aIcon, *aDelete, *aRestore, *aFormat,
            *aCopy, *aPaste, *aImport, *aExport, *aExportRaw, *aInfo,
            *aPs2Info = nullptr, *aPs2Folder = nullptr, *aPs2Psu = nullptr;
};
