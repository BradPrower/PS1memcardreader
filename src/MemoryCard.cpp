#include "MemoryCard.h"
#include <QFile>
#include <QSaveFile>
#include <QStringDecoder>
#include <QtEndian>
#include <cstring>

static quint8 xorSum(const char *p, int n)
{
    quint8 c = 0;
    for (int i = 0; i < n; ++i) c ^= quint8(p[i]);
    return c;
}

void MemoryCard::createBlank()
{
    m_data = QByteArray(CardSize, '\0');
    m_header.clear();
    m_format = Raw;
    char *d = m_data.data();
    d[0] = 'M'; d[1] = 'C'; d[127] = char(xorSum(d, 127));
    for (int b = 1; b <= Blocks; ++b) writeFreeDir(b);
    for (int f = 16; f < 36; ++f) {            // broken sector list
        char *p = d + f * FrameSize;
        std::memset(p, 0xFF, 4);
        p[8] = p[9] = char(0xFF);
        p[127] = char(xorSum(p, 127));
    }
    for (int f = 36; f < 56; ++f) std::memset(d + f * FrameSize, 0xFF, FrameSize);
    std::memcpy(d + 63 * FrameSize, d, FrameSize);   // write-test frame
}

void MemoryCard::writeFreeDir(int b)
{
    char *p = m_data.data() + b * FrameSize;
    std::memset(p, 0, FrameSize);
    p[0] = char(0xA0);
    p[8] = p[9] = char(0xFF);
    p[127] = char(xorSum(p, 127));
}

void MemoryCard::fixDirChecksum(int b)
{
    char *p = m_data.data() + b * FrameSize;
    p[127] = char(xorSum(p, 127));
}

QByteArray MemoryCard::makeHeader(Format f)
{
    QByteArray h;
    switch (f) {
    case Vgs:
        h = QByteArray(64, '\0');
        h.replace(0, 4, "VgsM");
        h[4] = 1; h[8] = 1; h[12] = 1;
        break;
    case Gme:
        h = QByteArray(3904, '\0');
        h.replace(0, 11, "123-456-STD");
        h[18] = 1; h[19] = 1; h[20] = 'M'; h[21] = 'Q';
        break;
    case Vmp:
        h = QByteArray(128, '\0');
        h[1] = 'P'; h[2] = 'M'; h[3] = 'V'; h[4] = char(0x80);
        break;
    default: break;
    }
    return h;
}

MemoryCard::Format MemoryCard::formatForSuffix(const QString &s)
{
    const QString x = s.toLower();
    if (x == "gme") return Gme;
    if (x == "vgs") return Vgs;
    if (x == "vmp") return Vmp;
    return Raw;
}

bool MemoryCard::setRawData(const QByteArray &raw, QString *err)
{
    if (raw.size() != CardSize || !raw.startsWith("MC")) {
        if (err) *err = "Data is not a valid PS1 memory card image.";
        return false;
    }
    m_data = raw; m_header.clear(); m_format = Raw;
    return true;
}

bool MemoryCard::load(const QString &path, QString *err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { if (err) *err = f.errorString(); return false; }
    const QByteArray d = f.readAll();
    int off = 0;
    Format fmt = Raw;
    if (d.size() == CardSize + 64 && d.startsWith("VgsM")) { off = 64; fmt = Vgs; }
    else if (d.size() == CardSize + 3904 && d.startsWith("123-456-STD")) { off = 3904; fmt = Gme; }
    else if (d.size() == CardSize + 128 && d.startsWith(QByteArray("\0PMV", 4))) { off = 128; fmt = Vmp; }
    else if (d.size() >= CardSize) off = d.size() - CardSize;   // unknown wrapper: keep it as header
    else { if (err) *err = "File is smaller than a PS1 memory card (128 KB)."; return false; }

    const QByteArray body = d.mid(off, CardSize);
    if (!body.startsWith("MC")) { if (err) *err = "No PS1 memory card signature (\"MC\") found."; return false; }
    m_data = body;
    m_header = d.left(off);
    m_format = fmt;
    for (int b = 1; b <= Blocks; ++b) {
        m_comments[b].clear();
        if (fmt == Gme) {
            QByteArray c = m_header.mid(0x40 + (b - 1) * 256, 256);
            const int z = c.indexOf('\0');
            if (z >= 0) c.truncate(z);
            m_comments[b] = QString::fromLatin1(c);
        }
    }
    return true;
}

bool MemoryCard::save(const QString &path, Format fmt, QString *err)
{
    QByteArray header = (fmt == m_format) ? m_header : makeHeader(fmt);
    if (fmt == Gme) {
        if (header.size() != 3904) header = makeHeader(Gme);
        for (int b = 1; b <= Blocks; ++b)
            header.replace(0x40 + (b - 1) * 256, 256, m_comments[b].toLatin1().left(255).leftJustified(256, '\0', true));
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { if (err) *err = f.errorString(); return false; }
    f.write(header);
    f.write(m_data);
    if (!f.commit()) { if (err) *err = f.errorString(); return false; }
    m_header = header; m_format = fmt;
    return true;
}

static QString sjisToText(const QByteArray &raw)
{
    const int n = raw.indexOf('\0');
    const QByteArray b = n >= 0 ? raw.left(n) : raw;
    QStringDecoder dec("Shift-JIS");
    QString s = dec.isValid() ? QString(dec(b)) : QString::fromLatin1(b);
    for (QChar &c : s) {                               // full-width ASCII -> ASCII
        if (c.unicode() >= 0xFF01 && c.unicode() <= 0xFF5E) c = QChar(c.unicode() - 0xFEE0);
        else if (c.unicode() == 0x3000) c = ' ';
    }
    return s.trimmed();
}

SaveSlot MemoryCard::slot(int b) const
{
    SaveSlot s;
    s.block = b;
    const char *p = m_data.constData() + b * FrameSize;
    s.state = quint8(p[0]);
    s.size = qFromLittleEndian<quint32>(p + 4);
    s.next = qFromLittleEndian<quint16>(p + 8);
    if (!s.isFirst()) return s;

    QByteArray name(p + 10, 21);
    const int z = name.indexOf('\0');
    if (z >= 0) name.truncate(z);
    const QByteArray reg = name.left(2);
    s.region = reg == "BI" ? "Japan" : reg == "BE" ? "Europe" : reg == "BA" ? "America" : QString::fromLatin1(reg);
    s.productCode = QString::fromLatin1(name.mid(2, 10));
    s.identifier = QString::fromLatin1(name.mid(12));

    const char *blk = m_data.constData() + b * BlockSize;
    if (blk[0] == 'S' && blk[1] == 'C') {
        s.title = sjisToText(QByteArray(blk + 4, 64));
        const int frames = (quint8(blk[2]) >= 0x11 && quint8(blk[2]) <= 0x13) ? quint8(blk[2]) - 0x10 : 0;
        QRgb pal[16];
        for (int i = 0; i < 16; ++i) {
            const quint16 c = qFromLittleEndian<quint16>(blk + 0x60 + i * 2);
            s.palette.push_back(c);
            pal[i] = c == 0 ? qRgba(0, 0, 0, 0)
                            : qRgb((c & 31) << 3, ((c >> 5) & 31) << 3, ((c >> 10) & 31) << 3);
        }
        for (int fr = 0; fr < frames; ++fr) {
            QImage img(16, 16, QImage::Format_ARGB32);
            QByteArray idx(256, '\0');
            const quint8 *px = reinterpret_cast<const quint8 *>(blk) + 0x80 + fr * 128;
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x) {
                    const quint8 v = px[(y * 16 + x) / 2];
                    const int ci = (x & 1) ? (v >> 4) : (v & 15);
                    idx[y * 16 + x] = char(ci);
                    img.setPixel(x, y, pal[ci]);
                }
            s.icons.push_back(img);
            s.pixels.push_back(idx);
        }
    }
    return s;
}

QVector<int> MemoryCard::chain(int first) const
{
    QVector<int> out;
    int b = first;
    while (b >= 1 && b <= Blocks && out.size() < Blocks && !out.contains(b)) {
        out.push_back(b);
        const quint16 n = slot(b).next;
        if (n == 0xFFFF) break;
        b = n + 1;
    }
    return out;
}

bool MemoryCard::deleteSave(int first)
{
    if (!slot(first).isUsed()) return false;
    for (int b : chain(first)) {
        m_data[b * FrameSize] = char(0xA0 | (quint8(m_data[b * FrameSize]) & 0x0F));
        fixDirChecksum(b);
    }
    return true;
}

bool MemoryCard::restoreSave(int first)
{
    if (!slot(first).isDeleted()) return false;
    for (int b : chain(first)) {
        m_data[b * FrameSize] = char(0x50 | (quint8(m_data[b * FrameSize]) & 0x0F));
        fixDirChecksum(b);
    }
    return true;
}

bool MemoryCard::formatSave(int first)
{
    const QVector<int> c = chain(first);
    if (c.isEmpty() || slot(first).isFree()) return false;
    for (int b : c) {
        writeFreeDir(b);
        m_comments[b].clear();
        std::memset(m_data.data() + b * BlockSize, 0, BlockSize);
    }
    return true;
}

QByteArray MemoryCard::exportSave(int first) const
{
    const QVector<int> c = chain(first);
    if (c.isEmpty() || !slot(first).isFirst()) return {};
    QByteArray out = m_data.mid(first * FrameSize, FrameSize);
    for (int b : c) out += m_data.mid(b * BlockSize, BlockSize);
    return out;
}

bool MemoryCard::importSave(const QByteArray &mcs, QString *err, int startBlock)
{
    if (mcs.size() < FrameSize + BlockSize || (mcs.size() - FrameSize) % BlockSize != 0) {
        if (err) *err = "Not a valid single-save (MCS) container.";
        return false;
    }
    const int n = (mcs.size() - FrameSize) / BlockSize;
    QVector<int> freeBlocks;
    for (int k = 0; k < Blocks && freeBlocks.size() < n; ++k) {
        const int b = startBlock >= 1 ? ((startBlock - 1 + k) % Blocks) + 1 : k + 1;
        if (slot(b).isFree()) freeBlocks.push_back(b);
    }
    if (freeBlocks.size() < n) {
        if (err) *err = QString("Not enough free blocks (%1 needed).").arg(n);
        return false;
    }
    for (int i = 0; i < n; ++i) {
        const int b = freeBlocks[i];
        char *p = m_data.data() + b * FrameSize;
        std::memcpy(p, mcs.constData(), FrameSize);         // keep filename
        p[0] = char(i == 0 ? 0x51 : (i == n - 1 ? 0x53 : 0x52));
        qToLittleEndian<quint32>(i == 0 ? quint32(n * BlockSize) : 0u, p + 4);
        qToLittleEndian<quint16>(i == n - 1 ? quint16(0xFFFF) : quint16(freeBlocks[i + 1] - 1), p + 8);
        if (i != 0) std::memset(p + 10, 0, 21);
        fixDirChecksum(b);
        std::memcpy(m_data.data() + b * BlockSize, mcs.constData() + FrameSize + i * BlockSize, BlockSize);
    }
    return true;
}

bool MemoryCard::headerChecksumOk(int b) const
{
    return xorSum(m_data.constData() + b * FrameSize, 127) == quint8(m_data[b * FrameSize + 127]);
}

QByteArray MemoryCard::exportRawSave(int first) const
{
    const QVector<int> c = chain(first);
    if (c.isEmpty() || !slot(first).isFirst()) return {};
    QByteArray out;
    for (int b : c) out += m_data.mid(b * BlockSize, BlockSize);
    return out;
}

bool MemoryCard::setHeader(int first, const QString &reg, const QString &product, const QString &ident)
{
    if (!slot(first).isFirst()) return false;
    QByteArray name = reg.toLatin1().left(2) + product.toLatin1().left(10).leftJustified(10, ' ') + ident.toLatin1().left(8);
    char *p = m_data.data() + first * FrameSize;
    std::memset(p + 10, 0, 21);
    std::memcpy(p + 10, name.constData(), qMin<int>(name.size(), 20));
    fixDirChecksum(first);
    return true;
}

bool MemoryCard::setIcon(int first, const QVector<quint16> &pal, const QVector<QByteArray> &frames)
{
    const SaveSlot s = slot(first);
    if (!s.isFirst() || pal.size() != 16 || frames.size() != s.icons.size() || frames.isEmpty()) return false;
    char *blk = m_data.data() + first * BlockSize;
    for (int i = 0; i < 16; ++i) qToLittleEndian<quint16>(pal[i], blk + 0x60 + i * 2);
    for (int f = 0; f < frames.size(); ++f) {
        char *px = blk + 0x80 + f * 128;
        for (int j = 0; j < 128; ++j)
            px[j] = char((frames[f][2 * j] & 15) | ((frames[f][2 * j + 1] & 15) << 4));
    }
    return true;
}
