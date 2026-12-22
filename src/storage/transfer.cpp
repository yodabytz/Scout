#include "transfer.h"
#include "database.h"

#include <archive.h>
#include <archive_entry.h>
#include <QCoreApplication>
#include <QBuffer>
#include <QSet>
#include <limits>
#include <QDataStream>
#include <QDirIterator>
#include <QFile>
#include <QLockFile>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QUuid>
#include <memory>

namespace {
constexpr qint64 maxPreferences = 64 * 1024 * 1024;
const QString generationKey = QStringLiteral("storage/transferGeneration");
const QString pendingName = QStringLiteral("pending-transfer");
const QByteArray format = "Scout transfer v1";

bool fail(QString *error, const char *message)
{
    *error = QCoreApplication::translate("ScoutTransfer", message);
    return false;
}

bool generationName(const QString &name)
{
    return name.startsWith("restore-") && !QUuid::fromString(name.mid(8)).isNull()
        && name == "restore-" + QUuid::fromString(name.mid(8)).toString(QUuid::WithoutBraces);
}

bool safeRelative(const QString &path)
{
    if (!path.startsWith("themes/") && !path.startsWith("extras/")) return false;
    for (const auto &part : path.split('/')) {
        if (part.isEmpty() || part.endsWith('.') || part.endsWith(' ')) return false;
        for (const QChar c : part)
            if (c.unicode() < 32 || QStringLiteral("\\\":*?<>|").contains(c)) return false;
        const auto stem = part.section('.', 0, 0).toUpper();
        if (stem == "CON" || stem == "AUX" || stem == "PRN" || stem == "NUL") return false;
        if ((stem.startsWith("COM") || stem.startsWith("LPT")) && stem.size() == 4 && stem.back().isDigit()) return false;
    }
    return true;
}

QVariantMap preferences(QSettings &settings)
{
    QVariantMap values;
    for (const auto &key : settings.allKeys())
        if (key != generationKey) values.insert(key, settings.value(key));
    return values;
}

struct Contents {
    QVariantMap values;
    QMap<QString, QString> links;
    QStringList assets;
};

QByteArray encode(const Contents &contents)
{
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << format << contents.values << contents.links << contents.assets;
    return out.status() == QDataStream::Ok ? bytes : QByteArray();
}

bool decode(const QByteArray &bytes, Contents &contents)
{
    QDataStream in(bytes);
    in.setVersion(QDataStream::Qt_6_0);
    QByteArray signature;
    in >> signature;
    if (signature != format) return false;
    in >> contents.values >> contents.links >> contents.assets;
    if (in.status() != QDataStream::Ok || !in.atEnd() || contents.values.contains(generationKey)) return false;
    QSet<QString> names;
    for (const auto &name : contents.assets) {
        const auto folded = name.normalized(QString::NormalizationForm_C).toCaseFolded();
        if (!safeRelative(name) || names.contains(folded)) return false;
        names.insert(folded);
    }
    const QSet<QString> paths(contents.assets.begin(), contents.assets.end());
    for (auto it = contents.links.cbegin(); it != contents.links.cend(); ++it)
        if (!contents.values.contains(it.key()) || !paths.contains(it.value())) return false;
    return true;
}

bool inventory(QSettings &settings, const QDir &root, Contents &contents, QStringList &sources, QString *error)
{
    contents.values = preferences(settings);
    QHash<QString, QString> bySource;
    auto add = [&](const QString &file, const QString &name) {
        if (!safeRelative(name)) return false;
        sources.append(file);
        contents.assets.append(name);
        bySource.insert(QFileInfo(file).canonicalFilePath(), name);
        return true;
    };
    QDirIterator themes(root.filePath("themes"), QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
    while (themes.hasNext()) {
        const auto path = themes.next();
        if (themes.fileInfo().isSymLink() && themes.fileInfo().isDir())
            return fail(error, "A theme uses a linked directory. Copy its assets into the theme directory before exporting.");
        if (themes.fileInfo().isDir()) continue;
        if (!themes.fileInfo().isFile() || !add(path, root.relativeFilePath(path)))
            return fail(error, "A theme asset cannot be transferred using its current filename.");
    }
    for (auto it = contents.values.cbegin(); it != contents.values.cend(); ++it) {
        const bool dictionary = it.key() == "writing/dictionaryPath";
        if (!dictionary && !(it.key().startsWith("appearance/themes/") && it.key().contains("/images/"))) continue;
        const auto path = it.value().toString();
        if (path.isEmpty() || path.startsWith(":/")) continue;
        const QFileInfo info(path);
        if (!info.isFile()) {
            *error = QCoreApplication::translate("ScoutTransfer", "The file configured for %1 is missing. Update that setting before exporting.").arg(it.key());
            return false;
        }
        auto name = bySource.value(info.canonicalFilePath());
        if (name.isEmpty()) {
            const QString dir = QStringLiteral("extras/%1/").arg(sources.size());
            name = dir + info.fileName();
            if (!add(path, name)) return fail(error, "An external asset has a filename that cannot be transferred.");
            if (dictionary && info.suffix().compare("dic", Qt::CaseInsensitive) == 0) {
                QFileInfo companion(info.dir().filePath(info.completeBaseName() + ".aff"));
                if (companion.isFile() && !add(companion.absoluteFilePath(), dir + companion.fileName()))
                    return fail(error, "The dictionary companion file could not be included.");
            }
        }
        contents.links.insert(it.key(), name);
    }
    return true;
}

la_ssize_t writeChunk(archive *, void *device, const void *data, size_t size)
{
    return static_cast<QSaveFile *>(device)->write(static_cast<const char *>(data), qint64(size));
}

bool writeEntry(archive *writer, const QByteArray &name, QIODevice &source)
{
    std::unique_ptr<archive_entry, decltype(&archive_entry_free)> entry(archive_entry_new(), archive_entry_free);
    archive_entry_set_pathname(entry.get(), name.constData());
    archive_entry_set_filetype(entry.get(), AE_IFREG);
    archive_entry_set_perm(entry.get(), 0600);
    archive_entry_set_size(entry.get(), source.size());
    if (archive_write_header(writer, entry.get()) != ARCHIVE_OK) return false;
    char buffer[65536];
    qint64 remaining = source.size();
    while (remaining > 0) {
        const qint64 n = source.read(buffer, qMin<qint64>(sizeof(buffer), remaining));
        if (n <= 0 || archive_write_data(writer, buffer, size_t(n)) != n) return false;
        remaining -= n;
    }
    return archive_write_finish_entry(writer) == ARCHIVE_OK;
}

bool readEntry(archive *reader, const QByteArray &name, QIODevice &output, qint64 limit)
{
    archive_entry *entry = nullptr;
    if (archive_read_next_header(reader, &entry) != ARCHIVE_OK || archive_entry_pathname(entry) != name ||
        archive_entry_filetype(entry) != AE_IFREG || archive_entry_is_data_encrypted(entry) != 1 ||
        archive_entry_symlink(entry) || archive_entry_hardlink(entry)) return false;
    char buffer[65536];
    qint64 total = 0;
    la_ssize_t n;
    while ((n = archive_read_data(reader, buffer, sizeof(buffer))) > 0) {
        if (n > limit - total || output.write(buffer, n) != n) return false;
        total += n;
    }
    return n == 0 && (!archive_entry_size_is_set(entry) || total == archive_entry_size(entry));
}

bool atomicWrite(const QString &path, const QByteArray &data)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}


}

QString ScoutTransfer::dataDirectory()
{
    QDir root(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    const auto name = QSettings().value(generationKey).toString();
    return generationName(name) ? root.filePath(name) : root.absolutePath();
}

bool ScoutTransfer::writeBackup(const QString &path, const QString &passphrase, QSettings &settings,
                                Database &database, const QString &sourceDirectory, QString *error)
{
    if (passphrase.isEmpty() || passphrase.contains(QChar::Null)) return fail(error, "Enter a backup passphrase.");
    QTemporaryDir stage;
    Contents contents;
    QStringList sources;
    if (!inventory(settings, QDir(sourceDirectory), contents, sources, error)) return false;
    const auto bytes = encode(contents);
    Contents verified;
    if (bytes.isEmpty() || bytes.size() > maxPreferences || !decode(bytes, verified) || verified.values != contents.values)
        return fail(error, "Scout could not serialize all preferences and portable asset names.");
    if (!stage.isValid() || !database.snapshot(stage.filePath("library")))
        return fail(error, "Scout could not make a consistent snapshot of the library. Check available disk space.");
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) return fail(error, "Cannot create the backup at that location.");
    out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    std::unique_ptr<archive, decltype(&archive_write_free)> writer(archive_write_new(), archive_write_free);
    const auto password = passphrase.toUtf8();
    archive_write_set_bytes_per_block(writer.get(), 0);
    if (archive_write_set_format_zip(writer.get()) != ARCHIVE_OK ||
        archive_write_set_options(writer.get(), "zip:encryption=aes256") != ARCHIVE_OK ||
        archive_write_set_passphrase(writer.get(), password.constData()) != ARCHIVE_OK ||
        archive_write_open(writer.get(), &out, nullptr, writeChunk, nullptr) != ARCHIVE_OK)
        return fail(error, "Encrypted backup support is unavailable.");
    QBuffer prefs;
    prefs.setData(bytes);
    prefs.open(QIODevice::ReadOnly);
    if (!writeEntry(writer.get(), "preferences", prefs)) return fail(error, "Could not write preferences.");
    sources.prepend(stage.filePath("library"));
    for (qsizetype i = 0; i < sources.size(); ++i) {
        QFile file(sources[i]);
        if (!file.open(QIODevice::ReadOnly) || !writeEntry(writer.get(), QByteArray::number(i), file))
            return fail(error, "A library or theme file could not be written. Check access and available disk space.");
    }
    if (archive_write_close(writer.get()) != ARCHIVE_OK || !out.commit())
        return fail(error, "Could not finish the backup file.");
    return true;
}

bool ScoutTransfer::stageRestore(const QString &path, const QString &passphrase, const QString &appDirectory, QString *error)
{
    const QDir root(appDirectory);
    if (passphrase.isEmpty() || passphrase.contains(QChar::Null)) return fail(error, "Enter the backup passphrase.");
    if (!root.mkpath(".")) return fail(error, "Cannot create the data directory.");
    QLockFile lock(root.filePath("transfer.lock"));
    if (!lock.tryLock() || root.exists(pendingName)) return fail(error, "A restore is already pending or the data location is unavailable.");
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly)) return fail(error, "Cannot open the backup.");
    QTemporaryDir stage(root.filePath("unpack-XXXXXX"));
    if (!stage.isValid()) return fail(error, "Cannot create a private staging directory.");
    const auto password = passphrase.toUtf8();
    std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(), archive_read_free);
    archive_read_support_format_zip_seekable(reader.get());
    if (archive_read_add_passphrase(reader.get(), password.constData()) != ARCHIVE_OK ||
        archive_read_open_fd(reader.get(), source.handle(), 65536) != ARCHIVE_OK)
        return fail(error, "Cannot open this transfer file.");
    QBuffer prefs;
    prefs.open(QIODevice::WriteOnly);
    Contents contents;
    if (!readEntry(reader.get(), "preferences", prefs, maxPreferences) || !decode(prefs.data(), contents))
        return fail(error, "The passphrase is incorrect or the transfer file is damaged or unsupported.");
    QStringList files = contents.assets;
    files.prepend("scout.sqlite");
    for (qsizetype i = 0; i < files.size(); ++i) {
        const auto dest = stage.filePath(files[i]);
        QFile file(dest);
        if (!QDir().mkpath(QFileInfo(dest).absolutePath()) || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return fail(error, "Cannot stage the library or its assets.");
        const auto space = QStorageInfo(stage.path()).bytesAvailable();
        if (!readEntry(reader.get(), QByteArray::number(i), file, space < 0 ? std::numeric_limits<qint64>::max() : space) || !file.flush())
            return fail(error, "The backup is incomplete, damaged, or too large for the available space.");
    }
    archive_entry *extra;
    if (archive_read_next_header(reader.get(), &extra) != ARCHIVE_EOF || !Database::validSnapshot(stage.filePath("scout.sqlite")))
        return fail(error, "The transfer file does not contain a valid Scout library.");
    if (!atomicWrite(stage.filePath("preferences.bin"), prefs.data())) return fail(error, "Cannot stage the preferences.");
    const QString name = "restore-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir().rename(stage.path(), root.filePath(name))) return fail(error, "Cannot stage the restored workspace.");
    stage.setAutoRemove(false);
    if (!atomicWrite(root.filePath(pendingName), name.toUtf8())) {
        QDir(root.filePath(name)).removeRecursively();
        return fail(error, "Cannot schedule the restore.");
    }
    return true;
}

bool ScoutTransfer::activatePending(QSettings &settings, const QString &appDirectory, QString *error)
{
    QDir root(appDirectory);
    QFile marker(root.filePath(pendingName));
    if (!marker.exists()) return true;
    QLockFile lock(root.filePath("transfer.lock"));
    if (!lock.tryLock(3000)) return fail(error, "Another Scout process is preparing this restore.");
    if (!marker.exists()) return true;
    if (!marker.open(QIODevice::ReadOnly)) return fail(error, "Cannot read the pending restore.");
    const QString name = QString::fromUtf8(marker.read(128));
    marker.close();
    if (!generationName(name)) return fail(error, "Invalid pending restore directory.");
    QDir stage(root.filePath(name));
    QFile prefs(stage.filePath("preferences.bin"));
    Contents contents;
    if (!prefs.open(QIODevice::ReadOnly) || prefs.size() > maxPreferences || !decode(prefs.readAll(), contents))
        return fail(error, "Cannot load the staged preferences.");
    prefs.close();
    for (auto it = contents.links.cbegin(); it != contents.links.cend(); ++it)
        contents.values[it.key()] = stage.filePath(it.value());
    settings.clear();
    for (auto it = contents.values.cbegin(); it != contents.values.cend(); ++it)
        settings.setValue(it.key(), it.value());
    settings.setValue(generationKey, name);
    settings.sync();
    if (settings.status() != QSettings::NoError || !marker.remove())
        return fail(error, "Could not finish activating the restore. Check disk access and reopen Scout to retry.");
    prefs.remove();
    return true;
}
