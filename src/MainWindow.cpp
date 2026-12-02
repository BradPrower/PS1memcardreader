#include "MainWindow.h"
#include <QAbstractButton>
#include <QAction>
#include <QDialog>
#include <QClipboard>
#include <QRegularExpression>
#include <QApplication>
#include <QCloseEvent>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QDateTime>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QProgressDialog>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QToolBar>
#include <QVBoxLayout>
#include <cmath>
#include "Dialogs.h"
#include "Ps3Adapter.h"

static const char *kExts[] = {"bin","ddf","gme","mc","mcd","mci","mcr","mem","ps","psm","srm","vgs","vm1","vmp","vmc","ps2","mc2"};

static QString supportedFilter()
{
    QStringList g;
    for (const char *e : kExts) g << QString("*.%1").arg(e) << QString("*.%1").arg(QString(e).toUpper());
    return QString("All supported (%1);;All files (*)").arg(g.join(' '));
}

// ---------------- region flag + icon row ----------------
static QPixmap flagPixmap(const QString &region)
{
    QPixmap p(32, 22);
    p.fill(Qt::transparent);
    if (region.isEmpty()) return p;
    QPainter g(&p);
    g.setRenderHint(QPainter::Antialiasing);
    g.setPen(Qt::NoPen);
    if (region == "Japan") {
        g.fillRect(0, 0, 32, 22, Qt::white);
        g.setBrush(QColor(188, 0, 45));
        g.drawEllipse(QPointF(16, 11), 6.5, 6.5);
    } else if (region == "Europe") {
        g.fillRect(0, 0, 32, 22, QColor(0, 51, 153));
        g.setBrush(QColor(255, 204, 0));
        for (int i = 0; i < 12; ++i) {
            const double a = i * M_PI / 6;
            g.drawEllipse(QPointF(16 + 7.5 * std::cos(a), 11 + 7.5 * std::sin(a)), 1.4, 1.4);
        }
    } else if (region == "America") {
        for (int i = 0; i < 7; ++i)
            g.fillRect(QRectF(0, i * 22.0 / 7, 32, 22.0 / 7 + 0.5), i % 2 ? QColor(Qt::white) : QColor(178, 34, 52));
        g.fillRect(0, 0, 14, 12, QColor(60, 59, 110));
    } else {
        g.fillRect(0, 0, 32, 22, Qt::gray);
    }
    g.setBrush(Qt::NoBrush);
    g.setPen(QColor(0, 0, 0, 90));
    g.drawRect(0, 0, 31, 21);
    return p;
}

static QPixmap rowPixmap(const SaveSlot &s)
{
    QPixmap p(76, 32);
    p.fill(Qt::transparent);
    if (!s.isFirst()) return p;
    QPainter g(&p);
    if (!s.icons.isEmpty())
        g.drawPixmap(0, 0, QPixmap::fromImage(s.icons.first().scaled(32, 32, Qt::KeepAspectRatio, Qt::FastTransformation)));
    g.drawPixmap(40, 5, flagPixmap(s.region));
    return p;
}

// ---------------- CardView ----------------
CardView::CardView(QWidget *parent) : QTreeWidget(parent)
{
    setColumnCount(3);
    setHeaderLabels({"Icon, region and title", "Product code", "Identifier"});
    setRootIsDecorated(false);
    setIconSize(QSize(76, 32));
    setAlternatingRowColors(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
}

void CardView::refresh()
{
    const int sel = selectedBlock();
    blockSignals(true);
    clear();
    for (int b = 1; b <= MemoryCard::Blocks; ++b) {
        const SaveSlot s = card.slot(b);
        auto *it = new QTreeWidgetItem(this);
        it->setData(0, Qt::UserRole, b);
        it->setIcon(0, QIcon(rowPixmap(s)));
        if (s.isFree()) { it->setText(0, "Free slot"); continue; }
        if (!s.isFirst()) { it->setText(0, s.kind() == 2 ? "Linked block (middle)" : "Linked block (end)"); continue; }
        QString t = s.title.isEmpty() ? "(untitled)" : s.title;
        if (s.isDeleted()) t += "  (deleted)";
        it->setText(0, t);
        it->setText(1, s.productCode);
        it->setText(2, s.identifier);
        if (s.isDeleted()) it->setForeground(0, palette().brush(QPalette::Disabled, QPalette::Text));
    }
    blockSignals(false);
    if (sel > 0) setCurrentItem(topLevelItem(sel - 1));
}

int CardView::selectedBlock() const
{
    auto *it = currentItem();
    return it ? it->data(0, Qt::UserRole).toInt() : 0;
}

// ---------------- Ps2View (experimental) ----------------
Ps2View::Ps2View(QWidget *parent) : QTreeWidget(parent)
{
    setColumnCount(5);
    setHeaderLabels({"Title", "Folder", "Size (KB)", "Files", "Modified"});
    setRootIsDecorated(false);
    setIconSize(QSize(76, 32));
    setAlternatingRowColors(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
}

void Ps2View::refresh()
{
    clear();
    const QVector<Ps2Save> &saves = card.saves();
    for (int i = 0; i < saves.size(); ++i) {
        const Ps2Save &s = saves[i];
        auto *it = new QTreeWidgetItem(this);
        it->setData(0, Qt::UserRole, i);
        QPixmap p(76, 32);
        p.fill(Qt::transparent);
        {
            QPainter g(&p);
            g.drawPixmap(0, 0, style()->standardIcon(QStyle::SP_DirIcon).pixmap(32, 32));
            g.drawPixmap(40, 5, flagPixmap(s.region));
        }
        it->setIcon(0, QIcon(p));
        it->setText(0, s.title.isEmpty() ? s.dir.name : s.title);
        it->setText(1, s.dir.name);
        it->setText(2, QString::number((s.bytes + 1023) / 1024));
        it->setText(3, QString::number(s.files.size()));
        it->setText(4, s.dir.modified.isValid() ? s.dir.modified.toString("yyyy-MM-dd hh:mm") : QString());
    }
}

const Ps2Save *Ps2View::selectedSave() const
{
    auto *it = currentItem();
    if (!it) return nullptr;
    const int i = it->data(0, Qt::UserRole).toInt();
    return (i >= 0 && i < card.saves().size()) ? &card.saves()[i] : nullptr;
}

// ---------------- MainWindow ----------------
MainWindow::MainWindow()
{
    setWindowTitle("PS1 Memcard Reader");
    resize(640, 500);
    m_tabs = new QTabWidget;
    m_tabs->setTabsClosable(true);
    m_tabs->setDocumentMode(true);
    setCentralWidget(m_tabs);
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] { updateActions(); });

    auto mk = [this](const QString &text, QStyle::StandardPixmap icon, void (MainWindow::*slot)()) {
        auto *a = new QAction(style()->standardIcon(icon), text, this);
        if (slot) connect(a, &QAction::triggered, this, slot);
        return a;
    };
    aHeader    = mk("Edit save header...", QStyle::SP_FileDialogDetailedView, &MainWindow::editHeader);
    aComment   = mk("Edit save comment...", QStyle::SP_MessageBoxInformation, &MainWindow::editComment);
    aPlugin    = mk("Edit with plugin", QStyle::SP_FileDialogContentsView, nullptr);
    aCompare   = mk("Compare with temp buffer", QStyle::SP_FileDialogContentsView, &MainWindow::compareWithClip);
    aIcon      = mk("Edit icon...", QStyle::SP_DesktopIcon, &MainWindow::editIcon);
    aDelete    = mk("Delete save", QStyle::SP_TrashIcon, &MainWindow::deleteSave);
    aRestore   = mk("Restore save", QStyle::SP_BrowserReload, &MainWindow::restoreSave);
    aFormat    = mk("Remove save (format slot(s))", QStyle::SP_DialogDiscardButton, &MainWindow::formatSave);
    aCopy      = mk("Copy save to temp buffer", QStyle::SP_FileLinkIcon, &MainWindow::copySave);
    aPaste     = mk("Paste save from temp buffer", QStyle::SP_DialogApplyButton, &MainWindow::pasteSave);
    aImport    = mk("Import save...", QStyle::SP_ArrowDown, &MainWindow::importSave);
    aExport    = mk("Export save...", QStyle::SP_ArrowUp, &MainWindow::exportSave);
    aExportRaw = mk("Export RAW save...", QStyle::SP_ArrowUp, &MainWindow::exportRawSave);
    aInfo      = mk("Information", QStyle::SP_MessageBoxInformation, &MainWindow::showInfo);
    aPlugin->setEnabled(false);
    aCopy->setShortcut(QKeySequence::Copy);
    aPaste->setShortcut(QKeySequence::Paste);
    aDelete->setShortcut(QKeySequence::Delete);
    aPs2Info   = mk("Save information...", QStyle::SP_MessageBoxInformation, &MainWindow::ps2Info);
    aPs2Folder = mk("Extract save to folder...", QStyle::SP_DialogSaveButton, &MainWindow::ps2ExportFolder);
    aPs2Psu    = mk("Export save as .psu...", QStyle::SP_ArrowUp, &MainWindow::ps2ExportPsu);

    auto *file = menuBar()->addMenu("&File");
    file->addAction("&New", QKeySequence::New, this, &MainWindow::newCard);
    file->addAction("&Open...", QKeySequence::Open, this, &MainWindow::openDialog);
    file->addAction("&Save", QKeySequence::Save, this, [this] { if (auto *v = current()) saveCard(v, false); });
    file->addAction("Save &as...", QKeySequence::SaveAs, this, [this] { if (auto *v = current()) saveCard(v, true); });
    file->addSeparator();
    file->addAction("&Close tab", QKeySequence::Close, this, [this] { closeTab(m_tabs->currentIndex()); });
    file->addAction("&Quit", QKeySequence::Quit, this, &QWidget::close);

    auto *edit = menuBar()->addMenu("&Edit");
    for (QAction *a : {aHeader, aComment, aPlugin, aCompare}) edit->addAction(a);
    edit->addSeparator(); edit->addAction(aIcon);
    edit->addSeparator(); for (QAction *a : {aDelete, aRestore, aFormat}) edit->addAction(a);
    edit->addSeparator(); for (QAction *a : {aCopy, aPaste}) edit->addAction(a);
    edit->addSeparator(); for (QAction *a : {aImport, aExport, aExportRaw}) edit->addAction(a);
    edit->addSeparator(); edit->addAction(aInfo);

    auto *hw = menuBar()->addMenu("&Hardware");
    hw->addAction("&Read card from PS3 adapter", this, &MainWindow::readAdapter);
    hw->addAction("&Write tab to PS3 adapter", this, &MainWindow::writeAdapter);
    hw->addSeparator();
    hw->addAction("Adapter &diagnostics...", this, &MainWindow::adapterDiagnostics);

    auto *ps2 = menuBar()->addMenu("PS&2 (experimental)");
    for (QAction *a : {aPs2Info, aPs2Folder, aPs2Psu}) ps2->addAction(a);

    menuBar()->addMenu("&Options")->setDisabled(true);
    menuBar()->addMenu("&Help")->addAction("&About", this, [this] {
        QMessageBox::about(this, "About", "PS1 Memcard Reader\nPS1 memory card manager (Qt).");
    });

    auto *tb = addToolBar("Main");
    tb->setMovable(false);
    tb->addAction(style()->standardIcon(QStyle::SP_FileIcon), "New", this, &MainWindow::newCard);
    tb->addAction(style()->standardIcon(QStyle::SP_DialogOpenButton), "Open", this, &MainWindow::openDialog);
    tb->addAction(style()->standardIcon(QStyle::SP_DialogSaveButton), "Save", this, [this] { if (auto *v = current()) saveCard(v, false); });
    tb->addSeparator();
    for (QAction *a : {aHeader, aComment, aPlugin, aCompare, aIcon}) tb->addAction(a);
    tb->addSeparator();
    m_clipLabel = new QLabel("Temp buffer is empty");
    tb->addWidget(m_clipLabel);

    newCard();
}

CardView *MainWindow::current() const { return qobject_cast<CardView *>(m_tabs->currentWidget()); }

CardView *MainWindow::addTab(const QString &path)
{
    auto *v = new CardView;
    v->path = path;
    v->refresh();
    connect(v, &QTreeWidget::currentItemChanged, this, [this] { updateActions(); });
    connect(v, &QWidget::customContextMenuRequested, this, [this, v](const QPoint &p) { showContextMenu(v, p); });
    m_tabs->setCurrentIndex(m_tabs->addTab(v, "Untitled"));
    updateTab(v);
    updateActions();
    return v;
}

void MainWindow::updateTab(CardView *v)
{
    const int i = m_tabs->indexOf(v);
    QString name = v->path.isEmpty() ? "Untitled" : QFileInfo(v->path).fileName();
    if (v->dirty) name += " *";
    m_tabs->setTabText(i, name);
    m_tabs->setTabToolTip(i, v->path);
    updateActions();
}

void MainWindow::markDirty(CardView *v) { v->dirty = true; v->refresh(); updateTab(v); }

void MainWindow::updateActions()
{
    auto *v = current();
    const int b = v ? v->selectedBlock() : 0;
    const SaveSlot s = b ? v->card.slot(b) : SaveSlot();
    const bool first = b && s.isFirst(), freeSlot = b && s.isFree();
    aHeader->setEnabled(first);
    aComment->setEnabled(first);
    aIcon->setEnabled(first && !s.icons.isEmpty());
    aCompare->setEnabled(first && !m_clip.isEmpty());
    aDelete->setEnabled(first && s.isUsed());
    aRestore->setEnabled(first && s.isDeleted());
    aFormat->setEnabled(b && !freeSlot);
    aCopy->setEnabled(first);
    aPaste->setEnabled(freeSlot && !m_clip.isEmpty());
    aImport->setEnabled(freeSlot);
    aExport->setEnabled(first);
    aExportRaw->setEnabled(first);
    aInfo->setEnabled(first);
    auto *pv = currentPs2();
    const bool ps2Sel = pv && pv->selectedSave();
    aPs2Info->setEnabled(ps2Sel);
    aPs2Folder->setEnabled(ps2Sel);
    aPs2Psu->setEnabled(ps2Sel);
    if (pv) statusBar()->showMessage(QString("%1  |  free %2 KB of %3 KB")
                                         .arg(pv->path).arg(pv->card.freeKB()).arg(pv->card.totalKB()));
    else statusBar()->showMessage(v ? v->path : QString());
}

void MainWindow::showContextMenu(CardView *v, const QPoint &pos)
{
    if (auto *it = v->itemAt(pos)) v->setCurrentItem(it);
    updateActions();
    QMenu m;
    for (QAction *a : {aHeader, aComment, aPlugin, aCompare}) m.addAction(a);
    m.addSeparator(); m.addAction(aIcon);
    m.addSeparator(); for (QAction *a : {aDelete, aRestore, aFormat}) m.addAction(a);
    m.addSeparator(); for (QAction *a : {aCopy, aPaste}) m.addAction(a);
    m.addSeparator(); for (QAction *a : {aImport, aExport, aExportRaw}) m.addAction(a);
    m.addSeparator(); m.addAction(aInfo);
    m.exec(v->viewport()->mapToGlobal(pos));
}

void MainWindow::newCard() { addTab({}); }

void MainWindow::openDialog()
{
    for (const QString &f : QFileDialog::getOpenFileNames(this, "Open memory card", {}, supportedFilter())) openPath(f);
}

void MainWindow::openPath(const QString &path)
{
    {
        QFile pf(path);
        if (pf.open(QIODevice::ReadOnly) && Ps2Card::looksLikePs2(pf.read(32))) { openPs2(path); return; }
    }
    MemoryCard loaded;
    QString err;
    if (!loaded.load(path, &err)) {
        QMessageBox::warning(this, "Open failed", QString("%1:\n%2").arg(path, err));
        return;
    }
    auto *v = addTab(path);
    v->card = loaded;
    v->refresh();
    updateTab(v);
}

bool MainWindow::saveCard(CardView *v, bool forceAs)
{
    QString path = v->path;
    MemoryCard::Format fmt = v->card.format();
    if (forceAs || path.isEmpty()) {
        path = QFileDialog::getSaveFileName(this, "Save memory card", path.isEmpty() ? "card.mcr" : path,
            "Raw card (*.mcr *.mcd *.bin *.mc *.mem *.srm *.vm1 *.ps *.psm *.vmc *.ddf *.mci);;"
            "DexDrive (*.gme);;VGS / Virtual Game Station (*.vgs);;PSP/PS3 virtual card (*.vmp)");
        if (path.isEmpty()) return false;
        fmt = MemoryCard::formatForSuffix(QFileInfo(path).suffix());
    }
    if (fmt == MemoryCard::Vmp)
        QMessageBox::information(this, "VMP note",
            "VMP files carry a signature that this tool cannot regenerate. "
            "Emulators usually accept the file, but a real PS3/PSP will reject it.");
    QString err;
    if (!v->card.save(path, fmt, &err)) { QMessageBox::warning(this, "Save failed", err); return false; }
    v->path = path; v->dirty = false; updateTab(v);
    return true;
}

bool MainWindow::maybeSave(CardView *v)
{
    if (!v->dirty) return true;
    const auto r = QMessageBox::question(this, "Unsaved changes", "Save changes before closing?",
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (r == QMessageBox::Cancel) return false;
    return r == QMessageBox::Discard || saveCard(v, false);
}

void MainWindow::closeTab(int i)
{
    QWidget *w = m_tabs->widget(i);
    if (!w) return;
    if (auto *cv = qobject_cast<CardView *>(w))
        if (!maybeSave(cv)) return;
    m_tabs->removeTab(i);
    delete w;
    updateActions();
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    for (int i = 0; i < m_tabs->count(); ++i)
        if (auto *v = qobject_cast<CardView *>(m_tabs->widget(i)))
            if (!maybeSave(v)) { e->ignore(); return; }
    e->accept();
}

int MainWindow::firstBlockOfSelection()
{
    auto *v = current();
    const int b = v ? v->selectedBlock() : 0;
    return (b && v->card.slot(b).isFirst()) ? b : 0;
}

// ---------------- save operations ----------------
void MainWindow::editHeader()
{
    auto *v = current();
    const int b = firstBlockOfSelection();
    if (!b) return;
    HeaderDialog d(v->card.slot(b), this);
    if (d.exec() != QDialog::Accepted) return;
    v->card.setHeader(b, d.regionCode(), d.product(), d.identifier());
    markDirty(v);
}

void MainWindow::editComment()
{
    auto *v = current();
    const int b = firstBlockOfSelection();
    if (!b) return;
    bool ok = false;
    const QString note = v->card.format() == MemoryCard::Gme ? QString()
        : "\n(Comments are stored only in DexDrive .gme files; save as .gme to keep it.)";
    const QString text = QInputDialog::getMultiLineText(this, "Edit save comment",
        "Comment (max 255 characters):" + note, v->card.comment(b), &ok);
    if (!ok) return;
    v->card.setComment(b, text);
    v->dirty = true;
    updateTab(v);
}

void MainWindow::editIcon()
{
    auto *v = current();
    const int b = firstBlockOfSelection();
    if (!b) return;
    IconEditorDialog d(v->card.slot(b), this);
    if (d.exec() != QDialog::Accepted) return;
    v->card.setIcon(b, d.palette(), d.frames());
    markDirty(v);
}

void MainWindow::compareWithClip()
{
    auto *v = current();
    const int b = firstBlockOfSelection();
    if (!b || m_clip.isEmpty()) return;
    const QByteArray a = v->card.exportSave(b), c = m_clip;
    QString msg;
    if (a.size() != c.size()) {
        msg = QString("The saves differ in size: %1 block(s) vs %2 block(s) in the temp buffer.")
                  .arg((a.size() - 128) / MemoryCard::BlockSize).arg((c.size() - 128) / MemoryCard::BlockSize);
    } else {
        int diff = 0;
        for (int i = 128; i < a.size(); ++i) diff += a[i] != c[i];
        const bool hdr = a.left(128) != c.left(128);
        if (!diff && !hdr) msg = "The saves are identical.";
        else if (!diff) msg = "Save data is identical, but the directory entries (name/header) differ.";
        else msg = QString("The saves differ: %1 data byte(s) are different.").arg(diff);
    }
    QMessageBox::information(this, "Compare with temp buffer", msg);
}

void MainWindow::deleteSave()  { auto *v = current(); if (int b = firstBlockOfSelection()) if (v->card.deleteSave(b)) markDirty(v); }
void MainWindow::restoreSave() { auto *v = current(); if (int b = firstBlockOfSelection()) if (v->card.restoreSave(b)) markDirty(v); }

void MainWindow::formatSave()
{
    auto *v = current();
    const int b = v ? v->selectedBlock() : 0;
    if (!b) return;
    if (QMessageBox::question(this, "Remove save", "Permanently erase this save and free its slot(s)?") != QMessageBox::Yes) return;
    if (v->card.formatSave(b)) markDirty(v);
}

void MainWindow::copySave()
{
    auto *v = current();
    const int b = firstBlockOfSelection();
    if (!b) return;
    m_clip = v->card.exportSave(b);
    m_clipLabel->setText(QString("Temp buffer: %1 block(s)").arg((m_clip.size() - 128) / MemoryCard::BlockSize));
    updateActions();
}

void MainWindow::pasteSave()
{
    auto *v = current();
    if (!v || m_clip.isEmpty()) return;
    QString err;
    if (!v->card.importSave(m_clip, &err, v->selectedBlock())) { QMessageBox::warning(this, "Paste failed", err); return; }
    markDirty(v);
}

void MainWindow::importSave()
{
    auto *v = current();
    if (!v) return;
    const QString f = QFileDialog::getOpenFileName(this, "Import save", {}, "Single save (*.mcs);;All files (*)");
    if (f.isEmpty()) return;
    QFile file(f);
    if (!file.open(QIODevice::ReadOnly)) { QMessageBox::warning(this, "Import failed", file.errorString()); return; }
    QString err;
    if (!v->card.importSave(file.readAll(), &err, v->selectedBlock())) { QMessageBox::warning(this, "Import failed", err); return; }
    markDirty(v);
}

static QString suggestedName(const SaveSlot &s, const QString &ext)
{
    QString n = (s.productCode.trimmed() + s.identifier.trimmed());
    n.replace(QRegularExpression("[^A-Za-z0-9_.-]"), "_");
    return (n.isEmpty() ? "save" : n) + ext;
}

void MainWindow::exportSave()
{
    auto *v = current();
    const int b = firstBlockOfSelection();
    if (!b) return;
    const QString f = QFileDialog::getSaveFileName(this, "Export save", suggestedName(v->card.slot(b), ".mcs"),
                                                   "Single save (*.mcs)");
    if (f.isEmpty()) return;
    QFile file(f);
    if (!file.open(QIODevice::WriteOnly) || file.write(v->card.exportSave(b)) < 0)
        QMessageBox::warning(this, "Export failed", file.errorString());
}

void MainWindow::exportRawSave()
{
    auto *v = current();
    const int b = firstBlockOfSelection();
    if (!b) return;
    const QString f = QFileDialog::getSaveFileName(this, "Export RAW save", suggestedName(v->card.slot(b), ".raw"),
                                                   "RAW save data (*.raw);;All files (*)");
    if (f.isEmpty()) return;
    QFile file(f);
    if (!file.open(QIODevice::WriteOnly) || file.write(v->card.exportRawSave(b)) < 0)
        QMessageBox::warning(this, "Export failed", file.errorString());
}

void MainWindow::showInfo()
{
    auto *v = current();
    const int b = firstBlockOfSelection();
    if (!b) return;
    const SaveSlot s = v->card.slot(b);
    QStringList blocks;
    for (int x : v->card.chain(b)) blocks << QString::number(x);
    const QString txt = QString(
        "<b>%1</b><br><br>Region: %2<br>Product code: %3<br>Identifier: %4<br>"
        "Size: %5 block(s) (%6 bytes)<br>Slot(s): %7<br>Status: %8<br>Directory checksum: %9")
        .arg(s.title.toHtmlEscaped().isEmpty() ? "(untitled)" : s.title.toHtmlEscaped(), s.region,
             s.productCode.toHtmlEscaped(), s.identifier.toHtmlEscaped())
        .arg(blocks.size()).arg(s.size).arg(blocks.join(", "))
        .arg(s.isDeleted() ? "Deleted" : "In use")
        .arg(v->card.headerChecksumOk(b) ? "OK" : "Invalid");
    QMessageBox::information(this, "Information", txt);
}

// ---------------- PS3 adapter ----------------
void MainWindow::showLog(const QString &title, const QString &text)
{
    QDialog d(this);
    d.setWindowTitle(title);
    d.resize(640, 420);
    auto *edit = new QPlainTextEdit(text);
    edit->setReadOnly(true);
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *copy = bb->addButton("Copy to clipboard", QDialogButtonBox::ActionRole);
    connect(copy, &QAbstractButton::clicked, edit, [edit] { QApplication::clipboard()->setText(edit->toPlainText()); });
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto *lay = new QVBoxLayout(&d);
    lay->addWidget(edit);
    lay->addWidget(bb);
    d.exec();
}

void MainWindow::adapterDiagnostics()
{
    Ps3Adapter ad;
    QString err;
    if (ad.open(&err)) {
        if (!ad.probe(&err)) ad.explore();
    }
    QString report = ad.log();
    if (!err.isEmpty()) report += "\n\nRESULT: " + err;
    else report += "\n\nRESULT: OK, PS1 card header read successfully.";
    showLog("PS3 adapter diagnostics", report);
}

void MainWindow::readAdapter()
{
    Ps3Adapter ad;
    QString err;
    auto fail = [&](const QString &title) {
        const QString logPath = QDir::homePath() + "/memcardrex-adapter.log";
        QFile lf(logPath);
        if (lf.open(QIODevice::WriteOnly | QIODevice::Truncate)) lf.write((err + "\n\n" + ad.log()).toUtf8());
        QMessageBox box(QMessageBox::Warning, title, err + "\n\nA log was written to " + logPath, QMessageBox::Ok, this);
        box.setDetailedText(ad.log());
        box.exec();
    };
    if (!ad.open(&err)) { fail("PS3 adapter"); return; }
    if (!ad.probe(&err)) { ad.explore(); fail("PS3 adapter"); return; }

    QProgressDialog pd("Reading memory card...", "Cancel", 0, 1024, this);
    pd.setWindowModality(Qt::WindowModal);
    QByteArray raw;
    const bool ok = ad.readCard(raw, [&](int d, int) { pd.setValue(d); QApplication::processEvents(); return !pd.wasCanceled(); }, &err);
    pd.close();
    MemoryCard card;
    if (!ok || !card.setRawData(raw, &err)) { fail("Read failed"); return; }
    auto *v = addTab({});
    v->card = card;
    markDirty(v);
}

void MainWindow::writeAdapter()
{
    auto *v = current();
    if (!v) return;
    if (QMessageBox::warning(this, "Write to adapter",
            "This overwrites the ENTIRE card in the adapter. Continue?",
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    Ps3Adapter ad;
    QString err;
    if (!ad.open(&err)) { QMessageBox::warning(this, "PS3 adapter", err); return; }
    QProgressDialog pd("Writing memory card...", "Cancel", 0, 1024, this);
    pd.setWindowModality(Qt::WindowModal);
    if (!ad.writeCard(v->card.data(), [&](int d, int) { pd.setValue(d); QApplication::processEvents(); return !pd.wasCanceled(); }, &err)) {
        QMessageBox box(QMessageBox::Warning, "Write failed", err, QMessageBox::Ok, this);
        box.setDetailedText(ad.log());
        box.exec();
    }
}

// ---------------- PS2 (experimental, read-only) ----------------
Ps2View *MainWindow::currentPs2() const { return qobject_cast<Ps2View *>(m_tabs->currentWidget()); }

void MainWindow::openPs2(const QString &path)
{
    auto *v = new Ps2View;
    QString err;
    if (!v->card.load(path, &err)) {
        QMessageBox::warning(this, "Open failed", QString("%1:\n%2").arg(path, err));
        delete v;
        return;
    }
    v->path = path;
    v->refresh();
    connect(v, &QTreeWidget::currentItemChanged, this, [this] { updateActions(); });
    connect(v, &QWidget::customContextMenuRequested, this, [this, v](const QPoint &p) { showPs2Menu(v, p); });
    const int i = m_tabs->addTab(v, QFileInfo(path).fileName() + " (PS2, experimental)");
    m_tabs->setTabToolTip(i, path);
    m_tabs->setCurrentIndex(i);
    updateActions();
}

void MainWindow::showPs2Menu(Ps2View *v, const QPoint &pos)
{
    if (auto *it = v->itemAt(pos)) v->setCurrentItem(it);
    updateActions();
    QMenu m;
    for (QAction *a : {aPs2Info, aPs2Folder, aPs2Psu}) m.addAction(a);
    m.exec(v->viewport()->mapToGlobal(pos));
}

static QString cleanFileName(QString n)
{
    n.replace(QRegularExpression("[/\\\\:*?\"<>|]"), "_");
    return n.isEmpty() ? QString("unnamed") : n;
}

void MainWindow::ps2Info()
{
    auto *v = currentPs2();
    const Ps2Save *s = v ? v->selectedSave() : nullptr;
    if (!s) return;
    QString files;
    for (const Ps2Entry &f : s->files)
        files += QString("%1 &nbsp; (%2 bytes)<br>").arg(f.name.toHtmlEscaped()).arg(f.length);
    const QString txt = QString("<b>%1</b><br><br>Folder: %2<br>Region: %3<br>Files: %4<br>Data: %5 bytes<br>Modified: %6<br><br>%7")
        .arg((s->title.isEmpty() ? s->dir.name : s->title).toHtmlEscaped(), s->dir.name.toHtmlEscaped(),
             s->region.isEmpty() ? QString("unknown") : s->region)
        .arg(s->files.size()).arg(s->bytes)
        .arg(s->dir.modified.isValid() ? s->dir.modified.toString("yyyy-MM-dd hh:mm:ss") : QString("-"))
        .arg(files);
    QMessageBox::information(this, "Save information", txt);
}

void MainWindow::ps2ExportFolder()
{
    auto *v = currentPs2();
    const Ps2Save *s = v ? v->selectedSave() : nullptr;
    if (!s) return;
    const QString base = QFileDialog::getExistingDirectory(this, "Extract save to folder");
    if (base.isEmpty()) return;
    QDir d(base);
    const QString sub = cleanFileName(s->dir.name);
    if (!d.mkpath(sub)) { QMessageBox::warning(this, "Extract failed", "Could not create " + d.filePath(sub)); return; }
    for (const Ps2Entry &f : s->files) {
        QFile out(d.filePath(sub + "/" + cleanFileName(f.name)));
        if (!out.open(QIODevice::WriteOnly) || out.write(v->card.readFile(f)) < 0) {
            QMessageBox::warning(this, "Extract failed", out.fileName() + ": " + out.errorString());
            return;
        }
    }
    QMessageBox::information(this, "Extract save", QString("Extracted %1 file(s) to %2").arg(s->files.size()).arg(d.filePath(sub)));
}

void MainWindow::ps2ExportPsu()
{
    auto *v = currentPs2();
    const Ps2Save *s = v ? v->selectedSave() : nullptr;
    if (!s) return;
    const QString f = QFileDialog::getSaveFileName(this, "Export save as PSU", cleanFileName(s->dir.name) + ".psu",
                                                   "PS2 save (*.psu)");
    if (f.isEmpty()) return;
    QFile out(f);
    if (!out.open(QIODevice::WriteOnly) || out.write(v->card.exportPsu(*s)) < 0)
        QMessageBox::warning(this, "Export failed", out.errorString());
}
