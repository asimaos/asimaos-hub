#include "usbwriter.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QEventLoop>
#include <QFile>
#include <QLocale>
#include <QThread>

#include <functional>
#include <memory>

#ifdef Q_OS_WIN
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopeGuard>
#include <QTimer>

#include <windows.h>
#include <shellapi.h>
#include <winioctl.h>

#include <string>
#include <vector>
#else
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

using InterfaceMap = QMap<QString, QVariantMap>;
using ObjectMap = QMap<QDBusObjectPath, InterfaceMap>;
Q_DECLARE_METATYPE(InterfaceMap)
Q_DECLARE_METATYPE(ObjectMap)
#endif

namespace {

constexpr qint64 kChunk = 4 * 1024 * 1024;

QString sizeText(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 0, QLocale::DataSizeSIFormat);
}

QString tr(const char *text)
{
    return QCoreApplication::translate("UsbWriter", text);
}

// ── The stick being written: written, flushed, then read back from the stick itself ────────────

struct Target {
    virtual ~Target() = default;
    virtual bool write(const char *data, qint64 size) = 0;
    virtual bool flush() = 0;
    virtual bool rewind() = 0;                       // read from the start, from the stick, not a cache
    virtual qint64 read(char *data, qint64 size) = 0;
};

// A plain file standing in for the stick (the tests).
struct FileTarget : Target {
    QFile file;
    explicit FileTarget(const QString &path) : file(path) {}
    bool open() { return file.open(QIODevice::ReadWrite | QIODevice::Truncate); }
    bool write(const char *data, qint64 size) override { return file.write(data, size) == size; }
    bool flush() override { return file.flush(); }
    bool rewind() override { return file.seek(0); }
    qint64 read(char *data, qint64 size) override { return file.read(data, size); }
};

using Report = std::function<void(const QString &state, double progress, const QString &message)>;

const char *kReady = QT_TRANSLATE_NOOP("UsbWriter", "Ready. Start the PC from the stick: switch it on, press its boot-menu key (often F12, F11, F8 or Esc) and choose the stick.");
const char *kStopped = QT_TRANSLATE_NOOP("UsbWriter", "Stopped. The stick is incomplete: write it again before using it.");

// Write the ISO, flush it to the stick, then read the stick back and compare. 0 when it holds the
// ISO; `report` gets the progress and the end.
int writeImage(Target &target, const QString &isoFile, const QString &sha256, const Report &report,
               const std::function<bool()> &cancelled)
{
    const auto fail = [&](const char *message) {
        report(QStringLiteral("error"), 0, tr(message));
        return 1;
    };
    QFile iso(isoFile);
    if (!iso.open(QIODevice::ReadOnly))
        return fail(QT_TRANSLATE_NOOP("UsbWriter", "The downloaded ISO can't be read."));
    const qint64 total = iso.size();
    QCryptographicHash written(QCryptographicHash::Sha256);
    qint64 done = 0;
    while (!iso.atEnd()) {
        if (cancelled())
            return fail(kStopped);
        const QByteArray chunk = iso.read(kChunk);
        if (chunk.isEmpty())
            return fail(QT_TRANSLATE_NOOP("UsbWriter", "The downloaded ISO can't be read."));
        if (!target.write(chunk.constData(), chunk.size()))
            return fail(QT_TRANSLATE_NOOP("UsbWriter", "Writing stopped: the stick may be full, faulty or unplugged."));
        written.addData(chunk);
        done += chunk.size();
        report(QStringLiteral("writing"), double(done) / total, tr(QT_TRANSLATE_NOOP("UsbWriter", "Writing Asima OS to the stick…")));
    }
    if (!target.flush())
        return fail(QT_TRANSLATE_NOOP("UsbWriter", "Writing stopped: the stick may be full, faulty or unplugged."));
    if (QString::fromLatin1(written.result().toHex()).compare(sha256, Qt::CaseInsensitive) != 0)
        return fail(QT_TRANSLATE_NOOP("UsbWriter", "The ISO in Downloads has changed since it was checked. Download it again."));

    if (!target.rewind())
        return fail(QT_TRANSLATE_NOOP("UsbWriter", "The stick can't be read back."));
    QCryptographicHash readBack(QCryptographicHash::Sha256);
    QByteArray buffer(kChunk, Qt::Uninitialized);
    for (qint64 left = total; left > 0;) {
        if (cancelled())
            return fail(kStopped);
        const qint64 n = target.read(buffer.data(), qMin(left, kChunk));
        if (n <= 0)
            return fail(QT_TRANSLATE_NOOP("UsbWriter", "The stick can't be read back."));
        readBack.addData(QByteArrayView(buffer.constData(), qMin(n, left)));
        left -= qMin(n, left);
        report(QStringLiteral("verifying"), double(total - left) / total, tr(QT_TRANSLATE_NOOP("UsbWriter", "Checking what is on the stick…")));
    }
    if (QString::fromLatin1(readBack.result().toHex()).compare(sha256, Qt::CaseInsensitive) != 0)
        return fail(QT_TRANSLATE_NOOP("UsbWriter", "The stick doesn't hold what was written: it may be faulty. Try another stick."));
    report(QStringLiteral("done"), 1.0, tr(kReady));
    return 0;
}

#ifdef Q_OS_WIN

// ── Windows: physical drives, read through their own descriptors (no administrator needed) ──────

struct Disk {
    int number = -1;
    qint64 size = 0;
    QString name;
    QString identity;       // vendor, product and serial: another disk under the same number differs
};

std::wstring drivePath(int number)
{
    return L"\\\\.\\PhysicalDrive" + std::to_wstring(number);
}

// The disk numbers of the volume Windows runs from: never offered, never written.
QList<int> systemDisks()
{
    QList<int> out;
    wchar_t dir[MAX_PATH] = {};
    if (!GetWindowsDirectoryW(dir, MAX_PATH))
        return out;
    const std::wstring volume = std::wstring(L"\\\\.\\") + dir[0] + L":";
    HANDLE h = CreateFileW(volume.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return out;
    std::vector<BYTE> buffer(sizeof(VOLUME_DISK_EXTENTS) + 16 * sizeof(DISK_EXTENT));
    DWORD got = 0;
    if (DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, buffer.data(), DWORD(buffer.size()), &got, nullptr)) {
        const auto *extents = reinterpret_cast<const VOLUME_DISK_EXTENTS *>(buffer.data());
        for (DWORD i = 0; i < extents->NumberOfDiskExtents; ++i)
            out << int(extents->Extents[i].DiskNumber);
    }
    CloseHandle(h);
    return out;
}

// One drive, when it is a USB or removable disk with media: its size, name and identity.
bool readDisk(int number, Disk *disk)
{
    HANDLE h = CreateFileW(drivePath(number).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    STORAGE_PROPERTY_QUERY query = {StorageDeviceProperty, PropertyStandardQuery, {0}};
    std::vector<BYTE> buffer(4096);
    DWORD got = 0;
    bool ok = false;
    if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof query, buffer.data(), DWORD(buffer.size()), &got, nullptr)) {
        const auto *desc = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR *>(buffer.data());
        const auto field = [&](DWORD offset) {
            return offset && offset < got ? QString::fromLatin1(reinterpret_cast<const char *>(buffer.data()) + offset).trimmed() : QString();
        };
        const bool usb = desc->BusType == BusTypeUsb || desc->BusType == BusTypeSd || desc->BusType == BusTypeMmc;
        DISK_GEOMETRY_EX geo = {};
        DWORD g = 0;
        if ((usb || desc->RemovableMedia)
            && DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, &geo, sizeof geo, &g, nullptr)
            && geo.DiskSize.QuadPart > 0) {
            disk->number = number;
            disk->size = geo.DiskSize.QuadPart;
            disk->name = (field(desc->VendorIdOffset) + QLatin1Char(' ') + field(desc->ProductIdOffset)).simplified();
            disk->identity = disk->name + QLatin1Char('|') + field(desc->SerialNumberOffset) + QLatin1Char('|') + QString::number(disk->size);
            ok = true;
        }
    }
    CloseHandle(h);
    return ok;
}

QList<Disk> usbDisks()
{
    QList<Disk> out;
    const QList<int> system = systemDisks();
    for (int n = 0; n < 32; ++n) {
        Disk d;
        if (!system.contains(n) && readDisk(n, &d))
            out << d;
    }
    return out;
}

// The stick's volumes, locked and dismounted while it is written (held until the end: Windows
// mounts nothing on a disk being written). False when one can't be locked: something uses it.
bool lockVolumes(int number, std::vector<HANDLE> *held)
{
    wchar_t name[MAX_PATH] = {};
    HANDLE find = FindFirstVolumeW(name, MAX_PATH);
    if (find == INVALID_HANDLE_VALUE)
        return true;
    bool ok = true;
    do {
        std::wstring path(name);
        if (!path.empty() && path.back() == L'\\')
            path.pop_back();    // the volume itself, not its root folder
        HANDLE v = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (v == INVALID_HANDLE_VALUE)
            continue;
        std::vector<BYTE> buffer(sizeof(VOLUME_DISK_EXTENTS) + 16 * sizeof(DISK_EXTENT));
        DWORD got = 0;
        bool onStick = false;
        if (DeviceIoControl(v, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, buffer.data(), DWORD(buffer.size()), &got, nullptr)) {
            const auto *extents = reinterpret_cast<const VOLUME_DISK_EXTENTS *>(buffer.data());
            for (DWORD i = 0; i < extents->NumberOfDiskExtents; ++i)
                onStick = onStick || int(extents->Extents[i].DiskNumber) == number;
        }
        if (!onStick) {
            CloseHandle(v);
            continue;
        }
        DWORD r = 0;
        if (!DeviceIoControl(v, FSCTL_LOCK_VOLUME, nullptr, 0, nullptr, 0, &r, nullptr)
            || !DeviceIoControl(v, FSCTL_DISMOUNT_VOLUME, nullptr, 0, nullptr, 0, &r, nullptr)) {
            ok = false;
            CloseHandle(v);
            continue;
        }
        held->push_back(v);
    } while (FindNextVolumeW(find, name, MAX_PATH));
    FindVolumeClose(find);
    return ok;
}

// The stick itself: written through Windows' cache with write-through, read back past it (unbuffered
// reads need sector-aligned memory and lengths).
struct DiskTarget : Target {
    int number;
    HANDLE out = INVALID_HANDLE_VALUE;
    HANDLE in = INVALID_HANDLE_VALUE;
    char *aligned = nullptr;
    qint64 position = 0;
    explicit DiskTarget(int n) : number(n) {}
    ~DiskTarget() override
    {
        if (out != INVALID_HANDLE_VALUE)
            CloseHandle(out);
        if (in != INVALID_HANDLE_VALUE)
            CloseHandle(in);
        if (aligned)
            VirtualFree(aligned, 0, MEM_RELEASE);
    }
    bool open()
    {
        out = CreateFileW(drivePath(number).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                          OPEN_EXISTING, FILE_FLAG_WRITE_THROUGH, nullptr);
        return out != INVALID_HANDLE_VALUE;
    }
    bool write(const char *data, qint64 size) override
    {
        for (qint64 off = 0; off < size;) {
            DWORD n = 0;
            if (!WriteFile(out, data + off, DWORD(qMin<qint64>(size - off, 1 << 30)), &n, nullptr) || n == 0)
                return false;
            off += n;
        }
        return true;
    }
    bool flush() override { return FlushFileBuffers(out); }
    bool rewind() override
    {
        in = CreateFileW(drivePath(number).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                         FILE_FLAG_NO_BUFFERING, nullptr);
        aligned = static_cast<char *>(VirtualAlloc(nullptr, kChunk, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        position = 0;
        return in != INVALID_HANDLE_VALUE && aligned;
    }
    qint64 read(char *data, qint64 size) override
    {
        // Whole sectors (4 KiB covers 512-byte and 4K sticks); the caller uses only what it asked for.
        const DWORD want = DWORD((size + 4095) / 4096 * 4096);
        DWORD n = 0;
        if (!ReadFile(in, aligned, qMin<DWORD>(want, DWORD(kChunk)), &n, nullptr) || n == 0)
            return -1;
        memcpy(data, aligned, size_t(qMin<qint64>(n, size)));
        position += n;
        return qMin<qint64>(n, size);
    }
};

QString statusText(const QString &state, double progress, const QString &message)
{
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"state", state}, {"progress", progress}, {"message", message}})
                                 .toJson(QJsonDocument::Compact));
}

#else

// ── Linux: UDisks ───────────────────────────────────────────────────────────────────────────────

const QString kUDisks = QStringLiteral("org.freedesktop.UDisks2");
const QString kBlock = QStringLiteral("org.freedesktop.UDisks2.Block");
const QString kDrive = QStringLiteral("org.freedesktop.UDisks2.Drive");
const QString kPartition = QStringLiteral("org.freedesktop.UDisks2.Partition");
const QString kFilesystem = QStringLiteral("org.freedesktop.UDisks2.Filesystem");

ObjectMap managedObjects()
{
    qDBusRegisterMetaType<InterfaceMap>();
    qDBusRegisterMetaType<ObjectMap>();
    const QDBusMessage call = QDBusMessage::createMethodCall(kUDisks, QStringLiteral("/org/freedesktop/UDisks2"),
                                                             QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                                             QStringLiteral("GetManagedObjects"));
    const QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 10000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};
    return qdbus_cast<ObjectMap>(reply.arguments().first());
}

QString drivePathOf(const InterfaceMap &object)
{
    return object.value(kBlock).value(QStringLiteral("Drive")).value<QDBusObjectPath>().path();
}

bool mounted(const InterfaceMap &object)
{
    // MountPoints is an array of byte strings: mounted when it has one.
    QDBusArgument points = object.value(kFilesystem).value(QStringLiteral("MountPoints")).value<QDBusArgument>();
    if (points.currentType() != QDBusArgument::ArrayType)
        return false;
    bool any = false;
    points.beginArray();
    while (!points.atEnd()) {
        QByteArray point;
        points >> point;
        any = any || !point.isEmpty();
    }
    points.endArray();
    return any;
}

// Whole disks only (not their partitions), and only USB or removable drives with media that can be
// written; never one UDisks counts as part of the system. `drive` names the physical drive (its
// model and serial number), so a different disk under the same device name is told apart.
QVariantList usbDrives(const ObjectMap &objects)
{
    QVariantList list;
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const InterfaceMap &o = it.value();
        if (!o.contains(kBlock) || o.contains(kPartition))
            continue;
        const QVariantMap block = o.value(kBlock);
        const QString drivePath = drivePathOf(o);
        const QVariantMap drive = objects.value(QDBusObjectPath(drivePath)).value(kDrive);
        const bool usb = drive.value(QStringLiteral("ConnectionBus")).toString() == QLatin1String("usb");
        const bool removable = drive.value(QStringLiteral("Removable")).toBool() || drive.value(QStringLiteral("MediaRemovable")).toBool();
        const qint64 size = block.value(QStringLiteral("Size")).toLongLong();
        if (drive.isEmpty() || !(usb || removable) || size <= 0 || block.value(QStringLiteral("HintSystem")).toBool()
            || block.value(QStringLiteral("ReadOnly")).toBool())
            continue;
        const QString name = (drive.value(QStringLiteral("Vendor")).toString() + QLatin1Char(' ')
                              + drive.value(QStringLiteral("Model")).toString()).trimmed();
        const QString device = QString::fromLocal8Bit(block.value(QStringLiteral("Device")).toByteArray()).remove(QChar(0));
        list.append(QVariantMap{{"id", it.key().path()},
                                {"drive", drivePath},
                                {"name", name.isEmpty() ? tr(QT_TRANSLATE_NOOP("UsbWriter", "USB stick")) : name},
                                {"detail", device + QStringLiteral(" · ") + sizeText(size)},
                                {"size", double(size)}});
    }
    return list;
}

// The stick as UDisks opened it: written, flushed, then read back past the page cache.
struct FdTarget : Target {
    int fd;
    explicit FdTarget(int f) : fd(f) {}
    ~FdTarget() override { ::close(fd); }
    bool write(const char *data, qint64 size) override
    {
        for (qint64 off = 0; off < size;) {
            const ssize_t n = ::write(fd, data + off, size_t(size - off));
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
                return false;
            off += n;
        }
        return true;
    }
    bool flush() override { return ::fsync(fd) == 0; }
    bool rewind() override
    {
        ::posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
        return ::lseek(fd, 0, SEEK_SET) == 0;
    }
    qint64 read(char *data, qint64 size) override
    {
        for (;;) {
            const ssize_t n = ::read(fd, data, size_t(size));
            if (n < 0 && errno == EINTR)
                continue;
            return n;
        }
    }
};

#endif

} // namespace

UsbWriter::UsbWriter(bool demo, QObject *parent)
    : QObject(parent)
    , m_demo(demo)
    , m_testTarget(qEnvironmentVariable("ASIMAOS_HUB_TEST_TARGET"))
{
    refreshDrives();
}

UsbWriter::~UsbWriter()
{
    if (m_thread) {
        m_cancel = true;
        m_thread->wait();
    }
#ifdef Q_OS_WIN
    if (m_child)
        CloseHandle(static_cast<HANDLE>(m_child));
#endif
}

void UsbWriter::refreshDrives()
{
    m_drives.clear();
    if (m_demo) {
        m_drives = {QVariantMap{{"id", "demo-1"}, {"name", "SanDisk Cruzer Blade"}, {"detail", "/dev/sdb · 4 GB"}, {"size", 4e9}},
                    QVariantMap{{"id", "demo-2"}, {"name", "Kingston DataTraveler"}, {"detail", "/dev/sdc · 64 GB"}, {"size", 64e9}}};
    } else if (!m_testTarget.isEmpty()) {
        m_drives = {QVariantMap{{"id", "test"}, {"name", ::tr(QT_TRANSLATE_NOOP("UsbWriter", "Test target (a file)"))}, {"detail", m_testTarget}, {"size", 64e9}}};
    } else {
#ifdef Q_OS_WIN
        for (const Disk &d : usbDisks())
            m_drives.append(QVariantMap{{"id", QString::number(d.number)},
                                        {"drive", d.identity},
                                        {"name", d.name.isEmpty() ? ::tr(QT_TRANSLATE_NOOP("UsbWriter", "USB stick")) : d.name},
                                        {"detail", ::tr(QT_TRANSLATE_NOOP("UsbWriter", "Disk %1")).arg(d.number) + QStringLiteral(" · ") + sizeText(d.size)},
                                        {"size", double(d.size)}});
#else
        m_drives = usbDrives(managedObjects());
#endif
    }
    emit drivesChanged();
}

void UsbWriter::setState(const QString &state, double progress, const QString &message)
{
    m_state = state;
    m_progress = progress;
    m_message = message;
    emit stateChanged();
}

#ifndef Q_OS_WIN
// The stick, opened for writing through UDisks after its partitions are unmounted (UDisks asks for
// the administrator's password). It must still be the stick that was listed: a stick pulled out
// and another disk plugged in under its name is never written.
int UsbWriter::openTarget(const QString &driveId, QString *error)
{
    const ObjectMap objects = managedObjects();
    QVariantMap listed;
    for (const QVariant &v : std::as_const(m_drives))
        if (v.toMap().value(QStringLiteral("id")).toString() == driveId)
            listed = v.toMap();
    bool same = false;
    for (const QVariant &v : usbDrives(objects)) {
        const QVariantMap now = v.toMap();
        same = same || (!listed.isEmpty() && now.value(QStringLiteral("id")) == listed.value(QStringLiteral("id"))
                        && now.value(QStringLiteral("drive")) == listed.value(QStringLiteral("drive"))
                        && now.value(QStringLiteral("size")) == listed.value(QStringLiteral("size")));
    }
    if (!same) {
        *error = ::tr(QT_TRANSLATE_NOOP("UsbWriter", "The stick is gone or has changed. Press \"Look again\" and choose it again."));
        return -1;
    }
    const QString drive = listed.value(QStringLiteral("drive")).toString();
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        if (drivePathOf(it.value()) != drive || !mounted(it.value()))
            continue;
        QDBusMessage unmount = QDBusMessage::createMethodCall(kUDisks, it.key().path(), kFilesystem, QStringLiteral("Unmount"));
        unmount << QVariantMap();
        if (QDBusConnection::systemBus().call(unmount, QDBus::BlockWithGui, 120000).type() != QDBusMessage::ReplyMessage) {
            *error = ::tr(QT_TRANSLATE_NOOP("UsbWriter", "The stick is in use. Close the files and apps that use it, then try again."));
            return -1;
        }
    }
    QDBusMessage open = QDBusMessage::createMethodCall(kUDisks, driveId, kBlock, QStringLiteral("OpenDevice"));
    open << QStringLiteral("rw") << QVariantMap{{QStringLiteral("flags"), int(O_EXCL | O_CLOEXEC)}};
    const QDBusMessage reply = QDBusConnection::systemBus().call(open, QDBus::BlockWithGui, 300000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        // Refused or cancelled at the password, or busy (something still holds the stick).
        *error = reply.errorName().startsWith(QLatin1String("org.freedesktop.UDisks2.Error.NotAuthorized"))
            ? ::tr(QT_TRANSLATE_NOOP("UsbWriter", "Writing to the stick needs the administrator's password."))
            : ::tr(QT_TRANSLATE_NOOP("UsbWriter", "The stick is in use. Close the files and apps that use it, then try again."));
        return -1;
    }
    const int fd = ::dup(reply.arguments().first().value<QDBusUnixFileDescriptor>().fileDescriptor());
    if (fd < 0)
        *error = ::tr(QT_TRANSLATE_NOOP("UsbWriter", "The stick can't be opened."));
    return fd;
}
#endif

void UsbWriter::write(const QString &driveId, const QString &isoFile, const QString &sha256)
{
    if (m_thread || m_state == QLatin1String("writing") || m_state == QLatin1String("verifying"))
        return;
    if (m_demo) {
        setDemoState(QStringLiteral("writing"));
        return;
    }
    if (!QFile::exists(isoFile) || sha256.size() != 64) {
        setState(QStringLiteral("error"), 0, ::tr(QT_TRANSLATE_NOOP("UsbWriter", "Download Asima OS first: only a checked download is written.")));
        return;
    }
    std::shared_ptr<Target> target;
    if (!m_testTarget.isEmpty()) {
        auto file = std::make_shared<FileTarget>(m_testTarget);
        if (!file->open()) {
            setState(QStringLiteral("error"), 0, ::tr(QT_TRANSLATE_NOOP("UsbWriter", "The test target can't be opened.")));
            return;
        }
        target = file;
    } else {
#ifdef Q_OS_WIN
        startElevated(driveId, isoFile, sha256);
        return;
#else
        QString error;
        const int fd = openTarget(driveId, &error);
        if (fd < 0) {
            setState(QStringLiteral("error"), 0, error);
            return;
        }
        target = std::make_shared<FdTarget>(fd);
#endif
    }
    m_cancel = false;
    m_target = driveId;
    setState(QStringLiteral("writing"), 0, ::tr(QT_TRANSLATE_NOOP("UsbWriter", "Writing Asima OS to the stick…")));
    m_thread = QThread::create([this, target, isoFile, sha256] {
        const Report report = [this](const QString &state, double progress, const QString &message) {
            QMetaObject::invokeMethod(this, [=, this] { setState(state, progress, message); }, Qt::QueuedConnection);
        };
        writeImage(*target, isoFile, sha256, report, [this] { return bool(m_cancel); });
    });
    connect(m_thread, &QThread::finished, this, [this] {
        m_thread->deleteLater();
        m_thread = nullptr;
    });
    m_thread->start();
}

void UsbWriter::cancel()
{
    m_cancel = true;
#ifdef Q_OS_WIN
    // The administrator's copy stops when this file appears.
    if (!m_statusFile.isEmpty()) {
        QFile stop(m_statusFile + QStringLiteral(".stop"));
        if (stop.open(QIODevice::WriteOnly))
            stop.close();
    }
#endif
}

#ifdef Q_OS_WIN

// Windows writes a whole disk only for an administrator: a second copy of Asima Hub does it, started
// through the administrator prompt, and this one follows its status file.
void UsbWriter::startElevated(const QString &driveId, const QString &isoFile, const QString &sha256)
{
    QVariantMap listed;
    for (const QVariant &v : std::as_const(m_drives))
        if (v.toMap().value(QStringLiteral("id")).toString() == driveId)
            listed = v.toMap();
    if (listed.isEmpty()) {
        setState(QStringLiteral("error"), 0, ::tr(QT_TRANSLATE_NOOP("UsbWriter", "The stick is gone or has changed. Press \"Look again\" and choose it again.")));
        return;
    }
    m_statusFile = QDir::temp().filePath(QStringLiteral("asimaos-hub-write-%1.json").arg(QCoreApplication::applicationPid()));
    QFile::remove(m_statusFile);
    QFile::remove(m_statusFile + QStringLiteral(".stop"));
    const auto quote = [](const QString &s) { return QLatin1Char('"') + QDir::toNativeSeparators(s) + QLatin1Char('"'); };
    const QString params = QStringList{QStringLiteral("--write-elevated"), driveId, quote(isoFile), sha256,
                                       QString::number(qint64(listed.value(QStringLiteral("size")).toDouble())),
                                       quote(listed.value(QStringLiteral("drive")).toString()), quote(m_statusFile)}
                               .join(QLatin1Char(' '));
    const std::wstring exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    const std::wstring args = params.toStdWString();
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.lpVerb = L"runas";
    info.lpFile = exe.c_str();
    info.lpParameters = args.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || !info.hProcess) {
        setState(QStringLiteral("error"), 0,
                 GetLastError() == ERROR_CANCELLED ? ::tr(QT_TRANSLATE_NOOP("UsbWriter", "Writing to the stick needs an administrator's approval."))
                                                   : ::tr(QT_TRANSLATE_NOOP("UsbWriter", "The stick can't be opened.")));
        return;
    }
    m_child = info.hProcess;
    m_cancel = false;
    m_target = driveId;
    setState(QStringLiteral("writing"), 0, ::tr(QT_TRANSLATE_NOOP("UsbWriter", "Writing Asima OS to the stick…")));
    if (!m_poll) {
        m_poll = new QTimer(this);
        m_poll->setInterval(400);
        connect(m_poll, &QTimer::timeout, this, &UsbWriter::pollElevated);
    }
    m_poll->start();
}

void UsbWriter::pollElevated()
{
    QFile f(m_statusFile);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject s = QJsonDocument::fromJson(f.readAll()).object();
        if (!s.isEmpty())
            setState(s.value("state").toString(), s.value("progress").toDouble(), s.value("message").toString());
    }
    if (!m_child || WaitForSingleObject(static_cast<HANDLE>(m_child), 0) != WAIT_OBJECT_0)
        return;
    // The administrator's copy has ended: its last word stands; without one, it stopped short.
    CloseHandle(static_cast<HANDLE>(m_child));
    m_child = nullptr;
    m_poll->stop();
    if (m_state != QLatin1String("done") && m_state != QLatin1String("error"))
        setState(QStringLiteral("error"), 0, ::tr(kStopped));
    QFile::remove(m_statusFile);
    QFile::remove(m_statusFile + QStringLiteral(".stop"));
}

int UsbWriter::elevatedWrite(const QStringList &args)
{
    // DISK ISO SHA256 SIZE IDENTITY STATUSFILE
    if (args.size() != 6)
        return 2;
    const int number = args.at(0).toInt();
    const QString iso = args.at(1), sha = args.at(2), identity = args.at(4), statusFile = args.at(5);
    const qint64 size = args.at(3).toLongLong();
    const Report report = [&](const QString &state, double progress, const QString &message) {
        QSaveFile f(statusFile);   // whole or not at all: the other copy never reads half a status
        if (f.open(QIODevice::WriteOnly)) {
            f.write(statusText(state, progress, message).toUtf8());
            f.commit();
        }
    };
    const auto refuse = [&](const char *message) {
        report(QStringLiteral("error"), 0, ::tr(message));
        return 1;
    };
    // Still the stick that was listed: a USB or removable disk, not Windows' own, the same identity.
    Disk now;
    if (systemDisks().contains(number) || !readDisk(number, &now) || now.identity != identity || now.size != size)
        return refuse(QT_TRANSLATE_NOOP("UsbWriter", "The stick is gone or has changed. Press \"Look again\" and choose it again."));
    std::vector<HANDLE> held;
    const auto release = qScopeGuard([&] {
        for (HANDLE v : held)
            CloseHandle(v);
    });
    if (!lockVolumes(number, &held))
        return refuse(QT_TRANSLATE_NOOP("UsbWriter", "The stick is in use. Close the files and apps that use it, then try again."));
    DiskTarget target(number);
    if (!target.open())
        return refuse(QT_TRANSLATE_NOOP("UsbWriter", "The stick can't be opened."));
    return writeImage(target, iso, sha, report, [&] { return QFile::exists(statusFile + QStringLiteral(".stop")); });
}

#endif

void UsbWriter::setDemoState(const QString &state)
{
    m_target = QStringLiteral("demo-2");
    if (state == QLatin1String("writing"))
        setState(QStringLiteral("writing"), 0.37, ::tr(QT_TRANSLATE_NOOP("UsbWriter", "Writing Asima OS to the stick…")));
    else if (state == QLatin1String("written"))
        setState(QStringLiteral("done"), 1.0, ::tr(kReady));
}

int UsbWriter::writeAndWait(const QString &driveId, const QString &isoFile, const QString &sha256)
{
    const auto ended = [this] { return m_state == QLatin1String("done") || m_state == QLatin1String("error"); };
    QEventLoop loop;
    connect(this, &UsbWriter::stateChanged, &loop, [&] {
        if (ended())
            loop.quit();
    });
    write(driveId, isoFile, sha256);
    if (!ended())
        loop.exec();
    while (m_thread)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    return m_state == QLatin1String("done") ? 0 : 1;
}
