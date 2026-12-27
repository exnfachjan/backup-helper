#include "rewrite.hpp"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUrl>

#ifdef Q_OS_LINUX
static constexpr bool kCaseSensitive = true;
#else
static constexpr bool kCaseSensitive = false;
#endif

bool isWindowsPath(const QString &s)
{
	if (s.size() < 3)
		return false;
	if (s[0].isLetter() && s[0].unicode() < 128 && s[1] == ':' && (s[2] == '/' || s[2] == '\\'))
		return true;
	return s.startsWith("\\\\") && s.size() > 5 && s[2].isLetterOrNumber() && s.indexOf('\\', 3) > 0;
}

bool isAbsPath(const QString &s)
{
	if (s.size() < 3 || s.size() > 2000 || s.contains('\n') || s.contains('\r'))
		return false;
	return isWindowsPath(s) || (s[0] == '/' && s[1] != '/' && !s[1].isSpace());
}

QString toSlashes(const QString &s)
{
	QString r = s;
	return isWindowsPath(s) ? r.replace('\\', '/') : r;
}

QString pathKey(const QString &path)
{
	const bool win = isWindowsPath(path) || isWindowsPath(path + "/"); // auch "C:"
	QString p = QDir::cleanPath(toSlashes(path));
	while (p.size() > 1 && p.endsWith('/'))
		p.chop(1);
	return win || !kCaseSensitive ? p.toLower() : p;
}

bool isUnder(const QString &path, const QString &root)
{
	if (root.isEmpty())
		return false;
	const QString p = pathKey(path), r = pathKey(root);
	return p == r || p.startsWith(r + '/');
}

static QString mapUrl(const QString &url, const PathFn &fn)
{
	const qsizetype start = url.indexOf('/', 5) + 3; // hinter file:///
	qsizetype end = url.size();
	for (QChar c : {QChar('?'), QChar('#')}) {
		const qsizetype i = url.indexOf(c, start);
		if (i >= 0)
			end = std::min(end, i);
	}
	// file:///C:/..., file:///home/... oder file:////home/...
	QString local = QUrl::fromPercentEncoding(url.mid(start, end - start).toUtf8());
	if (!isWindowsPath(local) && !local.startsWith('/'))
		local.prepend('/');
	if (!isAbsPath(local))
		return url;
	const auto r = fn(toSlashes(local));
	if (!r)
		return url;
	return QString::fromLatin1(QUrl::fromLocalFile(*r).toEncoded()) + url.mid(end);
}

QString mapFileUrls(const QString &s, const PathFn &fn)
{
	static const QRegularExpression rx(R"(file:///[^\s"'<>)\\]+)", QRegularExpression::CaseInsensitiveOption);
	QString out;
	qsizetype last = 0;
	auto it = rx.globalMatch(s);
	while (it.hasNext()) {
		const auto m = it.next();
		out += s.mid(last, m.capturedStart() - last) + mapUrl(m.captured(), fn);
		last = m.capturedEnd();
	}
	return last ? out + s.mid(last) : s;
}

QString mapString(const QString &s, const PathFn &fn)
{
	if (s.size() < 4)
		return s;
	if (isAbsPath(s)) {
		const auto r = fn(toSlashes(s));
		if (!r)
			return s;
		return s.contains('\\') ? QDir::toNativeSeparators(*r) : *r;
	}
	const QChar a = s.front(), z = s.back();
	if ((a == '{' && z == '}') || (a == '[' && z == ']')) {
		// JSON als Text, z. B. die Browser-Docks in user.ini
		if (const auto r = rewriteJson(s.toUtf8(), fn))
			return QString::fromUtf8(*r);
	}
	if (s.startsWith("file:///", Qt::CaseInsensitive) && !s.contains('\n'))
		return mapUrl(s, fn);
	return s.contains("file:///", Qt::CaseInsensitive) ? mapFileUrls(s, fn) : s;
}

std::optional<QByteArray> rewriteJson(const QByteArray &json, const PathFn &fn)
{
	QJsonParseError err;
	QJsonDocument::fromJson(json, &err);
	if (err.error != QJsonParseError::NoError)
		return std::nullopt;

	QByteArray out;
	out.reserve(json.size() + 1024);
	qsizetype i = 0;
	const qsizetype n = json.size();
	while (i < n) {
		if (json[i] != '"') {
			out += json[i++];
			continue;
		}
		const qsizetype start = i++;
		while (i < n && json[i] != '"')
			i += json[i] == '\\' ? 2 : 1;
		const QByteArray token = json.mid(start, ++i - start);
		qsizetype j = i;
		while (j < n && isspace(uchar(json[j])))
			j++;
		const bool isKey = j < n && json[j] == ':';
		if (isKey || !(token.contains('/') || token.contains("\\\\"))) {
			out += token;
			continue;
		}
		const QString value = QJsonDocument::fromJson('[' + token + ']')[0].toString();
		const QString mapped = mapString(value, fn);
		if (mapped == value) {
			out += token;
			continue;
		}
		out += '"';
		for (const char c : mapped.toUtf8()) {
			if (c == '"' || c == '\\')
				(out += '\\') += c;
			else if (c == '\n')
				out += "\\n";
			else if (uchar(c) < 0x20)
				out += "\\u00" + QByteArray::number(uchar(c), 16).rightJustified(2, '0');
			else
				out += c;
		}
		out += '"';
	}
	return out;
}

QByteArray rewriteIni(const QByteArray &ini, const IniFn &fn)
{
	QByteArray out;
	out.reserve(ini.size() + 256);
	qsizetype pos = 0;
	while (pos < ini.size()) {
		qsizetype nl = ini.indexOf('\n', pos);
		const qsizetype next = nl < 0 ? ini.size() : nl + 1;
		qsizetype end = nl < 0 ? ini.size() : nl;
		if (end > pos && ini[end - 1] == '\r')
			end--;
		const QByteArray line = ini.mid(pos, end - pos);
		const qsizetype eq = line.indexOf('=');
		QByteArray result = line;
		if (eq > 0 && line[0] != '#' && line[0] != '[') {
			const QString key = QString::fromUtf8(line.left(eq)).trimmed();
			// gleiche Maskierung wie config-file.c in libobs
			QByteArray raw;
			for (qsizetype i = eq + 1; i < line.size(); i++) {
				const char c = line[i], d = i + 1 < line.size() ? line[i + 1] : 0;
				if (c == '\\' && (d == '\\' || d == 'r' || d == 'n')) {
					raw += d == '\\' ? '\\' : d == 'r' ? '\r' : '\n';
					i++;
				} else {
					raw += c;
				}
			}
			const QString value = QString::fromUtf8(raw);
			const QString mapped = mapString(value, [&](const QString &p) { return fn(key, p); });
			if (mapped != value) {
				QByteArray esc = mapped.toUtf8();
				esc.replace("\\", "\\\\").replace("\r", "\\r").replace("\n", "\\n");
				result = line.left(eq + 1) + esc;
			}
		}
		out += result + ini.mid(end, next - end);
		pos = next;
	}
	return out;
}
