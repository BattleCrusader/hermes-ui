// Copyright 2026 The Hermes Qt Spike Authors.

#include "src/chat_view.h"

#include <QAbstractButton>
#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QImageReader>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QStringList>
#include <QStyleHints>
#include <QTemporaryFile>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "src/markdown.h"
#include "src/paint_utils.h"
#include "src/request_bar.h"

namespace hermes::ui {
namespace {

constexpr qreal kAvatarSize = 20;
constexpr qreal kContentLeft = 56;
constexpr qreal kRightPadding = 34;
constexpr qreal kMessageGap = 22;
constexpr qreal kMaxContentWidth = 720;
constexpr qreal kCodeLineHeight = 19;
constexpr qreal kCodeHeaderHeight = 28;
constexpr qreal kParagraphLineHeight = 20;
constexpr qreal kActionRowButton = 22;
constexpr qreal kActionRowGap = 4;
constexpr qreal kActionRowHeight = 24;
constexpr qreal kQuoteTextInsetLeft = 18;
constexpr qreal kQuoteTextInsetRight = 14;
constexpr qreal kQuoteTextInsetTop = 10;
constexpr qreal kQuoteTextInsetBottom = 10;
constexpr qreal kQuoteBarInset = 8;
constexpr qreal kQuoteBarWidth = 3;
constexpr qreal kQuoteRadius = 7;

// Forward declaration: hit targets are built before the renderer definition.
bool IsCodeLikeBlock(BlockKind kind);
bool HasCardHeader(BlockKind kind);
QString QuoteMarkdownText(const QString& text);
QString CopyableBlockText(const MessageBlock& block);
bool HasCopyableBlockText(const MessageBlock& block);
bool BlockIsOwnCopyUnit(BlockKind kind);
QString ClipboardBlockText(const MessageBlock& block);

// User prompts are shown and copied as the author wrote them. Blocks strip
// list markers ("1. " and "- ") because they are presentation metadata, so
// prefer the original source whenever the row kept it. The fallback rebuilds
// markers from blocks for locally constructed snapshots.
QString UserMessageText(const ChatMessage& message) {
  if (!message.raw_text.isEmpty()) {
    return message.raw_text;
  }
  QString text;
  for (const MessageBlock& block : message.blocks) {
    if (!text.isEmpty()) {
      text += QLatin1Char('\n');
    }
    if (block.kind == BlockKind::kBullet) {
      if (block.detail.startsWith(QStringLiteral("task:"))) {
        text += block.detail == QStringLiteral("task:done")
                    ? QStringLiteral("\u2611 ")
                    : QStringLiteral("\u2610 ");
      } else if (!block.detail.isEmpty()) {
        text += block.detail + QLatin1Char(' ');
      } else {
        text += QStringLiteral("\u2022 ");
      }
    }
    text += block.text;
  }
  return text;
}

QString FormatTurnDuration(double seconds) {
  const int total = qMax(0, qRound(seconds));
  if (total < 60) {
    return QStringLiteral("%1s").arg(total);
  }
  return QStringLiteral("%1:%2")
      .arg(total / 60)
      .arg(total % 60, 2, 10, QLatin1Char('0'));
}

bool IsUrlSelectionChar(QChar ch) {
  return ch.isLetterOrNumber() || ch == QLatin1Char('_') ||
         ch == QLatin1Char('-') || ch == QLatin1Char('.') ||
         ch == QLatin1Char('/') || ch == QLatin1Char(':') ||
         ch == QLatin1Char('?') || ch == QLatin1Char('#') ||
         ch == QLatin1Char('%') || ch == QLatin1Char('&') ||
         ch == QLatin1Char('=') || ch == QLatin1Char('+') ||
         ch == QLatin1Char('~') || ch == QLatin1Char('@');
}

// Double-clicking a domain used to select only the label before the dot
// ("pinderlog" in "pinderlog.com"). Expand a word that looks like a URL or a
// file name across the punctuation that belongs to it, while leaving normal
// sentence punctuation behind.
std::pair<int, int> ExpandUrlWord(const QString& text, int start, int end) {
  const int size = static_cast<int>(text.size());
  start = std::clamp(start, 0, size);
  end = std::clamp(end, 0, size);
  if (start >= end) {
    return {start, end};
  }
  while (start > 0 && IsUrlSelectionChar(text.at(start - 1))) {
    --start;
  }
  while (end < size && IsUrlSelectionChar(text.at(end))) {
    ++end;
  }
  const QString token = text.mid(start, end - start);
  bool url_like = token.contains(QStringLiteral("://")) ||
                  token.startsWith(QStringLiteral("www."));
  for (int index = 0; index + 1 < token.size() && !url_like; ++index) {
    if (token.at(index) == QLatin1Char('.') &&
        token.at(index + 1).isLetter()) {
      url_like = true;
    }
  }
  if (!url_like) {
    return {start, end};
  }
  static const QString trailing = QStringLiteral(".,;:!?)]}\"'");
  while (end > start && trailing.contains(text.at(end - 1))) {
    --end;
  }
  return {start, end};
}

// A transcript link the browser can open. The renderer also emits anchors for
// in-app references ("citation:5"), and those must never reach the OS as URLs.
bool IsExternalUrl(const QString& url) {
  const QString lower = url.trimmed().toLower();
  return lower.startsWith(QStringLiteral("http://")) ||
         lower.startsWith(QStringLiteral("https://")) ||
         lower.startsWith(QStringLiteral("mailto:"));
}

// GFM linkifies a bare token only when it carries a scheme or a www. prefix, so
// a file name in prose ("main.cc") never turns into a link. `offset` is the
// character under the pointer; the token around it is returned as an absolute
// URL (www. gets an https:// prefix), or empty when it is not one.
QString BareUrlAt(const QString& text, int offset) {
  if (text.isEmpty()) {
    return {};
  }
  const int probe = std::clamp(offset, 0, static_cast<int>(text.size()) - 1);
  const auto [start, end] = ExpandUrlWord(text, probe, probe + 1);
  if (end <= start) {
    return {};
  }
  const QString token = text.mid(start, end - start);
  const QString lower = token.toLower();
  if (lower.startsWith(QStringLiteral("http://")) ||
      lower.startsWith(QStringLiteral("https://")) ||
      lower.startsWith(QStringLiteral("mailto:"))) {
    return token;
  }
  if (lower.startsWith(QStringLiteral("www."))) {
    return QStringLiteral("https://") + token;
  }
  return {};
}

// The anchor covering `offset`, or empty. Hit testing reports the boundary
// nearest the pointer, so a click on the right half of the last glyph reports
// the character after the link and both sides of the boundary are checked.
QString AnchorHrefAt(const QTextDocument& document, int offset) {
  const int limit = std::max(0, document.characterCount() - 1);
  QTextCursor cursor(const_cast<QTextDocument*>(&document));
  for (const int probe : {offset, offset - 1}) {
    cursor.setPosition(std::clamp(probe + 1, 0, limit));
    const QTextCharFormat format = cursor.charFormat();
    if (format.isAnchor() && !format.anchorHref().isEmpty()) {
      return format.anchorHref();
    }
  }
  return {};
}

qreal PlainTextOrigin(const QRectF& rect, const QString& text,
                      const QFont& font, Qt::Alignment alignment) {
  const QFontMetricsF metrics(font);
  const qreal advance = metrics.horizontalAdvance(text);
  if (alignment & Qt::AlignRight) {
    return rect.right() - advance;
  }
  if (alignment & Qt::AlignHCenter) {
    return rect.center().x() - advance / 2.0;
  }
  return rect.left();
}

// Plain runs are painted with drawText(), which clips anything that does not
// fit, and tool summaries additionally use DrawElidedText(). Keep the stored
// selectable string equal to the glyphs the user can actually see so copying
// a selection can never reach clipped or elided characters.
QString VisiblePlainText(const QRectF& rect, const QString& text,
                         const QFont& font, Qt::Alignment alignment,
                         bool elide) {
  if (text.isEmpty() || rect.width() <= 0.0) {
    return {};
  }
  const QFontMetrics metrics(font);
  const int width = std::max(1, static_cast<int>(rect.width()));
  if (metrics.horizontalAdvance(text) <= width) {
    return text;
  }
  if (elide) {
    return metrics.elidedText(text, Qt::ElideRight, width);
  }
  if (alignment & Qt::AlignRight) {
    int start = text.size();
    while (start > 0 &&
           metrics.horizontalAdvance(text.mid(start - 1)) <= width) {
      --start;
    }
    return text.mid(start);
  }
  int length = 0;
  while (length < text.size() &&
         metrics.horizontalAdvance(text.left(length + 1)) <= width) {
    ++length;
  }
  // A partially visible glyph is still visible; keep one rather than making
  // the whole run unselectable on very narrow buttons.
  return text.left(std::max(1, length));
}

QString ReactionFooterText(const ChatMessage& message) {
  if (message.reactions.empty()) {
    return QString();
  }
  QStringList order;
  QHash<QString, int> counts;
  for (const ChatReaction& reaction : message.reactions) {
    if (reaction.emoji.isEmpty()) {
      continue;
    }
    if (!counts.contains(reaction.emoji)) {
      order.push_back(reaction.emoji);
    }
    ++counts[reaction.emoji];
  }
  QStringList parts;
  for (const QString& emoji : order) {
    parts.push_back(
        QStringLiteral("%1 %2").arg(emoji).arg(counts.value(emoji)));
  }
  return parts.join(QStringLiteral("   "));
}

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
      default:
        escaped += character;
        break;
    }
  }
  return escaped;
}

QString Span(const QString& color, const QString& text) {
  return QStringLiteral("<span style=\"color:%1;\">%2</span>")
      .arg(color, EscapeHtml(text));
}

QString HighlightLine(const QString& line, const QString& language,
                      const Theme& theme) {
  const QSet<QString> keywords = {
      QStringLiteral("void"),      QStringLiteral("int"),
      QStringLiteral("for"),       QStringLiteral("if"),
      QStringLiteral("else"),      QStringLiteral("return"),
      QStringLiteral("const"),     QStringLiteral("auto"),
      QStringLiteral("class"),     QStringLiteral("struct"),
      QStringLiteral("bool"),      QStringLiteral("true"),
      QStringLiteral("false"),     QStringLiteral("nullptr"),
      QStringLiteral("std"),       QStringLiteral("size_t"),
      QStringLiteral("include"),   QStringLiteral("define"),
      QStringLiteral("namespace"), QStringLiteral("using"),
  };
  QString out;
  for (int index = 0; index < line.size();) {
    const QChar character = line.at(index);
    if (language == QStringLiteral("bash") && character == '#') {
      out += Span(theme.code_comment.name(), line.mid(index));
      break;
    }
    if (language != QStringLiteral("bash") && character == '/' &&
        index + 1 < line.size() && line.at(index + 1) == '/') {
      out += Span(theme.code_comment.name(), line.mid(index));
      break;
    }
    if (character == '"') {
      int end = line.indexOf('"', index + 1);
      if (end < 0) {
        end = line.size() - 1;
      }
      out += Span(theme.code_string.name(), line.mid(index, end - index + 1));
      index = end + 1;
      continue;
    }
    if (character.isDigit()) {
      int end = index;
      while (end < line.size() &&
             (line.at(end).isDigit() || line.at(end) == '.')) {
        ++end;
      }
      out += Span(theme.code_number.name(), line.mid(index, end - index));
      index = end;
      continue;
    }
    if (character.isLetter() || character == '_') {
      int end = index;
      while (end < line.size() &&
             (line.at(end).isLetterOrNumber() || line.at(end) == '_')) {
        ++end;
      }
      const QString word = line.mid(index, end - index);
      if (keywords.contains(word)) {
        out += Span(theme.code_keyword.name(), word);
      } else {
        out += EscapeHtml(word);
      }
      index = end;
      continue;
    }
    out += EscapeHtml(QString(character));
    ++index;
  }
  return out;
}

QString HighlightCode(const QString& code, const QString& language,
                      const Theme& theme) {
  // Let the document's default font carry the size: it is already built from
  // MonoFont(), so the Appearance code scale applies. Only the family is
  // overridden here because Qt's default <pre> style pins "monospace".
  QString family = theme.mono_family;
  family.replace(QStringLiteral("&"), QStringLiteral("&amp;"));
  family.replace(QStringLiteral("\""), QStringLiteral("&quot;"));
  // The style attribute is double quoted, so the CSS family must be quoted
  // with HTML entities. Raw quotes terminate the attribute early and drop the
  // colour declaration, which leaves code unreadable on dark backgrounds.
  QString html = QStringLiteral(
                     "<pre style=\"margin:0;white-space:pre-wrap;"
                     "overflow-wrap:anywhere;font-family:&quot;%1&quot;;"
                     "color:%2;\">")
                     .arg(family, theme.code_text.name());
  const QStringList lines = code.split('\n');
  for (int index = 0; index < lines.size(); ++index) {
    if (index != 0) {
      html += QStringLiteral("\n");
    }
    html += HighlightLine(lines.at(index), language, theme);
  }
  html += QStringLiteral("</pre>");
  return html;
}

void ApplyLineHeight(QTextDocument* document, qreal line_height) {
  QTextCursor cursor(document);
  cursor.select(QTextCursor::Document);
  QTextBlockFormat format;
  format.setLineHeight(line_height, QTextBlockFormat::FixedHeight);
  format.setTopMargin(0);
  format.setBottomMargin(0);
  cursor.mergeBlockFormat(format);
}

std::shared_ptr<QTextDocument> MakeDocument(const QString& html,
                                            const QFont& font, qreal width,
                                            qreal line_height) {
  auto document = std::make_shared<QTextDocument>();
  document->setDocumentMargin(0);
  document->setDefaultFont(font);
  QTextOption option = document->defaultTextOption();
  option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
  document->setDefaultTextOption(option);
  document->setHtml(html);
  document->setTextWidth(width);
  ApplyLineHeight(document.get(), line_height);
  return document;
}

QString ParagraphHtml(const QString& text, const Theme& theme) {
  QString escaped = InlineHtml(text);
  escaped.replace(QStringLiteral("\n"), QStringLiteral("<br/>"));
  // Let the document's default font carry the size so the appearance text
  // scale can grow body copy. Hard-coding 13px here made the setting a no-op
  // for paragraphs.
  return QStringLiteral("<div style=\"margin:0;color:%1;\">%2</div>")
      .arg(theme.foreground.name(), escaped);
}

QRectF StreamingCaretRect(const QTextDocument& document, const QRectF& rect) {
  const QTextBlock block = document.lastBlock();
  const QTextLayout* layout = block.layout();
  if (layout == nullptr || layout->lineCount() == 0) {
    return QRectF(rect.left(), rect.top(), 2, 13);
  }
  const QTextLine line = layout->lineAt(layout->lineCount() - 1);
  const QRectF block_rect = document.documentLayout()->blockBoundingRect(block);
  const qreal x = rect.left() + line.naturalTextWidth() + 2;
  const qreal y =
      rect.top() + block_rect.top() + line.y() + (line.height() - 13) / 2.0;
  return QRectF(x, y, 2, 13);
}

void DrawStreamingCaret(QPainter& painter, const QTextDocument& document,
                        const QRectF& rect, const QColor& color) {
  painter.fillRect(StreamingCaretRect(document, rect), color);
}

// Paints only the part of a document the painter can actually show.
// QTextDocument::drawContents(QPainter*) with no rect is *unclipped*: it lays
// out and shapes every line of the block, so one long answer or expanded
// reasoning trace re-shaped its whole text on every repaint. The clip is in
// document coordinates, so call this after the translate that positions the
// document.
void DrawDocument(QPainter& painter, QTextDocument& document) {
  const QRectF bounds(QPointF(0, 0), document.size());
  const QRectF clip = painter.clipBoundingRect().intersected(bounds);
  if (clip.isEmpty()) {
    return;
  }
  document.drawContents(&painter, clip);
}

}  // namespace

class TranscriptWidget : public QWidget {
 public:
  explicit TranscriptWidget(const Theme& theme, QWidget* parent = nullptr);
  ~TranscriptWidget() override = default;

  void SetTheme(const Theme& theme);
  void SetSnapshot(std::shared_ptr<const ProfileSnapshot> snapshot);
  void SetProfileName(const QString& name);
  void SetRequest(const PendingRequest& request);
  void ClearRequest();
  bool HasConnectionRequest() const;
  bool AnswerConnectionDisplay(const QString& text);
  bool ContinueConnection();
  void SetRequestRespondHandler(
      std::function<void(const QString&, const QJsonObject&)> handler);
  void SetCodePreviewHandler(
      std::function<void(const QString&, const QString&)> handler) {
    code_preview_handler_ = std::move(handler);
  }
  void SetEditMessageHandler(
      std::function<void(const ChatMessage&, const QString&)> handler) {
    edit_handler_ = std::move(handler);
  }
  void SetRegenerateMessageHandler(
      std::function<void(const ChatMessage&, const QString&)> handler) {
    regenerate_handler_ = std::move(handler);
  }
  void SetReadAloudHandler(
      std::function<void(const ChatMessage&, const QString&)> handler) {
    read_aloud_handler_ = std::move(handler);
  }
  void SetPinMessageHandler(
      std::function<void(const ChatMessage&, const QString&)> handler) {
    pin_handler_ = std::move(handler);
  }
  void SetBranchMessageHandler(
      std::function<void(const ChatMessage&, const QString&)> handler) {
    branch_handler_ = std::move(handler);
  }
  void SetRewindMessageHandler(
      std::function<void(const ChatMessage&, const QString&)> handler) {
    rewind_handler_ = std::move(handler);
  }
  void SetReactMessageHandler(
      std::function<void(const ChatMessage&, const QString&)> handler) {
    react_handler_ = std::move(handler);
  }
  void SetDeleteConversationHandler(std::function<void()> handler) {
    delete_conversation_handler_ = std::move(handler);
  }
  void SetOpenUrlHandler(std::function<void(const QString&)> handler) {
    open_url_handler_ = std::move(handler);
  }
  QString LinkAtForTest(const QPointF& position) const {
    return LinkAt(position);
  }
  void TriggerMessageActionForTest(const QString& action, int message_index,
                                   const QString& value) {
    if (message_index < 0 ||
        message_index >= static_cast<int>(messages_.size())) {
      return;
    }
    const ChatMessage& message =
        messages_[static_cast<std::size_t>(message_index)].source;
    const QString body = MessageText(message);
    if (action == QStringLiteral("branch") && branch_handler_) {
      branch_handler_(message, body);
    } else if (action == QStringLiteral("edit") && edit_handler_) {
      edit_handler_(message, body);
    } else if (action == QStringLiteral("regenerate") &&
               regenerate_handler_) {
      regenerate_handler_(message, body);
    } else if (action == QStringLiteral("pin") && pin_handler_) {
      pin_handler_(message, body);
    } else if (action == QStringLiteral("rewind") && rewind_handler_) {
      rewind_handler_(message, body);
    } else if (action == QStringLiteral("react") && react_handler_) {
      react_handler_(message, value);
    } else if (action == QStringLiteral("delete") &&
               delete_conversation_handler_) {
      delete_conversation_handler_();
    }
  }
  QString search_query() const { return search_query_; }
  int SearchMatchCount() const {
    return static_cast<int>(search_matches_.size());
  }
  int CurrentSearchMatch() const { return search_current_; }
  void SetSearchQuery(const QString& query) {
    search_query_ = query.trimmed();
    RecomputeSearch();
    update();
  }
  void FindNext() {
    if (search_matches_.empty()) {
      return;
    }
    search_current_ =
        (search_current_ + 1) % static_cast<int>(search_matches_.size());
    update();
  }
  void FindPrevious() {
    if (search_matches_.empty()) {
      return;
    }
    search_current_ = search_current_ <= 0
                          ? static_cast<int>(search_matches_.size()) - 1
                          : search_current_ - 1;
    update();
  }
  void ClearSearch() {
    search_query_.clear();
    search_matches_.clear();
    search_current_ = -1;
    update();
  }
  QRectF MessageRectForRow(qint64 row_id) const {
    if (row_id <= 0) {
      return QRectF();
    }
    for (const LaidMessage& message : messages_) {
      if (message.source.row_id == row_id) {
        return message.bounds;
      }
    }
    return QRectF();
  }
  QRectF CurrentMatchRect() const {
    if (search_current_ < 0 ||
        search_current_ >= static_cast<int>(search_matches_.size())) {
      return QRectF();
    }
    const std::size_t index = search_matches_[search_current_];
    if (index >= messages_.size()) {
      return QRectF();
    }
    return messages_[index].bounds;
  }
  int content_height() const { return content_height_; }
  void Rebuild(int reuse_messages = 0, bool preserve_selection = false);
  void RecomputeSearch() {
    search_matches_.clear();
    search_current_ = -1;
    if (search_query_.isEmpty()) {
      return;
    }
    for (std::size_t i = 0; i < messages_.size(); ++i) {
      if (MessageText(messages_[i].source)
              .contains(search_query_, Qt::CaseInsensitive)) {
        search_matches_.push_back(i);
      }
    }
    if (!search_matches_.empty()) {
      search_current_ = 0;
    }
  }
  std::vector<ClickTarget> ClickTargets() const {
    std::vector<ClickTarget> targets;
    for (std::size_t i = 0; i < messages_.size(); ++i) {
      if (!messages_[i].copy_rect.isNull()) {
        targets.push_back(
            {QStringLiteral("chat:copymsg:%1").arg(i), messages_[i].copy_rect});
      }
      if (!messages_[i].action_rect.isNull()) {
        targets.push_back({messages_[i].action_label == QStringLiteral("Edit")
                               ? QStringLiteral("chat:editmsg:%1").arg(i)
                               : QStringLiteral("chat:regenmsg:%1").arg(i),
                           messages_[i].action_rect});
      }
      if (!messages_[i].speak_rect.isNull()) {
        targets.push_back({QStringLiteral("chat:speakmsg:%1").arg(i),
                           messages_[i].speak_rect});
      }
      if (!messages_[i].branch_rect.isNull()) {
        targets.push_back({QStringLiteral("chat:branchmsg:%1").arg(i),
                           messages_[i].branch_rect});
      }
      if (!messages_[i].copy_full_rect.isNull()) {
        targets.push_back({QStringLiteral("chat:copyfullmsg:%1").arg(i),
                           messages_[i].copy_full_rect});
      }
      if (!messages_[i].react_rect.isNull()) {
        targets.push_back({QStringLiteral("chat:reactmsg:%1").arg(i),
                           messages_[i].react_rect});
      }
      if (!messages_[i].reasoning_header.isNull()) {
        targets.push_back({QStringLiteral("chat:reasoning:%1").arg(i),
                           messages_[i].reasoning_header});
      }
      for (std::size_t b = 0; b < messages_[i].blocks.size(); ++b) {
        const LaidBlock& block = messages_[i].blocks[b];
        if (HasCardHeader(block.source.kind)) {
          targets.push_back({QStringLiteral("chat:copy:%1:%2").arg(i).arg(b),
                             CopyButtonRect(block)});
          targets.push_back(
              {QStringLiteral("chat:preview:%1:%2").arg(i).arg(b),
               PreviewButtonRect(block), true});
        } else if (block.source.kind == BlockKind::kTool) {
          targets.push_back({QStringLiteral("chat:tool:") + block.text,
                             QRectF(block.rect.left(), block.rect.top(),
                                    block.rect.width(), 28)});
        }
      }
      // One chip per copyable unit, named by the block the unit starts on.
      for (const LaidMessage::CopyUnit& unit : messages_[i].copy_units) {
        targets.push_back(
            {QStringLiteral("chat:copyblock:%1:%2").arg(i).arg(unit.first),
             unit.rect});
      }
    }
    return targets;
  }
  bool reasoning_expanded(std::size_t index) const {
    return index < messages_.size() && messages_[index].reasoning_expanded;
  }
  void SelectAllText();
  QString SelectedText() const;
  std::vector<QRectF> SelectionRects() const;
  QRectF SelectionBounds() const;
  std::vector<std::pair<QRectF, QRectF>> BlockRectsForTest(
      BlockKind kind) const;
  QString HoveredCopyUnitTextForTest() const;
  QRectF MessageBodyRectForTest(int message_index) const;
  QColor FirstCodeForegroundForTest() const;
  void SetContentMaxWidth(int pixels);
  void SetShowTimestamps(bool show);
  void SetReasoningCollapsedByDefault(bool collapsed);
  void SetAnimationsEnabled(bool enabled);
  void SetChatFontScale(double scale);
  void SetCodeFontScale(double scale);
  bool IsCaretAnimatingForTest() const;
  int LastPaintedMessageCountForTest() const { return painted_message_count_; }
  int LastPaintedSelectionRectCountForTest() const {
    return painted_selection_rect_count_;
  }
  int LastReusedMessageCountForTest() const;
  int LastSelectableRunsRebuiltMessagesForTest() const;

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void contextMenuEvent(QContextMenuEvent* event) override;

 private:
  struct LaidBlock {
    MessageBlock source;
    QRectF rect;
    std::shared_ptr<QTextDocument> document;
    // Local image previews render in the transcript; remote URLs keep a card
    // until an image fetcher is wired in.
    QPixmap preview;
    // Tool rows carry their expansion key ("<message>:<block>") here.
    QString text;
    // A collapsed run of consecutive tool calls renders as one summary row.
    bool tool_group = false;
    int tool_count = 0;
    QString tool_names;
  };

  struct LaidMessage {
    ChatMessage source;
    std::size_t index = 0;
    // One copyable unit of a reply: a contiguous run of flowing prose, or a
    // single self-contained row (a tool's output, an artifact, an image). The
    // chip rides at `rect` -- the unit's first line, the way a code card's Copy
    // sits at the top of its card -- and copies the whole `text`.
    struct CopyUnit {
      std::size_t first = 0;
      std::size_t last = 0;
      QString text;
      QRectF rect;
      QRectF span;
    };
    std::vector<CopyUnit> copy_units;
    // Per-message "Copy" chip (user and assistant bubbles).
    QRectF copy_rect;
    // Per-message Edit (user) / Retry (assistant) chip.
    QRectF action_rect;
    // Assistant hover action row, matching the desktop footer:
    // branch · copy · copy full · read aloud · refresh · react.
    QRectF action_row;
    QRectF branch_rect;
    QRectF copy_full_rect;
    QRectF speak_rect;
    QRectF react_rect;
    QString action_label;
    QRectF bounds;
    QRectF avatar;
    QRectF header;
    QRectF bubble;
    QRectF reasoning_header;
    QRectF reasoning_body;
    QRectF reaction_footer;
    QString reaction_text;
    std::shared_ptr<QTextDocument> bubble_document;
    std::shared_ptr<QTextDocument> reasoning_document;
    bool reasoning_expanded = false;
    std::vector<LaidBlock> blocks;
    bool is_user = false;
  };

  struct LayoutCache {
    int revision = -1;
    int width = 0;
    int content_height = 0;
    std::vector<LaidMessage> messages;
  };

  // Every painted text surface is either a QTextDocument (message bodies,
  // reasoning, code) or a single plain-text run (author/timestamp/reaction).
  // Keeping both in one ordered list makes drag selection cross block, code
  // and message boundaries without changing the paint path.
  struct TextRun {
    QRectF rect;
    std::shared_ptr<QTextDocument> document;
    QString plain;
    QFont font;
    Qt::Alignment alignment = Qt::AlignLeft | Qt::AlignTop;
  };
  struct TextPosition {
    int run = -1;
    int offset = 0;
  };
  struct SelectionFragment {
    int run = -1;
    int from = 0;
    int to = 0;
  };
  const std::vector<TextRun>& SelectableRuns() const;
  void InvalidateSelectableRuns() const;
  // The external URL under `position` (anchor or bare URL), or empty. Shared by
  // the click handler, the hover cursor and the context menu so all three agree
  // on what counts as a link.
  QString LinkAt(const QPointF& position) const;
  void OpenLink(const QString& url);
  std::vector<SelectionFragment> SelectionFragments(
      const std::vector<TextRun>& runs) const;
  std::vector<SelectionFragment> SelectionFragmentsBetween(
      const std::vector<TextRun>& runs, TextPosition start,
      TextPosition end) const;
  std::vector<SelectionFragment> SelectionFragmentsInRunRange(
      const std::vector<TextRun>& runs, TextPosition start, TextPosition end,
      int first_run, int last_run) const;
  std::vector<QRectF> SelectionRectsBetween(
      const std::vector<SelectionFragment>& fragments) const;
  QRectF SelectionBoundsBetween(TextPosition start, TextPosition end) const;
  TextPosition TextPositionAt(const QPointF& position) const;
  bool WordRangeAt(const TextPosition& hit, TextPosition* start,
                   TextPosition* end) const;
  void ApplyWordDragSelection(const TextPosition& hit);
  static bool PositionBefore(const TextPosition& a, const TextPosition& b);
  static int DocumentOffsetAt(const QTextDocument& document,
                              const QPointF& local);
  static int PlainOffsetAt(const TextRun& run, const QPointF& position);
  static QString DocumentRange(const QTextDocument& document, int start,
                               int end);
  bool HasSelection() const;
  void ClearSelection();
  void PaintSelection(QPainter& painter);
  bool HasStreamingMessage() const;
  QRectF StreamingCaretBand() const;
  void UpdateCaretAnimation();

  void BuildAssistantMessage(const ChatMessage& message, qreal width,
                             qreal start_y, std::size_t message_index,
                             LaidMessage* laid_out);
  static QString MessageText(const ChatMessage& message);
  static bool SameMessage(const ChatMessage& a, const ChatMessage& b);
  void BuildSystemMessage(const ChatMessage& message, qreal width,
                          qreal start_y, LaidMessage* laid_out);
  void BuildUserMessage(const ChatMessage& message, qreal width, qreal start_y,
                        LaidMessage* laid_out);
  void PaintMessage(QPainter& painter, const LaidMessage& message) const;
  void PaintCodeBlock(QPainter& painter, const LaidBlock& block) const;
  void PaintBlockCopyButton(QPainter& painter, const QRectF& rect,
                            const QString& text) const;
  // Rendered preview for generated SVG/RTF/HTML/Markdown/CSV blocks.
  void OpenCodePreview(const QString& text, const QString& language);
  void PaintImageBlock(QPainter& painter, const LaidBlock& block) const;
  void PaintArtifactBlock(QPainter& painter, const LaidBlock& block) const;
  void PaintToolRow(QPainter& painter, const LaidBlock& block) const;
  QRectF BlockTextRect(const LaidBlock& block) const;
  void PaintReasoning(QPainter& painter, const LaidMessage& message) const;
  void PaintReactionFooter(QPainter& painter, const LaidMessage& message) const;
  void PaintMessageActions(QPainter& painter, const LaidMessage& message) const;
  void LayoutMessageActions(LaidMessage* message, const ChatMessage& source);
  static QRectF CopyButtonRect(const LaidBlock& block);
  static QRectF PreviewButtonRect(const LaidBlock& block);
  static QRectF BlockCopyButtonRect(const LaidBlock& block);
  // Group the laid-out blocks into the units a reader would copy: a run of
  // flowing prose becomes one unit, a tool/artifact/image row one of its own.
  static void BuildCopyUnits(LaidMessage* message);
  static QString BodyText(const ChatMessage& message);
  static QString ActionTooltip(const QString& action);
  QFont MonoFont(int size, QFont::Weight weight) const;
  qreal CodeLineHeight() const;

  Theme theme_;
  Theme base_theme_;
  std::shared_ptr<const ProfileSnapshot> snapshot_;
  QString profile_name_;
  RequestBar* request_bar_ = nullptr;
  bool has_request_ = false;
  std::vector<LaidMessage> messages_;
  std::map<QString, LayoutCache> layout_cache_;
  int laid_out_width_ = 0;
  int last_reused_messages_ = 0;
  // Collapsible reasoning state: key is "<profile>#<message index>", so it
  // survives a re-layout but not a profile switch (where indices change).
  std::map<QString, bool> reasoning_expanded_;
  QString copied_block_;
  int hovered_message_ = -1;
  int hovered_unit_ = -1;
  QString hovered_action_;
  // URL under the pointer, so the cursor only changes when the link changes.
  QString hovered_link_;
  // Where the current press started: a release without travel is a click, and
  // a click on a link follows it instead of collapsing a selection.
  QPointF press_position_;
  QString search_query_;
  std::vector<std::size_t> search_matches_;
  int search_current_ = -1;
  std::function<void(const ChatMessage&, const QString&)> edit_handler_;
  std::function<void(const ChatMessage&, const QString&)> regenerate_handler_;
  std::function<void(const ChatMessage&, const QString&)> branch_handler_;
  std::function<void(const ChatMessage&, const QString&)> rewind_handler_;
  std::function<void(const ChatMessage&, const QString&)> react_handler_;
  std::function<void()> delete_conversation_handler_;
  std::function<void(const ChatMessage&, const QString&)> read_aloud_handler_;
  std::function<void(const ChatMessage&, const QString&)> pin_handler_;
  std::function<void(const QString&, const QString&)> code_preview_handler_;
  std::function<void(const QString&)> open_url_handler_;
  std::set<QString> expanded_tools_;
  // Building runs walks every laid-out message and elides plain text. Selection
  // hit testing used to do that on every mouse move (and again while painting),
  // which made dragging lag behind the pointer. Runs only change when layout or
  // the transient "Copied" labels do, so cache them.
  mutable std::vector<TextRun> selectable_runs_cache_;
  // Streaming reuses the laid-out prefix, so its selectable runs can be kept
  // too. Rebuilding every run on each token made long transcripts burn a core
  // while the answer streamed. `message_offsets` records the run count after
  // each message already present in the cache.
  mutable std::vector<std::size_t> selectable_runs_message_offsets_;
  mutable std::size_t selectable_runs_message_count_ = 0;
  mutable int last_selectable_runs_rebuilt_messages_ = 0;
  mutable bool selectable_runs_valid_ = false;
  TextPosition selection_anchor_;
  TextPosition selection_cursor_;
  // Union of the highlight rectangles currently painted, in widget space.
  // Repaints during a drag can then be limited to the old/new selection band
  // instead of every visible message.
  bool selecting_ = false;
  // After a double-click the drag is word-granular: the selection keeps the
  // original whole word and extends to the whole word under the pointer.
  bool selecting_words_ = false;
  TextPosition word_anchor_start_;
  TextPosition word_anchor_end_;
  int content_height_ = 0;
  bool caret_visible_ = true;
  QTimer* caret_timer_ = nullptr;
  // Messages painted by the last paintEvent; a regression seam for the
  // visible-band clip (a full-widget update once painted the whole session).
  mutable int painted_message_count_ = 0;
  mutable int painted_selection_rect_count_ = 0;
  qreal content_max_width_ = kMaxContentWidth;
  bool show_timestamps_ = true;
  bool reasoning_collapsed_ = true;
  bool animations_enabled_ = true;
  double chat_font_scale_ = 1.0;
  double code_scale_ = 1.0;
};

TranscriptWidget::TranscriptWidget(const Theme& theme, QWidget* parent)
    : QWidget(parent), theme_(theme), base_theme_(theme) {
  request_bar_ = new RequestBar(theme_, this);
  request_bar_->hide();
  setAttribute(Qt::WA_OpaquePaintEvent, true);
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  caret_timer_ = new QTimer(this);
  caret_timer_->setInterval(530);
  connect(caret_timer_, &QTimer::timeout, this, [this]() {
    caret_visible_ = !caret_visible_;
    // Repaint only the caret's band: blinking a 2px cursor must not re-shape
    // every message on screen.
    const QRectF band = StreamingCaretBand();
    if (band.isNull()) {
      update();
    } else {
      update(band.toAlignedRect());
    }
  });
  // Started by UpdateCaretAnimation() only while a message is streaming. An
  // idle transcript has nothing to blink, and a full-widget update twice a
  // second pinned the UI thread at 100% on a long session.
  caret_timer_->stop();
}

void TranscriptWidget::SetTheme(const Theme& theme) {
  base_theme_ = theme;
  theme_ = theme;
  theme_.font_scale = base_theme_.font_scale * chat_font_scale_;
  if (request_bar_ != nullptr) {
    request_bar_->SetTheme(theme_);
  }
  layout_cache_.clear();
  Rebuild();
  update();
}

QFont TranscriptWidget::MonoFont(int size, QFont::Weight weight) const {
  // Code scales with UI scale and its own setting, not with chat text scale:
  // the two scales are independent controls on the Appearance page.
  Theme code_theme = theme_;
  code_theme.font_scale = base_theme_.font_scale * code_scale_;
  return code_theme.MonoFont(size, weight);
}

qreal TranscriptWidget::CodeLineHeight() const {
  return kCodeLineHeight * base_theme_.font_scale * code_scale_;
}

void TranscriptWidget::SetContentMaxWidth(int pixels) {
  const qreal next = std::clamp(pixels, 520, 1200);
  if (qFuzzyCompare(content_max_width_, next)) {
    return;
  }
  content_max_width_ = next;
  layout_cache_.clear();
  Rebuild();
  update();
}

void TranscriptWidget::SetShowTimestamps(bool show) {
  if (show_timestamps_ == show) {
    return;
  }
  show_timestamps_ = show;
  layout_cache_.clear();
  Rebuild();
  update();
}

void TranscriptWidget::SetReasoningCollapsedByDefault(bool collapsed) {
  if (reasoning_collapsed_ == collapsed) {
    return;
  }
  reasoning_collapsed_ = collapsed;
  reasoning_expanded_.clear();
  layout_cache_.clear();
  Rebuild();
  update();
}

void TranscriptWidget::SetAnimationsEnabled(bool enabled) {
  if (animations_enabled_ == enabled) {
    return;
  }
  animations_enabled_ = enabled;
  UpdateCaretAnimation();
  update();
}

void TranscriptWidget::SetChatFontScale(double scale) {
  const double next = std::clamp(scale, 0.8, 1.4);
  if (qFuzzyCompare(chat_font_scale_, next)) {
    return;
  }
  chat_font_scale_ = next;
  theme_.font_scale = base_theme_.font_scale * chat_font_scale_;
  if (request_bar_ != nullptr) {
    request_bar_->SetTheme(theme_);
  }
  layout_cache_.clear();
  Rebuild();
  update();
}

void TranscriptWidget::SetCodeFontScale(double scale) {
  const double next = std::clamp(scale, 0.8, 1.5);
  if (qFuzzyCompare(code_scale_, next)) {
    return;
  }
  code_scale_ = next;
  layout_cache_.clear();
  Rebuild();
  update();
}

bool TranscriptWidget::IsCaretAnimatingForTest() const {
  return animations_enabled_ && caret_timer_ != nullptr &&
         caret_timer_->isActive();
}

bool TranscriptWidget::HasStreamingMessage() const {
  for (const LaidMessage& message : messages_) {
    if (message.source.streaming) {
      return true;
    }
  }
  return false;
}

QRectF TranscriptWidget::StreamingCaretBand() const {
  for (auto it = messages_.rbegin(); it != messages_.rend(); ++it) {
    if (!it->source.streaming || it->blocks.empty()) {
      continue;
    }
    const LaidBlock& last = it->blocks.back();
    if (last.document) {
      return StreamingCaretRect(*last.document, BlockTextRect(last))
          .adjusted(-3, -3, 7, 7);
    }
  }
  return {};
}

void TranscriptWidget::UpdateCaretAnimation() {
  if (caret_timer_ == nullptr) {
    return;
  }
  // Blink only while a message is actually streaming. The caret is drawn on
  // the streaming message's last line, so an idle transcript has nothing to
  // animate and the tick would only cost a repaint.
  if (animations_enabled_ && HasStreamingMessage()) {
    if (!caret_timer_->isActive()) {
      caret_visible_ = true;
      caret_timer_->start();
    }
    return;
  }
  if (caret_timer_->isActive()) {
    caret_timer_->stop();
  }
  caret_visible_ = true;
}

int TranscriptWidget::LastReusedMessageCountForTest() const {
  return last_reused_messages_;
}

int TranscriptWidget::LastSelectableRunsRebuiltMessagesForTest() const {
  return last_selectable_runs_rebuilt_messages_;
}

QRectF TranscriptWidget::MessageBodyRectForTest(int message_index) const {
  if (message_index < 0 ||
      message_index >= static_cast<int>(messages_.size())) {
    return {};
  }
  const LaidMessage& message = messages_[message_index];
  if (message.bubble_document) {
    const QPointF origin =
        message.is_user
            ? QPointF(message.bubble.left() + 12, message.bubble.top() + 10)
            : QPointF(message.bubble.left() + 13, message.bubble.top() + 6);
    return QRectF(origin, message.bubble_document->size());
  }
  if (!message.blocks.empty()) {
    return BlockTextRect(message.blocks.front());
  }
  return message.bounds;
}

void TranscriptWidget::SetRequest(const PendingRequest& request) {
  has_request_ = true;
  const qreal width = std::max<qreal>(320, this->width());
  const qreal card_width =
      std::max<qreal>(280, width - kContentLeft - kRightPadding);
  request_bar_->setFixedWidth(static_cast<int>(card_width));
  request_bar_->SetRequest(request);
  request_bar_->show();
  layout_cache_.clear();
  Rebuild();
  update();
}

void TranscriptWidget::ClearRequest() {
  if (!has_request_) {
    return;
  }
  has_request_ = false;
  request_bar_->Clear();
  request_bar_->hide();
  layout_cache_.clear();
  Rebuild();
  update();
}

bool TranscriptWidget::HasConnectionRequest() const {
  return request_bar_ != nullptr && request_bar_->HasConnectionRequest();
}

bool TranscriptWidget::AnswerConnectionDisplay(const QString& text) {
  return request_bar_ != nullptr && request_bar_->AnswerConnectionDisplay(text);
}

bool TranscriptWidget::ContinueConnection() {
  return request_bar_ != nullptr && request_bar_->ContinueConnection();
}

void TranscriptWidget::SetRequestRespondHandler(
    std::function<void(const QString&, const QJsonObject&)> handler) {
  request_bar_->on_respond = std::move(handler);
}

QRectF TranscriptWidget::CopyButtonRect(const LaidBlock& block) {
  // The header label and its hit target share this rect. The old 30px target
  // began inside the right-aligned "Copy" word, so most of the visible label
  // did nothing when clicked.
  return QRectF(block.rect.right() - 60, block.rect.top(), 56,
                kCodeHeaderHeight);
}

QRectF TranscriptWidget::BlockCopyButtonRect(const LaidBlock& block) {
  // The right gutter stays outside the text column (kRightPadding leaves 34px)
  // so the affordance never covers prose or its selection geometry.
  return QRectF(block.rect.right() + 4, block.rect.top() + 1,
                kActionRowButton, 24);
}

QRectF TranscriptWidget::PreviewButtonRect(const LaidBlock& block) {
  return QRectF(block.rect.right() - 116, block.rect.top(), 56,
                kCodeHeaderHeight);
}

const std::vector<TranscriptWidget::TextRun>&
TranscriptWidget::SelectableRuns() const {
  if (selectable_runs_valid_) {
    return selectable_runs_cache_;
  }
  std::vector<TextRun>& runs = selectable_runs_cache_;
  last_selectable_runs_rebuilt_messages_ =
      static_cast<int>(messages_.size() - selectable_runs_message_count_);
  if (selectable_runs_message_count_ == 0) {
    runs.clear();
    selectable_runs_message_offsets_.clear();
  }
  const auto add_plain = [&runs](const QRectF& rect, const QString& text,
                                 const QFont& font, Qt::Alignment alignment,
                                 bool elide = false) {
    if (rect.isNull() || text.isEmpty()) {
      return;
    }
    TextRun run;
    run.rect = rect;
    run.plain = VisiblePlainText(rect, text, font, alignment, elide);
    if (run.plain.isEmpty()) {
      return;
    }
    run.font = font;
    run.alignment = alignment;
    runs.push_back(std::move(run));
  };
  const auto add_document = [&runs](const QRectF& rect,
                                    const std::shared_ptr<QTextDocument>& doc) {
    if (rect.isNull() || !doc) {
      return;
    }
    TextRun run;
    run.rect = rect;
    run.document = doc;
    runs.push_back(std::move(run));
  };

  for (std::size_t message_index = selectable_runs_message_count_;
       message_index < messages_.size(); ++message_index) {
    const LaidMessage& message = messages_[message_index];
    if (message.source.role == MessageRole::kSystem || message.is_user) {
      if (message.bubble_document) {
        const QPointF origin =
            message.is_user
                ? QPointF(message.bubble.left() + 12, message.bubble.top() + 10)
                : QPointF(message.bubble.left() + 13, message.bubble.top() + 6);
        add_document(QRectF(origin, message.bubble_document->size()),
                     message.bubble_document);
      }
      add_plain(message.reaction_footer, message.reaction_text,
                theme_.UiFont(10, QFont::Normal),
                Qt::AlignRight | Qt::AlignVCenter);
      // Every message must record its run offset, user and system ones
      // included: the incremental cache slices `runs` by these offsets, so a
      // skipped entry makes it truncate at the wrong index and re-append runs
      // that are already there (duplicating them and breaking the sorted
      // order PaintSelection's band search relies on).
      selectable_runs_message_offsets_.push_back(runs.size());
      continue;
    }

    if (!message.header.isNull()) {
      add_plain(message.header, message.source.author,
                theme_.UiFont(12, QFont::DemiBold),
                Qt::AlignLeft | Qt::AlignVCenter);
      const QFontMetrics author_metrics(theme_.UiFont(12, QFont::DemiBold));
      const qreal time_x =
          message.header.left() +
          author_metrics.horizontalAdvance(message.source.author) + 8;
      if (show_timestamps_) {
        add_plain(QRectF(time_x, message.header.top(),
                         std::max<qreal>(0, message.header.right() - time_x),
                         message.header.height()),
                  message.source.timestamp.toString("h:mm AP"),
                  theme_.UiFont(10, QFont::Normal),
                  Qt::AlignLeft | Qt::AlignVCenter);
      }
    }

    if (!message.reasoning_header.isNull()) {
      const QRectF header = message.reasoning_header;
      add_plain(
          QRectF(header.left() + 26, header.top(), header.width() - 34,
                 header.height()),
          message.source.reasoning_streaming ? QStringLiteral("Thinking...")
                                             : QStringLiteral("Thought"),
          theme_.UiFont(11, QFont::DemiBold), Qt::AlignLeft | Qt::AlignVCenter);
      add_plain(QRectF(header.right() - 90, header.top(), 82, header.height()),
                message.reasoning_expanded ? QStringLiteral("hide")
                                           : QStringLiteral("show"),
                theme_.UiFont(10, QFont::Normal),
                Qt::AlignRight | Qt::AlignVCenter);
    }

    if (message.reasoning_expanded && message.reasoning_document &&
        !message.reasoning_body.isNull()) {
      add_document(QRectF(message.reasoning_body.topLeft(),
                          message.reasoning_document->size()),
                   message.reasoning_document);
    }

    for (const LaidBlock& block : message.blocks) {
      if (HasCardHeader(block.source.kind)) {
        const QString title =
            block.source.kind == BlockKind::kQuote
                ? QStringLiteral("QUOTE")
                : block.source.language.toUpper();
        add_plain(QRectF(block.rect.left() + 12, block.rect.top(), 120,
                         kCodeHeaderHeight),
                  title, theme_.UiFont(10, QFont::Normal),
                  Qt::AlignLeft | Qt::AlignVCenter);
        add_plain(PreviewButtonRect(block), QStringLiteral("Preview"),
                  theme_.UiFont(10, QFont::Normal),
                  Qt::AlignRight | Qt::AlignVCenter);
        const QString copy_text =
            !copied_block_.isEmpty() && copied_block_ == block.source.text
                ? QStringLiteral("Copied")
                : QStringLiteral("Copy");
        add_plain(CopyButtonRect(block), copy_text,
                  theme_.UiFont(10, QFont::Normal),
                  Qt::AlignRight | Qt::AlignVCenter);
        if (block.document) {
          add_document(BlockTextRect(block), block.document);
        }
      } else if (block.source.kind == BlockKind::kImage) {
        if (block.preview.isNull()) {
          add_plain(QRectF(block.rect.left() + 44, block.rect.top() + 8,
                           block.rect.width() - 56, 18),
                    block.source.text.isEmpty() ? QStringLiteral("Image")
                                                : block.source.text,
                    theme_.UiFont(11, QFont::DemiBold),
                    Qt::AlignLeft | Qt::AlignVCenter);
          add_plain(QRectF(block.rect.left() + 44, block.rect.top() + 27,
                           block.rect.width() - 56, 16),
                    block.source.detail, MonoFont(10, QFont::Normal),
                    Qt::AlignLeft | Qt::AlignVCenter);
        }
      } else if (block.source.kind == BlockKind::kArtifact) {
        const QString title = block.source.language.isEmpty()
                                  ? QFileInfo(block.source.detail).fileName()
                                  : block.source.language;
        add_plain(QRectF(block.rect.left() + 44, block.rect.top() + 7,
                         block.rect.width() - 58, 18),
                  title.isEmpty() ? QStringLiteral("Artifact") : title,
                  theme_.UiFont(11, QFont::DemiBold),
                  Qt::AlignLeft | Qt::AlignVCenter);
        QString detail = block.source.detail;
        if (!block.source.text.isEmpty() && block.source.text != title) {
          detail = block.source.text + QStringLiteral(" · ") + detail;
        }
        add_plain(QRectF(block.rect.left() + 44, block.rect.top() + 26,
                         block.rect.width() - 58, 18),
                  detail, MonoFont(10, QFont::Normal),
                  Qt::AlignLeft | Qt::AlignVCenter);
      } else if (block.source.kind == BlockKind::kTool) {
        if (block.tool_group) {
          const QString label =
              block.tool_count == 1
                  ? QStringLiteral("1 action")
                  : QStringLiteral("%1 actions").arg(block.tool_count);
          const qreal label_width =
              QFontMetricsF(theme_.UiFont(11, QFont::DemiBold))
                  .horizontalAdvance(label) +
              8;
          add_plain(QRectF(block.rect.left() + 28, block.rect.top(),
                           label_width, 28),
                    label, theme_.UiFont(11, QFont::DemiBold),
                    Qt::AlignLeft | Qt::AlignVCenter);
          add_plain(QRectF(block.rect.left() + 30 + label_width,
                           block.rect.top(),
                           block.rect.width() - label_width - 62, 28),
                    block.tool_names, theme_.UiFont(11, QFont::Normal),
                    Qt::AlignLeft | Qt::AlignVCenter, true);
        } else {
          add_plain(QRectF(block.rect.left() + 28, block.rect.top(), 90, 28),
                    block.source.text, theme_.UiFont(11, QFont::DemiBold),
                    Qt::AlignLeft | Qt::AlignVCenter);
          if (block.rect.height() <= 28.5) {
            QString summary = block.source.detail;
            summary.replace(QLatin1Char('\n'), QLatin1Char(' '));
            add_plain(QRectF(block.rect.left() + 118, block.rect.top(),
                             block.rect.width() - 150, 28),
                      summary, theme_.UiFont(11, QFont::Normal),
                      Qt::AlignLeft | Qt::AlignVCenter, true);
          }
          if (block.document && block.rect.height() > 28.5) {
            add_document(QRectF(block.rect.left() + 12, block.rect.top() + 32,
                                block.document->size().width(),
                                block.document->size().height()),
                         block.document);
          }
        }
      } else if (block.document) {
        add_document(BlockTextRect(block), block.document);
      }
    }

    if (message.source.duration_secs >= 0 && !message.action_row.isNull()) {
      // The painted action row carries the turn duration; it is text on the
      // transcript like the rest of the row, so it must select and copy too.
      add_plain(QRectF(message.action_row.left(), message.action_row.top(), 72,
                       message.action_row.height()),
                QStringLiteral("⏱ %1").arg(
                    FormatTurnDuration(message.source.duration_secs)),
                theme_.UiFont(10, QFont::Normal),
                Qt::AlignLeft | Qt::AlignVCenter);
    }
    add_plain(message.reaction_footer, message.reaction_text,
              theme_.UiFont(10, QFont::Normal),
              Qt::AlignRight | Qt::AlignVCenter);
    selectable_runs_message_offsets_.push_back(runs.size());
  }
  selectable_runs_message_count_ = messages_.size();
  selectable_runs_valid_ = true;
  return selectable_runs_cache_;
}

void TranscriptWidget::InvalidateSelectableRuns() const {
  selectable_runs_cache_.clear();
  selectable_runs_message_offsets_.clear();
  selectable_runs_message_count_ = 0;
  selectable_runs_valid_ = false;
}

QRectF TranscriptWidget::BlockTextRect(const LaidBlock& block) const {
  if (block.document == nullptr) {
    return block.rect;
  }
  if (block.source.kind == BlockKind::kQuote) {
    return QRectF(block.rect.left() + kQuoteTextInsetLeft,
                  block.rect.top() + kCodeHeaderHeight + kQuoteTextInsetTop,
                  block.document->size().width(),
                  block.document->size().height());
  }
  if (IsCodeLikeBlock(block.source.kind)) {
    return QRectF(
        block.rect.left() + 12, block.rect.top() + kCodeHeaderHeight + 7,
        block.document->size().width(), block.document->size().height());
  }
  return QRectF(block.rect.topLeft(), block.document->size());
}

int TranscriptWidget::DocumentOffsetAt(const QTextDocument& document,
                                       const QPointF& local) {
  if (document.characterCount() <= 1) {
    return 0;
  }
  const qreal width = std::max<qreal>(1, document.size().width());
  const qreal height = std::max<qreal>(1, document.size().height());
  const QPointF hit(std::clamp(local.x(), qreal(0), width - 1),
                    std::clamp(local.y(), qreal(0), height - 1));
  // Walk the document's blocks instead of calling
  // QTextDocumentLayout::hitTest(). Qt's table hit test finds the cell under
  // the pointer but reports that cell's block start for almost every point
  // inside it, so text in a table could not be selected past the first cell.
  // blockBoundingRect() is table-aware and every cell owns its own blocks, so
  // this path works the same for prose, code and table cells.
  const QAbstractTextDocumentLayout* layout = document.documentLayout();
  if (layout == nullptr) {
    return 0;
  }
  QTextBlock best;
  QRectF best_rect;
  qreal best_score = std::numeric_limits<qreal>::max();
  for (QTextBlock block = document.begin(); block.isValid();
       block = block.next()) {
    if (block.length() <= 1) {
      continue;
    }
    const QTextLayout* block_layout = block.layout();
    if (block_layout == nullptr || block_layout->lineCount() == 0) {
      continue;
    }
    const QRectF rect = layout->blockBoundingRect(block);
    const qreal dx =
        hit.x() < rect.left()
            ? rect.left() - hit.x()
            : (hit.x() > rect.right() ? hit.x() - rect.right() : 0);
    const qreal dy =
        hit.y() < rect.top()
            ? rect.top() - hit.y()
            : (hit.y() > rect.bottom() ? hit.y() - rect.bottom() : 0);
    const qreal score = dy * 8 + dx;
    if (score < best_score) {
      best_score = score;
      best = block;
      best_rect = rect;
    }
  }
  if (!best.isValid()) {
    return 0;
  }
  const QTextLayout* block_layout = best.layout();
  const qreal block_y = hit.y() - best_rect.top();
  QTextLine line = block_layout->lineAt(0);
  qreal line_distance = std::numeric_limits<qreal>::max();
  for (int index = 0; index < block_layout->lineCount(); ++index) {
    const QTextLine candidate = block_layout->lineAt(index);
    const qreal top = candidate.y();
    const qreal bottom = top + candidate.height();
    const qreal distance = block_y < top
                               ? top - block_y
                               : (block_y > bottom ? block_y - bottom : 0);
    if (distance < line_distance) {
      line_distance = distance;
      line = candidate;
    }
  }
  // QTextLine::xToCursor() works in block coordinates, the same space as
  // cursorToX(), and already includes the line's textStart().
  const int offset =
      best.position() + line.xToCursor(hit.x() - best_rect.left());
  return std::clamp(offset, 0, document.characterCount() - 1);
}

int TranscriptWidget::PlainOffsetAt(const TextRun& run,
                                    const QPointF& position) {
  if (run.plain.isEmpty()) {
    return 0;
  }
  const QFontMetricsF metrics(run.font);
  const qreal advance = metrics.horizontalAdvance(run.plain);
  const qreal start =
      PlainTextOrigin(run.rect, run.plain, run.font, run.alignment);
  const qreal local = position.x() - start;
  if (local <= 0) {
    return 0;
  }
  if (local >= advance) {
    return run.plain.size();
  }
  // Map to the nearest character boundary. The old floor mapping put the
  // cursor before the character under the pointer until the pointer crossed
  // its right edge, so selecting a word by dragging over it could either drop
  // its last glyph or pick up the next word depending on where the release
  // landed. Document runs already use nearest-boundary hit testing.
  qreal previous = 0;
  for (int index = 0; index < run.plain.size(); ++index) {
    const qreal next = metrics.horizontalAdvance(run.plain.left(index + 1));
    if (local < (previous + next) / 2.0) {
      return index;
    }
    previous = next;
  }
  return run.plain.size();
}

bool TranscriptWidget::PositionBefore(const TextPosition& a,
                                       const TextPosition& b) {
  return a.run < b.run || (a.run == b.run && a.offset < b.offset);
}

bool TranscriptWidget::WordRangeAt(const TextPosition& hit,
                                   TextPosition* start,
                                   TextPosition* end) const {
  if (hit.run < 0) {
    return false;
  }
  const std::vector<TextRun>& runs = SelectableRuns();
  if (hit.run >= static_cast<int>(runs.size())) {
    return false;
  }
  const TextRun& run = runs[hit.run];
  TextPosition word_start{hit.run, 0};
  TextPosition word_end{hit.run, 0};
  if (run.document) {
    QTextCursor cursor(const_cast<QTextDocument*>(run.document.get()));
    const int limit = std::max(0, run.document->characterCount() - 1);
    cursor.setPosition(std::clamp(hit.offset, 0, limit));
    cursor.select(QTextCursor::WordUnderCursor);
    if (!cursor.hasSelection()) {
      return false;
    }
    const QTextBlock block = cursor.block();
    const auto expanded = ExpandUrlWord(
        block.text(), cursor.selectionStart() - block.position(),
        cursor.selectionEnd() - block.position());
    word_start.offset = block.position() + expanded.first;
    word_end.offset = block.position() + expanded.second;
  } else {
    auto is_word = [](QChar ch) {
      return ch.isLetterOrNumber() || ch == QLatin1Char('_') ||
             ch == QLatin1Char('-');
    };
    int first = std::clamp(hit.offset, 0, static_cast<int>(run.plain.size()));
    int last = first;
    while (first > 0 && is_word(run.plain.at(first - 1))) {
      --first;
    }
    while (last < run.plain.size() && is_word(run.plain.at(last))) {
      ++last;
    }
    const auto expanded = ExpandUrlWord(run.plain, first, last);
    word_start.offset = expanded.first;
    word_end.offset = expanded.second;
  }
  if (word_end.offset <= word_start.offset) {
    return false;
  }
  if (start != nullptr) {
    *start = word_start;
  }
  if (end != nullptr) {
    *end = word_end;
  }
  return true;
}

void TranscriptWidget::ApplyWordDragSelection(const TextPosition& hit) {
  TextPosition target_start = hit;
  TextPosition target_end = hit;
  if (WordRangeAt(hit, &target_start, &target_end)) {
    if (PositionBefore(target_start, word_anchor_start_)) {
      // Dragged before the original word: keep the original word whole at the
      // far end and extend to the start of the word under the pointer.
      selection_anchor_ = word_anchor_end_;
      selection_cursor_ = target_start;
    } else {
      selection_anchor_ = word_anchor_start_;
      selection_cursor_ = target_end;
    }
    return;
  }
  // Over whitespace or punctuation there is no word boundary to snap to. Fall
  // back to the exact caret so the drag still tracks the pointer.
  if (PositionBefore(hit, word_anchor_start_)) {
    selection_anchor_ = word_anchor_end_;
    selection_cursor_ = hit;
  } else {
    selection_anchor_ = word_anchor_start_;
    selection_cursor_ = hit;
  }
}

TranscriptWidget::TextPosition TranscriptWidget::TextPositionAt(
    const QPointF& position) const {
  const std::vector<TextRun>& runs = SelectableRuns();
  int best = -1;
  qreal best_score = std::numeric_limits<qreal>::max();
  for (int index = 0; index < static_cast<int>(runs.size()); ++index) {
    const QRectF rect = runs[index].rect;
    const qreal dx =
        position.x() < rect.left()
            ? rect.left() - position.x()
            : (position.x() > rect.right() ? position.x() - rect.right() : 0);
    const qreal dy =
        position.y() < rect.top()
            ? rect.top() - position.y()
            : (position.y() > rect.bottom() ? position.y() - rect.bottom() : 0);
    const qreal score = dy * 8 + dx;
    if (score < best_score) {
      best_score = score;
      best = index;
    }
  }
  if (best < 0) {
    return {};
  }
  const TextRun& run = runs[best];
  TextPosition result;
  result.run = best;
  if (run.document) {
    result.offset =
        DocumentOffsetAt(*run.document, position - run.rect.topLeft());
  } else {
    result.offset = PlainOffsetAt(run, position);
  }
  return result;
}

QString TranscriptWidget::LinkAt(const QPointF& position) const {
  const TextPosition hit = TextPositionAt(position);
  if (hit.run < 0) {
    return {};
  }
  const std::vector<TextRun>& runs = SelectableRuns();
  if (hit.run >= static_cast<int>(runs.size())) {
    return {};
  }
  const TextRun& run = runs[hit.run];
  if (!run.document) {
    return BareUrlAt(run.plain, hit.offset);
  }
  const QString href = AnchorHrefAt(*run.document, hit.offset);
  if (IsExternalUrl(href)) {
    return href.trimmed();
  }
  // A `MEDIA:` delivery tag renders as a `#media:` anchor: it names a file on
  // this machine, not an in-app reference, so the click follows it.
  if (!MediaPathFromHref(href).isEmpty()) {
    return href.trimmed();
  }
  // The renderer linkifies bare URLs for markdown links and GFM literals, but
  // a transcript built before that still holds the URL as plain text: follow it
  // from the text itself so old conversations are clickable too.
  QTextCursor cursor(run.document.get());
  cursor.setPosition(std::clamp(
      hit.offset, 0, std::max(0, run.document->characterCount() - 1)));
  const QTextBlock block = cursor.block();
  return BareUrlAt(block.text(), hit.offset - block.position());
}

void TranscriptWidget::OpenLink(const QString& url) {
  if (url.isEmpty()) {
    return;
  }
  if (open_url_handler_) {
    open_url_handler_(url);
    return;
  }
  const QString media_path = MediaPathFromHref(url);
  if (!media_path.isEmpty()) {
    // A detached window has no preview rail: hand the delivered file to the
    // OS handler, the same fallback the shell uses for un-previewable files.
    QDesktopServices::openUrl(QUrl::fromLocalFile(media_path));
    return;
  }
  // Hands the URL to the default browser's front-most window; the app never
  // spawns its own window, so the reader stays in one place.
  QDesktopServices::openUrl(QUrl(url));
}

QString TranscriptWidget::DocumentRange(const QTextDocument& document,
                                        int start, int end) {
  const int limit = std::max(0, document.characterCount() - 1);
  start = std::clamp(start, 0, limit);
  end = std::clamp(end, 0, limit);
  if (end < start) {
    std::swap(start, end);
  }
  // Walk the blocks instead of taking QTextCursor::selectedText(): across
  // table cells Qt hands back the boundary markers U+FDD0/U+FDD1 for ranges
  // that cover whole cells and nothing at all for ranges that end inside them
  // (or start inside them), so a copied table came out as one run-on word.
  // One line per block keeps prose identical and puts each table cell on its
  // own line.
  QString text;
  for (QTextBlock block = document.findBlock(start); block.isValid();
       block = block.next()) {
    if (block.position() > end) {
      break;
    }
    const int block_start = block.position();
    const int block_length = std::max(0, block.length() - 1);
    const int from = std::clamp(start - block_start, 0, block_length);
    const int to = std::clamp(end - block_start, 0, block_length);
    if (to <= from) {
      continue;
    }
    QString piece = block.text().mid(from, to - from);
    piece.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
    piece.replace(QChar::LineSeparator, QLatin1Char('\n'));
    piece.replace(QChar(0xFDD0), QLatin1Char('\n'));
    piece.remove(QChar(0xFDD1));
    if (piece.isEmpty()) {
      continue;
    }
    if (!text.isEmpty()) {
      text += QLatin1Char('\n');
    }
    text += piece;
  }
  return text;
}

bool TranscriptWidget::HasSelection() const {
  return selection_anchor_.run >= 0 && selection_cursor_.run >= 0 &&
         (selection_anchor_.run != selection_cursor_.run ||
          selection_anchor_.offset != selection_cursor_.offset);
}

void TranscriptWidget::ClearSelection() {
  const bool had_selection =
      selection_anchor_.run >= 0 || selection_cursor_.run >= 0;
  selection_anchor_ = {};
  selection_cursor_ = {};
  selecting_ = false;
  selecting_words_ = false;
  word_anchor_start_ = {};
  word_anchor_end_ = {};
  if (had_selection) {
    update();
  }
}

void TranscriptWidget::SelectAllText() {
  const std::vector<TextRun>& runs = SelectableRuns();
  if (runs.empty()) {
    ClearSelection();
    return;
  }
  selection_anchor_ = {0, 0};
  const TextRun& last = runs.back();
  const int offset = last.document
                         ? std::max(0, last.document->characterCount() - 1)
                         : last.plain.size();
  selection_cursor_ = {static_cast<int>(runs.size()) - 1, offset};
  selecting_ = false;
  selecting_words_ = false;
  setFocus(Qt::OtherFocusReason);
  update();
}

std::vector<TranscriptWidget::SelectionFragment>
TranscriptWidget::SelectionFragments(const std::vector<TextRun>& runs) const {
  if (!HasSelection()) {
    return {};
  }
  return SelectionFragmentsBetween(runs, selection_anchor_, selection_cursor_);
}

std::vector<TranscriptWidget::SelectionFragment>
TranscriptWidget::SelectionFragmentsBetween(const std::vector<TextRun>& runs,
                                            TextPosition start,
                                            TextPosition end) const {
  return SelectionFragmentsInRunRange(runs, start, end, 0,
                                      static_cast<int>(runs.size()) - 1);
}

std::vector<TranscriptWidget::SelectionFragment>
TranscriptWidget::SelectionFragmentsInRunRange(const std::vector<TextRun>& runs,
                                               TextPosition start,
                                               TextPosition end, int first_run,
                                               int last_run) const {
  std::vector<SelectionFragment> fragments;
  if (start.run < 0 || end.run < 0 || first_run > last_run) {
    return fragments;
  }
  if (start.run > end.run ||
      (start.run == end.run && start.offset > end.offset)) {
    std::swap(start, end);
  }
  const int begin = std::max(first_run, start.run);
  const int finish =
      std::min({last_run, end.run, static_cast<int>(runs.size()) - 1});
  for (int index = begin; index <= finish; ++index) {
    const TextRun& run = runs[index];
    const int length = run.document
                           ? std::max(0, run.document->characterCount() - 1)
                           : run.plain.size();
    int from = index == start.run ? start.offset : 0;
    int to = index == end.run ? end.offset : length;
    from = std::clamp(from, 0, length);
    to = std::clamp(to, 0, length);
    if (to > from) {
      fragments.push_back({index, from, to});
    }
  }
  return fragments;
}

QString TranscriptWidget::SelectedText() const {
  const std::vector<TextRun>& runs = SelectableRuns();
  QString text;
  for (const SelectionFragment& fragment : SelectionFragments(runs)) {
    const TextRun& run = runs[fragment.run];
    const QString piece =
        run.document
            ? DocumentRange(*run.document, fragment.from, fragment.to)
            : run.plain.mid(fragment.from, fragment.to - fragment.from);
    if (piece.isEmpty()) {
      continue;
    }
    if (!text.isEmpty()) {
      text += QLatin1Char('\n');
    }
    text += piece;
  }
  return text;
}

QColor TranscriptWidget::FirstCodeForegroundForTest() const {
  for (const LaidMessage& message : messages_) {
    for (const LaidBlock& block : message.blocks) {
      if (block.source.kind != BlockKind::kCode || !block.document) {
        continue;
      }
      const QTextBlock first = block.document->begin();
      if (first.begin() == first.end()) {
        continue;
      }
      return first.begin().fragment().charFormat().foreground().color();
    }
  }
  return QColor();
}

std::vector<std::pair<QRectF, QRectF>> TranscriptWidget::BlockRectsForTest(
    BlockKind kind) const {
  std::vector<std::pair<QRectF, QRectF>> rects;
  for (const LaidMessage& message : messages_) {
    for (const LaidBlock& block : message.blocks) {
      if (block.source.kind != kind) {
        continue;
      }
      rects.emplace_back(block.rect, BlockTextRect(block));
    }
  }
  return rects;
}

QString TranscriptWidget::HoveredCopyUnitTextForTest() const {
  if (hovered_message_ < 0 || hovered_unit_ < 0 ||
      hovered_message_ >= static_cast<int>(messages_.size())) {
    return QString();
  }
  const LaidMessage& message = messages_[hovered_message_];
  if (hovered_unit_ >= static_cast<int>(message.copy_units.size())) {
    return QString();
  }
  return message.copy_units[hovered_unit_].text;
}

std::vector<QRectF> TranscriptWidget::SelectionRects() const {
  return SelectionRectsBetween(SelectionFragments(SelectableRuns()));
}

std::vector<QRectF> TranscriptWidget::SelectionRectsBetween(
    const std::vector<SelectionFragment>& fragments) const {
  std::vector<QRectF> rects;
  const std::vector<TextRun>& runs = SelectableRuns();
  for (const SelectionFragment& fragment : fragments) {
    const TextRun& run = runs[fragment.run];
    if (run.document) {
      QTextBlock block = run.document->findBlock(fragment.from);
      while (block.isValid() && block.position() < fragment.to) {
        const int block_start = block.position();
        const int block_end = block_start + block.length() - 1;
        const int line_from = std::max(fragment.from, block_start);
        const int line_to = std::min(fragment.to, block_end);
        const QTextLayout* layout = block.layout();
        if (layout != nullptr && line_from < line_to) {
          const QRectF block_rect =
              run.document->documentLayout()->blockBoundingRect(block);
          for (int line_index = 0; line_index < layout->lineCount();
               ++line_index) {
            const QTextLine line = layout->lineAt(line_index);
            const int text_start = block_start + line.textStart();
            const int text_end = text_start + line.textLength();
            const int a = std::max(line_from, text_start);
            const int b = std::min(line_to, text_end);
            if (a >= b) {
              continue;
            }
            // QTextLine::cursorToX works in block coordinates, not line
            // coordinates. Subtracting text_start made every wrapped
            // continuation line resolve to its left edge, so the highlight
            // stopped after the first visual line.
            const qreal x1 = line.cursorToX(a - block_start);
            const qreal x2 = line.cursorToX(b - block_start);
            if (x2 <= x1) {
              continue;
            }
            rects.push_back(QRectF(run.rect.left() + block_rect.left() + x1,
                                   run.rect.top() + block_rect.top() + line.y(),
                                   x2 - x1, line.height()));
          }
        }
        block = block.next();
      }
    } else {
      const QFontMetricsF metrics(run.font);
      const qreal origin =
          PlainTextOrigin(run.rect, run.plain, run.font, run.alignment);
      const qreal x1 =
          origin + metrics.horizontalAdvance(run.plain.left(fragment.from));
      const qreal x2 =
          origin + metrics.horizontalAdvance(run.plain.left(fragment.to));
      rects.push_back(QRectF(x1, run.rect.top(), std::max<qreal>(1, x2 - x1),
                             run.rect.height()));
    }
  }
  return rects;
}

QRectF TranscriptWidget::SelectionBounds() const {
  return SelectionBoundsBetween(selection_anchor_, selection_cursor_);
}

QRectF TranscriptWidget::SelectionBoundsBetween(TextPosition start,
                                                TextPosition end) const {
  QRectF bounds;
  const std::vector<TextRun>& runs = SelectableRuns();
  for (const QRectF& rect : SelectionRectsBetween(
           SelectionFragmentsBetween(runs, start, end))) {
    bounds = bounds.isNull() ? rect : bounds.united(rect);
  }
  return bounds;
}

void TranscriptWidget::PaintSelection(QPainter& painter) {
  if (!HasSelection()) {
    return;
  }
  const std::vector<TextRun>& runs = SelectableRuns();
  if (runs.empty()) {
    return;
  }
  // Build only the selection rectangles that can land inside this repaint.
  // During a drag Qt asks for a small dirty band, but the selection itself can
  // span the whole transcript; recomputing every line made long selections
  // progressively laggier to drag.
  QRectF band = painter.clipBoundingRect();
  if (band.isNull()) {
    band = rect();
  }
  int first = 0;
  int lo = 0;
  int hi = static_cast<int>(runs.size());
  while (lo < hi) {
    const int mid = (lo + hi) / 2;
    if (runs[mid].rect.top() < band.top()) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  first = lo;
  while (first > 0 && runs[first - 1].rect.bottom() >= band.top()) {
    --first;
  }
  int last = first;
  while (last < static_cast<int>(runs.size()) &&
         runs[last].rect.top() <= band.bottom()) {
    ++last;
  }
  if (last <= first) {
    return;
  }
  const std::vector<QRectF> rects = SelectionRectsBetween(
      SelectionFragmentsInRunRange(runs, selection_anchor_, selection_cursor_,
                                   first, last - 1));
  if (rects.empty()) {
    return;
  }
  painted_selection_rect_count_ = static_cast<int>(rects.size());
  QColor wash = theme_.accent;
  wash.setAlpha(80);
  painter.save();
  painter.setPen(Qt::NoPen);
  painter.setBrush(wash);
  for (const QRectF& rect : rects) {
    painter.drawRect(rect);
  }
  painter.restore();
}

void TranscriptWidget::mouseMoveEvent(QMouseEvent* event) {
  const QPointF position = event->position();
  if (selecting_ && (event->buttons() & Qt::LeftButton)) {
    const TextPosition previous = selection_cursor_;
    const TextPosition previous_anchor = selection_anchor_;
    const QRectF word_bounds = selecting_words_ ? SelectionBounds() : QRectF();
    if (selecting_words_) {
      ApplyWordDragSelection(TextPositionAt(position));
    } else {
      selection_cursor_ = TextPositionAt(position);
    }
    const bool changed =
        selection_cursor_.run != previous.run ||
        selection_cursor_.offset != previous.offset ||
        selection_anchor_.run != previous_anchor.run ||
        selection_anchor_.offset != previous_anchor.offset;
    if (changed) {
      // Word drags can swap the anchor when the pointer reverses direction.
      // Repaint the union of the old and new selection so no previous word
      // highlight is left behind. Character drags only change the cursor, so
      // they keep the smaller old/new cursor band.
      QRectF dirty =
          selecting_words_ ? word_bounds.united(SelectionBounds())
                           : SelectionBoundsBetween(previous, selection_cursor_);
      if (!dirty.isNull()) {
        dirty = dirty.toAlignedRect().adjusted(-3, -3, 3, 3);
        update(dirty.toRect().intersected(rect()));
      } else {
        update();
      }
    }
    event->accept();
    return;
  }
  int hovered = -1;
  int hovered_unit = -1;
  QString action;
  for (std::size_t index = 0; index < messages_.size(); ++index) {
    const LaidMessage& message = messages_[index];
    const bool over_message =
        message.bounds.contains(position) &&
        (message.is_user || message.source.role == MessageRole::kSystem
             ? (message.bubble.contains(position) ||
                message.action_row.contains(position))
             : true);
    if (!over_message) {
      continue;
    }
    hovered = static_cast<int>(index);
    if (message.branch_rect.contains(position)) {
      action = QStringLiteral("branch");
    } else if (message.copy_rect.contains(position)) {
      action = QStringLiteral("copy");
    } else if (message.copy_full_rect.contains(position)) {
      action = QStringLiteral("copy_full");
    } else if (message.speak_rect.contains(position)) {
      action = QStringLiteral("speak");
    } else if (message.action_rect.contains(position)) {
      action = message.action_label == QStringLiteral("Edit")
                   ? QStringLiteral("edit")
                   : QStringLiteral("regenerate");
    } else if (message.react_rect.contains(position)) {
      action = QStringLiteral("react");
    } else {
      // Hovering anywhere in a unit reveals its chip, wherever that unit
      // starts: a reader pointing at the fourth paragraph of a run is still
      // pointing at the run, and the chip names the block that gets copied.
      for (std::size_t u = 0; u < message.copy_units.size(); ++u) {
        const LaidMessage::CopyUnit& unit = message.copy_units[u];
        if (unit.rect.contains(position)) {
          hovered_unit = static_cast<int>(u);
          action = QStringLiteral("copyblock");
          break;
        }
        if (unit.span.contains(position)) {
          hovered_unit = static_cast<int>(u);
          break;
        }
      }
    }
    break;
  }
  // A link under the pointer wins over a painted chip: the chip rects are
  // generous and must not turn a clickable URL into a copy button.
  const QString link = action.isEmpty() ? LinkAt(position) : QString();
  if (link != hovered_link_) {
    hovered_link_ = link;
    if (link.isEmpty()) {
      unsetCursor();
    } else {
      setCursor(Qt::PointingHandCursor);
    }
  }
  const QString link_target = MediaPathFromHref(link);
  const QString tooltip = !link.isEmpty()
                              ? (link_target.isEmpty() ? link : link_target)
                              : (action == QStringLiteral("edit")
                                     ? QStringLiteral("Edit and resend")
                                     : ActionTooltip(action));
  if (tooltip != toolTip()) {
    setToolTip(tooltip);
  }
  if (hovered != hovered_message_ || hovered_unit != hovered_unit_ ||
      action != hovered_action_) {
    hovered_message_ = hovered;
    hovered_unit_ = hovered_unit;
    hovered_action_ = action;
    update();
  }
  QWidget::mouseMoveEvent(event);
}

void TranscriptWidget::mousePressEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) {
    const QPointF position = event->position();
    press_position_ = position;
    for (std::size_t index = 0; index < messages_.size(); ++index) {
      const LaidMessage& message = messages_[index];
      if (!message.branch_rect.isNull() &&
          message.branch_rect.contains(position)) {
        if (branch_handler_) {
          branch_handler_(message.source, BodyText(message.source));
        }
        event->accept();
        return;
      }
      if (!message.copy_full_rect.isNull() &&
          message.copy_full_rect.contains(position)) {
        const QString text = MessageText(message.source);
        if (!text.isEmpty()) {
          QGuiApplication::clipboard()->setText(text);
          update();
        }
        event->accept();
        return;
      }
      if (!message.react_rect.isNull() &&
          message.react_rect.contains(position)) {
        if (react_handler_) {
          QMenu menu(this);
          QHash<QAction*, QString> reactions;
          const QStringList reaction_choices = {
              QStringLiteral("👍"), QStringLiteral("❤️"),  QStringLiteral("🎉"),
              QStringLiteral("👀"), QStringLiteral("✅"),
          };
          for (const QString& emoji : reaction_choices) {
            reactions.insert(menu.addAction(emoji), emoji);
          }
          QAction* chosen = menu.exec(event->globalPosition().toPoint());
          if (reactions.contains(chosen)) {
            react_handler_(message.source, reactions.value(chosen));
          }
        }
        event->accept();
        return;
      }
      if (!message.action_rect.isNull() &&
          message.action_rect.contains(position)) {
        const QString text = MessageText(message.source);
        if (message.action_label == QStringLiteral("Edit") && edit_handler_) {
          edit_handler_(message.source, text);
        } else if (message.action_label == QStringLiteral("Retry") &&
                   regenerate_handler_) {
          regenerate_handler_(message.source, text);
        }
        event->accept();
        return;
      }
      if (!message.speak_rect.isNull() &&
          message.speak_rect.contains(position)) {
        if (read_aloud_handler_) {
          read_aloud_handler_(message.source, MessageText(message.source));
        }
        event->accept();
        return;
      }
      if (!message.copy_rect.isNull() && message.copy_rect.contains(position)) {
        const QString text = MessageText(message.source);
        if (!text.isEmpty()) {
          QGuiApplication::clipboard()->setText(text);
          update();
        }
        event->accept();
        return;
      }
    }
    for (const LaidMessage& message : messages_) {
      for (const LaidMessage::CopyUnit& unit : message.copy_units) {
        if (!unit.rect.contains(position)) {
          continue;
        }
        QGuiApplication::clipboard()->setText(unit.text);
        copied_block_ = unit.text;
        InvalidateSelectableRuns();
        QTimer::singleShot(1200, this, [this]() {
          copied_block_.clear();
          InvalidateSelectableRuns();
          update();
        });
        update();
        event->accept();
        return;
      }
      for (const LaidBlock& block : message.blocks) {
        if (block.source.kind == BlockKind::kTool &&
            block.rect.height() >= 28 &&
            QRectF(block.rect.left(), block.rect.top(), block.rect.width(), 28)
                .contains(position)) {
          if (expanded_tools_.count(block.text) > 0) {
            expanded_tools_.erase(block.text);
          } else {
            expanded_tools_.insert(block.text);
          }
          layout_cache_.clear();
          Rebuild();
          update();
          event->accept();
          return;
        }
        if (HasCardHeader(block.source.kind) &&
            PreviewButtonRect(block).contains(position)) {
          const bool quote = block.source.kind == BlockKind::kQuote;
          OpenCodePreview(quote ? QuoteMarkdownText(block.source.text)
                                : block.source.text,
                          quote ? QStringLiteral("markdown")
                                : block.source.language);
          event->accept();
          return;
        }
        if (HasCardHeader(block.source.kind) &&
            CopyButtonRect(block).contains(position)) {
          QGuiApplication::clipboard()->setText(block.source.text);
          copied_block_ = block.source.text;
          InvalidateSelectableRuns();
          QTimer::singleShot(1200, this, [this]() {
            copied_block_.clear();
            InvalidateSelectableRuns();
            update();
          });
          update();
          event->accept();
          return;
        }
      }
    }
    for (std::size_t index = 0; index < messages_.size(); ++index) {
      const LaidMessage& message = messages_[index];
      if (!message.reasoning_header.isNull() &&
          message.reasoning_header.contains(position)) {
        const QString view_key = QStringLiteral("%1#%2")
                                     .arg(profile_name_)
                                     .arg(static_cast<qulonglong>(index));
        reasoning_expanded_[view_key] = !message.reasoning_expanded;
        layout_cache_.clear();
        Rebuild();
        update();
        event->accept();
        return;
      }
    }

    const TextPosition selected = TextPositionAt(position);
    if (selected.run >= 0) {
      selection_anchor_ = selected;
      selection_cursor_ = selected;
      selecting_ = true;
      selecting_words_ = false;
      setFocus(Qt::MouseFocusReason);
      update();
      event->accept();
      return;
    }
    ClearSelection();
  }
  QWidget::mousePressEvent(event);
}

void TranscriptWidget::mouseReleaseEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton && selecting_) {
    // A press and release on the same spot is a click: on a link it follows
    // the URL, anywhere else it collapses the selection as before. Travel means
    // the reader was selecting text (possibly out of a link), so the link is
    // left alone.
    const bool travelled =
        (event->position() - press_position_).manhattanLength() >
        QGuiApplication::styleHints()->startDragDistance();
    if (!travelled && !selecting_words_) {
      const QString link = LinkAt(event->position());
      if (!link.isEmpty()) {
        selecting_ = false;
        ClearSelection();
        OpenLink(link);
        event->accept();
        return;
      }
    }
    const TextPosition previous = selection_cursor_;
    const TextPosition next = TextPositionAt(event->position());
    if (selecting_words_) {
      ApplyWordDragSelection(next);
      selecting_ = false;
      selecting_words_ = false;
      update();
      event->accept();
      return;
    }
    selection_cursor_ = next;
    selecting_ = false;
    QRectF dirty = next.run < 0 ? SelectionBounds()
                                : SelectionBoundsBetween(previous, next);
    if (!dirty.isNull()) {
      update(dirty.toAlignedRect().adjusted(-3, -3, 3, 3).intersected(
          rect()));
    } else {
      update();
    }
    event->accept();
    return;
  }
  QWidget::mouseReleaseEvent(event);
}

void TranscriptWidget::mouseDoubleClickEvent(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton) {
    QWidget::mouseDoubleClickEvent(event);
    return;
  }
  const TextPosition hit = TextPositionAt(event->position());
  TextPosition start;
  TextPosition end;
  if (!WordRangeAt(hit, &start, &end)) {
    selecting_ = false;
    selecting_words_ = false;
    update();
    event->accept();
    return;
  }
  selection_anchor_ = start;
  selection_cursor_ = end;
  word_anchor_start_ = start;
  word_anchor_end_ = end;
  selecting_ = true;
  selecting_words_ = true;
  setFocus(Qt::MouseFocusReason);
  update();
  event->accept();
}

void TranscriptWidget::keyPressEvent(QKeyEvent* event) {
  if (event->matches(QKeySequence::Copy)) {
    const QString text = SelectedText();
    if (!text.isEmpty()) {
      QGuiApplication::clipboard()->setText(text);
      event->accept();
      return;
    }
  }
  if (event->matches(QKeySequence::SelectAll)) {
    SelectAllText();
    event->accept();
    return;
  }
  if (event->key() == Qt::Key_Escape && HasSelection()) {
    ClearSelection();
    event->accept();
    return;
  }
  QWidget::keyPressEvent(event);
}

void TranscriptWidget::contextMenuEvent(QContextMenuEvent* event) {
  const QPointF position = event->pos();
  const LaidMessage* hit = nullptr;
  for (const LaidMessage& message : messages_) {
    if (message.bounds.contains(position)) {
      hit = &message;
      break;
    }
  }
  if (hit == nullptr) {
    return;
  }
  QString body;
  for (const LaidBlock& block : hit->blocks) {
    if (block.source.kind == BlockKind::kTool) {
      continue;
    }
    if (!body.isEmpty()) {
      body += QStringLiteral("\n\n");
    }
    body += block.source.text;
  }
  QMenu menu(this);
  const QString link = LinkAt(position);
  QAction* open_link = nullptr;
  QAction* copy_link = nullptr;
  if (!link.isEmpty()) {
    open_link = menu.addAction(QStringLiteral("Open link"));
    copy_link = menu.addAction(QStringLiteral("Copy link address"));
    menu.addSeparator();
  }
  QAction* copy_selection = nullptr;
  if (HasSelection()) {
    copy_selection = menu.addAction(QStringLiteral("Copy selection"));
    menu.addSeparator();
  }
  QAction* copy = menu.addAction(QStringLiteral("Copy message"));
  copy->setEnabled(!body.isEmpty());
  QAction* copy_reasoning = nullptr;
  if (!hit->source.reasoning.trimmed().isEmpty()) {
    copy_reasoning = menu.addAction(QStringLiteral("Copy reasoning"));
  }
  QAction* edit = nullptr;
  QAction* regenerate = nullptr;
  QAction* read_aloud = nullptr;
  QAction* pin = nullptr;
  QAction* branch = nullptr;
  QAction* rewind = nullptr;
  QAction* delete_conversation = nullptr;
  QMenu* react_menu = nullptr;
  QHash<QAction*, QString> reactions;
  if (hit->source.role != MessageRole::kSystem) {
    branch = menu.addAction(QStringLiteral("Branch from here"));
    react_menu = menu.addMenu(QStringLiteral("React"));
    for (const QString& emoji :
         {QStringLiteral("👍"), QStringLiteral("❤️"), QStringLiteral("🎉"),
          QStringLiteral("👀"), QStringLiteral("✅")}) {
      QAction* reaction = react_menu->addAction(emoji);
      reactions.insert(reaction, emoji);
    }
    if (hit->source.role == MessageRole::kAssistant) {
      rewind = menu.addAction(QStringLiteral("Rewind last turn"));
    }
    delete_conversation = menu.addAction(QStringLiteral("Delete conversation"));
  }
  if (hit->source.role == MessageRole::kAssistant && !body.isEmpty()) {
    read_aloud = menu.addAction(QStringLiteral("Read aloud"));
    pin = menu.addAction(QStringLiteral("Pin to context"));
  }
  if (hit->action_label == QStringLiteral("Edit")) {
    edit = menu.addAction(QStringLiteral("Edit and resend"));
  } else if (hit->action_label == QStringLiteral("Retry")) {
    regenerate = menu.addAction(QStringLiteral("Regenerate reply"));
  }
  QAction* chosen = menu.exec(event->globalPos());
  if (open_link != nullptr && chosen == open_link) {
    OpenLink(link);
  } else if (copy_link != nullptr && chosen == copy_link) {
    const QString media_path = MediaPathFromHref(link);
    QGuiApplication::clipboard()->setText(
        media_path.isEmpty() ? link : media_path);
  } else if (copy_selection != nullptr && chosen == copy_selection) {
    const QString text = SelectedText();
    if (!text.isEmpty()) {
      QGuiApplication::clipboard()->setText(text);
    }
  } else if (chosen == copy) {
    QGuiApplication::clipboard()->setText(body);
  } else if (copy_reasoning != nullptr && chosen == copy_reasoning) {
    QGuiApplication::clipboard()->setText(hit->source.reasoning);
  } else if (edit != nullptr && chosen == edit && edit_handler_) {
    edit_handler_(hit->source, body);
  } else if (regenerate != nullptr && chosen == regenerate &&
             regenerate_handler_) {
    regenerate_handler_(hit->source, body);
  } else if (read_aloud != nullptr && chosen == read_aloud &&
             read_aloud_handler_) {
    read_aloud_handler_(hit->source, body);
  } else if (pin != nullptr && chosen == pin && pin_handler_) {
    pin_handler_(hit->source, body);
  } else if (branch != nullptr && chosen == branch && branch_handler_) {
    branch_handler_(hit->source, body);
  } else if (rewind != nullptr && chosen == rewind && rewind_handler_) {
    rewind_handler_(hit->source, body);
  } else if (reactions.contains(chosen) && react_handler_) {
    react_handler_(hit->source, reactions.value(chosen));
  } else if (delete_conversation != nullptr && chosen == delete_conversation &&
             delete_conversation_handler_) {
    delete_conversation_handler_();
  }
  event->accept();
}

bool TranscriptWidget::SameMessage(const ChatMessage& a,
                                   const ChatMessage& b) {
  if (a.id != b.id || a.row_id != b.row_id || a.role != b.role ||
      a.author != b.author || a.timestamp != b.timestamp ||
      a.streaming != b.streaming || a.reasoning != b.reasoning ||
      a.reasoning_streaming != b.reasoning_streaming ||
      a.raw_text != b.raw_text || a.duration_secs != b.duration_secs ||
      a.blocks.size() != b.blocks.size() ||
      a.reactions.size() != b.reactions.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.blocks.size(); ++i) {
    const MessageBlock& left = a.blocks[i];
    const MessageBlock& right = b.blocks[i];
    if (left.kind != right.kind || left.text != right.text ||
        left.language != right.language || left.detail != right.detail ||
        left.id != right.id) {
      return false;
    }
  }
  for (std::size_t i = 0; i < a.reactions.size(); ++i) {
    if (a.reactions[i].emoji != b.reactions[i].emoji ||
        a.reactions[i].author != b.reactions[i].author) {
      return false;
    }
  }
  return true;
}

void TranscriptWidget::SetSnapshot(
    std::shared_ptr<const ProfileSnapshot> snapshot) {
  const int width = std::max<qreal>(320, this->width());
  if (!snapshot) {
    ClearSelection();
    InvalidateSelectableRuns();
    snapshot_ = nullptr;
    messages_.clear();
    laid_out_width_ = 0;
    last_reused_messages_ = 0;
    content_height_ = 0;
    setFixedHeight(0);
    search_matches_.clear();
    search_current_ = -1;
    UpdateCaretAnimation();
    update();
    return;
  }

  const bool same_profile =
      snapshot_ != nullptr && snapshot_->name == snapshot->name;
  // A profile switch is a cache lookup when the snapshot has not changed and
  // the transcript width is the same. Copying the laid-out vector only copies
  // shared_ptr/QString handles; the QTextDocuments stay shared.
  const auto cached = layout_cache_.find(snapshot->name);
  if (cached != layout_cache_.end() &&
      cached->second.revision == snapshot->revision &&
      cached->second.width == width) {
    if (!same_profile) {
      ClearSelection();
    }
    snapshot_ = std::move(snapshot);
    messages_ = cached->second.messages;
    laid_out_width_ = width;
    last_reused_messages_ = static_cast<int>(messages_.size());
    InvalidateSelectableRuns();
    content_height_ = cached->second.content_height;
    setFixedHeight(content_height_);
    RecomputeSearch();
    UpdateCaretAnimation();
    update();
    return;
  }

  // Streaming publishes the same transcript with only the tail changed. Reuse
  // the laid-out prefix instead of rebuilding every QTextDocument. Comparing
  // content (not the revision counter) is what makes that possible: revision
  // increments even when only the last assistant block grew.
  int reuse = 0;
  if (same_profile && laid_out_width_ == width) {
    const std::size_t limit =
        std::min(messages_.size(), snapshot->messages.size());
    while (static_cast<std::size_t>(reuse) < limit &&
           SameMessage(messages_[reuse].source,
                       snapshot->messages[reuse])) {
      ++reuse;
    }
  }
  if (!same_profile) {
    ClearSelection();
  }
  snapshot_ = std::move(snapshot);
  Rebuild(reuse, same_profile && reuse > 0);
  RecomputeSearch();
  update();
}

void TranscriptWidget::SetProfileName(const QString& name) {
  profile_name_ = name;
}

void TranscriptWidget::Rebuild(int reuse_messages, bool preserve_selection) {
  if (!preserve_selection) {
    ClearSelection();
  }
  if (!snapshot_) {
    InvalidateSelectableRuns();
    messages_.clear();
    laid_out_width_ = 0;
    last_reused_messages_ = 0;
    content_height_ = 0;
    setFixedHeight(0);
    UpdateCaretAnimation();
    return;
  }

  const qreal width = std::max<qreal>(320, this->width());
  const int limit =
      static_cast<int>(std::min(messages_.size(), snapshot_->messages.size()));
  const int reuse = std::clamp(reuse_messages, 0, limit);
  // Keep the selectable runs for messages that were laid out unchanged. This
  // is the streaming fast path: the transcript can be large while only the
  // tail grows, and rebuilding every run was dominating the paint thread.
  // One offset is recorded per message with runs built, so the table only
  // describes `count_` messages when both sizes agree. Treat any mismatch as
  // a cache miss: slicing `runs` at a stale offset duplicates runs instead of
  // dropping them and breaks the top-to-bottom order the band search needs.
  const std::size_t runs_reuse =
      preserve_selection &&
              selectable_runs_message_offsets_.size() ==
                  static_cast<std::size_t>(selectable_runs_message_count_)
          ? std::min(static_cast<std::size_t>(reuse),
                     static_cast<std::size_t>(selectable_runs_message_count_))
          : 0;
  if (runs_reuse > 0) {
    selectable_runs_cache_.resize(
        selectable_runs_message_offsets_[runs_reuse - 1]);
    selectable_runs_message_offsets_.resize(runs_reuse);
    selectable_runs_message_count_ = runs_reuse;
    selectable_runs_valid_ = false;
  } else {
    InvalidateSelectableRuns();
  }
  if (reuse == 0) {
    messages_.clear();
  } else {
    messages_.resize(static_cast<std::size_t>(reuse));
  }
  qreal y = 26;
  bool has_user_before = false;
  for (int prior = 0; prior < reuse; ++prior) {
    const LaidMessage& earlier = messages_[prior];
    if (earlier.source.role == MessageRole::kUser &&
        earlier.source.row_id > 0) {
      has_user_before = true;
    }
  }
  if (reuse > 0) {
    y = messages_.back().bounds.bottom() + kMessageGap;
  }
  for (std::size_t message_index = static_cast<std::size_t>(reuse);
       message_index < snapshot_->messages.size(); ++message_index) {
    const ChatMessage& message = snapshot_->messages[message_index];
    LaidMessage laid_out;
    laid_out.source = message;
    laid_out.index = message_index;
    laid_out.is_user = message.role == MessageRole::kUser;
    if (message.role == MessageRole::kSystem) {
      BuildSystemMessage(message, width, y, &laid_out);
    } else if (laid_out.is_user) {
      BuildUserMessage(message, width, y, &laid_out);
    } else {
      BuildAssistantMessage(message, width, y, message_index, &laid_out);
    }
    laid_out.bounds = QRectF(0, y, width, laid_out.bounds.height());
    if (message.role != MessageRole::kSystem) {
      if (laid_out.is_user) {
        if (message.row_id > 0) {
          laid_out.action_label = QStringLiteral("Edit");
        }
      } else if (message.row_id > 0 && !message.streaming && has_user_before) {
        laid_out.action_label = QStringLiteral("Retry");
      }
      if (laid_out.is_user && message.row_id > 0) {
        has_user_before = true;
      }
    }
    LayoutMessageActions(&laid_out, message);
    messages_.push_back(std::move(laid_out));
    y += messages_.back().bounds.height() + kMessageGap;
  }
  laid_out_width_ = static_cast<int>(width);
  last_reused_messages_ = reuse;
  if (has_request_) {
    const qreal card_width =
        std::max<qreal>(280, width - kContentLeft - kRightPadding);
    request_bar_->setFixedWidth(static_cast<int>(card_width));
    int card_height =
        request_bar_->heightForWidth(static_cast<int>(card_width));
    if (card_height <= 0) {
      card_height = request_bar_->height();
    }
    card_height = std::max(76, card_height);
    request_bar_->setGeometry(static_cast<int>(kContentLeft),
                              static_cast<int>(y), static_cast<int>(card_width),
                              card_height);
    request_bar_->show();
    y += card_height + 14;
  } else {
    request_bar_->hide();
  }
  content_height_ = static_cast<int>(y + 26);
  setFixedHeight(content_height_);
  UpdateCaretAnimation();

  // Only a full layout refreshes the cache. Streaming updates reuse the prefix
  // and would otherwise copy the whole laid-out vector on every token. A stale
  // cache entry is harmless: switching back re-lays out from the transcript
  // because its revision no longer matches.
  if (snapshot_ && reuse == 0) {
    LayoutCache cache;
    cache.revision = snapshot_->revision;
    cache.width = static_cast<int>(width);
    cache.content_height = content_height_;
    cache.messages = messages_;
    layout_cache_[snapshot_->name] = std::move(cache);
    if (layout_cache_.size() > 8) {
      // Bound the layout cache: eight profiles of 120 messages is already a
      // lot of QTextDocuments. The oldest key is dropped first.
      layout_cache_.erase(layout_cache_.begin());
    }
  }
}

void TranscriptWidget::BuildAssistantMessage(const ChatMessage& message,
                                             qreal width, qreal start_y,
                                             std::size_t message_index,
                                             LaidMessage* laid_out) {
  const qreal content_width =
      std::min(content_max_width_, width - kContentLeft - kRightPadding);
  bool only_tools = !message.blocks.empty();
  for (const MessageBlock& block : message.blocks) {
    if (block.kind != BlockKind::kTool) {
      only_tools = false;
      break;
    }
  }
  const bool has_reasoning = !message.reasoning.trimmed().isEmpty();
  if (only_tools && !has_reasoning) {
    laid_out->avatar = QRectF();
    laid_out->header = QRectF();
  } else {
    laid_out->avatar = QRectF(28, start_y + 1, kAvatarSize, kAvatarSize);
    laid_out->header = QRectF(kContentLeft, start_y, content_width, 18);
  }

  qreal y = start_y + (only_tools && !has_reasoning ? 0 : 24);

  if (has_reasoning) {
    const QString view_key = QStringLiteral("%1#%2")
                                 .arg(profile_name_)
                                 .arg(static_cast<qulonglong>(message_index));
    const auto stored = reasoning_expanded_.find(view_key);
    // Reasoning follows the Appearance preference until the user explicitly
    // opens or closes a particular trace.
    const bool expanded = stored != reasoning_expanded_.end()
                              ? stored->second
                              : !reasoning_collapsed_;
    laid_out->reasoning_expanded = expanded;
    laid_out->reasoning_header = QRectF(kContentLeft, y, content_width, 26);
    y += 30;
    if (expanded) {
      const QColor muted = theme_.text_secondary;
      const QString html =
          QStringLiteral(
              "<div style=\"color:%1;font-size:12px;line-height:17px;\">%2"
              "</div>")
              .arg(muted.name(),
                   InlineHtml(message.reasoning)
                       .replace(QStringLiteral("\n"), QStringLiteral("<br/>")));
      QFont font = theme_.UiFont(12, QFont::Normal);
      font.setItalic(true);
      laid_out->reasoning_document =
          MakeDocument(html, font, content_width - 24, 17);
      const qreal body_height = laid_out->reasoning_document->size().height();
      laid_out->reasoning_body =
          QRectF(kContentLeft + 12, y, content_width - 24, body_height);
      y += body_height + 10;
    }
    y += 4;
  }

  for (std::size_t block_index = 0; block_index < message.blocks.size();
       ++block_index) {
    const MessageBlock& block = message.blocks[block_index];
    LaidBlock laid_block;
    laid_block.source = block;
    if (block.kind == BlockKind::kHeading) {
      const int level = qBound(1, block.detail.toInt(), 6);
      const int size = level == 1 ? 20 : (level == 2 ? 16 : 14);
      const qreal line_height = level == 1 ? 27 : (level == 2 ? 24 : 21);
      if (block_index > 0) {
        y += level == 1 ? 8 : 5;
      }
      QFont font = theme_.UiFont(size, QFont::DemiBold);
      const QString html =
          QStringLiteral("<div style=\"margin:0;color:%1;\">%2</div>")
              .arg(theme_.foreground.name(), InlineHtml(block.text));
      laid_block.document =
          MakeDocument(html, font, content_width, line_height);
      laid_block.rect = QRectF(kContentLeft, y, content_width,
                               laid_block.document->size().height());
      y += laid_block.rect.height() + (level == 1 ? 8 : 5);
    } else if (block.kind == BlockKind::kParagraph) {
      QFont font = theme_.UiFont(13, QFont::Normal);
      laid_block.document =
          MakeDocument(ParagraphHtml(block.text, theme_), font, content_width,
                       kParagraphLineHeight);
      laid_block.rect = QRectF(kContentLeft, y, content_width,
                               laid_block.document->size().height());
      y += laid_block.rect.height() + 10;
    } else if (block.kind == BlockKind::kBullet) {
      QFont font = theme_.UiFont(13, QFont::Normal);
      const qreal indent = block.detail.startsWith(QStringLiteral("task:"))
                               ? 22
                               : (block.detail.isEmpty() ? 14 : 24);
      const qreal bullet_width = content_width - indent;
      laid_block.document =
          MakeDocument(ParagraphHtml(block.text, theme_), font, bullet_width,
                       kParagraphLineHeight);
      laid_block.rect = QRectF(kContentLeft + indent, y, bullet_width,
                               laid_block.document->size().height());
      y += laid_block.rect.height() + 5;
    } else if (block.kind == BlockKind::kQuote) {
      QFont font = theme_.UiFont(13, QFont::Normal);
      QString escaped = InlineHtml(block.text);
      escaped.replace(QStringLiteral("\n"), QStringLiteral("<br/>"));
      const QString html =
          QStringLiteral("<div style=\"margin:0;color:%1;\">%2</div>")
              .arg(theme_.text_secondary.name(), escaped);
      const qreal quote_width = std::max<qreal>(
          1, content_width - kQuoteTextInsetLeft - kQuoteTextInsetRight);
      laid_block.document =
          MakeDocument(html, font, quote_width, kParagraphLineHeight);
      laid_block.rect = QRectF(
          kContentLeft, y, content_width,
          kCodeHeaderHeight + laid_block.document->size().height() +
              kQuoteTextInsetTop + kQuoteTextInsetBottom);
      y += laid_block.rect.height() + 8;
    } else if (block.kind == BlockKind::kRule) {
      laid_block.rect = QRectF(kContentLeft, y, content_width, 1);
      y += 13;
    } else if (block.kind == BlockKind::kTable) {
      QFont font = theme_.UiFont(12, QFont::Normal);
      const QString html =
          QStringLiteral("<div style=\"color:%1;font-size:12px;\">%2</div>")
              .arg(theme_.foreground.name(), block.detail);
      laid_block.document =
          MakeDocument(html, font, content_width, kParagraphLineHeight);
      laid_block.rect = QRectF(kContentLeft, y, content_width,
                               laid_block.document->size().height());
      y += laid_block.rect.height() + 12;
    } else if (block.kind == BlockKind::kCode ||
               block.kind == BlockKind::kDiff ||
               block.kind == BlockKind::kMath ||
               block.kind == BlockKind::kMermaid) {
      if (block.kind == BlockKind::kDiff) {
        laid_block.source.language = QStringLiteral("diff");
      } else if (block.kind == BlockKind::kMath) {
        laid_block.source.language = QStringLiteral("math");
      } else if (block.kind == BlockKind::kMermaid) {
        laid_block.source.language = QStringLiteral("mermaid");
      } else if (laid_block.source.language.trimmed().isEmpty()) {
        // Fences often omit the language. Recognise self-describing payloads
        // so their Preview button still appears.
        const QString head = block.text.trimmed().left(64).toLower();
        if (head.startsWith(QStringLiteral("<svg"))) {
          laid_block.source.language = QStringLiteral("svg");
        } else if (head.startsWith(QStringLiteral("{\\rtf"))) {
          laid_block.source.language = QStringLiteral("rtf");
        } else if (head.startsWith(QStringLiteral("<!doctype html")) ||
                   head.startsWith(QStringLiteral("<html"))) {
          laid_block.source.language = QStringLiteral("html");
        }
      }
      QFont font = MonoFont(12, QFont::Normal);
      laid_block.document = MakeDocument(
          HighlightCode(block.text, laid_block.source.language, theme_), font,
          content_width - 24, CodeLineHeight());
      // Wrapped source lines make the laid-out document taller than the raw
      // newline count. Size the card from the document, not the source, or the
      // last lines paint outside the card.
      const qreal body_height = laid_block.document->size().height();
      const qreal code_height = kCodeHeaderHeight + body_height + 14;
      laid_block.rect = QRectF(kContentLeft, y, content_width, code_height);
      y += code_height + 11;
    } else if (block.kind == BlockKind::kImage) {
      const QUrl url(block.detail);
      QString path;
      if (url.isLocalFile()) {
        path = url.toLocalFile();
      } else if (url.scheme().isEmpty()) {
        path = block.detail;
      }
      QSize image_size;
      if (!path.isEmpty() && QFileInfo::exists(path)) {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        image_size = reader.size();
        if (image_size.isValid() && !image_size.isEmpty()) {
          const qreal scale = std::min<qreal>(
              1.0, std::min<qreal>(420.0 / image_size.width(),
                                   240.0 / image_size.height()));
          image_size = QSize(static_cast<int>(image_size.width() * scale),
                             static_cast<int>(image_size.height() * scale));
          QImage image = reader.read();
          if (!image.isNull()) {
            laid_block.preview = QPixmap::fromImage(image.scaled(
                image_size, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            image_size = laid_block.preview.size();
          }
        }
      }
      const qreal image_height =
          laid_block.preview.isNull() ? 52 : laid_block.preview.height();
      const qreal image_width =
          laid_block.preview.isNull()
              ? content_width
              : std::min<qreal>(content_width, laid_block.preview.width() + 20);
      laid_block.rect = QRectF(kContentLeft, y, image_width, image_height);
      y += image_height + 11;
    } else if (block.kind == BlockKind::kArtifact) {
      laid_block.rect = QRectF(kContentLeft, y, content_width, 52);
      y += 52 + 9;
    } else if (block.kind == BlockKind::kFootnote) {
      QFont font = theme_.UiFont(11, QFont::Normal);
      const QString html = ParagraphHtml(
          QStringLiteral("[%1] %2").arg(block.detail, block.text), theme_);
      laid_block.document = MakeDocument(html, font, content_width - 18, 16);
      laid_block.rect = QRectF(kContentLeft + 18, y, content_width - 18,
                               laid_block.document->size().height());
      y += laid_block.rect.height() + 5;
    } else if (block.kind == BlockKind::kTool) {
      // Consecutive tool calls collapse into one summary row by default. A
      // long agent turn can run dozens of tools; rendering each as its own
      // 28px row buried the answer and the next prompt.
      std::size_t run_end = block_index;
      while (run_end + 1 < message.blocks.size() &&
             message.blocks[run_end + 1].kind == BlockKind::kTool) {
        ++run_end;
      }
      const int run_size = static_cast<int>(run_end - block_index) + 1;
      if (run_size > 1) {
        const QString group_key =
            QStringLiteral("g%1:%2").arg(message_index).arg(block_index);
        QStringList names;
        for (std::size_t j = block_index; j <= run_end; ++j) {
          const QString name = message.blocks[j].text;
          if (!name.isEmpty() && !names.contains(name)) {
            names.append(name);
          }
        }
        LaidBlock summary;
        summary.source = block;
        summary.tool_group = true;
        summary.tool_count = run_size;
        summary.tool_names = names.join(QStringLiteral(", "));
        summary.text = group_key;
        summary.rect = QRectF(kContentLeft, y, content_width, 28);
        laid_out->blocks.push_back(std::move(summary));
        y += 28 + 7;

        if (expanded_tools_.count(group_key) == 0) {
          block_index = run_end;
          continue;
        }
        for (std::size_t j = block_index; j <= run_end; ++j) {
          const MessageBlock& tool = message.blocks[j];
          LaidBlock row;
          row.source = tool;
          const QString tool_key =
              QStringLiteral("%1:%2").arg(message_index).arg(j);
          const bool expanded = expanded_tools_.count(tool_key) > 0;
          qreal tool_height = 28;
          if (expanded && !tool.detail.isEmpty()) {
            QFont font = MonoFont(10, QFont::Normal);
            row.document = MakeDocument(
                HighlightCode(tool.detail, QStringLiteral("text"), theme_),
                font, content_width - 24, 15);
            tool_height += row.document->size().height() + 10;
          }
          row.rect = QRectF(kContentLeft, y, content_width, tool_height);
          row.text = tool_key;
          y += tool_height + 7;
          laid_out->blocks.push_back(std::move(row));
        }
        block_index = run_end;
        continue;
      }
      const QString tool_key =
          QStringLiteral("%1:%2").arg(message_index).arg(block_index);
      const bool expanded = expanded_tools_.count(tool_key) > 0;
      qreal tool_height = 28;
      if (expanded && !block.detail.isEmpty()) {
        QFont font = MonoFont(10, QFont::Normal);
        laid_block.document = MakeDocument(
            HighlightCode(block.detail, QStringLiteral("text"), theme_), font,
            content_width - 24, 15);
        tool_height += laid_block.document->size().height() + 10;
      }
      laid_block.rect = QRectF(kContentLeft, y, content_width, tool_height);
      laid_block.text = tool_key;
      y += tool_height + 7;
    }
    laid_out->blocks.push_back(std::move(laid_block));
  }
  BuildCopyUnits(laid_out);
  // Reserve the desktop hover-action row even while it is invisible. Every
  // message item mounts the row so revealing it on hover never shifts the
  // transcript. Tool-only replies get the same copy/copy-full actions.
  laid_out->action_row =
      QRectF(kContentLeft, y + 2, content_width, kActionRowHeight);
  y += kActionRowHeight + 2;
  laid_out->bounds = QRectF(0, start_y, width, y - start_y);
  laid_out->reaction_text = ReactionFooterText(message);
  if (!laid_out->reaction_text.isEmpty()) {
    laid_out->reaction_footer = QRectF(kContentLeft, y + 2, content_width, 18);
    laid_out->bounds.setHeight(y + 22 - start_y);
  }
}

QString TranscriptWidget::MessageText(const ChatMessage& message) {
  if (message.role == MessageRole::kUser) {
    return UserMessageText(message);
  }
  QString text;
  for (const MessageBlock& block : message.blocks) {
    if (block.kind == BlockKind::kRule) {
      continue;
    }
    const QString block_text = ClipboardBlockText(block);
    if (!block_text.trimmed().isEmpty()) {
      if (!text.isEmpty()) {
        text += QStringLiteral("\n\n");
      }
      text += block_text;
    }
  }
  return text;
}

QString TranscriptWidget::BodyText(const ChatMessage& message) {
  QString text;
  for (const MessageBlock& block : message.blocks) {
    if (block.kind == BlockKind::kTool || block.kind == BlockKind::kRule) {
      continue;
    }
    const QString block_text = ClipboardBlockText(block);
    if (block_text.trimmed().isEmpty()) {
      continue;
    }
    if (!text.isEmpty()) {
      text += QStringLiteral("\n\n");
    }
    text += block_text;
  }
  return text;
}

QString TranscriptWidget::ActionTooltip(const QString& action) {
  if (action == QStringLiteral("branch")) {
    return QStringLiteral("Branch in new chat");
  }
  if (action == QStringLiteral("copy")) {
    return QStringLiteral("Copy");
  }
  if (action == QStringLiteral("copy_full")) {
    return QStringLiteral("Copy full response");
  }
  if (action == QStringLiteral("copyblock")) {
    return QStringLiteral("Copy block");
  }
  if (action == QStringLiteral("speak")) {
    return QStringLiteral("Read aloud");
  }
  if (action == QStringLiteral("regenerate")) {
    return QStringLiteral("Refresh");
  }
  if (action == QStringLiteral("react")) {
    return QStringLiteral("React");
  }
  return QString();
}

void TranscriptWidget::LayoutMessageActions(LaidMessage* message,
                                            const ChatMessage& source) {
  if (message == nullptr || message->action_row.isNull()) {
    return;
  }
  const QString body = BodyText(source);
  const bool system = source.role == MessageRole::kSystem;
  QStringList actions;
  if (!system) {
    actions.push_back(QStringLiteral("branch"));
  }
  if (!body.isEmpty()) {
    actions.push_back(QStringLiteral("copy"));
    actions.push_back(QStringLiteral("copy_full"));
    if (!system) {
      actions.push_back(QStringLiteral("speak"));
    }
  }
  if (message->action_label == QStringLiteral("Edit")) {
    actions.push_back(QStringLiteral("edit"));
  } else if (message->action_label == QStringLiteral("Retry")) {
    actions.push_back(QStringLiteral("regenerate"));
  }
  if (!system) {
    actions.push_back(QStringLiteral("react"));
  }

  qreal x = message->action_row.right() - actions.size() * kActionRowButton -
            (actions.size() - 1) * kActionRowGap;
  const qreal top = message->action_row.top() +
                    (message->action_row.height() - kActionRowButton) / 2.0;
  for (const QString& action : actions) {
    const QRectF button(x, top, kActionRowButton, kActionRowButton);
    if (action == QStringLiteral("branch")) {
      message->branch_rect = button;
    } else if (action == QStringLiteral("copy")) {
      message->copy_rect = button;
    } else if (action == QStringLiteral("copy_full")) {
      message->copy_full_rect = button;
    } else if (action == QStringLiteral("speak")) {
      message->speak_rect = button;
    } else if (action == QStringLiteral("edit") ||
               action == QStringLiteral("regenerate")) {
      message->action_rect = button;
    } else if (action == QStringLiteral("react")) {
      message->react_rect = button;
    }
    x += kActionRowButton + kActionRowGap;
  }
}

void TranscriptWidget::BuildSystemMessage(const ChatMessage& message,
                                          qreal width, qreal start_y,
                                          LaidMessage* laid_out) {
  // Slash-command feedback: a quiet centred pill so it reads as a note, not
  // as something the model said.
  const QString text = MessageText(message);
  QFont font = MonoFont(10, QFont::Normal);
  const qreal max_width = std::min<qreal>(560, width - 120);
  auto document =
      MakeDocument(ParagraphHtml(text, theme_), font, max_width - 24, 15);
  const qreal pill_width =
      std::min<qreal>(max_width, document->idealWidth() + 26);
  document->setTextWidth(pill_width - 26);
  const qreal pill_height = document->size().height() + 12;
  const qreal pill_x = (width - pill_width) / 2.0;
  laid_out->bubble = QRectF(pill_x, start_y + 2, pill_width, pill_height);
  laid_out->bubble_document = std::move(document);
  laid_out->action_row =
      QRectF(kContentLeft, start_y + pill_height + 6,
             width - kContentLeft - kRightPadding, kActionRowHeight);
  laid_out->bounds =
      QRectF(0, start_y, width, pill_height + 4 + kActionRowHeight + 4);
}

void TranscriptWidget::BuildUserMessage(const ChatMessage& message, qreal width,
                                        qreal start_y, LaidMessage* laid_out) {
  const qreal max_bubble_width = std::min<qreal>(640, width * 0.68);
  const QString text = UserMessageText(message);
  QFont font = theme_.UiFont(13, QFont::Normal);
  const auto document =
      MakeDocument(ParagraphHtml(text, theme_), font, max_bubble_width - 24,
                   kParagraphLineHeight);
  const qreal bubble_width = std::min<qreal>(
      max_bubble_width, std::max<qreal>(140, document->idealWidth() + 24));
  const qreal bubble_height = document->size().height() + 20;
  const qreal bubble_x = width - kRightPadding - bubble_width;
  laid_out->bubble = QRectF(bubble_x, start_y, bubble_width, bubble_height);
  laid_out->bubble_document = document;
  laid_out->action_row =
      QRectF(kContentLeft, start_y + bubble_height + 4,
             width - kContentLeft - kRightPadding, kActionRowHeight);
  laid_out->reaction_text = ReactionFooterText(message);
  qreal bounds_height = bubble_height + kActionRowHeight + 6;
  if (!laid_out->reaction_text.isEmpty()) {
    laid_out->reaction_footer =
        QRectF(bubble_x, start_y + bubble_height + kActionRowHeight + 7,
               bubble_width, 17);
    bounds_height += 20;
  }
  laid_out->bounds = QRectF(0, start_y, width, bounds_height);
}

void TranscriptWidget::paintEvent(QPaintEvent* event) {
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);
  // The transcript widget is much taller than its scroll viewport. Painting
  // every laid-out message made a profile switch cost scale with transcript
  // length; paint only the exposed band.
  QRectF visible = event->rect();
  // A bare update() -- the caret tick, a hover, a selection change -- marks the
  // whole widget dirty, so event->rect() is the full transcript height. Clamp
  // it to what the scroll viewport actually shows: one 2px caret used to
  // reshuffle every message's QTextDocuments twice a second on a long session.
  const QRect on_screen = visibleRegion().boundingRect();
  if (!on_screen.isEmpty()) {
    visible &= QRectF(on_screen);
  }
  // Set the clip explicitly: QPainter's own region starts out empty (the
  // expose band lives in the paint device's system clip), and the document
  // paints below clip themselves to `clipBoundingRect()`.
  painter.setClipRect(visible);
  painter.fillRect(visible, theme_.background);
  painted_message_count_ = 0;
  painted_selection_rect_count_ = 0;

  if (!snapshot_) {
    return;
  }
  for (const LaidMessage& message : messages_) {
    if (!message.bounds.intersects(visible)) {
      continue;
    }
    PaintMessage(painter, message);
    ++painted_message_count_;
  }
  PaintSelection(painter);
}

void TranscriptWidget::PaintMessageActions(QPainter& painter,
                                           const LaidMessage& message) const {
  if (message.action_row.isNull()) {
    return;
  }
  const int index = static_cast<int>(&message - messages_.data());
  if (hovered_message_ != index) {
    return;
  }
  if (message.source.duration_secs >= 0) {
    painter.setFont(theme_.UiFont(10, QFont::Normal));
    painter.setPen(theme_.text_tertiary);
    painter.drawText(QRectF(message.action_row.left(), message.action_row.top(),
                            72, message.action_row.height()),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("⏱ %1").arg(
                         FormatTurnDuration(message.source.duration_secs)));
  }

  const auto draw_icon = [&](const QRectF& rect, ushort codepoint,
                             const QString& action) {
    if (rect.isNull()) {
      return;
    }
    const bool active = hovered_action_ == action;
    if (active) {
      FillRounded(painter, rect, 5, theme_.hover);
    }
    DrawCodicon(painter, rect, codepoint,
                active ? theme_.accent : theme_.text_secondary, 13);
  };

  draw_icon(message.branch_rect, 0xEA63, QStringLiteral("branch"));
  draw_icon(message.copy_rect, 0xEBCC, QStringLiteral("copy"));
  draw_icon(message.copy_full_rect, 0xEBCC, QStringLiteral("copy_full"));
  draw_icon(message.speak_rect, 0xEB75, QStringLiteral("speak"));
  if (message.action_label == QStringLiteral("Edit")) {
    draw_icon(message.action_rect, 0xEA73, QStringLiteral("edit"));
  } else if (message.action_label == QStringLiteral("Retry")) {
    draw_icon(message.action_rect, 0xEB37, QStringLiteral("regenerate"));
  }
  if (!message.react_rect.isNull()) {
    const bool active = hovered_action_ == QStringLiteral("react");
    if (active) {
      FillRounded(painter, message.react_rect, 5, theme_.hover);
    }
    QString emoji;
    for (const ChatReaction& reaction : message.source.reactions) {
      if (!reaction.emoji.isEmpty()) {
        emoji = reaction.emoji;
        break;
      }
    }
    if (emoji.isEmpty()) {
      DrawCodicon(painter, message.react_rect, 0xEB54,
                  active ? theme_.accent : theme_.text_secondary, 13);
    } else {
      painter.setFont(theme_.UiFont(13, QFont::Normal));
      painter.setPen(theme_.foreground);
      painter.drawText(message.react_rect, Qt::AlignCenter, emoji);
    }
  }
}

void TranscriptWidget::PaintMessage(QPainter& painter,
                                    const LaidMessage& message) const {
  if (!search_matches_.empty()) {
    int match = -1;
    for (int i = 0; i < static_cast<int>(search_matches_.size()); ++i) {
      if (search_matches_[i] == message.index) {
        match = i;
        break;
      }
    }
    if (match >= 0) {
      painter.save();
      const bool current = match == search_current_;
      QColor wash = theme_.accent;
      wash.setAlpha(current ? 46 : 22);
      painter.setPen(Qt::NoPen);
      painter.setBrush(wash);
      painter.drawRoundedRect(message.bounds.adjusted(-6, -4, 6, 4), 8, 8);
      if (current) {
        QPen pen(theme_.accent);
        pen.setWidthF(1.5);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(message.bounds.adjusted(-6, -4, 6, 4), 8, 8);
      }
      painter.restore();
    }
  }
  if (message.source.role == MessageRole::kSystem) {
    FillRounded(painter, message.bubble, message.bubble.height() / 2.0,
                Mix(theme_.background, theme_.surface, 0.55));
    StrokeRounded(painter, message.bubble, message.bubble.height() / 2.0,
                  theme_.stroke);
    if (message.bubble_document) {
      painter.save();
      painter.translate(message.bubble.left() + 13, message.bubble.top() + 6);
      DrawDocument(painter, *message.bubble_document);
      painter.restore();
    }
    PaintMessageActions(painter, message);
    return;
  }
  if (message.is_user) {
    DrawSoftShadow(painter, message.bubble, theme_.radius_large, 10, 6);
    FillRounded(painter, message.bubble, theme_.radius_large,
                theme_.user_bubble);
    StrokeRounded(painter, message.bubble, theme_.radius_large, theme_.stroke);
    if (message.bubble_document) {
      painter.save();
      painter.translate(message.bubble.left() + 12, message.bubble.top() + 10);
      DrawDocument(painter, *message.bubble_document);
      painter.restore();
    }
    PaintMessageActions(painter, message);
    PaintReactionFooter(painter, message);
    return;
  }

  if (!message.header.isEmpty()) {
    FillRounded(painter, message.avatar, 6, theme_.accent_soft);
    DrawCodicon(painter, message.avatar, 0xEC10, theme_.accent, 12);

    QFont author_font = theme_.UiFont(12, QFont::DemiBold);
    painter.setFont(author_font);
    painter.setPen(theme_.foreground);
    painter.drawText(message.header, Qt::AlignVCenter | Qt::AlignLeft,
                     message.source.author);
    if (show_timestamps_) {
      const QFontMetrics author_metrics(author_font);
      const qreal time_x =
          message.header.left() +
          author_metrics.horizontalAdvance(message.source.author) + 8;
      painter.setFont(theme_.UiFont(10, QFont::Normal));
      painter.setPen(theme_.text_tertiary);
      painter.drawText(
          QRectF(time_x, message.header.top(), message.header.right() - time_x,
                 message.header.height()),
          Qt::AlignVCenter | Qt::AlignLeft,
          message.source.timestamp.toString("h:mm AP"));
    }
  }

  if (!message.reasoning_header.isNull()) {
    PaintReasoning(painter, message);
  }

  const int message_index = static_cast<int>(&message - messages_.data());
  for (std::size_t b = 0; b < message.blocks.size(); ++b) {
    const LaidBlock& block = message.blocks[b];
    if (IsCodeLikeBlock(block.source.kind)) {
      PaintCodeBlock(painter, block);
    } else if (block.source.kind == BlockKind::kImage) {
      PaintImageBlock(painter, block);
    } else if (block.source.kind == BlockKind::kArtifact) {
      PaintArtifactBlock(painter, block);
    } else if (block.source.kind == BlockKind::kTool) {
      PaintToolRow(painter, block);
    } else if (block.source.kind == BlockKind::kBullet) {
      if (block.source.detail.startsWith(QStringLiteral("task:"))) {
        const QRectF box(block.rect.left() - 16, block.rect.top() + 3, 10, 10);
        if (block.source.detail == QStringLiteral("task:done")) {
          painter.setPen(Qt::NoPen);
          painter.setBrush(theme_.accent);
          painter.drawRoundedRect(box, 2, 2);
          painter.setPen(QPen(theme_.background, 1.4));
          painter.drawLine(box.left() + 2, box.center().y(), box.center().x(),
                           box.bottom() - 2);
          painter.drawLine(box.center().x(), box.bottom() - 2, box.right() - 2,
                           box.top() + 2);
        } else {
          painter.setPen(QPen(theme_.text_tertiary, 1));
          painter.setBrush(Qt::NoBrush);
          painter.drawRoundedRect(box, 2, 2);
        }
      } else if (block.source.detail.isEmpty()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(theme_.accent);
        painter.drawEllipse(
            QPointF(block.rect.left() - 9, block.rect.top() + 9), 2, 2);
      } else {
        painter.setPen(theme_.text_secondary);
        painter.setFont(theme_.UiFont(12, QFont::Normal));
        painter.drawText(QRectF(block.rect.left() - 22, block.rect.top(), 16,
                                block.rect.height()),
                         Qt::AlignRight | Qt::AlignTop, block.source.detail);
      }
      if (block.document) {
        painter.save();
        painter.translate(block.rect.topLeft());
        DrawDocument(painter, *block.document);
        painter.restore();
      }
    } else if (block.source.kind == BlockKind::kQuote) {
      FillRounded(painter, block.rect, kQuoteRadius,
                  Mix(theme_.background, theme_.surface, 0.72));
      StrokeRounded(painter, block.rect, kQuoteRadius, theme_.stroke);

      painter.save();
      QPainterPath header_clip;
      header_clip.addRoundedRect(block.rect, kQuoteRadius, kQuoteRadius);
      painter.setClipPath(header_clip);
      painter.fillRect(QRectF(block.rect.left(), block.rect.top(),
                              block.rect.width(), kCodeHeaderHeight),
                       theme_.code_header);
      painter.restore();

      painter.setFont(theme_.UiFont(10, QFont::DemiBold));
      painter.setPen(theme_.code_comment);
      painter.drawText(QRectF(block.rect.left() + 12, block.rect.top(), 120,
                              kCodeHeaderHeight),
                       Qt::AlignLeft | Qt::AlignVCenter,
                       QStringLiteral("QUOTE"));
      painter.setFont(theme_.UiFont(10, QFont::Normal));
      painter.setPen(theme_.code_comment);
      painter.drawText(PreviewButtonRect(block),
                       Qt::AlignRight | Qt::AlignVCenter,
                       QStringLiteral("Preview"));
      const bool copied =
          !copied_block_.isEmpty() && copied_block_ == block.source.text;
      painter.setPen(copied ? theme_.accent : theme_.code_comment);
      painter.drawText(CopyButtonRect(block), Qt::AlignRight | Qt::AlignVCenter,
                       copied ? QStringLiteral("Copied")
                              : QStringLiteral("Copy"));

      painter.setPen(Qt::NoPen);
      painter.setBrush(theme_.text_tertiary);
      const qreal quote_body_top =
          block.rect.top() + kCodeHeaderHeight + kQuoteTextInsetTop;
      painter.drawRoundedRect(
          QRectF(block.rect.left() + kQuoteBarInset, quote_body_top,
                 kQuoteBarWidth,
                 std::max<qreal>(8, block.rect.height() - kCodeHeaderHeight -
                                        kQuoteTextInsetTop -
                                        kQuoteTextInsetBottom)),
          kQuoteBarWidth / 2.0, kQuoteBarWidth / 2.0);
      if (block.document) {
        painter.save();
        painter.translate(BlockTextRect(block).topLeft());
        DrawDocument(painter, *block.document);
        painter.restore();
      }
    } else if (block.source.kind == BlockKind::kRule) {
      painter.setPen(QPen(theme_.stroke, 1));
      painter.drawLine(QPointF(block.rect.left(), block.rect.top()),
                       QPointF(block.rect.right(), block.rect.top()));
    } else if (block.document) {
      painter.save();
      painter.translate(block.rect.topLeft());
      DrawDocument(painter, *block.document);
      painter.restore();
    }
  }

  // The chip belongs to the copy unit, not to a line: one per run of prose, at
  // the run's first line, revealed while the pointer is anywhere inside it.
  if (hovered_message_ == message_index) {
    for (std::size_t u = 0; u < message.copy_units.size(); ++u) {
      if (hovered_unit_ != static_cast<int>(u)) {
        continue;
      }
      const LaidMessage::CopyUnit& unit = message.copy_units[u];
      PaintBlockCopyButton(painter, unit.rect, unit.text);
      break;
    }
  }

  if (message.source.streaming && caret_visible_ && !message.blocks.empty()) {
    const LaidBlock& last = message.blocks.back();
    if (last.document) {
      DrawStreamingCaret(painter, *last.document, BlockTextRect(last),
                         theme_.accent);
    }
  }
  PaintMessageActions(painter, message);
  PaintReactionFooter(painter, message);
}

void TranscriptWidget::PaintReactionFooter(QPainter& painter,
                                           const LaidMessage& message) const {
  if (message.reaction_footer.isNull() || message.reaction_text.isEmpty()) {
    return;
  }
  painter.setFont(theme_.UiFont(10, QFont::Normal));
  painter.setPen(theme_.text_tertiary);
  painter.drawText(message.reaction_footer, Qt::AlignVCenter | Qt::AlignRight,
                   message.reaction_text);
}

void TranscriptWidget::PaintReasoning(QPainter& painter,
                                      const LaidMessage& message) const {
  const QRectF header = message.reasoning_header;
  QRectF panel = header;
  if (message.reasoning_expanded && !message.reasoning_body.isNull()) {
    panel.setBottom(message.reasoning_body.bottom() + 10);
  }
  FillRounded(painter, panel, 8, Mix(theme_.background, theme_.surface, 0.55));
  StrokeRounded(painter, panel, 8, theme_.stroke);

  DrawCodicon(painter, QRectF(header.left() + 8, header.top(), 14, 26),
              message.reasoning_expanded ? 0xEAB4 : 0xEAB6,
              theme_.text_tertiary, 12);
  painter.setFont(theme_.UiFont(11, QFont::DemiBold));
  painter.setPen(theme_.text_tertiary);
  painter.drawText(QRectF(header.left() + 26, header.top(), header.width() - 34,
                          header.height()),
                   Qt::AlignVCenter | Qt::AlignLeft,
                   message.source.reasoning_streaming
                       ? QStringLiteral("Thinking...")
                       : QStringLiteral("Thought"));
  painter.setFont(theme_.UiFont(10, QFont::Normal));
  painter.setPen(theme_.text_tertiary);
  painter.drawText(
      QRectF(header.right() - 90, header.top(), 82, header.height()),
      Qt::AlignVCenter | Qt::AlignRight,
      message.reasoning_expanded ? QStringLiteral("hide")
                                 : QStringLiteral("show"));

  if (message.reasoning_expanded && message.reasoning_document) {
    painter.fillRect(QRectF(header.left() + 3, header.top() + 8, 2,
                            panel.bottom() - header.top() - 16),
                     theme_.accent);
    painter.save();
    painter.translate(message.reasoning_body.topLeft());
    DrawDocument(painter, *message.reasoning_document);
    painter.restore();
  }
}

void TranscriptWidget::PaintCodeBlock(QPainter& painter,
                                      const LaidBlock& block) const {
  DrawSoftShadow(painter, block.rect, 8, 8, 5);
  FillRounded(painter, block.rect, 8, theme_.code_background);
  StrokeRounded(painter, block.rect, 8, theme_.stroke);

  painter.save();
  QPainterPath clip;
  clip.addRoundedRect(block.rect, 8, 8);
  painter.setClipPath(clip);
  painter.fillRect(QRectF(block.rect.left(), block.rect.top(),
                          block.rect.width(), kCodeHeaderHeight),
                   theme_.code_header);
  painter.restore();

  painter.setFont(theme_.UiFont(10, QFont::DemiBold));
  painter.setPen(theme_.code_comment);
  painter.drawText(
      QRectF(block.rect.left() + 12, block.rect.top(), 120, kCodeHeaderHeight),
      Qt::AlignVCenter | Qt::AlignLeft, block.source.language.toUpper());

  const bool copied =
      !copied_block_.isEmpty() && copied_block_ == block.source.text;
  painter.setFont(theme_.UiFont(10, QFont::Normal));
  painter.setPen(theme_.code_comment);
  painter.drawText(PreviewButtonRect(block),
                   Qt::AlignVCenter | Qt::AlignRight,
                   QStringLiteral("Preview"));
  painter.setPen(copied ? theme_.accent : theme_.code_comment);
  painter.drawText(CopyButtonRect(block), Qt::AlignVCenter | Qt::AlignRight,
                   copied ? QStringLiteral("Copied") : QStringLiteral("Copy"));

  if (block.document) {
    painter.save();
    QPainterPath body_clip;
    body_clip.addRoundedRect(block.rect, 8, 8);
    painter.setClipPath(body_clip);
    painter.translate(block.rect.left() + 12,
                      block.rect.top() + kCodeHeaderHeight + 7);
    DrawDocument(painter, *block.document);
    painter.restore();
  }
}

void TranscriptWidget::PaintBlockCopyButton(QPainter& painter,
                                            const QRectF& rect,
                                            const QString& text) const {
  const bool copied = !copied_block_.isEmpty() && copied_block_ == text;
  if (hovered_action_ == QStringLiteral("copyblock")) {
    FillRounded(painter, rect, 5, theme_.hover);
  }
  DrawCodicon(painter, rect, 0xEBCC,
              copied ? theme_.accent : theme_.text_tertiary, 12);
}

void TranscriptWidget::OpenCodePreview(const QString& text,
                                       const QString& language) {
  if (code_preview_handler_) {
    code_preview_handler_(text, language);
    return;
  }
  const QString lang = language.trimmed().toLower();
  QDialog dialog(this);
  dialog.setObjectName(QStringLiteral("codePreviewDialog"));
  dialog.setWindowTitle(QStringLiteral("Preview · %1").arg(language.toUpper()));
  dialog.resize(760, 580);
  dialog.setStyleSheet(QStringLiteral("QDialog { background: %1; }")
                           .arg(theme_.background.name()));
  auto* layout = new QVBoxLayout(&dialog);

  const auto add_browser = [&](const QString& html) {
    auto* browser = new QTextBrowser(&dialog);
    browser->setObjectName(QStringLiteral("codePreviewBrowser"));
    browser->setOpenExternalLinks(true);
    browser->setStyleSheet(
        QStringLiteral("QTextBrowser { background: %1; color: %2; "
                       "border: 1px solid %3; border-radius: 6px; "
                       "padding: 10px; }")
            .arg(theme_.surface.name(), theme_.foreground.name(),
                 theme_.stroke.name()));
    browser->setHtml(html);
    layout->addWidget(browser, 1);
  };

  bool rendered = false;
  if (lang == QStringLiteral("svg")) {
    QPixmap pixmap;
    if (!pixmap.loadFromData(text.toUtf8(), "SVG") &&
        !pixmap.loadFromData(text.toUtf8(), "svg")) {
      pixmap = QPixmap();
    }
    if (!pixmap.isNull()) {
      if (pixmap.width() > 680 || pixmap.height() > 470) {
        pixmap = pixmap.scaled(680, 470, Qt::KeepAspectRatio,
                               Qt::SmoothTransformation);
      }
      auto* label = new QLabel(&dialog);
      label->setObjectName(QStringLiteral("codePreviewImage"));
      label->setAlignment(Qt::AlignCenter);
      label->setPixmap(pixmap);
      layout->addWidget(label, 1);
      rendered = true;
    }
  } else if (lang == QStringLiteral("rtf")) {
    QTemporaryFile source(QDir::tempPath() +
                          QStringLiteral("/hermes-preview-XXXXXX.rtf"));
    if (source.open()) {
      source.write(text.toUtf8());
      source.flush();
      QProcess converter;
      converter.start(QStringLiteral("/usr/bin/textutil"),
                      {QStringLiteral("-convert"), QStringLiteral("html"),
                       QStringLiteral("-stdout"), source.fileName()});
      if (converter.waitForFinished(4000) &&
          converter.exitStatus() == QProcess::NormalExit &&
          converter.exitCode() == 0) {
        add_browser(QString::fromUtf8(converter.readAllStandardOutput()));
        rendered = true;
      }
    }
  } else if (lang == QStringLiteral("html") || lang == QStringLiteral("htm")) {
    add_browser(text);
    rendered = true;
  } else if (lang == QStringLiteral("markdown") ||
             lang == QStringLiteral("md")) {
    auto* browser = new QTextBrowser(&dialog);
    browser->setObjectName(QStringLiteral("codePreviewBrowser"));
    browser->setStyleSheet(
        QStringLiteral("QTextBrowser { background: %1; color: %2; "
                       "border: 1px solid %3; border-radius: 6px; "
                       "padding: 10px; }")
            .arg(theme_.surface.name(), theme_.foreground.name(),
                 theme_.stroke.name()));
    browser->setMarkdown(text);
    layout->addWidget(browser, 1);
    rendered = true;
  } else if (lang == QStringLiteral("csv")) {
    const QStringList lines = text.split('\n');
    QString table = QStringLiteral(
        "<table cellspacing='0' cellpadding='5' border='1' "
        "style='border-collapse:collapse;'>");
    const int rows = std::min(static_cast<int>(lines.size()), 500);
    for (int row = 0; row < rows; ++row) {
      const QStringList cells = lines[row].split(QLatin1Char(','));
      table += row == 0 ? QStringLiteral("<tr style='font-weight:600;'>")
                        : QStringLiteral("<tr>");
      for (const QString& raw : cells) {
        QString cell = raw;
        cell.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
        cell.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
        cell.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
        table += QStringLiteral("<td>%1</td>").arg(cell);
      }
      table += QStringLiteral("</tr>");
    }
    table += QStringLiteral("</table>");
    add_browser(table);
    rendered = true;
  }

  if (!rendered) {
    auto* fallback = new QPlainTextEdit(&dialog);
    fallback->setObjectName(QStringLiteral("codePreviewText"));
    fallback->setReadOnly(true);
    fallback->setPlainText(text);
    layout->addWidget(fallback, 1);
  }

  auto* buttons = new QHBoxLayout();
  buttons->addStretch(1);
  auto* close = new QPushButton(QStringLiteral("Close"), &dialog);
  close->setObjectName(QStringLiteral("codePreviewClose"));
  QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
  buttons->addWidget(close);
  layout->addLayout(buttons);
  dialog.exec();
}

void TranscriptWidget::PaintImageBlock(QPainter& painter,
                                       const LaidBlock& block) const {
  DrawSoftShadow(painter, block.rect, 8, 8, 5);
  FillRounded(painter, block.rect, 8, theme_.surface);
  StrokeRounded(painter, block.rect, 8, theme_.stroke);
  if (!block.preview.isNull()) {
    painter.save();
    QPainterPath clip;
    clip.addRoundedRect(block.rect, 8, 8);
    painter.setClipPath(clip);
    const QPixmap scaled =
        block.preview.scaled(block.rect.size().toSize(), Qt::KeepAspectRatio,
                             Qt::SmoothTransformation);
    const QPointF origin(
        block.rect.left() + (block.rect.width() - scaled.width()) / 2.0,
        block.rect.top() + (block.rect.height() - scaled.height()) / 2.0);
    painter.drawPixmap(origin, scaled);
    painter.restore();
    return;
  }
  DrawCodicon(painter,
              QRectF(block.rect.left() + 12, block.rect.top() + 14, 22, 22),
              0xEB9F, theme_.text_tertiary, 14);
  painter.setFont(theme_.UiFont(11, QFont::DemiBold));
  painter.setPen(theme_.text_secondary);
  painter.drawText(QRectF(block.rect.left() + 44, block.rect.top() + 8,
                          block.rect.width() - 56, 18),
                   Qt::AlignVCenter | Qt::AlignLeft,
                   block.source.text.isEmpty() ? QStringLiteral("Image")
                                               : block.source.text);
  painter.setFont(MonoFont(10, QFont::Normal));
  painter.setPen(theme_.text_tertiary);
  painter.drawText(QRectF(block.rect.left() + 44, block.rect.top() + 27,
                          block.rect.width() - 56, 16),
                   Qt::AlignVCenter | Qt::AlignLeft, block.source.detail);
}

void TranscriptWidget::PaintArtifactBlock(QPainter& painter,
                                          const LaidBlock& block) const {
  FillRounded(painter, block.rect, 8,
              Mix(theme_.background, theme_.accent_soft, 0.45));
  StrokeRounded(painter, block.rect, 8, theme_.stroke);
  DrawCodicon(painter,
              QRectF(block.rect.left() + 12, block.rect.top() + 14, 22, 22),
              0xEA7B, theme_.accent, 14);
  const QString title = block.source.language.isEmpty()
                            ? QFileInfo(block.source.detail).fileName()
                            : block.source.language;
  painter.setFont(theme_.UiFont(11, QFont::DemiBold));
  painter.setPen(theme_.foreground);
  painter.drawText(QRectF(block.rect.left() + 44, block.rect.top() + 7,
                          block.rect.width() - 58, 18),
                   Qt::AlignVCenter | Qt::AlignLeft,
                   title.isEmpty() ? QStringLiteral("Artifact") : title);
  painter.setFont(MonoFont(10, QFont::Normal));
  painter.setPen(theme_.text_tertiary);
  QString detail = block.source.detail;
  if (!block.source.text.isEmpty() && block.source.text != title) {
    detail = block.source.text + QStringLiteral(" · ") + detail;
  }
  painter.drawText(QRectF(block.rect.left() + 44, block.rect.top() + 26,
                          block.rect.width() - 58, 18),
                   Qt::AlignVCenter | Qt::AlignLeft, detail);
}

namespace {

// Distinct codicons per tool family, so a transcript scan separates a shell
// command from a file edit or an image inspection instead of showing the same
// generic file glyph for every action.
ushort ToolIconFor(const QString& name) {
  const QString tool = name.toLower();
  const auto has = [&tool](const char* needle) {
    return tool.contains(QLatin1String(needle));
  };
  if (has("terminal") || has("shell") || has("bash") || has("exec")) {
    return 0xEA85;  // terminal
  }
  if (has("patch") || has("edit") || has("write") || has("apply")) {
    return 0xEA73;  // edit
  }
  if (has("vision") || has("image") || has("screenshot") || has("view")) {
    return 0xEA70;  // eye
  }
  if (has("search") || has("grep") || has("find") || has("query")) {
    return 0xEA6D;  // search
  }
  if (has("git")) {
    return 0xEC6F;  // git-branch
  }
  if (has("web") || has("browser") || has("fetch") || has("http")) {
    return 0xEB7F;  // browser
  }
  if (has("file") || has("read") || has("list") || has("dir")) {
    return 0xEAF0;  // files
  }
  if (has("tool") || has("delegate") || has("task") || has("agent")) {
    return 0xEB6D;  // tools
  }
  return 0xEA7B;  // generic file/document
}

// Code, diffs, math, and Mermaid share the card header and copy affordance.
bool IsCodeLikeBlock(BlockKind kind) {
  return kind == BlockKind::kCode || kind == BlockKind::kDiff ||
         kind == BlockKind::kMath || kind == BlockKind::kMermaid;
}

// Blocks with a window header: code-like content plus block quotes.
bool HasCardHeader(BlockKind kind) {
  return IsCodeLikeBlock(kind) || kind == BlockKind::kQuote;
}

QString QuoteMarkdownText(const QString& text) {
  QString quoted = text;
  quoted.replace(QLatin1Char('\n'), QStringLiteral("\n> "));
  return QStringLiteral("> ") + quoted;
}

// Every generated text block is copyable: prose, headings, list items,
// tables, quotes, footnotes, tool output, and artifact captions/paths. Rules
// and empty blocks have nothing to copy. Code-like blocks keep their header
// Copy chip, so the gutter affordance skips them.
QString CopyableBlockText(const MessageBlock& block) {
  if (block.kind == BlockKind::kRule) {
    return QString();
  }
  QString text = block.kind == BlockKind::kTool ? block.detail : block.text;
  if (block.kind == BlockKind::kArtifact ||
      block.kind == BlockKind::kImage) {
    if (!block.detail.isEmpty()) {
      if (!text.trimmed().isEmpty()) {
        text += QStringLiteral("\n\n");
      }
      text += block.detail;
    }
  }
  return text;
}

bool HasCopyableBlockText(const MessageBlock& block) {
  return !CopyableBlockText(block).trimmed().isEmpty();
}

// A block that is a copyable unit all by itself: a row a reader pastes into
// something else on its own (command output, an artifact, an image). Prose is
// not one of these -- a paragraph, heading, list item, table or footnote joins
// the run of text around it, and the run copies as ONE block.
bool BlockIsOwnCopyUnit(BlockKind kind) {
  switch (kind) {
    case BlockKind::kTool:
    case BlockKind::kArtifact:
    case BlockKind::kImage:
      return true;
    default:
      return false;
  }
}

// The clipboard form of one block inside a message. List markers and task boxes
// survive, so a copied answer is still the list the reader saw, and an artifact
// row keeps the path it names.
QString ClipboardBlockText(const MessageBlock& block) {
  if (block.kind == BlockKind::kTool) {
    // A tool row's copyable text is its output, not its name.
    return block.detail;
  }
  QString text;
  if (block.kind == BlockKind::kBullet) {
    if (block.detail.startsWith(QStringLiteral("task:"))) {
      text = block.detail == QStringLiteral("task:done")
                 ? QStringLiteral("\u2611 ")
                 : QStringLiteral("\u2610 ");
    } else if (!block.detail.isEmpty()) {
      text = block.detail + QLatin1Char(' ');
    } else {
      text = QStringLiteral("\u2022 ");
    }
  }
  text += block.text;
  if ((block.kind == BlockKind::kArtifact || block.kind == BlockKind::kImage) &&
      !block.detail.isEmpty()) {
    if (!text.trimmed().isEmpty()) {
      text += QStringLiteral("\n\n");
    }
    text += block.detail;
  }
  return text;
}

}  // namespace

void TranscriptWidget::BuildCopyUnits(LaidMessage* message) {
  if (message == nullptr) {
    return;
  }
  // A run of prose, or one self-contained row, becomes one unit whose chip
  // rides at the top-right of its first line.
  const auto flush = [message](std::size_t first, std::size_t last) {
    QString text;
    for (std::size_t i = first; i <= last && i < message->blocks.size(); ++i) {
      const QString part = ClipboardBlockText(message->blocks[i].source);
      if (part.trimmed().isEmpty()) {
        continue;
      }
      if (!text.isEmpty()) {
        text += QStringLiteral("\n\n");
      }
      text += part;
    }
    if (text.trimmed().isEmpty()) {
      return;
    }
    LaidMessage::CopyUnit unit;
    unit.first = first;
    unit.last = last;
    unit.text = text;
    unit.rect = BlockCopyButtonRect(message->blocks[first]);
    QRectF span = message->blocks[first].rect;
    for (std::size_t i = first + 1; i <= last && i < message->blocks.size();
         ++i) {
      span = span.united(message->blocks[i].rect);
    }
    unit.span = span;
    message->copy_units.push_back(std::move(unit));
  };

  std::size_t run_first = 0;
  bool in_run = false;
  for (std::size_t i = 0; i < message->blocks.size(); ++i) {
    const BlockKind kind = message->blocks[i].source.kind;
    const bool own = BlockIsOwnCopyUnit(kind);
    // A card with its own header (code, quote) already carries a Copy chip, and
    // a rule is decoration: both end the prose run without owning a unit.
    const bool prose = !own && !HasCardHeader(kind) && kind != BlockKind::kRule;
    if (prose) {
      if (!in_run) {
        run_first = i;
        in_run = true;
      }
      continue;
    }
    if (in_run) {
      flush(run_first, i - 1);
      in_run = false;
    }
    if (own && HasCopyableBlockText(message->blocks[i].source)) {
      flush(i, i);
    }
  }
  if (in_run) {
    flush(run_first, message->blocks.size() - 1);
  }
}

void TranscriptWidget::PaintToolRow(QPainter& painter,
                                    const LaidBlock& block) const {
  FillRounded(painter, block.rect, 6,
              Mix(theme_.background, theme_.surface, 0.72));
  StrokeRounded(painter, block.rect, 6, theme_.stroke);
  if (block.tool_group) {
    DrawCodicon(painter,
                QRectF(block.rect.left() + 8, block.rect.top(), 18, 28), 0xEB6D,
                theme_.text_secondary, 12);
    painter.setFont(theme_.UiFont(11, QFont::DemiBold));
    painter.setPen(theme_.text_secondary);
    const QString label =
        block.tool_count == 1
            ? QStringLiteral("1 action")
            : QStringLiteral("%1 actions").arg(block.tool_count);
    const qreal label_width = QFontMetricsF(theme_.UiFont(11, QFont::DemiBold))
                                  .horizontalAdvance(label) +
                              8;
    painter.drawText(
        QRectF(block.rect.left() + 28, block.rect.top(), label_width, 28),
        Qt::AlignVCenter | Qt::AlignLeft, label);
    DrawElidedText(
        painter,
        QRectF(block.rect.left() + 30 + label_width, block.rect.top(),
               block.rect.width() - label_width - 62, 28),
        Qt::AlignVCenter | Qt::AlignLeft, block.tool_names,
        theme_.text_tertiary, theme_.UiFont(11, QFont::Normal));
    const bool expanded = expanded_tools_.count(block.text) > 0;
    DrawCodicon(painter,
                QRectF(block.rect.right() - 24, block.rect.top(), 16, 28),
                expanded ? 0xEAB4 : 0xEAB6, theme_.text_tertiary, 11);
    return;
  }
  DrawCodicon(painter, QRectF(block.rect.left() + 8, block.rect.top(), 18, 28),
              ToolIconFor(block.source.text), theme_.text_tertiary, 11);
  QFont name_font = theme_.UiFont(11, QFont::DemiBold);
  painter.setFont(name_font);
  painter.setPen(theme_.text_secondary);
  painter.drawText(QRectF(block.rect.left() + 28, block.rect.top(), 90, 28),
                   Qt::AlignVCenter | Qt::AlignLeft, block.source.text);
  const bool expanded = block.rect.height() > 28.5;
  if (!expanded) {
    QString summary = block.source.detail;
    summary.replace(QLatin1Char('\n'), QLatin1Char(' '));
    DrawElidedText(painter,
                   QRectF(block.rect.left() + 118, block.rect.top(),
                          block.rect.width() - 150, 28),
                   Qt::AlignVCenter | Qt::AlignLeft, summary,
                   theme_.text_tertiary, theme_.UiFont(11, QFont::Normal));
  }
  DrawCodicon(painter,
              QRectF(block.rect.right() - 24, block.rect.top(), 16, 28),
              expanded ? 0xEAB4 : 0xEAB6, theme_.text_tertiary, 11);
  if (expanded && block.document) {
    painter.save();
    painter.translate(block.rect.left() + 12, block.rect.top() + 32);
    DrawDocument(painter, *block.document);
    painter.restore();
  }
}

namespace {

// 34px is small enough to sit under the newest line without covering it and
// large enough to hit with a thumb on a trackpad-driven cursor.
constexpr int kJumpToLatestSize = 34;
constexpr int kJumpToLatestMargin = 16;
// A few pixels of slop: the transcript's own layout can leave the viewport a
// pixel short of the true maximum while a reply streams.
constexpr int kNewestLineSlack = 6;

}  // namespace

// Floats over the transcript when the reader has scrolled away from the newest
// line: one click returns to it. Painted instead of styled so the circle keeps
// its shape at any font scale and picks up the active theme's own colours.
class JumpToLatestPill : public QAbstractButton {
 public:
  explicit JumpToLatestPill(QWidget* parent) : QAbstractButton(parent) {
    setObjectName(QStringLiteral("jumpToLatest"));
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setToolTip(QStringLiteral("Jump to the latest reply"));
    resize(kJumpToLatestSize, kJumpToLatestSize);
  }

  void SetTheme(const Theme& theme) {
    theme_ = theme;
    update();
  }

 protected:
  void paintEvent(QPaintEvent* event) override {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF body = QRectF(rect()).adjusted(2.5, 2.5, -2.5, -2.5);
    const qreal radius = body.height() / 2.0;
    DrawSoftShadow(painter, body, radius, 44, 8);
    FillRounded(painter, body, radius,
                hovered_ ? theme_.hover : theme_.surface_raised);
    StrokeRounded(painter, body, radius, theme_.stroke_strong);
    const QPointF centre = body.center();
    QPainterPath chevron;
    chevron.moveTo(centre.x() - 4.5, centre.y() - 2.0);
    chevron.lineTo(centre.x(), centre.y() + 2.5);
    chevron.lineTo(centre.x() + 4.5, centre.y() - 2.0);
    QPen pen(theme_.foreground);
    pen.setWidthF(1.6);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(chevron);
  }

  void enterEvent(QEnterEvent* event) override {
    Q_UNUSED(event);
    hovered_ = true;
    update();
  }

  void leaveEvent(QEvent* event) override {
    Q_UNUSED(event);
    hovered_ = false;
    update();
  }

 private:
  Theme theme_;
  bool hovered_ = false;
};

ChatView::ChatView(const Theme& theme, QWidget* parent)
    : QScrollArea(parent), theme_(theme) {
  setFrameShape(QFrame::NoFrame);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  setWidgetResizable(true);
  transcript_ = new TranscriptWidget(theme_, this);
  setWidget(transcript_);
  // The pill floats above the transcript, so it is a child of the viewport:
  // that rectangle stays put while the widget inside it scrolls.
  jump_to_latest_ = new JumpToLatestPill(viewport());
  jump_to_latest_->hide();
  connect(jump_to_latest_, &QAbstractButton::clicked, this,
          &ChatView::JumpToLatest);
  QScrollBar* bar = verticalScrollBar();
  connect(bar, &QScrollBar::valueChanged, this,
          [this](int) { OnScrollValueChanged(); });
  connect(bar, &QScrollBar::rangeChanged, this,
          [this](int, int) { OnScrollRangeChanged(); });
  SetTheme(theme_);
}

std::vector<ClickTarget> ChatView::ClickTargets() const {
  return transcript_ == nullptr ? std::vector<ClickTarget>()
                                : transcript_->ClickTargets();
}

std::vector<std::pair<QRectF, QRectF>> ChatView::BlockRectsForTest(
    BlockKind kind) const {
  return transcript_->BlockRectsForTest(kind);
}

QRectF ChatView::MessageBodyRectForTest(int message_index) const {
  return transcript_ == nullptr
             ? QRectF()
             : transcript_->MessageBodyRectForTest(message_index);
}

int ChatView::LastPaintedMessageCountForTest() const {
  return transcript_ == nullptr ? 0
                                : transcript_->LastPaintedMessageCountForTest();
}

int ChatView::LastPaintedSelectionRectCountForTest() const {
  return transcript_ == nullptr
             ? 0
             : transcript_->LastPaintedSelectionRectCountForTest();
}

QString ChatView::HoveredCopyUnitTextForTest() const {
  return transcript_ == nullptr ? QString()
                                : transcript_->HoveredCopyUnitTextForTest();
}

std::vector<QRectF> ChatView::SelectionRectsForTest() const {
  return transcript_ == nullptr ? std::vector<QRectF>()
                                : transcript_->SelectionRects();
}

QColor ChatView::FirstCodeForegroundForTest() const {
  return transcript_ == nullptr ? QColor()
                                : transcript_->FirstCodeForegroundForTest();
}

void ChatView::SelectAllTextForTest() {
  if (transcript_ != nullptr) {
    transcript_->SelectAllText();
  }
}

QString ChatView::SelectedTextForTest() const {
  return transcript_ == nullptr ? QString() : transcript_->SelectedText();
}

bool ChatView::ReasoningExpanded(int message_index) const {
  if (transcript_ == nullptr || message_index < 0) {
    return false;
  }
  return transcript_->reasoning_expanded(
      static_cast<std::size_t>(message_index));
}

void ChatView::SetTheme(const Theme& theme) {
  theme_ = theme;
  QPalette palette = this->palette();
  palette.setColor(QPalette::Window, theme_.background);
  palette.setColor(QPalette::Base, theme_.background);
  setPalette(palette);
  setAutoFillBackground(true);
  viewport()->setAutoFillBackground(false);
  if (jump_to_latest_ != nullptr) {
    jump_to_latest_->SetTheme(theme_);
  }
  setStyleSheet(
      QStringLiteral("QScrollArea { border: none; background: %1; }"
                     "QScrollBar:vertical { background: transparent; width: "
                     "10px; margin: 4px 2px; }"
                     "QScrollBar::handle:vertical { background: "
                     "rgba(127,127,127,0.30); border-radius: 3px; "
                     "min-height: 24px; }"
                     "QScrollBar::add-line:vertical, "
                     "QScrollBar::sub-line:vertical { height: 0; }"
                     "QScrollBar::add-page:vertical, "
                     "QScrollBar::sub-page:vertical { background: transparent; "
                     "}")
          .arg(theme_.background.name()));
  transcript_->SetTheme(theme_);
  transcript_->SetChatFontScale(chat_font_scale_);
}

void ChatView::SetContentMaxWidth(int pixels) {
  if (transcript_ != nullptr) {
    transcript_->SetContentMaxWidth(pixels);
  }
}

void ChatView::SetShowTimestamps(bool show) {
  if (transcript_ != nullptr) {
    transcript_->SetShowTimestamps(show);
  }
}

void ChatView::SetReasoningCollapsedByDefault(bool collapsed) {
  if (transcript_ != nullptr) {
    transcript_->SetReasoningCollapsedByDefault(collapsed);
  }
}

void ChatView::SetAnimationsEnabled(bool enabled) {
  if (transcript_ != nullptr) {
    transcript_->SetAnimationsEnabled(enabled);
  }
}

void ChatView::SetChatFontScale(double scale) {
  chat_font_scale_ = std::clamp(scale, 0.8, 1.4);
  if (transcript_ != nullptr) {
    transcript_->SetChatFontScale(chat_font_scale_);
  }
}

void ChatView::SetCodeFontScale(double scale) {
  if (transcript_ != nullptr) {
    transcript_->SetCodeFontScale(scale);
  }
}

bool ChatView::IsCaretAnimatingForTest() const {
  return transcript_ != nullptr && transcript_->IsCaretAnimatingForTest();
}

int ChatView::LastReusedMessageCountForTest() const {
  return transcript_ == nullptr ? 0
                                : transcript_->LastReusedMessageCountForTest();
}

int ChatView::LastSelectableRunsRebuiltMessagesForTest() const {
  return transcript_ == nullptr
             ? 0
             : transcript_->LastSelectableRunsRebuiltMessagesForTest();
}

void ChatView::SetSnapshot(std::shared_ptr<const ProfileSnapshot> snapshot) {
  const QString next_session =
      snapshot ? snapshot->selected_session_id : QString();
  const bool session_changed = next_session != session_id_;
  if (session_changed) {
    session_id_ = next_session;
    // Opening a different conversation is an explicit jump to its latest turn.
    // Re-enable following before the transcript is rebuilt so streaming in the
    // new session keeps the view pinned to the bottom too.
    stick_to_bottom_ = true;
  }
  transcript_->SetSnapshot(std::move(snapshot));
  // Publishing never overrules the reader: a scrolled-up transcript keeps its
  // offset through the whole stream, and a pinned one follows every token.
  if (stick_to_bottom_) {
    FollowNewestLineLater();
  }
  UpdateJumpToLatest();
}

void ChatView::SetFollowBottom(bool follow_bottom) {
  stick_to_bottom_ = follow_bottom;
  UpdateJumpToLatest();
}

bool ChatView::FollowsLatest() const { return stick_to_bottom_; }

bool ChatView::JumpToLatestVisible() const {
  return jump_to_latest_ != nullptr && jump_to_latest_->isVisible();
}

QRect ChatView::JumpToLatestRectForTest() const {
  return jump_to_latest_ == nullptr ? QRect() : jump_to_latest_->geometry();
}

void ChatView::ClickJumpToLatestForTest() {
  if (jump_to_latest_ != nullptr) {
    jump_to_latest_->click();
  }
}

bool ChatView::AtNewestLine() const {
  const QScrollBar* bar = verticalScrollBar();
  if (bar == nullptr || bar->maximum() <= 0) {
    return true;
  }
  return bar->value() >= bar->maximum() - kNewestLineSlack;
}

void ChatView::FollowNewestLineLater() {
  QScrollBar* bar = verticalScrollBar();
  if (bar == nullptr) {
    return;
  }
  bar->setValue(bar->maximum());
  // The range grows when the transcript's fixed height lands, which can be
  // after this call. Follow once more on the next loop turn, unless the reader
  // scrolled away in between.
  QTimer::singleShot(0, this, [this]() {
    if (!stick_to_bottom_) {
      return;
    }
    QScrollBar* scroll_bar = verticalScrollBar();
    if (scroll_bar != nullptr) {
      scroll_bar->setValue(scroll_bar->maximum());
    }
  });
}

void ChatView::JumpToLatest() {
  stick_to_bottom_ = true;
  FollowNewestLineLater();
  UpdateJumpToLatest();
}

void ChatView::OnScrollValueChanged() {
  // The scroll itself decides whether the transcript keeps following: leaving
  // the newest line releases it, scrolling back to it re-pins it.
  stick_to_bottom_ = AtNewestLine();
  UpdateJumpToLatest();
}

void ChatView::OnScrollRangeChanged() {
  // Growth is what a streaming reply looks like: the reply's own height lands
  // before this signal, so the newest line can be kept in view immediately
  // instead of one frame late.
  QScrollBar* bar = verticalScrollBar();
  if (bar != nullptr && stick_to_bottom_ && bar->value() < bar->maximum()) {
    bar->setValue(bar->maximum());
  }
  UpdateJumpToLatest();
}

void ChatView::UpdateJumpToLatest() {
  if (jump_to_latest_ == nullptr) {
    return;
  }
  const QRect area = viewport()->rect();
  jump_to_latest_->move(
      (area.width() - jump_to_latest_->width()) / 2,
      area.height() - jump_to_latest_->height() - kJumpToLatestMargin);
  const QScrollBar* bar = verticalScrollBar();
  const bool scrollable = bar != nullptr && bar->maximum() > 0;
  if (!scrollable || AtNewestLine()) {
    jump_to_latest_->hide();
    return;
  }
  jump_to_latest_->show();
  jump_to_latest_->raise();
}

void ChatView::EnsureSearchVisible() {
  if (transcript_ == nullptr) {
    return;
  }
  const QRectF rect = transcript_->CurrentMatchRect();
  if (!rect.isNull()) {
    ensureVisible(0, static_cast<int>(rect.center().y()), 0, 120);
  }
}

void ChatView::ScrollBy(int delta) {
  QScrollBar* bar = verticalScrollBar();
  if (bar == nullptr) {
    return;
  }
  bar->setValue(bar->value() + delta);
}

void ChatView::ScrollToMessageRow(qint64 row_id) {
  if (transcript_ == nullptr || row_id <= 0) {
    return;
  }
  const QRectF rect = transcript_->MessageRectForRow(row_id);
  if (rect.isNull()) {
    transcript_->update();
    return;
  }
  // Jumping to a row is a scroll like any other: it keeps following only when
  // the row happens to leave the viewport at the newest line.
  ensureVisible(0, static_cast<int>(rect.center().y()), 0, 120);
}

void ChatView::SetSearchQuery(const QString& query) {
  if (transcript_ == nullptr) {
    return;
  }
  transcript_->SetSearchQuery(query);
  EnsureSearchVisible();
}

void ChatView::FindNext() {
  if (transcript_ == nullptr) {
    return;
  }
  transcript_->FindNext();
  EnsureSearchVisible();
}

void ChatView::FindPrevious() {
  if (transcript_ == nullptr) {
    return;
  }
  transcript_->FindPrevious();
  EnsureSearchVisible();
}

void ChatView::ClearSearch() {
  if (transcript_ != nullptr) {
    transcript_->ClearSearch();
  }
}

int ChatView::SearchMatchCount() const {
  return transcript_ == nullptr ? 0 : transcript_->SearchMatchCount();
}

int ChatView::CurrentSearchMatch() const {
  return transcript_ == nullptr ? -1 : transcript_->CurrentSearchMatch();
}

void ChatView::ScrollToTop() {
  stick_to_bottom_ = false;
  verticalScrollBar()->setValue(0);
  UpdateJumpToLatest();
}

void ChatView::ScrollToBottom() {
  stick_to_bottom_ = true;
  FollowNewestLineLater();
  UpdateJumpToLatest();
}

void ChatView::SetProfileName(const QString& name) {
  transcript_->SetProfileName(name);
}

void ChatView::SetRequest(const PendingRequest& request) {
  transcript_->SetRequest(request);
}

void ChatView::ClearRequest() { transcript_->ClearRequest(); }

bool ChatView::HasConnectionRequest() const {
  return transcript_ != nullptr && transcript_->HasConnectionRequest();
}

bool ChatView::AnswerConnectionDisplay(const QString& text) {
  return transcript_ != nullptr && transcript_->AnswerConnectionDisplay(text);
}

bool ChatView::ContinueConnection() {
  return transcript_ != nullptr && transcript_->ContinueConnection();
}

void ChatView::SetRequestRespondHandler(
    std::function<void(const QString&, const QJsonObject&)> handler) {
  transcript_->SetRequestRespondHandler(std::move(handler));
}

void ChatView::SetEditMessageHandler(MessageActionHandler handler) {
  transcript_->SetEditMessageHandler(std::move(handler));
}

void ChatView::SetRegenerateMessageHandler(MessageActionHandler handler) {
  transcript_->SetRegenerateMessageHandler(std::move(handler));
}

void ChatView::SetReadAloudHandler(MessageActionHandler handler) {
  transcript_->SetReadAloudHandler(std::move(handler));
}

void ChatView::SetPinMessageHandler(MessageActionHandler handler) {
  transcript_->SetPinMessageHandler(std::move(handler));
}

void ChatView::SetBranchMessageHandler(MessageActionHandler handler) {
  transcript_->SetBranchMessageHandler(std::move(handler));
}

void ChatView::SetRewindMessageHandler(MessageActionHandler handler) {
  transcript_->SetRewindMessageHandler(std::move(handler));
}

void ChatView::SetReactMessageHandler(ReactionHandler handler) {
  transcript_->SetReactMessageHandler(std::move(handler));
}

void ChatView::SetDeleteConversationHandler(std::function<void()> handler) {
  transcript_->SetDeleteConversationHandler(std::move(handler));
}

void ChatView::SetCodePreviewHandler(CodePreviewHandler handler) {
  transcript_->SetCodePreviewHandler(std::move(handler));
}

void ChatView::SetOpenUrlHandler(std::function<void(const QString&)> handler) {
  transcript_->SetOpenUrlHandler(std::move(handler));
}

QString ChatView::LinkAtForTest(const QPointF& point) const {
  return transcript_->LinkAtForTest(point);
}

void ChatView::TriggerMessageActionForTest(const QString& action,
                                           int message_index,
                                           const QString& value) {
  transcript_->TriggerMessageActionForTest(action, message_index, value);
}

void ChatView::resizeEvent(QResizeEvent* event) {
  QScrollArea::resizeEvent(event);
  transcript_->Rebuild();
  if (stick_to_bottom_) {
    QScrollBar* bar = verticalScrollBar();
    if (bar != nullptr) {
      bar->setValue(bar->maximum());
    }
  }
  UpdateJumpToLatest();
}

}  // namespace hermes::ui
