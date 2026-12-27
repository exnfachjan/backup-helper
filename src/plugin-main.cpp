#include "dialog.hpp"
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QTimer>
#ifdef _WIN32
#include <windows.h>
#else
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#endif

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-full-backup", "en-US")

QString pendingRestoreJob;
static QPointer<BackupDialog> dialog;

static QWidget *mainWindow()
{
	return static_cast<QWidget *>(obs_frontend_get_main_window());
}

static BackupDialog *showDialog()
{
	if (!dialog)
		dialog = new BackupDialog(mainWindow());
	dialog->show();
	dialog->raise();
	dialog->activateWindow();
	return dialog;
}

static void reportLastRestore()
{
	char *p = obs_module_config_path("last-restore.txt");
	QFile f(QString::fromUtf8(p));
	bfree(p);
	if (!f.open(QIODevice::ReadOnly))
		return;
	const QString text = QString::fromUtf8(f.readAll());
	f.close();
	f.remove();
	if (text.contains("config=failed")) {
		blog(LOG_ERROR, "[%s] restore failed, configuration unchanged", kPluginId);
		auto *box = new QMessageBox(QMessageBox::Critical, T("Title"), T("ConfigFailed"), QMessageBox::Ok, mainWindow());
		box->setAttribute(Qt::WA_DeleteOnClose);
		box->open();
		return;
	}
	const bool pluginsOk = text.contains("plugins=ok");
	const QString safety = text.section("safety=", 1).trimmed();
	blog(LOG_INFO, "[%s] restore finished, plugins %s", kPluginId, pluginsOk ? "ok" : "failed");
	QString msg = T("Restored");
	if (!pluginsOk)
		msg += "\n\n" + T("PluginsFailed");
	if (!safety.isEmpty())
		msg += "\n\n" + T("RestoredSafety") + "\n" + safety;
	auto *box = new QMessageBox(pluginsOk ? QMessageBox::Information : QMessageBox::Warning, T("Title"), msg,
				    QMessageBox::Ok, mainWindow());
	box->setAttribute(Qt::WA_DeleteOnClose);
	box->open();
}

#ifndef _WIN32
static char *helperPath, *helperJob; // bewusst nie freigegeben, werden ganz am Ende gebraucht

static void becomeHelper()
{
	execl(helperPath, helperPath, helperJob, static_cast<char *>(nullptr));
}
#endif

static bool startHelper(const QString &helper)
{
#ifdef _WIN32
	// Bewusst nicht QProcess: das Hilfsprogramm wuerde offene Handles von OBS erben (z. B. das Log)
	// und damit selbst das Umbenennen des Konfigurationsordners blockieren.
	std::wstring cmd = QStringLiteral("\"%1\" \"%2\"")
				   .arg(QDir::toNativeSeparators(helper), QDir::toNativeSeparators(pendingRestoreJob))
				   .toStdWString();
	const std::wstring cwd = QDir::toNativeSeparators(QDir::tempPath()).toStdWString();
	STARTUPINFOW si{sizeof(si)};
	PROCESS_INFORMATION pi{};
	if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, cwd.c_str(), &si, &pi))
		return false;
	CloseHandle(pi.hProcess);
	CloseHandle(pi.hThread);
	return true;
#else
	// Erst wenn main() fertig ist und OBS alles gespeichert hat, tritt das Hilfsprogramm an seine Stelle.
	// Ein eigener Prozess wuerde in Flatpak zusammen mit OBS beendet. OBS entlaedt Module nie, der Code bleibt gueltig.
	QFile::setPermissions(helper, QFile::permissions(helper) | QFileDevice::ExeOwner);
	helperPath = strdup(helper.toUtf8().constData());
	helperJob = strdup(pendingRestoreJob.toUtf8().constData());
	return access(helperPath, X_OK) == 0 && std::atexit(becomeHelper) == 0;
#endif
}

static void launchHelper()
{
#ifdef _WIN32
	char *p = obs_module_file("obs-full-backup-restore.exe");
#else
	char *p = obs_module_file("obs-full-backup-restore");
#endif
	const QString helper = p ? QFileInfo(QString::fromUtf8(p)).absoluteFilePath() : QString();
	bfree(p);
	if (helper.isEmpty() || !startHelper(helper)) {
		blog(LOG_ERROR, "[%s] helper could not be started: %s", kPluginId, helper.toUtf8().constData());
		QFileInfo(pendingRestoreJob).dir().removeRecursively();
		QMessageBox::critical(nullptr, T("Title"), T("HelperFailed"));
	}
	pendingRestoreJob.clear();
}

static void onEvent(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
		cleanOldStaging(currentEnv());
		reportLastRestore();
#ifdef ENABLE_TEST_HOOK
		const QString b = qEnvironmentVariable("OFB_BACKUP"), r = qEnvironmentVariable("OFB_RESTORE");
		if (qEnvironmentVariableIsSet("OFB_SHOW"))
			showDialog();
		if (!b.isEmpty())
			showDialog()->startBackup(b);
		if (!r.isEmpty()) {
			qunsetenv("OFB_RESTORE"); // der Neustart erbt die Umgebung
			showDialog()->startRestore(r);
		}
#endif
	} else if (event == OBS_FRONTEND_EVENT_EXIT) {
		delete dialog;
		if (!pendingRestoreJob.isEmpty())
			launchHelper();
	}
}

bool obs_module_load(void)
{
	auto *action = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction(obs_module_text("Menu")));
	QObject::connect(action, &QAction::triggered, [] { showDialog(); });
	obs_frontend_add_event_callback(onEvent, nullptr);
	blog(LOG_INFO, "[%s] version %s loaded", kPluginId, PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onEvent, nullptr);
}

const char *obs_module_name(void)
{
	return "Backup Helper";
}
const char *obs_module_description(void)
{
	return "Backs up and restores all of OBS in one ZIP file";
}
