// Tauscht Konfiguration und Plugins aus, nachdem OBS beendet ist, und startet OBS neu.
// Windows: laeuft neben OBS und wartet auf dessen Ende.
// Linux/macOS: ersetzt den OBS-Prozess beim Beenden (execv), OBS hat dann schon alles gespeichert.
// Aufruf: obs-full-backup-restore [--plugins-only] <job.txt>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#endif
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using Job = std::map<std::string, std::string>; // UTF-8

#ifdef _WIN32
static std::wstring widen(const std::string &s)
{
	std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
	return w;
}
static fs::path toPath(const std::string &s)
{
	return widen(s);
}
static std::string text(const fs::path &p)
{
	const std::wstring w = p.wstring();
	std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr), '\0');
	WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
	return s;
}
#else
static fs::path toPath(const std::string &s)
{
	return s;
}
static std::string text(const fs::path &p)
{
	return p.string();
}
#endif

// Protokoll im Temp-Ordner, bei jedem Lauf neu
static void logLine(const std::string &line)
{
	std::error_code ec;
	static std::ofstream out(fs::temp_directory_path(ec) / "obs-full-backup-restore.log", std::ios::binary);
	const std::time_t t = std::time(nullptr);
	char stamp[16];
	std::strftime(stamp, sizeof(stamp), "%H:%M:%S ", std::localtime(&t));
	out << stamp << line << std::endl;
}

static Job readJob(const fs::path &p)
{
	Job j;
	std::ifstream in(p, std::ios::binary);
	for (std::string l; std::getline(in, l);)
		if (const auto e = l.find('='); e != l.npos)
			j[l.substr(0, e)] = l.substr(e + 1);
	return j;
}

static bool newerThan(const fs::path &a, const fs::path &b)
{
	std::error_code e1, e2;
	const auto x = fs::last_write_time(a, e1), y = fs::last_write_time(b, e2);
	return !e1 && !e2 && x > y + std::chrono::seconds(3);
}

struct CopyResult {
	bool denied = false, failed = false;
	bool ok() const { return !denied && !failed; }
	void note(const std::error_code &ec, const fs::path &p)
	{
		if (!ec)
			return;
		(ec == std::errc::permission_denied ? denied : failed) = true;
		logLine("copy error " + ec.message() + ": " + text(p));
	}
};

static void copyTree(const fs::path &from, const fs::path &to, CopyResult &r)
{
	std::error_code ec;
	if (fs::is_symlink(from)) {
		fs::create_directories(to.parent_path(), ec);
		fs::remove(to, ec);
		fs::copy_symlink(from, to, ec);
		r.note(ec, to);
		return;
	}
	if (!fs::is_directory(from)) {
		fs::create_directories(to.parent_path(), ec);
		r.note(ec, to);
#ifdef _WIN32
		if (!CopyFileW(from.c_str(), to.c_str(), FALSE))
			r.note(std::error_code(int(GetLastError()), std::system_category()), to);
#else
		// Neu anlegen statt ueberschreiben: macOS merkt sich Signaturen je Datei
		const auto time = fs::last_write_time(from, ec);
		fs::remove(to, ec);
		ec.clear();
		fs::copy_file(from, to, ec);
		r.note(ec, to);
		fs::last_write_time(to, time, ec);
#endif
		return;
	}
	fs::create_directories(to, ec);
	r.note(ec, to);
	ec.clear();
	for (const auto &e : fs::directory_iterator(from, ec))
		copyTree(e.path(), to / e.path().filename(), r);
	r.note(ec, from);
}

// Hauptdatei eines Plugins in allen Ablageformen von OBS
static std::vector<fs::path> binariesOf(const fs::path &name)
{
#if defined(_WIN32)
	fs::path lib = name;
	lib += ".dll";
	return {lib, fs::path("bin/64bit") / lib};
#elif defined(__APPLE__)
	fs::path lib = name;
	lib += ".so";
	return {fs::path("Contents/MacOS") / name.stem(), fs::path("bin") / lib};
#else
	fs::path lib = name;
	lib += ".so";
	return {lib, fs::path("bin/64bit") / lib};
#endif
}

// Ein am Ziel bereits neueres Plugin bleibt vollstaendig unangetastet
static void installFolder(const fs::path &from, const fs::path &to, const std::string &own, CopyResult &r)
{
	std::error_code ec;
	if (to.empty() || !fs::is_directory(from, ec))
		return;
	for (const auto &e : fs::directory_iterator(from, ec)) {
		const fs::path name = e.path().filename();
		bool skip = text(name) == own || text(name) == own + ".plugin";
		for (const auto &b : binariesOf(name))
			skip = skip || newerThan(to / name / b, e.path() / b);
		if (!skip)
			copyTree(e.path(), to / name, r);
	}
}

static CopyResult installPlugins(Job &j)
{
	CopyResult r;
	const fs::path staging = toPath(j["staging"]);
	installFolder(staging / "plugins", toPath(j["plugins"]), j["plugin"], r);
	installFolder(staging / "plugins-legacy", toPath(j["plugins_legacy"]), j["plugin"], r);
#ifdef _WIN32
	std::error_code ec;
	const fs::path install = toPath(j["install"]), legacy = staging / "legacy";
	const fs::path bin = "obs-plugins/64bit", data = "data/obs-plugins";
	auto keep = [&](fs::path base) {
		base += ".dll";
		return newerThan(install / bin / base, legacy / bin / base);
	};
	if (fs::is_directory(legacy / bin, ec))
		for (const auto &e : fs::directory_iterator(legacy / bin, ec))
			if (!keep(e.is_directory() ? e.path().filename() : e.path().stem()))
				copyTree(e.path(), install / bin / e.path().filename(), r);
	if (fs::is_directory(legacy / data, ec))
		for (const auto &e : fs::directory_iterator(legacy / data, ec))
			if (!keep(e.path().filename()))
				copyTree(e.path(), install / data / e.path().filename(), r);
#endif
	return r;
}

// Virenscanner oder Browser-Unterprozesse halten Dateien unter Windows oft noch kurz fest
static bool renameRetry(const fs::path &from, const fs::path &to)
{
	for (int i = 0; i < 60; i++) {
		std::error_code ec;
		if (fs::exists(fs::symlink_status(to, ec)))
			return false;
		fs::rename(from, to, ec);
		if (!ec)
			return true;
		if (i % 10 == 0)
			logLine("rename error " + ec.message() + ": " + text(from) + " -> " + text(to));
#ifndef _WIN32
		if (i >= 6)
			return false;
#endif
		std::this_thread::sleep_for(std::chrono::milliseconds(500));
	}
	return false;
}

#ifdef _WIN32
static bool runElevated(const fs::path &job)
{
	std::wstring exe(32768, L'\0');
	exe.resize(GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size())));
	const std::wstring args = L"--plugins-only \"" + job.wstring() + L"\"";
	SHELLEXECUTEINFOW i{sizeof(i)};
	i.fMask = SEE_MASK_NOCLOSEPROCESS;
	i.lpVerb = L"runas";
	i.lpFile = exe.c_str();
	i.lpParameters = args.c_str();
	i.nShow = SW_HIDE;
	if (!ShellExecuteExW(&i) || !i.hProcess)
		return false;
	WaitForSingleObject(i.hProcess, INFINITE);
	DWORD code = 1;
	GetExitCodeProcess(i.hProcess, &code);
	CloseHandle(i.hProcess);
	return code == 0;
}

static bool waitForObs(Job &j)
{
	HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(std::stoul(j["pid"])));
	if (!h)
		return true;
	while (WaitForSingleObject(h, 120000) == WAIT_TIMEOUT)
		if (MessageBoxW(nullptr, widen(j["wait_text"]).c_str(), L"Backup Helper",
				MB_RETRYCANCEL | MB_ICONWARNING | MB_SETFOREGROUND) == IDCANCEL)
			return false;
	CloseHandle(h);
	return true;
}

static void startObs(Job &j)
{
	const fs::path exe = toPath(j["exe"]);
	std::wstring cmd = L"\"" + exe.wstring() + L"\" " + widen(j["args"]);
	const std::wstring cwd = exe.parent_path().wstring();
	STARTUPINFOW si{sizeof(si)};
	PROCESS_INFORMATION pi{};
	if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, cwd.c_str(), &si, &pi)) {
		CloseHandle(pi.hProcess);
		CloseHandle(pi.hThread);
	}
}
#else
static void startObs(Job &j)
{
	std::vector<std::string> a;
	std::istringstream in(j["args"]);
#ifdef __APPLE__
	a = {"/usr/bin/open", "-n", j["exe"], "--args"}; // exe ist hier das App-Paket
#else
	a = {j["exe"]};
#endif
	for (std::string s; in >> s;)
		a.push_back(s);
	std::vector<char *> argv;
	for (auto &s : a)
		argv.push_back(s.data());
	argv.push_back(nullptr);
	execv(argv[0], argv.data());
	logLine("OBS could not be started: " + a[0]);
}
#endif

static int run(const std::vector<fs::path> &args)
{
	const bool pluginsOnly = args.size() == 2 && args[0] == "--plugins-only";
	if (args.size() != 1 && !pluginsOnly)
		return 2;
	const fs::path jobPath = args.back();
	Job j = readJob(jobPath);
	for (const char *k : {"pid", "staging", "config", "safety", "plugins", "install", "exe", "plugin"})
		if (j[k].empty())
			return 2;
	if (pluginsOnly)
		return installPlugins(j).ok() ? 0 : 1;

#ifdef _WIN32
	if (!waitForObs(j))
		return 1;
#endif
	logLine("OBS closed");
	const fs::path config = toPath(j["config"]), safety = toPath(j["safety"]), staging = toPath(j["staging"]);
	std::error_code ec;
	const bool hadConfig = fs::exists(config, ec);
	bool ok = !hadConfig || renameRetry(config, safety);
	if (ok && !renameRetry(staging / "config", config)) {
		ok = false;
		if (hadConfig)
			renameRetry(safety, config);
	}
	logLine(ok ? "configuration replaced" : "configuration unchanged");

	bool pluginsOk = true;
	if (ok) {
		// Unter macOS und Linux liegen installierte Plugins im Konfigurationsordner, auch dieses hier
		CopyResult kept;
		if (fs::exists(safety / "plugins", ec)) {
			fs::rename(safety / "plugins", config / "plugins", ec);
			if (ec)
				copyTree(safety / "plugins", config / "plugins", kept);
		}
		const CopyResult r = installPlugins(j);
		pluginsOk = r.ok() && kept.ok();
#ifdef _WIN32
		if (r.denied)
			pluginsOk = runElevated(jobPath);
#endif
		logLine(pluginsOk ? "plugins ok" : "plugins failed");
	}

	// Das Plugin zeigt das Ergebnis beim naechsten Start an
	const fs::path own = config / "plugin_config" / toPath(j["plugin"]);
	fs::create_directories(own, ec);
	std::ofstream out(own / "last-restore.txt", std::ios::binary);
	out << "config=" << (ok ? "ok" : "failed") << "\nplugins=" << (pluginsOk ? "ok" : "failed")
	    << "\nsafety=" << (ok && hadConfig ? text(safety) : "") << "\n";
	out.close();

	// Nur den selbst angelegten Zwischenordner entfernen
	if (text(staging.filename()).find(".restore-") != std::string::npos)
		fs::remove_all(staging, ec);
	startObs(j);
	return ok ? 0 : 1;
}

#ifdef _WIN32
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	int argc = 0;
	LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	return run(std::vector<fs::path>(argv + 1, argv + argc));
}
#else
int main(int argc, char **argv)
{
	// Von OBS geerbtes loswerden: offene Dateien, Netzwerk-Ports (WebSocket) und Signal-Einstellungen
	const long max = std::min<long>(sysconf(_SC_OPEN_MAX) > 0 ? sysconf(_SC_OPEN_MAX) : 1024, 65536);
	for (int fd = 3; fd < max; fd++)
		close(fd);
	sigset_t none;
	sigemptyset(&none);
	sigprocmask(SIG_SETMASK, &none, nullptr);
	for (int s : {SIGPIPE, SIGINT, SIGTERM, SIGHUP, SIGCHLD})
		signal(s, SIG_DFL);
	if (chdir("/") != 0)
		return 2;
	return run(std::vector<fs::path>(argv + 1, argv + argc));
}
#endif
