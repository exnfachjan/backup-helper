#pragma once
#include <QByteArray>
#include <QString>
#include <functional>
#include <optional>

// Bekommt einen absoluten Pfad mit '/' als Trenner und liefert optional den Ersatz.
using PathFn = std::function<std::optional<QString>(const QString &path)>;
// Zusatz fuer INI-Dateien: Schluessel + Pfad
using IniFn = std::function<std::optional<QString>(const QString &key, const QString &path)>;

QString pathKey(const QString &path); // vergleichbare Form: bereinigt, '/', Kleinbuchstaben
// Backups wandern zwischen Systemen, daher werden immer beide Schreibweisen erkannt
bool isWindowsPath(const QString &s); // C:\\..., C:/... oder \\\\server\\freigabe
bool isAbsPath(const QString &s);     // zusaetzlich /...
QString toSlashes(const QString &s);  // '\\' -> '/' nur in Windows-Pfaden
bool isUnder(const QString &path, const QString &root);

QString mapString(const QString &s, const PathFn &fn);
QString mapFileUrls(const QString &s, const PathFn &fn);
// Aendern ausschliesslich die Textwerte, die einen ersetzten Pfad enthalten. nullopt = kein gueltiges JSON.
std::optional<QByteArray> rewriteJson(const QByteArray &json, const PathFn &fn);
QByteArray rewriteIni(const QByteArray &ini, const IniFn &fn);
