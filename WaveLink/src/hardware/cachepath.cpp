#include "cachepath.h"
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryFile>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace CachePath {
namespace {
QString advice(const QString &path, const QString &reason, const QString &solution)
{
    return QStringLiteral("%1\n\n缓存路径：%2\n\n%3\n可在「数据存储 → 缓存路径」点击文件夹按钮，选择本机可写的文件夹。")
        .arg(reason, path.trimmed().isEmpty() ? QStringLiteral("（未填写）") : QDir::toNativeSeparators(path), solution);
}
}

QString defaultDirectory()
{
    const auto downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    return !downloads.isEmpty() && QDir(downloads).exists() ? downloads : QDir::homePath();
}

QString directoryError(const QString &path)
{
    if (path.trimmed().isEmpty())
        return advice(path, "尚未填写缓存路径。", "请先选择文件夹，例如当前用户的“下载”文件夹。");
    const QString normalized = QDir::fromNativeSeparators(path);
    const QFileInfo info(normalized);
#ifdef Q_OS_WIN
    const bool network = normalized.startsWith("//");
    if (!network && !(normalized.size() >= 3 && normalized[0].isLetter() && normalized.mid(1, 2) == ":/"))
        return advice(path, "缓存路径格式不正确。", "请填写包含盘符的完整路径，或选择可访问的网络共享文件夹。");
    // Qt also resolves share roots and extended paths that GetFileAttributesW
    // cannot query directly. Only ask Windows for details after a failed lookup.
    if (info.isDir()) return {};
    const auto native = QDir::toNativeSeparators(path);
    const DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD code = GetLastError();
        if (code == ERROR_ACCESS_DENIED || code == ERROR_NETWORK_ACCESS_DENIED)
            return advice(path, "当前账户没有访问该文件夹的权限。", "请确认账户有读取和写入权限，或改用自己的“下载”文件夹。");
        if (code == ERROR_INVALID_NAME || code == ERROR_BAD_PATHNAME || code == ERROR_FILENAME_EXCED_RANGE)
            return advice(path, "缓存路径格式无效或路径过长。", "请检查路径中的特殊字符，或选择层级更少的文件夹。");
        if (!network && (code == ERROR_NOT_READY || code == ERROR_INVALID_DRIVE ||
                         !QDir(normalized.left(3)).exists()))
            return advice(path, QStringLiteral("驱动器 %1 不存在或尚未就绪。").arg(normalized.left(2)),
                          "请核对本机盘符，重新连接移动硬盘或映射的网络驱动器。");
        if (network || code == ERROR_BAD_NETPATH || code == ERROR_BAD_NET_NAME || code == ERROR_NETWORK_UNREACHABLE)
            return advice(path, "无法访问网络缓存路径。", "请检查网络连接、共享文件夹名称和访问权限。");
        if (code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND)
            return advice(path, QStringLiteral("无法访问缓存文件夹（Windows 错误 %1）。").arg(code),
                          "请在文件资源管理器中检查该路径是否可以打开。");
    }
#else
    if (!QDir::isAbsolutePath(normalized)) return advice(path, "缓存路径格式不正确。", "请填写完整路径。");
#endif
    if (!info.exists())
        return advice(path, "缓存文件夹不存在。", "请检查路径拼写，创建该文件夹或重新选择已有文件夹。");
    if (!info.isDir())
        return advice(path, "该路径指向文件，无法用作缓存文件夹。", "请选择其他文件夹，或先将同名文件移到别处。");
    return {};
}

QString writeError(const QString &path, const QString &detail)
{
    const QStorageInfo disk(path);
    if (disk.isValid() && disk.isReady()) {
        if (disk.isReadOnly()) return advice(path, "缓存所在磁盘为只读。", "请解除磁盘写保护，或选择其他磁盘。");
        if (disk.bytesAvailable() == 0) return advice(path, "缓存所在磁盘没有可用空间。", "请释放磁盘空间或更换磁盘。");
    }
    return advice(path, QStringLiteral("无法写入缓存文件夹。%1").arg(detail.isEmpty() ? QString() : "\n" + detail),
                  "请检查当前账户的写入权限和可用空间，避免使用受保护的系统目录。");
}

QString prepareRecording(const QString &base)
{
    const auto error = directoryError(base);
    if (!error.isEmpty()) return error;
    const auto path = QDir(base).absoluteFilePath("WaveLink_Cache");
    if (!QDir(path).exists()) {
        if (QFileInfo(path).isFile()) return directoryError(path);
#ifdef Q_OS_WIN
        const auto native = QDir::toNativeSeparators(path);
        if (!CreateDirectoryW(reinterpret_cast<LPCWSTR>(native.utf16()), nullptr)) {
            const DWORD code = GetLastError();
            if (code == ERROR_ACCESS_DENIED || code == ERROR_NETWORK_ACCESS_DENIED)
                return advice(path, "当前账户没有创建录制缓存文件夹的权限。", "请申请写入权限，或改用自己的“下载”文件夹。");
            if (code != ERROR_ALREADY_EXISTS || !QDir(path).exists())
                return writeError(path, QStringLiteral("无法创建录制缓存子文件夹（Windows 错误 %1）。").arg(code));
        }
#else
        if (!QDir(base).mkdir("WaveLink_Cache") && !QDir(path).exists())
            return writeError(path, "无法创建录制缓存子文件夹 WaveLink_Cache。");
#endif
    }
    // Test actual writes in the recording directory, including Windows ACLs.
    QTemporaryFile probe(QDir(path).filePath(".wavelink-test-XXXXXX"));
    if (!probe.open() || probe.write("1", 1) != 1 || !probe.flush())
        return writeError(path, probe.errorString());
    return {};
}
}
