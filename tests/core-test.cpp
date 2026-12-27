#include "restore.hpp"
#include "rewrite.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QTemporaryDir>
#include <QUrl>
#include <cstdio>

static int failures = 0;
#define CHECK(c) \
	do { \
		if (!(c)) { \
			failures++; \
			printf("FEHLER %d: %s\n", __LINE__, #c); \
		} \
	} while (0)

static void put(const QString &p, const QByteArray &d)
{
	QDir().mkpath(QFileInfo(p).path());
	QFile f(p);
	if (!f.open(QIODevice::WriteOnly))
		qFatal("%s", qPrintable(p));
	f.write(d);
}
static QByteArray get(const QString &p)
{
	QFile f(p);
	return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<fehlt>");
}
static Env envFor(const QString &r)
{
	Env e;
	e.configRoot = r + "/appdata/obs-studio";
	e.scenesRoot = e.configRoot + "/basic/scenes";
	e.profilesRoot = e.configRoot + "/basic/profiles";
	e.managerRoot = e.configRoot + "/plugin_manager";
	e.installRoot = r + "/obs";
	e.pluginsRoot = r + "/programdata/plugins";
	e.obsVersion = "33.0.3";
	return e;
}

// core-test --real <ordner>: sichert die echte OBS-Konfiguration nur lesend und prueft nach dem
// Entpacken in <ordner>, dass alle Verweise in den Szenen auf vorhandene Dateien zeigen.
static int realCheck(const QString &out)
{
	std::atomic_bool cancel{false};
	auto ok = [](qint64, qint64) { return true; };
	Env e = envFor(out);
	e.configRoot = QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA")) + "/obs-studio";
	e.scenesRoot = e.configRoot + "/basic/scenes";
	e.profilesRoot = e.configRoot + "/basic/profiles";
	e.managerRoot = e.configRoot + "/plugin_manager";
	e.installRoot = "C:/Program Files/obs-studio";
	e.pluginsRoot = "C:/ProgramData/obs-studio/plugins";
	const BackupPlan p = planBackup(e, cancel);
	printf("Dateien %d, Medien %d (%lld MB), gesamt %lld MB\nSammlungen: %s\nProfile: %s\nPlugins: %s\n",
	       int(p.items.size()), p.mediaCount, p.mediaBytes >> 20, p.totalBytes >> 20,
	       qPrintable(p.collections.join(", ")), qPrintable(p.profiles.join(", ")), qPrintable(p.plugins.join(", ")));
	for (const auto &m : p.missing)
		printf("fehlt: %s\n", qPrintable(m));
	for (const auto &m : p.skipped)
		printf("ausgelassen: %s\n", qPrintable(m));
	const QStringList locked = writeBackup(p, out + "/real.zip", ok);
	printf("gesperrt: %d, ZIP %lld MB\n", int(locked.size()), QFileInfo(out + "/real.zip").size() >> 20);
	const Env t = envFor(out);
	QDir().mkpath(t.configRoot);
	const auto r = stageRestore(out + "/real.zip", t, {1, "x", {}, {}}, ok);
	int good = 0, stale = 0;
	const QSet<QString> missing(p.missing.begin(), p.missing.end());
	for (const auto &fi : QDir(r.dir + "/config/basic/scenes").entryInfoList({"*.json"}))
		rewriteJson(get(fi.filePath()), [&](const QString &path) {
			QString local = path;
			local.replace(t.configRoot, r.dir + "/config").replace(t.pluginsRoot, r.dir + "/plugins");
			if (local.startsWith(r.dir) && QFileInfo::exists(local))
				good++;
			else if (!missing.contains(QDir::toNativeSeparators(path))) {
				stale++;
				printf("nicht umgezogen: %s\n", qPrintable(path));
			}
			return std::optional<QString>();
		});
	printf("Verweise ok: %d, offen: %d\n", good, stale);
	return stale != 0;
}

// Jede Sprache muss dieselben Texte und Platzhalter haben wie die englische
static void checkLocales()
{
	auto load = [](const QString &path) {
		QMap<QString, QString> m;
		for (const QString &l : QString::fromUtf8(get(path)).split('\n', Qt::SkipEmptyParts)) {
			const qsizetype e = l.indexOf('=');
			CHECK(e > 0 && l.mid(e + 1).trimmed().startsWith('"') && l.trimmed().endsWith('"') && l.count('"') == 2);
			CHECK(!m.contains(l.left(e)));
			m.insert(l.left(e), l.mid(e + 1).trimmed());
		}
		return m;
	};
	const QString dir = QStringLiteral(SOURCE_DIR) + "/data/locale";
	const auto en = load(dir + "/en-US.ini");
	const QStringList files = QDir(dir).entryList({"*.ini"});
	CHECK(files.size() == 7);
	for (const QString &f : files) {
		const auto m = load(dir + "/" + f);
		if (m.keys() != en.keys())
			printf("Texte weichen ab: %s\n", qPrintable(f));
		CHECK(m.keys() == en.keys());
		CHECK(m["NewerObs"].contains("%1") && m["NewerObs"].contains("%2") && m["Filter"].contains("(*.zip)"));
	}
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	checkLocales();
	if (argc == 3 && app.arguments()[1] == "--real")
		return realCheck(app.arguments()[2]);
	std::atomic_bool cancel{false};
	auto ok = [](qint64, qint64) { return true; };

	QTemporaryDir tmp;
	const QString t = QDir::cleanPath(QFileInfo(tmp.path()).canonicalFilePath());
	const Env A = envFor(t + "/Alter PC"), B = envFor(t + "/neu");
	const QString M = t + "/medien";
	const QString img = M + "/Bilder & Töne/Größe \U0001F3AE.png";
	put(img, "PNG");
	put(M + "/a/bild.png", "eins");
	put(M + "/b/bild.png", "zwei");
	put(M + "/show/1.jpg", "1");
	put(M + "/show/sub/2.jpg", "2");
	put(M + "/web/overlay/index.html", "<img src=\"../gemeinsam/x.png\"><link href=stil.css><i data='file:///" +
						 M.toUtf8() + "/a/bild.png'>");
	put(M + "/web/overlay/stil.css", "body{background:url(hinter%20grund.png)}");
	put(M + "/web/overlay/hinter grund.png", "HG");
	put(M + "/web/gemeinsam/x.png", "X");
	put(M + "/scripts/uhr.lua", "require 'hilf'");
	put(M + "/scripts/hilf.lua", "return 1");
	QByteArray big(40 * 1024 * 1024, 'x');
	put(M + "/video/gross.mp4", big);
	put(M + "/spiel/game.exe", "EXE");

	const QString fileUrl = QString::fromLatin1(QUrl::fromLocalFile(img).toEncoded()) + "?x=1#y";
	QJsonObject s{
		{"file", img},
		{"native", QDir::toNativeSeparators(M + "/a/bild.png")},
		{"b", M + "/b/bild.png"},
		{"dir", M + "/show"},
		{"insideDir", M + "/show/sub/2.jpg"},
		{"slash", M + "/show/"},
		{"html", M + "/web/overlay/index.html"},
		{"url", fileUrl},
		{"css", "body { background: url('" + QString::fromLatin1(QUrl::fromLocalFile(img).toEncoded()) + "'); }"},
		{"video", M + "/video/gross.mp4"},
		{"weg", M + "/gibt/es/nicht.png"},
		{"spiel", M + "/spiel/game.exe"},
		{"plugindata", A.pluginsRoot + "/tuber/data/avatars"},
		{"conf", A.configRoot + "/plugin_config/tuber/x.json"},
		{"text", "Uhrzeit 12:30\nC:/ ist kein Pfad"},
		{"web", "https://example.com/a?b=C:/x"},
		{"rec", t + "/Alter PC/rec"},
	};
	put(t + "/Alter PC/rec/aufnahme.mkv", "REC");
	const QByteArray scene = QJsonDocument(QJsonObject{
		{"name", "Haupt \"Szene\""}, {"gross", 1234567890123456789ll}, {"sources", QJsonArray{QJsonObject{{"settings", s}}}},
		{"modules", QJsonObject{{"scripts-tool", QJsonArray{QJsonObject{{"path", M + "/scripts/uhr.lua"}}}}}}}).toJson();
	put(A.scenesRoot + "/Haupt.json", scene);
	put(A.scenesRoot + "/Haupt.json.bak", "{\"f\":\"" + M.toUtf8() + "/nur_im_bak.png\"}");
	put(A.profilesRoot + "/Main/basic.ini", "[SimpleOutput]\r\nFilePath=" +
		QDir::toNativeSeparators(t + "/Alter PC/rec").replace("\\", "\\\\").toUtf8() + "\r\nX=1\r\n");
	put(A.profilesRoot + "/Main/service.json", "{\"settings\":{\"key\":\"geheim\"}}");
	put(A.configRoot + "/global.ini", "[General]\nA=1\n\n[Locations]\nConfiguration=C:\\\\Users\\\\Alt\n\n[Z]\nB=2\n");
	put(A.configRoot + "/user.ini", "[BasicWindow]\nExtraBrowserDocks=[{\"url\":\"file:///" + M.toUtf8() + "/a/bild.png\"}]\n");
	put(A.configRoot + "/logs/x.txt", "log");
	put(A.configRoot + "/plugin_config/obs-browser/Cache/f", "c");
	put(A.configRoot + "/plugin_config/obs-browser/Local Storage/leveldb/f", "ls");
	put(A.configRoot + "/plugin_config/tuber/x.json", "{}");
	put(A.managerRoot + "/modules.json", "[]");
	put(A.pluginsRoot + "/tuber/tuber.dll", "DLL");
	put(A.pluginsRoot + "/tuber/data/avatars/a.png", "AV");
	put(A.pluginsRoot + "/obs-full-backup/obs-full-backup.dll", "SELF");
	put(A.installRoot + "/core/image-source/image-source.dll", "CORE");
	put(A.installRoot + "/data/obs-plugins/image-source/locale/x.ini", "CORE");
	put(A.installRoot + "/obs-plugins/64bit/alt.dll", "ALT");
	put(A.installRoot + "/data/obs-plugins/alt/x.ini", "ALTD");

	const BackupPlan plan = planBackup(A, cancel);
	for (const QString &m : plan.missing)
		printf("  fehlt: %s\n", qPrintable(m));
	CHECK(plan.missing.size() == 1);
	CHECK(plan.skipped.size() == 1); // Aufnahmeordner
	CHECK(plan.collections == QStringList{"Haupt \"Szene\""});
#ifdef Q_OS_WIN
	CHECK(plan.plugins == (QStringList{"tuber", "alt"}));
#else
	CHECK(plan.plugins == QStringList{"tuber"});
#endif
	auto has = [&](const QString &n) { return plan.index.contains(nameKey(n)); };
	CHECK(!has("config/logs/x.txt"));
	CHECK(!has("config/plugin_config/obs-browser/Cache/f"));
	CHECK(has("config/plugin_config/obs-browser/Local Storage/leveldb/f"));
	CHECK(!has("plugins/obs-full-backup/obs-full-backup.dll"));
	CHECK(!has("legacy/data/obs-plugins/image-source/locale/x.ini"));
	for (const auto &i : plan.items)
		CHECK(!i.source.contains("game.exe") && !i.source.contains("aufnahme.mkv"));

	const QString zip = t + "/backup.zip";
	CHECK(writeBackup(plan, zip, ok).isEmpty());
	CHECK(!QFile::exists(zip + ".part"));
	QDir(M).removeRecursively(); // neuer PC: Originale sind weg
	QDir(t + "/Alter PC").removeRecursively();

	put(B.configRoot + "/global.ini", "[General]\nNEU=1\n");
	const StagedRestore r = stageRestore(zip, B, {1, "C:/x/obs64.exe", {}, {}}, ok);
	CHECK(get(B.configRoot + "/global.ini") == "[General]\nNEU=1\n"); // laufendes OBS unberuehrt
	// Tausch wie im Hilfsprogramm
	CHECK(QDir().rename(B.configRoot, r.safetyCopy));
	CHECK(QDir().rename(r.dir + "/config", B.configRoot));
	CHECK(get(r.dir + "/plugins/tuber/tuber.dll") == "DLL");
#ifdef Q_OS_WIN
	CHECK(get(r.dir + "/legacy/obs-plugins/64bit/alt.dll") == "ALT");
#endif

	const QByteArray outScene = get(B.scenesRoot + "/Haupt.json");
	CHECK(outScene.contains("1234567890123456789"));
	const QJsonObject o = QJsonDocument::fromJson(outScene).object();
	const QJsonObject n = o["sources"][0]["settings"].toObject();
	auto str = [&](const char *k) { return n[k].toString(); };
	CHECK(get(str("file")) == "PNG");
	CHECK(str("file").startsWith(B.assetsRoot()));
	CHECK(get(str("native")) == "eins" && str("native") == QDir::toNativeSeparators(str("native")));
	CHECK(get(str("b")) == "zwei");
	// Einzelne Dateien liegen direkt in assets/, gleiche Namen werden nummeriert
	const QString as = B.assetsRoot();
	CHECK(str("file") == as + "/" + QFileInfo(img).fileName());
	CHECK(QDir::fromNativeSeparators(str("native")) == as + "/bild.png" && str("b") == as + "/bild (2).png");
	CHECK(str("video") == as + "/gross.mp4" && str("dir") == as + "/show");
	CHECK(str("html") == as + "/web/overlay/index.html");
	CHECK(!QFile::exists(B.oldMediaRoot()));
	CHECK(get(str("dir") + "/sub/2.jpg") == "2" && get(str("insideDir")) == "2");
	CHECK(get(str("slash") + "/1.jpg") == "1");
	CHECK(get(QUrl(str("url")).toLocalFile()) == "PNG" && str("url").endsWith("?x=1#y"));
	CHECK(str("css").contains("plugin_config"));
	CHECK(get(str("video")) == big);
	CHECK(str("weg") == s["weg"].toString() && str("spiel") == s["spiel"].toString());
	CHECK(str("plugindata") == B.pluginsRoot + "/tuber/data/avatars");
	CHECK(get(str("conf")) == "{}");
	CHECK(str("text") == s["text"].toString() && str("web") == s["web"].toString());
	const QString html = str("html"), dir = QFileInfo(html).path();
	CHECK(get(dir + "/../gemeinsam/x.png") == "X");
	CHECK(get(dir + "/hinter grund.png") == "HG");
	const QByteArray h = get(html);
	CHECK(h.contains("plugin_config") && !h.contains(M.toUtf8()));
	const QString lua = o["modules"]["scripts-tool"][0]["path"].toString();
	CHECK(get(lua).contains("hilf") && get(QFileInfo(lua).path() + "/hilf.lua") == "return 1");
	CHECK(get(B.profilesRoot + "/Main/service.json").contains("geheim"));
	const QByteArray basic = get(B.profilesRoot + "/Main/basic.ini");
	CHECK(!basic.contains("Alter PC") && basic.contains("FilePath=") && basic.endsWith("\r\nX=1\r\n"));
	CHECK(get(B.configRoot + "/global.ini") == "[General]\nA=1\n\n[Z]\nB=2\n");
	const QByteArray user = get(B.configRoot + "/user.ini");
	CHECK(user.contains("plugin_config") && !user.contains(M.toUtf8()));

	// Zweite Runde: ein wiederhergestelltes OBS muss sich erneut sichern lassen
	const BackupPlan again = planBackup(B, cancel);
	// nicht.png und der bewusst ausgelassene Aufnahmeordner des alten PCs
	CHECK(again.missing.size() == 2 && again.missing.filter("nicht.png").size() == 1 &&
	      again.missing.filter("rec").size() == 1);
	CHECK(writeBackup(again, t + "/zwei.zip", ok).isEmpty());
	const Env C = envFor(t + "/dritter");
	QDir().mkpath(C.configRoot);
	const StagedRestore r2 = stageRestore(t + "/zwei.zip", C, {1, "x", {}, {}}, ok);
	QDir(C.configRoot).removeRecursively();
	QDir().rename(r2.dir + "/config", C.configRoot);
	const auto n3 = QJsonDocument::fromJson(get(C.scenesRoot + "/Haupt.json")).object()["sources"][0]["settings"].toObject();
	CHECK(n3["file"].toString().startsWith(C.assetsRoot()) && get(n3["file"].toString()) == "PNG");
	CHECK(get(QUrl(n3["url"].toString()).toLocalFile()) == "PNG");

	CHECK(n3["b"].toString() == C.assetsRoot() + "/bild (2).png" && get(n3["b"].toString()) == "zwei");
	CHECK(get(QFileInfo(n3["html"].toString()).path() + "/../gemeinsam/x.png") == "X");
	const QByteArray html3 = get(n3["html"].toString());
	CHECK(html3.contains("dritter") && !html3.contains("/neu/"));

	// Backup der Version 1.0 laden, danach zieht media/ beim naechsten Backup nach assets/ um.
	// Ein neues Bild gleichen Namens darf dabei nichts ueberschreiben.
	{
		const QString own = "config/plugin_config/obs-full-backup/media/";
		ZipWriter z(t + "/v1.zip", false);
		z.addData("manifest.json", "{\"app\":\"obs-full-backup\",\"format\":1,\"media\":["
					   "{\"from\":\"Q:/x/logo.png\",\"to\":\"0123abcd_x/logo.png\"},"
					   "{\"from\":\"Q:/dia\",\"to\":\"89abcdef_dia\",\"dir\":true}]}");
		z.addData("config/basic/scenes/a.json", "{\"name\":\"a\",\"p\":\"Q:/x/logo.png\",\"d\":\"Q:/dia\"}");
		z.addData(own + "0123abcd_x/logo.png", "ALT");
		z.addData(own + "89abcdef_dia/1.png", "D1");
		z.finish();
		const Env D = envFor(t + "/v1"), F = envFor(t + "/v2");
		QDir().mkpath(QFileInfo(D.configRoot).path());
		QDir().mkpath(QFileInfo(F.configRoot).path());
		const auto s1 = stageRestore(t + "/v1.zip", D, {1, "x", {}, {}}, ok);
		CHECK(QDir().rename(s1.dir + "/config", D.configRoot));
		const QJsonObject a = QJsonDocument::fromJson(get(D.scenesRoot + "/a.json")).object();
		CHECK(a["p"].toString() == D.oldMediaRoot() + "/0123abcd_x/logo.png" && get(a["p"].toString()) == "ALT");
		put(t + "/extra/logo.png", "NEU");
		put(D.scenesRoot + "/b.json", "{\"name\":\"b\",\"p\":\"" + t.toUtf8() + "/extra/logo.png\"}");
		writeBackup(planBackup(D, cancel), t + "/v2.zip", ok);
		const auto s2 = stageRestore(t + "/v2.zip", F, {1, "x", {}, {}}, ok);
		CHECK(QDir().rename(s2.dir + "/config", F.configRoot));
		const QJsonObject fa = QJsonDocument::fromJson(get(F.scenesRoot + "/a.json")).object();
		const QJsonObject fb = QJsonDocument::fromJson(get(F.scenesRoot + "/b.json")).object();
		CHECK(get(fa["p"].toString()) == "ALT" && get(fb["p"].toString()) == "NEU");
		CHECK(QFileInfo(fa["p"].toString()).path() == F.assetsRoot() && !QFile::exists(F.oldMediaRoot()));
		CHECK(fa["d"].toString() == F.assetsRoot() + "/dia" && get(fa["d"].toString() + "/1.png") == "D1");
	}

	// Eigener Medienordner mit bereits vorhandenen Dateien des Nutzers
	{
		Env E = envFor(t + "/eigen");
		E.customAssets = t + "/Meine Medien";
		QDir().mkpath(E.configRoot);
		put(E.customAssets + "/bild.png", "GEHOERT DEM NUTZER");
		put(E.customAssets + "/gross.mp4", big);              // identisch, wird weiterverwendet
		put(E.customAssets + "/show/1.jpg", "andere Diashow"); // Konflikt innerhalb eines Ordners
		put(E.customAssets + "/web", "Datei statt Ordner");
		auto snapshot = [&] {
			QStringList l;
			QDirIterator it(E.customAssets, QDir::Files, QDirIterator::Subdirectories);
			while (it.hasNext())
				l << it.next();
			l.sort();
			return l;
		};
		const QStringList before = snapshot();
		// Abbruch mitten im Entpacken raeumt nur die eigenen Dateien weg
		int calls = 0;
		bool stopped = false;
		try {
			stageRestore(zip, E, {1, "x", {}, {}}, [&](qint64 d, qint64) { return d == 0 || ++calls < 12; });
		} catch (const Cancelled &) {
			stopped = true;
		}
		CHECK(stopped && snapshot() == before);
		CHECK(QDir(t + "/eigen/appdata").entryList({"*.restore-*"}, QDir::Dirs).isEmpty());

		const auto s1 = stageRestore(zip, E, {1, "x", {}, {}}, ok);
		QDir(E.configRoot).removeRecursively();
		CHECK(QDir().rename(s1.dir + "/config", E.configRoot));
		CHECK(get(E.customAssets + "/bild.png") == "GEHOERT DEM NUTZER");
		CHECK(get(E.customAssets + "/show/1.jpg") == "andere Diashow" && get(E.customAssets + "/web") == "Datei statt Ordner");
		CHECK(!QFile::exists(E.customAssets + "/gross (2).mp4") && !QFile::exists(E.assetsRoot()));
		CHECK(loadCustomAssets(E) == E.customAssets);
		auto settings = [](const Env &e) {
			return QJsonDocument::fromJson(get(e.scenesRoot + "/Haupt.json")).object()["sources"][0]["settings"].toObject();
		};
		const QJsonObject x = settings(E);
		auto in = [&](const char *k) { return x[k].toString().startsWith(E.customAssets + "/"); };
		CHECK(in("b") && in("video") && in("dir") && in("html"));
		CHECK(get(x["native"].toString()) == "eins" && get(x["b"].toString()) == "zwei");
		CHECK(x["dir"].toString() == E.customAssets + "/show (2)" && get(x["insideDir"].toString()) == "2");
		CHECK(get(QFileInfo(x["html"].toString()).path() + "/../gemeinsam/x.png") == "X");
		CHECK(get(x["html"].toString()).contains("Meine%20Medien"));

		// Dasselbe Backup noch einmal: Bilder werden wiederverwendet statt vervielfacht
		const auto s2 = stageRestore(zip, E, {1, "x", {}, {}}, ok);
		CHECK(QFile::exists(s2.dir + "/config/basic/scenes/Haupt.json"));
		CHECK(!QFile::exists(E.customAssets + "/gross (2).mp4"));

		// Ein einzelnes HTML direkt im Medienordner zieht nicht den ganzen Ordner mit
		put(E.customAssets + "/uhr.html", "<b>Uhr</b>");
		put(E.scenesRoot + "/uhr.json", "{\"name\":\"uhr\",\"f\":\"" + E.customAssets.toUtf8() + "/uhr.html\"}");
		const BackupPlan p = planBackup(E, cancel);
		CHECK(p.index.contains("config/plugin_config/obs-full-backup/assets/uhr.html"));
		CHECK(!p.index.contains("config/plugin_config/obs-full-backup/settings.json"));
		for (const auto &i : p.items)
			CHECK(!i.name.contains("Meine Medien") && i.source != E.customAssets + "/bild.png");
	}

	// Backup von einem anderen System
	{
		const bool win = qstrcmp(kPlatform, "windows") == 0;
		const QByteArray other = win ? "linux" : "windows", home = win ? "/home/jo" : "C:/Users/Jo";
		const QByteArray native = win ? home : QByteArray("C:\\\\Users\\\\Jo");
		const QByteArray sep = win ? "/" : "\\\\";
		const QString own = "config/plugin_config/obs-full-backup/assets/";
		ZipWriter z(t + "/fremd.zip", false);
		z.addData("manifest.json", "{\"app\":\"obs-full-backup\",\"format\":3,\"mediaDir\":\"assets\",\"platform\":\"" + other +
			"\",\"roots\":{\"config\":\"" + home + "/cfg/obs-studio\"},\"media\":[{\"from\":\"" + home +
			"/Bilder/Logo.png\",\"to\":\"Logo.png\"}]}");
		z.addData("config/basic/scenes/s.json", "{\"name\":\"s\",\"a\":\"" + native + sep + "Bilder" + sep +
			"Logo.png\",\"u\":\"file:///" + (win ? "home/jo" : "C:/Users/Jo") + "/Bilder/Logo.png\",\"c\":\"" +
			home + "/cfg/obs-studio/plugin_config/x.json\"}");
		z.addData("config/basic/profiles/P/basic.ini", "[SimpleOutput]\nFilePath=" + native + sep + "Videos\n");
		z.addData("config/plugin_config/obs-browser/Local State", "x");
		z.addData("plugins/demo/demo.dll", "x");
		z.addData(own + "Logo.png", "LOGO");
		z.finish();
		const Env G = envFor(t + "/fremd");
		QDir().mkpath(QFileInfo(G.configRoot).path());
		const auto s1 = stageRestore(t + "/fremd.zip", G, {1, "x", {}, {}}, ok);
		CHECK(!QFile::exists(s1.dir + "/plugins") && !QFile::exists(s1.dir + "/config/plugin_config/obs-browser"));
		CHECK(QDir().rename(s1.dir + "/config", G.configRoot));
		const QJsonObject s = QJsonDocument::fromJson(get(G.scenesRoot + "/s.json")).object();
		const QString logo = G.assetsRoot() + "/Logo.png";
		CHECK(get(logo) == "LOGO" && QDir::fromNativeSeparators(s["a"].toString()) == logo);
		CHECK(QUrl(s["u"].toString()).toLocalFile() == logo);
		CHECK(s["c"].toString() == G.configRoot + "/plugin_config/x.json");
		CHECK(!get(G.profilesRoot + "/P/basic.ini").contains("Videos\n") || !get(G.profilesRoot + "/P/basic.ini").contains("Jo"));
	}

#ifndef Q_OS_WIN
	// Plugins im Konfigurationsordner, mit Verknuepfung und ausfuehrbarer Datei
	{
		Env H = envFor(t + "/unix");
		H.legacyPluginsRoot = H.configRoot + "/plugins";
		const QString fw = H.legacyPluginsRoot + "/demo.plugin/Contents/Frameworks/X";
		put(fw + "/A/lib", "LIB");
		put(H.legacyPluginsRoot + "/demo.plugin/Contents/MacOS/tool", "TOOL");
		QFile::setPermissions(H.legacyPluginsRoot + "/demo.plugin/Contents/MacOS/tool",
				      QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
		CHECK(QFile::link("A", fw + "/Current"));
		put(H.legacyPluginsRoot + "/obs-full-backup.plugin/x", "SELF");
		put(H.scenesRoot + "/s.json", "{\"name\":\"s\",\"dev\":\"/dev/video0\",\"cmd\":\"/befehl\"}");
		const BackupPlan p = planBackup(H, cancel);
		CHECK(p.plugins == QStringList{"demo"} && p.missing.isEmpty());
		CHECK(!p.index.contains(nameKey("config/plugins/demo.plugin/Contents/MacOS/tool")));
		CHECK(writeBackup(p, t + "/unix.zip", ok).isEmpty());
		const auto s1 = stageRestore(t + "/unix.zip", H, {1, "x", {}, {}}, ok);
		const QString d = s1.dir + "/plugins-legacy/demo.plugin/Contents";
		CHECK(get(d + "/Frameworks/X/Current/lib") == "LIB" && QFileInfo(d + "/Frameworks/X/Current").isSymLink());
		CHECK(QFileInfo(d + "/MacOS/tool").isExecutable() && !QFileInfo(d + "/Frameworks/X/A/lib").isExecutable());
	}
#endif

	// Fremde und boesartige Archive
	auto throws = [&](auto f) {
		try {
			f();
		} catch (const Error &) {
			return true;
		}
		return false;
	};
	put(t + "/kaputt.zip", "keine zip");
	CHECK(throws([&] { readManifest(t + "/kaputt.zip"); }));
	{
		ZipWriter z(t + "/boese.zip", false);
		z.addData("manifest.json", "{\"app\":\"obs-full-backup\",\"format\":1}");
		z.addData("config/../../../boese.txt", "x");
		z.finish();
	}
	CHECK(throws([&] { stageRestore(t + "/boese.zip", C, {1, "x", {}, {}}, ok); }));
	CHECK(!QFile::exists(t + "/boese.txt") && !QFile::exists(t + "/dritter/boese.txt"));
	// Abbruch darf nichts hinterlassen
	bool cancelled = false;
	try {
		writeBackup(again, t + "/abbruch.zip", [](qint64, qint64) { return false; });
	} catch (const Cancelled &) {
		cancelled = true;
	}
	CHECK(cancelled && !QFile::exists(t + "/abbruch.zip") && !QFile::exists(t + "/abbruch.zip.part"));

	printf(failures ? "%d Fehler\n" : "Alle Kerntests bestanden\n", failures);
	return failures != 0;
}
