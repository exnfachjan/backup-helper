#include "dialog.hpp"
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QVersionNumber>

extern QString pendingRestoreJob;

QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

static QString absolute(const QString &p)
{
	return QDir::cleanPath(QDir::current().absoluteFilePath(QDir::fromNativeSeparators(p)));
}

Env currentEnv()
{
	Env e;
	char *own = obs_module_config_path("");
	// <config>/obs-studio/plugin_config/obs-full-backup
	e.configRoot = QFileInfo(QFileInfo(absolute(QString::fromUtf8(own))).path()).path();
	bfree(own);
#ifdef Q_OS_LINUX
	e.installRoot = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../share/obs");
#else
	e.installRoot = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../.."); // macOS: OBS.app
#endif
	const bool portable = e.configRoot.startsWith(e.installRoot + "/", Qt::CaseInsensitive);

	// OBS erlaubt getrennte Orte fuer Szenen und Profile
	config_t *app = obs_frontend_get_app_config();
	auto location = [&](const char *key, const QString &sub) {
		const char *v = portable || !app ? nullptr : config_get_string(app, "Locations", key);
		const QString base = QString::fromUtf8(v ? v : "");
		if (!base.isEmpty() && QDir(base).exists())
			return absolute(base + "/obs-studio/" + sub);
		return e.configRoot + "/" + sub;
	};
	e.scenesRoot = location("SceneCollections", "basic/scenes");
	e.profilesRoot = location("Profiles", "basic/profiles");
	e.managerRoot = location("PluginManagerSettings", "plugin_manager");
#if defined(Q_OS_WIN)
	e.pluginsRoot = portable ? e.installRoot + "/plugins"
				 : QDir::fromNativeSeparators(qEnvironmentVariable("ProgramData")) + "/obs-studio/plugins";
#elif defined(Q_OS_MACOS)
	e.pluginsRoot = e.configRoot + "/plugins";
#else
	const QString data = qEnvironmentVariable("XDG_DATA_HOME", QDir::homePath() + "/.local/share");
	e.pluginsRoot = data + "/obs-studio/plugins";
	e.legacyPluginsRoot = e.configRoot + "/plugins";
#endif
	e.obsVersion = QString::fromUtf8(obs_get_version_string());
	e.customAssets = loadCustomAssets(e);
	return e;
}

static QString esc(const QString &s)
{
	return s.toHtmlEscaped();
}

static QString row(const char *key, const QString &value)
{
	return "<tr><td style='padding-right:16px'>" + esc(T(key)) + "</td><td><b>" + esc(value) + "</b></td></tr>";
}

static QString names(const QStringList &l)
{
	return l.isEmpty() ? T("None") : l.join(", ");
}

static QString limited(const char *key, const QStringList &l)
{
	if (l.isEmpty())
		return {};
	QString s = T(key) + "\n";
	for (int i = 0; i < l.size(); i++)
		s += "\n" + l[i];
	return s + "\n\n";
}

BackupDialog::BackupDialog(QWidget *parent) : QDialog(parent), env(currentEnv())
{
	setWindowTitle(T("Title"));
	setAttribute(Qt::WA_DeleteOnClose);
	setMinimumWidth(480);
	auto *box = new QVBoxLayout(this);
	box->setContentsMargins(20, 20, 20, 16);
	box->setSpacing(8);

	auto section = [&](const char *head, const char *text, const char *button) {
		auto *h = new QLabel(T(head));
		QFont f = h->font();
		f.setBold(true);
		f.setPointSizeF(f.pointSizeF() * 1.2);
		h->setFont(f);
		auto *t = new QLabel(T(text));
		t->setWordWrap(true);
		auto *b = new QPushButton(T(button));
		b->setAutoDefault(false);
		box->addWidget(h);
		box->addWidget(t);
		box->addWidget(b, 0, Qt::AlignLeft);
		return b;
	};
	backupBtn = section("BackupHead", "BackupText", "BackupButton");
	auto *hint = new QLabel(T("SecretHint"));
	hint->setWordWrap(true);
	hint->setEnabled(false);
	box->addWidget(hint);
	box->addSpacing(8);
	auto *lineW = new QFrame;
	lineW->setFrameShape(QFrame::HLine);
	box->addWidget(lineW);
	box->addSpacing(8);
	restoreBtn = section("RestoreHead", "RestoreText", "RestoreButton");
	box->addSpacing(8);

	// Medienordner
	auto *assetsHead = new QLabel(T("AssetsHead"));
	assetsPath = new QLabel;
	assetsPath->setWordWrap(true);
	assetsPath->setTextInteractionFlags(Qt::TextSelectableByMouse);
	auto small = [](const char *key) {
		auto *b = new QPushButton(T(key));
		b->setAutoDefault(false);
		return b;
	};
	changeBtn = small("ChangeAssets");
	defaultBtn = small("DefaultAssets");
	assetsBtn = small("OpenAssets");
	auto *folderRow = new QHBoxLayout;
	for (auto *b : {changeBtn, assetsBtn, defaultBtn})
		folderRow->addWidget(b);
	folderRow->addStretch();
	box->addWidget(assetsHead);
	box->addWidget(assetsPath);
	box->addLayout(folderRow);
	box->addSpacing(12);
	connect(changeBtn, &QPushButton::clicked, this, [this] { chooseAssets(); });
	connect(defaultBtn, &QPushButton::clicked, this, [this] { setAssets({}); });
	connect(assetsBtn, &QPushButton::clicked, this, [this] {
		QDir().mkpath(env.finalAssets());
		QDesktopServices::openUrl(QUrl::fromLocalFile(env.finalAssets()));
	});
	showAssets();

	status = new QLabel;
	status->setWordWrap(true);
	bar = new QProgressBar;
	bar->hide();
	box->addWidget(status);
	box->addWidget(bar);
	closeBtn = new QPushButton(T("Close"));
	closeBtn->setAutoDefault(false);
	box->addWidget(closeBtn, 0, Qt::AlignRight);

	connect(backupBtn, &QPushButton::clicked, this, [this] { startBackup(); });
	connect(restoreBtn, &QPushButton::clicked, this, [this] { startRestore(); });
	connect(closeBtn, &QPushButton::clicked, this, &BackupDialog::reject);
}

void BackupDialog::showAssets()
{
	assetsPath->setText(QDir::toNativeSeparators(env.finalAssets()));
	defaultBtn->setVisible(!env.customAssets.isEmpty());
}

void BackupDialog::setAssets(const QString &dir)
{
	try {
		saveCustomAssets(env.settingsFile(), dir);
		env.customAssets = dir;
	} catch (const Error &e) {
		QMessageBox::critical(this, T("Title"), T("Failed") + "\n\n" + e.text);
	}
	showAssets();
}

bool BackupDialog::chooseAssets()
{
	const QString start = env.customAssets.isEmpty()
				      ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
				      : env.customAssets;
	QString dir = QFileDialog::getExistingDirectory(this, T("ChooseAssets"), start);
	if (dir.isEmpty())
		return false;
	dir = QDir::cleanPath(dir);
	// Der Konfigurationsordner wird bei der Wiederherstellung ausgetauscht, dort ginge alles verloren
	const QString configBase = QFileInfo(env.configRoot).fileName().toLower();
	const QString parent = QFileInfo(env.configRoot).path().toLower() + "/" + configBase;
	const QString low = dir.toLower() + "/";
	if (dir.compare(env.assetsRoot(), Qt::CaseInsensitive) == 0) {
		setAssets({});
		return true;
	}
	if (low.startsWith(parent + "/") || low.startsWith(parent + ".")) {
		QMessageBox::warning(this, T("Title"), T("FOLDER_IN_CONFIG"));
		return false;
	}
	QTemporaryFile probe(dir + "/ofb-XXXXXX.tmp");
	if (!probe.open()) {
		QMessageBox::warning(this, T("Title"), T("FOLDER_NOT_WRITABLE"));
		return false;
	}
	setAssets(dir);
	return true;
}

BackupDialog::~BackupDialog()
{
	cancel = true;
	if (thread) {
		thread->wait();
		delete thread;
	}
}

void BackupDialog::reject()
{
	if (thread)
		cancel = true; // laufende Arbeit abbrechen, Fenster bleibt offen
	else
		QDialog::reject();
}

void BackupDialog::setBusy(bool busy, const QString &text)
{
	backupBtn->setEnabled(!busy);
	restoreBtn->setEnabled(!busy);
	changeBtn->setEnabled(!busy);
	defaultBtn->setEnabled(!busy);
	closeBtn->setText(T(busy ? "Cancel" : "Close"));
	bar->setVisible(busy);
	bar->setRange(0, 0);
	status->setText(text);
}

Progress BackupDialog::progress()
{
	return [this, last = -1](qint64 done, qint64 total) mutable {
		const int p = total > 0 ? int(std::min<qint64>(1000, done * 1000 / total)) : 0;
		if (p != last) {
			last = p;
			QMetaObject::invokeMethod(this, [this, p] {
				bar->setRange(0, 1000);
				bar->setValue(p);
			});
		}
		return !cancel;
	};
}

void BackupDialog::run(const char *statusKey, std::function<void()> work, std::function<void()> then)
{
	cancel = false;
	setBusy(true, T(statusKey));
	auto error = std::make_shared<QString>();
	auto stopped = std::make_shared<bool>(false);
	thread = QThread::create([work = std::move(work), error, stopped] {
		try {
			work();
		} catch (const Cancelled &) {
			*stopped = true;
		} catch (const Error &e) {
			*error = e.text;
		} catch (const std::exception &e) {
			*error = QString::fromUtf8(e.what());
		}
	});
	connect(thread, &QThread::finished, this, [this, error, stopped, then = std::move(then)] {
		thread->deleteLater();
		thread = nullptr;
		setBusy(false, *stopped ? T("Cancelled") : QString());
		if (!error->isEmpty()) {
			blog(LOG_ERROR, "[%s] %s", kPluginId, error->toUtf8().constData());
			QMessageBox::critical(this, T("Title"), T("Failed") + "\n\n" + T(error->toUtf8().constData()));
		} else if (!*stopped) {
			then();
		}
	});
	thread->start();
}

void BackupDialog::startBackup(const QString &preset)
{
	// Ungespeicherte Aenderungen auf die Platte bringen, bevor kopiert wird
	obs_frontend_save();
	if (config_t *c = obs_frontend_get_profile_config())
		config_save_safe(c, "tmp", nullptr);
	if (config_t *c = obs_frontend_get_user_config())
		config_save_safe(c, "tmp", nullptr);
	if (config_t *c = obs_frontend_get_app_config())
		config_save_safe(c, "tmp", nullptr);
	setBusy(true, T("Analyzing"));
	// obs_frontend_save reiht das Speichern nur ein, daher erst danach weitermachen
	QTimer::singleShot(200, this, [this, preset] {
		auto plan = std::make_shared<BackupPlan>();
		run("Analyzing", [this, plan] { *plan = planBackup(env, cancel); },
		    [this, plan, preset] { planned(plan, preset); });
	});
}

void BackupDialog::planned(const std::shared_ptr<BackupPlan> &plan, const QString &preset)
{
	QString target = preset;
	if (target.isEmpty()) {
		QMessageBox m(this);
		m.setWindowTitle(T("Title"));
		m.setTextFormat(Qt::RichText);
		m.setText("<p>" + esc(T("SummaryHead")) + "</p><table>" + row("Collections", names(plan->collections)) +
			  row("Profiles", names(plan->profiles)) + row("Plugins", names(plan->plugins)) +
			  row("Media", QString::number(plan->mediaCount)) +
			  row("Size", QLocale().formattedDataSize(plan->totalBytes)) + "</table>");
		const QString extra = limited("Missing", plan->missing) + limited("Skipped", plan->skipped);
		if (!extra.isEmpty()) {
			m.setIcon(QMessageBox::Warning);
			m.setInformativeText(esc(T(plan->missing.isEmpty() ? "Skipped" : "Missing")) + " <b>" +
					     QString::number(plan->missing.isEmpty() ? plan->skipped.size()
										     : plan->missing.size()) +
					     "</b>");
			m.setDetailedText(extra.trimmed());
		}
		auto *go = m.addButton(T("SaveAs"), QMessageBox::AcceptRole);
		m.addButton(T("Cancel"), QMessageBox::RejectRole);
		m.setDefaultButton(go);
		m.exec();
		if (m.clickedButton() != go)
			return;
		target = QFileDialog::getSaveFileName(
			this, T("SaveTitle"),
			QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/OBS-Backup-" +
				QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm") + ".zip",
			T("Filter"));
		if (target.isEmpty())
			return;
	}
	auto locked = std::make_shared<QStringList>();
	run("Writing", [this, plan, target, locked, p = progress()] { *locked = writeBackup(*plan, target, p); },
	    [this, target, locked, plan] {
		    // Gesperrte Browser-Datenbanken legt OBS selbst neu an, die muss niemand sehen
		    QStringList relevant;
		    const QString browser = QDir::toNativeSeparators(env.configRoot + "/plugin_config/obs-browser");
		    for (const QString &l : *locked) {
			    blog(LOG_WARNING, "[%s] locked: %s", kPluginId, l.toUtf8().constData());
			    if (!l.startsWith(browser, Qt::CaseInsensitive))
				    relevant << l;
		    }
		    blog(LOG_INFO, "[%s] backup: %d files, %d media, %d missing", kPluginId, int(plan->items.size()),
			 plan->mediaCount, int(plan->missing.size()));
		    status->setText(T("Done") + "\n" + QDir::toNativeSeparators(target));
#ifdef ENABLE_TEST_HOOK
		    if (qEnvironmentVariableIsSet("OFB_QUIT")) {
			    auto *main = static_cast<QWidget *>(obs_frontend_get_main_window());
			    QTimer::singleShot(500, main, [main] { main->close(); });
			    return;
		    }
#endif
		    if (!relevant.isEmpty())
			    QMessageBox::warning(this, T("Title"), limited("Locked", relevant).trimmed());
	    });
}

void BackupDialog::startRestore(const QString &preset)
{
	if (obs_frontend_streaming_active() || obs_frontend_recording_active() || obs_frontend_replay_buffer_active() ||
	    obs_frontend_virtualcam_active()) {
		QMessageBox::information(this, T("Title"), T("Busy"));
		return;
	}
	const QString zip = preset.isEmpty()
				    ? QFileDialog::getOpenFileName(
					      this, T("OpenTitle"),
					      QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
					      T("Filter"))
				    : preset;
	if (zip.isEmpty())
		return;
	QJsonObject m;
	try {
		m = readManifest(zip);
	} catch (const Error &e) {
		QMessageBox::critical(this, T("Title"),
				      T("Failed") + "\n\n" +
					      T(e.text.startsWith("ZIP") ? "NOT_A_BACKUP" : e.text.toUtf8().constData()));
		return;
	}
	while (preset.isEmpty()) {
		QMessageBox q(this);
		q.setWindowTitle(T("Title"));
		q.setIcon(QMessageBox::Warning);
		q.setTextFormat(Qt::RichText);
		auto list = [&](const char *k) { return names(m[k].toVariant().toStringList()); };
		q.setText("<p><b>" + esc(T("RestoreAsk")) + "</b></p><table>" +
			  row("Created", QLocale().toString(QDateTime::fromString(m["created"].toString(), Qt::ISODate),
							    QLocale::ShortFormat)) +
			  row("Collections", list("collections")) + row("Profiles", list("profiles")) +
			  row("Plugins", list("plugins")) + row("Media", QString::number(m["mediaCount"].toInt())) +
			  row("Size", QLocale().formattedDataSize(m["totalBytes"].toInteger())) +
			  row("AssetsHead", QDir::toNativeSeparators(env.finalAssets())) + "</table>");
		QString info = T("RestoreWarn");
		const QString from = m["obsVersion"].toString();
		if (QVersionNumber::fromString(from).majorVersion() != QVersionNumber::fromString(env.obsVersion).majorVersion())
			info += "\n\n" + T("NewerObs").arg(from, env.obsVersion);
		if (m["platform"].toString("windows") != kPlatform)
			info += "\n\n" + T("OtherPlatform");
		q.setInformativeText(esc(info).replace("\n", "<br>"));
		auto *go = q.addButton(T("RestoreNow"), QMessageBox::AcceptRole);
		auto *folder = q.addButton(T("ChangeAssets"), QMessageBox::ActionRole);
		q.setDefaultButton(q.addButton(T("Cancel"), QMessageBox::RejectRole));
		q.exec();
		if (q.clickedButton() == folder) {
			chooseAssets();
			continue; // mit neuem Ordner erneut zeigen
		}
		if (q.clickedButton() != go)
			return;
		break;
	}

	LaunchInfo l;
	l.pid = QCoreApplication::applicationPid();
#ifdef Q_OS_MACOS
	l.exe = env.installRoot;
#else
	l.exe = QCoreApplication::applicationFilePath();
#endif
	l.waitText = T("WaitClose");
	// Startoptionen wie --startstreaming duerfen nach der Wiederherstellung nicht erneut greifen
	static const QStringList allowed{"--portable", "-p", "--multi", "-m", "--verbose", "--disable-updater",
					 "--disable-missing-files-check", "--allow-opengl", "--always-on-top", "--steam"};
	for (const QString &a : QCoreApplication::arguments())
		if (allowed.contains(a))
			l.args << a;

	auto staged = std::make_shared<StagedRestore>();
	run("Extracting", [this, zip, l, staged, p = progress()] { *staged = stageRestore(zip, env, l, p); },
	    [this, staged] {
		    if (!pendingRestoreJob.isEmpty()) // vorher schon einmal vorbereitet, aber nicht beendet
			    QFileInfo(pendingRestoreJob).dir().removeRecursively();
		    pendingRestoreJob = staged->jobFile;
		    status->setText(T("Ready"));
		    auto *main = static_cast<QWidget *>(obs_frontend_get_main_window());
		    accept();
		    QTimer::singleShot(0, main, [main] { main->close(); });
	    });
}
