#include "core/Types.h"

#include <QCoreApplication>
#include <QDir>
#include <cmath>

namespace xsync {

QString EndpointCapabilities::summaryBadge() const {
    if (!probed) {
        return QStringLiteral("Probing...");
    }
    QStringList parts;
    if (hasRsync) {
        parts << (rsyncFlavor == RsyncFlavor::Wsl ? QStringLiteral("rsync(WSL)") : QStringLiteral("rsync"));
    }
    if (hasSftp) parts << QStringLiteral("SFTP");
    if (hasScp) parts << QStringLiteral("SCP");
    if (parts.isEmpty()) return QStringLiteral("Basic");
    return parts.join(QStringLiteral(" | "));
}

QString formatBytes(uint64_t bytes) {
    static const char* kUnits[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double val = static_cast<double>(bytes);
    int unit = 0;
    while (val >= 1024.0 && unit < 5) {
        val /= 1024.0;
        ++unit;
    }
    if (unit == 0) {
        return QStringLiteral("%1 B").arg(bytes);
    }
    return QStringLiteral("%1 %2").arg(val, 0, 'f', val >= 100.0 ? 1 : 2).arg(kUnits[unit]);
}

QString formatSpeed(double bytesPerSec) {
    if (bytesPerSec <= 0.5) return QStringLiteral("--");
    return formatBytes(static_cast<uint64_t>(bytesPerSec)) + QStringLiteral("/s");
}

QString formatEta(uint64_t remainingBytes, double bytesPerSec) {
    if (bytesPerSec <= 1.0 || remainingBytes == 0) return QStringLiteral("--");
    const uint64_t secs = static_cast<uint64_t>(std::ceil(static_cast<double>(remainingBytes) / bytesPerSec));
    if (secs < 60) {
        return QStringLiteral("%1s").arg(secs);
    }
    const uint64_t mins = secs / 60;
    const uint64_t remS = secs % 60;
    if (mins < 60) {
        return QStringLiteral("%1m %2s").arg(mins).arg(remS, 2, 10, QLatin1Char('0'));
    }
    const uint64_t hrs = mins / 60;
    const uint64_t remM = mins % 60;
    return QStringLiteral("%1h %2m").arg(hrs).arg(remM, 2, 10, QLatin1Char('0'));
}

QString formatPermissions(uint32_t mode, bool isDir, bool isSymlink) {
    QString s(10, QLatin1Char('-'));
    if (isSymlink) s[0] = QLatin1Char('l');
    else if (isDir) s[0] = QLatin1Char('d');

    const uint32_t bits[9] = {0400, 0200, 0100, 0040, 0020, 0010, 0004, 0002, 0001};
    const char chars[9] = {'r', 'w', 'x', 'r', 'w', 'x', 'r', 'w', 'x'};
    for (int i = 0; i < 9; ++i) {
        if (mode & bits[i]) {
            s[i + 1] = QLatin1Char(chars[i]);
        }
    }
    return s;
}

QString EndpointSpec::label() const {
    return isLocal() ? QCoreApplication::translate("xsync", "Local") : session.displayTitle();
}

QString protocolToString(TransferProtocol p) {
    switch (p) {
        case TransferProtocol::LocalCopy: return QCoreApplication::translate("xsync", "Local");
        case TransferProtocol::Rsync: return QStringLiteral("rsync");
        case TransferProtocol::Sftp: return QStringLiteral("SFTP");
        case TransferProtocol::Scp: return QStringLiteral("SCP");
        case TransferProtocol::RemoteDirectRsync: return QCoreApplication::translate("xsync", "rsync (Direct)");
        case TransferProtocol::RemoteDirectScp: return QCoreApplication::translate("xsync", "SCP (Direct)");
        case TransferProtocol::RemoteRelaySftp: return QCoreApplication::translate("xsync", "SFTP (Relay)");
        case TransferProtocol::RemoteRelayScp: return QCoreApplication::translate("xsync", "SCP (Relay)");
    }
    return QCoreApplication::translate("xsync", "Unknown");
}

QString protocolPreferenceToString(ProtocolPreference p) {
    switch (p) {
        case ProtocolPreference::Auto: return QCoreApplication::translate("xsync", "Auto (By file size)");
        case ProtocolPreference::Rsync: return QCoreApplication::translate("xsync", "Prefer rsync");
        case ProtocolPreference::Sftp: return QCoreApplication::translate("xsync", "Force SFTP");
        case ProtocolPreference::Scp: return QCoreApplication::translate("xsync", "Force SCP");
    }
    return QCoreApplication::translate("xsync", "Auto");
}

QString r2rPolicyToString(RemoteToRemotePolicy p) {
    switch (p) {
        case RemoteToRemotePolicy::DirectThenRelay: return QCoreApplication::translate("xsync", "Auto (Direct → Relay)");
        case RemoteToRemotePolicy::RelayOnly: return QCoreApplication::translate("xsync", "Local Relay Only");
        case RemoteToRemotePolicy::DirectOnly: return QCoreApplication::translate("xsync", "Direct Only");
    }
    return QCoreApplication::translate("xsync", "Auto");
}

QString authTypeToString(AuthType a) {
    switch (a) {
        case AuthType::Password: return QCoreApplication::translate("xsync", "Password");
        case AuthType::PrivateKey: return QCoreApplication::translate("xsync", "Private Key");
        case AuthType::SshAgent: return QCoreApplication::translate("xsync", "SSH Agent");
    }
    return QCoreApplication::translate("xsync", "Password");
}

QString transferStatusToString(TransferStatus s) {
    switch (s) {
        case TransferStatus::Queued: return QCoreApplication::translate("xsync", "Queued");
        case TransferStatus::Negotiating: return QCoreApplication::translate("xsync", "Negotiating");
        case TransferStatus::Running: return QCoreApplication::translate("xsync", "Transferring");
        case TransferStatus::Completed: return QCoreApplication::translate("xsync", "Completed");
        case TransferStatus::Failed: return QCoreApplication::translate("xsync", "Failed");
        case TransferStatus::Canceled: return QCoreApplication::translate("xsync", "Canceled");
        case TransferStatus::Paused: return QCoreApplication::translate("xsync", "Paused");
        case TransferStatus::Scanning: return QCoreApplication::translate("xsync", "Scanning...");
    }
    return QCoreApplication::translate("xsync", "Unknown");
}

QString directionLabel(const EndpointSpec& src, const EndpointSpec& dst, TransferProtocol proto) {
    if (src.isLocal() && dst.isLocal()) return QCoreApplication::translate("xsync", "Local → Local");
    if (src.isLocal() && dst.isRemote()) return QCoreApplication::translate("xsync", "Upload (Local → Remote)");
    if (src.isRemote() && dst.isLocal()) return QCoreApplication::translate("xsync", "Download (Remote → Local)");
    if (proto == TransferProtocol::RemoteDirectRsync || proto == TransferProtocol::RemoteDirectScp) {
        return QCoreApplication::translate("xsync", "Remote → Remote (Direct)");
    }
    return QCoreApplication::translate("xsync", "Remote → Remote (Relay)");
}

QString normalizeRemotePath(const QString& path) {
    QString p = path.trimmed();
    if (p.isEmpty()) return QStringLiteral("/");
    p.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (!p.startsWith(QLatin1Char('/'))) {
        p.prepend(QLatin1Char('/'));
    }
    QStringList parts = p.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QStringList resolved;
    for (const QString& part : parts) {
        if (part == QLatin1String(".")) continue;
        if (part == QLatin1String("..")) {
            if (!resolved.isEmpty()) resolved.removeLast();
        } else {
            resolved.append(part);
        }
    }
    return QLatin1Char('/') + resolved.join(QLatin1Char('/'));
}

QString joinRemotePath(const QString& baseDir, const QString& childName) {
    QString base = normalizeRemotePath(baseDir);
    QString child = childName;
    while (child.startsWith(QLatin1Char('/'))) child.remove(0, 1);
    while (child.endsWith(QLatin1Char('/')) && child.size() > 1) child.chop(1);
    if (child.isEmpty()) return base;
    if (base == QLatin1String("/")) return QLatin1Char('/') + child;
    return base + QLatin1Char('/') + child;
}

QString parentRemotePath(const QString& path) {
    QString norm = normalizeRemotePath(path);
    if (norm == QLatin1String("/")) return norm;
    int idx = norm.lastIndexOf(QLatin1Char('/'));
    if (idx <= 0) return QStringLiteral("/");
    return norm.left(idx);
}

QString baseNameAnyPath(const QString& path) {
    QString p = path;
    p.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (p.size() > 1 && p.endsWith(QLatin1Char('/'))) {
        p.chop(1);
    }
    int idx = p.lastIndexOf(QLatin1Char('/'));
    return (idx >= 0) ? p.mid(idx + 1) : p;
}

}  // namespace xsync
