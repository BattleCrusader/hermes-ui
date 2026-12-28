// Copyright 2026 The Hermes Qt Spike Authors.

#include "src/markdown.h"

#include <QDir>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>  // NOLINT(build/include_order): Qt is an "other library".
#include <QUrl>
#include <algorithm>
#include <vector>

namespace hermes::ui {
namespace {

QString EscapeHtml(const QString& text) {
  QString escaped;
  escaped.reserve(text.size());
  for (const QChar character : text) {
    switch (character.unicode()) {
      case '&':
        escaped += QStringLiteral("&amp;");
        break;
      case '<':
        escaped += QStringLiteral("&lt;");
        break;
      case '>':
        escaped += QStringLiteral("&gt;");
        break;
      case '"':
        escaped += QStringLiteral("&quot;");
        break;
      default:
        escaped += character;
        break;
    }
  }
  return escaped;
}

bool IsRule(const QString& line) {
  const QString trimmed = line.trimmed();
  if (trimmed.size() < 3) {
    return false;
  }
  const QChar marker = trimmed.at(0);
  if (marker != QLatin1Char('-') && marker != QLatin1Char('*') &&
      marker != QLatin1Char('_')) {
    return false;
  }
  for (const QChar character : trimmed) {
    if (character != marker && character != QLatin1Char(' ')) {
      return false;
    }
  }
  return true;
}

QStringList TableCells(const QString& line) {
  QString trimmed = line.trimmed();
  if (trimmed.startsWith(QLatin1Char('|'))) {
    trimmed.remove(0, 1);
  }
  if (trimmed.endsWith(QLatin1Char('|'))) {
    trimmed.chop(1);
  }
  QStringList cells = trimmed.split(QLatin1Char('|'));
  for (QString& cell : cells) {
    cell = cell.trimmed();
  }
  return cells;
}

bool IsTableDelimiter(const QString& line) {
  if (!line.contains(QLatin1Char('|')) && !line.contains(QLatin1Char('-'))) {
    return false;
  }
  const QStringList cells = TableCells(line);
  if (cells.isEmpty()) {
    return false;
  }
  for (const QString& cell : cells) {
    const QString trimmed = cell.trimmed();
    if (trimmed.isEmpty()) {
      return false;
    }
    QString dashes = trimmed;
    if (dashes.startsWith(QLatin1Char(':'))) {
      dashes.remove(0, 1);
    }
    if (dashes.endsWith(QLatin1Char(':'))) {
      dashes.chop(1);
    }
    if (dashes.size() < 3) {
      return false;
    }
    for (const QChar character : dashes) {
      if (character != QLatin1Char('-')) {
        return false;
      }
    }
  }
  return true;
}

QString TableHtml(const QStringList& header, const QStringList& alignments,
                  const std::vector<QStringList>& rows) {
  QString html = QStringLiteral(
      "<table cellspacing=\"0\" cellpadding=\"0\" width=\"100%\" "
      "style=\"border-collapse:collapse;margin:2px 0 4px 0;\">");
  const auto alignment = [&alignments](int column) {
    if (column < 0 || column >= alignments.size()) {
      return QStringLiteral("left");
    }
    if (alignments.at(column) == QStringLiteral("center")) {
      return QStringLiteral("center");
    }
    if (alignments.at(column) == QStringLiteral("right")) {
      return QStringLiteral("right");
    }
    return QStringLiteral("left");
  };
  html += QStringLiteral("<tr>");
  for (int column = 0; column < header.size(); ++column) {
    html += QStringLiteral(
                "<th align=\"%1\" style=\"background-color:"
                "rgba(127,127,127,0.10);border-bottom:1px solid "
                "rgba(127,127,127,0.32);padding:6px 9px;\">%2</th>")
                .arg(alignment(column), InlineHtml(header.at(column)));
  }
  html += QStringLiteral("</tr>");
  for (const QStringList& row : rows) {
    html += QStringLiteral("<tr>");
    for (int column = 0; column < header.size(); ++column) {
      const QString cell = column < row.size() ? row.at(column) : QString();
      html += QStringLiteral(
                  "<td align=\"%1\" style=\"border-bottom:1px solid "
                  "rgba(127,127,127,0.22);padding:6px 9px;\">%2</td>")
                  .arg(alignment(column), InlineHtml(cell));
    }
    html += QStringLiteral("</tr>");
  }
  html += QStringLiteral("</table>");
  return html;
}

// A standalone image line. Returns false when the line is prose that merely
// mentions an image.
bool ParseImage(const QString& line, QString* alt, QString* source,
                QString* title) {
  const QRegularExpression markdown(QStringLiteral(
      R"(^!\[([^\]]*)\]\(\s*([^\s\)]+)(?:\s+["']([^"']*)["'])?\s*\)\s*$)"));
  const QRegularExpressionMatch match = markdown.match(line.trimmed());
  if (match.hasMatch()) {
    *alt = match.captured(1).trimmed();
    *source = match.captured(2).trimmed();
    *title = match.captured(3).trimmed();
    return !source->isEmpty();
  }
  const QRegularExpression html(QStringLiteral(R"(^<img\s+([^>]+)>\s*$)"),
                                QRegularExpression::CaseInsensitiveOption);
  const QRegularExpressionMatch html_match = html.match(line.trimmed());
  if (!html_match.hasMatch()) {
    return false;
  }
  const QRegularExpression attribute(
      QStringLiteral(R"((src|alt|title)\s*=\s*["']([^"']*)["'])"),
      QRegularExpression::CaseInsensitiveOption);
  QRegularExpressionMatchIterator attributes =
      attribute.globalMatch(html_match.captured(1));
  while (attributes.hasNext()) {
    const QRegularExpressionMatch item = attributes.next();
    const QString key = item.captured(1).toLower();
    if (key == QStringLiteral("src")) {
      *source = item.captured(2).trimmed();
    } else if (key == QStringLiteral("alt")) {
      *alt = item.captured(2).trimmed();
    } else if (key == QStringLiteral("title")) {
      *title = item.captured(2).trimmed();
    }
  }
  return !source->isEmpty();
}

QString ArtifactAttribute(const QString& text, const QString& key) {
  const QRegularExpression pattern(
      QStringLiteral(
          R"re((?:^|[\s{])%1\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s}]+)))re")
          .arg(QRegularExpression::escape(key)),
      QRegularExpression::CaseInsensitiveOption);
  const QRegularExpressionMatch match = pattern.match(text);
  if (!match.hasMatch()) {
    return QString();
  }
  for (int group = 1; group <= 3; ++group) {
    if (!match.captured(group).isEmpty()) {
      return match.captured(group).trimmed();
    }
  }
  return QString();
}

// `:::artifact path` / `:::artifact{src="path" title="chart.png"}` opens an
// embed. The body until `:::` is a caption. Returns the parsed block and the
// number of source lines consumed (including the closing marker).
int ParseArtifact(const QStringList& lines, int start, MessageBlock* block) {
  const QString trimmed = lines.at(start).trimmed();
  if (!trimmed.startsWith(QStringLiteral(":::artifact"))) {
    return 0;
  }
  QString rest = trimmed.mid(QStringLiteral(":::artifact").size()).trimmed();
  QString source = ArtifactAttribute(rest, QStringLiteral("src"));
  if (source.isEmpty()) {
    source = ArtifactAttribute(rest, QStringLiteral("path"));
  }
  QString title = ArtifactAttribute(rest, QStringLiteral("title"));
  if (title.isEmpty()) {
    title = ArtifactAttribute(rest, QStringLiteral("name"));
  }
  if (source.isEmpty()) {
    if (rest.startsWith(QLatin1Char('{'))) {
      return 0;
    }
    source = rest;
  }
  if (source.isEmpty()) {
    return 0;
  }
  QStringList caption;
  int cursor = start + 1;
  while (cursor < lines.size() &&
         lines.at(cursor).trimmed() != QStringLiteral(":::")) {
    caption.append(lines.at(cursor));
    ++cursor;
  }
  if (cursor >= lines.size()) {
    return 0;
  }
  block->kind = BlockKind::kArtifact;
  block->detail = source;
  block->language = title;
  block->text = caption.join(QLatin1Char('\n')).trimmed();
  if (block->text.isEmpty()) {
    block->text = title.isEmpty() ? source : title;
  }
  return cursor - start + 1;
}

QString AlignmentFor(const QString& cell) {
  const QString trimmed = cell.trimmed();
  const bool left = trimmed.startsWith(QLatin1Char(':'));
  const bool right = trimmed.endsWith(QLatin1Char(':'));
  if (left && right) {
    return QStringLiteral("center");
  }
  if (right) {
    return QStringLiteral("right");
  }
  return QStringLiteral("left");
}

// GFM's autolink literal: a bare URL becomes a link only when it carries a
// scheme or a www. prefix, so a file name in prose ("main.cc") stays text while
// "https://example.com" and "www.example.com" are clickable the way the desktop
// client renders them. Returns the index just past the URL, or `start` when the
// text there is not one; trailing sentence punctuation stays outside.
int BareUrlEnd(const QString& text, int start) {
  const QString head = text.mid(start, 8).toLower();
  const bool has_scheme = head.startsWith(QStringLiteral("http://")) ||
                          head.startsWith(QStringLiteral("https://"));
  if (!has_scheme && !head.startsWith(QStringLiteral("www."))) {
    return start;
  }
  if (start > 0) {
    const QChar previous = text.at(start - 1);
    if (previous.isLetterOrNumber() || previous == QLatin1Char('_') ||
        previous == QLatin1Char('/') || previous == QLatin1Char('.') ||
        previous == QLatin1Char('@') || previous == QLatin1Char('-')) {
      return start;
    }
  }
  int end = start;
  while (end < text.size()) {
    const QChar ch = text.at(end);
    const bool body = ch.isLetterOrNumber() ||
                      QStringLiteral("_-.~:/?#[]@!$&'()*+,;=%").contains(ch);
    if (!body) {
      break;
    }
    ++end;
  }
  while (end > start &&
         QStringLiteral(".,;:!?)]}\"'").contains(text.at(end - 1))) {
    --end;
  }
  // "https://" with nothing after it is not a link.
  const int prefix =
      has_scheme ? (head.startsWith(QStringLiteral("https://")) ? 8 : 7) : 4;
  if (end - start <= prefix) {
    return start;
  }
  return end;
}

// Extensions a reply can deliver with a `MEDIA:` tag (`MEDIA_DELIVERY_EXTS`
// in gateway/platforms/base.py, mirrored by the desktop's parts.ts). Sorted
// longest-first so `tiff` is never cut short as `tif`, and used to anchor the
// end of an unquoted path that may contain interior spaces.
const QStringList& MediaDeliveryExtensions() {
  static const QStringList extensions = []() {
    QStringList list = {QStringLiteral("png"),     QStringLiteral("jpg"),
                        QStringLiteral("jpeg"),    QStringLiteral("gif"),
                        QStringLiteral("webp"),    QStringLiteral("bmp"),
                        QStringLiteral("tiff"),    QStringLiteral("svg"),
                        QStringLiteral("mp4"),     QStringLiteral("mov"),
                        QStringLiteral("avi"),     QStringLiteral("mkv"),
                        QStringLiteral("webm"),    QStringLiteral("3gp"),
                        QStringLiteral("mp3"),     QStringLiteral("m2a"),
                        QStringLiteral("wav"),     QStringLiteral("ogg"),
                        QStringLiteral("opus"),    QStringLiteral("m4a"),
                        QStringLiteral("flac"),    QStringLiteral("pdf"),
                        QStringLiteral("docx"),    QStringLiteral("doc"),
                        QStringLiteral("odt"),     QStringLiteral("rtf"),
                        QStringLiteral("txt"),     QStringLiteral("md"),
                        QStringLiteral("epub"),    QStringLiteral("xlsx"),
                        QStringLiteral("xls"),     QStringLiteral("ods"),
                        QStringLiteral("csv"),     QStringLiteral("tsv"),
                        QStringLiteral("json"),    QStringLiteral("xml"),
                        QStringLiteral("yaml"),    QStringLiteral("yml"),
                        QStringLiteral("kmz"),     QStringLiteral("kml"),
                        QStringLiteral("geojson"), QStringLiteral("gpx"),
                        QStringLiteral("pptx"),    QStringLiteral("ppt"),
                        QStringLiteral("odp"),     QStringLiteral("key"),
                        QStringLiteral("zip"),     QStringLiteral("tar"),
                        QStringLiteral("gz"),      QStringLiteral("tgz"),
                        QStringLiteral("bz2"),     QStringLiteral("xz"),
                        QStringLiteral("7z"),      QStringLiteral("rar"),
                        QStringLiteral("apk"),     QStringLiteral("ipa"),
                        QStringLiteral("html"),    QStringLiteral("htm")};
    std::sort(list.begin(), list.end(), [](const QString& a, const QString& b) {
      return a.size() > b.size();
    });
    return list;
  }();
  return extensions;
}

QString MediaFileName(const QString& path) {
  const QString trimmed = path.trimmed();
  const int slash = std::max(trimmed.lastIndexOf(QLatin1Char('/')),
                             trimmed.lastIndexOf(QLatin1Char('\\')));
  const QString name = trimmed.mid(slash + 1);
  return name.isEmpty() ? trimmed : name;
}

QString MediaSuffix(const QString& path) {
  const QString name = MediaFileName(path);
  const int dot = name.lastIndexOf(QLatin1Char('.'));
  if (dot <= 0 || dot == name.size() - 1) {
    return {};
  }
  return name.mid(dot + 1).toLower();
}

// A capture names a deliverable when it carries a path separator, or a dot
// with a character after it (`report.md`, `.env`, `../a.png`). Anything else
// (`...`, a lone quote, a plain English word) stays prose: a dead link for a
// non-path is worse than no link.
bool IsPlausibleMediaPath(const QString& value) {
  if (value.contains(QLatin1Char('/')) || value.contains(QLatin1Char('\\'))) {
    return true;
  }
  for (int index = value.indexOf(QLatin1Char('.'));
       index >= 0 && index + 1 < value.size();
       index = value.indexOf(QLatin1Char('.'), index + 1)) {
    if (value.at(index + 1) != QLatin1Char('.')) {
      return true;
    }
  }
  return false;
}

QString MediaKindName(const QString& path) {
  const QString suffix = MediaSuffix(path);
  static const QSet<QString> images = {
      QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("jpeg"),
      QStringLiteral("jpg"), QStringLiteral("png"), QStringLiteral("svg"),
      QStringLiteral("webp")};
  if (images.contains(suffix)) {
    return QStringLiteral("Image");
  }
  static const QSet<QString> videos = {
      QStringLiteral("avi"), QStringLiteral("mkv"), QStringLiteral("mov"),
      QStringLiteral("mp4"), QStringLiteral("webm")};
  if (videos.contains(suffix)) {
    return QStringLiteral("Video");
  }
  static const QSet<QString> audio = {
      QStringLiteral("flac"), QStringLiteral("m4a"),  QStringLiteral("mp3"),
      QStringLiteral("ogg"),  QStringLiteral("opus"), QStringLiteral("wav")};
  if (audio.contains(suffix)) {
    return QStringLiteral("Audio");
  }
  return QStringLiteral("File");
}

// The link text the desktop's mediaDisplayLabel produces: the file's kind and
// name, never the raw percent-encoded path.
QString MediaDisplayLabel(const QString& path) {
  return QStringLiteral("%1: %2").arg(MediaKindName(path), MediaFileName(path));
}

QString MediaAnchorHtml(const QString& path) {
  return QStringLiteral(
             "<a href=\"#media:%1\" style=\"color:#4C8DFF;"
             "text-decoration:none;\">%2</a>")
      .arg(QString::fromLatin1(QUrl::toPercentEncoding(path)),
           EscapeHtml(MediaDisplayLabel(path)));
}

// Parses the `MEDIA:<value>` tag starting at `start` (its `M`). The value can
// be quoted (`MEDIA:"/odd name.md"`, `MEDIA:'/a.md'`, ``MEDIA:`/a.md` ``,
// quotes stripped) or bare; a bare unquoted path keeps interior spaces when it
// ends on a known delivery extension, and sheds trailing sentence punctuation
// that belongs to the prose. Returns the index just past the tag and writes the
// path, or -1 when the text there is not a deliverable path.
int MediaTagEnd(const QString& text, int start, QString* path) {
  if (text.mid(start, 6) != QStringLiteral("MEDIA:")) {
    return -1;
  }
  int cursor = start + 6;
  while (cursor < text.size() && (text.at(cursor) == QLatin1Char(' ') ||
                                  text.at(cursor) == QLatin1Char('\t'))) {
    ++cursor;
  }
  if (cursor >= text.size()) {
    return -1;
  }
  const QChar quote = text.at(cursor);
  if (quote == QLatin1Char('"') || quote == QLatin1Char('\'') ||
      quote == QLatin1Char('`')) {
    const int close = text.indexOf(quote, cursor + 1);
    if (close < 0) {
      return -1;
    }
    const QString value = text.mid(cursor + 1, close - cursor - 1).trimmed();
    if (!IsPlausibleMediaPath(value)) {
      return -1;
    }
    if (path != nullptr) {
      *path = value;
    }
    return close + 1;
  }

  int line_end = text.indexOf(QLatin1Char('\n'), cursor);
  if (line_end < 0) {
    line_end = static_cast<int>(text.size());
  }
  int end = -1;
  const QChar first = text.at(cursor);
  const bool anchored = first == QLatin1Char('/') ||
                        (first == QLatin1Char('~') &&
                         text.mid(cursor, 2) == QStringLiteral("~/")) ||
                        (first.isLetter() && cursor + 2 < line_end &&
                         (text.at(cursor + 1) == QLatin1Char(':') ||
                          text.mid(cursor + 1, 2) == QStringLiteral(":\\") ||
                          text.mid(cursor + 1, 2) == QStringLiteral(":/")));
  if (anchored) {
    for (int dot = cursor; dot < line_end && end < 0; ++dot) {
      if (text.at(dot) != QLatin1Char('.')) {
        continue;
      }
      for (const QString& extension : MediaDeliveryExtensions()) {
        const int after = dot + 1 + static_cast<int>(extension.size());
        if (after > line_end ||
            text.mid(dot + 1, extension.size()).toLower() != extension) {
          continue;
        }
        const QChar next =
            after < text.size() ? text.at(after) : QChar(QLatin1Char('\0'));
        const bool delimiter =
            after >= line_end || next == QLatin1Char(' ') ||
            next == QLatin1Char('\t') || next == QLatin1Char('\n') ||
            next == QLatin1Char('`') || next == QLatin1Char('"') ||
            next == QLatin1Char('\'') || next == QLatin1Char('*') ||
            next == QLatin1Char('_') || next == QLatin1Char(',') ||
            next == QLatin1Char(';') || next == QLatin1Char(':') ||
            next == QLatin1Char(')') || next == QLatin1Char(']') ||
            next == QLatin1Char('}') ||
            text.mid(after, 6) == QStringLiteral("MEDIA:");
        if (delimiter) {
          end = after;
        }
        break;
      }
    }
  }
  if (end < 0) {
    end = cursor;
    while (end < text.size() && !text.at(end).isSpace() &&
           text.at(end) != QLatin1Char('`') &&
           text.at(end) != QLatin1Char('"')) {
      ++end;
    }
  }
  if (end <= cursor) {
    return -1;
  }
  QString value = text.mid(cursor, end - cursor);
  while (!value.isEmpty() &&
         QStringLiteral(".,;:!?").contains(value.at(value.size() - 1))) {
    const QString shorter = value.left(value.size() - 1);
    if (!IsPlausibleMediaPath(shorter)) {
      break;
    }
    value = shorter;
    --end;
  }
  if (!IsPlausibleMediaPath(value)) {
    return -1;
  }
  if (path != nullptr) {
    *path = value;
  }
  return end;
}

}  // namespace

QString InlineHtml(const QString& text) {
  QString html;
  html.reserve(text.size() + 24);
  bool bold = false;
  bool italic = false;
  bool strike = false;

  for (int index = 0; index < text.size();) {
    if (text.at(index) == '`') {
      const int end = text.indexOf('`', index + 1);
      if (end > index) {
        // Replies often wrap the tag in inline code to keep the path tidy
        // (`` `MEDIA:/a.png` ``). The desktop's renderMediaTags still delivers
        // it as a link, so the code span is only taken when it is not a tag.
        QString media_path;
        if (text.mid(index + 1, 6) == QStringLiteral("MEDIA:") &&
            MediaTagEnd(text, index + 1, &media_path) == end) {
          html += MediaAnchorHtml(media_path);
          index = end + 1;
          continue;
        }
        html += QStringLiteral(
            "<span style=\"font-family:'JetBrains Mono';"
            "font-size:12px;background-color:rgba(127,127,127,0.14);"
            "padding:1px 3px;\">");
        html += EscapeHtml(text.mid(index + 1, end - index - 1));
        html += QStringLiteral("</span>");
        index = end + 1;
        continue;
      }
    }
    // `MEDIA:<path>` is how a reply hands over a delivered file. Render the tag
    // as a link to `#media:<encoded path>` (the desktop's renderMediaTags), so
    // the file is one click away instead of raw tag text. The block text keeps
    // the original tag, so copying the reply still yields what the agent wrote.
    if (text.at(index) == QLatin1Char('M') &&
        text.mid(index, 6) == QStringLiteral("MEDIA:") &&
        (index == 0 || !(text.at(index - 1).isLetterOrNumber() ||
                         text.at(index - 1) == QLatin1Char('_')))) {
      QString media_path;
      const int media_end = MediaTagEnd(text, index, &media_path);
      if (media_end > index) {
        html += MediaAnchorHtml(media_path);
        index = media_end;
        continue;
      }
    }
    if (text.mid(index, 2) == QStringLiteral("**")) {
      bold = !bold;
      html += bold ? QStringLiteral("<b>") : QStringLiteral("</b>");
      index += 2;
      continue;
    }
    if (text.mid(index, 2) == QStringLiteral("~~")) {
      strike = !strike;
      html += strike ? QStringLiteral("<s>") : QStringLiteral("</s>");
      index += 2;
      continue;
    }
    if (text.at(index) == '$') {
      const int end = text.indexOf(QLatin1Char('$'), index + 1);
      if (end > index + 1) {
        const QString formula = text.mid(index + 1, end - index - 1);
        if (!formula.trimmed().isEmpty() &&
            !formula.contains(QLatin1Char('\n'))) {
          html += QStringLiteral(
                      "<span style=\"font-family:'JetBrains Mono';"
                      "font-style:italic;background-color:rgba(127,127,127,"
                      "0.12);\">%1</span>")
                      .arg(EscapeHtml(formula));
          index = end + 1;
          continue;
        }
      }
    }
    // Only a candidate's first character can start a bare URL. Testing it
    // before calling BareUrlEnd keeps its QString::mid off the per-character
    // hot path: it ran on every character of every rebuild otherwise.
    const QChar lead = text.at(index);
    if (lead == QLatin1Char('h') || lead == QLatin1Char('H') ||
        lead == QLatin1Char('w') || lead == QLatin1Char('W')) {
      const int url_end = BareUrlEnd(text, index);
      if (url_end > index) {
        const QString token = text.mid(index, url_end - index);
        const QString href = token.contains(QStringLiteral("://"))
                                 ? token
                                 : QStringLiteral("https://") + token;
        html += QStringLiteral(
                    "<a href=\"%1\" style=\"color:#4C8DFF;"
                    "text-decoration:none;\">%2</a>")
                    .arg(EscapeHtml(href), EscapeHtml(token));
        index = url_end;
        continue;
      }
    }
    if (text.at(index) == '[') {
      const int close = text.indexOf(QStringLiteral("]("), index + 1);
      if (close > index) {
        const int end = text.indexOf(QLatin1Char(')'), close + 2);
        if (end > close) {
          const QString label = text.mid(index + 1, close - index - 1);
          const QString url = text.mid(close + 2, end - close - 2).trimmed();
          if (!url.isEmpty()) {
            html += QStringLiteral(
                        "<a href=\"%1\" style=\"color:#4C8DFF;"
                        "text-decoration:none;\">%2</a>")
                        .arg(EscapeHtml(url), InlineHtml(label));
            index = end + 1;
            continue;
          }
        }
      }
    }
    if (text.at(index) == '[') {
      const int close = text.indexOf(QLatin1Char(']'), index + 1);
      if (close > index) {
        const QString citation = text.mid(index + 1, close - index - 1);
        const bool numeric = !citation.isEmpty() &&
                             std::all_of(citation.cbegin(), citation.cend(),
                                         [](QChar ch) { return ch.isDigit(); });
        if (numeric || citation.startsWith(QLatin1Char('@')) ||
            citation.startsWith(QLatin1Char('^'))) {
          QString label = citation;
          if (label.startsWith(QLatin1Char('^')) ||
              label.startsWith(QLatin1Char('@'))) {
            label.remove(0, 1);
          }
          html += QStringLiteral(
                      "<sup><a href=\"citation:%1\" style=\"color:#4C8DFF;"
                      "text-decoration:none;\">[%2]</a></sup>")
                      .arg(EscapeHtml(citation), EscapeHtml(label));
          index = close + 1;
          continue;
        }
      }
    }
    if (text.at(index) == '*') {
      // A leading `* ` is a list marker, not emphasis. Without this, a prompt
      // written as `* item` lost its star and rendered the item in italics.
      const bool leading_bullet =
          (index == 0 || text.at(index - 1) == QLatin1Char('\n')) &&
          index + 1 < text.size() && text.at(index + 1).isSpace();
      if (leading_bullet) {
        html += QLatin1Char('*');
        ++index;
        continue;
      }
      italic = !italic;
      html += italic ? QStringLiteral("<i>") : QStringLiteral("</i>");
      ++index;
      continue;
    }
    html += EscapeHtml(QString(text.at(index)));
    ++index;
  }
  // Never leave unclosed emphasis behind when a stream ends mid-token.
  if (bold) {
    html += QStringLiteral("</b>");
  }
  if (italic) {
    html += QStringLiteral("</i>");
  }
  if (strike) {
    html += QStringLiteral("</s>");
  }
  return html;
}

namespace {

bool IsPlainTextFence(const QString& language) {
  const QString normalized = language.trimmed().toLower();
  return normalized.isEmpty() || normalized == QStringLiteral("text") ||
         normalized == QStringLiteral("txt") ||
         normalized == QStringLiteral("plain") ||
         normalized == QStringLiteral("plaintext");
}

}  // namespace

std::vector<MessageBlock> ParseMarkdown(const QString& text) {
  std::vector<MessageBlock> blocks;
  const QStringList lines = text.split('\n');
  QString paragraph;
  QString code;
  QString language;
  bool in_code = false;

  const auto flush_paragraph = [&blocks, &paragraph]() {
    const QString trimmed = paragraph.trimmed();
    if (!trimmed.isEmpty()) {
      MessageBlock block;
      block.kind = BlockKind::kParagraph;
      block.text = trimmed;
      blocks.push_back(block);
    }
    paragraph.clear();
  };

  for (int line_index = 0; line_index < lines.size(); ++line_index) {
    const QString& line = lines.at(line_index);
    if (!in_code) {
      MessageBlock artifact;
      const int consumed = ParseArtifact(lines, line_index, &artifact);
      if (consumed > 0) {
        flush_paragraph();
        blocks.push_back(artifact);
        line_index += consumed - 1;
        continue;
      }
    }
    if (line.startsWith(QStringLiteral("```"))) {
      if (!in_code) {
        flush_paragraph();
        in_code = true;
        language = line.mid(3).trimmed();
        code.clear();
      } else {
        if (IsPlainTextFence(language)) {
          // A fenced `text` block is still a normal assistant response, not
          // source code. Parse its body as markdown so the transcript does not
          // grow a TEXT window for prose the model merely wrapped in a fence.
          const std::vector<MessageBlock> nested = ParseMarkdown(code);
          blocks.insert(blocks.end(), nested.begin(), nested.end());
        } else {
          MessageBlock block;
          const QString normalized = language.toLower();
          block.kind = BlockKind::kCode;
          if (normalized == QStringLiteral("diff")) {
            block.kind = BlockKind::kDiff;
          } else if (normalized == QStringLiteral("math") ||
                     normalized == QStringLiteral("latex") ||
                     normalized == QStringLiteral("tex")) {
            block.kind = BlockKind::kMath;
          } else if (normalized == QStringLiteral("mermaid")) {
            block.kind = BlockKind::kMermaid;
          }
          block.language =
              language.isEmpty() ? QStringLiteral("text") : language;
          block.text = code;
          blocks.push_back(block);
        }
        in_code = false;
      }
      continue;
    }
    if (in_code) {
      if (!code.isEmpty()) {
        code += '\n';
      }
      code += line;
      continue;
    }
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty()) {
      flush_paragraph();
      continue;
    }

    if (trimmed.startsWith(QStringLiteral("$$"))) {
      flush_paragraph();
      const QString one_line = trimmed.mid(2);
      if (one_line.endsWith(QStringLiteral("$$")) && one_line.size() > 2) {
        MessageBlock block;
        block.kind = BlockKind::kMath;
        block.language = QStringLiteral("math");
        block.text = one_line.left(one_line.size() - 2).trimmed();
        blocks.push_back(block);
        continue;
      }
      QString math = one_line;
      int cursor = line_index + 1;
      while (cursor < lines.size() &&
             !lines.at(cursor).trimmed().endsWith(QStringLiteral("$$"))) {
        if (!math.isEmpty()) {
          math += '\n';
        }
        math += lines.at(cursor);
        ++cursor;
      }
      if (cursor < lines.size()) {
        const QString tail = lines.at(cursor).trimmed();
        const QString body =
            tail.left(std::max<qsizetype>(0, tail.size() - 2)).trimmed();
        if (!body.isEmpty()) {
          if (!math.isEmpty()) {
            math += '\n';
          }
          math += body;
        }
        MessageBlock block;
        block.kind = BlockKind::kMath;
        block.language = QStringLiteral("math");
        block.text = math.trimmed();
        blocks.push_back(block);
        line_index = cursor;
        continue;
      }
      // No closing fence: fall through and let the line render normally.
    }

    QString image_alt;
    QString image_source;
    QString image_title;
    if (ParseImage(line, &image_alt, &image_source, &image_title)) {
      flush_paragraph();
      MessageBlock block;
      block.kind = BlockKind::kImage;
      block.text = image_alt;
      block.detail = image_source;
      block.language = image_title;
      blocks.push_back(block);
      continue;
    }

    const QRegularExpression footnote(
        QStringLiteral(R"(^\[\^([^\]]+)\]:\s*(.*)$)"));
    const QRegularExpressionMatch footnote_match = footnote.match(trimmed);
    if (footnote_match.hasMatch()) {
      flush_paragraph();
      MessageBlock block;
      block.kind = BlockKind::kFootnote;
      block.detail = footnote_match.captured(1).trimmed();
      block.text = footnote_match.captured(2).trimmed();
      blocks.push_back(block);
      continue;
    }

    // A table is recognised by its delimiter row; without it this is just a
    // paragraph that happens to contain pipes.
    if (trimmed.contains(QLatin1Char('|')) && line_index + 1 < lines.size() &&
        IsTableDelimiter(lines.at(line_index + 1))) {
      flush_paragraph();
      const QStringList header = TableCells(trimmed);
      const QStringList delimiter = TableCells(lines.at(line_index + 1));
      QStringList alignments;
      alignments.reserve(delimiter.size());
      for (const QString& cell : delimiter) {
        alignments.append(AlignmentFor(cell));
      }
      std::vector<QStringList> rows;
      QStringList source;
      source.append(trimmed);
      source.append(lines.at(line_index + 1).trimmed());
      int cursor = line_index + 2;
      while (cursor < lines.size() &&
             lines.at(cursor).contains(QLatin1Char('|')) &&
             !lines.at(cursor).trimmed().isEmpty()) {
        source.append(lines.at(cursor).trimmed());
        rows.push_back(TableCells(lines.at(cursor)));
        ++cursor;
      }
      MessageBlock block;
      block.kind = BlockKind::kTable;
      block.text = source.join(QLatin1Char('\n'));
      block.detail = TableHtml(header, alignments, rows);
      blocks.push_back(block);
      line_index = cursor - 1;
      continue;
    }

    if (IsRule(trimmed)) {
      flush_paragraph();
      MessageBlock block;
      block.kind = BlockKind::kRule;
      blocks.push_back(block);
      continue;
    }

    if (trimmed.startsWith(QLatin1Char('>'))) {
      flush_paragraph();
      // A block quote may span many lines. Parsing each `>` row as its own
      // card split one quotation into several boxes, so it could not be read
      // or copied as a single block.
      MessageBlock block;
      block.kind = BlockKind::kQuote;
      QStringList quoted;
      int quote_end = line_index;
      while (quote_end < lines.size()) {
        const QString quoted_line = lines.at(quote_end).trimmed();
        if (!quoted_line.startsWith(QLatin1Char('>'))) {
          break;
        }
        QString content = quoted_line.mid(1);
        if (content.startsWith(QLatin1Char(' '))) {
          content.remove(0, 1);
        }
        quoted.push_back(content);
        ++quote_end;
      }
      block.text = quoted.join(QLatin1Char('\n'));
      blocks.push_back(block);
      line_index = quote_end - 1;
      continue;
    }

    const QRegularExpression heading(QStringLiteral("^(#{1,6})\\s+(.*)$"));
    const QRegularExpressionMatch heading_match = heading.match(trimmed);
    if (heading_match.hasMatch()) {
      flush_paragraph();
      MessageBlock block;
      block.kind = BlockKind::kHeading;
      block.detail = QString::number(heading_match.captured(1).size());
      block.text = heading_match.captured(2).trimmed();
      blocks.push_back(block);
      continue;
    }

    const QRegularExpression task(
        QStringLiteral("^[-*+]\\s+\\[([ xX])\\]\\s+(.*)$"));
    const QRegularExpressionMatch task_match = task.match(trimmed);
    if (task_match.hasMatch()) {
      flush_paragraph();
      MessageBlock block;
      block.kind = BlockKind::kBullet;
      block.detail = task_match.captured(1).trimmed().isEmpty()
                         ? QStringLiteral("task:open")
                         : QStringLiteral("task:done");
      block.text = task_match.captured(2).trimmed();
      blocks.push_back(block);
      continue;
    }

    const QRegularExpression numbered(
        QStringLiteral("^(\\d{1,3})[.)]\\s+(.*)$"));
    const QRegularExpressionMatch numbered_match = numbered.match(trimmed);
    if (numbered_match.hasMatch()) {
      flush_paragraph();
      MessageBlock block;
      block.kind = BlockKind::kBullet;
      block.detail = numbered_match.captured(1) + QStringLiteral(".");
      block.text = numbered_match.captured(2).trimmed();
      blocks.push_back(block);
      continue;
    }

    if (trimmed.startsWith(QStringLiteral("- ")) ||
        trimmed.startsWith(QStringLiteral("* ")) ||
        trimmed.startsWith(QStringLiteral("+ "))) {
      flush_paragraph();
      MessageBlock block;
      block.kind = BlockKind::kBullet;
      block.text = trimmed.mid(2).trimmed();
      blocks.push_back(block);
      continue;
    }

    if (!paragraph.isEmpty()) {
      paragraph += '\n';
    }
    paragraph += line;
  }

  flush_paragraph();
  if (in_code && !code.isEmpty()) {
    if (IsPlainTextFence(language)) {
      const std::vector<MessageBlock> nested = ParseMarkdown(code);
      blocks.insert(blocks.end(), nested.begin(), nested.end());
    } else {
      MessageBlock block;
      const QString normalized = language.toLower();
      block.kind = BlockKind::kCode;
      if (normalized == QStringLiteral("diff")) {
        block.kind = BlockKind::kDiff;
      } else if (normalized == QStringLiteral("math") ||
                 normalized == QStringLiteral("latex") ||
                 normalized == QStringLiteral("tex")) {
        block.kind = BlockKind::kMath;
      } else if (normalized == QStringLiteral("mermaid")) {
        block.kind = BlockKind::kMermaid;
      }
      block.language = language.isEmpty() ? QStringLiteral("text") : language;
      block.text = code;
      blocks.push_back(block);
    }
  }
  return blocks;
}

QString MediaPathFromHref(const QString& href) {
  if (!href.startsWith(QStringLiteral("#media:"))) {
    return {};
  }
  const QString encoded = href.mid(7);
  if (encoded.isEmpty()) {
    return {};
  }
  const QString path = QUrl::fromPercentEncoding(encoded.toUtf8());
  if (path.isEmpty()) {
    return {};
  }
  if (path.startsWith(QStringLiteral("~/"))) {
    return QDir::homePath() + path.mid(1);
  }
  return path;
}

}  // namespace hermes::ui
