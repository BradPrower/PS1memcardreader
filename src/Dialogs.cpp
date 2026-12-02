#include "Dialogs.h"
#include <QButtonGroup>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

// ---------------- Header ----------------
HeaderDialog::HeaderDialog(const SaveSlot &s, QWidget *parent) : QDialog(parent)
{
    setWindowTitle("Edit save header");
    m_region = new QComboBox;
    m_region->addItem("Japan (BI)", "BI");
    m_region->addItem("Europe (BE)", "BE");
    m_region->addItem("America (BA)", "BA");
    const QString r = s.region;
    m_region->setCurrentIndex(r == "Europe" ? 1 : r == "America" ? 2 : 0);
    m_product = new QLineEdit(s.productCode.trimmed());
    m_product->setMaxLength(10);
    m_ident = new QLineEdit(s.identifier);
    m_ident->setMaxLength(8);
    auto *form = new QFormLayout;
    form->addRow("Region:", m_region);
    form->addRow("Product code:", m_product);
    form->addRow("Identifier:", m_ident);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(bb);
}
QString HeaderDialog::regionCode() const { return m_region->currentData().toString(); }
QString HeaderDialog::product() const { return m_product->text(); }
QString HeaderDialog::identifier() const { return m_ident->text(); }

// ---------------- Icon editor ----------------
static QColor bgrToColor(quint16 c) { return QColor((c & 31) << 3, ((c >> 5) & 31) << 3, ((c >> 10) & 31) << 3); }
static quint16 colorToBgr(const QColor &c)
{
    quint16 v = quint16((c.red() >> 3) | ((c.green() >> 3) << 5) | ((c.blue() >> 3) << 10));
    return v == 0 ? quint16(0x8000) : v;      // opaque black needs the STP bit
}

static void paintCell(QPainter &p, const QRect &r, quint16 c)
{
    if (c == 0) {
        p.fillRect(r, QColor(200, 200, 200));
        p.fillRect(QRect(r.x(), r.y(), r.width() / 2, r.height() / 2), QColor(240, 240, 240));
        p.fillRect(QRect(r.x() + r.width() / 2, r.y() + r.height() / 2, r.width() / 2, r.height() / 2), QColor(240, 240, 240));
    } else p.fillRect(r, bgrToColor(c));
}

class PixelGrid : public QWidget {
public:
    PixelGrid(QVector<quint16> *pal, QVector<QByteArray> *fr, int *frame, int *color, QWidget *p)
        : QWidget(p), m_pal(pal), m_fr(fr), m_frame(frame), m_color(color)
    {
        setFixedSize(16 * kCell, 16 * kCell);
        setCursor(Qt::CrossCursor);
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QByteArray &f = (*m_fr)[*m_frame];
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x)
                paintCell(p, QRect(x * kCell, y * kCell, kCell, kCell), (*m_pal)[f[y * 16 + x] & 15]);
        p.setPen(QColor(0, 0, 0, 60));
        for (int i = 0; i <= 16; ++i) { p.drawLine(i * kCell, 0, i * kCell, 16 * kCell); p.drawLine(0, i * kCell, 16 * kCell, i * kCell); }
    }
    void mousePressEvent(QMouseEvent *e) override { paintAt(e); }
    void mouseMoveEvent(QMouseEvent *e) override { paintAt(e); }
private:
    void paintAt(QMouseEvent *e)
    {
        const int x = e->position().toPoint().x() / kCell, y = e->position().toPoint().y() / kCell;
        if (x < 0 || y < 0 || x > 15 || y > 15) return;
        if (e->buttons() & Qt::LeftButton) (*m_fr)[*m_frame][y * 16 + x] = char(*m_color);
        update();
    }
    static constexpr int kCell = 20;
    QVector<quint16> *m_pal; QVector<QByteArray> *m_fr; int *m_frame, *m_color;
};

IconEditorDialog::IconEditorDialog(const SaveSlot &s, QWidget *parent)
    : QDialog(parent), m_pal(s.palette), m_frames(s.pixels)
{
    setWindowTitle("Edit icon");
    m_grid = new PixelGrid(&m_pal, &m_frames, &m_frame, &m_color, this);

    auto *swRow = new QHBoxLayout;
    auto *grp = new QButtonGroup(this);
    for (int i = 0; i < 16; ++i) {
        m_sw[i] = new QToolButton;
        m_sw[i]->setCheckable(true);
        m_sw[i]->setFixedSize(28, 28);
        m_sw[i]->setIconSize(QSize(20, 20));
        grp->addButton(m_sw[i], i);
        swRow->addWidget(m_sw[i]);
    }
    m_sw[m_color]->setChecked(true);
    connect(grp, &QButtonGroup::idClicked, this, [this](int id) { m_color = id; });

    auto *change = new QPushButton("Change color...");
    connect(change, &QPushButton::clicked, this, [this] {
        const quint16 cur = m_pal[m_color];
        QColor init = cur ? bgrToColor(cur) : QColor(255, 255, 255, 0);
        QColor c = QColorDialog::getColor(init, this, "Palette color", QColorDialog::ShowAlphaChannel);
        if (!c.isValid()) return;
        m_pal[m_color] = c.alpha() < 128 ? quint16(0) : colorToBgr(c);
        refreshSwatches();
        m_grid->update();
    });

    auto *top = new QHBoxLayout;
    top->addWidget(new QLabel("Frame:"));
    auto *spin = new QSpinBox;
    spin->setRange(1, m_frames.size());
    spin->setEnabled(m_frames.size() > 1);
    connect(spin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int v) { m_frame = v - 1; m_grid->update(); });
    top->addWidget(spin);
    top->addStretch();
    top->addWidget(change);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *lay = new QVBoxLayout(this);
    lay->addLayout(top);
    lay->addWidget(m_grid, 0, Qt::AlignCenter);
    lay->addLayout(swRow);
    lay->addWidget(new QLabel("Left-click paints with the selected palette color."));
    lay->addWidget(bb);
    refreshSwatches();
}

void IconEditorDialog::refreshSwatches()
{
    for (int i = 0; i < 16; ++i) {
        QPixmap pm(20, 20);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paintCell(p, QRect(0, 0, 20, 20), m_pal[i]);
        m_sw[i]->setIcon(QIcon(pm));
    }
}
