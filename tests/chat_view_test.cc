// Copyright 2026 The Hermes Qt Spike Authors.
//
// Transcript contract for reasoning blocks: the gateway streams reasoning as
// its own events, so the answer keeps it beside the message, collapsed to a
// header until the user expands it.

#include "src/chat_view.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDialog>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QUrl>
#include <QWheelEvent>
#include <QtTest>
#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "src/detached_chat.h"
#include "src/markdown.h"
#include "src/model.h"
#include "src/prompt_submit.h"
#include "src/request_bar.h"
#include "src/theme.h"

namespace {

std::shared_ptr<hermes::ui::ProfileSnapshot> SnapshotWithReasoning(
    bool streaming) {
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  message.streaming = streaming;
  message.reasoning =
      QStringLiteral("Step one.\nStep two.\nStep three.\nStep four.");
  message.reasoning_streaming = streaming;
  hermes::ui::MessageBlock block;
  block.kind = hermes::ui::BlockKind::kParagraph;
  block.text = QStringLiteral("The answer.");
  message.blocks.push_back(block);
  snapshot->messages.push_back(message);
  return snapshot;
}

std::shared_ptr<hermes::ui::ProfileSnapshot> SnapshotWithDisplayBlocks() {
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 30));
  message.reasoning = QStringLiteral("A short trace.");
  hermes::ui::MessageBlock paragraph;
  paragraph.kind = hermes::ui::BlockKind::kParagraph;
  paragraph.text = QStringLiteral(
      "A long paragraph that wraps across several lines so "
      "changing the transcript width or text scale moves the "
      "laid-out height instead of only repainting glyphs. ");
  for (int i = 0; i < 8; ++i) {
    paragraph.text += QStringLiteral("More words in the same paragraph. ");
  }
  message.blocks.push_back(paragraph);
  hermes::ui::MessageBlock code;
  code.kind = hermes::ui::BlockKind::kCode;
  code.language = QStringLiteral("cpp");
  code.text = QStringLiteral("int main() {\n  return 0;\n}");
  message.blocks.push_back(code);
  snapshot->messages.push_back(message);
  return snapshot;
}

std::shared_ptr<hermes::ui::ProfileSnapshot> SnapshotWithSelectableUrl() {
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 30));
  hermes::ui::MessageBlock paragraph;
  paragraph.kind = hermes::ui::BlockKind::kParagraph;
  paragraph.text = QStringLiteral("Visit pinderlog.com for the sitemap.");
  message.blocks.push_back(paragraph);
  snapshot->messages.push_back(message);
  return snapshot;
}

// A reply carrying both link shapes a transcript can hold: a markdown anchor
// with a label and a bare URL the GFM autolink turns into an anchor.
std::shared_ptr<hermes::ui::ProfileSnapshot> SnapshotWithLinks() {
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 30));
  hermes::ui::MessageBlock paragraph;
  paragraph.kind = hermes::ui::BlockKind::kParagraph;
  paragraph.text = QStringLiteral(
      "Open [the docs](https://example.com/docs) or "
      "https://bare.example/x for the list.");
  message.blocks.push_back(paragraph);
  // The reply shape the desktop's shopping answers use: links inside a table.
  hermes::ui::MessageBlock table;
  table.kind = hermes::ui::BlockKind::kTable;
  table.detail = QStringLiteral(
      "<table cellspacing='0' cellpadding='5' border='1' "
      "style='border-collapse:collapse;'>"
      "<tr><th>Seller</th><th>Link</th></tr>"
      "<tr><td>LG Spare Part AU</td>"
      "<td><a href=\"https://lgsparepart.com.au\">"
      "lgsparepart.com.au</a></td></tr>"
      "</table>");
  message.blocks.push_back(table);
  snapshot->messages.push_back(message);
  return snapshot;
}

std::shared_ptr<hermes::ui::ProfileSnapshot> SnapshotWithTable() {
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 30));
  hermes::ui::MessageBlock table;
  table.kind = hermes::ui::BlockKind::kTable;
  table.detail = QStringLiteral(
      "<table cellspacing='0' cellpadding='5' border='1' "
      "style='border-collapse:collapse;'>"
      "<tr><th>Host</th><th>Port</th></tr>"
      "<tr><td>Cron-Reminder</td><td>dev-cron-reminder.com</td></tr>"
      "</table>");
  message.blocks.push_back(table);
  snapshot->messages.push_back(message);
  return snapshot;
}

std::shared_ptr<hermes::ui::ProfileSnapshot> SnapshotWithClippedHeader() {
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral(
      "pinderlog.com followed by a long clipped suffix that must never be "
      "copied from the author header MUST_NOT_COPY");
  message.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 30));
  hermes::ui::MessageBlock paragraph;
  paragraph.kind = hermes::ui::BlockKind::kParagraph;
  paragraph.text = QStringLiteral("Body");
  message.blocks.push_back(paragraph);
  snapshot->messages.push_back(message);
  return snapshot;
}

std::shared_ptr<hermes::ui::ProfileSnapshot> SnapshotWithStreamingTail(
    const QString& tail) {
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage user;
  user.role = hermes::ui::MessageRole::kUser;
  user.row_id = 1;
  user.author = QStringLiteral("You");
  user.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 29));
  hermes::ui::MessageBlock prompt;
  prompt.kind = hermes::ui::BlockKind::kParagraph;
  prompt.text = QStringLiteral("Keep this selection while the answer streams.");
  user.blocks.push_back(prompt);
  snapshot->messages.push_back(user);

  hermes::ui::ChatMessage answer;
  answer.role = hermes::ui::MessageRole::kAssistant;
  answer.row_id = 2;
  answer.author = QStringLiteral("Hermes");
  answer.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 30));
  hermes::ui::MessageBlock stable;
  stable.kind = hermes::ui::BlockKind::kParagraph;
  stable.text = QStringLiteral("A stable, already completed paragraph.");
  answer.blocks.push_back(stable);
  snapshot->messages.push_back(answer);

  hermes::ui::ChatMessage streaming;
  streaming.role = hermes::ui::MessageRole::kAssistant;
  streaming.author = QStringLiteral("Hermes");
  streaming.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 31));
  streaming.streaming = true;
  hermes::ui::MessageBlock growing;
  growing.kind = hermes::ui::BlockKind::kParagraph;
  growing.text = tail;
  streaming.blocks.push_back(growing);
  snapshot->messages.push_back(streaming);
  return snapshot;
}

std::shared_ptr<hermes::ui::ProfileSnapshot> SnapshotWithLongCodeLine() {
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 30));
  hermes::ui::MessageBlock code;
  code.kind = hermes::ui::BlockKind::kCode;
  code.language = QStringLiteral("cpp");
  code.text = QStringLiteral("wrapped_%1\nint done = 1;")
                  .arg(QString(420, QLatin1Char('x')));
  message.blocks.push_back(code);
  snapshot->messages.push_back(message);
  return snapshot;
}

std::shared_ptr<hermes::ui::ProfileSnapshot> LongSessionSnapshot(
    const QString& session_id, int revision) {
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = revision;
  snapshot->selected_session_id = session_id;
  for (int index = 0; index < 24; ++index) {
    hermes::ui::ChatMessage message;
    message.role = index % 2 == 0 ? hermes::ui::MessageRole::kUser
                                  : hermes::ui::MessageRole::kAssistant;
    message.author = message.role == hermes::ui::MessageRole::kUser
                         ? QStringLiteral("you")
                         : QStringLiteral("Hermes");
    message.timestamp = QDateTime::currentDateTime();
    hermes::ui::MessageBlock block;
    block.kind = hermes::ui::BlockKind::kParagraph;
    block.text = QStringLiteral("Reply %1 in %2. %3")
                     .arg(index)
                     .arg(session_id)
                     .arg(QString(160, QChar('x')));
    message.blocks.push_back(block);
    snapshot->messages.push_back(message);
  }
  return snapshot;
}

}  // namespace

class ChatViewTest : public QObject {
  Q_OBJECT

 private slots:
  void reasoningBlockCollapsesAndExpandsOnClick();
  void reasoningBlockStartsCollapsedAfterTurn();
  void consecutiveToolRowsCollapseIntoOneGroup();
  void toolOutputWrapsLongLines();
  void quoteCardWrapsAndContainsText();
  void consecutiveQuoteLinesRenderAsOneCard();
  void quoteCardGetsCodeStyleHeader();
  void codeCopyTargetCoversTheWholeLabel();
  void copyChipsStayOnPasteableUnits();
  void previewRoutesToSideRailHandler();
  void appearancePreferencesReshapeTranscript();
  void markdownParsesRichBlocksAndInlineSpans();
  void markdownUnwrapsPlainTextFences();
  void markdownBlocksRenderInTranscript();
  void codePreviewRendersSvg();
  void codePreviewRendersRtf();
  void codeCardContainsWrappedLines();
  void messageActionsEditAndRegenerate();
  void promptSubmitTruncationIsExplicit();
  void transcriptSearchFindsAndWrapsMatches();
  void approvalRendersAsInlineTranscriptCard();
  void clarifyOptionsStackAndWrapInsideCard();
  void connectionCardAnswersTargetsAndContinues();
  void connectionCardYieldsToTypedText();
  void connectionDisplayCardUsesComposerText();
  void reactionFooterAddsTranscriptHeight();
  void sessionSwitchScrollsToLatestReply();
  void streamingPinsLatestUntilTheReaderScrollsAway();
  void hoverActionRowMatchesDesktop();
  void everyMessageItemUsesHoverActionRow();
  void transcriptTextSelectionCopiesToClipboard();
  void doubleClickDragSelectsWholeWords();
  void userPromptKeepsListMarkers();
  void transcriptSelectionMatchesVisibleUrl();
  void transcriptTableSelectionHighlightsClickedCell();
  void transcriptPlainSelectionMatchesVisibleText();
  void streamingUpdateReusesLayoutAndKeepsSelection();
  void detachedChatWindowSharesSnapshotAndComposer();
  void markdownLinkifiesBareUrls();
  void transcriptLinksOpenInBrowser();
  void caretAnimatesOnlyWhileStreaming();
  void transcriptPaintsOnlyTheVisibleBand();
  void documentsClipToTheViewportWithoutLosingInk();
  void tableTextIsSelectableAcrossCells();
  void selectionStillPaintsAfterIncrementalSnapshotUpdate();
  void markdownLinkifiesMediaTags();
  void transcriptMediaLinksFollowDeliveredFile();
};

void ChatViewTest::reasoningBlockCollapsesAndExpandsOnClick() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();

  view.SetSnapshot(SnapshotWithReasoning(true));
  QTest::qWait(30);
  QWidget* transcript = view.widget();
  QVERIFY(transcript != nullptr);
  // Reasoning starts collapsed even while it streams.
  QVERIFY(!view.ReasoningExpanded(0));
  const int collapsed_height = transcript->height();
  QVERIFY(collapsed_height > 0);

  // Header sits under the author row: y = 26 + 24, 26px tall.
  QTest::mouseClick(transcript, Qt::LeftButton, Qt::NoModifier,
                    QPoint(120, 62));
  QTest::qWait(30);
  QVERIFY(view.ReasoningExpanded(0));
  const int expanded_height = transcript->height();
  QVERIFY2(expanded_height > collapsed_height,
           "clicking the reasoning header must expand the block");

  QTest::mouseClick(transcript, Qt::LeftButton, Qt::NoModifier,
                    QPoint(120, 62));
  QTest::qWait(30);
  QVERIFY(!view.ReasoningExpanded(0));
  QCOMPARE(transcript->height(), collapsed_height);
}

void ChatViewTest::reasoningBlockStartsCollapsedAfterTurn() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();

  view.SetSnapshot(SnapshotWithReasoning(true));
  QTest::qWait(30);
  const int streaming_height = view.widget()->height();
  QVERIFY(!view.ReasoningExpanded(0));

  // A running and a finished turn both show just the "Thought" header until
  // the reader opens it.
  auto finished = SnapshotWithReasoning(false);
  finished->revision = 2;
  view.SetSnapshot(finished);
  QTest::qWait(30);
  QVERIFY(!view.ReasoningExpanded(0));
  QCOMPARE(view.widget()->height(), streaming_height);
}

void ChatViewTest::consecutiveToolRowsCollapseIntoOneGroup() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  const QStringList tools = {QStringLiteral("terminal"),
                             QStringLiteral("patch"),
                             QStringLiteral("vision_analyze")};
  for (const QString& tool : tools) {
    hermes::ui::MessageBlock block;
    block.kind = hermes::ui::BlockKind::kTool;
    block.text = tool;
    block.detail = QStringLiteral("output of ") + tool;
    message.blocks.push_back(block);
  }
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  const int collapsed_height = view.widget()->height();
  QRectF group_rect;
  for (const auto& target : view.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("chat:tool:g"))) {
      group_rect = target.rect;
      break;
    }
  }
  QVERIFY2(!group_rect.isNull(),
           "three consecutive tools must render as one group row");
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    group_rect.center().toPoint());
  QTest::qWait(30);
  QVERIFY2(view.widget()->height() > collapsed_height,
           "clicking the group row must reveal the individual tool rows");
}

void ChatViewTest::toolOutputWrapsLongLines() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock block;
  block.kind = hermes::ui::BlockKind::kTool;
  block.text = QStringLiteral("terminal");
  block.detail =
      QString(600, QLatin1Char('x')) + QStringLiteral("\nsecond line");
  message.blocks.push_back(block);
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  const int collapsed_height = view.widget()->height();
  QRectF tool_rect;
  for (const auto& target : view.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("chat:tool:"))) {
      tool_rect = target.rect;
      break;
    }
  }
  QVERIFY2(!tool_rect.isNull(), "tool row must expose a click target");
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    tool_rect.center().toPoint());
  QTest::qWait(30);
  // A 600-character unbroken token must occupy several wrapped lines instead
  // of one clipped row.
  QVERIFY2(view.widget()->height() > collapsed_height + 40,
           "long tool output must wrap onto multiple lines");
}

void ChatViewTest::quoteCardWrapsAndContainsText() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(520, 640);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock block;
  block.kind = hermes::ui::BlockKind::kQuote;
  block.text = QString(180, QLatin1Char('w')) + QStringLiteral(" tail");
  message.blocks.push_back(block);
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kQuote);
  QCOMPARE(rects.size(), std::size_t(1));
  const QRectF card = rects.front().first;
  const QRectF text = rects.front().second;
  QVERIFY(card.right() <= view.widget()->width() - 34 + 0.5);
  QVERIFY(text.left() >= card.left());
  QVERIFY(text.right() <= card.right());
  QVERIFY(text.top() >= card.top());
  QVERIFY(text.bottom() <= card.bottom());
  QVERIFY2(text.height() > 20, "a long quote must wrap onto several lines");
  const qreal wide_height = text.height();

  view.resize(380, 640);
  QTest::qWait(40);
  rects = view.BlockRectsForTest(hermes::ui::BlockKind::kQuote);
  QCOMPARE(rects.size(), std::size_t(1));
  const QRectF narrow_card = rects.front().first;
  const QRectF narrow_text = rects.front().second;
  QVERIFY(narrow_card.right() <= view.widget()->width() - 34 + 0.5);
  QVERIFY(narrow_text.left() >= narrow_card.left());
  QVERIFY(narrow_text.right() <= narrow_card.right());
  QVERIFY(narrow_text.top() >= narrow_card.top());
  QVERIFY(narrow_text.bottom() <= narrow_card.bottom());
  QVERIFY2(narrow_text.height() > wide_height,
           "a narrower transcript must wrap the quote further");
}

void ChatViewTest::appearancePreferencesReshapeTranscript() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 620);
  view.show();

  view.SetContentMaxWidth(720);
  view.SetReasoningCollapsedByDefault(true);
  view.SetShowTimestamps(true);
  view.SetAnimationsEnabled(true);
  view.SetChatFontScale(1.0);
  view.SetCodeFontScale(1.0);
  view.SetSnapshot(SnapshotWithDisplayBlocks());
  QTest::qWait(20);

  auto paragraph_rect = [&view]() {
    const auto rects =
        view.BlockRectsForTest(hermes::ui::BlockKind::kParagraph);
    return rects.empty() ? QRectF() : rects.front().first;
  };
  auto code_rect = [&view]() {
    const auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kCode);
    return rects.empty() ? QRectF() : rects.front().first;
  };

  QCOMPARE(qRound(paragraph_rect().width()), 720);
  const qreal narrow_before = paragraph_rect().width();
  view.SetContentMaxWidth(600);
  QCOMPARE(qRound(paragraph_rect().width()), 600);
  QVERIFY(paragraph_rect().width() < narrow_before);

  const qreal paragraph_height = paragraph_rect().height();
  view.SetChatFontScale(1.25);
  QVERIFY2(paragraph_rect().height() > paragraph_height,
           "chat text scale must reflow the paragraph");
  view.SetChatFontScale(1.0);

  const qreal code_height = code_rect().height();
  view.SetCodeFontScale(1.35);
  QVERIFY2(code_rect().height() > code_height,
           "code scale must grow fenced code rows");
  view.SetCodeFontScale(1.0);

  view.SelectAllTextForTest();
  QVERIFY(view.SelectedTextForTest().contains(QStringLiteral("10:30 AM")));
  view.SetShowTimestamps(false);
  view.SelectAllTextForTest();
  QVERIFY(!view.SelectedTextForTest().contains(QStringLiteral("10:30 AM")));
  view.SetShowTimestamps(true);

  QVERIFY(!view.ReasoningExpanded(0));
  view.SetReasoningCollapsedByDefault(false);
  QVERIFY(view.ReasoningExpanded(0));
  view.SetReasoningCollapsedByDefault(true);
  QVERIFY(!view.ReasoningExpanded(0));

  // Nothing is streaming in this snapshot, so there is no caret to blink and
  // the animation timer stays off: an idle transcript must not repaint itself.
  QVERIFY(!view.IsCaretAnimatingForTest());
  view.SetAnimationsEnabled(false);
  QVERIFY(!view.IsCaretAnimatingForTest());
  view.SetAnimationsEnabled(true);
  QVERIFY(!view.IsCaretAnimatingForTest());
}

void ChatViewTest::consecutiveQuoteLinesRenderAsOneCard() {
  const std::vector<hermes::ui::MessageBlock> blocks =
      hermes::ui::ParseMarkdown(QStringLiteral("> first line\n"
                                               "> second line\n"
                                               ">\n"
                                               "> fourth line\n"
                                               "\n"
                                               "after the quote"));
  std::size_t quote_count = 0;
  for (const hermes::ui::MessageBlock& block : blocks) {
    if (block.kind == hermes::ui::BlockKind::kQuote) {
      ++quote_count;
      QCOMPARE(block.text,
               QStringLiteral("first line\nsecond line\n\nfourth line"));
    }
  }
  QCOMPARE(quote_count, std::size_t(1));

  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(620, 620);
  view.show();
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  message.blocks = blocks;
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(20);

  const auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kQuote);
  QCOMPARE(rects.size(), std::size_t(1));
  // One document means a single selection can copy the whole quotation.
  view.SelectAllTextForTest();
  const QString selected = view.SelectedTextForTest();
  QVERIFY(selected.contains(QStringLiteral("first line")));
  QVERIFY(selected.contains(QStringLiteral("fourth line")));
}

void ChatViewTest::quoteCardGetsCodeStyleHeader() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(720, 480);
  view.show();

  QString previewed_text;
  QString previewed_language;
  view.SetCodePreviewHandler([&](const QString& text, const QString& language) {
    previewed_text = text;
    previewed_language = language;
  });

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  message.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kQuote,
      .text = QStringLiteral("first line\nsecond line"),
  });
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(20);

  QRectF copy;
  QRectF preview;
  bool has_gutter = false;
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    if (target.name == QStringLiteral("chat:copy:0:0")) {
      copy = target.rect;
    } else if (target.name == QStringLiteral("chat:preview:0:0")) {
      preview = target.rect;
    } else if (target.name == QStringLiteral("chat:copyblock:0:0")) {
      has_gutter = true;
    }
  }
  QVERIFY(!copy.isNull());
  QVERIFY(!preview.isNull());
  QVERIFY2(!has_gutter, "quote cards use the header Copy, not the gutter");

  view.SelectAllTextForTest();
  const QString selected = view.SelectedTextForTest();
  QVERIFY(selected.contains(QStringLiteral("QUOTE")));
  QVERIFY(selected.contains(QStringLiteral("Preview")));
  QVERIFY(selected.contains(QStringLiteral("Copy")));
  QVERIFY(selected.contains(QStringLiteral("first line")));

  QGuiApplication::clipboard()->clear();
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    copy.center().toPoint());
  QTest::qWait(10);
  QCOMPARE(QGuiApplication::clipboard()->text(),
           QStringLiteral("first line\nsecond line"));

  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    preview.center().toPoint());
  QCOMPARE(previewed_language, QStringLiteral("markdown"));
  QCOMPARE(previewed_text, QStringLiteral("> first line\n> second line"));
}

void ChatViewTest::codeCopyTargetCoversTheWholeLabel() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(720, 480);
  view.show();
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  message.blocks = hermes::ui::ParseMarkdown(
      QStringLiteral("```cpp\nint answer = 42;\n```"));
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(20);

  const auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kCode);
  QCOMPARE(rects.size(), std::size_t(1));
  const QRectF card = rects.front().first;
  QRectF copy_rect;
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("chat:copy:"))) {
      copy_rect = target.rect;
      break;
    }
  }
  QVERIFY(!copy_rect.isNull());
  const QFontMetricsF metrics(theme.UiFont(10, QFont::Normal));
  const qreal label_left =
      card.right() - 4 - metrics.horizontalAdvance(QStringLiteral("Copy"));
  QVERIFY2(copy_rect.left() <= label_left + 0.5,
           "the copy hit target must begin at or before the visible label");
  QVERIFY(copy_rect.right() >= card.right() - 5);

  QGuiApplication::clipboard()->clear();
  QTest::mouseClick(
      view.widget(), Qt::LeftButton, Qt::NoModifier,
      QPoint(qRound(label_left + 2), qRound(copy_rect.center().y())));
  QCOMPARE(QGuiApplication::clipboard()->text(),
           QStringLiteral("int answer = 42;"));
}

void ChatViewTest::copyChipsStayOnPasteableUnits() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 900);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  message.blocks = {
      {.kind = hermes::ui::BlockKind::kParagraph,
       .text = QStringLiteral("plain paragraph")},
      {.kind = hermes::ui::BlockKind::kHeading,
       .text = QStringLiteral("heading")},
      {.kind = hermes::ui::BlockKind::kBullet,
       .text = QStringLiteral("bullet")},
      {.kind = hermes::ui::BlockKind::kQuote, .text = QStringLiteral("quote")},
      {.kind = hermes::ui::BlockKind::kTable,
       .text = QStringLiteral("| a | b |"),
       .detail = QStringLiteral("<table><tr><td>a</td></tr></table>")},
      {.kind = hermes::ui::BlockKind::kFootnote,
       .text = QStringLiteral("footnote")},
      {.kind = hermes::ui::BlockKind::kArtifact,
       .text = QStringLiteral("Report"),
       .detail = QStringLiteral("artifacts/report.md")},
      {.kind = hermes::ui::BlockKind::kTool,
       .text = QStringLiteral("terminal"),
       .detail = QStringLiteral("$ make\nok")},
      {.kind = hermes::ui::BlockKind::kImage,
       .text = QStringLiteral("Chart"),
       .detail = QStringLiteral("artifacts/chart.png")},
      {.kind = hermes::ui::BlockKind::kRule},
      {.kind = hermes::ui::BlockKind::kCode,
       .text = QStringLiteral("int answer = 42;"),
       .language = QStringLiteral("cpp")},
  };
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  QMap<QString, QRectF> copies;
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("chat:copyblock:"))) {
      copies.insert(target.name, target.rect);
    }
  }
  // A copy unit is the run of prose a reader would select as one block, or a
  // self-contained row. Paragraph, heading and bullet are ONE unit here: the
  // chip rides at the run's first line and copies all three. The quote card
  // ends the run (it has its own header Copy), the table and footnote form the
  // next run, and the artifact, tool and image rows are units of their own.
  // The rule ends a run without owning a unit, and the code card keeps its
  // header chip.
  QCOMPARE(copies.size(), 5);
  for (const int index : {0, 4, 6, 7, 8}) {
    QVERIFY2(copies.contains(QStringLiteral("chat:copyblock:0:%1").arg(index)),
             qPrintable(QStringLiteral("missing unit at block %1").arg(index)));
  }
  for (const int index : {1, 2, 3, 5, 9, 10}) {
    QVERIFY2(
        !copies.contains(QStringLiteral("chat:copyblock:0:%1").arg(index)),
        qPrintable(QStringLiteral("block %1 must not own a chip").arg(index)));
  }

  const QMap<QString, QString> expected = {
      {QStringLiteral("chat:copyblock:0:0"),
       QStringLiteral("plain paragraph\n\nheading\n\n\u2022 bullet")},
      {QStringLiteral("chat:copyblock:0:4"),
       QStringLiteral("| a | b |\n\nfootnote")},
      {QStringLiteral("chat:copyblock:0:6"),
       QStringLiteral("Report\n\nartifacts/report.md")},
      {QStringLiteral("chat:copyblock:0:7"), QStringLiteral("$ make\nok")},
      {QStringLiteral("chat:copyblock:0:8"),
       QStringLiteral("Chart\n\nartifacts/chart.png")},
  };
  for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
    QGuiApplication::clipboard()->clear();
    QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                      copies.value(it.key()).center().toPoint());
    QTest::qWait(10);
    QCOMPARE(QGuiApplication::clipboard()->text(), it.value());
  }

  // Hovering ANY line of a run points at that one unit, so a reader in the
  // fifth paragraph still sees the chip for the whole run rather than a chip
  // per paragraph. A card (code) hands back nothing: its own header Copy owns
  // that block.
  const QString run_text =
      QStringLiteral("plain paragraph\n\nheading\n\n\u2022 bullet");
  const auto hover_at = [&view](const QPointF& point) {
    QMouseEvent move(QEvent::MouseMove, point, point, Qt::NoButton,
                     Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view.widget(), &move);
  };
  const auto heading_rects =
      view.BlockRectsForTest(hermes::ui::BlockKind::kHeading);
  QCOMPARE(heading_rects.size(), std::size_t{1});
  hover_at(heading_rects.front().first.center());
  QCOMPARE(view.HoveredCopyUnitTextForTest(), run_text);
  const auto bullet_rects =
      view.BlockRectsForTest(hermes::ui::BlockKind::kBullet);
  QCOMPARE(bullet_rects.size(), std::size_t{1});
  hover_at(bullet_rects.front().first.center());
  QCOMPARE(view.HoveredCopyUnitTextForTest(), run_text);
  const auto footnote_rects =
      view.BlockRectsForTest(hermes::ui::BlockKind::kFootnote);
  QCOMPARE(footnote_rects.size(), std::size_t{1});
  hover_at(footnote_rects.front().first.center());
  QCOMPARE(view.HoveredCopyUnitTextForTest(),
           QStringLiteral("| a | b |\n\nfootnote"));

  // The whole reply is the copyable block for prose, and it keeps the shape a
  // reader saw: bullets keep their markers instead of collapsing into lines.
  QRectF message_copy;
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    if (target.name == QStringLiteral("chat:copymsg:0")) {
      message_copy = target.rect;
    }
  }
  QVERIFY(!message_copy.isNull());
  QGuiApplication::clipboard()->clear();
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    message_copy.center().toPoint());
  QTest::qWait(10);
  QCOMPARE(QGuiApplication::clipboard()->text(),
           QStringLiteral("plain paragraph\n\nheading\n\n\u2022 bullet\n\n"
                          "quote\n\n| a | b |\n\nfootnote\n\n"
                          "Report\n\nartifacts/report.md\n\n$ make\nok\n\n"
                          "Chart\n\nartifacts/chart.png\n\nint answer = 42;"));
}

void ChatViewTest::previewRoutesToSideRailHandler() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();

  QString previewed_text;
  QString previewed_language;
  view.SetCodePreviewHandler([&](const QString& text, const QString& language) {
    previewed_text = text;
    previewed_language = language;
  });

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  message.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kParagraph,
      .text = QStringLiteral("Prose stays outside the window card."),
  });
  message.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kCode,
      .text = QStringLiteral("# Release\n\n- shipped"),
      .language = QStringLiteral("markdown"),
  });
  message.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kCode,
      .text = QStringLiteral("{\"ok\": true}"),
      .language = QStringLiteral("json"),
  });
  message.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kQuote,
      .text = QStringLiteral("quoted line\nsecond line"),
  });
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(20);

  QRectF markdown_preview;
  QRectF json_preview;
  QRectF quote_preview;
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    if (target.name == QStringLiteral("chat:preview:0:1")) {
      markdown_preview = target.rect;
    } else if (target.name == QStringLiteral("chat:preview:0:2")) {
      json_preview = target.rect;
    } else if (target.name == QStringLiteral("chat:preview:0:3")) {
      quote_preview = target.rect;
    }
  }
  QVERIFY(!markdown_preview.isNull());
  QVERIFY(!json_preview.isNull());
  QVERIFY(!quote_preview.isNull());
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    markdown_preview.center().toPoint());
  QCOMPARE(previewed_language, QStringLiteral("markdown"));
  QCOMPARE(previewed_text, QStringLiteral("# Release\n\n- shipped"));

  // Code-like blocks expose Preview for every language; the rail falls back
  // to a plain-text/code preview for JSON.
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    json_preview.center().toPoint());
  QCOMPARE(previewed_language, QStringLiteral("json"));
  QCOMPARE(previewed_text, QStringLiteral("{\"ok\": true}"));

  // Quotes get the same title bar as code cards. Preview keeps the quote
  // markers so the rail renders a blockquote, not a plain paragraph.
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    quote_preview.center().toPoint());
  QCOMPARE(previewed_language, QStringLiteral("markdown"));
  QCOMPARE(previewed_text, QStringLiteral("> quoted line\n> second line"));

  // Normal generated prose is not a text card and has no Preview target.
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    QVERIFY(!target.name.startsWith(QStringLiteral("chat:textpreview:")));
  }
}

void ChatViewTest::markdownParsesRichBlocksAndInlineSpans() {
  const std::vector<hermes::ui::MessageBlock> blocks =
      hermes::ui::ParseMarkdown(QStringLiteral(
          "# Title\n"
          "### Small\n"
          "> quoted line\n"
          "- bullet\n"
          "1. first\n"
          "- [x] done\n"
          "---\n"
          "| Left | Right |\n"
          "|:-----|------:|\n"
          "| a | b |\n"
          "![chart](artifacts/chart.png \"Chart\")\n"
          "```diff\n"
          "-old\n"
          "+new\n"
          "```\n"
          "```mermaid\n"
          "graph TD; A-->B;\n"
          "```\n"
          "$$\n"
          "x = y + 1\n"
          "$$\n"
          ":::artifact{src=\"artifacts/report.md\" title=\"Report\"}\n"
          "Quarterly summary\n"
          ":::\n"
          "[^1]: footnote body\n"
          "A [link](https://example.com) with **bold**, *italic*, ~~old~~ and "
          "[@doe]."));

  bool saw_h1 = false;
  bool saw_h3 = false;
  bool saw_quote = false;
  bool saw_bullet = false;
  bool saw_numbered = false;
  bool saw_task = false;
  bool saw_rule = false;
  bool saw_table = false;
  bool saw_link = false;
  bool saw_image = false;
  bool saw_diff = false;
  bool saw_mermaid = false;
  bool saw_math = false;
  bool saw_artifact = false;
  bool saw_footnote = false;
  for (const hermes::ui::MessageBlock& block : blocks) {
    if (block.kind == hermes::ui::BlockKind::kHeading) {
      saw_h1 = saw_h1 || (block.detail == QStringLiteral("1") &&
                          block.text == QStringLiteral("Title"));
      saw_h3 = saw_h3 || (block.detail == QStringLiteral("3") &&
                          block.text == QStringLiteral("Small"));
    } else if (block.kind == hermes::ui::BlockKind::kQuote) {
      saw_quote = block.text == QStringLiteral("quoted line");
    } else if (block.kind == hermes::ui::BlockKind::kBullet) {
      if (block.detail == QStringLiteral("task:done")) {
        saw_task = block.text == QStringLiteral("done");
      } else if (block.detail == QStringLiteral("1.")) {
        saw_numbered = block.text == QStringLiteral("first");
      } else {
        saw_bullet = block.text == QStringLiteral("bullet");
      }
    } else if (block.kind == hermes::ui::BlockKind::kRule) {
      saw_rule = true;
    } else if (block.kind == hermes::ui::BlockKind::kTable) {
      saw_table =
          block.detail.contains(QStringLiteral("<table")) &&
          block.detail.contains(QStringLiteral("Left")) &&
          block.detail.contains(QStringLiteral("align=\"right\"")) &&
          block.detail.contains(
              QStringLiteral("border-bottom:1px solid rgba(127,127,127,")) &&
          block.detail.contains(
              QStringLiteral("background-color:rgba(127,127,127,0.10)"));
    } else if (block.kind == hermes::ui::BlockKind::kImage) {
      saw_image = block.text == QStringLiteral("chart") &&
                  block.detail == QStringLiteral("artifacts/chart.png") &&
                  block.language == QStringLiteral("Chart");
    } else if (block.kind == hermes::ui::BlockKind::kDiff) {
      saw_diff = block.text.contains(QStringLiteral("-old")) &&
                 block.text.contains(QStringLiteral("+new"));
    } else if (block.kind == hermes::ui::BlockKind::kMermaid) {
      saw_mermaid = block.text.contains(QStringLiteral("A-->B"));
    } else if (block.kind == hermes::ui::BlockKind::kMath) {
      saw_math = block.text == QStringLiteral("x = y + 1");
    } else if (block.kind == hermes::ui::BlockKind::kArtifact) {
      saw_artifact = block.detail == QStringLiteral("artifacts/report.md") &&
                     block.language == QStringLiteral("Report") &&
                     block.text == QStringLiteral("Quarterly summary");
    } else if (block.kind == hermes::ui::BlockKind::kFootnote) {
      saw_footnote = block.detail == QStringLiteral("1") &&
                     block.text == QStringLiteral("footnote body");
    } else if (block.kind == hermes::ui::BlockKind::kParagraph) {
      const QString html = hermes::ui::InlineHtml(block.text);
      saw_link =
          saw_link ||
          (html.contains(QStringLiteral("href=\"https://example.com\"")) &&
           html.contains(QStringLiteral("<b>bold</b>")) &&
           html.contains(QStringLiteral("<i>italic</i>")) &&
           html.contains(QStringLiteral("<s>old</s>")) &&
           html.contains(QStringLiteral("<sup>")) &&
           html.contains(QStringLiteral("citation:@doe")));
    }
  }
  QVERIFY(saw_h1);
  QVERIFY(saw_h3);
  QVERIFY(saw_quote);
  QVERIFY(saw_bullet);
  QVERIFY(saw_numbered);
  QVERIFY(saw_task);
  QVERIFY(saw_rule);
  QVERIFY(saw_table);
  QVERIFY(saw_link);
  QVERIFY(saw_image);
  QVERIFY(saw_diff);
  QVERIFY(saw_mermaid);
  QVERIFY(saw_math);
  QVERIFY(saw_artifact);
  QVERIFY(saw_footnote);
}

void ChatViewTest::markdownUnwrapsPlainTextFences() {
  const auto explicit_text =
      hermes::ui::ParseMarkdown(QStringLiteral("```text\n"
                                               "# Heading\n"
                                               "\n"
                                               "Body with **bold**.\n"
                                               "```"));
  QCOMPARE(explicit_text.size(), std::size_t(2));
  QCOMPARE(explicit_text[0].kind, hermes::ui::BlockKind::kHeading);
  QCOMPARE(explicit_text[0].text, QStringLiteral("Heading"));
  QCOMPARE(explicit_text[1].kind, hermes::ui::BlockKind::kParagraph);
  QCOMPARE(explicit_text[1].text, QStringLiteral("Body with **bold**."));
  for (const hermes::ui::MessageBlock& block : explicit_text) {
    QVERIFY(block.kind != hermes::ui::BlockKind::kCode);
  }

  const auto unlabeled = hermes::ui::ParseMarkdown(
      QStringLiteral("```\n"
                     "A normal answer, not source code.\n"
                     "```"));
  QCOMPARE(unlabeled.size(), std::size_t(1));
  QCOMPARE(unlabeled[0].kind, hermes::ui::BlockKind::kParagraph);
  QCOMPARE(unlabeled[0].text,
           QStringLiteral("A normal answer, not source code."));

  const auto code =
      hermes::ui::ParseMarkdown(QStringLiteral("```cpp\n"
                                               "int answer = 42;\n"
                                               "```"));
  QCOMPARE(code.size(), std::size_t(1));
  QCOMPARE(code[0].kind, hermes::ui::BlockKind::kCode);
  QCOMPARE(code[0].language, QStringLiteral("cpp"));
}

void ChatViewTest::markdownBlocksRenderInTranscript() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  message.blocks = hermes::ui::ParseMarkdown(
      QStringLiteral("## Result\n"
                     "> keep this in mind\n"
                     "- [x] shipped\n"
                     "1. verify\n"
                     "---\n"
                     "| Name | Count |\n"
                     "|:-----|------:|\n"
                     "| rows | 2 |\n"
                     "```diff\n"
                     "-old\n"
                     "+new\n"
                     "```\n"
                     "```svg\n"
                     "<svg xmlns='http://www.w3.org/2000/svg' width='10' "
                     "height='10'><rect width='10' height='10'/></svg>\n"
                     "```\n"
                     "$$x + 1$$\n"
                     ":::artifact artifacts/chart.png\n"
                     "Chart caption\n"
                     ":::\n"
                     "[^1]: note body\n"
                     "See [docs](https://example.com)."));
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);
  QVERIFY(view.widget() != nullptr);
  QVERIFY2(view.widget()->height() > 300,
           "rich markdown blocks must occupy transcript height");
  bool preview_target = false;
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("chat:preview:"))) {
      preview_target = true;
    }
  }
  QVERIFY2(preview_target,
           "previewable code blocks must expose a Preview target");
}

void ChatViewTest::codeCardContainsWrappedLines() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 620);
  view.show();
  view.SetContentMaxWidth(600);
  view.SetCodeFontScale(1.0);
  view.SetSnapshot(SnapshotWithLongCodeLine());
  QTest::qWait(20);

  const auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kCode);
  QCOMPARE(rects.size(), std::size_t(1));
  // Plain code text must inherit the theme's code foreground. A malformed
  // style attribute silently falls back to black, which is unreadable on a
  // dark code card even when the surrounding transcript is legible.
  QCOMPARE(view.FirstCodeForegroundForTest().name(), theme.code_text.name());
  const QRectF card = rects.front().first;
  const QRectF text = rects.front().second;
  // A wrapped source line grows the document; the card must grow with it and
  // the text rect must start below the language/header strip.
  QVERIFY(text.top() >= card.top() + 28);
  QVERIFY(text.left() > card.left());
  QVERIFY(text.right() <= card.right());
  QVERIFY(text.bottom() <= card.bottom());
  QVERIFY2(text.height() > 4 * 19,
           "the long token must wrap across several code lines");
  QVERIFY2(card.height() >= text.height() + 28 + 14 - 0.5,
           "the card must contain the whole wrapped code document");

  // Select from the first wrapped line through the final logical line. Every
  // visual line in between must paint its own highlight; using line-relative
  // offsets with QTextLine::cursorToX used to collapse them all to x=0.
  QWidget* transcript = view.widget();
  const QPointF from(text.left() + 5, text.top() + 5);
  const QPointF to(text.left() + 200, text.bottom() - 5);
  QTest::mousePress(transcript, Qt::LeftButton, Qt::NoModifier, from.toPoint());
  QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                   Qt::NoModifier);
  QApplication::sendEvent(transcript, &move);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier, to.toPoint());
  const QString selected = view.SelectedTextForTest();
  QVERIFY2(selected.contains(QStringLiteral("int done = 1;")),
           "drag selection must reach the final logical line");
  const std::vector<QRectF> highlights = view.SelectionRectsForTest();
  QVERIFY2(highlights.size() >= 5,
           "wrapped code selection must paint one rect per visual line");
  for (const QRectF& highlight : highlights) {
    QVERIFY(highlight.width() > 0);
    QVERIFY(highlight.height() > 0);
    QVERIFY(highlight.left() >= text.left() - 0.5);
    QVERIFY(highlight.right() <= text.right() + 0.5);
  }
  QVERIFY2(highlights.back().top() > highlights.front().top(),
           "highlights must descend through the wrapped code lines");
}

void ChatViewTest::codePreviewRendersSvg() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(820, 620);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock block;
  block.kind = hermes::ui::BlockKind::kCode;
  block.language = QStringLiteral("svg");
  block.text = QStringLiteral(
      "<svg xmlns='http://www.w3.org/2000/svg' width='96' height='96' "
      "viewBox='0 0 96 96'><rect x='3' y='3' width='90' height='90' "
      "rx='20' fill='none' stroke='black' stroke-width='6'/></svg>");
  message.blocks.push_back(block);
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  hermes::ui::ClickTarget preview;
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("chat:preview:"))) {
      preview = target;
      break;
    }
  }
  QVERIFY2(!preview.rect.isNull(), "SVG block must expose Preview");
  QVERIFY(preview.modal);

  bool image_rendered = false;
  QTimer::singleShot(150, &view, [&image_rendered]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (dialog == nullptr) {
      return;
    }
    auto* image =
        dialog->findChild<QLabel*>(QStringLiteral("codePreviewImage"));
    image_rendered = image != nullptr && !image->pixmap().isNull();
    dialog->accept();
  });
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    preview.rect.center().toPoint());
  QVERIFY2(image_rendered, "SVG preview dialog must render the drawing");
}

void ChatViewTest::codePreviewRendersRtf() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(820, 620);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock block;
  block.kind = hermes::ui::BlockKind::kCode;
  block.language = QStringLiteral("rtf");
  block.text = QStringLiteral(
      "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0 Helvetica;}}\\f0\\fs24 "
      "Hello RTF\\par}");
  message.blocks.push_back(block);
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  hermes::ui::ClickTarget preview;
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("chat:preview:"))) {
      preview = target;
      break;
    }
  }
  QVERIFY2(!preview.rect.isNull(), "RTF block must expose Preview");

  bool browser_rendered = false;
  QTimer::singleShot(150, &view, [&browser_rendered]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (dialog == nullptr) {
      return;
    }
    browser_rendered = dialog->findChild<QWidget*>(
                           QStringLiteral("codePreviewBrowser")) != nullptr;
    dialog->accept();
  });
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    preview.rect.center().toPoint());
  QVERIFY2(browser_rendered, "RTF preview must convert and render to HTML");
}

void ChatViewTest::messageActionsEditAndRegenerate() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 700);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage user;
  user.role = hermes::ui::MessageRole::kUser;
  user.row_id = 41;
  user.timestamp = QDateTime::currentDateTime();
  user.raw_text = QStringLiteral("original question");
  hermes::ui::MessageBlock question;
  question.kind = hermes::ui::BlockKind::kParagraph;
  question.text = user.raw_text;
  user.blocks.push_back(question);
  snapshot->messages.push_back(user);
  hermes::ui::ChatMessage answer;
  answer.role = hermes::ui::MessageRole::kAssistant;
  answer.author = QStringLiteral("Hermes");
  answer.row_id = 42;
  answer.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock reply;
  reply.kind = hermes::ui::BlockKind::kParagraph;
  reply.text = QStringLiteral("first answer");
  answer.blocks.push_back(reply);
  snapshot->messages.push_back(answer);

  qint64 edited_row = 0;
  QString edited_text;
  qint64 regenerated_row = 0;
  int edits = 0;
  int regenerates = 0;
  int speaks = 0;
  int branches = 0;
  int rewinds = 0;
  int reactions = 0;
  int deletes = 0;
  int pins = 0;
  QString pinned_text;
  QString react_emoji;
  QString branch_text;
  QString spoken_text;
  view.SetEditMessageHandler(
      [&](const hermes::ui::ChatMessage& message, const QString& text) {
        ++edits;
        edited_row = message.row_id;
        edited_text = text;
      });
  view.SetRegenerateMessageHandler(
      [&](const hermes::ui::ChatMessage& message, const QString&) {
        ++regenerates;
        regenerated_row = message.row_id;
      });
  view.SetReadAloudHandler(
      [&](const hermes::ui::ChatMessage& message, const QString& text) {
        ++speaks;
        spoken_text = text;
        QCOMPARE(message.row_id, qint64{42});
      });
  view.SetBranchMessageHandler(
      [&](const hermes::ui::ChatMessage& message, const QString& text) {
        ++branches;
        branch_text = text;
        QCOMPARE(message.row_id, qint64{42});
      });
  view.SetRewindMessageHandler(
      [&](const hermes::ui::ChatMessage& message, const QString&) {
        ++rewinds;
        QCOMPARE(message.row_id, qint64{42});
      });
  view.SetReactMessageHandler(
      [&](const hermes::ui::ChatMessage& message, const QString& emoji) {
        ++reactions;
        react_emoji = emoji;
        QCOMPARE(message.row_id, qint64{42});
      });
  view.SetPinMessageHandler(
      [&](const hermes::ui::ChatMessage& message, const QString& text) {
        ++pins;
        pinned_text = text;
        QCOMPARE(message.row_id, qint64{42});
      });
  view.SetDeleteConversationHandler([&]() { ++deletes; });
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  const auto targets = view.ClickTargets();
  QRectF edit_rect;
  QRectF regenerate_rect;
  QRectF speak_rect;
  for (const auto& target : targets) {
    if (target.name == QStringLiteral("chat:editmsg:0")) {
      edit_rect = target.rect;
    } else if (target.name == QStringLiteral("chat:regenmsg:1")) {
      regenerate_rect = target.rect;
    } else if (target.name == QStringLiteral("chat:speakmsg:1")) {
      speak_rect = target.rect;
    }
  }
  QVERIFY2(!edit_rect.isNull(), "user message needs an Edit action");
  QVERIFY2(!regenerate_rect.isNull(),
           "completed assistant message needs a Retry action");
  QVERIFY2(!speak_rect.isNull(),
           "completed assistant message needs a read-aloud action");
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    edit_rect.center().toPoint());
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    regenerate_rect.center().toPoint());
  QTest::mouseClick(view.widget(), Qt::LeftButton, Qt::NoModifier,
                    speak_rect.center().toPoint());
  QCOMPARE(edits, 1);
  QCOMPARE(edited_row, qint64{41});
  QCOMPARE(edited_text, QStringLiteral("original question"));
  QCOMPARE(regenerates, 1);
  QCOMPARE(regenerated_row, qint64{42});
  QCOMPARE(speaks, 1);
  QCOMPARE(spoken_text, QStringLiteral("first answer"));

  view.TriggerMessageActionForTest(QStringLiteral("branch"), 1);
  view.TriggerMessageActionForTest(QStringLiteral("rewind"), 1);
  view.TriggerMessageActionForTest(QStringLiteral("react"), 1,
                                   QStringLiteral("🎉"));
  view.TriggerMessageActionForTest(QStringLiteral("pin"), 1);
  view.TriggerMessageActionForTest(QStringLiteral("delete"), 1);
  QCOMPARE(branches, 1);
  QCOMPARE(branch_text, QStringLiteral("first answer"));
  QCOMPARE(rewinds, 1);
  QCOMPARE(reactions, 1);
  QCOMPARE(react_emoji, QStringLiteral("🎉"));
  QCOMPARE(pins, 1);
  QCOMPARE(pinned_text, QStringLiteral("first answer"));
  QCOMPARE(deletes, 1);
}

void ChatViewTest::hoverActionRowMatchesDesktop() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 700);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage user;
  user.role = hermes::ui::MessageRole::kUser;
  user.row_id = 7;
  user.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock prompt;
  prompt.kind = hermes::ui::BlockKind::kParagraph;
  prompt.text = QStringLiteral("ship it");
  user.blocks.push_back(prompt);
  snapshot->messages.push_back(user);
  hermes::ui::ChatMessage answer;
  answer.role = hermes::ui::MessageRole::kAssistant;
  answer.author = QStringLiteral("Hermes");
  answer.row_id = 8;
  answer.timestamp = QDateTime::currentDateTime();
  answer.duration_secs = 42;
  hermes::ui::MessageBlock reply;
  reply.kind = hermes::ui::BlockKind::kParagraph;
  reply.text = QStringLiteral("shipped and verified");
  answer.blocks.push_back(reply);
  snapshot->messages.push_back(answer);

  int branches = 0;
  int regenerates = 0;
  int speaks = 0;
  int reactions = 0;
  QString branch_text;
  view.SetBranchMessageHandler(
      [&](const hermes::ui::ChatMessage&, const QString& text) {
        ++branches;
        branch_text = text;
      });
  view.SetRegenerateMessageHandler(
      [&](const hermes::ui::ChatMessage&, const QString&) { ++regenerates; });
  view.SetReadAloudHandler(
      [&](const hermes::ui::ChatMessage&, const QString&) { ++speaks; });
  view.SetReactMessageHandler(
      [&](const hermes::ui::ChatMessage&, const QString&) { ++reactions; });
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  QMap<QString, QRectF> actions;
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("chat:branchmsg:")) ||
        target.name.startsWith(QStringLiteral("chat:copymsg:")) ||
        target.name.startsWith(QStringLiteral("chat:copyfullmsg:")) ||
        target.name.startsWith(QStringLiteral("chat:speakmsg:")) ||
        target.name.startsWith(QStringLiteral("chat:regenmsg:")) ||
        target.name.startsWith(QStringLiteral("chat:reactmsg:"))) {
      if (target.name.endsWith(QStringLiteral(":1"))) {
        actions.insert(target.name, target.rect);
      }
    }
  }
  const QStringList expected = {
      QStringLiteral("chat:branchmsg:1"),   QStringLiteral("chat:copymsg:1"),
      QStringLiteral("chat:copyfullmsg:1"), QStringLiteral("chat:speakmsg:1"),
      QStringLiteral("chat:regenmsg:1"),    QStringLiteral("chat:reactmsg:1")};
  for (const QString& name : expected) {
    QVERIFY2(actions.contains(name), qPrintable(name + " missing"));
  }
  QCOMPARE(actions.size(), expected.size());

  QStringList sorted = expected;
  std::sort(sorted.begin(), sorted.end(),
            [&](const QString& left, const QString& right) {
              return actions.value(left).left() < actions.value(right).left();
            });
  const QStringList visual_order = {
      QStringLiteral("chat:branchmsg:1"),   QStringLiteral("chat:copymsg:1"),
      QStringLiteral("chat:copyfullmsg:1"), QStringLiteral("chat:speakmsg:1"),
      QStringLiteral("chat:regenmsg:1"),    QStringLiteral("chat:reactmsg:1")};
  QCOMPARE(sorted, visual_order);

  QGuiApplication::clipboard()->clear();
  QTest::mouseClick(
      view.widget(), Qt::LeftButton, Qt::NoModifier,
      actions.value(QStringLiteral("chat:copymsg:1")).center().toPoint());
  QCOMPARE(QGuiApplication::clipboard()->text(),
           QStringLiteral("shipped and verified"));
  QTest::mouseClick(
      view.widget(), Qt::LeftButton, Qt::NoModifier,
      actions.value(QStringLiteral("chat:copyfullmsg:1")).center().toPoint());
  QCOMPARE(QGuiApplication::clipboard()->text(),
           QStringLiteral("shipped and verified"));
  QTest::mouseClick(
      view.widget(), Qt::LeftButton, Qt::NoModifier,
      actions.value(QStringLiteral("chat:branchmsg:1")).center().toPoint());
  QTest::mouseClick(
      view.widget(), Qt::LeftButton, Qt::NoModifier,
      actions.value(QStringLiteral("chat:speakmsg:1")).center().toPoint());
  QTest::mouseClick(
      view.widget(), Qt::LeftButton, Qt::NoModifier,
      actions.value(QStringLiteral("chat:regenmsg:1")).center().toPoint());
  QCOMPARE(branches, 1);
  QCOMPARE(branch_text, QStringLiteral("shipped and verified"));
  QCOMPARE(speaks, 1);
  QCOMPARE(regenerates, 1);

  view.TriggerMessageActionForTest(QStringLiteral("react"), 1,
                                   QStringLiteral("👍"));
  QCOMPARE(reactions, 1);
}

void ChatViewTest::everyMessageItemUsesHoverActionRow() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 700);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage user;
  user.role = hermes::ui::MessageRole::kUser;
  user.row_id = 7;
  user.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock prompt;
  prompt.kind = hermes::ui::BlockKind::kParagraph;
  prompt.text = QStringLiteral("ship it");
  user.blocks.push_back(prompt);
  snapshot->messages.push_back(user);
  hermes::ui::ChatMessage answer;
  answer.role = hermes::ui::MessageRole::kAssistant;
  answer.author = QStringLiteral("Hermes");
  answer.row_id = 8;
  answer.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock reply;
  reply.kind = hermes::ui::BlockKind::kParagraph;
  reply.text = QStringLiteral("shipped");
  answer.blocks.push_back(reply);
  snapshot->messages.push_back(answer);
  hermes::ui::ChatMessage notice;
  notice.role = hermes::ui::MessageRole::kSystem;
  notice.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock status;
  status.kind = hermes::ui::BlockKind::kParagraph;
  status.text = QStringLiteral("Steer queued.");
  notice.blocks.push_back(status);
  snapshot->messages.push_back(notice);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  QMap<QString, QRectF> targets;
  for (const hermes::ui::ClickTarget& target : view.ClickTargets()) {
    targets.insert(target.name, target.rect);
  }

  // User prompts get the same hover row, including Edit where the message is
  // persisted and the reply-only actions that also make sense for a prompt.
  for (const QString& name :
       {QStringLiteral("chat:branchmsg:0"), QStringLiteral("chat:copymsg:0"),
        QStringLiteral("chat:copyfullmsg:0"), QStringLiteral("chat:speakmsg:0"),
        QStringLiteral("chat:editmsg:0"), QStringLiteral("chat:reactmsg:0")}) {
    QVERIFY2(targets.contains(name), qPrintable(name + " missing"));
  }

  // System notices are items too, but keep only Copy / Copy full.
  QVERIFY(targets.contains(QStringLiteral("chat:copymsg:2")));
  QVERIFY(targets.contains(QStringLiteral("chat:copyfullmsg:2")));
  QVERIFY(!targets.contains(QStringLiteral("chat:branchmsg:2")));
  QVERIFY(!targets.contains(QStringLiteral("chat:speakmsg:2")));
  QVERIFY(!targets.contains(QStringLiteral("chat:editmsg:2")));
  QVERIFY(!targets.contains(QStringLiteral("chat:reactmsg:2")));

  QGuiApplication::clipboard()->clear();
  QTest::mouseClick(
      view.widget(), Qt::LeftButton, Qt::NoModifier,
      targets.value(QStringLiteral("chat:copymsg:0")).center().toPoint());
  QTest::qWait(20);
  QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("ship it"));
}

void ChatViewTest::detachedChatWindowSharesSnapshotAndComposer() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::DetachedChatWindow window(theme);
  window.resize(900, 700);
  window.show();
  QVERIFY(window.chat_view() != nullptr);
  QVERIFY(window.composer() != nullptr);

  window.SetDraft(QStringLiteral("detached draft"));
  QCOMPARE(window.Draft(), QStringLiteral("detached draft"));

  auto snapshot = SnapshotWithReasoning(false);
  snapshot->status_text = QStringLiteral("Gateway reconnecting");
  window.SetSnapshot(snapshot);
  QTest::qWait(20);
  QVERIFY(window.windowTitle().contains(QStringLiteral("default")));
  QVERIFY(!window.chat_view()->ClickTargets().empty());
  auto* status =
      window.findChild<QLabel*>(QStringLiteral("detachedChatStatus"));
  QVERIFY(status != nullptr);
  QVERIFY(status->isVisible());
  QCOMPARE(status->text(), QStringLiteral("Gateway reconnecting"));

  snapshot->connected = true;
  window.SetSnapshot(snapshot);
  QVERIFY(!status->isVisible());
  QCOMPARE(window.Draft(), QStringLiteral("detached draft"));

  window.SetTheme(hermes::ui::Theme::Dark());
  window.SetProfileName(QStringLiteral("work"));
  QVERIFY(window.windowTitle().contains(QStringLiteral("work")));
}

void ChatViewTest::transcriptTextSelectionCopiesToClipboard() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage user;
  user.role = hermes::ui::MessageRole::kUser;
  user.author = QStringLiteral("You");
  user.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock user_block;
  user_block.kind = hermes::ui::BlockKind::kParagraph;
  user_block.text = QStringLiteral("Hello selectable world.");
  user.blocks.push_back(user_block);
  snapshot->messages.push_back(user);

  hermes::ui::ChatMessage assistant;
  assistant.role = hermes::ui::MessageRole::kAssistant;
  assistant.author = QStringLiteral("Hermes");
  assistant.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock answer;
  answer.kind = hermes::ui::BlockKind::kParagraph;
  answer.text = QStringLiteral("The answer is selectable too.");
  assistant.blocks.push_back(answer);
  snapshot->messages.push_back(assistant);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  QWidget* transcript = view.widget();
  QVERIFY(transcript != nullptr);
  view.SelectAllTextForTest();
  const QString selected = view.SelectedTextForTest();
  QVERIFY2(selected.contains(QStringLiteral("Hello selectable world.")),
           qPrintable(selected));
  QVERIFY2(selected.contains(QStringLiteral("The answer is selectable too.")),
           qPrintable(selected));

  QGuiApplication::clipboard()->clear();
  QTest::keySequence(transcript, QKeySequence::Copy);
  QCOMPARE(QGuiApplication::clipboard()->text(), selected);

  // Drag selection starts on the painted author/body and extends into the
  // answer. The transcript is custom-painted, so this exercises the hit-test
  // path rather than a native text widget.
  QTest::mousePress(transcript, Qt::LeftButton, Qt::NoModifier, QPoint(20, 8));
  QMouseEvent move(QEvent::MouseMove, QPointF(320, 150), QPointF(320, 150),
                   Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(transcript, &move);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier,
                      QPoint(320, 150));
  const QString dragged = view.SelectedTextForTest();
  QVERIFY2(dragged.contains(QStringLiteral("The answer is selectable too.")),
           qPrintable(dragged));

  QGuiApplication::clipboard()->clear();
  QTest::keySequence(transcript, QKeySequence::Copy);
  QCOMPARE(QGuiApplication::clipboard()->text(), dragged);
}

void ChatViewTest::doubleClickDragSelectsWholeWords() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 400);
  view.show();
  view.SetContentMaxWidth(600);

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage answer;
  answer.role = hermes::ui::MessageRole::kAssistant;
  answer.author = QStringLiteral("Hermes");
  answer.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock paragraph;
  paragraph.kind = hermes::ui::BlockKind::kParagraph;
  paragraph.text = QStringLiteral("alpha beta gamma delta");
  answer.blocks.push_back(paragraph);
  snapshot->messages.push_back(answer);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  const auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kParagraph);
  QCOMPARE(rects.size(), std::size_t(1));
  const QRectF text = rects.front().second;
  const QString body = QStringLiteral("alpha beta gamma delta");
  const QFontMetricsF metrics(theme.UiFont(13, QFont::Normal));
  const auto center_of = [&](const QString& word) {
    const int index = body.indexOf(word);
    const qreal x = text.left() + metrics.horizontalAdvance(body.left(index)) +
                    metrics.horizontalAdvance(word) / 2.0;
    return QPointF(x, text.top() + text.height() / 2.0);
  };
  QWidget* transcript = view.widget();

  // A double-click selects the whole word; dragging over the next word then
  // extends the selection a whole word at a time instead of dropping back to
  // a character caret.
  const QPointF alpha = center_of(QStringLiteral("alpha"));
  const QPointF gamma = center_of(QStringLiteral("gamma"));
  QTest::mouseDClick(transcript, Qt::LeftButton, Qt::NoModifier,
                     alpha.toPoint());
  QCOMPARE(view.SelectedTextForTest(), QStringLiteral("alpha"));
  QMouseEvent move(QEvent::MouseMove, gamma, gamma, Qt::NoButton,
                   Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(transcript, &move);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier,
                      gamma.toPoint());
  QCOMPARE(view.SelectedTextForTest(), QStringLiteral("alpha beta gamma"));

  // Dragging back across the original word keeps both ends whole.
  QTest::mouseDClick(transcript, Qt::LeftButton, Qt::NoModifier,
                     gamma.toPoint());
  QCOMPARE(view.SelectedTextForTest(), QStringLiteral("gamma"));
  QMouseEvent reverse(QEvent::MouseMove, alpha, alpha, Qt::NoButton,
                      Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(transcript, &reverse);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier,
                      alpha.toPoint());
  QCOMPARE(view.SelectedTextForTest(), QStringLiteral("alpha beta gamma"));
}

void ChatViewTest::userPromptKeepsListMarkers() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();

  const QString list = QStringLiteral("1. a\n2. b\n- c\n* d");
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage user;
  user.role = hermes::ui::MessageRole::kUser;
  user.author = QStringLiteral("You");
  user.timestamp = QDateTime::currentDateTime();
  user.raw_text = list;
  user.blocks = hermes::ui::ParseMarkdown(list);
  snapshot->messages.push_back(user);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  // The rendered bubble must show the authored markers, not just the parsed
  // list bodies ("a", "b", ...).
  view.SelectAllTextForTest();
  const QString selected = view.SelectedTextForTest();
  QVERIFY2(selected.contains(QStringLiteral("1. a")), qPrintable(selected));
  QVERIFY2(selected.contains(QStringLiteral("2. b")), qPrintable(selected));
  QVERIFY2(selected.contains(QStringLiteral("- c")), qPrintable(selected));
  QVERIFY2(selected.contains(QStringLiteral("* d")), qPrintable(selected));

  // Copy/Edit/Retry read MessageText, so the same source must survive there.
  QString edited;
  view.SetEditMessageHandler([&edited](const hermes::ui::ChatMessage&,
                                       const QString& text) { edited = text; });
  view.TriggerMessageActionForTest(QStringLiteral("edit"), 0);
  QCOMPARE(edited, list);

  // The submit payload carries the prompt verbatim; only outer whitespace is
  // trimmed before this point.
  const QJsonObject params = hermes::ui::BuildPromptSubmitParams(
      QStringLiteral("session"), list, QStringLiteral("default"),
      QStringLiteral("submission"));
  QCOMPARE(params.value(QStringLiteral("text")).toString(), list);
}

void ChatViewTest::transcriptSelectionMatchesVisibleUrl() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(1000, 620);
  view.show();
  view.SetContentMaxWidth(600);
  view.SetSnapshot(SnapshotWithSelectableUrl());
  QTest::qWait(30);

  const auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kParagraph);
  QCOMPARE(rects.size(), std::size_t(1));
  const QRectF text = rects.front().second;
  const QFontMetricsF metrics(theme.UiFont(13, QFont::Normal));
  const QString body = QStringLiteral("Visit pinderlog.com for the sitemap.");
  const int start = body.indexOf(QStringLiteral("pinderlog.com"));
  const int end = start + QStringLiteral("pinderlog.com").size();
  const qreal start_x =
      text.left() + metrics.horizontalAdvance(body.left(start));
  const qreal end_x = text.left() + metrics.horizontalAdvance(body.left(end));
  const qreal y = text.top() + text.height() / 2.0;
  QWidget* transcript = view.widget();
  const QPointF from(start_x + 1, y);
  const QPointF to(end_x, y);
  QTest::mousePress(transcript, Qt::LeftButton, Qt::NoModifier, from.toPoint());
  QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                   Qt::NoModifier);
  QApplication::sendEvent(transcript, &move);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier, to.toPoint());
  QCOMPARE(view.SelectedTextForTest(), QStringLiteral("pinderlog.com"));
  const auto highlights = view.SelectionRectsForTest();
  QCOMPARE(highlights.size(), std::size_t(1));
  QVERIFY2(qAbs(highlights.front().left() - start_x) < 0.75,
           "highlight must begin on the first glyph of the URL");
  QVERIFY2(qAbs(highlights.front().right() - end_x) < 0.75,
           "highlight must end on the last glyph of the URL");

  // A double-click on a domain selects the whole URL, not just the label
  // before the dot.
  const QPointF middle((start_x + end_x) / 2.0, y);
  QTest::mouseDClick(transcript, Qt::LeftButton, Qt::NoModifier,
                     middle.toPoint());
  QCOMPARE(view.SelectedTextForTest(), QStringLiteral("pinderlog.com"));
}

void ChatViewTest::transcriptTableSelectionHighlightsClickedCell() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 500);
  view.show();
  view.SetContentMaxWidth(600);
  view.SetSnapshot(SnapshotWithTable());
  QTest::qWait(30);

  // Select the whole table and find the URL cell. Every cell is its own text
  // block, so its highlight must be offset by the cell's table position; the
  // old code only used the block-local x, painting later cells over the first
  // column.
  view.SelectAllTextForTest();
  const std::vector<QRectF> highlights = view.SelectionRectsForTest();
  QVERIFY(highlights.size() >= 4);
  const auto url_it = std::max_element(
      highlights.begin(), highlights.end(),
      [](const QRectF& a, const QRectF& b) { return a.width() < b.width(); });
  QVERIFY(url_it != highlights.end());
  const QRectF url = *url_it;
  bool saw_left_cell = false;
  for (const QRectF& rect : highlights) {
    if (qAbs(rect.top() - url.top()) < 1.0 && rect.right() <= url.left()) {
      saw_left_cell = true;
      break;
    }
  }
  QVERIFY2(saw_left_cell,
           "table cell highlights must occupy their own columns");

  QWidget* transcript = view.widget();
  const QPointF from(url.left() + 1, url.center().y());
  const QPointF to(url.right() + 8, url.center().y());
  QTest::mousePress(transcript, Qt::LeftButton, Qt::NoModifier, from.toPoint());
  QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                   Qt::NoModifier);
  QApplication::sendEvent(transcript, &move);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier, to.toPoint());
  const QString selected = view.SelectedTextForTest();
  QVERIFY2(selected.contains(QStringLiteral("dev-cron-reminder.com")),
           qPrintable(selected));
  QVERIFY2(!selected.contains(QStringLiteral("Cron-Reminder")),
           qPrintable(selected));
}

void ChatViewTest::transcriptPlainSelectionMatchesVisibleText() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(760, 500);
  view.show();
  view.SetContentMaxWidth(560);
  view.SetSnapshot(SnapshotWithClippedHeader());
  QTest::qWait(30);

  const QString author = QStringLiteral(
      "pinderlog.com followed by a long clipped suffix that must never be "
      "copied from the author header MUST_NOT_COPY");
  const QFont font = theme.UiFont(12, QFont::DemiBold);
  const QFontMetricsF metrics(font);
  // The header starts at the shared content inset and is one line tall.
  const QRectF header(56, 0, 560, 18);
  QString visible;
  for (const QChar ch : author) {
    if (metrics.horizontalAdvance(visible + ch) > header.width()) {
      break;
    }
    visible += ch;
  }
  QVERIFY2(visible != author, "the fixture must actually be clipped");

  QWidget* transcript = view.widget();
  const QPointF from(header.left() + 1, header.center().y());
  const QPointF to(header.right() - 1, header.center().y());
  QTest::mousePress(transcript, Qt::LeftButton, Qt::NoModifier, from.toPoint());
  QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                   Qt::NoModifier);
  QApplication::sendEvent(transcript, &move);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier, to.toPoint());
  QCOMPARE(view.SelectedTextForTest(), visible);
  QVERIFY(
      !view.SelectedTextForTest().contains(QStringLiteral("MUST_NOT_COPY")));

  // Select-all must also stop at the clipped glyphs. The old full-string run
  // made the invisible suffix copyable even though it was never painted.
  view.SelectAllTextForTest();
  QVERIFY(
      !view.SelectedTextForTest().contains(QStringLiteral("MUST_NOT_COPY")));
}

void ChatViewTest::streamingUpdateReusesLayoutAndKeepsSelection() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 620);
  view.show();
  view.SetSnapshot(SnapshotWithStreamingTail(QStringLiteral("First token.")));
  QTest::qWait(30);

  const QRectF first_text = view.MessageBodyRectForTest(0);
  QVERIFY(!first_text.isNull());
  QWidget* transcript = view.widget();
  QVERIFY(transcript != nullptr);
  const QPointF from(first_text.left() + 2, first_text.center().y());
  const QPointF to(first_text.right() - 2, first_text.center().y());
  QTest::mousePress(transcript, Qt::LeftButton, Qt::NoModifier, from.toPoint());
  QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                   Qt::NoModifier);
  QApplication::sendEvent(transcript, &move);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier, to.toPoint());
  const QString selected = view.SelectedTextForTest();
  QVERIFY2(selected.contains(QStringLiteral("Keep this selection")),
           qPrintable(selected));

  auto next =
      SnapshotWithStreamingTail(QStringLiteral("First token. More tokens."));
  next->revision = 2;
  view.SetSnapshot(next);
  QTest::qWait(30);

  // The two unchanged messages must not be re-laid out. Only the streaming
  // tail changes on each publish.
  QCOMPARE(view.LastReusedMessageCountForTest(), 2);
  QCOMPARE(view.SelectedTextForTest(), selected);
  // Their selectable runs are kept as well: rebuilding every run on each
  // token was the reason a long transcript used a full core while streaming.
  QCOMPARE(view.LastSelectableRunsRebuiltMessagesForTest(), 1);
}

void ChatViewTest::promptSubmitTruncationIsExplicit() {
  const QJsonObject ordinary = hermes::ui::BuildPromptSubmitParams(
      QStringLiteral("s1"), QStringLiteral("hello"), QStringLiteral("p"),
      QStringLiteral("sub1"));
  QCOMPARE(ordinary.value(QStringLiteral("session_id")).toString(),
           QStringLiteral("s1"));
  QCOMPARE(ordinary.value(QStringLiteral("text")).toString(),
           QStringLiteral("hello"));
  QCOMPARE(ordinary.value(QStringLiteral("profile")).toString(),
           QStringLiteral("p"));
  QVERIFY(!ordinary.contains(QStringLiteral("queued")));
  // A rewind is `session.mutate operation="rewind"`; submit must never carry
  // the retired truncation parameters (the gateway refuses them as unknown
  // keys, which silently lost every edit and regenerate).
  for (const char* retired :
       {"confirm_truncate", "truncate_before_row_id", "confirm_empty_truncate",
        "confirm_deep_truncate", "truncate_before_user_ordinal",
        "truncate_before_message_id"}) {
    QVERIFY2(!ordinary.contains(QString::fromLatin1(retired)), retired);
  }
  const QJsonObject queued = hermes::ui::BuildPromptSubmitParams(
      QStringLiteral("s1"), QStringLiteral("later"), QString(), QString(),
      true);
  QCOMPARE(queued.value(QStringLiteral("queued")).toBool(), true);
  QVERIFY(!queued.contains(QStringLiteral("profile")));

  const std::vector<qint64> rows = {10, 20, 30};
  const auto first_turn = hermes::ui::ComputePromptTruncation(rows, 10);
  QVERIFY(first_turn.confirm_empty_truncate);
  QVERIFY(first_turn.confirm_deep_truncate);
  const auto middle = hermes::ui::ComputePromptTruncation(rows, 20);
  QVERIFY(!middle.confirm_empty_truncate);
  QVERIFY(middle.confirm_deep_truncate);
  const auto last = hermes::ui::ComputePromptTruncation(rows, 30);
  QVERIFY(!last.confirm_empty_truncate);
  QVERIFY(!last.confirm_deep_truncate);
  const auto missing = hermes::ui::ComputePromptTruncation(rows, 99);
  QVERIFY(!missing.confirm_empty_truncate);
  QVERIFY(!missing.confirm_deep_truncate);

  QCOMPARE(hermes::ui::ComposePinnedPrompt({}, QStringLiteral("plain")),
           QStringLiteral("plain"));
  const QString pinned = hermes::ui::ComposePinnedPrompt(
      {QStringLiteral("first answer"), QStringLiteral("second answer")},
      QStringLiteral("next question"));
  QVERIFY(pinned.startsWith(
      QStringLiteral("Pinned context from earlier replies:")));
  QVERIFY(pinned.contains(QStringLiteral("first answer")));
  QVERIFY(pinned.contains(QStringLiteral("second answer")));
  QVERIFY(pinned.endsWith(QStringLiteral("next question")));
}

void ChatViewTest::transcriptSearchFindsAndWrapsMatches() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();
  auto snapshot = SnapshotWithReasoning(false);
  hermes::ui::ChatMessage second;
  second.role = hermes::ui::MessageRole::kAssistant;
  second.author = QStringLiteral("Hermes");
  second.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock block;
  block.kind = hermes::ui::BlockKind::kParagraph;
  block.text = QStringLiteral("Pricing details are attached.");
  second.blocks.push_back(block);
  snapshot->messages.push_back(second);
  hermes::ui::ChatMessage third;
  third.role = hermes::ui::MessageRole::kUser;
  third.timestamp = QDateTime::currentDateTime();
  hermes::ui::MessageBlock prompt;
  prompt.kind = hermes::ui::BlockKind::kParagraph;
  prompt.text = QStringLiteral("Check the pricing again.");
  third.blocks.push_back(prompt);
  snapshot->messages.push_back(third);
  snapshot->revision = 2;
  view.SetSnapshot(snapshot);
  QTest::qWait(20);

  view.SetSearchQuery(QStringLiteral("PRICING"));
  QCOMPARE(view.SearchMatchCount(), 2);
  QCOMPARE(view.CurrentSearchMatch(), 0);
  view.FindNext();
  QCOMPARE(view.CurrentSearchMatch(), 1);
  view.FindNext();
  QCOMPARE(view.CurrentSearchMatch(), 0);
  view.FindPrevious();
  QCOMPARE(view.CurrentSearchMatch(), 1);

  view.SetSearchQuery(QStringLiteral("no such text"));
  QCOMPARE(view.SearchMatchCount(), 0);
  QCOMPARE(view.CurrentSearchMatch(), -1);
  view.FindNext();
  QCOMPARE(view.CurrentSearchMatch(), -1);
  view.ClearSearch();
  QCOMPARE(view.SearchMatchCount(), 0);

  // A snapshot refresh keeps the query live and re-counts matches.
  view.SetSearchQuery(QStringLiteral("attached"));
  QCOMPARE(view.SearchMatchCount(), 1);
  auto refreshed = std::make_shared<hermes::ui::ProfileSnapshot>(*snapshot);
  refreshed->revision = 3;
  view.SetSnapshot(refreshed);
  QCOMPARE(view.SearchMatchCount(), 1);
}

void ChatViewTest::approvalRendersAsInlineTranscriptCard() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();
  auto snapshot = SnapshotWithReasoning(false);
  snapshot->revision = 2;
  view.SetSnapshot(snapshot);
  QTest::qWait(20);
  QWidget* transcript = view.widget();
  QVERIFY(transcript != nullptr);
  const int without_card = transcript->height();

  hermes::ui::PendingRequest request;
  request.id = QStringLiteral("approval-1");
  request.method = QStringLiteral("approval");
  request.session_id = QStringLiteral("s1");
  request.title = QStringLiteral("Run a shell command");
  request.detail = QStringLiteral("rm -rf build");
  request.choices = {QStringLiteral("once"), QStringLiteral("deny")};
  QString answered_id;
  QJsonObject answer;
  view.SetRequestRespondHandler(
      [&answered_id, &answer](const QString& id, const QJsonObject& result) {
        answered_id = id;
        answer = result;
      });
  view.SetRequest(request);
  QTest::qWait(30);

  auto* card = dynamic_cast<hermes::ui::RequestBar*>(
      transcript->findChild<QWidget*>(QStringLiteral("requestBar")));
  QVERIFY(card != nullptr);
  QVERIFY(card->isVisible());
  QVERIFY(transcript->height() > without_card);
  QVERIFY(card->geometry().top() > 0);
  QVERIFY(card->geometry().bottom() < transcript->height());
  QPushButton* allow = nullptr;
  for (QPushButton* button : card->findChildren<QPushButton*>()) {
    if (button->text() == QStringLiteral("Allow once")) {
      allow = button;
      break;
    }
  }
  QVERIFY(allow != nullptr);
  allow->click();
  QCOMPARE(answered_id, QStringLiteral("approval-1"));
  QCOMPARE(answer.value(QStringLiteral("choice")).toString(),
           QStringLiteral("once"));

  view.ClearRequest();
  QTest::qWait(20);
  QVERIFY(!card->isVisible());
  QCOMPARE(transcript->height(), without_card);
}

void ChatViewTest::clarifyOptionsStackAndWrapInsideCard() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(620, 800);
  view.show();
  auto snapshot = SnapshotWithReasoning(false);
  snapshot->revision = 2;
  view.SetSnapshot(snapshot);
  QTest::qWait(20);

  hermes::ui::PendingRequest request;
  request.id = QStringLiteral("clarify-1");
  request.method = QStringLiteral("clarify");
  request.session_id = QStringLiteral("s1");
  request.title = QStringLiteral("Clarification needed");
  request.detail = QStringLiteral("The agent is waiting for an answer.");
  hermes::ui::ClarifyQuestion question;
  question.qid = QStringLiteral("q1");
  question.question = QStringLiteral("Which deployment target should I use?");
  const QString short_choice = QStringLiteral("Staging only (Recommended)");
  const QString long_choice = QStringLiteral(
      "A much longer option that explains the staging rollout in enough "
      "detail that it has to wrap onto another line instead of widening "
      "the card or being clipped at the right edge");
  question.choices = {short_choice, QStringLiteral("Staging and production"),
                      long_choice};
  request.questions.push_back(question);
  view.SetRequest(request);
  QTest::qWait(40);

  auto* card = dynamic_cast<hermes::ui::RequestBar*>(
      view.widget()->findChild<QWidget*>(QStringLiteral("requestBar")));
  QVERIFY(card != nullptr);
  QVERIFY(card->isVisible());

  QPushButton* short_button = nullptr;
  QPushButton* long_button = nullptr;
  QPushButton* send = nullptr;
  for (QPushButton* button : card->findChildren<QPushButton*>()) {
    if (button->text() == short_choice) {
      short_button = button;
    } else if (button->text() == long_choice) {
      long_button = button;
    } else if (button->text() == QStringLiteral("Send")) {
      send = button;
    }
  }
  QVERIFY(short_button != nullptr);
  QVERIFY(long_button != nullptr);
  QVERIFY(send != nullptr);

  // Choices are full-width rows, stacked vertically, not grid cells.
  QCOMPARE(short_button->width(), long_button->width());
  QVERIFY(long_button->height() > short_button->height());
  QVERIFY(long_button->geometry().top() > short_button->geometry().bottom());

  constexpr int kCardInset = 24;
  constexpr int kCardPadding = 12;
  const int content_left = kCardInset + kCardPadding;
  const int content_right = card->width() - kCardInset - kCardPadding;
  const int long_left = long_button->mapTo(card, QPoint(0, 0)).x();
  const int long_right =
      long_button->mapTo(card, QPoint(long_button->width(), 0)).x();
  QVERIFY(qAbs(long_left - content_left) <= 1);
  QVERIFY(qAbs(long_right - content_right) <= 1);

  // The footer belongs inside the painted card, not past its right edge.
  const int send_right = send->mapTo(card, QPoint(send->width(), 0)).x();
  const int send_bottom = send->mapTo(card, QPoint(0, send->height())).y();
  QVERIFY(send_right <= content_right + 1);
  QVERIFY(send_bottom <= card->height() - 4);

  // A narrower composer must grow the wrapped rows, update the card height,
  // and keep the footer inside the repainted card.
  const int wide_card_height = card->height();
  const int wide_choice_height = long_button->height();
  view.resize(430, 800);
  QTest::qWait(80);
  QVERIFY(card->height() > wide_card_height);
  QVERIFY(long_button->height() > wide_choice_height);
  const int narrow_content_right = card->width() - kCardInset - kCardPadding;
  const int narrow_send_right = send->mapTo(card, QPoint(send->width(), 0)).x();
  const int narrow_send_bottom =
      send->mapTo(card, QPoint(0, send->height())).y();
  QVERIFY(narrow_send_right <= narrow_content_right + 1);
  QVERIFY(narrow_send_bottom <= card->height() - 4);

  view.ClearRequest();
}

void ChatViewTest::connectionCardAnswersTargetsAndContinues() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 700);
  view.show();
  auto snapshot = SnapshotWithReasoning(false);
  snapshot->revision = 5;
  view.SetSnapshot(snapshot);
  QTest::qWait(20);

  hermes::ui::PendingRequest request;
  request.id = QStringLiteral("op-1");
  request.method = QStringLiteral("connection");
  request.session_id = QStringLiteral("s1");
  request.title = QStringLiteral("Connection needed");
  request.detail = QStringLiteral("2 targets · backend-owned state");
  request.revision = 3;
  request.connection.op_id = QStringLiteral("op-1");
  request.connection.seq = 3;
  request.connection.suggested = {QStringLiteral("github")};
  hermes::ui::ConnectionTarget github;
  github.name = QStringLiteral("github");
  github.kind = QStringLiteral("mcp");
  github.action = QStringLiteral("install");
  github.state = QStringLiteral("pending");
  github.detail = QStringLiteral("GitHub MCP");
  github.connect_url = QStringLiteral("https://example.test/oauth");
  github.required_env.push_back(
      hermes::ui::ConnectionEnvField{.name = QStringLiteral("GITHUB_TOKEN"),
                                     .prompt = QStringLiteral("Token"),
                                     .required = true,
                                     .secret = true});
  request.connection.targets.push_back(github);
  hermes::ui::ConnectionTarget slack;
  slack.name = QStringLiteral("slack");
  slack.kind = QStringLiteral("connector");
  slack.action = QStringLiteral("connect");
  slack.state = QStringLiteral("connected");
  request.connection.targets.push_back(slack);

  QString answered_id;
  QJsonObject answer;
  view.SetRequestRespondHandler(
      [&answered_id, &answer](const QString& id, const QJsonObject& result) {
        answered_id = id;
        answer = result;
      });
  view.SetRequest(request);
  QTest::qWait(30);

  auto* card = dynamic_cast<hermes::ui::RequestBar*>(
      view.widget()->findChild<QWidget*>(QStringLiteral("requestBar")));
  QVERIFY(card != nullptr);
  QVERIFY(card->isVisible());
  QStringList labels;
  for (QLabel* label : card->findChildren<QLabel*>()) {
    labels.push_back(label->text());
  }
  QVERIFY(labels.contains(QStringLiteral("github · mcp · pending")));
  QVERIFY(labels.contains(QStringLiteral("slack · connector · connected")));
  QVERIFY(labels.contains(QStringLiteral("Suggested connectors: github")));
  QVERIFY(labels.contains(QStringLiteral("GitHub MCP")) ||
          labels.contains(QStringLiteral("Install the connector")));

  QLineEdit* token = card->findChild<QLineEdit*>();
  QVERIFY(token != nullptr);
  token->setText(QStringLiteral("ghp_x"));

  QPushButton* approve = nullptr;
  QPushButton* cont = nullptr;
  for (QPushButton* button : card->findChildren<QPushButton*>()) {
    if (button->text() == QStringLiteral("Approve")) {
      approve = button;
    } else if (button->text() == QStringLiteral("Continue")) {
      cont = button;
    }
  }
  QVERIFY(approve != nullptr);
  QVERIFY(cont != nullptr);
  approve->click();
  QCOMPARE(answered_id, QStringLiteral("op-1"));
  const QJsonArray targets = answer.value(QStringLiteral("targets")).toArray();
  QCOMPARE(targets.size(), 1);
  QCOMPARE(targets[0].toObject().value(QStringLiteral("name")).toString(),
           QStringLiteral("github"));
  QCOMPARE(targets[0].toObject().value(QStringLiteral("status")).toString(),
           QStringLiteral("approved"));
  QCOMPARE(targets[0]
               .toObject()
               .value(QStringLiteral("env"))
               .toObject()
               .value(QStringLiteral("GITHUB_TOKEN"))
               .toString(),
           QStringLiteral("ghp_x"));

  cont->click();
  QCOMPARE(answer.value(QStringLiteral("settled_by")).toString(),
           QStringLiteral("continue"));
}

void ChatViewTest::connectionCardYieldsToTypedText() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 700);
  view.show();
  auto snapshot = SnapshotWithReasoning(false);
  snapshot->revision = 7;
  view.SetSnapshot(snapshot);
  QTest::qWait(20);

  hermes::ui::PendingRequest request;
  request.id = QStringLiteral("op-target");
  request.method = QStringLiteral("connection");
  request.session_id = QStringLiteral("s1");
  request.title = QStringLiteral("Connection needed");
  request.revision = 2;
  request.connection.op_id = QStringLiteral("op-target");
  request.connection.seq = 2;
  hermes::ui::ConnectionTarget github;
  github.name = QStringLiteral("github");
  github.kind = QStringLiteral("connector");
  github.action = QStringLiteral("connect");
  github.state = QStringLiteral("pending");
  request.connection.targets.push_back(github);

  QString answered_id;
  QJsonObject answer;
  view.SetRequestRespondHandler(
      [&answered_id, &answer](const QString& id, const QJsonObject& result) {
        answered_id = id;
        answer = result;
      });
  view.SetRequest(request);
  QTest::qWait(20);
  QVERIFY(view.HasConnectionRequest());
  QVERIFY(!view.AnswerConnectionDisplay(QStringLiteral("hello")));
  QVERIFY(view.ContinueConnection());
  QCOMPARE(answered_id, QStringLiteral("op-target"));
  QCOMPARE(answer.value(QStringLiteral("settled_by")).toString(),
           QStringLiteral("continue"));
  QVERIFY(!answer.contains(QStringLiteral("said")));
}

void ChatViewTest::connectionDisplayCardUsesComposerText() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 700);
  view.show();
  auto snapshot = SnapshotWithReasoning(false);
  snapshot->revision = 6;
  view.SetSnapshot(snapshot);
  QTest::qWait(20);

  hermes::ui::PendingRequest request;
  request.id = QStringLiteral("op-display");
  request.method = QStringLiteral("connection");
  request.session_id = QStringLiteral("s1");
  request.title = QStringLiteral("Connector directory");
  request.revision = 1;
  request.connection.op_id = QStringLiteral("op-display");
  request.connection.seq = 1;
  request.connection.suggested = {QStringLiteral("github"),
                                  QStringLiteral("notion")};
  QString answered_id;
  QJsonObject answer;
  view.SetRequestRespondHandler(
      [&answered_id, &answer](const QString& id, const QJsonObject& result) {
        answered_id = id;
        answer = result;
      });
  view.SetRequest(request);
  QTest::qWait(20);
  QVERIFY(view.AnswerConnectionDisplay(QStringLiteral("  use github  ")));
  QCOMPARE(answered_id, QStringLiteral("op-display"));
  QCOMPARE(answer.value(QStringLiteral("said")).toString(),
           QStringLiteral("use github"));
  QCOMPARE(answer.value(QStringLiteral("settled_by")).toString(),
           QStringLiteral("continue"));
  QVERIFY(!view.AnswerConnectionDisplay(QString()));
}

void ChatViewTest::reactionFooterAddsTranscriptHeight() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(800, 600);
  view.show();

  auto snapshot = SnapshotWithReasoning(false);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);
  const int without_reactions = view.widget()->height();

  snapshot->revision = 2;
  snapshot->messages.front().reactions.push_back(hermes::ui::ChatReaction{
      .emoji = QStringLiteral("👍"), .author = QStringLiteral("you")});
  view.SetSnapshot(snapshot);
  QTest::qWait(30);
  QVERIFY(view.widget()->height() > without_reactions);
}

void ChatViewTest::sessionSwitchScrollsToLatestReply() {
  hermes::ui::ChatView view(hermes::ui::Theme::Light());
  view.resize(760, 420);
  view.show();

  view.SetSnapshot(LongSessionSnapshot(QStringLiteral("session-a"), 1));
  QTest::qWait(30);
  QScrollBar* bar = view.verticalScrollBar();
  QVERIFY(bar->maximum() > 0);

  // Leave the old conversation near the top, as if the user had scrolled back
  // to re-read it. Switching sessions must still land on the newest reply.
  bar->setValue(0);
  view.SetSnapshot(LongSessionSnapshot(QStringLiteral("session-b"), 2));
  QTest::qWait(30);
  QCOMPARE(bar->value(), bar->maximum());
}

void ChatViewTest::streamingPinsLatestUntilTheReaderScrollsAway() {
  hermes::ui::ChatView view(hermes::ui::Theme::Light());
  view.resize(760, 420);
  view.show();

  view.SetSnapshot(LongSessionSnapshot(QStringLiteral("session-a"), 1));
  QTest::qWait(30);
  QScrollBar* bar = view.verticalScrollBar();
  QVERIFY(bar->maximum() > 400);
  QCOMPARE(bar->value(), bar->maximum());
  QVERIFY(view.FollowsLatest());
  // Nothing to jump to while the newest line is already on screen.
  QVERIFY(!view.JumpToLatestVisible());

  // A streaming reply grows the transcript one publish at a time. While the
  // reader is at the bottom the view follows every publish, without waiting
  // for another event-loop turn to notice the new height.
  auto streaming = LongSessionSnapshot(QStringLiteral("session-a"), 2);
  streaming->messages.back().streaming = true;
  streaming->messages.back().blocks.back().text += QString(600, QChar('y'));
  view.SetSnapshot(streaming);
  QCOMPARE(bar->value(), bar->maximum());
  QVERIFY(!view.JumpToLatestVisible());

  // Publishing also queues a follow for the next loop turn, for heights that
  // land late. The reader wheels up before that turn runs, so the pending
  // follow has to be dropped instead of yanking them back to the bottom.
  const int wheel_from = bar->value();
  const QPoint centre = view.viewport()->rect().center();
  const QPointF global_centre(view.viewport()->mapToGlobal(centre));
  QWheelEvent wheel(QPointF(centre), global_centre, QPoint(), QPoint(0, 120),
                    Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
  QApplication::sendEvent(view.viewport(), &wheel);
  QTest::qWait(10);
  QVERIFY2(bar->value() < wheel_from,
           "a pending follow must not undo the reader's scroll");
  QVERIFY(!view.FollowsLatest());
  QVERIFY(view.JumpToLatestVisible());
  const int paused = bar->value();
  QTest::qWait(30);
  QCOMPARE(bar->value(), paused);

  // Growth keeps the reader's own offset while the pill is up.
  auto more = LongSessionSnapshot(QStringLiteral("session-a"), 3);
  more->messages.back().streaming = true;
  more->messages.back().blocks.back().text += QString(600, QChar('z'));
  view.SetSnapshot(more);
  QTest::qWait(30);
  QCOMPARE(bar->value(), paused);
  QVERIFY(view.JumpToLatestVisible());
  QVERIFY(bar->maximum() > paused);

  // The pill is a round target that sits over the transcript, clear of the
  // composer edge.
  const QRect pill = view.JumpToLatestRectForTest();
  const QRect area = view.viewport()->rect();
  QVERIFY(area.contains(pill));
  QCOMPARE(pill.width(), pill.height());
  QVERIFY(pill.bottom() < area.bottom());

  // Scrolling back down by hand re-pins the transcript: following is the
  // reader's position, not a mode they have to remember to switch on.
  bar->setValue(bar->maximum());
  QVERIFY(view.FollowsLatest());
  QVERIFY(!view.JumpToLatestVisible());

  // Scrolled away again, the pill returns to the newest line and resumes
  // following it.
  view.ScrollToTop();
  QVERIFY(!view.FollowsLatest());
  QVERIFY(view.JumpToLatestVisible());
  QVERIFY(bar->value() < bar->maximum());
  view.ClickJumpToLatestForTest();
  QCOMPARE(bar->value(), bar->maximum());
  QVERIFY(view.FollowsLatest());
  QVERIFY(!view.JumpToLatestVisible());

  // Opening another conversation is an explicit jump to its latest turn, even
  // from a reader who had scrolled up in the previous one.
  view.ScrollToTop();
  auto other = LongSessionSnapshot(QStringLiteral("session-b"), 4);
  view.SetSnapshot(other);
  QTest::qWait(30);
  QCOMPARE(bar->value(), bar->maximum());
  QVERIFY(view.FollowsLatest());
}

void ChatViewTest::markdownLinkifiesBareUrls() {
  const QString html = hermes::ui::InlineHtml(QStringLiteral(
      "Docs at https://example.com/a?b=1. Or www.example.org, plus main.cc."));
  QVERIFY2(
      html.contains(QStringLiteral("<a href=\"https://example.com/a?b=1\"")),
      qPrintable(html));
  // The sentence's full stop stays outside the anchor.
  QVERIFY2(html.contains(QStringLiteral(">https://example.com/a?b=1</a>")),
           qPrintable(html));
  QVERIFY2(html.contains(QStringLiteral("<a href=\"https://www.example.org\"")),
           qPrintable(html));
  // A file name in prose is not a URL.
  QVERIFY2(!html.contains(QStringLiteral("href=\"main.cc\"")),
           qPrintable(html));
  // An inline code span keeps its own styling, URL or not.
  const QString code = hermes::ui::InlineHtml(
      QStringLiteral("Run `https://code.example/x` now"));
  QVERIFY2(!code.contains(QStringLiteral("<a ")), qPrintable(code));
  // Explicit markdown links still win over the bare-URL scan.
  const QString linked =
      hermes::ui::InlineHtml(QStringLiteral("[Docs](https://docs.example/y)"));
  QVERIFY2(linked.contains(QStringLiteral("href=\"https://docs.example/y\"")),
           qPrintable(linked));
  QVERIFY2(linked.contains(QStringLiteral(">Docs</a>")), qPrintable(linked));
}

void ChatViewTest::transcriptLinksOpenInBrowser() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(1000, 620);
  view.show();
  view.SetContentMaxWidth(600);
  QStringList opened;
  view.SetOpenUrlHandler(
      [&opened](const QString& url) { opened.push_back(url); });
  view.SetSnapshot(SnapshotWithLinks());
  QTest::qWait(30);

  const auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kParagraph);
  QCOMPARE(rects.size(), std::size_t(1));
  const QRectF text = rects.front().second;
  const QFontMetricsF metrics(theme.UiFont(13, QFont::Normal));
  const qreal y = text.top() + text.height() / 2.0;
  // Rendered text: "Open the docs or https://bare.example/x for the list."
  const QString rendered =
      QStringLiteral("Open the docs or https://bare.example/x for the list.");
  QWidget* transcript = view.widget();

  const QPointF anchor_point(
      text.left() + metrics.horizontalAdvance(QStringLiteral("Open the ")) +
          metrics.horizontalAdvance(QStringLiteral("docs")) / 2.0,
      y);
  const QPointF bare_point(
      text.left() +
          metrics.horizontalAdvance(QStringLiteral("Open the docs or ")) +
          metrics.horizontalAdvance(QStringLiteral("https://bare.example/x")) /
              2.0,
      y);

  // Hit testing agrees with what the renderer coloured as a link.
  QCOMPARE(view.LinkAtForTest(anchor_point),
           QStringLiteral("https://example.com/docs"));
  QCOMPARE(view.LinkAtForTest(bare_point),
           QStringLiteral("https://bare.example/x"));
  QVERIFY(view.LinkAtForTest(QPointF(text.left() + 6, y)).isEmpty());

  // Hover: the pointer changes to a hand and the tooltip names the target.
  QMouseEvent hover(QEvent::MouseMove, anchor_point, anchor_point, Qt::NoButton,
                    Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(transcript, &hover);
  QCOMPARE(transcript->cursor().shape(), Qt::PointingHandCursor);
  QCOMPARE(transcript->toolTip(), QStringLiteral("https://example.com/docs"));
  QMouseEvent away(QEvent::MouseMove, QPointF(text.left() + 6, y),
                   QPointF(text.left() + 6, y), Qt::NoButton, Qt::NoButton,
                   Qt::NoModifier);
  QApplication::sendEvent(transcript, &away);
  QVERIFY(transcript->cursor().shape() != Qt::PointingHandCursor);

  // A click follows the link, once, for both shapes.
  QTest::mouseClick(transcript, Qt::LeftButton, Qt::NoModifier,
                    anchor_point.toPoint());
  QTest::qWait(10);
  QTest::mouseClick(transcript, Qt::LeftButton, Qt::NoModifier,
                    bare_point.toPoint());
  QTest::qWait(10);
  QCOMPARE(opened, (QStringList{QStringLiteral("https://example.com/docs"),
                                QStringLiteral("https://bare.example/x")}));

  // Dragging out of a link selects text instead of opening it.
  const QPointF to(text.left() + metrics.horizontalAdvance(rendered), y);
  QTest::mousePress(transcript, Qt::LeftButton, Qt::NoModifier,
                    anchor_point.toPoint());
  QMouseEvent drag(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                   Qt::NoModifier);
  QApplication::sendEvent(transcript, &drag);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier, to.toPoint());
  QCOMPARE(opened.size(), 2);
  QVERIFY(!view.SelectedTextForTest().trimmed().isEmpty());

  // Links inside a table cell are clickable too: scan the laid-out table for
  // the first point that reports a link and follow it.
  const auto tables = view.BlockRectsForTest(hermes::ui::BlockKind::kTable);
  QCOMPARE(tables.size(), std::size_t(1));
  const QRectF table_rect = tables.front().first;
  QPointF cell_point;
  QString cell_url;
  for (qreal probe_y = table_rect.top() + 2;
       probe_y < table_rect.bottom() && cell_url.isEmpty(); probe_y += 2) {
    for (qreal probe_x = table_rect.left() + 2; probe_x < table_rect.right();
         probe_x += 3) {
      const QPointF probe(probe_x, probe_y);
      const QString hit = view.LinkAtForTest(probe);
      if (!hit.isEmpty()) {
        cell_point = probe;
        cell_url = hit;
        break;
      }
    }
  }
  QCOMPARE(cell_url, QStringLiteral("https://lgsparepart.com.au"));
  QTest::mouseClick(transcript, Qt::LeftButton, Qt::NoModifier,
                    cell_point.toPoint());
  QTest::qWait(10);
  QCOMPARE(opened.size(), 3);
  QCOMPARE(opened.back(), QStringLiteral("https://lgsparepart.com.au"));
}

void ChatViewTest::caretAnimatesOnlyWhileStreaming() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 620);
  view.show();

  // A finished transcript has no caret to blink, so the timer never ticks.
  view.SetSnapshot(SnapshotWithDisplayBlocks());
  QTest::qWait(20);
  QVERIFY2(!view.IsCaretAnimatingForTest(),
           "an idle transcript must not repaint itself");

  // A streaming reply brings the blink back; the preference still mutes it.
  auto streaming = SnapshotWithReasoning(true);
  streaming->revision = 2;
  view.SetSnapshot(streaming);
  QTest::qWait(20);
  QVERIFY(view.IsCaretAnimatingForTest());
  view.SetAnimationsEnabled(false);
  QVERIFY(!view.IsCaretAnimatingForTest());
  view.SetAnimationsEnabled(true);
  QVERIFY(view.IsCaretAnimatingForTest());

  // The turn finishing stops the timer again.
  auto settled = SnapshotWithReasoning(false);
  settled->revision = 3;
  view.SetSnapshot(settled);
  QTest::qWait(20);
  QVERIFY2(!view.IsCaretAnimatingForTest(),
           "a settled turn must stop the blink");
}

void ChatViewTest::transcriptPaintsOnlyTheVisibleBand() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 620);
  view.show();
  view.SetSnapshot(LongSessionSnapshot(QStringLiteral("session-a"), 1));
  QTest::qWait(30);
  QVERIFY(view.widget()->height() > view.viewport()->height() * 3);

  // A full-widget repaint (what a bare update() does for a tall scrolled
  // widget) marks the whole transcript dirty; only the messages inside the
  // viewport may be painted.
  view.widget()->repaint(view.widget()->rect());
  QTest::qWait(30);
  const int painted = view.LastPaintedMessageCountForTest();
  QVERIFY2(painted > 0, "the viewport band must still paint");
  QVERIFY2(painted < 12,
           qPrintable(QStringLiteral("a full repaint painted %1 of 24 messages")
                          .arg(painted)));

  // Scrolled to the middle, the band moves with the viewport.
  view.verticalScrollBar()->setValue(view.verticalScrollBar()->maximum() / 2);
  QTest::qWait(30);
  view.widget()->repaint(view.widget()->rect());
  QTest::qWait(30);
  QVERIFY(view.LastPaintedMessageCountForTest() < 12);
}

void ChatViewTest::documentsClipToTheViewportWithoutLosingInk() {
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  message.reasoning = QString(4000, QLatin1Char('r'));
  hermes::ui::MessageBlock block;
  block.kind = hermes::ui::BlockKind::kParagraph;
  block.text = QStringLiteral("Visible answer.");
  message.blocks.push_back(block);
  snapshot->messages.push_back(message);

  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(700, 480);
  view.show();
  view.SetReasoningCollapsedByDefault(false);
  view.SetSnapshot(snapshot);
  QTest::qWait(40);

  // Documents are clipped to the exposed band before they draw. An empty clip
  // would paint the transcript blank, so prove the text still leaves ink.
  const QImage shot = view.grab().toImage();
  int ink = 0;
  for (int y = 0; y < shot.height(); ++y) {
    for (int x = 0; x < shot.width(); ++x) {
      if (qGray(shot.pixel(x, y)) < 200) {
        ++ink;
      }
    }
  }
  QVERIFY2(ink > 500,
           qPrintable(QStringLiteral("only %1 ink pixels").arg(ink)));
}

void ChatViewTest::tableTextIsSelectableAcrossCells() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(900, 620);
  view.show();
  view.SetContentMaxWidth(600);

  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 30));
  hermes::ui::MessageBlock table;
  table.kind = hermes::ui::BlockKind::kTable;
  table.detail = QStringLiteral(
      "<table cellspacing='0' cellpadding='0' width='100%' "
      "style='border-collapse:collapse;'>"
      "<tr><th align='left' style='padding:6px 9px;'>Check</th>"
      "<th align='left' style='padding:6px 9px;'>Result</th></tr>"
      "<tr><td align='left' style='padding:6px 9px;'>Install</td>"
      "<td align='left' style='padding:6px 9px;'>build 117 shipped</td></tr>"
      "<tr><td align='left' style='padding:6px 9px;'>Signature</td>"
      "<td align='left' style='padding:6px 9px;'>verified ok</td></tr>"
      "</table>");
  message.blocks.push_back(table);
  snapshot->messages.push_back(message);
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  const auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kTable);
  QCOMPARE(rects.size(), std::size_t(1));
  const QRectF text = rects.front().second;
  // QTextDocumentLayout::hitTest() reports the first cell's block start for
  // points deeper in a table, so dragging past it selected nothing. Start in
  // the header and drag down into the last row's second column.
  QWidget* transcript = view.widget();
  const QPointF from(text.left() + 12, text.top() + 14);
  const QPointF to(text.left() + text.width() - 40,
                   text.top() + text.height() - 14);
  QTest::mousePress(transcript, Qt::LeftButton, Qt::NoModifier, from.toPoint());
  QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                   Qt::NoModifier);
  QApplication::sendEvent(transcript, &move);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier, to.toPoint());

  const QString selected = view.SelectedTextForTest();
  QVERIFY2(selected.contains(QStringLiteral("Check")), qPrintable(selected));
  QVERIFY2(selected.contains(QStringLiteral("Result")), qPrintable(selected));
  QVERIFY2(selected.contains(QStringLiteral("build 117 shipped")),
           qPrintable(selected));
  QVERIFY2(selected.contains(QStringLiteral("verified ok")),
           qPrintable(selected));
  // Qt puts U+FDD0 between cells; a copied table must read as separate lines,
  // not as one run-on word and not with invisible boundary characters.
  QVERIFY2(!selected.contains(QChar(0xFDD0)), qPrintable(selected));
  QVERIFY2(!selected.contains(QChar(0xFDD1)), qPrintable(selected));
  QVERIFY2(!selected.contains(QStringLiteral("CheckResult")),
           qPrintable(selected));
  QVERIFY2(selected.contains(QStringLiteral("Install\nbuild 117 shipped")),
           qPrintable(selected));
  QVERIFY2(view.SelectionRectsForTest().size() >= 3,
           "each selected table cell must paint its own highlight");
}

void ChatViewTest::selectionStillPaintsAfterIncrementalSnapshotUpdate() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(1000, 900);
  view.show();
  view.SetContentMaxWidth(700);

  const auto build = [](int revision, int paragraphs) {
    auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
    snapshot->name = QStringLiteral("default");
    snapshot->label = QStringLiteral("default");
    snapshot->revision = revision;
    hermes::ui::ChatMessage user;
    user.role = hermes::ui::MessageRole::kUser;
    user.author = QStringLiteral("User");
    user.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 30));
    hermes::ui::MessageBlock question;
    question.kind = hermes::ui::BlockKind::kParagraph;
    question.text = QStringLiteral("Which text can be selected?");
    user.blocks.push_back(question);
    snapshot->messages.push_back(user);
    hermes::ui::ChatMessage answer;
    answer.role = hermes::ui::MessageRole::kAssistant;
    answer.author = QStringLiteral("Hermes");
    answer.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 31));
    for (int index = 0; index < paragraphs; ++index) {
      hermes::ui::MessageBlock block;
      block.kind = hermes::ui::BlockKind::kParagraph;
      block.text = QStringLiteral(
                       "Paragraph %1 fills the transcript so the "
                       "last line sits far from the top.")
                       .arg(index);
      answer.blocks.push_back(block);
    }
    snapshot->messages.push_back(answer);
    return snapshot;
  };

  view.SetSnapshot(build(1, 30));
  QTest::qWait(20);
  // Hovering builds the selectable-run cache; without a built cache the next
  // snapshot would simply invalidate it and never reach the incremental path.
  view.LinkAtForTest(QPointF(60, 60));
  // The next snapshot only appends to the tail, which takes the incremental
  // selectable-runs path. That path must record one offset per message (user
  // and system messages included) and refuse to reuse a table that does not
  // match the message count: slicing `runs` at a stale offset re-appends runs
  // instead of replacing them, leaving the list out of top-to-bottom order so
  // the band search paints no highlight for a selection far down the document.
  view.SetSnapshot(build(2, 31));
  QTest::qWait(20);

  const auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kParagraph);
  QCOMPARE(rects.size(), std::size_t(31));
  // Select a paragraph that exists in both snapshots, far enough down that the
  // highlight's repaint band excludes the top of the document.
  const QRectF middle = rects.at(10).second;
  QWidget* transcript = view.widget();
  const QPointF from(middle.left() + 8, middle.top() + 10);
  const QPointF to(middle.left() + 280, middle.top() + 10);
  QTest::mousePress(transcript, Qt::LeftButton, Qt::NoModifier, from.toPoint());
  QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                   Qt::NoModifier);
  QApplication::sendEvent(transcript, &move);
  QTest::mouseRelease(transcript, Qt::LeftButton, Qt::NoModifier, to.toPoint());

  const QString selected = view.SelectedTextForTest();
  QVERIFY2(selected.contains(QStringLiteral("aragraph 10 fills")),
           qPrintable(selected));
  const std::vector<QRectF> highlights = view.SelectionRectsForTest();
  QVERIFY(!highlights.empty());
  // Repaint only the highlight's own band, the way a selection drag does:
  // a full-widget repaint hides an unsorted run list behind a linear sweep.
  transcript->repaint(
      highlights.front().toAlignedRect().adjusted(-4, -4, 4, 4));
  QVERIFY2(view.LastPaintedSelectionRectCountForTest() > 0,
           "the selection exists in state but its band painted no highlight");
}

void ChatViewTest::markdownLinkifiesMediaTags() {
  const QString report = QStringLiteral(
      "/Volumes/Backup/Obsidian/Default/SSC/2026-12-27/"
      "BILLION-RESEARCH-REPORT-2026-12-27.md");
  const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(report));
  const QString html =
      hermes::ui::InlineHtml(QStringLiteral("Report ready.\nMEDIA:") + report);
  QVERIFY2(html.contains(QStringLiteral("href=\"#media:%1\"").arg(encoded)),
           qPrintable(html));
  QVERIFY2(html.contains(QStringLiteral(
               ">File: BILLION-RESEARCH-REPORT-2026-12-27.md</a>")),
           qPrintable(html));
  QCOMPARE(hermes::ui::MediaPathFromHref(QStringLiteral("#media:") + encoded),
           report);

  // Bare, spaced, quoted and bold tags all name the file their extension says.
  QVERIFY(hermes::ui::InlineHtml(QStringLiteral("MEDIA:/tmp/plot.png"))
              .contains(QStringLiteral(">Image: plot.png</a>")));
  QVERIFY(hermes::ui::InlineHtml(QStringLiteral("MEDIA: /tmp/voice.ogg"))
              .contains(QStringLiteral(">Audio: voice.ogg</a>")));
  QVERIFY(hermes::ui::InlineHtml(QStringLiteral("MEDIA: /tmp/demo clip.mp4"))
              .contains(QStringLiteral(">Video: demo clip.mp4</a>")));
  QVERIFY(hermes::ui::InlineHtml(QStringLiteral("**MEDIA: /tmp/summary.pptx**"))
              .contains(QStringLiteral(">File: summary.pptx</a></b>")));
  QVERIFY(hermes::ui::InlineHtml(
              QStringLiteral("MEDIA:\"/tmp/generated/contract draft.docx\""))
              .contains(QStringLiteral(">File: contract draft.docx</a>")));

  // Sentence punctuation stays prose; a non-path, a code span and a tag inside
  // a word are not links.
  const QString prose = hermes::ui::InlineHtml(
      QStringLiteral("Open MEDIA:/tmp/notes.md. Thanks"));
  QVERIFY2(prose.contains(QStringLiteral(">File: notes.md</a>. Thanks")),
           qPrintable(prose));
  QVERIFY(!hermes::ui::InlineHtml(QStringLiteral("MEDIA:...")).contains("<a "));
  QVERIFY(!hermes::ui::InlineHtml(QStringLiteral("xMEDIA:/tmp/notes.md"))
               .contains("<a "));
  // Replies wrap the tag in inline code too: the tag still delivers the file,
  // while ordinary code keeps its code style.
  const QString coded =
      hermes::ui::InlineHtml(QStringLiteral("Live shot `MEDIA:/tmp/shot.png`"));
  QVERIFY2(coded.contains(QStringLiteral(">Image: shot.png</a>")),
           qPrintable(coded));
  QVERIFY(!coded.contains(QStringLiteral("<span style")));
  QVERIFY(hermes::ui::InlineHtml(QStringLiteral("Run `ls /tmp` now"))
              .contains(QStringLiteral("<span style")));
}

void ChatViewTest::transcriptMediaLinksFollowDeliveredFile() {
  const QString report = QStringLiteral(
      "/Volumes/Backup/Obsidian/Default/SSC/2026-12-27/"
      "BILLION-RESEARCH-REPORT-2026-12-27.md");
  auto snapshot = std::make_shared<hermes::ui::ProfileSnapshot>();
  snapshot->name = QStringLiteral("default");
  snapshot->label = QStringLiteral("default");
  snapshot->revision = 1;
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime(QDate(2026, 1, 2), QTime(10, 30));
  hermes::ui::MessageBlock paragraph;
  paragraph.kind = hermes::ui::BlockKind::kParagraph;
  paragraph.text = QStringLiteral("Your report is ready.\nMEDIA:") + report;
  message.blocks.push_back(paragraph);
  snapshot->messages.push_back(message);

  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ChatView view(theme);
  view.resize(1000, 620);
  view.show();
  view.SetContentMaxWidth(600);
  QStringList opened;
  view.SetOpenUrlHandler(
      [&opened](const QString& url) { opened.push_back(url); });
  view.SetSnapshot(snapshot);
  QTest::qWait(30);

  const auto rects = view.BlockRectsForTest(hermes::ui::BlockKind::kParagraph);
  QCOMPARE(rects.size(), std::size_t(1));
  const QRectF text = rects.front().second;
  QPointF link_point;
  QString link;
  for (qreal y = text.top() + 2; y < text.bottom() && link.isEmpty(); y += 2) {
    for (qreal x = text.left() + 2; x < text.right(); x += 3) {
      const QString hit = view.LinkAtForTest(QPointF(x, y));
      if (hit.startsWith(QStringLiteral("#media:"))) {
        link_point = QPointF(x, y);
        link = hit;
        break;
      }
    }
  }
  QVERIFY2(!link.isEmpty(), "the MEDIA: path is not a link");
  QCOMPARE(hermes::ui::MediaPathFromHref(link), report);

  // Hover points at the file and names the path, never the encoded href.
  QWidget* transcript = view.widget();
  QMouseEvent hover(QEvent::MouseMove, link_point, link_point, Qt::NoButton,
                    Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(transcript, &hover);
  QCOMPARE(transcript->cursor().shape(), Qt::PointingHandCursor);
  QCOMPARE(transcript->toolTip(), report);

  // A click hands the media href to the shell once.
  QTest::mouseClick(transcript, Qt::LeftButton, Qt::NoModifier,
                    link_point.toPoint());
  QTest::qWait(10);
  QCOMPARE(opened.size(), 1);
  QCOMPARE(hermes::ui::MediaPathFromHref(opened.front()), report);
}

QTEST_MAIN(ChatViewTest)

#include "chat_view_test.moc"
