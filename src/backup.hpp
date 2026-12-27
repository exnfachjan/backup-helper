#pragma once
#include "archive.hpp"
#include <QHash>
#include <QJsonObject>
#include <QStringList>
#include <QVector>
#include <atomic>

inline constexpr auto kPluginId = "obs-full-backup";
inline constexpr int kFormat = 3; // 1: Medien in media/<hash>_<ordner>/, 2: gemeinsam in assets/, 3: Linux/macOS
#if defined(Q_OS_WIN)
inline constexpr auto kPlatform = "windows";
#elif defined(Q_OS_MACOS)
inline constexpr auto kPlatform = "macos";
#else
inline constexpr auto kPlatform = "linux";
#endif

// Alle Orte, an denen OBS etwas ablegt. Wird vom Plugin gefuellt, in Tests frei gesetzt.
struct Env {
	QString configRoot;  // .../obs-studio
	QString scenesRoot;  // .../obs-studio/basic/scenes
	QString profilesRoot; // .../obs-studio/basic/profiles
	QString managerRoot; // .../obs-studio/plugin_manager
	QString installRoot; // OBS-Programmordner, macOS: OBS.app, Linux: .../share/obs
	// Windows: C:/ProgramData/obs-studio/plugins oder <portable>/plugins, macOS: <config>/plugins,
	// Linux: ~/.local/share/obs-studio/plugins
	QString pluginsRoot;
	QString legacyPluginsRoot; // Linux: <config>/plugins, sonst leer
	QString obsVersion;
	QString customAssets; // vom Nutzer gewaehlter Medienordner, leer = Standard
	QString ownRoot() const { return configRoot + "/plugin_config/" + kPluginId; }
	QString assetsRoot() const { return ownRoot() + "/assets"; }
	QString finalAssets() const { return customAssets.isEmpty() ? assetsRoot() : customAssets; }
	QString settingsFile() const { return ownRoot() + "/settings.json"; }
	QString oldMediaRoot() const { return ownRoot() + "/media"; } // Version 1.0
};

// done/total in Bytes, false = abbrechen
using Progress = std::function<bool(qint64 done, qint64 total)>;

struct BackupPlan {
	struct Item {
		QString source;
		QString name;
		qint64 size;
	};
	QVector<Item> items;
	QHash<QString, int> index; // nameKey(Zielname) -> items
	QStringList executables; // Zielnamen, nur Linux/macOS
	QJsonObject links;       // Zielname -> relativer Verweis, nur Linux/macOS
	QJsonObject manifest;
	QStringList collections, profiles, plugins;
	QStringList missing; // referenziert, aber nicht vorhanden
	QStringList skipped; // bewusst ausgelassen
	int mediaCount = 0;
	qint64 mediaBytes = 0, totalBytes = 0;
};

QString loadCustomAssets(const Env &env);
void saveCustomAssets(const QString &settingsFile, const QString &dir); // wirft Error

BackupPlan planBackup(const Env &env, const std::atomic_bool &cancel);
// Schreibt erst nach <target>.part. Liefert Dateien, die gesperrt waren.
QStringList writeBackup(const BackupPlan &plan, const QString &target, const Progress &progress);

// Von Backup und Wiederherstellung gemeinsam genutzt
QString nameKey(const QString &zipName);
bool isBrowserProfile(const QString &relToConfig);
bool isScannable(const QString &relToConfig);
bool isWebText(const QString &path);
