#pragma once
#include "backup.hpp"

QJsonObject readManifest(const QString &zip); // wirft Error, wenn es kein Backup ist

struct StagedRestore {
	QString dir;     // <config>.restore-<zeit>
	QString jobFile; // Auftrag fuer das Hilfsprogramm
	QString safetyCopy;
};
struct LaunchInfo {
	qint64 pid;
	QString exe;
	QStringList args;
	QString waitText; // Hinweis unter Windows, falls OBS nicht endet
};
// Entpackt und schreibt Pfade um, ohne das laufende OBS anzufassen.
// Ist env.customAssets gesetzt, kommen die Medien sofort dorthin. Vorhandene Dateien werden nie ueberschrieben:
// gleiche werden weiterverwendet, bei abweichendem Inhalt bekommt die neue einen freien Namen.
StagedRestore stageRestore(const QString &zip, const Env &env, const LaunchInfo &launch, const Progress &progress);
void cleanOldStaging(const Env &env);
