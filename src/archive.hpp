#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QSet>
#include <QString>
#include <functional>
#include <stdexcept>
#include <miniz.h>

struct Error : std::runtime_error {
	explicit Error(const QString &m) : std::runtime_error(m.toStdString()), text(m) {}
	QString text;
};
struct Cancelled : std::exception {};

// Meldet verarbeitete Bytes. Darf Cancelled werfen lassen: Rueckgabe false = abbrechen.
using ByteProgress = std::function<bool(qint64 delta)>;

class ZipWriter {
public:
	ZipWriter(const QString &path, bool zip64);
	~ZipWriter();
	// false = Datei nicht lesbar (gesperrt), Archiv bleibt gueltig
	bool addFile(const QString &name, const QString &source, const ByteProgress &progress);
	void addData(const QString &name, const QByteArray &data);
	void finish();

private:
	mz_zip_archive zip{};
	QFile file;
	bool open = false;
	[[noreturn]] void fail(const QString &what);
};

class ZipReader {
public:
	explicit ZipReader(const QString &path);
	~ZipReader();
	int count();
	struct Entry {
		QString name;
		qint64 size;
		bool dir;
		qint64 mtime;
		quint32 crc;
	};
	Entry entry(int i);
	QByteArray read(const QString &name);
	void extract(int i, const QString &target, const ByteProgress &progress);

private:
	mz_zip_archive zip{};
	QFile file;
};
