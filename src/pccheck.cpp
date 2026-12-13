#include "pccheck.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSysInfo>

#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <winioctl.h>
#include <string>
#endif

namespace {

#ifndef Q_OS_WIN
QString root(const QString &path)
{
    return qEnvironmentVariable("ASIMAOS_HUB_TEST_SYSROOT") + path;
}

QByteArray readAll(const QString &path)
{
    QFile f(root(path));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QString readLine(const QString &path)
{
    return QString::fromLatin1(readAll(path)).trimmed();
}
#endif

QVariantMap item(const QString &id, const QString &title, const QString &value, const QString &tone,
                 const QString &detail, bool blocks = false)
{
    return {{"id", id}, {"title", title}, {"value", value}, {"tone", tone}, {"detail", detail}, {"blocks", blocks}};
}

// Disks in the makers' units (1 TB = 10^12 bytes), memory in the usual ones (16 GB = 16 × 2^30).
QString gb(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 0, QLocale::DataSizeSIFormat);
}

QString ram(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 0, QLocale::DataSizeTraditionalFormat);
}

QVariantMap architecture()
{
    const QString arch = qEnvironmentVariable("ASIMAOS_HUB_TEST_ARCH", QSysInfo::currentCpuArchitecture());
    if (arch == QLatin1String("x86_64"))
        return item("arch", QCoreApplication::translate("PcCheck", "Processor"), QCoreApplication::translate("PcCheck", "64-bit"), "ok", QCoreApplication::translate("PcCheck", "Asima OS runs on it."));
    return item("arch", QCoreApplication::translate("PcCheck", "Processor"), arch, "error",
                QCoreApplication::translate("PcCheck", "Asima OS runs only on 64-bit PCs with an Intel or AMD processor (x86_64)."), true);
}

// ── The facts, read the way each system allows ───────────────────────────────────────────────────

enum class Known { No, Yes, Unknown };

struct Gpu {
    QString vendor;     // PCI vendor, "0x10de"
    int device = 0;     // PCI device
};

#ifdef Q_OS_WIN

// UEFI or legacy BIOS: what Windows itself started from.
Known uefiStart()
{
    FIRMWARE_TYPE type = FirmwareTypeUnknown;
    if (!GetFirmwareType(&type) || type == FirmwareTypeUnknown)
        return Known::Unknown;
    return type == FirmwareTypeUefi ? Known::Yes : Known::No;
}

// Windows notes Secure Boot's state in the registry, readable without administrator rights.
Known secureBootOn()
{
    HKEY key;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State", 0, KEY_READ, &key) != ERROR_SUCCESS)
        return Known::Unknown;
    DWORD value = 0, size = sizeof value, type = 0;
    const LONG rc = RegQueryValueExW(key, L"UEFISecureBootEnabled", nullptr, &type, reinterpret_cast<BYTE *>(&value), &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || type != REG_DWORD)
        return Known::Unknown;
    return value ? Known::Yes : Known::No;
}

// The TPM Base Services (tbs.dll, loaded when asked) say which version the chip is.
bool tpm2()
{
    struct DeviceInfo {
        UINT32 structVersion, tpmVersion, tpmInterfaceType, tpmImpRevision;
    } info = {};
    using GetDeviceInfo = UINT32(WINAPI *)(UINT32, void *);
    HMODULE tbs = LoadLibraryW(L"tbs.dll");
    if (!tbs)
        return false;
    const auto get = reinterpret_cast<GetDeviceInfo>(reinterpret_cast<void *>(GetProcAddress(tbs, "Tbsi_GetDeviceInfo")));
    const bool ok = get && get(sizeof info, &info) == 0 && info.tpmVersion == 2;   // TBS_SUCCESS, TPM_VERSION_20
    FreeLibrary(tbs);
    return ok;
}

qint64 memoryBytes()
{
    MEMORYSTATUSEX m = {};
    m.dwLength = sizeof m;
    return GlobalMemoryStatusEx(&m) ? qint64(m.ullTotalPhys) : 0;
}

// The biggest fixed disk: physical drives that aren't USB, SD cards or removable. Opened with no
// access rights at all, which these two questions need, so no administrator rights are asked for.
qint64 biggestDisk()
{
    qint64 best = 0;
    for (int n = 0; n < 32; ++n) {
        const std::wstring path = L"\\\\.\\PhysicalDrive" + std::to_wstring(n);
        HANDLE h = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        STORAGE_PROPERTY_QUERY query = {StorageDeviceProperty, PropertyStandardQuery, {0}};
        BYTE buffer[1024] = {};
        DWORD got = 0;
        bool fixed = true;
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof query, buffer, sizeof buffer, &got, nullptr)) {
            const auto *desc = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR *>(buffer);
            fixed = !desc->RemovableMedia && desc->BusType != BusTypeUsb && desc->BusType != BusTypeSd
                    && desc->BusType != BusTypeMmc && desc->BusType != BusTypeVirtual && desc->BusType != BusTypeFileBackedVirtual;
        }
        DISK_GEOMETRY_EX geo = {};
        if (fixed && DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, &geo, sizeof geo, &got, nullptr))
            best = qMax(best, qint64(geo.DiskSize.QuadPart));
        CloseHandle(h);
    }
    return best;
}

// The display adapters' PCI IDs, from their device IDs ("PCI\VEN_10DE&DEV_2684&…").
QList<Gpu> gpus()
{
    QList<Gpu> out;
    static const QRegularExpression rx(QStringLiteral("VEN_([0-9A-Fa-f]{4})&DEV_([0-9A-Fa-f]{4})"));
    DISPLAY_DEVICEW dev = {};
    dev.cb = sizeof dev;
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dev, 0); ++i, dev.cb = sizeof dev) {
        const QRegularExpressionMatch m = rx.match(QString::fromWCharArray(dev.DeviceID));
        if (!m.hasMatch())
            continue;
        Gpu g{QStringLiteral("0x") + m.captured(1).toLower(), m.captured(2).toInt(nullptr, 16)};
        if (std::none_of(out.begin(), out.end(), [&](const Gpu &o) { return o.vendor == g.vendor && o.device == g.device; }))
            out << g;
    }
    return out;
}

#else

Known uefiStart()
{
    if (QFileInfo::exists(root("/sys/firmware/efi")))
        return Known::Yes;
    // Legacy BIOS only when the firmware's tables can be read: a container shows an empty
    // /sys/firmware, and a sandbox none at all.
    if (QFileInfo::exists(root("/sys/firmware/acpi")) || QFileInfo::exists(root("/sys/firmware/dmi")))
        return Known::No;
    return Known::Unknown;
}

Known secureBootOn()
{
    // The firmware's SecureBoot variable (EFI global variable GUID): 4 bytes of attributes, then 1
    // when it is on.
    const QString var = QStringLiteral("/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c");
    if (!QFileInfo::exists(root(var)))
        return Known::Unknown;
    const QByteArray v = readAll(var);
    return v.size() >= 5 && v.at(4) == 1 ? Known::Yes : Known::No;
}

bool tpm2()
{
    // tpm_version_major needs Linux 5.6; the resource manager (tpmrm0) exists only for TPM 2.0.
    return readLine("/sys/class/tpm/tpm0/tpm_version_major") == QLatin1String("2") || QFileInfo::exists(root("/sys/class/tpmrm/tpmrm0"));
}

qint64 memoryBytes()
{
    const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("MemTotal:\\s+(\\d+) kB"))
                                          .match(QString::fromLatin1(readAll("/proc/meminfo")));
    return m.hasMatch() ? m.captured(1).toLongLong() * 1024 : 0;
}

qint64 biggestDisk()
{
    // The biggest fixed disk; USB sticks, card readers and virtual disks of the system don't count.
    static const QRegularExpression skip(QStringLiteral("^(loop|ram|zram|sr|fd|dm-|md|nbd)"));
    qint64 best = 0;
    for (const QString &name : QDir(root("/sys/block")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (skip.match(name).hasMatch() || readLine("/sys/block/" + name + "/removable") == QLatin1String("1"))
            continue;
        best = qMax(best, readLine("/sys/block/" + name + "/size").toLongLong() * 512);
    }
    return best;
}

QList<Gpu> gpus()
{
    QList<Gpu> out;
    const QString pci = QStringLiteral("/sys/bus/pci/devices");
    for (const QString &dev : QDir(root(pci)).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (readLine(pci + "/" + dev + "/class").startsWith(QLatin1String("0x03")))
            out << Gpu{readLine(pci + "/" + dev + "/vendor"), readLine(pci + "/" + dev + "/device").toInt(nullptr, 16)};
    return out;
}

#endif

// ── What the facts mean for Asima OS (the same on every system) ────────────────────────────────

QVariantMap startMode()
{
    switch (uefiStart()) {
    case Known::Yes:
        return item("uefi", QCoreApplication::translate("PcCheck", "Start mode"), QCoreApplication::translate("PcCheck", "UEFI"), "ok", QCoreApplication::translate("PcCheck", "Asima OS starts the modern way."));
    case Known::No:
        return item("uefi", QCoreApplication::translate("PcCheck", "Start mode"), QCoreApplication::translate("PcCheck", "Legacy BIOS"), "error",
                    QCoreApplication::translate("PcCheck", "Asima OS needs a UEFI start. Most PCs can switch: in the firmware settings, turn off "
                       "\"CSM\" or \"Legacy\" and choose \"UEFI\"."), true);
    case Known::Unknown:
        break;
    }
    return item("uefi", QCoreApplication::translate("PcCheck", "Start mode"), QCoreApplication::translate("PcCheck", "Can't be read here"), "info",
                QCoreApplication::translate("PcCheck", "Asima OS needs a UEFI start, which most PCs made since 2012 have. The installer checks it."));
}

QVariantMap secureBoot()
{
    switch (secureBootOn()) {
    case Known::Yes:
        return item("secureboot", QCoreApplication::translate("PcCheck", "Secure Boot"), QCoreApplication::translate("PcCheck", "On"), "ok",
                    QCoreApplication::translate("PcCheck", "You approve the Asima OS key once, on a blue screen; then only signed drivers load."));
    case Known::No:
        return item("secureboot", QCoreApplication::translate("PcCheck", "Secure Boot"), QCoreApplication::translate("PcCheck", "Off"), "info",
                    QCoreApplication::translate("PcCheck", "Asima OS starts as it is. Drivers are not locked down until Secure Boot is on."));
    case Known::Unknown:
        break;
    }
    return item("secureboot", QCoreApplication::translate("PcCheck", "Secure Boot"), QCoreApplication::translate("PcCheck", "Can't be read here"), "info",
                QCoreApplication::translate("PcCheck", "Either way Asima OS starts. With Secure Boot on, you approve the Asima OS key once, on a blue screen."));
}

QVariantMap tpm()
{
    if (tpm2())
        return item("tpm", QCoreApplication::translate("PcCheck", "Security chip"), QCoreApplication::translate("PcCheck", "TPM 2.0"), "ok",
                    QCoreApplication::translate("PcCheck", "The disk can unlock by itself at each start, once you switch that on."));
    return item("tpm", QCoreApplication::translate("PcCheck", "Security chip"), QCoreApplication::translate("PcCheck", "No TPM 2.0"), "info",
                QCoreApplication::translate("PcCheck", "Everything works; the disk asks for its passphrase at each start."));
}

QVariantMap memory()
{
    const qint64 bytes = memoryBytes();
    if (bytes <= 0)
        return item("memory", QCoreApplication::translate("PcCheck", "Memory"), QCoreApplication::translate("PcCheck", "Can't be read here"), "info", QCoreApplication::translate("PcCheck", "4 GB or more is recommended."));
    // What the system reports is what is left after the firmware and the graphics take their
    // share: a 4 GB PC shows about 3.3–3.9 GB.
    if (bytes >= qint64(3200) * 1024 * 1024)
        return item("memory", QCoreApplication::translate("PcCheck", "Memory"), ram(bytes), "ok", QCoreApplication::translate("PcCheck", "Enough for the desktop, apps and games."));
    return item("memory", QCoreApplication::translate("PcCheck", "Memory"), ram(bytes), "warn", QCoreApplication::translate("PcCheck", "Asima OS works, but slowly: 4 GB or more is recommended."));
}

QVariantMap disk()
{
    const qint64 best = biggestDisk();
    if (best <= 0)
        return item("disk", QCoreApplication::translate("PcCheck", "Disk"), QCoreApplication::translate("PcCheck", "Can't be read here"), "info",
                    QCoreApplication::translate("PcCheck", "Asima OS needs a disk of at least 48 GB. The installer checks it."));
    if (best >= qint64(48) * 1000 * 1000 * 1000)
        return item("disk", QCoreApplication::translate("PcCheck", "Disk"), gb(best), "ok",
                    QCoreApplication::translate("PcCheck", "Asima OS takes the whole disk you choose in the installer: back up first, or use a second disk."));
    return item("disk", QCoreApplication::translate("PcCheck", "Disk"), gb(best), "error",
                QCoreApplication::translate("PcCheck", "Asima OS needs a disk of at least 48 GB; a second, bigger disk works too."), true);
}

QVariantMap graphics()
{
    QStringList kinds;
    bool known = false;
    QString tone = QStringLiteral("ok");
    QString detail = QCoreApplication::translate("PcCheck", "The desktop and games run at full speed.");
    for (const Gpu &g : gpus()) {
        if (g.vendor == QLatin1String("0x10de")) {
            // GTX 16xx / RTX 20xx (Turing) and newer get NVIDIA's own driver.
            if (g.device >= 0x1e00) {
                kinds << QStringLiteral("NVIDIA");
            } else {
                kinds << QCoreApplication::translate("PcCheck", "Older NVIDIA");
                tone = QStringLiteral("warn");
                detail = QCoreApplication::translate("PcCheck", "Older NVIDIA cards (before GTX 16xx / RTX 20xx) run the desktop well, and games more slowly.");
            }
        } else if (g.vendor == QLatin1String("0x1002")) {
            kinds << QStringLiteral("AMD");
        } else if (g.vendor == QLatin1String("0x8086")) {
            kinds << QStringLiteral("Intel");
        } else {
            kinds << QCoreApplication::translate("PcCheck", "Other");
            continue;
        }
        known = true;
    }
    if (!kinds.isEmpty() && !known) {
        // A virtual machine's or an unusual card.
        tone = QStringLiteral("info");
        detail = QCoreApplication::translate("PcCheck", "The desktop works; games need an AMD, Intel or NVIDIA card.");
    }
    if (kinds.isEmpty())
        return item("graphics", QCoreApplication::translate("PcCheck", "Graphics"), QCoreApplication::translate("PcCheck", "Can't be read here"), "info",
                    QCoreApplication::translate("PcCheck", "AMD, Intel and NVIDIA graphics all work."));
    kinds.removeDuplicates();
    return item("graphics", QCoreApplication::translate("PcCheck", "Graphics"), kinds.join(QStringLiteral(" + ")), tone, detail);
}

} // namespace

QVariantList PcCheck::run()
{
    return {architecture(), startMode(), secureBoot(), tpm(), memory(), disk(), graphics()};
}

QVariantList PcCheck::demo()
{
    return {
        item("arch", QCoreApplication::translate("PcCheck", "Processor"), QCoreApplication::translate("PcCheck", "64-bit"), "ok",
             QCoreApplication::translate("PcCheck", "Asima OS runs on it.")),
        item("uefi", QCoreApplication::translate("PcCheck", "Start mode"), QCoreApplication::translate("PcCheck", "UEFI"), "ok",
             QCoreApplication::translate("PcCheck", "Asima OS starts the modern way.")),
        item("secureboot", QCoreApplication::translate("PcCheck", "Secure Boot"), QCoreApplication::translate("PcCheck", "On"), "ok",
             QCoreApplication::translate("PcCheck", "You approve the Asima OS key once, on a blue screen; then only signed drivers load.")),
        item("tpm", QCoreApplication::translate("PcCheck", "Security chip"), QCoreApplication::translate("PcCheck", "No TPM 2.0"), "info",
             QCoreApplication::translate("PcCheck", "Everything works; the disk asks for its passphrase at each start.")),
        item("memory", QCoreApplication::translate("PcCheck", "Memory"), ram(qint64(16) << 30), "ok",
             QCoreApplication::translate("PcCheck", "Enough for the desktop, apps and games.")),
        item("disk", QCoreApplication::translate("PcCheck", "Disk"), gb(qint64(1000) * 1000 * 1000 * 1000), "ok",
             QCoreApplication::translate("PcCheck", "Asima OS takes the whole disk you choose in the installer: back up first, or use a second disk.")),
        item("graphics", QCoreApplication::translate("PcCheck", "Graphics"), QStringLiteral("NVIDIA"), "ok",
             QCoreApplication::translate("PcCheck", "The desktop and games run at full speed.")),
    };
}

QString PcCheck::summary(const QVariantList &items)
{
    QStringList fix;
    for (const QVariant &v : items)
        if (v.toMap().value("blocks").toBool())
            fix << v.toMap().value("title").toString().toLower();
    if (fix.isEmpty())
        return QCoreApplication::translate("PcCheck", "Asima OS will run on this PC. What each part means is below.");
    return QCoreApplication::translate("PcCheck", "To install Asima OS, fix this first: %1. Everything else is below.").arg(fix.join(QStringLiteral(", ")));
}
