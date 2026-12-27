#include "restore.hpp"
#include "rewrite.hpp"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QStorageInfo>
#include <filesystem>

QJsonObject readManifest(const QString &path)
{
	ZipReader zip(path);
	const QJsonObject m = QJsonDocument::fromJson(zip.read("manifest.json")).object();
	if (m["app"].toString() != kPluginId)
		throw Error("NOT_A_BACKUP");
	if (m["format"].toInt() > kFormat)
		throw Error("TOO_NEW");
	return m;
}

// Kein Eintrag darf aus dem Zielordner ausbrechen
static bool isSafeName(const QString &name)
{
	if (name.isEmpty() || name.startsWith('/') || name.contains(QChar(0)))
		return false;
	for (const QString &part : name.split('/'))
		if (part == ".." || part == "." || part.isEmpty())
			return false;
	return name.startsWith("config/") || name.startsWith("plugins/") || name.startsWith("plugins-legacy/") || name.startsWith("legacy/obs-plugins/64bit/") ||
	       name.startsWith("legacy/data/obs-plugins/");
}

// Backups der Version 1.0 legen Medien unter media/ ab
static QString mediaDir(const QJsonObject &manifest)
{
	return manifest["mediaDir"].toString() == "assets" ? "assets" : "media";
}

static QString platformOf(const QJsonObject &manifest)
{
	return manifest["platform"].toString("windows");
}

namespace {
class Mapper {
public:
	Mapper(const QJsonObject &m, const Env &env, const std::function<QString(const QString &)> &mediaPath)
	{
		for (const auto &v : m["media"].toArray()) {
			const QJsonObject o = v.toObject();
			const QString from = o["from"].toString();
			// Ziel kommt aus der ZIP, also ebenfalls absichern
			const QString to = QDir::cleanPath(o["to"].toString());
			if (to.startsWith("..") || to.contains(':') || to.startsWith('/'))
				continue;
			if (o["keepIfPresent"].toBool() && QFileInfo::exists(from))
				continue;
			map.insert(pathKey(from), mediaPath(to));
		}
		const QJsonObject r = m["roots"].toObject();
		// Reihenfolge: spezielle Orte vor den umschliessenden
		addRoot(r["scenes"], env.configRoot + "/basic/scenes");
		addRoot(r["profiles"], env.configRoot + "/basic/profiles");
		addRoot(r["config"], env.configRoot);
		if (platformOf(m) == kPlatform) {
			addRoot(r["plugins"], env.pluginsRoot);
			addRoot(r["install"], env.installRoot);
		}
	}

	std::optional<QString> operator()(const QString &path) const
	{
		const QString clean = QDir::cleanPath(path);
		QString k = pathKey(clean);
		const qsizetype full = k.size();
		while (!k.isEmpty()) {
			const auto it = map.constFind(k);
			if (it != map.cend())
				return *it + clean.mid(k.size(), full - k.size());
			const qsizetype i = k.lastIndexOf('/');
			if (i <= 0)
				break;
			k.truncate(i);
		}
		for (const auto &[from, to] : roots)
			if (isUnder(clean, from))
				return to + clean.mid(from.size());
		return std::nullopt;
	}

private:
	QHash<QString, QString> map;
	QVector<QPair<QString, QString>> roots;
	void addRoot(const QJsonValue &from, const QString &to)
	{
		const QString f = QDir::cleanPath(from.toString());
		if (isAbsPath(f))
			roots.push_back({f, to});
	}
};

bool sameContent(const QString &path, qint64 size, quint32 crc)
{
	QFile f(path);
	if (!QFileInfo(path).isFile() || f.size() != size || !f.open(QIODevice::ReadOnly))
		return false;
	mz_ulong c = MZ_CRC32_INIT;
	while (!f.atEnd()) {
		const QByteArray b = f.read(1024 * 1024);
		if (b.isEmpty())
			return false;
		c = mz_crc32(c, reinterpret_cast<const unsigned char *>(b.constData()), size_t(b.size()));
	}
	return quint32(c) == crc;
}

void rewriteFile(const QString &path, const std::function<std::optional<QByteArray>(const QByteArray &)> &fn)
{
	QFile f(path);
	if (f.size() > 50 * 1024 * 1024 || !f.open(QIODevice::ReadOnly))
		return;
	const QByteArray before = f.readAll();
	f.close();
	const auto after = fn(before);
	if (!after || *after == before)
		return;
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(*after) != after->size() || !f.flush())
		throw Error(QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), f.errorString()));
}

// [Locations] enthaelt feste Pfade des alten Benutzers. Ohne den Abschnitt nimmt OBS die Standardorte.
QByteArray dropLocations(const QByteArray &ini)
{
	QByteArray out;
	bool skip = false;
	for (const QByteArray &line : ini.split('\n')) {
		const QByteArray t = line.trimmed();
		if (t.startsWith('['))
			skip = t == "[Locations]";
		if (!skip)
			out += line + '\n';
	}
	out.chop(1);
	return out;
}
} // namespace

StagedRestore stageRestore(const QString &zipPath, const Env &env, const LaunchInfo &launch, const Progress &progress)
{
	const QJsonObject manifest = readManifest(zipPath);
	ZipReader zip(zipPath);

	const bool foreign = platformOf(manifest) != kPlatform;
	qint64 total = 0;
	QVector<QPair<int, QString>> entries;
	const QString mediaPrefix = QStringLiteral("config/plugin_config/%1/%2/").arg(kPluginId, mediaDir(manifest));
	const bool custom = !env.customAssets.isEmpty();
	QMap<QString, QVector<ZipReader::Entry>> groups; // oberste Ebene im Medienordner
	qint64 mediaTotal = 0;
	for (int i = 0; i < zip.count(); i++) {
		const auto e = zip.entry(i);
		if (e.dir || e.name == "manifest.json")
			continue;
#ifdef Q_OS_WIN
		if (e.name.contains('\\') || e.name.contains(':')) {
			if (foreign)
				continue; // unter Linux/macOS erlaubt, hier nicht darstellbar
			throw Error(QStringLiteral("BAD_ENTRY %1").arg(e.name));
		}
#endif
		// Plugins und Browser-Daten eines anderen Systems sind hier unbrauchbar
		if (foreign && (!e.name.startsWith("config/") || isBrowserProfile(e.name.mid(7))))
			continue;
		if (!isSafeName(e.name))
			throw Error(QStringLiteral("BAD_ENTRY %1").arg(e.name));
		if (e.name.startsWith(QStringLiteral("plugins/%1/").arg(kPluginId), Qt::CaseInsensitive))
			continue;
		total += e.size;
		if (custom && e.name.startsWith(mediaPrefix)) {
			mediaTotal += e.size;
			groups[e.name.mid(mediaPrefix.size()).section('/', 0, 0)].push_back(e);
		}
		entries.push_back({i, e.name});
	}

	const QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
	StagedRestore s;
	s.dir = env.configRoot + ".restore-" + stamp;
	s.safetyCopy = env.configRoot + ".before-restore-" + stamp;
	s.jobFile = s.dir + "/job.txt";

	const QStorageInfo disk(QFileInfo(env.configRoot).path());
	if (disk.isValid() && disk.bytesAvailable() < total - mediaTotal + 100 * 1024 * 1024)
		throw Error("DISK_FULL");
	QHash<QString, QString> renamed; // oberste Ebene -> freier Name im gewaehlten Ordner
	if (custom) {
		if (!QDir().mkpath(env.customAssets))
			throw Error("FOLDER_NOT_WRITABLE");
		const QStorageInfo target(env.customAssets);
		if (target.isValid() && target.bytesAvailable() < mediaTotal + 100 * 1024 * 1024)
			throw Error("DISK_FULL");
		QSet<QString> used;
		for (auto it = groups.cbegin(); it != groups.cend(); ++it)
			used.insert(it.key().toLower());
		for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
			bool fits = true;
			for (const auto &e : it.value()) {
				if (!progress(0, total))
					throw Cancelled();
				const QString p = env.customAssets + "/" + e.name.mid(mediaPrefix.size());
				// Auch eine Datei anstelle eines benoetigten Ordners ist ein Konflikt
				const bool blocked = e.name.mid(mediaPrefix.size()).contains('/') &&
						     QFileInfo(env.customAssets + "/" + it.key()).isFile();
				fits = fits && !blocked && (!QFileInfo::exists(p) || sameContent(p, e.size, e.crc));
			}
			if (fits)
				continue;
			const bool isFile = it.value().size() == 1 && it.value()[0].name == mediaPrefix + it.key();
			const QFileInfo fi(it.key());
			const QString base = isFile ? fi.completeBaseName() : it.key();
			const QString ext = isFile && !fi.suffix().isEmpty() ? "." + fi.suffix() : QString();
			QString name;
			for (int n = 2;; n++) {
				name = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(ext);
				if (!used.contains(name.toLower()) && !QFileInfo::exists(env.customAssets + "/" + name))
					break;
			}
			used.insert(name.toLower());
			renamed.insert(it.key(), name);
		}
	}
	auto mediaPath = [&](const QString &rel) {
		if (!custom)
			return env.ownRoot() + "/" + mediaDir(manifest) + "/" + rel;
		const QString top = rel.section('/', 0, 0);
		return env.customAssets + "/" + renamed.value(top, top) + rel.mid(top.size());
	};
	QStringList created; // im gewaehlten Ordner, fuer das Aufraeumen nach Abbruch
	if (!QDir().mkpath(s.dir + "/config"))
		throw Error(QDir::toNativeSeparators(s.dir));

	try {
		qint64 done = 0;
		for (const auto &[i, name] : std::as_const(entries))
		{
			QString target = s.dir + "/" + name;
			if (custom && name.startsWith(mediaPrefix)) {
				target = mediaPath(name.mid(mediaPrefix.size()));
				if (QFileInfo::exists(target)) // inhaltsgleich, siehe oben
					continue;
				created << target;
			}
			zip.extract(i, target, [&](qint64 d) {
				done += d;
				return progress(done, total);
			});
		}

#ifndef Q_OS_WIN
		if (!foreign) {
			for (const auto &v : manifest["executables"].toArray()) {
				const QString name = v.toString(), file = s.dir + "/" + name;
				if (isSafeName(name) && name.startsWith("plugins") && QFileInfo(file).isFile())
					QFile::setPermissions(file, QFile::permissions(file) | QFileDevice::ExeOwner |
									    QFileDevice::ExeGroup | QFileDevice::ExeOther);
			}
			const QJsonObject links = manifest["links"].toObject();
			for (auto it = links.begin(); it != links.end(); ++it) {
				const QString to = it.value().toString(), file = s.dir + "/" + it.key();
				const QString plugin = s.dir + "/" + it.key().section('/', 0, 1);
				// Verweise duerfen nur innerhalb desselben Plugins zeigen
				if (!isSafeName(it.key()) || !it.key().startsWith("plugins") || to.startsWith('/') ||
				    !isUnder(QFileInfo(file).path() + "/" + to, plugin))
					continue;
				QDir().mkpath(QFileInfo(file).path());
				std::error_code ec;
				std::filesystem::create_symlink(to.toStdString(), file.toStdString(), ec);
			}
		}
#endif

		const Mapper mapper(manifest, env, mediaPath);
		const PathFn fn = [&](const QString &p) { return mapper(p); };
		const QString videos = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
		for (const auto &[i, name] : std::as_const(entries)) {
			if (!name.startsWith("config/"))
				continue;
			const QString rel = name.mid(7);
			if (!isScannable(rel))
				continue;
			rewriteFile(s.dir + "/" + name, [&](const QByteArray &data) -> std::optional<QByteArray> {
				if (!rel.endsWith(".ini", Qt::CaseInsensitive))
					return rewriteJson(data, fn);
				const QByteArray in = rel == "global.ini" ? dropLocations(data) : data;
				return rewriteIni(in, [&](const QString &key, const QString &p) -> std::optional<QString> {
					if (auto r = mapper(p))
						return r;
					// Aufnahmeordner, den es auf diesem PC nicht gibt
					if ((key == "FilePath" || key == "RecFilePath" || key == "FFFilePath") &&
					    !QFileInfo::exists(p))
						return videos;
					return std::nullopt;
				});
			});
		}
		const QSet<QString> own(created.begin(), created.end());
		for (const auto &v : manifest["webFiles"].toArray()) {
			const QString rel = v.toString();
			if (!isSafeName("config/" + rel))
				continue;
			const QString file = custom ? mediaPath(rel) : s.dir + "/" + mediaPrefix + rel;
			if (custom && !own.contains(file))
				continue; // gehoert dem Nutzer, nicht veraendern
			rewriteFile(file, [&](const QByteArray &data) -> std::optional<QByteArray> {
				const QString text = QString::fromUtf8(data);
				if (text.toUtf8() != data) // andere Kodierung nicht anfassen
					return std::nullopt;
				return mapFileUrls(text, fn).toUtf8();
			});
		}

		if (custom)
			saveCustomAssets(s.dir + "/config/plugin_config/" + kPluginId + "/settings.json", env.customAssets);

		QFile job(s.jobFile);
		if (!job.open(QIODevice::WriteOnly))
			throw Error(job.errorString());
		auto line = [&](const char *k, const QString &v) { job.write(QByteArray(k) + "=" + v.toUtf8() + "\n"); };
		auto n = [](const QString &p) { return QDir::toNativeSeparators(p); };
		line("pid", QString::number(launch.pid));
		line("wait_text", launch.waitText);
		line("plugins_legacy", n(env.legacyPluginsRoot));
		line("plugin", kPluginId);
		line("staging", n(s.dir));
		line("config", n(env.configRoot));
		line("safety", n(s.safetyCopy));
		line("plugins", n(env.pluginsRoot));
		line("install", n(env.installRoot));
		line("exe", n(launch.exe));
		line("args", launch.args.join(' '));
	} catch (...) {
		QDir(s.dir).removeRecursively();
		for (const QString &f : std::as_const(created)) {
			QFile::remove(f);
			// leere, eben erst angelegte Unterordner; rmdir laesst gefuellte stehen
			for (QString d = QFileInfo(f).path(); d.size() > env.customAssets.size(); d = QFileInfo(d).path())
				if (!QDir().rmdir(d))
					break;
		}
		throw;
	}
	return s;
}

void cleanOldStaging(const Env &env)
{
	const QFileInfo c(env.configRoot);
	const QDateTime limit = QDateTime::currentDateTime().addDays(-1);
	for (const QFileInfo &fi :
	     QDir(c.path()).entryInfoList({c.fileName() + ".restore-*"}, QDir::Dirs | QDir::NoDotAndDotDot))
		if (fi.lastModified() < limit)
			QDir(fi.filePath()).removeRecursively();
}
