#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QVector>

// EXPERIMENTAL, read-only support for PS2 memory card images
// (8 MB raw, or 8 MB with ECC spare bytes as written by PCSX2: 8,650,752 bytes).

struct Ps2Entry {
    QByteArray raw;                       // the 512-byte directory entry
    QString name;
    quint16 mode = 0;
    quint32 length = 0, cluster = 0;
    QDateTime created, modified;
    bool exists() const { return mode & 0x8000; }
    bool isDir() const { return mode & 0x20; }
    bool isFile() const { return mode & 0x10; }
};

struct Ps2Save {
    Ps2Entry dir;
    QString title, region;
    QVector<Ps2Entry> files;
    quint64 bytes = 0;
};

class Ps2Card {
public:
    static bool looksLikePs2(const QByteArray &head);
    bool load(const QString &path, QString *error);

    const QVector<Ps2Save> &saves() const { return m_saves; }
    QByteArray readFile(const Ps2Entry &e) const;
    QByteArray exportPsu(const Ps2Save &s) const;
    quint32 freeKB() const { return m_freeClusters * m_clusterSize / 1024; }
    quint32 totalKB() const { return m_allocEnd * m_clusterSize / 1024; }

private:
    QByteArray cluster(quint32 absolute) const;
    quint32 fatEntry(quint32 rel) const;
    QByteArray readChain(quint32 rel, qint64 limitBytes) const;
    QVector<Ps2Entry> listDir(quint32 rel, quint32 count) const;
    static Ps2Entry parseEntry(QByteArray raw);

    QByteArray m_data;                    // page data only (ECC stripped)
    quint32 m_clusterSize = 1024, m_totalClusters = 0, m_allocOffset = 0, m_allocEnd = 0,
            m_root = 0, m_freeClusters = 0;
    quint32 m_ifc[32] = {};
    QVector<Ps2Save> m_saves;
};
