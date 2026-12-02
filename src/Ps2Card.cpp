#include "Ps2Card.h"
#include <QFile>
#include <QStringDecoder>
#include <QtEndian>
#include <cstring>

static quint16 rd16(const QByteArray &d, qint64 o)
{
    return (o < 0 || o + 2 > d.size()) ? quint16(0) : qFromLittleEndian<quint16>(d.constData() + o);
}
static quint32 rd32(const QByteArray &d, qint64 o)
{
    return (o < 0 || o + 4 > d.size()) ? 0xFFFFFFFFu : qFromLittleEndian<quint32>(d.constData() + o);
}

static QString sjisText(QByteArray raw)
{
    const int z = raw.indexOf('\0');
    if (z >= 0) raw.truncate(z);
    QStringDecoder dec("Shift-JIS");
    QString s = dec.isValid() ? QString(dec(raw)) : QString::fromLatin1(raw);
    for (QChar &c : s) {                               // full-width ASCII -> ASCII
        if (c.unicode() >= 0xFF01 && c.unicode() <= 0xFF5E) c = QChar(c.unicode() - 0xFEE0);
        else if (c.unicode() == 0x3000) c = ' ';
    }
    return s.trimmed();
}

static QDateTime todToDateTime(const QByteArray &r, int o)
{
    const QDate d(rd16(r, o + 6), quint8(r[o + 5]), quint8(r[o + 4]));
    const QTime t(quint8(r[o + 3]), quint8(r[o + 2]), quint8(r[o + 1]));
    return (d.isValid() && t.isValid()) ? QDateTime(d, t) : QDateTime();
}

bool Ps2Card::looksLikePs2(const QByteArray &head)
{
    return head.startsWith("Sony PS2 Memory Card Format");
}

Ps2Entry Ps2Card::parseEntry(QByteArray raw)
{
    raw.resize(512);
    Ps2Entry e;
    e.raw = raw;
    e.mode = rd16(raw, 0);
    e.length = rd32(raw, 4);
    e.created = todToDateTime(raw, 8);
    e.cluster = rd32(raw, 16);
    e.modified = todToDateTime(raw, 24);
    e.name = sjisText(raw.mid(64, 32));
    return e;
}

QByteArray Ps2Card::cluster(quint32 absolute) const
{
    const qint64 off = qint64(absolute) * m_clusterSize;
    if (off + m_clusterSize > m_data.size()) return {};
    return m_data.mid(off, m_clusterSize);
}

// FAT lookup: superblock IFC list -> indirect FAT cluster -> FAT cluster -> entry
quint32 Ps2Card::fatEntry(quint32 rel) const
{
    const quint32 epc = m_clusterSize / 4;
    const quint32 fatIdx = rel / epc, ifcIdx = fatIdx / epc;
    if (ifcIdx >= 32) return 0x7FFFFFFF;
    const quint32 ifcCl = m_ifc[ifcIdx];
    if (ifcCl == 0 || ifcCl >= m_totalClusters) return 0x7FFFFFFF;
    const quint32 fatCl = rd32(cluster(ifcCl), qint64(fatIdx % epc) * 4);
    if (fatCl == 0 || fatCl >= m_totalClusters) return 0x7FFFFFFF;
    return rd32(cluster(fatCl), qint64(rel % epc) * 4);
}

QByteArray Ps2Card::readChain(quint32 rel, qint64 limit) const
{
    QByteArray out;
    quint32 guard = 0;
    while (rel != 0x7FFFFFFF && rel < m_allocEnd && guard++ < m_totalClusters) {
        out += cluster(m_allocOffset + rel);
        if (limit >= 0 && out.size() >= limit) break;
        const quint32 e = fatEntry(rel);
        if (!(e & 0x80000000u)) break;            // free / invalid
        rel = e & 0x7FFFFFFFu;                    // 0x7FFFFFFF = end of chain
    }
    return out;
}

QVector<Ps2Entry> Ps2Card::listDir(quint32 rel, quint32 count) const
{
    QVector<Ps2Entry> out;
    if (count == 0 || count > 65536) return out;
    const QByteArray d = readChain(rel, qint64(count) * 512);
    for (quint32 i = 0; i < count && (qsizetype(i) + 1) * 512 <= d.size(); ++i)
        out.push_back(parseEntry(d.mid(qsizetype(i) * 512, 512)));
    return out;
}

QByteArray Ps2Card::readFile(const Ps2Entry &e) const
{
    return readChain(e.cluster, e.length).left(e.length);
}

bool Ps2Card::load(const QString &path, QString *err)
{
    auto fail = [&](const QString &m) { if (err) *err = m; return false; };
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return fail(f.errorString());
    const QByteArray d = f.readAll();
    if (d.size() < 512 || !looksLikePs2(d.left(32))) return fail("Not a PS2 memory card image.");

    const quint16 pageSize = rd16(d, 40), ppc = rd16(d, 42);
    const quint32 clusters = rd32(d, 48);
    if (pageSize < 512 || (pageSize & (pageSize - 1)) || ppc == 0 || clusters == 0 || clusters == 0xFFFFFFFFu)
        return fail("Unsupported PS2 card superblock.");

    const qint64 totalPages = qint64(clusters) * ppc;
    if (d.size() == totalPages * (pageSize + 16)) {           // ECC image: strip the 16 spare bytes per page
        m_data.clear();
        m_data.reserve(totalPages * pageSize);
        for (qint64 p = 0; p < totalPages; ++p) m_data.append(d.constData() + p * (pageSize + 16), pageSize);
    } else if (d.size() == totalPages * pageSize) {
        m_data = d;
    } else {
        return fail(QString("Unexpected file size %1 (expected %2 or %3 bytes).")
                        .arg(d.size()).arg(totalPages * pageSize).arg(totalPages * (pageSize + 16)));
    }

    m_clusterSize = quint32(pageSize) * ppc;
    m_totalClusters = clusters;
    m_allocOffset = rd32(m_data, 52);
    m_allocEnd = rd32(m_data, 56);
    m_root = rd32(m_data, 60);
    for (int i = 0; i < 32; ++i) m_ifc[i] = rd32(m_data, 80 + i * 4);
    if (qint64(m_allocOffset) + m_allocEnd > clusters) return fail("Corrupt PS2 superblock (allocation area out of range).");

    m_freeClusters = 0;
    for (quint32 rel = 0; rel < m_allocEnd; ++rel)
        if (!(fatEntry(rel) & 0x80000000u)) ++m_freeClusters;

    m_saves.clear();
    const QByteArray first = readChain(m_root, 512);
    if (first.size() < 512) return fail("Could not read the root directory.");
    const quint32 rootCount = parseEntry(first.left(512)).length;
    if (rootCount == 0 || rootCount > 65536) return fail("Root directory looks invalid (card unformatted or damaged).");

    for (const Ps2Entry &e : listDir(m_root, rootCount)) {
        if (!e.exists() || !e.isDir() || e.name == "." || e.name == "..") continue;
        Ps2Save s;
        s.dir = e;
        const QString pre = e.name.left(2);
        s.region = pre == "BI" ? "Japan" : pre == "BE" ? "Europe" : pre == "BA" ? "America" : QString();
        for (const Ps2Entry &c : listDir(e.cluster, e.length)) {
            if (!c.exists() || !c.isFile()) continue;
            s.files.push_back(c);
            s.bytes += c.length;
        }
        for (const Ps2Entry &c : s.files) {
            if (c.name.compare("icon.sys", Qt::CaseInsensitive) != 0) continue;
            const QByteArray sys = readFile(c);
            if (sys.size() >= 0x104 && sys.startsWith("PS2D")) {
                const int nl = rd16(sys, 6);                         // byte offset of the title's line break
                QByteArray raw = sys.mid(0xC0, 68);
                const int z = raw.indexOf('\0');
                if (z >= 0) raw.truncate(z);
                s.title = (nl > 0 && nl < raw.size()) ? sjisText(raw.left(nl)) + " " + sjisText(raw.mid(nl))
                                                      : sjisText(raw);
                s.title = s.title.simplified();
            }
            break;
        }
        m_saves.push_back(s);
    }
    return true;
}

// PSU: directory entry, "." and "..", then each file as entry + data padded to 1024 bytes.
QByteArray Ps2Card::exportPsu(const Ps2Save &s) const
{
    auto mk = [](const Ps2Entry &src, quint16 mode, quint32 len, const char *forceName) {
        QByteArray e = src.raw.left(512);
        e.resize(512);
        qToLittleEndian<quint16>(mode, e.data());
        qToLittleEndian<quint32>(len, e.data() + 4);
        std::memset(e.data() + 16, 0, 8);                           // cluster + parent entry
        if (forceName) {
            std::memset(e.data() + 64, 0, 32);
            std::memcpy(e.data() + 64, forceName, std::strlen(forceName));
        }
        return e;
    };
    QByteArray out;
    out += mk(s.dir, 0x8427, quint32(s.files.size() + 2), nullptr);
    out += mk(s.dir, 0x8427, 0, ".");
    out += mk(s.dir, 0x8427, 0, "..");
    for (const Ps2Entry &f : s.files) {
        const QByteArray data = readFile(f);
        out += mk(f, f.mode, quint32(data.size()), nullptr);
        out += data;
        out += QByteArray((1024 - data.size() % 1024) % 1024, '\0');
    }
    return out;
}
