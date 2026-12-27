#include "archive.hpp"
#include <QFileInfo>
#include <QDir>

static size_t writeCb(void *op, mz_uint64 ofs, const void *buf, size_t n)
{
	auto *f = static_cast<QFile *>(op);
	if (f->pos() != qint64(ofs) && !f->seek(qint64(ofs)))
		return 0;
	const qint64 w = f->write(static_cast<const char *>(buf), qint64(n));
	return w < 0 ? 0 : size_t(w);
}

static size_t readCb(void *op, mz_uint64 ofs, void *buf, size_t n)
{
	auto *f = static_cast<QFile *>(op);
	if (f->pos() != qint64(ofs) && !f->seek(qint64(ofs)))
		return 0;
	const qint64 r = f->read(static_cast<char *>(buf), qint64(n));
	return r < 0 ? 0 : size_t(r);
}

struct Stream {
	QFile *file;
	const ByteProgress *progress;
	bool cancelled = false;
};

static size_t sourceCb(void *op, mz_uint64 ofs, void *buf, size_t n)
{
	auto *s = static_cast<Stream *>(op);
	const size_t r = readCb(s->file, ofs, buf, n);
	if (*s->progress && !(*s->progress)(qint64(r))) {
		s->cancelled = true;
		return 0;
	}
	return r;
}

static size_t sinkCb(void *op, mz_uint64 ofs, const void *buf, size_t n)
{
	auto *s = static_cast<Stream *>(op);
	const size_t w = writeCb(s->file, ofs, buf, n);
	if (*s->progress && !(*s->progress)(qint64(w))) {
		s->cancelled = true;
		return 0;
	}
	return w;
}

// Bereits komprimierte Formate nur ablegen, das spart viel Zeit
static mz_uint levelFor(const QString &name)
{
	static const QSet<QString> packed{"png", "jpg", "jpeg", "gif",  "webp", "mp4", "mkv", "mov",  "webm",
					  "avi", "mp3", "ogg",  "opus", "m4a",  "aac", "flac", "zip", "7z",
					  "rar", "ts",  "flv",  "woff", "woff2"};
	return packed.contains(QFileInfo(name).suffix().toLower()) ? MZ_NO_COMPRESSION : 5;
}

ZipWriter::ZipWriter(const QString &path, bool zip64) : file(path)
{
	if (!file.open(QIODevice::ReadWrite | QIODevice::Truncate))
		throw Error(QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
	zip.m_pWrite = writeCb;
	zip.m_pIO_opaque = &file;
	if (!mz_zip_writer_init_v2(&zip, 0, zip64 ? MZ_ZIP_FLAG_WRITE_ZIP64 : 0))
		fail("init");
	open = true;
}

ZipWriter::~ZipWriter()
{
	if (open)
		mz_zip_writer_end(&zip);
}

void ZipWriter::fail(const QString &what)
{
	QString msg = QString::fromUtf8(mz_zip_get_error_string(mz_zip_get_last_error(&zip)));
	if (file.error() != QFileDevice::NoError)
		msg = file.errorString();
	throw Error(QStringLiteral("ZIP: %1 (%2)").arg(msg, what));
}

void ZipWriter::addData(const QString &name, const QByteArray &data)
{
	time_t now = QDateTime::currentSecsSinceEpoch();
	if (!mz_zip_writer_add_mem_ex_v2(&zip, name.toUtf8().constData(), data.constData(), size_t(data.size()),
					 nullptr, 0, levelFor(name), 0, 0, &now, nullptr, 0, nullptr, 0))
		fail(name);
}

bool ZipWriter::addFile(const QString &name, const QString &source, const ByteProgress &progress)
{
	QFile in(source);
	if (!in.open(QIODevice::ReadOnly))
		return false;
	const QByteArray utf = name.toUtf8();
	// Vor 1980 kennt das ZIP-Format nicht
	time_t mtime = std::max<qint64>(QFileInfo(source).lastModified().toSecsSinceEpoch(), 315619200);
	const qint64 size = in.size();

	if (size <= 32 * 1024 * 1024) {
		// Klein genug fuer den Speicher: eine laufend beschriebene Datei kann das Archiv so nicht beschaedigen
		const QByteArray data = in.readAll();
		if (in.error() != QFileDevice::NoError)
			return false;
		if (!mz_zip_writer_add_mem_ex_v2(&zip, utf.constData(), data.constData(), size_t(data.size()), nullptr,
						 0, levelFor(name), 0, 0, &mtime, nullptr, 0, nullptr, 0))
			fail(name);
			if (progress && !progress(size))
			throw Cancelled();
		return true;
	}

	Stream s{&in, &progress};
	if (!mz_zip_writer_add_read_buf_callback(&zip, utf.constData(), sourceCb, &s, mz_uint64(size), &mtime, nullptr,
						 0, levelFor(name), nullptr, 0, nullptr, 0)) {
		if (s.cancelled)
			throw Cancelled();
		fail(name);
	}
	return true;
}

void ZipWriter::finish()
{
	if (!mz_zip_writer_finalize_archive(&zip))
		fail("finalize");
	mz_zip_writer_end(&zip);
	open = false;
	if (!file.flush())
		throw Error(file.errorString());
	file.close();
}

ZipReader::ZipReader(const QString &path) : file(path)
{
	if (!file.open(QIODevice::ReadOnly))
		throw Error(QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), file.errorString()));
	zip.m_pRead = readCb;
	zip.m_pIO_opaque = &file;
	if (!mz_zip_reader_init(&zip, mz_uint64(file.size()), 0))
		throw Error(QStringLiteral("ZIP: %1").arg(
			QString::fromUtf8(mz_zip_get_error_string(mz_zip_get_last_error(&zip)))));
}

ZipReader::~ZipReader()
{
	mz_zip_reader_end(&zip);
}

int ZipReader::count()
{
	return int(mz_zip_reader_get_num_files(&zip));
}

ZipReader::Entry ZipReader::entry(int i)
{
	mz_zip_archive_file_stat st;
	if (!mz_zip_reader_file_stat(&zip, mz_uint(i), &st))
		throw Error("ZIP: stat");
	// m_filename ist auf 512 Byte begrenzt, daher den Namen direkt holen
	QByteArray name(int(mz_zip_reader_get_filename(&zip, mz_uint(i), nullptr, 0)), '\0');
	mz_zip_reader_get_filename(&zip, mz_uint(i), name.data(), mz_uint(name.size()));
	return {QString::fromUtf8(name.constData()), qint64(st.m_uncomp_size), bool(st.m_is_directory),
		qint64(st.m_time), quint32(st.m_crc32)};
}

QByteArray ZipReader::read(const QString &name)
{
	size_t n = 0;
	void *p = mz_zip_reader_extract_file_to_heap(&zip, name.toUtf8().constData(), &n, 0);
	if (!p)
		return {};
	QByteArray out(static_cast<const char *>(p), qsizetype(n));
	mz_free(p);
	return out;
}

void ZipReader::extract(int i, const QString &target, const ByteProgress &progress)
{
	const Entry e = entry(i);
	QDir().mkpath(QFileInfo(target).path());
	QFile out(target);
	if (!out.open(QIODevice::ReadWrite | QIODevice::Truncate))
		throw Error(QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(target), out.errorString()));
	Stream s{&out, &progress};
	// miniz prueft dabei die CRC-Summe
	if (!mz_zip_reader_extract_to_callback(&zip, mz_uint(i), sinkCb, &s, 0)) {
		if (s.cancelled)
			throw Cancelled();
		throw Error(QStringLiteral("ZIP: %1 (%2)").arg(
			out.error() != QFileDevice::NoError
				? out.errorString()
				: QString::fromUtf8(mz_zip_get_error_string(mz_zip_get_last_error(&zip))),
			e.name));
	}
	if (!out.flush())
		throw Error(out.errorString());
	out.setFileTime(QDateTime::fromSecsSinceEpoch(e.mtime), QFileDevice::FileModificationTime);
}
