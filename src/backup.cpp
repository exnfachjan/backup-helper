#include "backup.hpp"
#include "rewrite.hpp"
#include <QDir>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <algorithm>
#include <filesystem>

static constexpr qint64 kCompanionMaxBytes = 300ll * 1024 * 1024;
static constexpr int kCompanionMaxFiles = 5000;
static constexpr int kMaxRelPath = 130; // laengere Pfade koennte OBS am Ziel nicht mehr oeffnen

// Unter Linux duerfen sich Namen allein durch Gross-/Kleinschreibung unterscheiden
QString nameKey(const QString &name)
{
#ifdef Q_OS_LINUX
	return name;
#else
	return name.toLower();
#endif
}

bool isBrowserProfile(const QString &rel)
{
	return rel.startsWith("plugin_config/obs-browser/", Qt::CaseInsensitive);
}

bool isScannable(const QString &rel)
{
	const QString r = rel.toLower();
	const QString own = QStringLiteral("plugin_config/%1/").arg(kPluginId);
	if (isBrowserProfile(r) || r.startsWith(own + "media/") || r.startsWith(own + "assets/"))
		return false;
	return r.endsWith(".json") || r.endsWith(".ini") || r.endsWith(".json.bak");
}

bool isWebText(const QString &path)
{
	static const QSet<QString> ext{"html", "htm", "css", "js", "mjs", "svg"};
	return ext.contains(QFileInfo(path).suffix().toLower());
}

namespace {

QByteArray readAll(const QString &path, qint64 max = 50 * 1024 * 1024)
{
	QFile f(path);
	if (f.size() > max || !f.open(QIODevice::ReadOnly))
		return {};
	return f.readAll();
}

// Gemeinsamer Oberordner, leer bei verschiedenen Laufwerken
QString commonDir(const QString &a, const QString &b)
{
	const QStringList x = a.split('/'), y = b.split('/');
	QStringList out;
	for (int i = 0; i < std::min(x.size(), y.size()) && nameKey(x[i]) == nameKey(y[i]); i++)
		out << x[i];
	return out.join('/');
}

// Geraete, Systemdateien und Programme sind keine Medien
bool isSystemPath(const QString &p)
{
#ifdef Q_OS_WIN
	return !isWindowsPath(p); // z. B. "/befehl"
#else
	if (p.startsWith("/run/media/")) // eingehaengte Laufwerke
		return false;
	for (const char *r : {"/dev", "/proc", "/sys", "/run", "/bin", "/sbin", "/lib", "/lib64", "/usr", "/etc", "/boot",
			      "/app", "/System", "/Applications"})
		if (isUnder(p, r))
			return true;
	return false;
#endif
}

class Planner {
public:
	Planner(const Env &e, const std::atomic_bool &c) : env(e), cancel(c)
	{
		using S = QStandardPaths;
		for (auto l : {S::HomeLocation, S::DesktopLocation, S::DocumentsLocation, S::DownloadLocation,
			       S::PicturesLocation, S::MoviesLocation, S::MusicLocation, S::TempLocation})
			for (const QString &p : S::standardLocations(l))
				generic.insert(pathKey(p));
		for (const char *v : {"SystemRoot", "ProgramFiles", "ProgramFiles(x86)", "ProgramData", "APPDATA",
				      "LOCALAPPDATA", "USERPROFILE", "PUBLIC"}) {
			const QString p = qEnvironmentVariable(v);
			if (!p.isEmpty()) {
				generic.insert(pathKey(p));
				system.insert(pathKey(p));
			}
		}
		generic.insert(pathKey(QFileInfo(QDir::homePath()).path()));
#ifndef Q_OS_WIN
		system.insert(pathKey(QDir::homePath()));
		for (const char *p : {"/", "/home", "/Users", "/mnt", "/media", "/Volumes", "/opt", "/var", "/tmp", "/Library"}) {
			generic.insert(pathKey(p));
			system.insert(pathKey(p));
		}
#endif
		windows = qEnvironmentVariable("SystemRoot");
		// Der Sammelordner selbst ist keine Einheit, sonst wuerde er sich bei jedem Backup verschachteln
		if (!env.customAssets.isEmpty())
			generic.insert(pathKey(env.customAssets));
	}

	BackupPlan run()
	{
		collectConfig();
		collectPlugins();
		for (const auto &item : std::as_const(scan))
			scanFile(item);
		placeMedia();
		for (const auto &i : std::as_const(plan.items))
			plan.totalBytes += i.size;
		buildManifest();
		return std::move(plan);
	}

private:
	const Env &env;
	const std::atomic_bool &cancel;
	BackupPlan plan;
	QVector<QString> scan;
	QSet<QString> generic, system, recordingDirs, seen, seenMissing, usedNames;
	QString windows;
	QHash<QString, QString> files;    // key -> Pfad
	QHash<QString, QString> dirs;     // key -> Pfad, vollstaendig zu sichernde Ordner
	QHash<QString, QString> webRoots; // Ordner, deren innere Struktur erhalten bleiben muss
	QJsonArray media;
	QJsonArray webFiles;

	void check() const
	{
		if (cancel)
			throw Cancelled();
	}

	bool add(const QString &source, const QString &name, qint64 size)
	{
		const QString k = nameKey(name);
		if (plan.index.contains(k))
			return false;
		plan.index.insert(k, int(plan.items.size()));
		plan.items.push_back({source, name, size});
		return true;
	}

	void addTree(const QString &root, const QString &prefix,
		     const std::function<bool(const QString &rel, const QFileInfo &)> &filter = {})
	{
		// Verknuepfte Ordner nicht verfolgen, sonst drohen Endlosschleifen
		QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
		while (it.hasNext()) {
			check();
			const QFileInfo fi = it.nextFileInfo();
			if (!fi.isFile()) // Sockets, Pipes, tote Verknuepfungen
				continue;
			const QString rel = fi.filePath().mid(root.size() + 1);
			if (!filter || filter(rel, fi))
				add(fi.filePath(), prefix + rel, fi.size());
		}
	}

	// Plugins koennen unter Linux/macOS Verknuepfungen und ausfuehrbare Dateien enthalten (z. B. Frameworks)
	void addPluginTree(const QString &root, const QString &prefix)
	{
#ifdef Q_OS_WIN
		addTree(root, prefix);
#else
		namespace fs = std::filesystem;
		QDirIterator it(root, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
				QDirIterator::Subdirectories);
		while (it.hasNext()) {
			check();
			const QFileInfo fi = it.nextFileInfo();
			const QString name = prefix + fi.filePath().mid(root.size() + 1);
			if (fi.isSymLink()) {
				std::error_code ec;
				const QString to = QString::fromStdString(fs::read_symlink(fi.filePath().toStdString(), ec).string());
				if (!ec && !to.startsWith('/') && isUnder(fi.path() + "/" + to, root)) {
					plan.links[name] = to;
					continue;
				}
			}
			if (!fi.isFile())
				continue;
			if (add(fi.filePath(), name, fi.size()) && fi.isExecutable())
				plan.executables << name;
		}
#endif
	}

	void collectPluginRoot(const QString &root, const QString &prefix)
	{
		for (const QFileInfo &fi : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
			QString name = fi.fileName();
			if (name.endsWith(".plugin"))
				name.chop(7);
			if (name.compare(kPluginId, Qt::CaseInsensitive) == 0)
				continue; // wird am Ziel ohnehin zuerst installiert
			if (!plan.plugins.contains(name, Qt::CaseInsensitive))
				plan.plugins << name;
			addPluginTree(fi.filePath(), prefix + fi.fileName() + "/");
		}
	}

	void collectConfig()
	{
		static const QSet<QString> junkTop{"logs", "crashes", "profiler_data", "updates", ".sentinel"};
		static const QSet<QString> browserCache{
			"cache",          "code cache",         "gpucache",         "gpupersistentcache",
			"dawngraphitecache", "dawnwebgpucache", "graphitedawncache", "grshadercache",
			"shadercache",    "component_crx_cache", "extensions_crx_cache", "crashpad",
			"browsermetrics"};
		addTree(env.configRoot, "config/", [&](const QString &rel, const QFileInfo &fi) {
			const QString low = rel.toLower();
			const QString top = low.section('/', 0, 0);
			if (junkTop.contains(top) || low.startsWith("basic/scenes/") ||
			    low.startsWith("basic/profiles/") || top == "plugin_manager" || top == "plugins")
				return false;
			// Ablage von Version 1.0: wird wie normale Medien gesammelt und zieht so nach assets/ um
			if (isUnder(fi.filePath(), env.oldMediaRoot()))
				return false;
			if (pathKey(fi.filePath()) == pathKey(env.settingsFile()))
				return false; // der Medienordner wird auf jedem PC neu gewaehlt
			if (isBrowserProfile(low)) {
				for (const QString &part : low.split('/'))
					if (browserCache.contains(part))
						return false;
				if (low.endsWith(".pma") || fi.fileName() == "LOCK" ||
				    fi.fileName().startsWith("Singleton"))
					return false;
			}
			return true;
		});
		addTree(env.scenesRoot, "config/basic/scenes/");
		addTree(env.profilesRoot, "config/basic/profiles/");
		addTree(env.managerRoot, "config/plugin_manager/");

		for (const auto &i : std::as_const(plan.items)) {
			const QString rel = i.name.mid(7);
			const QString assets = QStringLiteral("plugin_config/%1/assets/").arg(kPluginId);
			if (rel.startsWith(assets) && isWebText(rel))
				webFiles.append(rel.mid(assets.size()));
			// .bak nicht durchsuchen, sonst wuerden laengst geloeschte Medien gesichert
			if (isScannable(rel) && !rel.endsWith(".bak"))
				scan.push_back(i.source);
			if (rel.startsWith("basic/scenes/") && rel.endsWith(".json")) {
				const QString n = QJsonDocument::fromJson(readAll(i.source))["name"].toString();
				plan.collections << (n.isEmpty() ? QFileInfo(rel).completeBaseName() : n);
			}
			if (rel.startsWith("basic/profiles/") && rel.endsWith("/basic.ini")) {
				plan.profiles << rel.section('/', 2, 2);
				rewriteIni(readAll(i.source), [&](const QString &k, const QString &p) {
					if (k == "FilePath" || k == "RecFilePath" || k == "FFFilePath")
						recordingDirs.insert(pathKey(p));
					return std::optional<QString>();
				});
			}
		}
	}

	void collectPlugins()
	{
		collectPluginRoot(env.pluginsRoot, "plugins/");
		if (!env.legacyPluginsRoot.isEmpty())
			collectPluginRoot(env.legacyPluginsRoot, "plugins-legacy/");
#ifdef Q_OS_WIN
		const auto subdirs = QDir::Dirs | QDir::NoDotAndDotDot;
		// Alte Ablage im Programmordner. Eigene Module von OBS 33 liegen in core/.
		QSet<QString> core{"locales", kPluginId};
		for (const QString &d : QDir(env.installRoot + "/core").entryList(subdirs))
			core.insert(d.toLower());
		const QString bin = env.installRoot + "/obs-plugins/64bit", data = env.installRoot + "/data/obs-plugins";
		for (const QFileInfo &fi : QDir(bin).entryInfoList(subdirs | QDir::Files)) {
			const QString base = fi.isDir() ? fi.fileName() : fi.completeBaseName();
			if (core.contains(base.toLower()))
				continue;
			const QString name = "legacy/obs-plugins/64bit/" + fi.fileName();
			if (fi.isDir()) {
				addTree(fi.filePath(), name + "/");
			} else {
				add(fi.filePath(), name, fi.size());
				if (fi.suffix().compare("dll", Qt::CaseInsensitive) == 0 && QDir(data + "/" + base).exists() &&
				    !plan.plugins.contains(base, Qt::CaseInsensitive))
					plan.plugins << base;
			}
		}
		for (const QFileInfo &fi : QDir(data).entryInfoList(subdirs))
			if (!core.contains(fi.fileName().toLower()))
				addTree(fi.filePath(), "legacy/data/obs-plugins/" + fi.fileName() + "/");
#endif
	}

	void scanFile(const QString &path)
	{
		check();
		const QByteArray data = readAll(path);
		if (path.endsWith(".ini", Qt::CaseInsensitive))
			rewriteIni(data, [&](const QString &, const QString &p) {
				reference(p, false);
				return std::optional<QString>();
			});
		else
			rewriteJson(data, [&](const QString &p) {
				reference(p, true);
				return std::optional<QString>();
			});
	}

	void reference(const QString &raw, bool allowDir)
	{
		const QString p = QDir::cleanPath(raw), key = pathKey(p);
		if (seen.contains(key))
			return;
		// Schon ueber Konfiguration/Plugins gesichert bzw. Teil von OBS selbst
		for (const QString &r : {env.configRoot, env.scenesRoot, env.profilesRoot, env.pluginsRoot, env.installRoot})
			if (isUnder(p, r) && !isUnder(p, env.oldMediaRoot())) {
				seen.insert(key);
				return;
			}
		if (isSystemPath(p))
			return;
		const QFileInfo fi(p);
		const QString ext = fi.suffix().toLower();
#ifndef Q_OS_WIN
		if (isWindowsPath(p)) { // aus einem Windows-Backup uebrig geblieben
			if (!ext.isEmpty() && ext != "exe" && !seenMissing.contains(key)) {
				seenMissing.insert(key);
				plan.missing << p;
			}
			return;
		}
		if (ext.isEmpty() && fi.isFile() && fi.isExecutable())
			return;
		if (!fi.exists() && ext.isEmpty() && p.count('/') < 3) // "/text" muss kein Pfad sein
			return;
#endif
		// Programme (z. B. Spiel-Pfade in Bedingungen) sind keine Medien
		if (ext == "exe" || ext == "lnk" || ext == "sys" || (ext == "dll" && isUnder(p, windows)))
			return;
		if (!fi.exists()) {
			if ((allowDir || !ext.isEmpty()) && !seenMissing.contains(key)) {
				seenMissing.insert(key);
				plan.missing << QDir::toNativeSeparators(p);
			}
			return;
		}
		if (fi.isDir()) {
			if (!allowDir)
				return;
			seen.insert(key);
			if (QDir(p).isRoot() || system.contains(key) || isUnder(p, windows) || recordingDirs.contains(key) ||
			    key == pathKey(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation))) {
				plan.skipped << QDir::toNativeSeparators(p);
				return;
			}
			dirs.insert(key, p);
			return;
		}
		seen.insert(key);
		files.insert(key, p);
		static const QSet<QString> withCompanions{"html", "htm", "lua", "py", "svg"};
		if (withCompanions.contains(ext))
			companions(p);
	}

	bool smallOwnFolder(const QString &dir) const
	{
		if (QDir(dir).isRoot() || generic.contains(pathKey(dir)) || isUnder(dir, windows))
			return false;
		qint64 bytes = 0;
		int n = 0;
		QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
		while (it.hasNext()) {
			check();
			bytes += it.nextFileInfo().size();
			if (++n > kCompanionMaxFiles || bytes > kCompanionMaxBytes)
				return false;
		}
		return true;
	}

	// HTML-Overlays und Skripte brauchen ihre Nachbardateien
	void companions(const QString &entry)
	{
		const QString dir = QFileInfo(entry).path();
		QString root = dir;
		bool grouped = false; // ohne Nachbardateien liegt die Datei direkt in assets/
		if (QDir(dir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size() > 1 && smallOwnFolder(dir)) {
			dirs.insert(pathKey(dir), dir);
			grouped = true;
		}

		static const QRegularExpression rx(
			R"rx(["'`]([^"'`\r\n<>|*]{1,400})["'`]|url\(\s*([^"')\s]+)\s*\)|(?:src|href)\s*=\s*([^"'\s>]+))rx",
			QRegularExpression::CaseInsensitiveOption);
		QStringList queue{entry};
		QSet<QString> done{pathKey(entry)};
		while (!queue.isEmpty()) {
			check();
			const QString cur = queue.takeFirst();
			const QString text = QString::fromUtf8(readAll(cur, 10 * 1024 * 1024));
			mapFileUrls(text, [&](const QString &p) {
				if (QFileInfo(p).isFile())
					reference(p, false);
				return std::optional<QString>();
			});
			auto it = rx.globalMatch(text);
			while (it.hasNext()) {
				const auto m = it.next();
				QString ref = m.captured(m.lastCapturedIndex());
				ref = ref.section('?', 0, 0).section('#', 0, 0);
				if (!ref.contains('.') || ref.contains("//") || ref.contains(':') || ref.startsWith('/') ||
				    ref.startsWith('\\'))
					continue;
				ref = QUrl::fromPercentEncoding(ref.toUtf8());
				// relativ zur Datei oder (bei JS) zur Startseite
				for (const QString &base : {QFileInfo(cur).path(), dir}) {
					const QString p = QDir::cleanPath(base + "/" + ref);
					const QString key = pathKey(p);
					if (done.contains(key) || !QFileInfo(p).isFile())
						continue;
					done.insert(key);
					files.insert(key, p);
					grouped = true;
					const QString c = commonDir(root, QFileInfo(p).path());
					if (!c.isEmpty())
						root = c;
					if (isWebText(p))
						queue << p;
				}
			}
		}
		if (grouped)
			webRoots.insert(pathKey(root), root);
	}

	// Freier Name direkt in assets/, bei Gleichheit "bild (2).png"
	QString uniqueName(const QString &wanted, bool isFile)
	{
		QString base = isFile ? QFileInfo(wanted).completeBaseName() : wanted;
		const QString ext = isFile && !QFileInfo(wanted).suffix().isEmpty() ? "." + QFileInfo(wanted).suffix() : "";
		base = base.left(80).trimmed();
		while (!isFile && base.endsWith('.'))
			base.chop(1);
		static const QRegularExpression illegal(R"([<>:"|?*\\])"); // unter Windows nicht erlaubt
		base.replace(illegal, "_");
		if (base.isEmpty() && ext.isEmpty())
			base = "assets";
		QString name = base + ext;
		for (int i = 2; usedNames.contains(name.toLower()); i++)
			name = QStringLiteral("%1 (%2)%3").arg(base).arg(i).arg(ext);
		usedNames.insert(name.toLower());
		return name;
	}

	void placeMedia()
	{
		const QString prefix = QStringLiteral("config/plugin_config/%1/assets/").arg(kPluginId);
		// Schon vorhandene Assets einer frueheren Wiederherstellung behalten ihren Namen
		for (auto it = plan.index.cbegin(); it != plan.index.cend(); ++it)
			if (it.key().startsWith(prefix))
				usedNames.insert(it.key().mid(prefix.size()).section('/', 0, 0).toLower());

		// Ordner, deren Aufbau erhalten bleiben muss. Verschachtelte teilen sich den aeusseren,
		// damit relative Verweise auch am neuen Ort stimmen.
		QHash<QString, QString> candidates = webRoots;
		candidates.insert(dirs);
		QStringList keys = candidates.keys();
		std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) {
			return a.size() != b.size() ? a.size() < b.size() : a < b;
		});
		QHash<QString, QPair<QString, QString>> roots; // key -> Pfad, Name in assets/
		auto rootOf = [&](const QString &path) {
			QString k = pathKey(path);
			while (true) {
				const auto it = roots.constFind(k);
				if (it != roots.cend())
					return *it;
				const qsizetype i = k.lastIndexOf('/');
				if (i <= 0)
					return QPair<QString, QString>();
				k.truncate(i);
			}
		};
		static const QRegularExpression oldPrefix("^[0-9a-f]{8}_");
		for (const QString &k : std::as_const(keys)) {
			if (!rootOf(k).first.isEmpty())
				continue;
			QString label = QFileInfo(candidates[k]).fileName();
			if (isUnder(candidates[k], env.oldMediaRoot()))
				label.remove(oldPrefix);
			roots.insert(k, {candidates[k], uniqueName(label, false)});
		}

		auto insideRoot = [&](const QString &path) {
			const auto [root, name] = rootOf(path);
			if (root.isEmpty())
				return QString();
			QString base = root;
			while (base.endsWith('/')) // "F:/"
				base.chop(1);
			const QString rel = QDir::cleanPath(path).mid(base.size() + 1);
			return rel.isEmpty() ? name : name + "/" + rel;
		};

		QSet<QString> placed;
		auto put = [&](const QString &src, bool mapped) {
			const QString key = pathKey(src);
			if (placed.contains(key))
				return;
			placed.insert(key);
			const QFileInfo fi(src);
			QString to = insideRoot(src);
			const bool flat = to.isEmpty() || to.size() > kMaxRelPath;
			if (flat)
				to = uniqueName(fi.fileName(), true);
			if (add(src, prefix + to, fi.size())) {
				plan.mediaCount++;
				plan.mediaBytes += fi.size();
				if (isWebText(src))
					webFiles.append(to);
			}
			if (mapped || flat) {
				QJsonObject o{{"from", src}, {"to", to}};
				if (fi.suffix().compare("dll", Qt::CaseInsensitive) == 0)
					o["keepIfPresent"] = true; // VST: vorhandene Installation bevorzugen
				media.append(o);
			}
		};

		QStringList sorted = files.values(); // feste Reihenfolge, damit Namen stabil bleiben
		sorted.sort(Qt::CaseInsensitive);
		for (const QString &f : std::as_const(sorted))
			put(f, true);
		static const QSet<QString> devDirs{".git", "node_modules", "__pycache__"};
		for (const QString &d : std::as_const(dirs)) {
			QJsonObject o{{"from", d}, {"to", insideRoot(d)}, {"dir", true}};
			if (d.endsWith(".vst", Qt::CaseInsensitive) || d.endsWith(".vst3", Qt::CaseInsensitive))
				o["keepIfPresent"] = true;
			media.append(o);
			QDirIterator it(d, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
			while (it.hasNext()) {
				check();
				const QString p = it.next();
				bool dev = false;
				for (const QString &part : p.mid(d.size() + 1).split('/'))
					dev = dev || devDirs.contains(part);
				if (!dev)
					put(p, false);
			}
		}
	}

	void buildManifest()
	{
		plan.missing.sort(Qt::CaseInsensitive);
		plan.manifest = QJsonObject{
			{"format", qstrcmp(kPlatform, "windows") == 0 ? 2 : kFormat}, // aeltere Versionen kennen nur Windows
			{"platform", kPlatform},
			{"executables", QJsonArray::fromStringList(plan.executables)},
			{"links", plan.links},
			{"app", kPluginId},
			{"pluginVersion", PLUGIN_VERSION},
			{"obsVersion", env.obsVersion},
			{"created", QDateTime::currentDateTime().toString(Qt::ISODate)},
			{"roots", QJsonObject{{"config", env.configRoot},
					      {"scenes", env.scenesRoot},
					      {"profiles", env.profilesRoot},
					      {"plugins", env.pluginsRoot},
					      {"install", env.installRoot}}},
			{"collections", QJsonArray::fromStringList(plan.collections)},
			{"profiles", QJsonArray::fromStringList(plan.profiles)},
			{"plugins", QJsonArray::fromStringList(plan.plugins)},
			{"missing", QJsonArray::fromStringList(plan.missing)},
			{"skipped", QJsonArray::fromStringList(plan.skipped)},
			{"mediaCount", plan.mediaCount},
			{"totalBytes", plan.totalBytes},
			{"media", media},
			{"mediaDir", "assets"},
			{"webFiles", webFiles},
		};
	}
};

} // namespace

QString loadCustomAssets(const Env &env)
{
	const QString dir = QJsonDocument::fromJson(readAll(env.settingsFile()))["assetsDir"].toString();
	return isAbsPath(dir) ? QDir::cleanPath(dir) : QString();
}

void saveCustomAssets(const QString &settingsFile, const QString &dir)
{
	QDir().mkpath(QFileInfo(settingsFile).path());
	QFile f(settingsFile);
	const QByteArray data = QJsonDocument(QJsonObject{{"assetsDir", dir}}).toJson();
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size() || !f.flush())
		throw Error(QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(settingsFile), f.errorString()));
}

BackupPlan planBackup(const Env &env, const std::atomic_bool &cancel)
{
	return Planner(env, cancel).run();
}

QStringList writeBackup(const BackupPlan &plan, const QString &target, const Progress &progress)
{
	const QStorageInfo disk(QFileInfo(target).path());
	if (disk.isValid() && disk.bytesAvailable() < plan.totalBytes + 50 * 1024 * 1024)
		throw Error(QStringLiteral("DISK_FULL"));

	const QString part = target + ".part";
	QStringList locked;
	try {
		ZipWriter zip(part, plan.totalBytes > 3500ll * 1024 * 1024 || plan.items.size() > 60000);
		zip.addData("manifest.json", QJsonDocument(plan.manifest).toJson());
		qint64 done = 0;
		for (const auto &i : plan.items) {
			const QString key = pathKey(i.source);
			if (key == pathKey(target) || key == pathKey(part))
				continue;
			if (!zip.addFile(i.name, i.source, [&](qint64 d) {
				    done += d;
				    return progress(done, plan.totalBytes);
			    }))
				locked << QDir::toNativeSeparators(i.source);
		}
		zip.finish();
		ZipReader check(part); // Inhaltsverzeichnis muss lesbar sein
		if (check.count() < 1)
			throw Error("ZIP");
	} catch (...) {
		QFile::remove(part);
		throw;
	}
	// Der Nutzer hat das Ueberschreiben im Speichern-Dialog bestaetigt
	if (QFile::exists(target) && !QFile::remove(target))
		throw Error(QStringLiteral("%1 ?").arg(QDir::toNativeSeparators(target)));
	if (!QFile::rename(part, target))
		throw Error(QStringLiteral("%1 ?").arg(QDir::toNativeSeparators(target)));
	return locked;
}
