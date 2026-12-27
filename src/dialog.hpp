#pragma once
#include "restore.hpp"
#include <QDialog>
#include <QThread>

class QLabel;
class QProgressBar;
class QPushButton;

Env currentEnv();
QString T(const char *key);

class BackupDialog : public QDialog {
	Q_OBJECT
public:
	explicit BackupDialog(QWidget *parent);
	~BackupDialog() override;
	void startBackup(const QString &presetTarget = {});
	void startRestore(const QString &presetZip = {});

protected:
	void reject() override;

private:
	Env env;
	QPushButton *backupBtn, *restoreBtn, *closeBtn, *assetsBtn;
	QProgressBar *bar;
	QLabel *status, *assetsPath;
	QPushButton *changeBtn, *defaultBtn;
	QThread *thread = nullptr;
	std::atomic_bool cancel{false};

	void run(const char *statusKey, std::function<void()> work, std::function<void()> then);
	void setBusy(bool busy, const QString &text);
	void showAssets();
	bool chooseAssets();
	void setAssets(const QString &dir);
	Progress progress();
	void planned(const std::shared_ptr<BackupPlan> &plan, const QString &preset);
};
