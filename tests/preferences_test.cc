// Copyright 2026 The Hermes Qt Spike Authors.

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCompleter>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHeaderView>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QSvgWidget>
#include <QTabWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTextEdit>
#include <QToolButton>
#include <QTreeView>
#include <QWebSocket>
#include <QWebSocketServer>
#include <QtTest>
#if defined(__APPLE__)
#include <malloc/malloc.h>
#endif
#include <utility>
#include <vector>

#include "src/artifacts.h"
#include "src/audio_data_url.h"
#include "src/browser_automation.h"
#include "src/cache_store.h"
#include "src/composer.h"
#include "src/composer_history.h"
#include "src/digest.h"
#include "src/flow_layout.h"
#include "src/input_cache.h"
#include "src/message_history.h"
#include "src/model.h"
#include "src/model_visibility.h"
#include "src/native_prefs.h"
#include "src/notification_nav.h"
#include "src/notification_prefs.h"
#include "src/notification_text.h"
#include "src/pending_prompt_tracker.h"
#include "src/preferences_dialog.h"
#include "src/profile_selection.h"
#include "src/project_appearance.h"
#include "src/project_dialog.h"
#include "src/projects.h"
#include "src/prompt_history_dialog.h"
#include "src/prompt_submit.h"
#include "src/right_rail.h"
#include "src/session_search_bar.h"
#include "src/session_transfer.h"
#include "src/session_usage.h"
#include "src/status_bar.h"
#include "src/subagents.h"
#include "src/terminal_widget.h"
#include "src/todo_state.h"
#include "src/turn_outcome.h"

namespace {

hermes::ui::ProfileSnapshot Snapshot() {
  hermes::ui::ProfileSnapshot snapshot;
  snapshot.label = QStringLiteral("default");
  snapshot.gateway_version = QStringLiteral("test");
  snapshot.provider = QStringLiteral("p1");
  snapshot.model = QStringLiteral("m1");
  snapshot.reasoning_effort = QStringLiteral("medium");
  hermes::ui::ModelProvider provider;
  provider.name = QStringLiteral("Provider One");
  provider.slug = QStringLiteral("p1");
  provider.models = {QStringLiteral("m1"), QStringLiteral("m2")};
  snapshot.model_providers = {provider};
  return snapshot;
}

bool ExpandRailSection(hermes::ui::RightRail& rail, const QString& id) {
  auto* header = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailSection_%1").arg(id));
  if (header == nullptr) {
    return false;
  }
  if (!header->property("expanded").toBool()) {
    header->click();
  }
  return header->property("expanded").toBool();
}

}  // namespace

// The desktop contract is the model-settings/model-pill/reasoning-pill test
// set. These native cases prove the same values travel through the dialogs and
// composer controls instead of merely existing in the widget tree.
class PreferencesTest : public QObject {
  Q_OBJECT

 private slots:
  void applyEmitsTheSelectedRoute();
  void composerControlsExposeTheSameRoute();
  void composerStretchesAndGrowsWithMultilineInput();
  void composerCapsHeightAndScrollsLongPrompt();
  void composerLargePasteBecomesTempAttachment();
  void composerHistoryBrowsesAndRestoresDraft();
  void composerHistorySkipsControlFramesAndUnwrapsSteers();
  void composerTokenMeterFormatsContextUsage();
  void composerExpandsStatusLineWhileRunning();
  void selectedTurnRunningFallsBackToStreaming();
  void composerQueuedStatusOpensReview();
  void statusBarShowsUsageInFooter();
  void composerLiveVoiceStateAndPinnedPill();
  void composerSteersQueuesAndPastesImages();
  void sessionUsageMergesNestedAndLegacyFrames();
  void sessionImportAcceptsBareAndWrappedShapes();
  void composerMentionsCompletePathsAndPromoteRefs();
  void notificationPolicyMatchesDesktopAttentionRules();
  void notificationPromptSummaryKeepsTheOpeningPrompt();
  void clickedNotificationFindsItsChatThenProjectThenProfile();
  void turnOutcomeSeparatesSyncErrorsFromTurnFailures();
  void startedAdmissionOwnsRunStatus();
  void settledStopOwnsTheStatus();
  void cancelledTurnTailIsDiscarded();
  void completionTransitionFollowsItsSession();
  void backgroundTurnCompletionQueuesOneNoticePerTurn();
  void runningSessionIdsIncludeBackgroundTurns();
  void subagentEventsBuildALiveDelegationTree();
  void audioDataUrlDecodesSpeechAndRejectsJunk();
  void attachmentAttachRpcMatchesMediaType();
  void visibleUserPromptStripsAttachmentTransport();
  void rightRailShowsContextAgentsAndArtifacts();
  void rightRailSteersAndStopsLiveAgents();
  void rightRailPreviewsArtifactText();
  void rightRailKeepsArtifactScrollAcrossSnapshots();
  void rightRailProjectGitTerminalPanes();
  void rightRailMultipleProjectGitPanes();
  void rightRailCollapsesRepositoriesAndBadgesChanges();
  void rightRailStagesUnstagesAndIgnoresFiles();
  void flowLayoutWrapsRowsAtNarrowWidths();
  void artifactDetectionAndNamingMatchDesktop();
  void rightRailBrowsesGeneratedArtifactVersions();
  void rightRailRendersHtmlArtifactAndSource();
  void rightRailPreviewsGeneratedMarkdownInSidebar();
  void rightRailShowsTodoTimelineAndFiltersPrompts();
  void sessionSearchBarFindsAndOpensSessions();
  void modelVisibilityFiltersPickerAndPersists();
  void modelVisibilityProviderToggleSelectsGroup();
  void modelVisibilityRefreshRebuildsInPlace();
  void projectsParseListTreeAndMutators();
  void promptHistoryEditsQueuedAndSteeredEntries();
  void promptHistorySendsLocalAndServerQueuesAsNewPrompts();
  void promptHistoryShowsAndRerunsBackgroundTasks();
  void promptHistoryEditsAndCancelsServerQueue();
  void pendingAdmissionsClearWhenTheirTurnCompletes();
  void projectDialogEditsCreateAndDisplayFields();
  void projectAppearanceParsesColorsIconsAndFiltersDismissedAutos();
  void uiCacheRoundTripsSessionsAndProjects();
  void inputDraftsSurviveRestartAndClearWhenEmptied();
  void inputDraftsSurviveWidgetDestruction();
  void inputDraftsSkipSearchPasswordsAndReadOnlyFields();
  void composerDraftSignalOnlyTracksUserEdits();
  void profileSelectionFallsBackWhenSavedNameIsGone();
  void browserAutomationParsesEndpointsAndConsent();
  void browserAutomationBuildsPointerEventsAndScreenshots();
  void cdpClientDispatchesScreenshotAndCoordinates();
  void cdpClientDiscoversHttpAndAttachesBrowserTarget();
  void browserAutomationDialogSurfacesControls();
  void historyHydratesAndPreservesDisplayReasoning();
  void assistantReplySegmentsUpsertInsteadOfDuplicating();
  void cacheKeyDigestRetainsNothing();
};

void PreferencesTest::attachmentAttachRpcMatchesMediaType() {
  using hermes::ui::AttachmentAttachMethod;
  using hermes::ui::AttachmentRefFromResult;
  using hermes::ui::AttachmentResultSucceeded;
  using hermes::ui::AttachmentRetryMethod;
  using hermes::ui::BuildAttachmentAttachParams;
  using hermes::ui::ComposePromptWithAttachmentRefs;
  QCOMPARE(AttachmentAttachMethod(QStringLiteral("/tmp/shot.PNG")),
           QStringLiteral("image.attach"));
  QCOMPARE(AttachmentAttachMethod(QStringLiteral("/tmp/doc.pdf")),
           QStringLiteral("pdf.attach"));
  QCOMPARE(AttachmentAttachMethod(QStringLiteral("/tmp/notes.md")),
           QStringLiteral("file.attach"));
  const QJsonObject params = BuildAttachmentAttachParams(
      QStringLiteral("/tmp/report.txt"), QStringLiteral("session-a"));
  QCOMPARE(params.value(QStringLiteral("session_id")).toString(),
           QStringLiteral("session-a"));
  QCOMPARE(params.value(QStringLiteral("path")).toString(),
           QStringLiteral("/tmp/report.txt"));
  QCOMPARE(params.value(QStringLiteral("name")).toString(),
           QStringLiteral("report.txt"));
  QVERIFY(!BuildAttachmentAttachParams(QStringLiteral("/tmp/shot.png"),
                                       QStringLiteral("session-a"))
               .contains(QStringLiteral("name")));

  const QJsonObject file_result{
      {QStringLiteral("attached"), true},
      {QStringLiteral("ref_text"), QStringLiteral(" @file:data/report.txt ")}};
  QCOMPARE(AttachmentRefFromResult(file_result),
           QStringLiteral("@file:data/report.txt"));
  QVERIFY(AttachmentResultSucceeded(file_result, QString()));
  QVERIFY(!AttachmentResultSucceeded(
      QJsonObject{{QStringLiteral("attached"), false}}, QString()));
  QVERIFY(!AttachmentResultSucceeded(file_result, QStringLiteral("boom")));
  QCOMPARE(AttachmentRetryMethod(QStringLiteral("pdf.attach")),
           QStringLiteral("file.attach"));
  QVERIFY(AttachmentRetryMethod(QStringLiteral("image.attach")).isEmpty());
  QCOMPARE(
      ComposePromptWithAttachmentRefs(
          QStringLiteral("summarize"),
          QStringList{QStringLiteral("@file:a"), QString(),
                      QStringLiteral("@file:b"), QStringLiteral("@file:a")}),
      QStringLiteral("@file:a\n@file:b\n\nsummarize"));
  QCOMPARE(ComposePromptWithAttachmentRefs(
               QString(), QStringList{QStringLiteral("@file:a")}),
           QStringLiteral("@file:a"));
  QCOMPARE(ComposePromptWithAttachmentRefs(QStringLiteral("hi"), QStringList{}),
           QStringLiteral("hi"));
}

void PreferencesTest::visibleUserPromptStripsAttachmentTransport() {
  QCOMPARE(hermes::ui::VisibleUserPromptText(QStringLiteral("plain prompt")),
           QStringLiteral("plain prompt"));
  QCOMPARE(hermes::ui::VisibleUserPromptText(
               QStringLiteral("@file:`/tmp/a b.txt`\n"
                              "@image:/tmp/shot.png\n\n"
                              "summarize this\n\n"
                              "--- Attached Context ---\n\n"
                              "file @file:`/tmp/a b.txt`")),
           QStringLiteral("summarize this"));
  QCOMPARE(hermes::ui::VisibleUserPromptText(
               QStringLiteral("keep this\n"
                              "--- Context Warnings ---\n"
                              "warning tail")),
           QStringLiteral("keep this"));
  // A ref in prose is user-authored and stays; so does indented text.
  QCOMPARE(
      hermes::ui::VisibleUserPromptText(QStringLiteral("look at @file:foo.ts")),
      QStringLiteral("look at @file:foo.ts"));
  QCOMPARE(hermes::ui::VisibleUserPromptText(QStringLiteral("  @file:foo.ts")),
           QStringLiteral("  @file:foo.ts"));
}

void PreferencesTest::audioDataUrlDecodesSpeechAndRejectsJunk() {
  QByteArray bytes;
  QString mime;
  QString error;
  const QByteArray payload("RIFFfake-wave");
  const QString url = QStringLiteral("data:audio/wav;base64,") +
                      QString::fromLatin1(payload.toBase64());
  QVERIFY(hermes::ui::DecodeAudioDataUrl(url, &bytes, &mime, &error));
  QCOMPARE(bytes, payload);
  QCOMPARE(mime, QStringLiteral("audio/wav"));
  QCOMPARE(hermes::ui::AudioFileSuffixForMime(mime), QStringLiteral(".wav"));
  QCOMPARE(hermes::ui::AudioFileSuffixForMime(QStringLiteral("audio/ogg")),
           QStringLiteral(".ogg"));
  QCOMPARE(hermes::ui::AudioFileSuffixForMime(QStringLiteral("audio/mpeg")),
           QStringLiteral(".mp3"));
  QCOMPARE(hermes::ui::AudioMimeForFilePath(QStringLiteral("/tmp/note.m4a")),
           QStringLiteral("audio/mp4"));
  QCOMPARE(hermes::ui::AudioMimeForFilePath(QStringLiteral("/tmp/note.ogg")),
           QStringLiteral("audio/ogg"));
  QVERIFY(hermes::ui::AudioMimeForFilePath(QStringLiteral("/tmp/note.txt"))
              .isEmpty());
  const QString encoded = hermes::ui::EncodeAudioDataUrl(payload, mime);
  QVERIFY(encoded.startsWith(QStringLiteral("data:audio/wav;base64,")));
  QByteArray round_trip;
  QString round_mime;
  QVERIFY(hermes::ui::DecodeAudioDataUrl(encoded, &round_trip, &round_mime,
                                         &error));
  QCOMPARE(round_trip, payload);
  QCOMPARE(round_mime, mime);

  QVERIFY(!hermes::ui::DecodeAudioDataUrl(QStringLiteral("not-a-data-url"),
                                          &bytes, &mime, &error));
  QVERIFY(!error.isEmpty());
  QVERIFY(!hermes::ui::DecodeAudioDataUrl(
      QStringLiteral("data:text/plain;base64,aGVsbG8="), &bytes, &mime,
      &error));
  QVERIFY(error.contains(QStringLiteral("audio")));
  QVERIFY(!hermes::ui::DecodeAudioDataUrl(
      QStringLiteral("data:audio/mpeg;base64,"), &bytes, &mime, &error));
  QVERIFY(!error.isEmpty());
}

void PreferencesTest::applyEmitsTheSelectedRoute() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::PreferencesDialog dialog(theme);
  dialog.SetSnapshot(Snapshot());

  auto* provider =
      dialog.findChild<QComboBox*>(QStringLiteral("preferencesProvider"));
  auto* model =
      dialog.findChild<QComboBox*>(QStringLiteral("preferencesModel"));
  auto* reasoning =
      dialog.findChild<QComboBox*>(QStringLiteral("preferencesReasoning"));
  auto* apply =
      dialog.findChild<QPushButton*>(QStringLiteral("preferencesApply"));
  QVERIFY(provider != nullptr);
  QVERIFY(model != nullptr);
  QVERIFY(reasoning != nullptr);
  QVERIFY(apply != nullptr);
  QCOMPARE(provider->count(), 1);
  QCOMPARE(model->count(), 2);
  QVERIFY(reasoning->findData(QStringLiteral("medium")) >= 0);

  provider->setCurrentIndex(0);
  model->setCurrentIndex(1);
  reasoning->setCurrentIndex(reasoning->findData(QStringLiteral("high")));

  QString got_provider;
  QString got_model;
  QString got_reasoning;
  dialog.on_apply = [&](const QString& provider_id, const QString& model_id,
                        const QString& effort) {
    got_provider = provider_id;
    got_model = model_id;
    got_reasoning = effort;
  };
  apply->click();

  QCOMPARE(got_provider, QStringLiteral("p1"));
  QCOMPARE(got_model, QStringLiteral("m2"));
  QCOMPARE(got_reasoning, QStringLiteral("high"));
}

void PreferencesTest::composerControlsExposeTheSameRoute() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Composer composer(theme);
  composer.SetModelCatalog(Snapshot().model_providers, QStringLiteral("p1"),
                           QStringLiteral("m1"));
  composer.SetReasoning(QStringLiteral("high"));

  auto* model = composer.findChild<QPushButton*>(QStringLiteral("modelPicker"));
  auto* reasoning =
      composer.findChild<QPushButton*>(QStringLiteral("reasoningPill"));
  auto* provider =
      composer.findChild<QPushButton*>(QStringLiteral("providerPill"));
  QVERIFY(model != nullptr);
  QVERIFY(reasoning != nullptr);
  QVERIFY(provider != nullptr);
  QCOMPARE(model->text(), QStringLiteral("m1"));
  QCOMPARE(reasoning->text(), QStringLiteral("high"));
  QCOMPARE(provider->text(), QStringLiteral("Provider One"));
  QVERIFY(provider->geometry().right() < model->geometry().left());
  QCOMPARE(model->geometry().top(), provider->geometry().top());
  // The switcher must name the route, not just the model: the same model id
  // can exist under several providers.
  QCOMPARE(composer.ModelSwitcherHeaderText(),
           QStringLiteral("Using Provider One \u00b7 m1"));
  QVERIFY(
      model->toolTip().startsWith(QStringLiteral("Provider One \u00b7 m1")));

  // The model menu can write the current pick as the profile default.
  QString default_provider;
  QString default_model;
  composer.on_set_default_model = [&](const QString& provider,
                                      const QString& model_id) {
    default_provider = provider;
    default_model = model_id;
  };
  composer.show();
  bool saw_set_default = false;
  QTimer::singleShot(20, [&]() {
    auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    if (popup == nullptr) {
      return;
    }
    for (QAction* action : popup->actions()) {
      if (action->text() == QStringLiteral("Set as profile default")) {
        saw_set_default = action->isEnabled();
        action->trigger();
      }
    }
    popup->close();
  });
  QTest::mouseClick(model, Qt::LeftButton, Qt::NoModifier,
                    model->rect().center());
  QVERIFY(saw_set_default);
  QCOMPARE(default_provider, QStringLiteral("p1"));
  QCOMPARE(default_model, QStringLiteral("m1"));

  // A long model id must widen its chip instead of clipping the name, using
  // the empty middle of the now full-width composer.
  composer.resize(1000, composer.height());
  composer.SetModelLabel(QStringLiteral("deepseek-v4.1-flash:1214"));
  QCoreApplication::processEvents();
  QVERIFY(model->width() >=
          model->fontMetrics().horizontalAdvance(model->text()) + 10);
  QVERIFY(model->geometry().right() < reasoning->geometry().left());
}

void PreferencesTest::composerStretchesAndGrowsWithMultilineInput() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Composer composer(theme);
  composer.resize(1000, composer.height());
  composer.show();
  QCoreApplication::processEvents();
  QVERIFY(composer.maximumWidth() >= 1000);
  QCOMPARE(composer.width(), 1000);

  auto* editor =
      composer.findChild<QTextEdit*>(QStringLiteral("composerEditor"));
  QVERIFY(editor != nullptr);
  const int default_height = composer.height();
  const int default_editor_height = editor->height();

  composer.SetText(QStringLiteral("one line"));
  QCoreApplication::processEvents();
  QCOMPARE(composer.height(), default_height);
  QCOMPARE(editor->height(), default_editor_height);

  composer.SetText(QStringLiteral(
      "line one\nline two\nline three\nline four\nline five\nline six\n"
      "line seven\nline eight"));
  QCoreApplication::processEvents();
  QVERIFY(composer.height() > default_height);
  QVERIFY(editor->height() > default_editor_height);
  QVERIFY(editor->geometry().bottom() < composer.height());
  QVERIFY(editor->height() >= editor->document()->size().height());

  bool submitted = false;
  QObject::connect(&composer, &hermes::ui::Composer::Submitted,
                   [&submitted](const QString&) { submitted = true; });
  QTest::keyClick(editor, Qt::Key_Return);
  QVERIFY(submitted);
  QCOMPARE(composer.height(), default_height);
  QCOMPARE(editor->height(), default_editor_height);
  composer.Clear();
  QCOMPARE(composer.height(), default_height);

  // A single long line wraps and grows the input too, without an explicit
  // newline in the draft.
  composer.resize(320, composer.height());
  QCoreApplication::processEvents();
  QString wrapped;
  for (int i = 0; i < 25; ++i) {
    wrapped += QStringLiteral("word ");
  }
  composer.SetText(wrapped.trimmed());
  QCoreApplication::processEvents();
  QVERIFY(composer.height() > default_height);
  QVERIFY(editor->height() >= editor->document()->size().height());
  composer.Clear();
  QCOMPARE(composer.height(), default_height);
}

void PreferencesTest::composerCapsHeightAndScrollsLongPrompt() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  QWidget host;
  host.resize(900, 700);
  auto* composer = new hermes::ui::Composer(theme, &host);
  composer->setGeometry(0, 0, 900, composer->height());
  host.show();
  QCoreApplication::processEvents();

  auto* editor =
      composer->findChild<QTextEdit*>(QStringLiteral("composerEditor"));
  QVERIFY(editor != nullptr);
  const int default_composer_height = composer->height();
  const int default_editor_height = editor->height();

  // Comfortably more lines than fit under the cap (40% of the 700px host).
  QString prompt;
  for (int i = 0; i < 60; ++i) {
    prompt += QStringLiteral("line %1 of a very long prompt\n").arg(i);
  }
  composer->SetText(prompt);
  QCoreApplication::processEvents();

  // The field stops at the cap, the composer stops with it, and the rest of
  // the prompt is reachable through a vertical scrollbar instead of pushing
  // the composer past the window.
  QCOMPARE(editor->height(), 280);
  QCOMPARE(composer->height(),
           default_composer_height + (280 - default_editor_height));
  QVERIFY(editor->verticalScrollBar()->isVisible());
  QVERIFY(editor->verticalScrollBar()->maximum() > 0);
  QVERIFY(editor->document()->size().height() > editor->height());
  editor->verticalScrollBar()->setValue(editor->verticalScrollBar()->maximum());
  QCOMPARE(editor->verticalScrollBar()->value(),
           editor->verticalScrollBar()->maximum());

  // A short draft drops the scrollbar and shrinks back to one row.
  composer->SetText(QStringLiteral("short prompt"));
  QCoreApplication::processEvents();
  QCOMPARE(editor->height(), default_editor_height);
  QCOMPARE(composer->height(), default_composer_height);
  QVERIFY(!editor->verticalScrollBar()->isVisible());
  QCOMPARE(editor->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
}

void PreferencesTest::composerLargePasteBecomesTempAttachment() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Composer composer(theme);
  composer.resize(900, composer.height());
  composer.show();
  QCoreApplication::processEvents();
  composer.SetLargePasteThreshold(100);
  auto* editor =
      composer.findChild<QTextEdit*>(QStringLiteral("composerEditor"));
  QVERIFY(editor != nullptr);

  // Over the threshold: the paste becomes a temp `.txt` attachment and the
  // editor stays clean.
  QString big;
  for (int i = 0; i < 40; ++i) {
    big += QStringLiteral("pasted line %1\n").arg(i);
  }
  QGuiApplication::clipboard()->setText(big);
  editor->paste();
  QCoreApplication::processEvents();
  QCOMPARE(composer.Text(), QString());
  const QStringList paths = composer.AttachmentPaths();
  QCOMPARE(paths.size(), 1);
  const QString path = paths.front();
  QVERIFY2(path.startsWith(QDir::tempPath()), qPrintable(path));
  QVERIFY2(path.endsWith(QStringLiteral(".txt")), qPrintable(path));
  QFile saved(path);
  QVERIFY(saved.open(QIODevice::ReadOnly));
  QCOMPARE(QString::fromUtf8(saved.readAll()), big.trimmed());
  saved.close();
  QFile::remove(path);

  // Under the threshold the paste stays inline in the editor.
  QGuiApplication::clipboard()->setText(QStringLiteral("short inline paste"));
  editor->paste();
  QCoreApplication::processEvents();
  QCOMPARE(composer.Text(), QStringLiteral("short inline paste"));
  QCOMPARE(composer.AttachmentPaths().size(), 1);

  // Threshold 0 disables the conversion entirely.
  composer.Clear();
  composer.SetLargePasteThreshold(0);
  QGuiApplication::clipboard()->setText(big);
  editor->paste();
  QCoreApplication::processEvents();
  // QTextEdit keeps the trailing paragraph the clipboard text ends on.
  QCOMPARE(composer.Text().trimmed(), big.trimmed());
  QCOMPARE(composer.AttachmentPaths().size(), 0);
}

void PreferencesTest::composerHistoryBrowsesAndRestoresDraft() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Composer composer(theme);
  composer.SetHistory(
      {QStringLiteral("newest prompt"), QStringLiteral("older prompt")});
  auto* editor = composer.findChild<QTextEdit*>();
  QVERIFY(editor != nullptr);
  composer.SetText(QStringLiteral("draft text"));
  // Up only enters history from the absolute start of the prompt.
  editor->moveCursor(QTextCursor::End);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("draft text"));

  editor->moveCursor(QTextCursor::Start);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("newest prompt"));
  // A caret moved into a recalled prompt is for text editing, not for walking
  // further back through history.
  QTextCursor middle = editor->textCursor();
  middle.setPosition(3);
  editor->setTextCursor(middle);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("newest prompt"));
  editor->moveCursor(QTextCursor::End);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("older prompt"));
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("older prompt"));
  QTest::keyClick(editor, Qt::Key_Down);
  QCOMPARE(composer.Text(), QStringLiteral("newest prompt"));
  QTest::keyClick(editor, Qt::Key_Down);
  QCOMPARE(composer.Text(), QStringLiteral("draft text"));

  // Vertical editing still wins away from the top and bottom lines.
  composer.SetHistory(
      {QStringLiteral("newest prompt"), QStringLiteral("older prompt")});
  composer.SetText(QStringLiteral("line one\nline two"));
  QTextCursor inner = editor->textCursor();
  inner.setPosition(editor->document()->findBlockByNumber(1).position());
  editor->setTextCursor(inner);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("line one\nline two"));

  // Being on the top line is not enough: Up must be at column 0, row 0.
  editor->moveCursor(QTextCursor::Start);
  editor->moveCursor(QTextCursor::Right);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("line one\nline two"));
  editor->moveCursor(QTextCursor::Start);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("newest prompt"));

  // External keyboards can report arrow keys with KeypadModifier; that is
  // still plain history navigation.
  composer.SetHistory({QStringLiteral("keypad prompt")});
  composer.SetText(QStringLiteral("draft text"));
  editor->moveCursor(QTextCursor::Start);
  QTest::keyClick(editor, Qt::Key_Up, Qt::KeypadModifier);
  QCOMPARE(composer.Text(), QStringLiteral("keypad prompt"));

  // A streaming reply refreshes the transcript history while the user is
  // browsing. The cursor must follow the same prompt, not snap back to the
  // newest entry on every update.
  composer.SetHistory(
      {QStringLiteral("newest prompt"), QStringLiteral("older prompt")});
  composer.SetText(QStringLiteral("draft text"));
  editor->moveCursor(QTextCursor::Start);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("newest prompt"));
  composer.SetHistory({QStringLiteral("streaming row"),
                       QStringLiteral("newest prompt"),
                       QStringLiteral("older prompt")});
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("older prompt"));
  QTest::keyClick(editor, Qt::Key_Down);
  QCOMPARE(composer.Text(), QStringLiteral("newest prompt"));
  QTest::keyClick(editor, Qt::Key_Down);
  QCOMPARE(composer.Text(), QStringLiteral("streaming row"));
  QTest::keyClick(editor, Qt::Key_Down);
  QCOMPARE(composer.Text(), QStringLiteral("draft text"));

  // Submitting clears the browse position, so the next Up starts at the
  // newest entry rather than resuming mid-history.
  composer.SetHistory(
      {QStringLiteral("newest prompt"), QStringLiteral("older prompt")});
  composer.SetText(QStringLiteral("draft text"));
  editor->moveCursor(QTextCursor::Start);
  QTest::keyClick(editor, Qt::Key_Up);
  QTest::keyClick(editor, Qt::Key_Up);
  composer.Clear();
  composer.SetText(QStringLiteral("next draft"));
  editor->moveCursor(QTextCursor::Start);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("newest prompt"));

  // Down only leaves history at the absolute end of the prompt.
  composer.SetHistory({QStringLiteral("newest line\nsecond line"),
                       QStringLiteral("older prompt")});
  composer.SetText(QStringLiteral("draft text"));
  editor->moveCursor(QTextCursor::Start);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("newest line\nsecond line"));
  QTextCursor inner_line = editor->textCursor();
  inner_line.setPosition(editor->document()->findBlockByNumber(1).position());
  editor->setTextCursor(inner_line);
  QTest::keyClick(editor, Qt::Key_Down);
  QCOMPARE(composer.Text(), QStringLiteral("newest line\nsecond line"));
  editor->moveCursor(QTextCursor::End);
  QTest::keyClick(editor, Qt::Key_Down);
  QCOMPARE(composer.Text(), QStringLiteral("draft text"));
}

void PreferencesTest::composerHistorySkipsControlFramesAndUnwrapsSteers() {
  // A steer is a real user message in a marker wrapper; the words inside are
  // what the user typed, so history must unwrap it rather than skip it.
  const QString steer = QStringLiteral(
      "[OUT-OF-BAND USER MESSAGE — a direct message from the user, delivered "
      "once at this position]\nAlso, should we try one without voice?\n"
      "[/OUT-OF-BAND USER MESSAGE]");
  QCOMPARE(hermes::ui::ComposerHistoryEntryFor(steer),
           QStringLiteral("Also, should we try one without voice?"));

  // Background and context scaffolding is persisted as role:"user" too, but
  // none of it belongs in an Up-arrow history.
  QVERIFY(hermes::ui::ComposerHistoryEntryFor(
              QStringLiteral("[ASYNC DELEGATION BATCH COMPLETE — deleg_x]\n"
                             "A background fan-out unit finished."))
              .isEmpty());
  QVERIFY(hermes::ui::ComposerHistoryEntryFor(
              QStringLiteral("[System note: recalled memory context]"))
              .isEmpty());
  QVERIFY(hermes::ui::ComposerHistoryEntryFor(
              QStringLiteral("[CONTEXT COMPACTION — earlier turns]"))
              .isEmpty());
  QVERIFY(hermes::ui::ComposerHistoryEntryFor(
              QStringLiteral("Cronjob Response: nightly digest"))
              .isEmpty());

  // Ordinary prompts survive unchanged, even bracketed user text.
  QCOMPARE(hermes::ui::ComposerHistoryEntryFor(
               QStringLiteral("the video copy is pretty boring")),
           QStringLiteral("the video copy is pretty boring"));
  QCOMPARE(hermes::ui::ComposerHistoryEntryFor(
               QStringLiteral("[TODO] tighten the edit")),
           QStringLiteral("[TODO] tighten the edit"));

  // Persistent recall is fenced by profile + session. A prompt from another
  // chat must never appear just because it was typed under the same profile.
  QHash<QString, QStringList> persisted;
  persisted.insert(hermes::ui::ComposerHistoryScopeKey(
                       QStringLiteral("ceo"), QStringLiteral("session-a")),
                   {QStringLiteral("older prompt from this chat")});
  persisted.insert(hermes::ui::ComposerHistoryScopeKey(
                       QStringLiteral("ceo"), QStringLiteral("session-b")),
                   {QStringLiteral("from another session")});

  // A fresh chat has nothing to recall until it has its own prompts.
  QVERIFY(hermes::ui::BuildComposerHistory(
              {}, {}, persisted,
              hermes::ui::ComposerHistoryScopeKey(QStringLiteral("ceo"),
                                                  QStringLiteral("session-c")))
              .isEmpty());

  // A late transcript page must add older prompts even when a partial page
  // already seeded the history. Local-only commands stay in front, and only
  // this session's persisted entries participate.
  const QStringList built = hermes::ui::BuildComposerHistory(
      {QStringLiteral("newest prompt"), QStringLiteral("older prompt"),
       QStringLiteral("oldest prompt")},
      {QStringLiteral("/new"), QStringLiteral("newest prompt")}, persisted,
      hermes::ui::ComposerHistoryScopeKey(QStringLiteral("ceo"),
                                          QStringLiteral("session-a")));
  QCOMPARE(built,
           QStringList({QStringLiteral("/new"), QStringLiteral("newest prompt"),
                        QStringLiteral("older prompt"),
                        QStringLiteral("oldest prompt"),
                        QStringLiteral("older prompt from this chat")}));
}

void PreferencesTest::composerTokenMeterFormatsContextUsage() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Composer composer(theme);
  QVERIFY(composer.TokenUsageText().isEmpty());
  composer.SetUsage(42000, 200000);
  QCOMPARE(composer.TokenUsageText(), QStringLiteral("42k / 200k · 21%"));
  composer.SetUsage(900, 10000);
  QCOMPARE(composer.TokenUsageText(), QStringLiteral("900 / 10k · 9%"));
  composer.SetUsage(200000, 200000);
  QCOMPARE(composer.TokenUsageText(), QStringLiteral("200k / 200k · 100%"));
}

void PreferencesTest::composerExpandsStatusLineWhileRunning() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Composer composer(theme);
  QCOMPARE(composer.height(), 116);
  QSignalSpy heights(&composer, &hermes::ui::Composer::HeightChanged);
  // Work status lives in the status bar now, so running must not grow the
  // composer or churn layout while the transcript streams.
  composer.SetRunning(true);
  QCOMPARE(composer.height(), 116);
  QVERIFY(heights.isEmpty());
  composer.SetRunning(false);
  QCOMPARE(composer.height(), 116);
  QVERIFY(heights.isEmpty());
}

void PreferencesTest::composerQueuedStatusOpensReview() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::StatusBar bar(theme);
  bar.resize(900, 26);
  bar.show();
  QCOMPARE(hermes::ui::FormatWorkElapsed(0), QStringLiteral("0s"));
  QCOMPARE(hermes::ui::FormatWorkElapsed(7000), QStringLiteral("7s"));
  QCOMPARE(hermes::ui::FormatWorkElapsed(123000), QStringLiteral("2m 03s"));
  QCOMPARE(hermes::ui::FormatWorkElapsed(3723000),
           QStringLiteral("1h 02m 03s"));
  bar.SetWorkState(true, QDateTime::currentMSecsSinceEpoch() - 123000, 2);
  QCOMPARE(bar.WorkText(), QStringLiteral("Working · 2m 03s · 2 queued"));
  QSignalSpy review(&bar, &hermes::ui::StatusBar::QueuedReviewRequested);
  QTest::mouseClick(&bar, Qt::LeftButton, Qt::NoModifier,
                    QPoint(bar.width() / 2, bar.height() / 2));
  QCOMPARE(review.count(), 1);
  // Once idle the same click must not reopen the queue list.
  bar.SetWorkState(false, 0);
  QVERIFY(bar.WorkText().isEmpty());
  QTest::mouseClick(&bar, Qt::LeftButton, Qt::NoModifier,
                    QPoint(bar.width() / 2, bar.height() / 2));
  QCOMPARE(review.count(), 1);
  // Activity text (voice) takes precedence over the work timer.
  bar.SetActivity(QStringLiteral("Listening…"));
  bar.SetWorkState(true, QDateTime::currentMSecsSinceEpoch(), 0);
  QCOMPARE(bar.CenterTextForTest(), QStringLiteral("Listening…"));
  bar.SetActivity(QString());
}

void PreferencesTest::selectedTurnRunningFallsBackToStreaming() {
  hermes::ui::ProfileSnapshot snapshot;
  snapshot.selected_session_id = QStringLiteral("chat-a");
  snapshot.running_session_id = QStringLiteral("chat-a");
  snapshot.running = false;
  hermes::ui::ChatMessage message;
  message.streaming = true;
  snapshot.messages.push_back(message);
  QVERIFY(hermes::ui::SelectedTurnRunning(snapshot));

  snapshot.messages.back().streaming = false;
  snapshot.messages.back().reasoning_streaming = true;
  QVERIFY(hermes::ui::SelectedTurnRunning(snapshot));

  // A background chat must not inherit the spinner.
  snapshot.running_session_id = QStringLiteral("chat-b");
  QVERIFY(!hermes::ui::SelectedTurnRunning(snapshot));

  snapshot.running_session_id = QStringLiteral("chat-a");
  snapshot.messages.back().reasoning_streaming = false;
  snapshot.running = true;
  QVERIFY(hermes::ui::SelectedTurnRunning(snapshot));
}

void PreferencesTest::statusBarShowsUsageInFooter() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::StatusBar bar(theme);
  bar.resize(900, 26);
  bar.SetState(QStringLiteral("6 profiles warm"),
               QStringLiteral("switch ready"),
               QStringLiteral("default - gateway 0.23.0"), true);
  bar.SetUsage(QStringLiteral("9.2k / 128k · 7%"));
  QCOMPARE(bar.Usage(), QStringLiteral("9.2k / 128k · 7%"));
  bar.show();
  QTest::qWait(20);

  // The usage string is painted in the footer's right third, immediately left
  // of the gateway label: count non-background pixels there.
  const QImage image = bar.grab().toImage();
  int painted = 0;
  for (int y = 0; y < image.height(); ++y) {
    for (int x = image.width() * 2 / 3; x < image.width(); ++x) {
      if (image.pixelColor(x, y) != theme.sidebar) {
        ++painted;
      }
    }
  }
  QVERIFY2(painted > 100, qUtf8Printable(QString::number(painted)));
  bar.SetUsage(QString());
  QVERIFY(bar.Usage().isEmpty());
}

void PreferencesTest::composerLiveVoiceStateAndPinnedPill() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Composer composer(theme);
  composer.resize(700, 160);
  composer.show();
  composer.SetPinnedContextCount(2);
  composer.SetVoiceState(true, QString(), QString());
  QCOMPARE(composer.VoiceStatusText(), QStringLiteral("Listening…"));
  composer.SetVoiceState(true, QStringLiteral("hello there"), QString());
  QCOMPARE(composer.VoiceStatusText(), QStringLiteral("hello there"));
  composer.SetVoiceState(false, QString(), QStringLiteral("Transcribing…"));

  QCOMPARE(composer.VoiceStatusText(), QStringLiteral("Transcribing…"));
  QSignalSpy toggled(&composer, &hermes::ui::Composer::VoiceToggleRequested);
  QRectF voice;
  for (const auto& target : composer.ClickTargets()) {
    if (target.name == QStringLiteral("composer:voice")) {
      voice = target.rect;
    }
  }
  QVERIFY2(!voice.isNull(), "the composer needs a live-voice click target");
  QTest::mouseClick(&composer, Qt::LeftButton, Qt::NoModifier,
                    voice.center().toPoint());
  QCOMPARE(toggled.count(), 1);
}

void PreferencesTest::composerSteersQueuesAndPastesImages() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Composer composer(theme);
  auto* editor = composer.findChild<QTextEdit*>();
  QVERIFY(editor != nullptr);
  QStringList submitted;
  QObject::connect(&composer, &hermes::ui::Composer::Submitted,
                   [&](const QString& text) { submitted.append(text); });
  composer.SetRunning(true);
  composer.SetQueuedPrompts(2);
  composer.SetText(QStringLiteral("keep going"));
  editor->setFocus();
  // Plain Enter while another turn runs still submits immediately. The
  // gateway owns busy-input policy; /steer, /queue, and /bg are explicit
  // alternatives, not a prerequisite for ordinary text.
  QTest::keyClick(editor, Qt::Key_Return);
  QCOMPARE(submitted, QStringList{QStringLiteral("keep going")});
  composer.Clear();
  composer.SetText(QStringLiteral("keep going"));
  QTest::keyClick(editor, Qt::Key_Return, Qt::ControlModifier);
  QCOMPARE(submitted.size(), 2);
  QCOMPARE(submitted.at(1), QStringLiteral("keep going"));

  // Explicit slash commands still route through the shell.
  composer.SetText(QStringLiteral("/queue next turn"));
  QTest::keyClick(editor, Qt::Key_Return);
  QCOMPARE(submitted.size(), 3);
  QCOMPARE(submitted.at(2), QStringLiteral("/queue next turn"));

  // An attachment-bearing prompt is submitted too; the shell forwards the
  // attachment paths to the gateway instead of holding the draft.
  composer.SetText(QStringLiteral("/queue with a file"));
  composer.AddAttachment(QStringLiteral("note.txt"),
                         QStringLiteral("/tmp/hermes-note.txt"));
  QTest::keyClick(editor, Qt::Key_Return);
  QCOMPARE(submitted.size(), 4);
  QVERIFY(submitted.at(3).startsWith(QStringLiteral("/queue with a file")));
  QVERIFY(submitted.at(3).contains(QStringLiteral("note.txt")));
  QCOMPARE(composer.AttachmentPaths(), QStringList());
  composer.Clear();

  QSignalSpy dropped(&composer, &hermes::ui::Composer::FilesDropped);
  QImage image(8, 8, QImage::Format_ARGB32);
  image.fill(Qt::red);
  QGuiApplication::clipboard()->setImage(image);
  composer.SetText(QString());
  QTest::keyClick(editor, Qt::Key_V, Qt::ControlModifier);
  QTRY_COMPARE(dropped.count(), 1);
  const QStringList paths = dropped.at(0).at(0).toStringList();
  QCOMPARE(paths.size(), 1);
  QVERIFY(QFileInfo::exists(paths.first()));
  QVERIFY(paths.first().endsWith(QStringLiteral(".png")));

  // Overflow attachments collapse into a +N drawer instead of disappearing
  // from the UI entirely. The drawer lists the hidden files and can remove one.
  composer.resize(700, 160);
  composer.Clear();
  for (int i = 0; i < 12; ++i) {
    composer.AddAttachment(
        QStringLiteral("very-long-attachment-name-%1.txt").arg(i),
        QStringLiteral("/tmp/hermes-attachment-%1.txt").arg(i));
  }
  QMenu* drawer = composer.ShowAttachmentDrawerForTest();
  QVERIFY(drawer != nullptr);
  const QStringList before = composer.AttachmentPaths();
  QCOMPARE(before.size(), 12);
  QVERIFY(drawer->actions().size() < before.size());
  QVERIFY(drawer->actions().size() > 0);
  const QString removed = drawer->actions().last()->text();
  drawer->actions().last()->trigger();
  delete drawer;
  const QStringList after = composer.AttachmentPaths();
  QCOMPARE(after.size(), before.size() - 1);
  QVERIFY(removed.contains(QStringLiteral("very-long-attachment-name")));
  QVERIFY(!after.contains(before.last()));
}

void PreferencesTest::sessionUsageMergesNestedAndLegacyFrames() {
  hermes::ui::SessionUsage usage;
  usage.compressions = 1;
  const QJsonObject legacy = QJsonObject{
      {QStringLiteral("api_calls"), 3},
      {QStringLiteral("input_tokens"), 1200},
      {QStringLiteral("output_tokens"), 80},
      {QStringLiteral("prompt_tokens"), 42000},
      {QStringLiteral("context_length"), 200000},
      {QStringLiteral("total_tokens"), 1280},
      {QStringLiteral("compression_count"), 2},
  };
  usage = hermes::ui::MergeSessionUsage(usage, legacy);
  QCOMPARE(usage.calls, 3);
  QCOMPARE(usage.input, 1200);
  QCOMPARE(usage.output, 80);
  QCOMPARE(usage.context_used, 42000);
  QCOMPARE(usage.context_max, 200000);
  QCOMPARE(usage.context_percent, 21);
  QCOMPARE(usage.total, 1280);
  QCOMPARE(usage.compressions, 2);

  const QJsonObject nested = QJsonObject{
      {QStringLiteral("usage"),
       QJsonObject{
           {QStringLiteral("context_estimated"), true},
           {QStringLiteral("context_max"), 100000},
           {QStringLiteral("context_percent"), 42},
           {QStringLiteral("context_used"), 42000},
           {QStringLiteral("total"), 999},
       }},
      {QStringLiteral("api_calls"), 8},
  };
  usage = hermes::ui::MergeSessionUsage(usage, nested);
  // Nested fields win; the top-level counter fills the omitted `calls`, and
  // the omitted `compressions` keeps its previous value instead of resetting.
  QCOMPARE(usage.context_used, 42000);
  QCOMPARE(usage.context_max, 100000);
  QCOMPARE(usage.context_percent, 42);
  QVERIFY(usage.context_estimated);
  QCOMPARE(usage.total, 999);
  QCOMPARE(usage.calls, 8);
  QCOMPARE(usage.compressions, 2);
}

void PreferencesTest::sessionImportAcceptsBareAndWrappedShapes() {
  QJsonArray sessions;
  QString error;
  const QJsonObject one{{QStringLiteral("id"), QStringLiteral("s1")},
                        {QStringLiteral("messages"), QJsonArray{}}};

  QVERIFY(hermes::ui::ParseSessionImport(
      QJsonDocument(QJsonArray{one}).toJson(), &sessions, &error));
  QCOMPARE(sessions.size(), 1);
  QCOMPARE(sessions.first().toObject().value(QStringLiteral("id")).toString(),
           QStringLiteral("s1"));

  QVERIFY(hermes::ui::ParseSessionImport(
      QJsonDocument(
          QJsonObject{{QStringLiteral("sessions"), QJsonArray{one, one}}})
          .toJson(),
      &sessions, &error));
  QCOMPARE(sessions.size(), 2);

  // A single exported session object is also importable.
  QVERIFY(hermes::ui::ParseSessionImport(QJsonDocument(one).toJson(), &sessions,
                                         &error));
  QCOMPARE(sessions.size(), 1);

  QVERIFY(!hermes::ui::ParseSessionImport(
      QJsonDocument(QJsonObject{{QStringLiteral("sessions"), QJsonArray()}})
          .toJson(),
      &sessions, &error));
  QVERIFY(!error.isEmpty());
  QVERIFY(!hermes::ui::ParseSessionImport("{not json", &sessions, &error));
}

void PreferencesTest::composerMentionsCompletePathsAndPromoteRefs() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Composer composer(theme);
  composer.SetMentionRoot(QStringLiteral("/work"));
  QStringList listed;
  composer.SetPathLister([&](const QString& path,
                             hermes::ui::Composer::PathListCallback done) {
    listed.append(path);
    if (path == QStringLiteral("/work")) {
      done(
          QJsonArray{
              QJsonObject{{QStringLiteral("name"), QStringLiteral("src")},
                          {QStringLiteral("path"), QStringLiteral("/work/src")},
                          {QStringLiteral("isDirectory"), true}},
              QJsonObject{
                  {QStringLiteral("name"), QStringLiteral("README.md")},
                  {QStringLiteral("path"), QStringLiteral("/work/README.md")},
                  {QStringLiteral("isDirectory"), false}}},
          QString());
      return;
    }
    if (path == QStringLiteral("/work/src")) {
      done(QJsonArray{QJsonObject{
               {QStringLiteral("name"), QStringLiteral("main.cc")},
               {QStringLiteral("path"), QStringLiteral("/work/src/main.cc")},
               {QStringLiteral("isDirectory"), false}}},
           QString());
      return;
    }
    done(QJsonArray(), QString());
  });
  auto* editor = composer.findChild<QTextEdit*>();
  QVERIFY(editor != nullptr);
  editor->setFocus();

  composer.SetText(QStringLiteral("@"));
  QVERIFY(composer.MentionMenuVisible());
  QCOMPARE(composer.MentionMenuEntries(),
           QStringList({QStringLiteral("src/"), QStringLiteral("README.md")}));
  QTest::keyClick(editor, Qt::Key_Tab);
  QCOMPARE(composer.Text(), QStringLiteral("@src/"));
  QVERIFY(composer.MentionMenuVisible());
  QCOMPARE(composer.MentionMenuEntries(),
           QStringList({QStringLiteral("main.cc")}));
  QVERIFY(listed.contains(QStringLiteral("/work/src")));
  QTest::keyClick(editor, Qt::Key_Tab);
  QCOMPARE(composer.Text(), QStringLiteral("@src/main.cc "));
  QVERIFY(!composer.MentionMenuVisible());

  QCOMPARE(hermes::ui::Composer::PromotePathRefs(
               QStringLiteral("see @src/main.cc and @docs/")),
           QStringLiteral("see @file:\"src/main.cc\" and @folder:\"docs\""));
  QCOMPARE(hermes::ui::Composer::PromotePathRefs(
               QStringLiteral("@file:\"already/typed\" and @teknium1")),
           QStringLiteral("@file:\"already/typed\" and @teknium1"));

  // A `/` token in the middle of prose is an absolute filesystem path. It
  // reuses the mention menu but inserts an absolute path, not an `@` ref.
  composer.SetText(QStringLiteral("see /work/src"));
  QVERIFY(composer.MentionMenuVisible());
  QCOMPARE(composer.MentionMenuEntries(),
           QStringList({QStringLiteral("src/")}));
  QTest::keyClick(editor, Qt::Key_Tab);
  QCOMPARE(composer.Text(), QStringLiteral("see /work/src/"));
  QVERIFY(composer.MentionMenuVisible());
  QCOMPARE(composer.MentionMenuEntries(),
           QStringList({QStringLiteral("main.cc")}));
  QTest::keyClick(editor, Qt::Key_Tab);
  QCOMPARE(composer.Text(), QStringLiteral("see /work/src/main.cc "));
  QVERIFY(!composer.MentionMenuVisible());

  // A trigger must start a token. Slashes inside words and URLs are prose.
  composer.SetText(QStringLiteral("and/or /work/src"));
  QVERIFY(composer.MentionMenuVisible());
  QCOMPARE(composer.MentionMenuEntries(),
           QStringList({QStringLiteral("src/")}));
  composer.SetText(QStringLiteral("and/or"));
  QVERIFY(!composer.MentionMenuVisible());
  composer.SetText(QStringLiteral("http://example.test"));
  QVERIFY(!composer.MentionMenuVisible());
  composer.SetText(QStringLiteral("foo/@src"));
  QVERIFY(!composer.MentionMenuVisible());
  composer.SetText(QStringLiteral("@src/main"));
  QVERIFY(composer.MentionMenuVisible());
  QCOMPARE(composer.MentionMenuEntries(),
           QStringList({QStringLiteral("main.cc")}));

  // The tool window floats over the app; its palette must be opaque so the
  // transcript underneath never bleeds through the popup background.
  QListWidget* mention_menu = nullptr;
  for (QWidget* widget : QApplication::topLevelWidgets()) {
    if (widget->objectName() == QStringLiteral("mentionMenu")) {
      mention_menu = qobject_cast<QListWidget*>(widget);
      break;
    }
  }
  QVERIFY(mention_menu != nullptr);
  QVERIFY(mention_menu->autoFillBackground());
  QVERIFY(mention_menu->viewport()->autoFillBackground());
  QCOMPARE(mention_menu->palette().color(QPalette::Base).alpha(), 255);
}

void PreferencesTest::subagentEventsBuildALiveDelegationTree() {
  using hermes::ui::ApplySubagentEvent;
  using hermes::ui::BuildSubagentTree;
  using hermes::ui::FormatSubagentDuration;
  using hermes::ui::FormatSubagentTokens;
  using hermes::ui::SubagentIsTerminal;
  using hermes::ui::SubagentProgress;
  using hermes::ui::SubagentStatus;
  using hermes::ui::SubagentStatusText;

  std::vector<SubagentProgress> rows;
  // The wire shape of a spawn: identity kwargs plus the child's goal.
  ApplySubagentEvent(
      &rows, QStringLiteral("subagent.start"), QStringLiteral("s1"),
      QJsonObject{{QStringLiteral("subagent_id"), QStringLiteral("a")},
                  {QStringLiteral("goal"), QStringLiteral("Research pricing")},
                  {QStringLiteral("model"), QStringLiteral("haiku")},
                  {QStringLiteral("task_count"), 2},
                  {QStringLiteral("task_index"), 0},
                  {QStringLiteral("tool_count"), 0}},
      1000);
  QCOMPARE(rows.size(), std::size_t{1});
  QCOMPARE(rows[0].status, SubagentStatus::kRunning);
  QCOMPARE(rows[0].owner_session_id, QStringLiteral("s1"));
  QCOMPARE(rows[0].session_id, QStringLiteral("s1"));
  QCOMPARE(rows[0].model, QStringLiteral("haiku"));

  ApplySubagentEvent(
      &rows, QStringLiteral("subagent.progress"), QStringLiteral("s1"),
      QJsonObject{{QStringLiteral("subagent_id"), QStringLiteral("a")},
                  {QStringLiteral("preview"), QStringLiteral("Reading docs")},
                  {QStringLiteral("tool_name"), QStringLiteral("web_search")},
                  {QStringLiteral("tool_preview"),
                   QStringLiteral("competitor pricing")},
                  {QStringLiteral("tool_count"), 3},
                  {QStringLiteral("input_tokens"), 1200},
                  {QStringLiteral("output_tokens"), 340},
                  {QStringLiteral("duration_seconds"), 4.2},
                  {QStringLiteral("files_read"),
                   QJsonArray{QStringLiteral("docs/pricing.md")}}},
      2000);
  QCOMPARE(rows[0].tool_count, 3);
  QCOMPARE(rows[0].input_tokens, qint64{1200});
  QCOMPARE(rows[0].output_tokens, qint64{340});
  QCOMPARE(rows[0].files_read, QStringList{QStringLiteral("docs/pricing.md")});
  QCOMPARE(rows[0].current_tool, QStringLiteral("Web Search"));
  QCOMPARE(rows[0].stream.size(), std::size_t{2});
  QCOMPARE(rows[0].stream[0].kind, QStringLiteral("tool"));
  QCOMPARE(rows[0].stream[0].text,
           QStringLiteral("Web Search(\"competitor pricing\")"));
  QCOMPARE(rows[0].stream[1].text, QStringLiteral("Reading docs"));

  // Replaying the same event is idempotent at the stream level.
  ApplySubagentEvent(
      &rows, QStringLiteral("subagent.progress"), QStringLiteral("s1"),
      QJsonObject{{QStringLiteral("subagent_id"), QStringLiteral("a")},
                  {QStringLiteral("preview"), QStringLiteral("Reading docs")},
                  {QStringLiteral("tool_name"), QStringLiteral("web_search")},
                  {QStringLiteral("tool_preview"),
                   QStringLiteral("competitor pricing")},
                  {QStringLiteral("tool_count"), 3},
                  {QStringLiteral("input_tokens"), 1200},
                  {QStringLiteral("output_tokens"), 340},
                  {QStringLiteral("duration_seconds"), 4.2}},
      2100);
  QCOMPARE(rows[0].stream.size(), std::size_t{2});

  ApplySubagentEvent(
      &rows, QStringLiteral("subagent.thinking"), QStringLiteral("s1"),
      QJsonObject{{QStringLiteral("subagent_id"), QStringLiteral("a")},
                  {QStringLiteral("text"), QStringLiteral("Comparing tiers")}},
      2200);
  QCOMPARE(rows[0].stream.back().kind, QStringLiteral("thinking"));

  // A child agent nests under its parent and sorts before it in the tree.
  ApplySubagentEvent(
      &rows, QStringLiteral("subagent.start"), QStringLiteral("s1"),
      QJsonObject{{QStringLiteral("subagent_id"), QStringLiteral("b")},
                  {QStringLiteral("parent_id"), QStringLiteral("a")},
                  {QStringLiteral("goal"), QStringLiteral("Check sources")}},
      2300);
  QCOMPARE(rows.size(), std::size_t{2});
  const auto ordered = BuildSubagentTree(rows);
  QCOMPARE(ordered.size(), std::size_t{2});
  QCOMPARE(ordered[0]->id, QStringLiteral("a"));
  QCOMPARE(ordered[1]->id, QStringLiteral("b"));

  // The child's stored session is not the RPC scope: steering stays with the
  // session that dispatched the child.
  ApplySubagentEvent(
      &rows, QStringLiteral("subagent.start"), QStringLiteral("owner"),
      QJsonObject{
          {QStringLiteral("subagent_id"), QStringLiteral("c")},
          {QStringLiteral("child_session_id"), QStringLiteral("child-c")},
          {QStringLiteral("goal"), QStringLiteral("Read notes")}},
      2400);
  QCOMPARE(rows.back().owner_session_id, QStringLiteral("owner"));
  QCOMPARE(rows.back().session_id, QStringLiteral("child-c"));

  ApplySubagentEvent(
      &rows, QStringLiteral("subagent.complete"), QStringLiteral("s1"),
      QJsonObject{{QStringLiteral("subagent_id"), QStringLiteral("a")},
                  {QStringLiteral("task_count"), 2},
                  {QStringLiteral("task_index"), 0},
                  {QStringLiteral("status"), QStringLiteral("failed")},
                  {QStringLiteral("summary"), QStringLiteral("Timed out")},
                  {QStringLiteral("duration_seconds"), 65.0},
                  {QStringLiteral("cost_usd"), 0.012},
                  {QStringLiteral("files_written"),
                   QJsonArray{QStringLiteral("artifacts/pricing.md")}}},
      64000);
  QCOMPARE(rows[0].status, SubagentStatus::kFailed);
  QVERIFY(SubagentIsTerminal(rows[0].status));
  QVERIFY(rows[0].current_tool.isEmpty());
  QCOMPARE(rows[0].summary, QStringLiteral("Timed out"));
  QCOMPARE(rows[0].stream.back().kind, QStringLiteral("summary"));
  QVERIFY(rows[0].stream.back().error);
  QCOMPARE(rows[0].files_written,
           QStringList{QStringLiteral("artifacts/pricing.md")});
  QCOMPARE(SubagentStatusText(rows[0].status), QStringLiteral("Failed"));
  QCOMPARE(SubagentStatusText(SubagentStatus::kInterrupted),
           QStringLiteral("Interrupted"));
  QCOMPARE(FormatSubagentDuration(4.2), QStringLiteral("4.2s"));
  QCOMPARE(FormatSubagentDuration(65.0), QStringLiteral("1m 5s"));
  QCOMPARE(FormatSubagentTokens(340), QStringLiteral("340"));
  QCOMPARE(FormatSubagentTokens(1200), QStringLiteral("1.2k"));
  QCOMPARE(FormatSubagentTokens(2400000), QStringLiteral("2.4M"));

  // The stream is capped so a chatty child cannot grow the snapshot forever.
  for (int i = 0; i < 40; ++i) {
    ApplySubagentEvent(
        &rows, QStringLiteral("subagent.progress"), QStringLiteral("s1"),
        QJsonObject{
            {QStringLiteral("subagent_id"), QStringLiteral("b")},
            {QStringLiteral("preview"), QStringLiteral("step %1").arg(i)}},
        65000 + i);
  }
  QCOMPARE(rows[1].stream.size(), std::size_t{24});
  QCOMPARE(rows[1].stream.back().text, QStringLiteral("step 39"));
}

void PreferencesTest::rightRailShowsContextAgentsAndArtifacts() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::RightRail rail(theme);
  rail.resize(286, 640);
  rail.show();

  hermes::ui::ProfileSnapshot snapshot = Snapshot();
  snapshot.selected_session_id = QStringLiteral("s1");
  snapshot.usage.context_used = 12000;
  snapshot.usage.context_max = 200000;
  snapshot.usage.context_percent = 6;
  snapshot.usage.total = 18000;
  snapshot.session_control_summary = QStringLiteral("Goal: active — Ship it");
  snapshot.gateway_notices.push_back(hermes::ui::GatewayNotice{
      .key = QStringLiteral("credits"),
      .text = QStringLiteral("1 credit left"),
      .level = QStringLiteral("warn"),
      .serial = 4,
  });
  snapshot.subagents.push_back(hermes::ui::SubagentProgress{
      .id = QStringLiteral("a"),
      .goal = QStringLiteral("Audit pricing"),
      .status = hermes::ui::SubagentStatus::kRunning,
      .duration_seconds = 4.2,
  });
  hermes::ui::ChatMessage first;
  first.role = hermes::ui::MessageRole::kAssistant;
  first.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kArtifact,
      .text = QStringLiteral("Report"),
      .detail = QStringLiteral("/tmp/report.html"),
  });
  hermes::ui::ChatMessage second;
  second.role = hermes::ui::MessageRole::kAssistant;
  second.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kImage,
      .text = QStringLiteral("Chart"),
      .detail = QStringLiteral("/tmp/chart.png"),
  });
  second.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kArtifact,
      .text = QStringLiteral("Report copy"),
      .detail = QStringLiteral("/tmp/report.html"),
  });
  snapshot.messages.push_back(first);
  snapshot.messages.push_back(second);
  rail.SetSnapshot(snapshot);
  QVERIFY(ExpandRailSection(rail, QStringLiteral("context")));
  QVERIFY(ExpandRailSection(rail, QStringLiteral("artifacts")));

  const auto* summary =
      rail.findChild<QLabel*>(QStringLiteral("rightRailContextSummary"));
  QVERIFY(summary != nullptr);
  QCOMPARE(summary->text(), QStringLiteral("12k / 200k tokens · 6%"));
  const auto* bar =
      rail.findChild<QProgressBar*>(QStringLiteral("rightRailContextBar"));
  QVERIFY(bar != nullptr);
  QCOMPARE(bar->value(), 6);
  const auto* detail =
      rail.findChild<QLabel*>(QStringLiteral("rightRailContextDetail"));
  QVERIFY(detail != nullptr);
  QVERIFY(detail->text().contains(QStringLiteral("2 messages")));
  QVERIFY(detail->text().contains(QStringLiteral("m1")));
  const auto* control =
      rail.findChild<QLabel*>(QStringLiteral("rightRailContextControl"));
  QVERIFY(control != nullptr);
  QCOMPARE(control->text(), QStringLiteral("Goal: active — Ship it"));
  QVERIFY(control->isVisible());
  const auto* notice =
      rail.findChild<QLabel*>(QStringLiteral("rightRailContextNotice"));
  QVERIFY(notice != nullptr);
  QCOMPARE(notice->text(), QStringLiteral("Warning · 1 credit left"));
  QVERIFY(notice->isVisible());

  const auto* agent =
      rail.findChild<QLabel*>(QStringLiteral("rightRailAgent_a"));
  QVERIFY(agent != nullptr);
  QVERIFY(agent->text().contains(QStringLiteral("Running")));
  QVERIFY(agent->text().contains(QStringLiteral("Audit pricing")));

  const auto artifacts = hermes::ui::CollectSessionArtifacts(snapshot.messages);
  QCOMPARE(static_cast<int>(artifacts.size()), 2);
  QCOMPARE(artifacts[0].kind, QStringLiteral("artifact"));
  QCOMPARE(artifacts[1].kind, QStringLiteral("image"));
  QCOMPARE(hermes::ui::CompactUsageTokens(2400000), QStringLiteral("2.4M"));

  auto* output =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailArtifact_0"));
  QVERIFY(output != nullptr);
  QString opened;
  rail.on_artifact_open = [&opened](const hermes::ui::SessionArtifact& value) {
    opened = value.value;
  };
  QTest::mouseClick(output, Qt::LeftButton);
  QCOMPARE(opened, QStringLiteral("/tmp/report.html"));
}

void PreferencesTest::rightRailSteersAndStopsLiveAgents() {
  using hermes::ui::SubagentProgress;
  using hermes::ui::SubagentStatus;
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::RightRail rail(theme);
  rail.resize(320, 720);
  rail.show();

  QString steer_session;
  QString steer_id;
  QString steer_text;
  QString stop_session;
  QString stop_id;
  rail.on_steer_subagent =
      [&](const QString& session_id, const QString& subagent_id,
          const QString& text,
          hermes::ui::RightRail::SubagentControlDone done) {
        steer_session = session_id;
        steer_id = subagent_id;
        steer_text = text;
        done(QJsonObject{{QStringLiteral("status"), QStringLiteral("queued")}},
             QString());
      };
  rail.on_interrupt_subagent =
      [&](const QString& session_id, const QString& subagent_id,
          hermes::ui::RightRail::SubagentControlDone done) {
        stop_session = session_id;
        stop_id = subagent_id;
        done(QJsonObject{{QStringLiteral("found"), true}}, QString());
      };

  hermes::ui::ProfileSnapshot snapshot = Snapshot();
  snapshot.selected_session_id = QStringLiteral("s1");
  SubagentProgress agent;
  agent.id = QStringLiteral("a");
  agent.owner_session_id = QStringLiteral("owner");
  agent.goal = QStringLiteral("Audit pricing");
  agent.status = SubagentStatus::kRunning;
  agent.duration_seconds = 4.2;
  agent.current_tool = QStringLiteral("Web Search");
  agent.stream.push_back(hermes::ui::SubagentStreamEntry{
      .at_ms = 1000,
      .kind = QStringLiteral("tool"),
      .text = QStringLiteral("Web Search(\"competitor pricing\")"),
  });
  snapshot.subagents.push_back(agent);
  rail.SetSnapshot(snapshot);

  auto* agents_header =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailSection_agents"));
  QVERIFY(agents_header != nullptr);
  QVERIFY(agents_header->property("expanded").toBool());

  auto* row = rail.findChild<QLabel*>(QStringLiteral("rightRailAgent_a"));
  QVERIFY(row != nullptr);
  QVERIFY(row->text().contains(QStringLiteral("Running")));
  QVERIFY(row->text().contains(QStringLiteral("Audit pricing")));
  auto* activity =
      rail.findChild<QLabel*>(QStringLiteral("rightRailAgentActivity_a"));
  QVERIFY(activity != nullptr);
  QVERIFY(activity->text().contains(QStringLiteral("competitor pricing")));

  auto* header =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailAgentHeader_a"));
  QVERIFY(header != nullptr);
  header->click();
  auto* details =
      rail.findChild<QWidget*>(QStringLiteral("rightRailAgentDetails_a"));
  QVERIFY(details != nullptr);
  QVERIFY(details->isVisible());

  auto* input =
      rail.findChild<QLineEdit*>(QStringLiteral("rightRailAgentSteerInput_a"));
  QVERIFY(input != nullptr);
  auto* steer =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailAgentSteer_a"));
  QVERIFY(steer != nullptr);
  auto* stop =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailAgentStop_a"));
  QVERIFY(stop != nullptr);
  QVERIFY(steer->isVisible());
  QVERIFY(stop->isVisible());

  input->setText(QStringLiteral("focus on margins"));
  QVERIFY(steer->isEnabled());
  steer->click();
  QCOMPARE(steer_session, QStringLiteral("owner"));
  QCOMPARE(steer_id, QStringLiteral("a"));
  QCOMPARE(steer_text, QStringLiteral("focus on margins"));
  QCOMPARE(input->text(), QString());
  auto* feedback =
      rail.findChild<QLabel*>(QStringLiteral("rightRailAgentFeedback_a"));
  QVERIFY(feedback != nullptr);
  QVERIFY(feedback->text().contains(QStringLiteral("queued")));

  // A live snapshot refresh updates status labels without rebuilding the
  // controls, so a half-typed steer survives the event stream.
  input->setText(QStringLiteral("keep this draft"));
  rail.SetSnapshot(snapshot);
  QCOMPARE(
      rail.findChild<QLineEdit*>(QStringLiteral("rightRailAgentSteerInput_a")),
      input);
  QCOMPARE(input->text(), QStringLiteral("keep this draft"));

  stop->click();
  QCOMPARE(stop_session, QStringLiteral("owner"));
  QCOMPARE(stop_id, QStringLiteral("a"));
  QVERIFY(feedback->text().contains(QStringLiteral("Stop requested")));

  snapshot.subagents[0].status = SubagentStatus::kCompleted;
  snapshot.subagents[0].summary = QStringLiteral("Pricing verified");
  snapshot.subagents[0].duration_seconds = 65.0;
  rail.SetSnapshot(snapshot);
  QVERIFY(!steer->isVisible());
  QVERIFY(!stop->isVisible());
  QVERIFY(row->text().contains(QStringLiteral("Done")));
}

void PreferencesTest::rightRailPreviewsArtifactText() {
  QTemporaryDir home;
  QVERIFY(home.isValid());
  QFile file(home.filePath(QStringLiteral("report.txt")));
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write("Quarterly pricing report\nAll good.");
  file.close();

  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::RightRail rail(theme);
  rail.resize(286, 640);
  rail.show();

  hermes::ui::ProfileSnapshot snapshot = Snapshot();
  snapshot.home = home.path();
  snapshot.selected_session_id = QStringLiteral("s1");
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kArtifact,
      .text = QStringLiteral("Pricing report"),
      .detail = QStringLiteral("report.txt"),
  });
  snapshot.messages.push_back(message);
  rail.SetSnapshot(snapshot);

  auto* preview = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactPreview_0"));
  QVERIFY(preview != nullptr);
  preview->click();

  auto* body =
      rail.findChild<QLabel*>(QStringLiteral("rightRailArtifactPreviewBody"));
  QVERIFY(body != nullptr);
  QVERIFY(body->text().contains(QStringLiteral("Quarterly pricing report")));
  auto* title =
      rail.findChild<QLabel*>(QStringLiteral("rightRailArtifactPreviewTitle"));
  QVERIFY(title != nullptr);
  QCOMPARE(title->text(), QStringLiteral("Pricing report"));

  QString opened;
  rail.on_artifact_open = [&opened](const hermes::ui::SessionArtifact& value) {
    opened = value.value;
  };
  auto* open = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactPreviewOpen"));
  QVERIFY(open != nullptr);
  open->click();
  QCOMPARE(opened, QStringLiteral("report.txt"));
}

void PreferencesTest::rightRailKeepsArtifactScrollAcrossSnapshots() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::RightRail rail(theme);
  rail.resize(286, 300);
  rail.show();

  hermes::ui::ProfileSnapshot snapshot = Snapshot();
  snapshot.selected_session_id = QStringLiteral("s1");
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  for (int i = 0; i < 24; ++i) {
    message.blocks.push_back(hermes::ui::MessageBlock{
        .kind = hermes::ui::BlockKind::kArtifact,
        .text = QStringLiteral("Artifact %1").arg(i),
        .detail = QStringLiteral("/tmp/artifact-%1.txt").arg(i),
    });
  }
  snapshot.messages.push_back(message);
  rail.SetSnapshot(snapshot);

  QVERIFY(ExpandRailSection(rail, QStringLiteral("artifacts")));
  auto* pane =
      rail.findChild<QScrollArea*>(QStringLiteral("rightRailSectionsScroll"));
  QVERIFY(pane != nullptr);
  QCoreApplication::processEvents();
  auto* pane_bar = pane->verticalScrollBar();
  QVERIFY(pane_bar->maximum() > 0);
  pane_bar->setValue(pane_bar->maximum() / 2);
  const int kept_pane = pane_bar->value();
  QVERIFY(kept_pane > 0);

  // Force a real rebuild by changing the artifact set, then verify the list
  // scroll is restored after the deferred layout pass.
  snapshot.messages[0].blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kArtifact,
      .text = QStringLiteral("Artifact 24"),
      .detail = QStringLiteral("/tmp/artifact-24.txt"),
  });
  snapshot.revision = 2;
  rail.SetSnapshot(snapshot);
  QCoreApplication::processEvents();
  QTest::qWait(20);
  QCOMPARE(pane_bar->value(), kept_pane);

  // Periodic session polls resend the same transcript with a new revision.
  // They must neither rebuild the artifact tree nor move the reader.
  QPointer<QPushButton> tracked_row(
      rail.findChild<QPushButton*>(QStringLiteral("rightRailArtifact_0")));
  QVERIFY(tracked_row != nullptr);
  for (int i = 0; i < 5; ++i) {
    snapshot.revision = 3 + i;
    rail.SetSnapshot(snapshot);
    QCoreApplication::processEvents();
    QVERIFY(tracked_row != nullptr);
    QCOMPARE(pane_bar->value(), kept_pane);
  }

  // A selected HTML preview re-renders when the snapshot refreshes. Its
  // document scroll belongs to the reader too.
  QString long_html = QStringLiteral(
      "<!doctype html><html><head><title>Long Report</title></head><body>");
  for (int i = 0; i < 160; ++i) {
    long_html += QStringLiteral("<p>row %1</p>").arg(i);
  }
  long_html += QStringLiteral("</body></html>");
  hermes::ui::ProfileSnapshot html_snapshot = Snapshot();
  html_snapshot.selected_session_id = QStringLiteral("s2");
  hermes::ui::ChatMessage html_message;
  html_message.role = hermes::ui::MessageRole::kAssistant;
  html_message.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kCode,
      .text = long_html,
      .language = QStringLiteral("html"),
  });
  html_snapshot.messages.push_back(html_message);

  hermes::ui::RightRail html_rail(theme);
  html_rail.resize(286, 300);
  html_rail.show();
  html_rail.SetSnapshot(html_snapshot);
  QVERIFY(ExpandRailSection(html_rail, QStringLiteral("artifacts")));
  auto* artifact =
      html_rail.findChild<QPushButton*>(QStringLiteral("rightRailArtifact_0"));
  QVERIFY(artifact != nullptr);
  artifact->click();
  auto* document = html_rail.findChild<QTextBrowser*>(
      QStringLiteral("rightRailArtifactPreviewDocument"));
  QVERIFY(document != nullptr);
  QVERIFY(document->isVisible());
  QVERIFY(document->verticalScrollBar()->maximum() > 0);
  document->verticalScrollBar()->setValue(
      document->verticalScrollBar()->maximum() / 2);
  const int kept_document = document->verticalScrollBar()->value();
  QVERIFY(kept_document > 0);

  // Force the HTML artifact list to change so the preview is re-rendered.
  html_snapshot.messages[0].blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kArtifact,
      .text = QStringLiteral("Second file"),
      .detail = QStringLiteral("/tmp/second.txt"),
  });
  html_snapshot.revision = 2;
  html_rail.SetSnapshot(html_snapshot);
  QCoreApplication::processEvents();
  QTest::qWait(20);
  QCOMPARE(document->verticalScrollBar()->value(), kept_document);

  QPointer<QPushButton> tracked_html_row(
      html_rail.findChild<QPushButton*>(QStringLiteral("rightRailArtifact_0")));
  QVERIFY(tracked_html_row != nullptr);
  for (int i = 0; i < 5; ++i) {
    html_snapshot.revision = 3 + i;
    html_rail.SetSnapshot(html_snapshot);
    QCoreApplication::processEvents();
    QVERIFY(tracked_html_row != nullptr);
    QCOMPARE(document->verticalScrollBar()->value(), kept_document);
  }
}

void PreferencesTest::rightRailProjectGitTerminalPanes() {
  if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()) {
    QSKIP("git is not installed");
  }
  QTemporaryDir project;
  QVERIFY(project.isValid());
  const auto write_file = [&project](const QString& name,
                                     const QString& contents) {
    QFile file(QDir(project.path()).filePath(name));
    if (!file.open(QIODevice::WriteOnly)) {
      return false;
    }
    return file.write(contents.toUtf8()) >= 0;
  };
  QVERIFY(write_file(QStringLiteral("hello.txt"),
                     QStringLiteral("hello from project")));
  QVERIFY(write_file(QStringLiteral("README.md"),
                     QStringLiteral("# Project Atlas\n\n| Area | State |\n"
                                    "| --- | --- |\n| Files | Ready |\n")));
  QVERIFY(write_file(QStringLiteral("page.html"),
                     QStringLiteral("<!doctype html><html><body>"
                                    "<h1>Rendered page</h1></body></html>")));
  QVERIFY(write_file(QStringLiteral("main.py"),
                     QStringLiteral("print('project preview')\n")));
  QImage pixel(8, 8, QImage::Format_ARGB32);
  pixel.fill(QColor(QStringLiteral("#4c8dff")));
  QVERIFY(
      pixel.save(QDir(project.path()).filePath(QStringLiteral("pixel.png"))));
  const auto run_git = [&project](const QStringList& arguments) {
    QProcess process;
    process.setWorkingDirectory(project.path());
    process.start(QStringLiteral("git"), arguments);
    if (!process.waitForFinished(5000) || process.exitCode() != 0) {
      qWarning() << process.readAllStandardError();
      return false;
    }
    return true;
  };
  QVERIFY(run_git({QStringLiteral("init")}));
  QVERIFY(run_git({QStringLiteral("config"), QStringLiteral("user.email"),
                   QStringLiteral("test@example.com")}));
  QVERIFY(run_git({QStringLiteral("config"), QStringLiteral("user.name"),
                   QStringLiteral("Hermes Test")}));
  QVERIFY(run_git({QStringLiteral("add"), QStringLiteral("hello.txt")}));
  QVERIFY(run_git({QStringLiteral("commit"), QStringLiteral("-m"),
                   QStringLiteral("init")}));

  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::RightRail rail(theme);
  rail.resize(360, 700);
  rail.show();
  rail.SetProjectContext(QStringLiteral("p1"), QStringLiteral("Demo"),
                         project.path());
  QVERIFY(ExpandRailSection(rail, QStringLiteral("project")));
  QVERIFY(ExpandRailSection(rail, QStringLiteral("git")));
  QVERIFY(ExpandRailSection(rail, QStringLiteral("terminal")));

  auto* workspace =
      rail.findChild<QWidget*>(QStringLiteral("rightRailWorkspace"));
  auto* tree =
      rail.findChild<QTreeView*>(QStringLiteral("rightRailProjectTree"));
  auto* model = rail.findChild<QFileSystemModel*>();
  auto* preview =
      rail.findChild<QTextBrowser*>(QStringLiteral("rightRailProjectPreview"));
  QVERIFY(workspace != nullptr);
  QVERIFY(tree != nullptr);
  QVERIFY(model != nullptr);
  QVERIFY(preview != nullptr);
  const QModelIndex file_index =
      model->index(QDir(project.path()).filePath(QStringLiteral("hello.txt")));
  QVERIFY(file_index.isValid());
  QTRY_VERIFY(tree->rootIndex().isValid());
  QTRY_VERIFY(model->rowCount(tree->rootIndex()) >= 1);
  QVERIFY(!tree->isHeaderHidden());
  QHeaderView* project_header = tree->header();
  QVERIFY(project_header != nullptr);
  QCOMPARE(tree->horizontalScrollBarPolicy(), Qt::ScrollBarAsNeeded);
  QVERIFY(!project_header->stretchLastSection());
  QVERIFY(project_header->count() >= 4);
  for (int section = 0; section < project_header->count(); ++section) {
    QCOMPARE(project_header->sectionResizeMode(section),
             QHeaderView::Interactive);
  }
  QVERIFY(project_header->sectionSize(0) >= 200);
  const int widened_name = project_header->sectionSize(0) + 60;
  project_header->resizeSection(0, widened_name);
  QCOMPARE(project_header->sectionSize(0), widened_name);
  QTRY_VERIFY(tree->horizontalScrollBar()->maximum() > 0);
  QTRY_VERIFY(tree->visualRect(file_index).isValid());
  QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
                    tree->visualRect(file_index).center());
  QTRY_VERIFY(
      preview->toPlainText().contains(QStringLiteral("hello from project")));

  const auto preview_file = [&](const QString& name) {
    const QModelIndex index = model->index(QDir(project.path()).filePath(name));
    if (!index.isValid()) {
      return false;
    }
    tree->scrollTo(index);
    QCoreApplication::processEvents();
    QRect rect = tree->visualRect(index);
    for (int attempt = 0; attempt < 100 && !rect.isValid(); ++attempt) {
      QTest::qWait(10);
      rect = tree->visualRect(index);
    }
    if (!rect.isValid()) {
      return false;
    }
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
                      rect.center());
    return true;
  };
  QVERIFY(preview_file(QStringLiteral("README.md")));
  QTRY_VERIFY(preview->toPlainText().contains(QStringLiteral("Project Atlas")));
  QCOMPARE(preview->document()->defaultFont().pixelSize(), 13);
  QVERIFY(preview->toHtml().contains(QStringLiteral("<table")));
  QVERIFY(preview_file(QStringLiteral("page.html")));
  QTRY_VERIFY(preview->toPlainText().contains(QStringLiteral("Rendered page")));
  QVERIFY(preview_file(QStringLiteral("pixel.png")));
  QTRY_VERIFY(preview->document()->toHtml().contains(QStringLiteral("<img")));
  QVERIFY(preview_file(QStringLiteral("main.py")));
  QTRY_VERIFY(
      preview->toPlainText().contains(QStringLiteral("project preview")));
  QCOMPARE(preview->document()->defaultFont().pixelSize(), 12);
  QCOMPARE(preview->document()->defaultFont().family(),
           theme.MonoFont(12, QFont::Normal).family());

  auto* git_pane = rail.findChild<QWidget*>(QStringLiteral("rightRailGitPane"));
  auto* git_branch =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitBranch"));
  auto* git_summary =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitSummary"));
  auto* git_message =
      rail.findChild<QPlainTextEdit*>(QStringLiteral("rightRailGitMessage"));
  auto* git_message_status =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitMessageStatus"));
  auto* git_refresh =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitRefresh"));
  auto* git_commit =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitCommit"));
  auto* git_push =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitPush"));
  QVERIFY(git_pane != nullptr);
  QVERIFY(git_branch != nullptr);
  QVERIFY(git_summary != nullptr);
  QVERIFY(git_message != nullptr);
  QVERIFY(git_message_status != nullptr);
  QVERIFY(git_refresh != nullptr);
  QVERIFY(git_commit != nullptr);
  QVERIFY(git_push != nullptr);
  QCOMPARE(git_push->text(), QStringLiteral("Commit & Push"));
  QVERIFY(git_refresh->property("railAction").toBool());
  const hermes::ui::Theme dark = hermes::ui::Theme::Dark();
  rail.SetTheme(dark);
  QVERIFY(rail.styleSheet().contains(dark.surface.name()));
  QVERIFY(rail.styleSheet().contains(dark.code_background.name()));
  QCOMPARE(rail.findChild<QLabel*>(QStringLiteral("rightRailTitle"))
               ->font()
               .pixelSize(),
           dark.UiFont(12, QFont::DemiBold).pixelSize());
  QCOMPARE(rail.findChild<QPushButton*>(QStringLiteral("rightRailSection_git"))
               ->font()
               .pixelSize(),
           dark.UiFont(11, QFont::DemiBold).pixelSize());
  QVERIFY(
      git_message_status->styleSheet().contains(dark.text_secondary.name()));
  // Switching themes re-renders the open Markdown document instead of leaving
  // the old theme's table fills and body font in place.
  QVERIFY(preview_file(QStringLiteral("README.md")));
  QTRY_VERIFY(preview->toPlainText().contains(QStringLiteral("Project Atlas")));
  QCOMPARE(preview->document()->defaultFont().pixelSize(),
           dark.UiFont(13, QFont::Normal).pixelSize());
  rail.SetTheme(theme);
  QCOMPARE(preview->document()->defaultFont().pixelSize(),
           theme.UiFont(13, QFont::Normal).pixelSize());
  QVERIFY(git_pane->isVisible());
  QTRY_VERIFY(!git_branch->text().isEmpty() &&
              git_branch->text() != QStringLiteral("Checking branch…"));
  QVERIFY(git_push->isEnabled());
  const auto has_git_path = [&rail](const QString& path) {
    for (QPushButton* button : rail.findChildren<QPushButton*>()) {
      if (button->property("gitChangePath").toBool() &&
          button->text().contains(path)) {
        return true;
      }
    }
    return false;
  };

  QVERIFY(write_file(QStringLiteral("second.txt"),
                     QStringLiteral("second change")));
  git_refresh->click();
  QTRY_VERIFY(has_git_path(QStringLiteral("second.txt")));
  QTRY_VERIFY(git_summary->text().contains(QStringLiteral("changed")));
  auto* stage_all =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitStageAll"));
  QVERIFY(stage_all != nullptr);
  stage_all->click();
  QTRY_VERIFY(git_commit->isEnabled());
  git_message->setPlainText(QStringLiteral("add second"));
  git_commit->click();
  QTRY_VERIFY(git_message->toPlainText().isEmpty());
  QTRY_COMPARE(git_message_status->text(), QStringLiteral("Committed."));
  QTRY_VERIFY(!has_git_path(QStringLiteral("second.txt")));

  auto* terminal_pane =
      rail.findChild<QWidget*>(QStringLiteral("rightRailTerminalPane"));
  auto* terminal = rail.findChild<hermes::ui::TerminalWidget*>(
      QStringLiteral("rightRailTerminalOutput"));
  QVERIFY(terminal_pane != nullptr);
  QVERIFY(terminal != nullptr);
  QVERIFY(terminal_pane->isVisible());
  auto* terminal_copy =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailTerminalCopy"));
  auto* terminal_paste =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailTerminalPaste"));
  QVERIFY(terminal_copy != nullptr);
  QVERIFY(terminal_paste != nullptr);
  QTRY_VERIFY_WITH_TIMEOUT(terminal->IsRunning(), 3000);
  terminal->RunCommandForTest(
      QStringLiteral("printf '__hermes_terminal_ok__\\n'"));
  QTRY_VERIFY_WITH_TIMEOUT(terminal->PlainTextForTest().contains(
                               QStringLiteral("__hermes_terminal_ok__")),
                           3000);
  terminal->SelectAll();
  QGuiApplication::clipboard()->clear();
  terminal_copy->click();
  QVERIFY(QGuiApplication::clipboard()->text().contains(
      QStringLiteral("__hermes_terminal_ok__")));
  QGuiApplication::clipboard()->setText(
      QStringLiteral("printf '__hermes_terminal_paste__\\n'\r"));
  terminal_paste->click();
  QTRY_VERIFY_WITH_TIMEOUT(terminal->PlainTextForTest().contains(
                               QStringLiteral("__hermes_terminal_paste__")),
                           3000);

  auto* git_generate =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitGenerate"));
  QVERIFY(git_generate != nullptr);
  QString generated_diff;
  QString generated_recent;
  rail.on_generate_commit_message =
      [&](const QString& diff, const QString& recent_commits, const QString&,
          std::function<void(const QString&, const QString&)> done) {
        generated_diff = diff;
        generated_recent = recent_commits;
        done(QStringLiteral("feat: AI generated subject"), QString());
      };
  QVERIFY(write_file(QStringLiteral("ai.txt"),
                     QStringLiteral("ai-assisted change")));
  git_refresh->click();
  QTRY_VERIFY(has_git_path(QStringLiteral("ai.txt")));
  QTRY_VERIFY(git_generate->isEnabled());
  git_generate->click();
  QTRY_VERIFY(generated_diff.contains(QStringLiteral("ai.txt")));
  QTRY_VERIFY(generated_recent.contains(QStringLiteral("add second")));
  QTRY_COMPARE(git_message->toPlainText(),
               QStringLiteral("feat: AI generated subject"));
  QTRY_COMPARE(git_message_status->text(),
               QStringLiteral("Generated · review and commit."));

  auto* collapse =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailCollapse"));
  auto* collapsed_bar =
      rail.findChild<QWidget*>(QStringLiteral("rightRailCollapsedBar"));
  QVERIFY(collapse != nullptr);
  QVERIFY(collapsed_bar != nullptr);
  collapse->click();
  QVERIFY(rail.IsCollapsed());
  QTRY_COMPARE(rail.width(), 44);
  QVERIFY(workspace->isHidden());
  QVERIFY(collapsed_bar->isVisible());
  auto* collapsed_git =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailCollapsedTab1"));
  QVERIFY(collapsed_git != nullptr);
  collapsed_git->click();
  QVERIFY(!rail.IsCollapsed());
  QTRY_VERIFY(workspace->isVisible());
  QVERIFY(git_pane->isVisible());
  QCOMPARE(rail.findChild<QPushButton*>(QStringLiteral("rightRailSection_git"))
               ->property("expanded")
               .toBool(),
           true);
}

void PreferencesTest::flowLayoutWrapsRowsAtNarrowWidths() {
  QWidget host;
  auto* layout = new hermes::ui::FlowLayout(&host);
  auto* first = new QPushButton(QStringLiteral("One"), &host);
  auto* second = new QPushButton(QStringLiteral("Two"), &host);
  auto* third = new QPushButton(QStringLiteral("Three"), &host);
  first->setFixedSize(100, 24);
  second->setFixedSize(100, 24);
  third->setFixedSize(100, 24);
  layout->addWidget(first);
  layout->addWidget(second);
  layout->addWidget(third);
  host.resize(220, 200);
  host.show();
  QCoreApplication::processEvents();
  QCOMPARE(layout->heightForWidth(500), 24);
  QCOMPARE(layout->heightForWidth(220), 52);
  QCOMPARE(first->geometry().top(), 0);
  QCOMPARE(second->geometry().top(), 0);
  QCOMPARE(third->geometry().top(), 28);
  QCOMPARE(third->geometry().left(), 0);
}

void PreferencesTest::artifactDetectionAndNamingMatchDesktop() {
  using hermes::ui::ArtifactContentHash;
  using hermes::ui::ArtifactDetection;
  using hermes::ui::ArtifactDownloadName;
  using hermes::ui::ArtifactKind;
  using hermes::ui::ArtifactSlug;
  using hermes::ui::DetectArtifact;

  const QString html_doc =
      QStringLiteral(
          "<!doctype html><html><head><title>Budget Dashboard</title></head>"
          "<body><h1>Quarterly plan</h1><p>") +
      QString(180, QLatin1Char('x')) + QStringLiteral("</p></body></html>");
  const auto html = DetectArtifact(QStringLiteral("html"), html_doc);
  QVERIFY(html.has_value());
  QCOMPARE(html->kind, ArtifactKind::kHtml);
  QCOMPARE(html->title, QStringLiteral("Budget Dashboard"));
  QVERIFY(!DetectArtifact(QStringLiteral("html"),
                          QStringLiteral("<div class=\"chip\">hello</div>"))
               .has_value());
  const QString h1_doc = QStringLiteral(
                             "<!doctype html><html><body><h1>Budget "
                             "<em>Dashboard</em></h1>") +
                         QStringLiteral("<div>x</div>").repeated(30) +
                         QStringLiteral("</body></html>");
  QCOMPARE(DetectArtifact(QStringLiteral("html"), h1_doc)->title,
           QStringLiteral("Budget Dashboard"));
  const QString fragment = QStringLiteral("<section><p>") +
                           QString(1250, QLatin1Char('y')) +
                           QStringLiteral("</p></section>");
  QVERIFY(DetectArtifact(QStringLiteral("html"), fragment).has_value());

  QString svg =
      QStringLiteral("<svg viewBox=\"0 0 10 10\"><title>Org Chart</title>");
  svg += QString(2100, QLatin1Char(' '));
  svg += QStringLiteral("<rect width=\"10\" height=\"10\"/></svg>");
  const auto svg_detection = DetectArtifact(QStringLiteral("svg"), svg);
  QVERIFY(svg_detection.has_value());
  QCOMPARE(svg_detection->kind, ArtifactKind::kSvg);
  QCOMPARE(svg_detection->title, QStringLiteral("Org Chart"));
  QVERIFY(!DetectArtifact(
               QStringLiteral("svg"),
               QStringLiteral("<svg><rect width=\"10\" height=\"10\"/></svg>"))
               .has_value());

  QVERIFY(
      !DetectArtifact(QStringLiteral("python"), QStringLiteral("print(\"hi\")"))
           .has_value());
  QString long_code = QStringLiteral("// dashboard.py\n");
  for (int line = 0; line < 52; ++line) {
    long_code += QStringLiteral("print('line %1')\n").arg(line);
  }
  const auto code = DetectArtifact(QStringLiteral("python"), long_code);
  QVERIFY(code.has_value());
  QCOMPARE(code->kind, ArtifactKind::kCode);
  QCOMPARE(code->title, QStringLiteral("dashboard.py"));
  QVERIFY(!DetectArtifact(QStringLiteral("text"), long_code).has_value());
  QVERIFY(!DetectArtifact(QStringLiteral("markdown"), long_code).has_value());
  QVERIFY(!DetectArtifact(QStringLiteral("diff"), long_code).has_value());
  QVERIFY(!DetectArtifact(QStringLiteral("mermaid"), long_code).has_value());
  QVERIFY(!DetectArtifact(QStringLiteral("listing"), long_code).has_value());

  QString declaration_code;
  for (int line = 0; line < 52; ++line) {
    declaration_code += QStringLiteral("const row%1 = %1;\n").arg(line);
  }
  declaration_code =
      QStringLiteral("export function buildDashboard() {\n") + declaration_code;
  const auto declaration =
      DetectArtifact(QStringLiteral("typescript"), declaration_code);
  QVERIFY(declaration.has_value());
  QCOMPARE(declaration->title, QStringLiteral("buildDashboard"));

  QCOMPARE(
      ArtifactSlug(ArtifactDetection{ArtifactKind::kCode, QStringLiteral("ts"),
                                     QStringLiteral("!!!")}),
      QStringLiteral("code:ts:untitled"));
  QCOMPARE(ArtifactContentHash(QStringLiteral("abc")),
           ArtifactContentHash(QStringLiteral("abc")));
  QVERIFY(ArtifactContentHash(QStringLiteral("abc")) !=
          ArtifactContentHash(QStringLiteral("abd")));
  QCOMPARE(ArtifactDownloadName(ArtifactKind::kCode, QStringLiteral("python"),
                                QStringLiteral("server.py")),
           QStringLiteral("server.py"));
  QCOMPARE(ArtifactDownloadName(ArtifactKind::kHtml, QStringLiteral("html"),
                                QStringLiteral("Pomodoro Timer")),
           QStringLiteral("Pomodoro-Timer.html"));
  QCOMPARE(ArtifactDownloadName(ArtifactKind::kSvg, QStringLiteral("svg"),
                                QStringLiteral("Org Chart")),
           QStringLiteral("Org-Chart.svg"));
  QCOMPARE(
      ArtifactDownloadName(ArtifactKind::kCode, QStringLiteral("typescript"),
                           QStringLiteral("buildDashboard")),
      QStringLiteral("buildDashboard.ts"));
  QCOMPARE(ArtifactDownloadName(ArtifactKind::kCode,
                                QStringLiteral("unknownlang"), QString()),
           QStringLiteral("artifact.txt"));
}

void PreferencesTest::rightRailBrowsesGeneratedArtifactVersions() {
  const auto version = [](const QString& marker) {
    QString code = QStringLiteral("// dashboard.py\n");
    for (int line = 0; line < 52; ++line) {
      code += QStringLiteral("print('line %1')\n").arg(line);
    }
    code += marker + QStringLiteral("\n");
    return code;
  };

  hermes::ui::ProfileSnapshot snapshot = Snapshot();
  snapshot.selected_session_id = QStringLiteral("s1");
  const QStringList markers = {QStringLiteral("first version"),
                               QStringLiteral("second version"),
                               QStringLiteral("third version")};
  for (int index = 0; index < markers.size(); ++index) {
    hermes::ui::ChatMessage message;
    message.role = hermes::ui::MessageRole::kAssistant;
    message.timestamp = QDateTime::currentDateTime().addSecs(index);
    message.blocks.push_back(hermes::ui::MessageBlock{
        .kind = hermes::ui::BlockKind::kCode,
        .text = version(markers[index]),
        .language = QStringLiteral("python"),
    });
    snapshot.messages.push_back(message);
  }
  hermes::ui::ChatMessage duplicate;
  duplicate.role = hermes::ui::MessageRole::kAssistant;
  duplicate.timestamp = QDateTime::currentDateTime().addSecs(10);
  duplicate.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kCode,
      .text = version(QStringLiteral("third version")),
      .language = QStringLiteral("python"),
  });
  snapshot.messages.push_back(duplicate);

  const auto records = hermes::ui::CollectGeneratedArtifacts(
      snapshot.messages, QStringLiteral("s1"));
  QCOMPARE(static_cast<int>(records.size()), 1);
  QCOMPARE(records[0].title, QStringLiteral("dashboard.py"));
  QCOMPARE(static_cast<int>(records[0].versions.size()), 3);
  QVERIFY(records[0].versions.back().content.contains(QStringLiteral("third")));

  const auto artifacts = hermes::ui::CollectSessionArtifacts(
      snapshot.messages, QStringLiteral("s1"));
  QCOMPARE(static_cast<int>(artifacts.size()), 1);
  QVERIFY(artifacts[0].generated);
  QCOMPARE(artifacts[0].version_index, 2);
  QCOMPARE(artifacts[0].session_id, QStringLiteral("s1"));
  QVERIFY(artifacts[0].id.startsWith(QStringLiteral("s1:")));

  // Generated outputs bind to the selected session's project. The sidebar
  // scope can stay All projects; the resolver maps the project id to the same
  // label/root the Artifacts page uses.
  hermes::ui::SessionSummary session_row;
  session_row.id = QStringLiteral("s1");
  session_row.project_id = QStringLiteral("proj-a");
  snapshot.sessions.push_back(session_row);

  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::RightRail rail(theme);
  rail.resize(286, 640);
  rail.show();
  rail.SetProjectBindingResolver(
      [](const QString& project_id, QString* label, QString* root) {
        if (project_id != QStringLiteral("proj-a")) {
          return false;
        }
        *label = QStringLiteral("Demo project");
        *root = QStringLiteral("/tmp/demo-project");
        return true;
      });
  rail.SetSnapshot(snapshot);
  QVERIFY(ExpandRailSection(rail, QStringLiteral("artifacts")));

  QString opened_value;
  rail.on_artifact_open =
      [&opened_value](const hermes::ui::SessionArtifact& artifact) {
        opened_value = artifact.value;
      };
  QString opened_project;
  rail.on_artifact_project_open = [&opened_project](const QString& id) {
    opened_project = id;
  };
  hermes::ui::SessionArtifact saved;
  QString saved_name;
  rail.on_artifact_save = [&saved, &saved_name](
                              const hermes::ui::SessionArtifact& artifact,
                              const QString& name) {
    saved = artifact;
    saved_name = name;
  };

  auto* card =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailArtifact_0"));
  QVERIFY(card != nullptr);
  QVERIFY(card->text().contains(QStringLiteral("dashboard.py")));
  QVERIFY(card->text().contains(QStringLiteral("3 version(s)")));
  card->click();
  QVERIFY(opened_value.isEmpty());

  auto* title =
      rail.findChild<QLabel*>(QStringLiteral("rightRailArtifactPreviewTitle"));
  QVERIFY(title != nullptr);
  QCOMPARE(title->text(), QStringLiteral("dashboard.py"));
  auto* body =
      rail.findChild<QLabel*>(QStringLiteral("rightRailArtifactPreviewBody"));
  QVERIFY(body != nullptr);
  QVERIFY(body->isVisible());
  QVERIFY(body->text().contains(QStringLiteral("third version")));
  auto* version_label =
      rail.findChild<QLabel*>(QStringLiteral("rightRailArtifactVersionLabel"));
  QVERIFY(version_label != nullptr);
  QCOMPARE(version_label->text(), QStringLiteral("v3 of 3"));

  auto* previous = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactVersionPrev"));
  auto* next = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactVersionNext"));
  QVERIFY(previous != nullptr);
  QVERIFY(next != nullptr);
  QVERIFY(previous->isEnabled());
  QVERIFY(!next->isEnabled());
  previous->click();
  QCOMPARE(version_label->text(), QStringLiteral("v2 of 3"));
  QVERIFY(body->text().contains(QStringLiteral("second version")));
  next->click();
  QCOMPARE(version_label->text(), QStringLiteral("v3 of 3"));
  QVERIFY(body->text().contains(QStringLiteral("third version")));

  auto* copy = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactPreviewCopy"));
  QVERIFY(copy != nullptr);
  copy->click();
  QVERIFY(QGuiApplication::clipboard()->text().contains(
      QStringLiteral("third version")));

  auto* project =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailArtifactProject"));
  QVERIFY(project != nullptr);
  QVERIFY(project->isVisible());
  QVERIFY(project->text().contains(QStringLiteral("Demo project")));
  project->click();
  QCOMPARE(opened_project, QStringLiteral("proj-a"));

  auto* save = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactPreviewSave"));
  QVERIFY(save != nullptr);
  save->click();
  QCOMPARE(saved_name, QStringLiteral("dashboard.py"));
  QCOMPARE(saved.project_id, QStringLiteral("proj-a"));
  QCOMPARE(saved.project_label, QStringLiteral("Demo project"));
  QCOMPARE(saved.project_root, QStringLiteral("/tmp/demo-project"));
  QCOMPARE(saved.session_id, QStringLiteral("s1"));
  QCOMPARE(static_cast<int>(saved.versions.size()), 3);
  QCOMPARE(saved.version_index, 2);
}

void PreferencesTest::rightRailRendersHtmlArtifactAndSource() {
  const QString html = QStringLiteral(
                           "<!doctype html><html><head><title>Pomodoro "
                           "Timer</title></head><body><h1>Pomodoro</h1><p>") +
                       QString(180, QLatin1Char('x')) +
                       QStringLiteral("</p></body></html>");

  hermes::ui::ProfileSnapshot snapshot = Snapshot();
  snapshot.selected_session_id = QStringLiteral("s1");
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.timestamp = QDateTime::currentDateTime();
  message.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kCode,
      .text = html,
      .language = QStringLiteral("html"),
  });
  snapshot.messages.push_back(message);

  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::RightRail rail(theme);
  rail.resize(286, 640);
  rail.show();
  rail.SetSnapshot(snapshot);
  QVERIFY(ExpandRailSection(rail, QStringLiteral("artifacts")));

  auto* card =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailArtifact_0"));
  QVERIFY(card != nullptr);
  QVERIFY(card->text().contains(QStringLiteral("Pomodoro Timer")));
  card->click();

  auto* document = rail.findChild<QTextBrowser*>(
      QStringLiteral("rightRailArtifactPreviewDocument"));
  auto* body =
      rail.findChild<QLabel*>(QStringLiteral("rightRailArtifactPreviewBody"));
  auto* source = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactPreviewSource"));
  auto* copy = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactPreviewCopy"));
  QVERIFY(document != nullptr);
  QVERIFY(body != nullptr);
  QVERIFY(source != nullptr);
  QVERIFY(copy != nullptr);
  QVERIFY(document->isVisible());
  QVERIFY(document->toPlainText().contains(QStringLiteral("Pomodoro")));
  QVERIFY(!body->isVisible());
  QCOMPARE(source->text(), QStringLiteral("Source"));

  source->click();
  QCOMPARE(source->text(), QStringLiteral("Rendered"));
  QVERIFY(body->isVisible());
  QVERIFY(body->text().contains(QStringLiteral("<title>")));
  QVERIFY(!document->isVisible());

  source->click();
  QVERIFY(document->isVisible());
  QVERIFY(!body->isVisible());
  copy->click();
  QCOMPARE(QGuiApplication::clipboard()->text(), html);

  const QString svg =
      QStringLiteral(
          "<svg xmlns=\"http://www.w3.org/2000/svg\" "
          "viewBox=\"0 0 100 100\"><title>Org Chart</title>") +
      QStringLiteral("<rect x=\"1\" y=\"2\" width=\"3\" height=\"4\"/>")
          .repeated(80) +
      QStringLiteral("</svg>");
  hermes::ui::ProfileSnapshot svg_snapshot = Snapshot();
  svg_snapshot.selected_session_id = QStringLiteral("s2");
  hermes::ui::ChatMessage svg_message;
  svg_message.role = hermes::ui::MessageRole::kAssistant;
  svg_message.timestamp = QDateTime::currentDateTime();
  svg_message.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kCode,
      .text = svg,
      .language = QStringLiteral("svg"),
  });
  svg_snapshot.messages.push_back(svg_message);
  hermes::ui::RightRail svg_rail(theme);
  svg_rail.resize(286, 640);
  svg_rail.show();
  svg_rail.SetSnapshot(svg_snapshot);
  QVERIFY(ExpandRailSection(svg_rail, QStringLiteral("artifacts")));
  card =
      svg_rail.findChild<QPushButton*>(QStringLiteral("rightRailArtifact_0"));
  QVERIFY(card != nullptr);
  card->click();
  auto* svg_widget = svg_rail.findChild<QSvgWidget*>(
      QStringLiteral("rightRailArtifactPreviewSvg"));
  QVERIFY(svg_widget != nullptr);
  QSvgRenderer direct_svg(svg.toUtf8());
  QVERIFY(direct_svg.isValid());
  QVERIFY(svg_widget->renderer() != nullptr);
  QVERIFY(svg_widget->renderer()->isValid());
  QVERIFY(svg_widget->isVisible());
  auto* svg_source = svg_rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactPreviewSource"));
  auto* svg_body = svg_rail.findChild<QLabel*>(
      QStringLiteral("rightRailArtifactPreviewBody"));
  QVERIFY(svg_source != nullptr);
  QVERIFY(svg_body != nullptr);
  svg_source->click();
  QVERIFY(svg_body->isVisible());
  QVERIFY(svg_body->text().contains(QStringLiteral("<svg")));
  QVERIFY(!svg_widget->isVisible());
}

void PreferencesTest::rightRailPreviewsGeneratedMarkdownInSidebar() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::RightRail rail(theme);
  rail.resize(286, 640);
  rail.show();

  hermes::ui::ProfileSnapshot snapshot = Snapshot();
  snapshot.selected_session_id = QStringLiteral("s1");
  rail.SetSnapshot(snapshot);

  rail.PreviewGeneratedText(
      QStringLiteral("# Release\n\n**Shipped** the native sidebar.\n\n"
                     "| Item | State |\n|:--|--:|\n| copy | ready |"),
      QStringLiteral("markdown"));
  QCoreApplication::processEvents();

  auto* document = rail.findChild<QTextBrowser*>(
      QStringLiteral("rightRailArtifactPreviewDocument"));
  auto* body =
      rail.findChild<QLabel*>(QStringLiteral("rightRailArtifactPreviewBody"));
  auto* title =
      rail.findChild<QLabel*>(QStringLiteral("rightRailArtifactPreviewTitle"));
  auto* browser = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactPreviewBrowser"));
  auto* source = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactPreviewSource"));
  auto* copy = rail.findChild<QPushButton*>(
      QStringLiteral("rightRailArtifactPreviewCopy"));
  QVERIFY(document != nullptr);
  QVERIFY(body != nullptr);
  QVERIFY(title != nullptr);
  QVERIFY(browser != nullptr);
  QVERIFY(source != nullptr);
  QVERIFY(copy != nullptr);
  QVERIFY(title->text().contains(QStringLiteral("MARKDOWN")));
  QVERIFY(document->isVisible());
  QVERIFY(!body->isVisible());
  QVERIFY(document->toPlainText().contains(QStringLiteral("Release")));
  QVERIFY(document->toPlainText().contains(QStringLiteral("Shipped")));
  QVERIFY(document->toPlainText().contains(QStringLiteral("ready")));
  QCOMPARE(browser->text(), QStringLiteral("Open in Browser"));
  QVERIFY(browser->isVisible());
  QGuiApplication::clipboard()->clear();
  copy->click();
  QVERIFY(QGuiApplication::clipboard()->text().startsWith(
      QStringLiteral("# Release")));

  source->click();
  QVERIFY(body->isVisible());
  QVERIFY(body->text().contains(QStringLiteral("# Release")));
  QVERIFY(!document->isVisible());
  source->click();
  QVERIFY(document->isVisible());

  // A transient transcript preview must survive periodic polling, but a
  // session change owns a different transcript and must close it.
  hermes::ui::ProfileSnapshot same = snapshot;
  same.revision = 2;
  rail.SetSnapshot(same);
  QCoreApplication::processEvents();
  QVERIFY(document->isVisible());

  hermes::ui::ProfileSnapshot other = snapshot;
  other.selected_session_id = QStringLiteral("s2");
  other.revision = 3;
  rail.SetSnapshot(other);
  QCoreApplication::processEvents();
  QVERIFY(!document->isVisible());
  QVERIFY(!body->isVisible());

  // CSV preview uses the same sidebar surface and table renderer.
  rail.PreviewGeneratedText(QStringLiteral("name,count\nalpha,2\nbeta,9"),
                            QStringLiteral("csv"));
  QCoreApplication::processEvents();
  QVERIFY(document->isVisible());
  QVERIFY(document->toPlainText().contains(QStringLiteral("alpha")));
  QVERIFY(document->toPlainText().contains(QStringLiteral("beta")));
  QVERIFY(document->toHtml().contains(QStringLiteral("<table")));
}

void PreferencesTest::rightRailShowsTodoTimelineAndFiltersPrompts() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::RightRail rail(theme);
  rail.resize(286, 640);
  rail.show();

  hermes::ui::ProfileSnapshot snapshot = Snapshot();
  snapshot.selected_session_id = QStringLiteral("s1");
  snapshot.todo_revision = 3;
  snapshot.todos = {
      hermes::ui::TodoItem{.id = QStringLiteral("1"),
                           .content = QStringLiteral("Audit pricing"),
                           .status = QStringLiteral("in_progress")},
      hermes::ui::TodoItem{.id = QStringLiteral("2"),
                           .content = QStringLiteral("Write report"),
                           .status = QStringLiteral("completed")},
  };
  hermes::ui::ChatMessage first;
  first.role = hermes::ui::MessageRole::kUser;
  first.row_id = 11;
  first.timestamp = QDateTime::currentDateTime();
  first.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kParagraph,
      .text = QStringLiteral("First prompt about pricing"),
  });
  hermes::ui::ChatMessage reply;
  reply.role = hermes::ui::MessageRole::kAssistant;
  reply.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kParagraph,
      .text = QStringLiteral("Assistant reply"),
  });
  const QString second_prompt =
      QStringLiteral("Second prompt about reports with a long tail ") +
      QString(140, QLatin1Char('r'));
  hermes::ui::ChatMessage second;
  second.role = hermes::ui::MessageRole::kUser;
  second.row_id = 22;
  second.timestamp = QDateTime::currentDateTime().addSecs(60);
  second.blocks.push_back(hermes::ui::MessageBlock{
      .kind = hermes::ui::BlockKind::kParagraph,
      .text = second_prompt,
  });
  snapshot.messages = {first, reply, second};
  rail.SetSnapshot(snapshot);
  QVERIFY(ExpandRailSection(rail, QStringLiteral("todos")));
  QVERIFY(ExpandRailSection(rail, QStringLiteral("timeline")));

  const auto* summary =
      rail.findChild<QLabel*>(QStringLiteral("rightRailTodoSummary"));
  QVERIFY(summary != nullptr);
  QCOMPARE(summary->text(), QStringLiteral("1 active · 1 done"));
  auto* todo = rail.findChild<QLabel*>(QStringLiteral("rightRailTodo_1"));
  QVERIFY(todo != nullptr);
  QVERIFY(todo->text().contains(QStringLiteral("[>] Audit pricing")));
  QVERIFY(!rail.findChild<QLabel*>(QStringLiteral("rightRailTodosEmpty"))
               ->isVisible());

  // Streaming publishes the same todo and timeline content repeatedly. Keep
  // the existing widgets instead of deleting and recreating them on every
  // revision.
  QPointer<QLabel> todo_guard(todo);
  rail.SetSnapshot(snapshot);
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCoreApplication::processEvents();
  QCOMPARE(todo_guard.data(), todo);

  snapshot.todos[0].content = QStringLiteral("Audit pricing v2");
  rail.SetSnapshot(snapshot);
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCoreApplication::processEvents();
  QVERIFY(todo_guard.isNull());
  const auto* updated_todo =
      rail.findChild<QLabel*>(QStringLiteral("rightRailTodo_1"));
  QVERIFY(updated_todo != nullptr);
  QVERIFY(updated_todo->text().contains(QStringLiteral("Audit pricing v2")));
  snapshot.todos[0].content = QStringLiteral("Audit pricing");
  rail.SetSnapshot(snapshot);
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCoreApplication::processEvents();

  const auto entries = hermes::ui::CollectTimelineEntries(snapshot.messages);
  QCOMPARE(static_cast<int>(entries.size()), 2);
  QCOMPARE(entries[0].row_id, qint64{11});
  QVERIFY(entries[1].preview.startsWith(
      QStringLiteral("Second prompt about reports")));
  auto* second_button =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailTimeline_1"));
  QVERIFY(second_button != nullptr);
  auto* second_preview =
      rail.findChild<QLabel*>(QStringLiteral("rightRailTimelinePreview_1"));
  auto* second_time =
      rail.findChild<QLabel*>(QStringLiteral("rightRailTimelineTime_1"));
  QVERIFY(second_preview != nullptr);
  QVERIFY(second_time != nullptr);
  QVERIFY(second_preview->wordWrap());
  QVERIFY(second_preview->text().startsWith(
      QStringLiteral("Second prompt about reports")));
  QVERIFY(second_button->toolTip().contains(QStringLiteral("width:360px")));
  QVERIFY(second_button->toolTip().contains(
      QStringLiteral("Second prompt about reports")));
  QVERIFY(second_button->toolTip().contains(QStringLiteral("rrrr")));
  QTextDocument tip_document;
  tip_document.setHtml(second_button->toolTip());
  tip_document.setTextWidth(360);
  const QFontMetrics tip_metrics(tip_document.defaultFont());
  QVERIFY(tip_document.size().height() > tip_metrics.lineSpacing() * 2);
  QVERIFY(second_button->focusPolicy() == Qt::StrongFocus);
  QVERIFY(rail.styleSheet().contains(
      QStringLiteral("railTimelineRow=\"true\"]:focus")));
  QVERIFY(rail.styleSheet().contains(
      QStringLiteral("railTimelineRow=\"true\"]:pressed")));
  rail.layout()->activate();
  QCoreApplication::processEvents();
  QVERIFY(second_preview->width() > 0);
  QVERIFY(second_preview->width() <= second_button->width());
  QVERIFY(second_preview->height() >=
          second_preview->fontMetrics().lineSpacing() * 2);
  qint64 opened = 0;
  rail.on_timeline_open = [&opened](qint64 row_id) { opened = row_id; };
  QTest::mouseClick(second_button, Qt::LeftButton);
  QCOMPARE(opened, qint64{22});

  auto* search =
      rail.findChild<QLineEdit*>(QStringLiteral("rightRailTimelineSearch"));
  QVERIFY(search != nullptr);
  search->setText(QStringLiteral("second"));
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCoreApplication::processEvents();
  QVERIFY(rail.findChild<QPushButton*>(QStringLiteral("rightRailTimeline_1")) ==
          nullptr);
  auto* filtered =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailTimeline_0"));
  QVERIFY(filtered != nullptr);
  auto* filtered_preview =
      rail.findChild<QLabel*>(QStringLiteral("rightRailTimelinePreview_0"));
  QVERIFY(filtered_preview != nullptr);
  QVERIFY(filtered_preview->text().contains(QStringLiteral("Second prompt")));
  search->clear();
  QTest::keyClicks(search, QStringLiteral("Second"));
  QTRY_VERIFY(search->completer() != nullptr);
  QTRY_VERIFY(search->completer()->model()->rowCount() > 0);
  bool has_second = false;
  for (int row = 0; row < search->completer()->model()->rowCount(); ++row) {
    if (search->completer()->model()->index(row, 0).data().toString().contains(
            QStringLiteral("Second prompt"))) {
      has_second = true;
      break;
    }
  }
  QVERIFY(has_second);

  QJsonObject payload;
  payload.insert(QStringLiteral("revision"), 4);
  payload.insert(
      QStringLiteral("todos"),
      QJsonArray{QJsonObject{
          {QStringLiteral("id"), QStringLiteral("a")},
          {QStringLiteral("content"), QStringLiteral("Nested child")},
          {QStringLiteral("status"), QStringLiteral("pending")},
          {QStringLiteral("parent"), QStringLiteral("1")}}});
  std::vector<hermes::ui::TodoItem> parsed;
  int revision = 0;
  QVERIFY(hermes::ui::ParseTodoState(payload, &parsed, &revision));
  QCOMPARE(revision, 4);
  QCOMPARE(static_cast<int>(parsed.size()), 1);
  QCOMPARE(parsed[0].parent, QStringLiteral("1"));
  QCOMPARE(hermes::ui::TodoStatusMarker(parsed[0].status),
           QStringLiteral("[ ]"));
}

void PreferencesTest::sessionSearchBarFindsAndOpensSessions() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::SessionSearchBar bar(theme);
  bar.resize(640, 260);
  bar.show();

  QString seen_query;
  bar.SetSearchHandler(
      [&seen_query](
          const QString& query,
          std::function<void(const QJsonObject&, const QString&)> done) {
        seen_query = query;
        done(QJsonObject{{QStringLiteral("results"),
                          QJsonArray{QJsonObject{
                              {QStringLiteral("session_id"),
                               QStringLiteral("session-42")},
                              {QStringLiteral("title"),
                               QStringLiteral("Pricing investigation")},
                              {QStringLiteral("snippet"),
                               QStringLiteral("We audited the pricing table")},
                              {QStringLiteral("message_count"), 7}}}}},
             QString());
      });
  QString opened;
  bar.on_session_open = [&opened](const QString& session_id) {
    opened = session_id;
  };
  bar.SetSuggestionsProvider([]() {
    return QStringList{QStringLiteral("Pricing investigation"),
                       QStringLiteral("Project Atlas")};
  });

  auto* input = bar.findChild<QLineEdit*>(QStringLiteral("sessionSearchInput"));
  auto* results =
      bar.findChild<QListWidget*>(QStringLiteral("sessionSearchResults"));
  auto* status = bar.findChild<QLabel*>(QStringLiteral("sessionSearchStatus"));
  QVERIFY(input != nullptr);
  QVERIFY(results != nullptr);
  QVERIFY(status != nullptr);

  input->setText(QStringLiteral("pricing"));
  bar.TriggerSearchForTest();
  QCOMPARE(seen_query, QStringLiteral("pricing"));
  QCOMPARE(results->count(), 1);
  QVERIFY(results->isVisible());
  QVERIFY(results->item(0)->text().contains(
      QStringLiteral("Pricing investigation")));
  QVERIFY(status->text().contains(QStringLiteral("1 result")));
  const hermes::ui::Theme dark = hermes::ui::Theme::Dark();
  bar.SetTheme(dark);
  QVERIFY(bar.styleSheet().contains(dark.surface.name()));
  QVERIFY(bar.styleSheet().contains(dark.foreground.name()));
  QCOMPARE(input->font().pixelSize(),
           dark.UiFont(13, QFont::Normal).pixelSize());
  QCOMPARE(results->font().pixelSize(),
           dark.UiFont(12, QFont::Normal).pixelSize());
  QTest::mouseClick(results->viewport(), Qt::LeftButton, Qt::NoModifier,
                    results->visualItemRect(results->item(0)).center());
  QCOMPARE(opened, QStringLiteral("session-42"));

  // Suggestions are recomputed as the reader types rather than frozen at
  // construction. Sessions and project names both feed the same popup.
  input->clear();
  QTest::keyClicks(input, QStringLiteral("pri"));
  QTRY_VERIFY(input->completer() != nullptr);
  QTRY_VERIFY(input->completer()->model()->rowCount() >= 1);
  QCOMPARE(input->completer()->model()->index(0, 0).data().toString(),
           QStringLiteral("Pricing investigation"));

  QTest::keyClick(input, Qt::Key_Escape);
  QVERIFY(input->text().isEmpty());
  QVERIFY(!results->isVisible());
}

void PreferencesTest::modelVisibilityFiltersPickerAndPersists() {
  hermes::ui::SetNativePref(QStringLiteral("native.model_visibility"),
                            QString());
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Composer composer(theme);
  hermes::ui::ModelProvider first;
  first.name = QStringLiteral("Provider One");
  first.slug = QStringLiteral("p1");
  first.models = {QStringLiteral("m1"), QStringLiteral("m2")};
  hermes::ui::ModelProvider second;
  second.name = QStringLiteral("Provider Two");
  second.slug = QStringLiteral("p2");
  second.models = {QStringLiteral("m3")};
  composer.SetModelCatalog({first, second}, QStringLiteral("p1"),
                           QStringLiteral("m1"));

  const QSet<QString> hidden{hermes::ui::ModelVisibilityKey(
                                 QStringLiteral("p1"), QStringLiteral("m2")),
                             hermes::ui::ModelVisibilityKey(
                                 QStringLiteral("p2"), QStringLiteral("m3"))};
  composer.SetHiddenModels(hidden);
  const auto visible = hermes::ui::VisibleModelCatalog({first, second}, hidden);
  QCOMPARE(static_cast<int>(visible.size()), 1);
  QCOMPARE(visible[0].slug, QStringLiteral("p1"));
  QCOMPARE(static_cast<int>(visible[0].models.size()), 1);
  QCOMPARE(visible[0].models[0], QStringLiteral("m1"));

  QDialog* dialog = composer.ShowModelVisibilityDialogForTest();
  QVERIFY(dialog != nullptr);
  dialog->show();
  auto* m1 =
      dialog->findChild<QCheckBox*>(QStringLiteral("modelVisibility_p1_m1"));
  auto* m2 =
      dialog->findChild<QCheckBox*>(QStringLiteral("modelVisibility_p1_m2"));
  QVERIFY(m1 != nullptr);
  QVERIFY(m2 != nullptr);
  QVERIFY(m1->isChecked());
  QVERIFY(!m2->isChecked());

  m2->setChecked(true);
  // Refresh hands the work to the shell and keeps the dialog from saving a
  // stale catalog while the provider cache is being rebuilt.
  bool refreshed = false;
  composer.on_refresh_models = [&refreshed]() { refreshed = true; };
  auto* refresh =
      dialog->findChild<QPushButton*>(QStringLiteral("modelVisibilityRefresh"));
  QVERIFY(refresh != nullptr);
  refresh->click();
  QVERIFY(refreshed);
  QVERIFY(!refresh->isEnabled());
  QCOMPARE(refresh->text(), QStringLiteral("Refreshing…"));

  auto* save =
      dialog->findChild<QPushButton*>(QStringLiteral("modelVisibilitySave"));
  QVERIFY(save != nullptr);
  QTest::mouseClick(save, Qt::LeftButton);
  QCOMPARE(composer.HiddenModels().size(), 1);
  QVERIFY(composer.HiddenModels().contains(hermes::ui::ModelVisibilityKey(
      QStringLiteral("p2"), QStringLiteral("m3"))));
  QCOMPARE(hermes::ui::ParseHiddenModels(hermes::ui::NativePref(
               QStringLiteral("native.model_visibility"))),
           composer.HiddenModels());

  auto* all =
      dialog->findChild<QPushButton*>(QStringLiteral("modelVisibilityAll"));
  QVERIFY(all != nullptr);
  QTest::mouseClick(all, Qt::LeftButton);
  QTest::mouseClick(save, Qt::LeftButton);
  QVERIFY(composer.HiddenModels().isEmpty());
  QVERIFY(hermes::ui::FormatHiddenModels(
              QSet<QString>{QStringLiteral("b/2"), QStringLiteral("a/1")}) ==
          QStringLiteral("a/1\nb/2"));
  dialog->deleteLater();

  // A QScrollArea viewport defaults to QPalette::Base, not the dialog's
  // window colour. Without an explicit dark Base the checkbox labels (light
  // theme foreground) rendered on a white strip and became unreadable.
  hermes::ui::Theme dark = hermes::ui::Theme::Dark();
  hermes::ui::Composer dark_composer(dark);
  dark_composer.SetModelCatalog({first, second}, QStringLiteral("p1"),
                                QStringLiteral("m1"));
  QDialog* dark_dialog = dark_composer.ShowModelVisibilityDialogForTest();
  QVERIFY(dark_dialog != nullptr);
  dark_dialog->show();
  auto* dark_scroll = dark_dialog->findChild<QScrollArea*>(
      QStringLiteral("modelVisibilityScroll"));
  auto* dark_content = dark_dialog->findChild<QWidget*>(
      QStringLiteral("modelVisibilityContent"));
  QVERIFY(dark_scroll != nullptr);
  QVERIFY(dark_content != nullptr);
  QCOMPARE(dark_dialog->palette().color(QPalette::Window), dark.surface);
  QCOMPARE(dark_scroll->viewport()->palette().color(QPalette::Base),
           dark.surface);
  QCOMPARE(dark_content->palette().color(QPalette::Window), dark.surface);
  QVERIFY(dark_dialog->styleSheet().contains(dark.surface.name()));
  QVERIFY(dark_dialog->styleSheet().contains(dark.foreground.name()));
  dark_dialog->deleteLater();
}

void PreferencesTest::modelVisibilityProviderToggleSelectsGroup() {
  hermes::ui::SetNativePref(QStringLiteral("native.model_visibility"),
                            QString());
  hermes::ui::Composer composer(hermes::ui::Theme::Light());
  hermes::ui::ModelProvider first;
  first.name = QStringLiteral("Provider One");
  first.slug = QStringLiteral("p1");
  first.models = {QStringLiteral("m1"), QStringLiteral("m2")};
  hermes::ui::ModelProvider second;
  second.name = QStringLiteral("Provider Two");
  second.slug = QStringLiteral("p2");
  second.models = {QStringLiteral("m3")};
  composer.SetModelCatalog({first, second}, QStringLiteral("p1"),
                           QStringLiteral("m1"));
  const QSet<QString> hidden{hermes::ui::ModelVisibilityKey(
                                 QStringLiteral("p1"), QStringLiteral("m2")),
                             hermes::ui::ModelVisibilityKey(
                                 QStringLiteral("p2"), QStringLiteral("m3"))};
  composer.SetHiddenModels(hidden);

  QDialog* dialog = composer.ShowModelVisibilityDialogForTest();
  QVERIFY(dialog != nullptr);
  dialog->show();
  auto* p1 = dialog->findChild<QCheckBox*>(
      QStringLiteral("modelVisibilityProvider_p1"));
  auto* p2 = dialog->findChild<QCheckBox*>(
      QStringLiteral("modelVisibilityProvider_p2"));
  auto* m1 =
      dialog->findChild<QCheckBox*>(QStringLiteral("modelVisibility_p1_m1"));
  auto* m2 =
      dialog->findChild<QCheckBox*>(QStringLiteral("modelVisibility_p1_m2"));
  auto* m3 =
      dialog->findChild<QCheckBox*>(QStringLiteral("modelVisibility_p2_m3"));
  QVERIFY(p1 != nullptr);
  QVERIFY(p2 != nullptr);
  QVERIFY(m1 != nullptr);
  QVERIFY(m2 != nullptr);
  QVERIFY(m3 != nullptr);

  // Only the composer's current provider starts expanded; the second
  // provider's models stay behind its chevron.
  auto* body1 =
      dialog->findChild<QWidget*>(QStringLiteral("modelVisibilityModels_p1"));
  auto* body2 =
      dialog->findChild<QWidget*>(QStringLiteral("modelVisibilityModels_p2"));
  auto* expand2 = dialog->findChild<QToolButton*>(
      QStringLiteral("modelVisibilityExpand_p2"));
  QVERIFY(body1 != nullptr);
  QVERIFY(body2 != nullptr);
  QVERIFY(expand2 != nullptr);
  QVERIFY(body1->isVisible());
  QVERIFY(!body2->isVisible());
  expand2->click();
  QVERIFY(body2->isVisible());
  expand2->click();
  QVERIFY(!body2->isVisible());

  QCOMPARE(p1->checkState(), Qt::PartiallyChecked);
  QCOMPARE(p2->checkState(), Qt::Unchecked);

  // A partial group selects every model on the first click.
  p1->click();
  QCOMPARE(p1->checkState(), Qt::Checked);
  QVERIFY(m1->isChecked());
  QVERIFY(m2->isChecked());

  // A fully selected group clears every model on the next click.
  p1->click();
  QCOMPARE(p1->checkState(), Qt::Unchecked);
  QVERIFY(!m1->isChecked());
  QVERIFY(!m2->isChecked());

  // A fully cleared group selects every model again.
  p1->click();
  QCOMPARE(p1->checkState(), Qt::Checked);
  QVERIFY(m1->isChecked());
  QVERIFY(m2->isChecked());

  // A child toggle re-derives the provider's partial state.
  m2->setChecked(false);
  QCOMPARE(p1->checkState(), Qt::PartiallyChecked);
  m2->setChecked(true);
  QCOMPARE(p1->checkState(), Qt::Checked);

  // Selecting the second provider's only model updates its header too.
  p2->click();
  QCOMPARE(p2->checkState(), Qt::Checked);
  QVERIFY(m3->isChecked());

  // Show all also restores every provider header to checked.
  m2->setChecked(false);
  QCOMPARE(p1->checkState(), Qt::PartiallyChecked);
  auto* all =
      dialog->findChild<QPushButton*>(QStringLiteral("modelVisibilityAll"));
  QVERIFY(all != nullptr);
  all->click();
  QCOMPARE(p1->checkState(), Qt::Checked);
  QVERIFY(m2->isChecked());

  // Refresh hands the work to the shell and keeps the dialog from saving a
  // stale catalog while the provider cache is being rebuilt.
  bool refreshed = false;
  composer.on_refresh_models = [&refreshed]() { refreshed = true; };
  auto* refresh =
      dialog->findChild<QPushButton*>(QStringLiteral("modelVisibilityRefresh"));
  QVERIFY(refresh != nullptr);
  refresh->click();
  QVERIFY(refreshed);
  QVERIFY(!refresh->isEnabled());
  QCOMPARE(refresh->text(), QStringLiteral("Refreshing…"));

  auto* save =
      dialog->findChild<QPushButton*>(QStringLiteral("modelVisibilitySave"));
  QVERIFY(save != nullptr);
  QTest::mouseClick(save, Qt::LeftButton);
  QVERIFY(composer.HiddenModels().isEmpty());
  dialog->deleteLater();
}

void PreferencesTest::modelVisibilityRefreshRebuildsInPlace() {
  hermes::ui::SetNativePref(QStringLiteral("native.model_visibility"),
                            QString());
  hermes::ui::Composer composer(hermes::ui::Theme::Light());
  hermes::ui::ModelProvider first;
  first.name = QStringLiteral("Provider One");
  first.slug = QStringLiteral("p1");
  first.models = {QStringLiteral("m1"), QStringLiteral("m2")};
  composer.SetModelCatalog({first}, QStringLiteral("p1"), QStringLiteral("m1"),
                           /*catalog_serial=*/1);
  composer.resize(600, 400);
  composer.show();
  QDialog* dialog = composer.ShowModelVisibilityDialogForTest();
  dialog->show();
  QTest::qWait(50);
  auto* refresh =
      dialog->findChild<QPushButton*>(QStringLiteral("modelVisibilityRefresh"));
  QVERIFY(refresh != nullptr);
  auto* status =
      dialog->findChild<QLabel*>(QStringLiteral("modelVisibilityStatus"));
  QVERIFY(status != nullptr);
  QCOMPARE(status->text(), QStringLiteral("1 providers \u00b7 2 models"));

  bool refreshed = false;
  composer.on_refresh_models = [&refreshed]() { refreshed = true; };
  auto* m2 =
      dialog->findChild<QCheckBox*>(QStringLiteral("modelVisibility_p1_m2"));
  QVERIFY(m2 != nullptr);
  m2->setChecked(false);
  refresh->click();
  QVERIFY(refreshed);
  QVERIFY(!refresh->isEnabled());

  // A catalog answer lands on the dialog that asked for it: the list is
  // rebuilt in place, the wait ends, and the tick the reader just cleared
  // survives the rebuild even though it was never saved.
  hermes::ui::ModelProvider second;
  second.name = QStringLiteral("Provider Two");
  second.slug = QStringLiteral("p2");
  second.models = {QStringLiteral("m3"), QStringLiteral("m4")};
  composer.SetModelCatalog({first, second}, QStringLiteral("p1"),
                           QStringLiteral("m1"),
                           /*catalog_serial=*/2);
  QVERIFY(dialog->isVisible());
  QVERIFY(refresh->isEnabled());
  QCOMPARE(refresh->text(), QStringLiteral("Refresh models"));
  QCOMPARE(status->text(), QStringLiteral("2 providers \u00b7 4 models"));
  QVERIFY(dialog->findChild<QCheckBox*>(
              QStringLiteral("modelVisibilityProvider_p2")) != nullptr);
  QCOMPARE(
      dialog->findChild<QCheckBox*>(QStringLiteral("modelVisibility_p1_m2"))
          ->checkState(),
      Qt::Unchecked);

  // An answer to an older read must not clear the wait for the newer one.
  refreshed = false;
  refresh->click();
  QVERIFY(refreshed);
  composer.SetModelCatalog({first, second}, QStringLiteral("p1"),
                           QStringLiteral("m1"),
                           /*catalog_serial=*/1);
  QVERIFY(!refresh->isEnabled());

  // A failed rebuild ends the wait too, or Refresh would hang forever.
  composer.SetModelCatalog({first, second}, QStringLiteral("p1"),
                           QStringLiteral("m1"), /*catalog_serial=*/3,
                           QStringLiteral("gateway offline"));
  QVERIFY(refresh->isEnabled());
  QCOMPARE(status->text(),
           QStringLiteral("Catalog refresh failed: gateway offline"));
  dialog->deleteLater();
}

void PreferencesTest::projectsParseListTreeAndMutators() {
  using hermes::ui::ArtifactsWorkingDirectory;
  using hermes::ui::BuildProjectCreateParams;
  using hermes::ui::BuildProjectFolderParams;
  using hermes::ui::BuildProjectUpdateParams;
  using hermes::ui::ParseProjectsList;
  using hermes::ui::ParseProjectsTree;
  using hermes::ui::ProjectEntryAction;
  using hermes::ui::ProjectGitRepositories;
  using hermes::ui::ProjectListNodes;
  using hermes::ui::ProjectOwnerForPath;
  using hermes::ui::ProjectsState;
  using hermes::ui::ProjectWorkingDirectory;
  using hermes::ui::RecencyOrderedSessionIds;
  using hermes::ui::ReconcileProjectSessionOwnership;
  using hermes::ui::ResolveProjectEntry;
  using hermes::ui::SessionSummary;

  const QJsonObject list{
      {QStringLiteral("active_id"), QStringLiteral("p1")},
      {QStringLiteral("projects"),
       QJsonArray{
           QJsonObject{
               {QStringLiteral("id"), QStringLiteral("p1")},
               {QStringLiteral("name"), QStringLiteral("Alpha")},
               {QStringLiteral("description"), QStringLiteral("First")},
               {QStringLiteral("folders"),
                QJsonArray{QJsonObject{
                    {QStringLiteral("path"), QStringLiteral("/code/alpha")},
                    {QStringLiteral("label"), QStringLiteral("Alpha")},
                    {QStringLiteral("is_primary"), true}}}}},
           QJsonObject{{QStringLiteral("id"), QStringLiteral("p2")},
                       {QStringLiteral("name"), QStringLiteral("Beta")},
                       {QStringLiteral("archived"), true}}}}};
  ProjectsState state;
  QString error;
  QVERIFY(ParseProjectsList(list, &state, &error));
  QVERIFY(error.isEmpty());
  QCOMPARE(state.active_id, QStringLiteral("p1"));
  QCOMPARE(static_cast<int>(state.projects.size()), 2);
  QCOMPARE(state.projects[0].name, QStringLiteral("Alpha"));
  QCOMPARE(state.projects[0].primary_path, QStringLiteral("/code/alpha"));
  QVERIFY(state.projects[1].archived);
  const std::vector<hermes::ui::ProjectNode> quick_rows =
      ProjectListNodes(state.projects);
  QCOMPARE(static_cast<int>(quick_rows.size()), 1);
  QCOMPARE(quick_rows[0].id, QStringLiteral("p1"));
  QCOMPARE(quick_rows[0].label, QStringLiteral("Alpha"));
  QCOMPARE(quick_rows[0].path, QStringLiteral("/code/alpha"));
  QVERIFY(!quick_rows[0].is_auto);
  QVERIFY(!quick_rows[0].is_no_project);

  const QJsonObject tree{
      {QStringLiteral("active_id"), QStringLiteral("p2")},
      {QStringLiteral("projects"),
       QJsonArray{
           QJsonObject{
               {QStringLiteral("id"), QStringLiteral("p1")},
               {QStringLiteral("label"), QStringLiteral("Alpha")},
               {QStringLiteral("path"), QStringLiteral("/tree/alpha")},
               {QStringLiteral("sessionCount"), 3},
               {QStringLiteral("sessionIds"), QJsonArray{QStringLiteral("s1")}},
               {QStringLiteral("previewSessions"),
                QJsonArray{
                    QJsonObject{{QStringLiteral("id"), QStringLiteral("s2")}}}},
               {QStringLiteral("repos"),
                QJsonArray{QJsonObject{
                    {QStringLiteral("id"), QStringLiteral("r1")},
                    {QStringLiteral("label"), QStringLiteral("Alpha Repo")},
                    {QStringLiteral("path"),
                     QStringLiteral("/tree/alpha-repo")},
                    {QStringLiteral("groups"),
                     QJsonArray{QJsonObject{
                         {QStringLiteral("id"), QStringLiteral("main")},
                         {QStringLiteral("sessions"),
                          QJsonArray{
                              QJsonObject{{QStringLiteral("id"),
                                           QStringLiteral("s3")}}}}}}}}}}},
           QJsonObject{{QStringLiteral("id"), QStringLiteral("home")},
                       {QStringLiteral("label"), QStringLiteral("Home")},
                       {QStringLiteral("isNoProject"), true}}}}};
  QVERIFY(ParseProjectsTree(tree, &state, &error));
  QCOMPARE(state.active_id, QStringLiteral("p2"));
  QCOMPARE(static_cast<int>(state.tree.size()), 2);
  QCOMPARE(state.tree[0].session_count, 3);
  QCOMPARE(state.tree[0].repo_count, 1);
  QCOMPARE(static_cast<int>(state.tree[0].repos.size()), 1);
  QCOMPARE(state.tree[0].repos[0].label, QStringLiteral("Alpha Repo"));
  QCOMPARE(state.tree[0].repos[0].path, QStringLiteral("/tree/alpha-repo"));
  QCOMPARE(state.tree[0].session_ids,
           (QStringList{QStringLiteral("s1"), QStringLiteral("s2"),
                        QStringLiteral("s3")}));
  QVERIFY(state.tree[1].is_no_project);
  SessionSummary pinned_older;
  pinned_older.id = QStringLiteral("s2");
  pinned_older.pinned = true;
  pinned_older.last_active_secs = 100;
  SessionSummary newer;
  newer.id = QStringLiteral("s3");
  newer.last_active_secs = 200;
  SessionSummary archived_newest;
  archived_newest.id = QStringLiteral("s4");
  archived_newest.archived = true;
  archived_newest.last_active_secs = 300;
  QCOMPARE(RecencyOrderedSessionIds({pinned_older, newer, archived_newest}),
           (QStringList{QStringLiteral("s3"), QStringLiteral("s2")}));
  const auto p1_entry = ResolveProjectEntry(
      state, QStringLiteral("p1"),
      {QStringLiteral("s3"), QStringLiteral("s2"), QStringLiteral("s1")},
      QString(), QString());
  QVERIFY(p1_entry.action == ProjectEntryAction::kSelectSession);
  QCOMPARE(p1_entry.session_id, QStringLiteral("s3"));
  const auto p1_owned = ResolveProjectEntry(
      state, QStringLiteral("p1"),
      {QStringLiteral("s3"), QStringLiteral("s2"), QStringLiteral("s1")},
      QStringLiteral("s2"), QString());
  QVERIFY(p1_owned.action == ProjectEntryAction::kKeepCurrent);
  const auto p1_placeholder = ResolveProjectEntry(
      state, QStringLiteral("p1"),
      {QStringLiteral("s3"), QStringLiteral("s2"), QStringLiteral("s1")},
      QStringLiteral("local-new"), QStringLiteral("p1"));
  QVERIFY(p1_placeholder.action == ProjectEntryAction::kKeepCurrent);
  const auto home_entry = ResolveProjectEntry(state, QStringLiteral("home"), {},
                                              QString(), QString());
  QVERIFY(home_entry.action == ProjectEntryAction::kStartSession);
  const auto all_entry =
      ResolveProjectEntry(state, hermes::ui::AllProjectsId(),
                          {QStringLiteral("s1")}, QString(), QString());
  QVERIFY(all_entry.action == ProjectEntryAction::kKeepCurrent);
  hermes::ui::ProjectsState orphan_state;
  hermes::ui::ProjectNode orphan;
  orphan.id = QStringLiteral("orphan");
  orphan.session_count = 2;
  orphan_state.tree.push_back(orphan);
  const auto orphan_entry =
      ResolveProjectEntry(orphan_state, orphan.id, {}, QString(), QString());
  QVERIFY(orphan_entry.action == ProjectEntryAction::kStartSession);
  hermes::ui::ProjectsState stale_state;
  hermes::ui::ProjectNode stale_target;
  stale_target.id = QStringLiteral("p1");
  stale_target.session_ids = {QStringLiteral("s1")};
  stale_target.session_count = 1;
  hermes::ui::ProjectNode stale_owner;
  stale_owner.id = QStringLiteral("p2");
  stale_owner.session_ids = {QStringLiteral("s9")};
  stale_owner.session_count = 1;
  stale_state.tree = {stale_target, stale_owner};
  const auto stale_entry =
      ResolveProjectEntry(stale_state, stale_target.id, {QStringLiteral("s9")},
                          QStringLiteral("s9"), stale_target.id);
  QVERIFY(stale_entry.action == ProjectEntryAction::kSelectSession);
  QCOMPARE(stale_entry.session_id, QStringLiteral("s1"));
  hermes::ui::ProjectsState home_state;
  hermes::ui::ProjectNode home_target;
  home_target.id = QStringLiteral("p1");
  home_target.session_ids = {QStringLiteral("s1")};
  home_target.session_count = 1;
  hermes::ui::ProjectNode home_bucket;
  home_bucket.id = QStringLiteral("__no_project__");
  home_bucket.is_no_project = true;
  home_bucket.session_ids = {QStringLiteral("s9")};
  home_bucket.session_count = 1;
  home_state.tree = {home_target, home_bucket};
  const auto home_placeholder =
      ResolveProjectEntry(home_state, home_target.id, {QStringLiteral("s9")},
                          QStringLiteral("s9"), home_target.id);
  QVERIFY(home_placeholder.action == ProjectEntryAction::kKeepCurrent);
  QCOMPARE(ProjectWorkingDirectory(state, QStringLiteral("p1")),
           QStringLiteral("/tree/alpha"));
  QCOMPARE(ProjectWorkingDirectory(state, QStringLiteral("p2")), QString());
  QCOMPARE(ProjectWorkingDirectory(state, hermes::ui::AllProjectsId()),
           QString());
  QCOMPARE(ArtifactsWorkingDirectory(state, QStringLiteral("p1")),
           QStringLiteral("/tree/alpha"));
  QCOMPARE(ArtifactsWorkingDirectory(state, hermes::ui::AllProjectsId()),
           QDir::homePath());
  QCOMPARE(ArtifactsWorkingDirectory(state, QStringLiteral("p2")),
           QDir::homePath());
  const std::vector<hermes::ui::ProjectRepoInfo> repositories =
      ProjectGitRepositories(state, QStringLiteral("p1"));
  QCOMPARE(static_cast<int>(repositories.size()), 1);
  QCOMPARE(repositories[0].label, QStringLiteral("Alpha Repo"));
  QCOMPARE(repositories[0].path, QStringLiteral("/tree/alpha-repo"));
  QVERIFY(ProjectGitRepositories(state, QStringLiteral("p2")).empty());
  QVERIFY(ProjectGitRepositories(state, hermes::ui::AllProjectsId()).empty());

  const QJsonObject create = BuildProjectCreateParams(
      QStringLiteral("Alpha"),
      {QStringLiteral("/code/alpha"), QStringLiteral(" /code/shared "),
       QString()},
      QStringLiteral("/code/alpha"), QStringLiteral(" First "), true);
  QCOMPARE(create.value(QStringLiteral("name")).toString(),
           QStringLiteral("Alpha"));
  QCOMPARE(create.value(QStringLiteral("folders")).toArray().size(), 2);
  QCOMPARE(create.value(QStringLiteral("primary_path")).toString(),
           QStringLiteral("/code/alpha"));
  QCOMPARE(create.value(QStringLiteral("description")).toString(),
           QStringLiteral("First"));
  QVERIFY(create.value(QStringLiteral("use")).toBool());

  const QJsonObject update =
      BuildProjectUpdateParams(QStringLiteral(" Alpha "), QString());
  QCOMPARE(update.value(QStringLiteral("name")).toString(),
           QStringLiteral("Alpha"));
  QVERIFY(update.contains(QStringLiteral("description")));
  QVERIFY(update.value(QStringLiteral("description")).toString().isEmpty());

  const QJsonObject folder = BuildProjectFolderParams(
      QStringLiteral("p1"), QStringLiteral("/code/alpha"), true);
  QCOMPARE(folder.value(QStringLiteral("id")).toString(), QStringLiteral("p1"));
  QVERIFY(folder.value(QStringLiteral("is_primary")).toBool());

  // Two projects can declare the same folder: the parent lists its child as a
  // secondary folder and the child owns it as primary. The gateway keeps the
  // first project in scan order, so the sidebar re-homes by the deepest folder
  // before rendering.
  hermes::ui::ProjectsState nested;
  hermes::ui::ProjectInfo parent;
  parent.id = QStringLiteral("parent");
  parent.name = QStringLiteral("Parent");
  parent.primary_path = QStringLiteral("/work");
  parent.created_at = 100;
  parent.folders = {
      {QStringLiteral("/work"), QStringLiteral("Parent"), true},
      {QStringLiteral("/work/app"), QStringLiteral("App"), false}};
  hermes::ui::ProjectInfo child;
  child.id = QStringLiteral("child");
  child.name = QStringLiteral("App");
  child.primary_path = QStringLiteral("/work/app");
  child.created_at = 200;
  child.folders = {{QStringLiteral("/work/app"), QStringLiteral("App"), true}};
  nested.projects = {parent, child};
  hermes::ui::ProjectNode parent_node;
  parent_node.id = parent.id;
  parent_node.label = parent.name;
  parent_node.path = parent.primary_path;
  parent_node.session_ids = {QStringLiteral("s1"), QStringLiteral("s2")};
  parent_node.session_count = 2;
  hermes::ui::ProjectNode child_node;
  child_node.id = child.id;
  child_node.label = child.name;
  child_node.path = child.primary_path;
  nested.tree = {parent_node, child_node};

  hermes::ui::SessionSummary nested_session;
  nested_session.id = QStringLiteral("s1");
  nested_session.cwd = QStringLiteral("/work/app");
  nested_session.message_count = 3;
  nested_session.project_id = parent.id;
  hermes::ui::SessionSummary parent_session;
  parent_session.id = QStringLiteral("s2");
  parent_session.cwd = QStringLiteral("/work");
  parent_session.message_count = 1;
  const std::vector<hermes::ui::SessionSummary> nested_sessions = {
      nested_session, parent_session};
  QCOMPARE(ProjectOwnerForPath(nested, QStringLiteral("/work/app/deep")),
           QStringLiteral("child"));
  QCOMPARE(ProjectOwnerForPath(nested, QStringLiteral("/work")),
           QStringLiteral("parent"));
  ReconcileProjectSessionOwnership(&nested, nested_sessions);
  QCOMPARE(nested.tree[0].session_ids, (QStringList{QStringLiteral("s2")}));
  QCOMPARE(nested.tree[0].session_count, 1);
  QCOMPARE(nested.tree[1].session_ids, (QStringList{QStringLiteral("s1")}));
  QCOMPARE(nested.tree[1].session_count, 1);

  // A project with no folder has no path the backend can match, so a chat
  // started there falls into Home once it is no longer selected. The native
  // session.create tag keeps it in that project, including after switching
  // away and back. A real folder still wins when one matches cwd.
  hermes::ui::ProjectsState tagged;
  hermes::ui::ProjectInfo lotto;
  lotto.id = QStringLiteral("lotto");
  lotto.name = QStringLiteral("Lotto");
  lotto.created_at = 100;
  hermes::ui::ProjectInfo work;
  work.id = QStringLiteral("work");
  work.name = QStringLiteral("Work");
  work.primary_path = QStringLiteral("/work");
  work.folders = {{QStringLiteral("/work"), QStringLiteral("Work"), true}};
  tagged.projects = {lotto, work};
  hermes::ui::ProjectNode lotto_node;
  lotto_node.id = lotto.id;
  lotto_node.label = lotto.name;
  lotto_node.session_count = 0;
  hermes::ui::ProjectNode work_node;
  work_node.id = work.id;
  work_node.label = work.name;
  work_node.path = work.primary_path;
  work_node.session_count = 0;
  hermes::ui::ProjectNode tagged_home;
  tagged_home.id = QStringLiteral("__no_project__");
  tagged_home.is_no_project = true;
  tagged_home.session_ids = {QStringLiteral("lotto-chat")};
  tagged_home.session_count = 1;
  tagged.tree = {lotto_node, work_node, tagged_home};

  hermes::ui::SessionSummary lotto_chat;
  lotto_chat.id = QStringLiteral("lotto-chat");
  lotto_chat.cwd = QDir::homePath();
  lotto_chat.message_count = 12;
  lotto_chat.project_id = lotto.id;
  hermes::ui::SessionSummary work_chat;
  work_chat.id = QStringLiteral("work-chat");
  work_chat.cwd = QStringLiteral("/work/project");
  work_chat.message_count = 3;
  work_chat.project_id = lotto.id;
  ReconcileProjectSessionOwnership(&tagged, {lotto_chat, work_chat},
                                   QStringLiteral("other"));
  QCOMPARE(tagged.tree[0].session_ids,
           (QStringList{QStringLiteral("lotto-chat")}));
  QCOMPARE(tagged.tree[0].session_count, 1);
  QCOMPARE(tagged.tree[1].session_ids,
           (QStringList{QStringLiteral("work-chat")}));
  QCOMPARE(tagged.tree[1].session_count, 1);
  QVERIFY(tagged.tree[2].session_ids.isEmpty());
  QCOMPARE(tagged.tree[2].session_count, 0);
  const auto lotto_entry = ResolveProjectEntry(
      tagged, lotto.id, {QStringLiteral("lotto-chat"), QStringLiteral("other")},
      QStringLiteral("other"), QString());
  QVERIFY(lotto_entry.action == ProjectEntryAction::kSelectSession);
  QCOMPARE(lotto_entry.session_id, QStringLiteral("lotto-chat"));
}

void PreferencesTest::promptHistoryEditsQueuedAndSteeredEntries() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  QStringList queued{QStringLiteral("queued one")};
  QStringList steered{QStringLiteral("steered one"),
                      QStringLiteral("steered two")};
  hermes::ui::PromptHistoryDialog dialog(theme, &queued, &steered);
  dialog.show();
  QTest::qWait(10);

  int changes = 0;
  QString loaded;
  dialog.on_changed = [&changes]() { ++changes; };
  dialog.on_load = [&loaded](const QString& text) { loaded = text; };

  auto* list =
      dialog.findChild<QListWidget*>(QStringLiteral("queuedPromptList"));
  auto* editor =
      dialog.findChild<QPlainTextEdit*>(QStringLiteral("queuedPromptEditor"));
  auto* save =
      dialog.findChild<QPushButton*>(QStringLiteral("queuedPromptEdit"));
  auto* remove =
      dialog.findChild<QPushButton*>(QStringLiteral("queuedPromptRemove"));
  auto* load =
      dialog.findChild<QPushButton*>(QStringLiteral("queuedPromptLoad"));
  QVERIFY(list != nullptr);
  QVERIFY(editor != nullptr);
  QVERIFY(save != nullptr);
  QVERIFY(remove != nullptr);
  QVERIFY(load != nullptr);
  QCOMPARE(list->count(), 3);
  QCOMPARE(list->item(0)->text().left(8), QStringLiteral("Queued ·"));

  list->setCurrentRow(0);
  editor->setPlainText(QStringLiteral("queued edited"));
  QTest::mouseClick(save, Qt::LeftButton);
  QCOMPARE(queued[0], QStringLiteral("queued edited"));
  QCOMPARE(changes, 1);

  list->setCurrentRow(1);
  editor->setPlainText(QStringLiteral("steered edited"));
  QTest::mouseClick(save, Qt::LeftButton);
  QCOMPARE(steered[0], QStringLiteral("steered edited"));
  QCOMPARE(changes, 2);

  list->setCurrentRow(1);
  QTest::mouseClick(remove, Qt::LeftButton);
  QCOMPARE(steered, (QStringList{QStringLiteral("steered two")}));
  QCOMPARE(changes, 3);
  QCOMPARE(list->count(), 2);

  list->setCurrentRow(1);
  QTest::mouseClick(load, Qt::LeftButton);
  QCOMPARE(loaded, QStringLiteral("steered two"));
}

void PreferencesTest::promptHistorySendsLocalAndServerQueuesAsNewPrompts() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  QStringList queued{QStringLiteral("local queued prompt")};
  QStringList steered{QStringLiteral("local steered prompt")};
  hermes::ui::PromptHistoryDialog dialog(theme, &queued, &steered);
  dialog.show();
  QTest::qWait(10);

  auto* list =
      dialog.findChild<QListWidget*>(QStringLiteral("queuedPromptList"));
  auto* inject =
      dialog.findChild<QPushButton*>(QStringLiteral("queuedPromptSteer"));
  QVERIFY(list != nullptr);
  QVERIFY(inject != nullptr);
  QCOMPARE(inject->text(), QStringLiteral("Inject now"));

  QString injected;
  hermes::ui::PromptHistoryDialog::ActionDone finish_local;
  dialog.on_send_local = [&injected, &finish_local](
                             const QString& text,
                             hermes::ui::PromptHistoryDialog::ActionDone done) {
    injected = text;
    finish_local = std::move(done);
  };

  list->setCurrentRow(0);
  QVERIFY(inject->isVisible());
  QVERIFY(inject->isEnabled());
  QTest::mouseClick(inject, Qt::LeftButton);
  QCOMPARE(injected, QStringLiteral("local queued prompt"));
  QCOMPARE(queued.size(), 1);
  QVERIFY(finish_local != nullptr);
  finish_local(false, QStringLiteral("send rejected"));
  QCOMPARE(queued.size(), 1);
  QCOMPARE(list->count(), 2);

  QTest::mouseClick(inject, Qt::LeftButton);
  QVERIFY(finish_local != nullptr);
  finish_local(true, QString());
  QCOMPARE(queued.size(), 0);
  QCOMPARE(list->count(), 1);
  QCOMPARE(steered.size(), 1);

  // Re-sending a delivered steer leaves the local history intact.
  list->setCurrentRow(0);
  QCOMPARE(inject->text(), QStringLiteral("Inject again"));
  QTest::mouseClick(inject, Qt::LeftButton);
  QCOMPARE(injected, QStringLiteral("local steered prompt"));
  finish_local(true, QString());
  QCOMPARE(steered, (QStringList{QStringLiteral("local steered prompt")}));

  hermes::ui::PromptHistoryDialog::ServerPrompt server;
  server.admission_id = QStringLiteral("admission-1");
  server.text = QStringLiteral("server queued prompt");
  server.status = QStringLiteral("queued");
  server.controls = QStringList{QStringLiteral("steer")};
  dialog.SetServerPrompts({server});
  QCOMPARE(list->count(), 2);
  list->setCurrentRow(0);
  QCOMPARE(inject->text(), QStringLiteral("Inject now"));

  QString server_injected;
  hermes::ui::PromptHistoryDialog::ActionDone finish_server;
  dialog.on_send_server =
      [&server_injected, &finish_server](
          const hermes::ui::PromptHistoryDialog::ServerPrompt& prompt,
          hermes::ui::PromptHistoryDialog::ActionDone done) {
        server_injected = prompt.text;
        finish_server = std::move(done);
      };
  QTest::mouseClick(inject, Qt::LeftButton);
  QCOMPARE(server_injected, QStringLiteral("server queued prompt"));
  QCOMPARE(list->count(), 2);
  finish_server(false, QStringLiteral("owner rejected"));
  QCOMPARE(list->count(), 2);

  QTest::mouseClick(inject, Qt::LeftButton);
  finish_server(true, QString());
  QCOMPARE(list->count(), 1);
  QCOMPARE(steered.size(), 1);

  // The modal-safe refresh path feeds the same snapshot repeatedly; rows must
  // not be duplicated and the selected admission must stay selected.
  dialog.SetServerPrompts({server});
  dialog.SetServerPrompts({server});
  QCOMPARE(list->count(), 2);
  QCOMPARE(list->currentItem()->data(Qt::UserRole + 2).toString(),
           QStringLiteral("admission-1"));

  // Closing the dialog while the send ACK is in flight must not strand the
  // local queue entry.
  QStringList late_queued{QStringLiteral("late queued prompt")};
  QStringList late_steered;
  auto* late =
      new hermes::ui::PromptHistoryDialog(theme, &late_queued, &late_steered);
  late->show();
  QTest::qWait(10);
  hermes::ui::PromptHistoryDialog::ActionDone finish_late;
  late->on_send_local = [&finish_late](
                            const QString&,
                            hermes::ui::PromptHistoryDialog::ActionDone done) {
    finish_late = std::move(done);
  };
  auto* late_list =
      late->findChild<QListWidget*>(QStringLiteral("queuedPromptList"));
  auto* late_inject =
      late->findChild<QPushButton*>(QStringLiteral("queuedPromptSteer"));
  QVERIFY(late_list != nullptr);
  QVERIFY(late_inject != nullptr);
  late_list->setCurrentRow(0);
  QTest::mouseClick(late_inject, Qt::LeftButton);
  QVERIFY(finish_late != nullptr);
  delete late;
  finish_late(true, QString());
  QCOMPARE(late_queued.size(), 0);
}

void PreferencesTest::promptHistoryShowsAndRerunsBackgroundTasks() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  QStringList queued;
  QStringList steered;
  hermes::ui::PromptHistoryDialog dialog(theme, &queued, &steered);
  std::vector<hermes::ui::PromptHistoryDialog::BackgroundPrompt> tasks;

  hermes::ui::PromptHistoryDialog::BackgroundPrompt running;
  running.task_id = QStringLiteral("task-running");
  running.verb = QStringLiteral("btw");
  running.text = QStringLiteral("inspect the build");
  running.complete = false;
  tasks.push_back(running);

  hermes::ui::PromptHistoryDialog::BackgroundPrompt complete;
  complete.task_id = QStringLiteral("task-complete");
  complete.verb = QStringLiteral("background");
  complete.text = QStringLiteral("summarize the logs");
  complete.output = QStringLiteral("all green");
  complete.complete = true;
  tasks.push_back(complete);

  hermes::ui::PromptHistoryDialog::BackgroundPrompt failed;
  failed.task_id = QStringLiteral("task-failed");
  failed.verb = QStringLiteral("background");
  failed.text = QStringLiteral("try the flaky test");
  failed.error = QStringLiteral("boom");
  failed.complete = true;
  tasks.push_back(failed);

  QString updated_id;
  QString updated_text;
  QString deleted_id;
  QString rerun_text;
  hermes::ui::PromptHistoryDialog::ActionDone start_done;
  dialog.on_update_background =
      [&updated_id, &updated_text](
          const hermes::ui::PromptHistoryDialog::BackgroundPrompt& prompt,
          const QString& text) {
        updated_id = prompt.task_id;
        updated_text = text;
      };
  dialog.on_delete_background =
      [&deleted_id](
          const hermes::ui::PromptHistoryDialog::BackgroundPrompt& prompt) {
        deleted_id = prompt.task_id;
      };
  dialog.on_send_background =
      [&rerun_text, &start_done](
          const hermes::ui::PromptHistoryDialog::BackgroundPrompt& prompt,
          hermes::ui::PromptHistoryDialog::ActionDone done) {
        rerun_text = prompt.text;
        start_done = std::move(done);
      };

  dialog.SetBackgroundPrompts(tasks);
  dialog.show();
  QTest::qWait(10);

  auto* list =
      dialog.findChild<QListWidget*>(QStringLiteral("queuedPromptList"));
  auto* editor =
      dialog.findChild<QPlainTextEdit*>(QStringLiteral("queuedPromptEditor"));
  auto* output =
      dialog.findChild<QPlainTextEdit*>(QStringLiteral("queuedPromptOutput"));
  auto* save =
      dialog.findChild<QPushButton*>(QStringLiteral("queuedPromptEdit"));
  auto* remove =
      dialog.findChild<QPushButton*>(QStringLiteral("queuedPromptRemove"));
  auto* rerun =
      dialog.findChild<QPushButton*>(QStringLiteral("queuedPromptSteer"));
  QVERIFY(list != nullptr);
  QVERIFY(editor != nullptr);
  QVERIFY(output != nullptr);
  QVERIFY(save != nullptr);
  QVERIFY(remove != nullptr);
  QVERIFY(rerun != nullptr);
  QCOMPARE(list->count(), 3);
  QVERIFY(list->item(0)->text().startsWith(QStringLiteral("BTW running ·")));
  QVERIFY(list->item(1)->text().startsWith(QStringLiteral("Background ·")));
  QVERIFY(
      list->item(2)->text().startsWith(QStringLiteral("Background failed ·")));

  list->setCurrentRow(0);
  QVERIFY(output->isVisible());
  QCOMPARE(editor->toPlainText(), QStringLiteral("inspect the build"));
  QVERIFY(!remove->isEnabled());
  QCOMPARE(output->toPlainText(), QString());

  editor->setPlainText(QStringLiteral("inspect the release build"));
  QTest::mouseClick(save, Qt::LeftButton);
  QCOMPARE(updated_id, QStringLiteral("task-running"));
  QCOMPARE(updated_text, QStringLiteral("inspect the release build"));
  QVERIFY(list->item(0)->text().contains(
      QStringLiteral("inspect the release build")));

  QTest::mouseClick(rerun, Qt::LeftButton);
  QCOMPARE(rerun_text, QStringLiteral("inspect the release build"));
  QVERIFY(start_done != nullptr);
  start_done(true, QString());

  list->setCurrentRow(1);
  QCOMPARE(output->toPlainText(), QStringLiteral("all green"));
  QVERIFY(remove->isEnabled());
  QTest::mouseClick(remove, Qt::LeftButton);
  QCOMPARE(deleted_id, QStringLiteral("task-complete"));
  QCOMPARE(list->count(), 2);

  list->setCurrentRow(1);
  QCOMPARE(output->toPlainText(), QStringLiteral("Failed: boom"));
  QCOMPARE(editor->toPlainText(), QStringLiteral("try the flaky test"));
}

void PreferencesTest::pendingAdmissionsClearWhenTheirTurnCompletes() {
  hermes::ui::PendingAdmission queued;
  queued.admission_id = QStringLiteral("queued-a");
  queued.status = QStringLiteral("queued");
  hermes::ui::PendingAdmission started;
  started.admission_id = QStringLiteral("started-a");
  started.status = QStringLiteral("started");
  hermes::ui::PendingAdmission steering;
  steering.admission_id = QStringLiteral("steer-a");
  steering.status = QStringLiteral("started");
  steering.steering = true;
  hermes::ui::PendingAdmission terminal;
  terminal.admission_id = QStringLiteral("done-a");
  terminal.status = QStringLiteral("terminal");
  std::vector<hermes::ui::PendingAdmission> rows{queued, started, steering,
                                                 terminal};

  // The completed turn's admission and already-terminal rows leave at once.
  hermes::ui::PrunePendingAdmissionsForCompletion(
      &rows, QStringLiteral("started-a"), false);
  QCOMPARE(static_cast<int>(rows.size()), 2);
  QCOMPARE(rows[0].admission_id, QStringLiteral("queued-a"));
  QCOMPARE(rows[1].admission_id, QStringLiteral("steer-a"));

  // A completed turn also finishes any steer handed to it.
  hermes::ui::PrunePendingAdmissionsForCompletion(&rows, QString(), true);
  QCOMPARE(static_cast<int>(rows.size()), 1);
  QCOMPARE(rows[0].admission_id, QStringLiteral("queued-a"));
}

void PreferencesTest::promptHistoryEditsAndCancelsServerQueue() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  QStringList queued;
  QStringList steered;
  hermes::ui::PromptHistoryDialog dialog(theme, &queued, &steered);
  hermes::ui::PromptHistoryDialog::ServerPrompt first;
  first.admission_id = QStringLiteral("a1");
  first.input_id = QStringLiteral("input-1");
  first.text = QStringLiteral("first queued prompt");
  first.status = QStringLiteral("queued");
  first.controls =
      QStringList{QStringLiteral("steer"), QStringLiteral("replace")};
  hermes::ui::PromptHistoryDialog::ServerPrompt unknown;
  unknown.admission_id = QStringLiteral("a2");
  unknown.input_id = QStringLiteral("input-2");
  unknown.text = QStringLiteral("lost across restart");
  unknown.status = QStringLiteral("unknown");
  unknown.execution_generation = 12;
  hermes::ui::PromptHistoryDialog::ServerPrompt terminal = first;
  terminal.admission_id = QStringLiteral("done");
  terminal.status = QStringLiteral("terminal");
  hermes::ui::PromptHistoryDialog::ServerPrompt started = first;
  started.admission_id = QStringLiteral("running");
  started.status = QStringLiteral("started");
  dialog.SetServerPrompts({first, unknown, terminal, started});
  dialog.show();
  QTest::qWait(10);

  auto* list =
      dialog.findChild<QListWidget*>(QStringLiteral("queuedPromptList"));
  auto* editor =
      dialog.findChild<QPlainTextEdit*>(QStringLiteral("queuedPromptEditor"));
  auto* save =
      dialog.findChild<QPushButton*>(QStringLiteral("queuedPromptEdit"));
  auto* remove =
      dialog.findChild<QPushButton*>(QStringLiteral("queuedPromptRemove"));
  auto* steer =
      dialog.findChild<QPushButton*>(QStringLiteral("queuedPromptSteer"));
  QVERIFY(list != nullptr);
  QVERIFY(editor != nullptr);
  QVERIFY(save != nullptr);
  QVERIFY(remove != nullptr);
  QVERIFY(steer != nullptr);
  QCOMPARE(list->count(), 2);
  QCOMPARE(list->item(0)->text().left(8), QStringLiteral("Queued ·"));
  QCOMPARE(list->item(1)->text().left(9), QStringLiteral("Unknown ·"));

  QString replaced_admission;
  QString replaced_text;
  dialog.on_replace_server =
      [&replaced_admission, &replaced_text](
          const hermes::ui::PromptHistoryDialog::ServerPrompt& prompt,
          const QString& text,
          hermes::ui::PromptHistoryDialog::ActionDone done) {
        replaced_admission = prompt.admission_id;
        replaced_text = text;
        done(true, QString());
      };
  list->setCurrentRow(0);
  QVERIFY(save->isEnabled());
  QVERIFY(!editor->isReadOnly());
  QVERIFY(steer->isVisible());
  QVERIFY(steer->isEnabled());
  editor->setPlainText(QStringLiteral("edited queued prompt"));
  QTest::mouseClick(save, Qt::LeftButton);
  QCOMPARE(replaced_admission, QStringLiteral("a1"));
  QCOMPARE(replaced_text, QStringLiteral("edited queued prompt"));
  QCOMPARE(list->count(), 1);
  QCOMPARE(list->item(0)->text().left(9), QStringLiteral("Unknown ·"));

  // The unknown admission has no replace/steer verbs, but it can still be
  // sent as a new prompt after the resolver clears the lost admission.
  list->setCurrentRow(0);
  QVERIFY(!save->isEnabled());
  QVERIFY(editor->isReadOnly());
  QVERIFY(steer->isVisible());
  QVERIFY(steer->isEnabled());
  QString canceled_admission;
  dialog.on_cancel_server =
      [&canceled_admission](
          const hermes::ui::PromptHistoryDialog::ServerPrompt& prompt,
          hermes::ui::PromptHistoryDialog::ActionDone done) {
        canceled_admission = prompt.admission_id;
        done(true, QString());
      };
  QTest::mouseClick(remove, Qt::LeftButton);
  QCOMPARE(canceled_admission, QStringLiteral("a2"));
  QCOMPARE(list->count(), 0);

  hermes::ui::PromptHistoryDialog::ServerPrompt steerable = first;
  steerable.admission_id = QStringLiteral("a3");
  dialog.SetServerPrompts({steerable});
  QCOMPARE(list->count(), 1);
  list->setCurrentRow(0);
  QString sent_admission;
  dialog.on_send_server =
      [&sent_admission](
          const hermes::ui::PromptHistoryDialog::ServerPrompt& prompt,
          hermes::ui::PromptHistoryDialog::ActionDone done) {
        sent_admission = prompt.admission_id;
        done(true, QString());
      };
  QTest::mouseClick(steer, Qt::LeftButton);
  QCOMPARE(sent_admission, QStringLiteral("a3"));
  QCOMPARE(list->count(), 0);

  // The owner's FIFO can reorder between snapshots. Selection follows the
  // admission id, not the old row index.
  dialog.SetServerPrompts({first, unknown});
  list->setCurrentRow(1);
  dialog.SetServerPrompts({unknown, first});
  QCOMPARE(list->currentItem()->data(Qt::UserRole + 2).toString(),
           QStringLiteral("a2"));

  const QJsonObject normal = hermes::ui::BuildPromptSubmitParams(
      QStringLiteral("s1"), QStringLiteral("hello"), QStringLiteral("work"),
      QStringLiteral("submission-1"));
  QVERIFY(!normal.contains(QStringLiteral("queued")));
  const QJsonObject queued_submit = hermes::ui::BuildPromptSubmitParams(
      QStringLiteral("s1"), QStringLiteral("run after"), QStringLiteral("work"),
      QStringLiteral("submission-2"), true);
  QCOMPARE(queued_submit.value(QStringLiteral("queued")).toBool(), true);
}

void PreferencesTest::projectDialogEditsCreateAndDisplayFields() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::ProjectDialog create(theme, nullptr);
  create.show();
  QTest::qWait(10);
  QVERIFY(create.is_create());
  auto* name = create.findChild<QLineEdit*>(QStringLiteral("projectName"));
  auto* description =
      create.findChild<QLineEdit*>(QStringLiteral("projectDescription"));
  auto* folders =
      create.findChild<QPlainTextEdit*>(QStringLiteral("projectFolders"));
  auto* primary =
      create.findChild<QComboBox*>(QStringLiteral("projectPrimary"));
  auto* use = create.findChild<QCheckBox*>(QStringLiteral("projectUse"));
  QVERIFY(name != nullptr);
  QVERIFY(description != nullptr);
  QVERIFY(folders != nullptr);
  QVERIFY(primary != nullptr);
  QVERIFY(use != nullptr);
  name->setText(QStringLiteral("Gamma"));
  description->setText(QStringLiteral("Native project"));
  folders->setPlainText(
      QStringLiteral("/code/gamma\n/code/gamma\n"
                     "/code/shared\n"));
  QCOMPARE(create.folders(), (QStringList{QStringLiteral("/code/gamma"),
                                          QStringLiteral("/code/shared")}));
  QCOMPARE(primary->count(), 3);
  primary->setCurrentIndex(primary->findData(QStringLiteral("/code/shared")));
  QCOMPARE(create.primary_path(), QStringLiteral("/code/shared"));
  QVERIFY(create.use_after_create());

  // The Browse button is the only way to attach a real directory in edit
  // mode. `AddFolderPath` is the non-modal seam used by that button.
  auto* browse =
      create.findChild<QPushButton*>(QStringLiteral("projectBrowseFolder"));
  QVERIFY(browse != nullptr);
  QTemporaryDir browse_dir;
  QVERIFY(browse_dir.isValid());
  const QString extra_folder = browse_dir.filePath(QStringLiteral("extra"));
  QVERIFY(QDir().mkpath(extra_folder));
  create.AddFolderPath(extra_folder);
  QCOMPARE(create.folders().size(), 3);
  QVERIFY(create.folders().contains(extra_folder));
  create.AddFolderPath(extra_folder);
  QCOMPARE(create.folders().size(), 3);
  QCOMPARE(create.primary_path(), QStringLiteral("/code/shared"));

  hermes::ui::ProjectDialog adopt(theme, nullptr);
  adopt.SetCreatePrefill(QStringLiteral("SSC"),
                         QStringList{QStringLiteral("/code/ssc")});
  QCOMPARE(adopt.name(), QStringLiteral("SSC"));
  QCOMPARE(adopt.folders(), QStringList{QStringLiteral("/code/ssc")});
  QCOMPARE(adopt.primary_path(), QStringLiteral("/code/ssc"));
  QVERIFY(adopt.use_after_create());

  hermes::ui::ProjectInfo existing;
  existing.id = QStringLiteral("p1");
  existing.name = QStringLiteral("Alpha");
  existing.description = QStringLiteral("Existing");
  existing.primary_path = QStringLiteral("/code/alpha");
  existing.folders.push_back(
      {QStringLiteral("/code/alpha"), QStringLiteral("Alpha"), true});
  hermes::ui::ProjectDialog edit(theme, &existing);
  QVERIFY(!edit.is_create());
  QCOMPARE(edit.name(), QStringLiteral("Alpha"));
  QCOMPARE(edit.description(), QStringLiteral("Existing"));
  QCOMPARE(edit.folders(), QStringList{QStringLiteral("/code/alpha")});
  QCOMPARE(edit.original_folders(), QStringList{QStringLiteral("/code/alpha")});
  edit.SetCreatePrefill(QStringLiteral("Wrong"),
                        QStringList{QStringLiteral("/tmp/wrong")});
  QCOMPARE(edit.name(), QStringLiteral("Alpha"));
  QCOMPARE(edit.folders(), QStringList{QStringLiteral("/code/alpha")});
  auto* edit_folders =
      edit.findChild<QPlainTextEdit*>(QStringLiteral("projectFolders"));
  auto* edit_primary =
      edit.findChild<QComboBox*>(QStringLiteral("projectPrimary"));
  QVERIFY(edit_folders->isReadOnly());
  QVERIFY(!edit_primary->isEnabled());
  const QString edit_extra = browse_dir.filePath(QStringLiteral("edit-extra"));
  QVERIFY(QDir().mkpath(edit_extra));
  edit.AddFolderPath(edit_extra);
  QCOMPARE(edit.folders().size(), 2);
  QVERIFY(edit.folders().contains(edit_extra));
  QCOMPARE(edit.original_folders(), QStringList{QStringLiteral("/code/alpha")});
}

void PreferencesTest::
    projectAppearanceParsesColorsIconsAndFiltersDismissedAutos() {
  QCOMPARE(hermes::ui::ProjectIconCodepoint(QStringLiteral("rocket")),
           static_cast<ushort>(0xEB44));
  QCOMPARE(hermes::ui::ProjectIconCodepoint(QStringLiteral("not-an-icon")),
           static_cast<ushort>(0xEA83));
  QCOMPARE(hermes::ui::ProjectAppearanceColors().size(), 12);
  QCOMPARE(static_cast<int>(hermes::ui::ProjectAppearanceIcons().size()), 28);

  const QColor hue =
      hermes::ui::ProjectColorValue(QStringLiteral("hsl(120 68% 58%)"));
  QVERIFY(hue.isValid());
  QCOMPARE(qRound(hue.hslHueF() * 360.0), 120);
  QCOMPARE(hermes::ui::ProjectColorValue(QStringLiteral("#f43f5e"))
               .name(QColor::HexRgb),
           QStringLiteral("#f43f5e"));
  QVERIFY(!hermes::ui::ProjectColorValue(QStringLiteral("junk")).isValid());
  QVERIFY(!hermes::ui::ProjectColorValue(QString()).isValid());

  hermes::ui::ProjectNode auto_node;
  auto_node.id = QStringLiteral("/code/auto");
  auto_node.is_auto = true;
  hermes::ui::ProjectNode explicit_node;
  explicit_node.id = QStringLiteral("p_real");
  hermes::ui::ProjectNode home_node;
  home_node.id = QStringLiteral("__home__");
  home_node.is_no_project = true;
  const QStringList dismissed{QStringLiteral("/code/auto"),
                              QStringLiteral("p_real")};
  const QString encoded = hermes::ui::EncodeDismissedAutoProjectIds(dismissed);
  QCOMPARE(hermes::ui::DecodeDismissedAutoProjectIds(encoded), dismissed);
  QVERIFY(hermes::ui::DecodeDismissedAutoProjectIds(QStringLiteral("junk"))
              .isEmpty());
  const std::vector<hermes::ui::ProjectNode> visible =
      hermes::ui::FilterVisibleProjects({auto_node, explicit_node, home_node},
                                        {QStringLiteral("/code/auto")});
  QCOMPARE(static_cast<int>(visible.size()), 2);
  QCOMPARE(visible[0].id, QStringLiteral("p_real"));
  QCOMPARE(visible[1].id, QStringLiteral("__home__"));

  const QJsonObject appearance = hermes::ui::BuildProjectAppearanceParams(
      QStringLiteral("rocket"), QStringLiteral(""));
  QCOMPARE(appearance.value(QStringLiteral("icon")).toString(),
           QStringLiteral("rocket"));
  QVERIFY(appearance.contains(QStringLiteral("color")));
  QVERIFY(appearance.value(QStringLiteral("color")).toString().isEmpty());
  const QJsonObject created = hermes::ui::BuildProjectCreateParams(
      QStringLiteral("Auto"), {QStringLiteral("/code/auto")},
      QStringLiteral("/code/auto"), QString(), false, QStringLiteral("rocket"),
      QStringLiteral("#f43f5e"));
  QCOMPARE(created.value(QStringLiteral("icon")).toString(),
           QStringLiteral("rocket"));
  QCOMPARE(created.value(QStringLiteral("color")).toString(),
           QStringLiteral("#f43f5e"));

  hermes::ui::ProjectAppearanceDialog dialog{QString(), QString()};
  QString applied_color;
  QString applied_icon;
  dialog.on_apply = [&](const QString& color, const QString& icon) {
    applied_color = color;
    applied_icon = icon;
  };
  dialog.show();
  QTest::qWait(10);
  auto* first_color =
      dialog.findChild<QPushButton*>(QStringLiteral("projectColor0"));
  auto* rocket =
      dialog.findChild<QPushButton*>(QStringLiteral("projectIcon_rocket"));
  QVERIFY(first_color != nullptr);
  QVERIFY(rocket != nullptr);
  first_color->click();
  QCOMPARE(applied_color, hermes::ui::ProjectAppearanceColors().at(0));
  QVERIFY(applied_icon.isEmpty());
  dialog.show();
  QTest::qWait(10);
  rocket->click();
  QCOMPARE(applied_color, hermes::ui::ProjectAppearanceColors().at(0));
  QCOMPARE(applied_icon, QStringLiteral("rocket"));
}

void PreferencesTest::uiCacheRoundTripsSessionsAndProjects() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QByteArray old_cache = qgetenv("HERMES_UI_CACHE");
  qputenv("HERMES_UI_CACHE", dir.path().toUtf8());

  hermes::ui::CachedSessionState session_cache;
  session_cache.profile = QStringLiteral("default");
  session_cache.selected_session_id = QStringLiteral("s1");
  hermes::ui::SessionSummary session;
  session.id = QStringLiteral("s1");
  session.title = QStringLiteral("Cached chat");
  session.preview = QStringLiteral("hello");
  session.model = QStringLiteral("m1");
  session.provider = QStringLiteral("p1");
  session.reasoning_effort = QStringLiteral("high");
  session.project_id = QStringLiteral("p1");
  session.cwd = QStringLiteral("/code/alpha");
  session.started_at_secs = 100;
  session.last_active_secs = 200;
  session.message_count = 2;
  session.revision = 4;
  session_cache.sessions.push_back(session);

  hermes::ui::ChatMessage message;
  message.row_id = 42;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::fromSecsSinceEpoch(200);
  message.streaming = true;
  message.reasoning = QStringLiteral("thinking");
  message.reasoning_streaming = true;
  message.raw_text = QStringLiteral("answer");
  message.duration_secs = 9;
  hermes::ui::MessageBlock block;
  block.kind = hermes::ui::BlockKind::kCode;
  block.text = QStringLiteral("print(1)");
  block.language = QStringLiteral("python");
  block.id = QStringLiteral("tool-1");
  message.blocks.push_back(block);
  message.reactions.push_back({QStringLiteral("+1"), QStringLiteral("me")});
  session_cache.messages.push_back(message);

  QVERIFY(hermes::ui::SessionCachePath(QStringLiteral("default")) !=
          hermes::ui::SessionCachePath(QStringLiteral("work")));
  QVERIFY(
      !hermes::ui::LoadSessionCache(QStringLiteral("missing"), &session_cache));
  QString error;
  QVERIFY(hermes::ui::SaveSessionCache(session_cache, &error));

  hermes::ui::CachedSessionState loaded_session;
  QVERIFY(
      hermes::ui::LoadSessionCache(QStringLiteral("default"), &loaded_session));
  QCOMPARE(loaded_session.selected_session_id, QStringLiteral("s1"));
  QCOMPARE(static_cast<int>(loaded_session.sessions.size()), 1);
  QCOMPARE(loaded_session.sessions[0].title, QStringLiteral("Cached chat"));
  QCOMPARE(loaded_session.sessions[0].revision, 4);
  QCOMPARE(loaded_session.sessions[0].reasoning_effort, QStringLiteral("high"));
  QCOMPARE(loaded_session.sessions[0].project_id, QStringLiteral("p1"));
  QCOMPARE(loaded_session.sessions[0].cwd, QStringLiteral("/code/alpha"));
  QCOMPARE(static_cast<int>(loaded_session.messages.size()), 1);
  QCOMPARE(loaded_session.messages[0].row_id, static_cast<qint64>(42));
  QCOMPARE(loaded_session.messages[0].blocks[0].kind,
           hermes::ui::BlockKind::kCode);
  QCOMPARE(loaded_session.messages[0].blocks[0].detail, QString());
  QCOMPARE(loaded_session.messages[0].reactions[0].emoji, QStringLiteral("+1"));
  // A cached row is history, never a live spinner.
  QVERIFY(!loaded_session.messages[0].streaming);
  QVERIFY(!loaded_session.messages[0].reasoning_streaming);
  QCOMPARE(loaded_session.messages[0].duration_secs, -1.0);

  hermes::ui::CachedProjectState project_cache;
  project_cache.profile = QStringLiteral("default");
  project_cache.scope = QStringLiteral("p1");
  project_cache.projects.loaded = true;
  project_cache.projects.profile = QStringLiteral("default");
  project_cache.projects.active_id = QStringLiteral("p1");
  hermes::ui::ProjectInfo project;
  project.id = QStringLiteral("p1");
  project.slug = QStringLiteral("alpha");
  project.name = QStringLiteral("Alpha");
  project.primary_path = QStringLiteral("/code/alpha");
  project.folders.push_back(
      {QStringLiteral("/code/alpha"), QStringLiteral("Alpha"), true});
  project_cache.projects.projects.push_back(project);
  hermes::ui::ProjectNode node;
  node.id = QStringLiteral("p1");
  node.label = QStringLiteral("Alpha");
  node.path = QStringLiteral("/code/alpha");
  node.session_count = 1;
  node.session_ids = {QStringLiteral("s1")};
  project_cache.projects.tree.push_back(node);
  QVERIFY(hermes::ui::SaveProjectCache(project_cache, &error));

  hermes::ui::CachedProjectState loaded_project;
  QVERIFY(
      hermes::ui::LoadProjectCache(QStringLiteral("default"), &loaded_project));
  QCOMPARE(loaded_project.scope, QStringLiteral("p1"));
  QVERIFY(loaded_project.projects.loaded);
  QCOMPARE(loaded_project.projects.active_id, QStringLiteral("p1"));
  QCOMPARE(loaded_project.projects.projects[0].name, QStringLiteral("Alpha"));
  QCOMPARE(loaded_project.projects.projects[0].folders[0].path,
           QStringLiteral("/code/alpha"));
  QVERIFY(loaded_project.projects.projects[0].folders[0].is_primary);
  QCOMPARE(loaded_project.projects.tree[0].session_ids,
           QStringList{QStringLiteral("s1")});

  hermes::ui::CachedModelCatalogState catalog_cache;
  catalog_cache.profile = QStringLiteral("default");
  catalog_cache.models_loaded = true;
  catalog_cache.model_catalog_serial = 7;
  catalog_cache.profile_provider = QStringLiteral("p1");
  catalog_cache.profile_model = QStringLiteral("m1");
  hermes::ui::ModelProvider provider;
  provider.name = QStringLiteral("Provider One");
  provider.slug = QStringLiteral("p1");
  provider.models = {QStringLiteral("m1"), QStringLiteral("m2")};
  catalog_cache.providers.push_back(provider);
  QVERIFY(hermes::ui::SaveModelCatalogCache(catalog_cache, &error));
  hermes::ui::CachedModelCatalogState loaded_catalog;
  QVERIFY(hermes::ui::LoadModelCatalogCache(QStringLiteral("default"),
                                            &loaded_catalog));
  QVERIFY(loaded_catalog.models_loaded);
  QCOMPARE(loaded_catalog.model_catalog_serial, 7);
  QCOMPARE(loaded_catalog.profile_provider, QStringLiteral("p1"));
  QCOMPARE(loaded_catalog.profile_model, QStringLiteral("m1"));
  QCOMPARE(static_cast<int>(loaded_catalog.providers.size()), 1);
  QCOMPARE(loaded_catalog.providers[0].slug, QStringLiteral("p1"));
  QCOMPARE(loaded_catalog.providers[0].models,
           (QStringList{QStringLiteral("m1"), QStringLiteral("m2")}));
  {
    QFile file(hermes::ui::ModelCatalogCachePath(QStringLiteral("default")));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(
        QJsonDocument(
            QJsonObject{{QStringLiteral("version"), 999},
                        {QStringLiteral("profile"), QStringLiteral("default")},
                        {QStringLiteral("model_providers"), QJsonArray{}}})
            .toJson(QJsonDocument::Compact));
  }
  QVERIFY(!hermes::ui::LoadModelCatalogCache(QStringLiteral("default"),
                                             &loaded_catalog));

  // The cache keeps a useful recent window, never a second full database.
  hermes::ui::CachedSessionState dense;
  dense.profile = QStringLiteral("dense");
  for (int i = 0; i < 140; ++i) {
    hermes::ui::ChatMessage row;
    row.row_id = i;
    row.role = hermes::ui::MessageRole::kAssistant;
    row.raw_text = QStringLiteral("row %1").arg(i);
    dense.messages.push_back(row);
  }
  QVERIFY(hermes::ui::SaveSessionCache(dense, &error));
  hermes::ui::CachedSessionState loaded_dense;
  QVERIFY(hermes::ui::LoadSessionCache(QStringLiteral("dense"), &loaded_dense));
  QCOMPARE(static_cast<int>(loaded_dense.messages.size()), 120);
  QCOMPARE(loaded_dense.messages.front().row_id, static_cast<qint64>(20));
  QCOMPARE(loaded_dense.messages.back().row_id, static_cast<qint64>(139));

  // Corrupt/old files are ignored instead of breaking startup.
  {
    QFile file(hermes::ui::SessionCachePath(QStringLiteral("default")));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("{not json");
  }
  QVERIFY(!hermes::ui::LoadSessionCache(QStringLiteral("default"),
                                        &loaded_session));
  {
    QFile file(hermes::ui::ProjectCachePath(QStringLiteral("default")));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(
        QJsonDocument(
            QJsonObject{{QStringLiteral("version"), 999},
                        {QStringLiteral("profile"), QStringLiteral("default")},
                        {QStringLiteral("projects"), QJsonArray{}},
                        {QStringLiteral("tree"), QJsonArray{}}})
            .toJson(QJsonDocument::Compact));
  }
  QVERIFY(!hermes::ui::LoadProjectCache(QStringLiteral("default"),
                                        &loaded_project));

  if (old_cache.isEmpty()) {
    qunsetenv("HERMES_UI_CACHE");
  } else {
    qputenv("HERMES_UI_CACHE", old_cache);
  }
}

void PreferencesTest::inputDraftsSurviveRestartAndClearWhenEmptied() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QByteArray old_cache = qgetenv("HERMES_UI_CACHE");
  qputenv("HERMES_UI_CACHE", dir.path().toUtf8());

  hermes::ui::ResetInputDraftCacheForTest();
  hermes::ui::InstallInputDraftCache();

  {
    QWidget window;
    window.setObjectName(QStringLiteral("inputDraftTestWindow"));
    auto* line = new QLineEdit(&window);
    line->setObjectName(QStringLiteral("inputDraftTestLine"));
    window.resize(240, 60);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.raise();
    window.activateWindow();
    QTRY_VERIFY(QTest::qWaitForWindowActive(&window));
    line->setFocus();
    QTRY_VERIFY(line->hasFocus());
    QTest::keyClicks(line, QStringLiteral("hello draft"));
    QCOMPARE(line->text(), QStringLiteral("hello draft"));
  }

  // Reset deletes the in-memory store without compacting the journal, exactly
  // like a process crash. The next instance must replay the journal.
  hermes::ui::ResetInputDraftCacheForTest();
  hermes::ui::InstallInputDraftCache();

  {
    QWidget window;
    window.setObjectName(QStringLiteral("inputDraftTestWindow"));
    auto* line = new QLineEdit(&window);
    line->setObjectName(QStringLiteral("inputDraftTestLine"));
    window.resize(240, 60);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.raise();
    window.activateWindow();
    QTRY_VERIFY(QTest::qWaitForWindowActive(&window));
    QTRY_COMPARE(line->text(), QStringLiteral("hello draft"));

    line->setFocus();
    QTRY_VERIFY(line->hasFocus());
    line->selectAll();
    QTest::keyClick(line, Qt::Key_Backspace);
    QCOMPARE(line->text(), QString());
  }

  hermes::ui::ResetInputDraftCacheForTest();
  hermes::ui::InstallInputDraftCache();

  {
    QWidget window;
    window.setObjectName(QStringLiteral("inputDraftTestWindow"));
    auto* line = new QLineEdit(&window);
    line->setObjectName(QStringLiteral("inputDraftTestLine"));
    window.resize(240, 60);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    // Emptying an input must erase the old draft instead of resurrecting it.
    QCOMPARE(line->text(), QString());
  }

  hermes::ui::ResetInputDraftCacheForTest();
  if (old_cache.isEmpty()) {
    qunsetenv("HERMES_UI_CACHE");
  } else {
    qputenv("HERMES_UI_CACHE", old_cache);
  }
}

void PreferencesTest::inputDraftsSurviveWidgetDestruction() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QByteArray old_cache = qgetenv("HERMES_UI_CACHE");
  qputenv("HERMES_UI_CACHE", dir.path().toUtf8());
  hermes::ui::ResetInputDraftCacheForTest();
  hermes::ui::InstallInputDraftCache();

  // A focused, edited field inside a nested widget that is torn down (a
  // dialog closing, a page rebuilding): QWidget's destructor calls
  // clearFocus(), which fires FocusOut through the application event filters
  // while the tree is half-destroyed — the parent's children list has null
  // slots and the field's subclass (its vptr) is already gone.
  {
    QWidget window;
    window.setObjectName(QStringLiteral("draftDestroyWindow"));
    auto* dialog = new QDialog(&window);
    dialog->setObjectName(QStringLiteral("draftDestroyDialog"));
    auto* line = new QLineEdit(dialog);
    line->setObjectName(QStringLiteral("draftDestroyLine"));
    window.resize(260, 90);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.raise();
    window.activateWindow();
    QTRY_VERIFY(QTest::qWaitForWindowActive(&window));
    dialog->show();
    line->setFocus();
    QTRY_VERIFY(line->hasFocus());
    QTest::keyClicks(line, QStringLiteral("half-written answer"));
    QCOMPARE(line->text(), QStringLiteral("half-written answer"));
  }

  // The draft the field held must still be there for the next dialog, not
  // wiped by a capture that read an empty, already-destroyed field.
  {
    QWidget window;
    window.setObjectName(QStringLiteral("draftDestroyWindow"));
    auto* dialog = new QDialog(&window);
    dialog->setObjectName(QStringLiteral("draftDestroyDialog"));
    auto* line = new QLineEdit(dialog);
    line->setObjectName(QStringLiteral("draftDestroyLine"));
    window.resize(260, 90);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.raise();
    window.activateWindow();
    QTRY_VERIFY(QTest::qWaitForWindowActive(&window));
    dialog->show();
    line->setFocus();
    QTRY_COMPARE(line->text(), QStringLiteral("half-written answer"));
  }

  hermes::ui::ResetInputDraftCacheForTest();
  if (old_cache.isEmpty()) {
    qunsetenv("HERMES_UI_CACHE");
  } else {
    qputenv("HERMES_UI_CACHE", old_cache);
  }
}

void PreferencesTest::inputDraftsSkipSearchPasswordsAndReadOnlyFields() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QByteArray old_cache = qgetenv("HERMES_UI_CACHE");
  qputenv("HERMES_UI_CACHE", dir.path().toUtf8());

  hermes::ui::ResetInputDraftCacheForTest();
  hermes::ui::InstallInputDraftCache();

  {
    QWidget window;
    window.setObjectName(QStringLiteral("inputDraftSkipWindow"));
    auto* search = new QLineEdit(&window);
    search->setObjectName(QStringLiteral("sessionSearch"));
    auto* password = new QLineEdit(&window);
    password->setObjectName(QStringLiteral("gatewayPassword"));
    password->setEchoMode(QLineEdit::Password);
    auto* read_only = new QLineEdit(&window);
    read_only->setObjectName(QStringLiteral("gatewayPath"));
    read_only->setReadOnly(true);
    auto* allowed = new QLineEdit(&window);
    allowed->setObjectName(QStringLiteral("gatewayName"));
    window.resize(320, 160);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.raise();
    window.activateWindow();
    QTRY_VERIFY(QTest::qWaitForWindowActive(&window));

    search->setFocus();
    QTRY_VERIFY(search->hasFocus());
    QTest::keyClicks(search, QStringLiteral("find me"));
    password->setFocus();
    QTRY_VERIFY(password->hasFocus());
    QTest::keyClicks(password, QStringLiteral("secret"));
    read_only->setFocus();
    QTRY_VERIFY(read_only->hasFocus());
    QTest::keyClicks(read_only, QStringLiteral("locked"));
    allowed->setFocus();
    QTRY_VERIFY(allowed->hasFocus());
    QTest::keyClicks(allowed, QStringLiteral("keep me"));
  }

  hermes::ui::ResetInputDraftCacheForTest();
  hermes::ui::InstallInputDraftCache();

  {
    QWidget window;
    window.setObjectName(QStringLiteral("inputDraftSkipWindow"));
    auto* search = new QLineEdit(&window);
    search->setObjectName(QStringLiteral("sessionSearch"));
    auto* password = new QLineEdit(&window);
    password->setObjectName(QStringLiteral("gatewayPassword"));
    password->setEchoMode(QLineEdit::Password);
    auto* read_only = new QLineEdit(&window);
    read_only->setObjectName(QStringLiteral("gatewayPath"));
    read_only->setReadOnly(true);
    auto* allowed = new QLineEdit(&window);
    allowed->setObjectName(QStringLiteral("gatewayName"));
    window.resize(320, 160);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    QCOMPARE(search->text(), QString());
    QCOMPARE(password->text(), QString());
    QCOMPARE(read_only->text(), QString());
    QTRY_COMPARE(allowed->text(), QStringLiteral("keep me"));
  }

  hermes::ui::ResetInputDraftCacheForTest();
  if (old_cache.isEmpty()) {
    qunsetenv("HERMES_UI_CACHE");
  } else {
    qputenv("HERMES_UI_CACHE", old_cache);
  }
}

void PreferencesTest::composerDraftSignalOnlyTracksUserEdits() {
  hermes::ui::Composer composer(hermes::ui::Theme::Light());
  composer.resize(640, 220);
  composer.show();
  QVERIFY(QTest::qWaitForWindowExposed(&composer));
  composer.raise();
  composer.activateWindow();
  QTRY_VERIFY(QTest::qWaitForWindowActive(&composer));
  auto* editor = composer.findChild<QTextEdit*>();
  QVERIFY(editor != nullptr);
  QSignalSpy drafts(&composer, &hermes::ui::Composer::DraftChanged);

  // Programmatic restore, prefill and history recall must not overwrite the
  // per-session crash draft with text the user never authored in this editor.
  composer.SetText(QStringLiteral("programmatic"));
  QCOMPARE(drafts.count(), 0);

  editor->setFocus();
  QTRY_VERIFY(editor->hasFocus());
  QTest::keyClicks(editor, QStringLiteral("typed"));
  QVERIFY(drafts.count() > 0);
  QCOMPARE(drafts.last().at(0).toString(), composer.Text());

  composer.SetHistory({QStringLiteral("old prompt")});
  composer.SetText(QStringLiteral("draft"));
  drafts.clear();
  editor->moveCursor(QTextCursor::Start);
  QTest::keyClick(editor, Qt::Key_Up);
  QCOMPARE(composer.Text(), QStringLiteral("old prompt"));
  QCOMPARE(drafts.count(), 0);
}

void PreferencesTest::profileSelectionFallsBackWhenSavedNameIsGone() {
  const QStringList profiles{QStringLiteral("default"), QStringLiteral("work"),
                             QStringLiteral("research")};
  QCOMPARE(hermes::ui::ProfileIndexByName(profiles, QStringLiteral("work")), 1);
  QCOMPARE(hermes::ui::ProfileIndexByName(profiles, QStringLiteral("research")),
           2);
  QCOMPARE(hermes::ui::ProfileIndexByName(profiles, QStringLiteral("deleted")),
           -1);
  QCOMPARE(hermes::ui::ProfileIndexByName(profiles, QString()), -1);
}

void PreferencesTest::browserAutomationParsesEndpointsAndConsent() {
  using hermes::ui::BrowserConsentState;
  using hermes::ui::BrowserManageConnected;
  using hermes::ui::BrowserManageMessages;
  using hermes::ui::BrowserManageUrl;
  using hermes::ui::BrowserUseRealProfile;
  using hermes::ui::BuildBrowserConsentPatch;
  using hermes::ui::BuildBrowserManageParams;
  using hermes::ui::NormalizeCdpEndpoint;
  using hermes::ui::ParseCdpEndpoint;
  using hermes::ui::ShouldOfferBrowserConsent;

  QString error;
  auto endpoint = ParseCdpEndpoint(QString(), &error);
  QVERIFY(endpoint.has_value());
  QCOMPARE(endpoint->Display(), QStringLiteral("http://127.0.0.1:9222"));
  QVERIFY(!endpoint->direct_page);

  endpoint = ParseCdpEndpoint(QStringLiteral("localhost:9333"), &error);
  QVERIFY(endpoint.has_value());
  QCOMPARE(endpoint->Display(), QStringLiteral("http://localhost:9333"));

  endpoint = ParseCdpEndpoint(
      QStringLiteral("https://browser.test:9443/json/version"), &error);
  QVERIFY(endpoint.has_value());
  QCOMPARE(endpoint->Display(), QStringLiteral("https://browser.test:9443"));

  endpoint = ParseCdpEndpoint(
      QStringLiteral("ws://127.0.0.1:9222/devtools/page/ABC"), &error);
  QVERIFY(endpoint.has_value());
  QVERIFY(endpoint->direct_page);
  QVERIFY(!endpoint->direct_browser);
  QCOMPARE(endpoint->Display(),
           QStringLiteral("ws://127.0.0.1:9222/devtools/page/ABC"));

  endpoint = ParseCdpEndpoint(
      QStringLiteral("wss://browser.test/devtools/browser/XYZ"), &error);
  QVERIFY(endpoint.has_value());
  QVERIFY(endpoint->direct_browser);
  QCOMPARE(NormalizeCdpEndpoint(
               QStringLiteral("wss://browser.test/devtools/browser/XYZ")),
           QStringLiteral("wss://browser.test/devtools/browser/XYZ"));

  QVERIFY(!ParseCdpEndpoint(QStringLiteral("ftp://127.0.0.1:21"), &error)
               .has_value());
  QVERIFY(error.contains(QStringLiteral("scheme")));
  QVERIFY(!ParseCdpEndpoint(QStringLiteral("ws://127.0.0.1:9222/not-devtools"),
                            &error)
               .has_value());

  const QJsonObject config{
      {QStringLiteral("browser"),
       QJsonObject{{QStringLiteral("use_real_profile"), true}}}};
  QVERIFY(BrowserUseRealProfile(config));
  QVERIFY(!BrowserUseRealProfile(QJsonObject{}));
  QCOMPARE(BuildBrowserConsentPatch(true)
               .value(QStringLiteral("browser"))
               .toObject()
               .value(QStringLiteral("use_real_profile"))
               .toBool(),
           true);

  BrowserConsentState consent;
  QVERIFY(ShouldOfferBrowserConsent(consent));
  consent.use_real_profile = true;
  QVERIFY(!ShouldOfferBrowserConsent(consent));
  consent.use_real_profile = false;
  consent.prompt_dismissed = true;
  QVERIFY(!ShouldOfferBrowserConsent(consent));
  consent.prompt_dismissed = false;
  consent.muted = true;
  QVERIFY(!ShouldOfferBrowserConsent(consent));

  const QJsonObject manage = BuildBrowserManageParams(
      QStringLiteral("connect"), QStringLiteral("http://127.0.0.1:9222"),
      QStringLiteral("default"));
  QCOMPARE(manage.value(QStringLiteral("action")).toString(),
           QStringLiteral("connect"));
  QCOMPARE(manage.value(QStringLiteral("url")).toString(),
           QStringLiteral("http://127.0.0.1:9222"));
  QCOMPARE(manage.value(QStringLiteral("profile")).toString(),
           QStringLiteral("default"));
  const QJsonObject status =
      BuildBrowserManageParams(QString(), QString(), QString());
  QCOMPARE(status.value(QStringLiteral("action")).toString(),
           QStringLiteral("status"));
  QVERIFY(!status.contains(QStringLiteral("url")));
  QVERIFY(!status.contains(QStringLiteral("profile")));

  const QJsonObject result{
      {QStringLiteral("connected"), true},
      {QStringLiteral("url"), QStringLiteral("ws://127.0.0.1:9222/page")},
      {QStringLiteral("messages"),
       QJsonArray{QStringLiteral("launched"), QString()}}};
  QVERIFY(BrowserManageConnected(result));
  QCOMPARE(BrowserManageUrl(result),
           QStringLiteral("ws://127.0.0.1:9222/page"));
  QCOMPARE(BrowserManageMessages(result), QStringLiteral("launched"));
}

void PreferencesTest::browserAutomationBuildsPointerEventsAndScreenshots() {
  using hermes::ui::BrowserScreenshotName;
  using hermes::ui::BuildBrowserClickEvents;
  using hermes::ui::BuildBrowserDragEvents;
  using hermes::ui::DecodeBrowserScreenshot;
  using hermes::ui::SaveBrowserScreenshot;

  const auto click =
      BuildBrowserClickEvents(10.0, 20.0, QStringLiteral("left"), 2);
  QCOMPARE(click.size(), static_cast<std::size_t>(3));
  QCOMPARE(click[0].value(QStringLiteral("type")).toString(),
           QStringLiteral("mouseMoved"));
  QCOMPARE(click[0].value(QStringLiteral("buttons")).toInt(), 0);
  QCOMPARE(click[1].value(QStringLiteral("type")).toString(),
           QStringLiteral("mousePressed"));
  QCOMPARE(click[1].value(QStringLiteral("button")).toString(),
           QStringLiteral("left"));
  QCOMPARE(click[1].value(QStringLiteral("buttons")).toInt(), 1);
  QCOMPARE(click[1].value(QStringLiteral("clickCount")).toInt(), 2);
  QCOMPARE(click[2].value(QStringLiteral("type")).toString(),
           QStringLiteral("mouseReleased"));
  QCOMPARE(click[2].value(QStringLiteral("buttons")).toInt(), 0);
  QCOMPARE(click[2].value(QStringLiteral("x")).toDouble(), 10.0);
  QCOMPARE(click[2].value(QStringLiteral("y")).toDouble(), 20.0);

  const auto right =
      BuildBrowserClickEvents(1.0, 2.0, QStringLiteral("right"), 1);
  QCOMPARE(right[1].value(QStringLiteral("button")).toString(),
           QStringLiteral("right"));
  QCOMPARE(right[1].value(QStringLiteral("buttons")).toInt(), 2);

  const auto drag =
      BuildBrowserDragEvents(1.0, 2.0, 30.0, 40.0, QStringLiteral("left"));
  QCOMPARE(drag.size(), static_cast<std::size_t>(4));
  QCOMPARE(drag[1].value(QStringLiteral("type")).toString(),
           QStringLiteral("mousePressed"));
  QCOMPARE(drag[2].value(QStringLiteral("type")).toString(),
           QStringLiteral("mouseMoved"));
  QCOMPARE(drag[2].value(QStringLiteral("buttons")).toInt(), 1);
  QCOMPARE(drag[2].value(QStringLiteral("x")).toDouble(), 30.0);
  QCOMPARE(drag[3].value(QStringLiteral("type")).toString(),
           QStringLiteral("mouseReleased"));

  const QByteArray png("PNG\x00\x01", 5);
  const QJsonObject screenshot{
      {QStringLiteral("data"), QString::fromLatin1(png.toBase64())}};
  QByteArray decoded;
  QString error;
  QVERIFY(DecodeBrowserScreenshot(screenshot, &decoded, &error));
  QCOMPARE(decoded, png);
  QVERIFY(!DecodeBrowserScreenshot(QJsonObject{}, &decoded, &error));
  QVERIFY(!error.isEmpty());

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("shot.png"));
  QVERIFY(SaveBrowserScreenshot(png, path, &error));
  QFile saved(path);
  QVERIFY(saved.open(QIODevice::ReadOnly));
  QCOMPARE(saved.readAll(), png);
  QVERIFY(!SaveBrowserScreenshot(QByteArray(), path, &error));

  const QDateTime stamp(QDate(2026, 11, 11), QTime(9, 5, 7));
  QCOMPARE(BrowserScreenshotName(stamp),
           QStringLiteral("hermes-browser-20261111-090507.png"));
}

void PreferencesTest::cdpClientDispatchesScreenshotAndCoordinates() {
  using hermes::ui::CdpClient;

  QWebSocketServer server(QStringLiteral("cdp-test"),
                          QWebSocketServer::NonSecureMode);
  QVERIFY(server.listen(QHostAddress::LocalHost, 0));
  QVector<QJsonObject> commands;
  QWebSocket* peer = nullptr;
  QObject::connect(&server, &QWebSocketServer::newConnection, &server, [&]() {
    peer = server.nextPendingConnection();
    if (peer == nullptr) {
      return;
    }
    QObject::connect(
        peer, &QWebSocket::textMessageReceived, &server,
        [&](const QString& text) {
          const QJsonObject frame =
              QJsonDocument::fromJson(text.toUtf8()).object();
          commands.append(frame);
          QJsonObject response{{QStringLiteral("id"),
                                frame.value(QStringLiteral("id")).toInt()}};
          if (frame.value(QStringLiteral("method")).toString() ==
              QStringLiteral("Page.captureScreenshot")) {
            response.insert(QStringLiteral("result"),
                            QJsonObject{{QStringLiteral("data"),
                                         QString::fromLatin1(
                                             QByteArray("PNG").toBase64())}});
          } else {
            response.insert(QStringLiteral("result"), QJsonObject());
          }
          peer->sendTextMessage(QString::fromUtf8(
              QJsonDocument(response).toJson(QJsonDocument::Compact)));
        });
  });

  CdpClient client;
  QSignalSpy connected(&client, &CdpClient::Connected);
  const QString websocket =
      QStringLiteral("ws://127.0.0.1:%1/devtools/page/TEST")
          .arg(server.serverPort());
  client.Connect(websocket);
  QTRY_COMPARE(connected.count(), 1);
  QVERIFY(client.IsConnected());
  QTRY_VERIFY(peer != nullptr);

  QByteArray png;
  QString screenshot_error;
  client.CaptureScreenshot([&](const QByteArray& bytes, const QString& error) {
    png = bytes;
    screenshot_error = error;
  });
  QTRY_VERIFY(!png.isEmpty());
  QVERIFY(screenshot_error.isEmpty());
  QCOMPARE(png, QByteArray("PNG"));

  bool click_done = false;
  QString click_error;
  client.Click(12.0, 34.0, QStringLiteral("left"), 2,
               [&](const QJsonObject&, const QString& error) {
                 click_done = true;
                 click_error = error;
               });
  QTRY_VERIFY(click_done);
  QVERIFY(click_error.isEmpty());

  bool drag_done = false;
  client.Drag(1.0, 2.0, 3.0, 4.0, QStringLiteral("left"),
              [&](const QJsonObject&, const QString& error) {
                drag_done = true;
                click_error = error;
              });
  QTRY_VERIFY(drag_done);
  QVERIFY(click_error.isEmpty());

  QStringList input_types;
  for (const QJsonObject& frame : commands) {
    if (frame.value(QStringLiteral("method")).toString() ==
        QStringLiteral("Input.dispatchMouseEvent")) {
      input_types.append(frame.value(QStringLiteral("params"))
                             .toObject()
                             .value(QStringLiteral("type"))
                             .toString());
    }
  }
  QCOMPARE(input_types,
           QStringList(
               {QStringLiteral("mouseMoved"), QStringLiteral("mousePressed"),
                QStringLiteral("mouseReleased"), QStringLiteral("mouseMoved"),
                QStringLiteral("mousePressed"), QStringLiteral("mouseMoved"),
                QStringLiteral("mouseReleased")}));

  client.Disconnect();
  QVERIFY(!client.IsConnected());
  if (peer != nullptr) {
    peer->deleteLater();
  }
  server.close();
}

void PreferencesTest::cdpClientDiscoversHttpAndAttachesBrowserTarget() {
  using hermes::ui::CdpClient;

  QWebSocketServer browser(QStringLiteral("cdp-browser-test"),
                           QWebSocketServer::NonSecureMode);
  QVERIFY(browser.listen(QHostAddress::LocalHost, 0));
  bool attach_flatten = false;
  QString attached_target;
  QString screenshot_session;
  QWebSocket* peer = nullptr;
  QObject::connect(&browser, &QWebSocketServer::newConnection, &browser, [&]() {
    peer = browser.nextPendingConnection();
    if (peer == nullptr) {
      return;
    }
    QObject::connect(
        peer, &QWebSocket::textMessageReceived, &browser,
        [&](const QString& text) {
          const QJsonObject frame =
              QJsonDocument::fromJson(text.toUtf8()).object();
          const QString method =
              frame.value(QStringLiteral("method")).toString();
          QJsonObject result;
          if (method == QStringLiteral("Target.getTargets")) {
            result.insert(
                QStringLiteral("targetInfos"),
                QJsonArray{QJsonObject{
                    {QStringLiteral("type"), QStringLiteral("page")},
                    {QStringLiteral("targetId"), QStringLiteral("PAGE1")}}});
          } else if (method == QStringLiteral("Target.attachToTarget")) {
            const QJsonObject params =
                frame.value(QStringLiteral("params")).toObject();
            attached_target =
                params.value(QStringLiteral("targetId")).toString();
            attach_flatten = params.value(QStringLiteral("flatten")).toBool();
            result.insert(QStringLiteral("sessionId"),
                          QStringLiteral("SESSION1"));
          } else if (method == QStringLiteral("Page.captureScreenshot")) {
            screenshot_session =
                frame.value(QStringLiteral("sessionId")).toString();
            result.insert(QStringLiteral("data"),
                          QString::fromLatin1(QByteArray("PNG2").toBase64()));
          }
          QJsonObject response{
              {QStringLiteral("id"), frame.value(QStringLiteral("id")).toInt()},
              {QStringLiteral("result"), result}};
          peer->sendTextMessage(QString::fromUtf8(
              QJsonDocument(response).toJson(QJsonDocument::Compact)));
        });
  });

  QTcpServer http;
  QVERIFY(http.listen(QHostAddress::LocalHost, 0));
  QObject::connect(&http, &QTcpServer::newConnection, &http, [&]() {
    QTcpSocket* socket = http.nextPendingConnection();
    QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket]() {
      socket->readAll();
      const QString websocket =
          QStringLiteral("ws://127.0.0.1:%1/devtools/page/PAGE1")
              .arg(browser.serverPort());
      const QByteArray body =
          QStringLiteral(
              "[{\"type\":\"page\",\"webSocketDebuggerUrl\":\"%1\"}]")
              .arg(websocket)
              .toUtf8();
      socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n");
      socket->write("Content-Length: ");
      socket->write(QByteArray::number(body.size()));
      socket->write("\r\nConnection: close\r\n\r\n");
      socket->write(body);
      socket->disconnectFromHost();
    });
  });

  CdpClient page_client;
  QSignalSpy page_connected(&page_client, &CdpClient::Connected);
  page_client.Connect(
      QStringLiteral("http://127.0.0.1:%1").arg(http.serverPort()));
  QTRY_COMPARE(page_connected.count(), 1);
  QTRY_VERIFY(peer != nullptr);
  QByteArray png;
  QString error;
  page_client.CaptureScreenshot(
      [&](const QByteArray& bytes, const QString& capture_error) {
        png = bytes;
        error = capture_error;
      });
  QTRY_VERIFY(!png.isEmpty());
  QVERIFY(error.isEmpty());
  QCOMPARE(png, QByteArray("PNG2"));
  QVERIFY(screenshot_session.isEmpty());
  page_client.Disconnect();

  CdpClient browser_client;
  QSignalSpy browser_connected(&browser_client, &CdpClient::Connected);
  browser_client.Connect(
      QStringLiteral("ws://127.0.0.1:%1/devtools/browser/BROWSER")
          .arg(browser.serverPort()));
  QTRY_COMPARE(browser_connected.count(), 1);
  QTRY_VERIFY(attach_flatten);
  QCOMPARE(attached_target, QStringLiteral("PAGE1"));
  png.clear();
  error.clear();
  browser_client.CaptureScreenshot(
      [&](const QByteArray& bytes, const QString& capture_error) {
        png = bytes;
        error = capture_error;
      });
  QTRY_VERIFY(!png.isEmpty());
  QVERIFY(error.isEmpty());
  QCOMPARE(screenshot_session, QStringLiteral("SESSION1"));
  browser_client.Disconnect();

  if (peer != nullptr) {
    peer->deleteLater();
  }
  http.close();
  browser.close();
}

void PreferencesTest::browserAutomationDialogSurfacesControls() {
  using hermes::ui::BrowserAutomationDialog;
  using hermes::ui::BrowserConsentDialog;
  using hermes::ui::CdpCallback;

  int manage_calls = 0;
  BrowserAutomationDialog::Hooks hooks;
  hooks.manage = [&](const QString& action, const QString&, CdpCallback done) {
    ++manage_calls;
    if (action == QStringLiteral("connect")) {
      done(QJsonObject{{QStringLiteral("connected"), false},
                       {QStringLiteral("messages"),
                        QJsonArray{QStringLiteral("No debug browser found")}}},
           QString());
      return;
    }
    done(QJsonObject{{QStringLiteral("connected"), false}}, QString());
  };
  BrowserAutomationDialog dialog(std::move(hooks));
  QCOMPARE(dialog.Endpoint(), QStringLiteral("http://127.0.0.1:9222"));
  QVERIFY(dialog.findChild<QLineEdit*>(
              QStringLiteral("browserAutomationUrl")) != nullptr);
  QVERIFY(dialog.findChild<QPushButton*>(
              QStringLiteral("browserAutomationScreenshot")) != nullptr);
  QVERIFY(dialog.findChild<QPushButton*>(
              QStringLiteral("browserAutomationClick")) != nullptr);
  QVERIFY(dialog.findChild<QDoubleSpinBox*>(
              QStringLiteral("browserAutomationX2")) != nullptr);
  auto* screenshot = dialog.findChild<QPushButton*>(
      QStringLiteral("browserAutomationScreenshot"));
  QVERIFY(screenshot != nullptr);
  QVERIFY(!screenshot->isEnabled());
  auto* connect = dialog.findChild<QPushButton*>(
      QStringLiteral("browserAutomationConnect"));
  QVERIFY(connect != nullptr);
  connect->click();
  QTRY_COMPARE(manage_calls, 1);
  auto* status =
      dialog.findChild<QLabel*>(QStringLiteral("browserAutomationStatus"));
  QVERIFY(status != nullptr);
  QVERIFY(status->text().contains(QStringLiteral("No debug browser found")));
  QVERIFY(connect->isEnabled());

  BrowserConsentDialog consent;
  QVERIFY(consent.findChild<QPushButton*>(
              QStringLiteral("browserConsentEnable")) != nullptr);
  auto* dont_ask =
      consent.findChild<QCheckBox*>(QStringLiteral("browserConsentDontAsk"));
  QVERIFY(dont_ask != nullptr);
  QVERIFY(!consent.dont_ask_again());
  dont_ask->setChecked(true);
  QVERIFY(consent.dont_ask_again());
}

void PreferencesTest::historyHydratesAndPreservesDisplayReasoning() {
  using hermes::ui::ChatMessage;
  using hermes::ui::HistoryContainsAssistant;
  using hermes::ui::MessageRole;
  using hermes::ui::PreserveLiveAssistant;
  using hermes::ui::PreserveLiveReasoning;
  using hermes::ui::PreservePendingUserMessages;
  using hermes::ui::ReasoningTextFromDetails;
  using hermes::ui::ReasoningTextFromRow;

  // display_reasoning is authoritative, including when a commentary split
  // intentionally leaves it empty.
  QCOMPARE(ReasoningTextFromRow(QJsonObject{
               {QStringLiteral("display_reasoning"), QStringLiteral("Shown")},
               {QStringLiteral("reasoning"), QStringLiteral("Raw")}}),
           QStringLiteral("Shown"));
  QCOMPARE(ReasoningTextFromRow(QJsonObject{
               {QStringLiteral("display_reasoning"), QString()},
               {QStringLiteral("reasoning"), QStringLiteral("Raw")}}),
           QString());
  QCOMPARE(ReasoningTextFromRow(QJsonObject{
               {QStringLiteral("reasoning"), QStringLiteral("Raw thought")}}),
           QStringLiteral("Raw thought"));

  // Structured provider envelopes expose prose but never opaque replay data.
  const QJsonArray envelope{
      QJsonObject{
          {QStringLiteral("type"), QStringLiteral("reasoning.summary")},
          {QStringLiteral("summary"), QStringLiteral("Checked the lock.")},
          {QStringLiteral("signature"), QStringLiteral("sig")}},
      QJsonObject{
          {QStringLiteral("type"), QStringLiteral("reasoning.text")},
          {QStringLiteral("text"), QStringLiteral("Return the result.")}}};
  QCOMPARE(ReasoningTextFromDetails(envelope),
           QStringLiteral("Checked the lock.\n\nReturn the result."));
  QCOMPARE(ReasoningTextFromDetails(QString::fromUtf8(
               QJsonDocument(envelope).toJson(QJsonDocument::Compact))),
           QStringLiteral("Checked the lock.\n\nReturn the result."));
  QCOMPARE(ReasoningTextFromDetails(QStringLiteral(
               "[{\"type\":\"thinking\",\"thinking\":\"truncated\"")),
           QString());

  const QDateTime now = QDateTime::currentDateTime();
  ChatMessage live;
  live.role = MessageRole::kAssistant;
  live.timestamp = now;
  live.reasoning = QStringLiteral("The answer lives in reasoning.");

  QVERIFY(!HistoryContainsAssistant({}, live));
  ChatMessage user;
  user.role = MessageRole::kUser;
  user.timestamp = now.addSecs(-2);
  QVERIFY(!HistoryContainsAssistant({user}, live));

  ChatMessage hydrated;
  hydrated.role = MessageRole::kAssistant;
  hydrated.timestamp = now;
  hydrated.raw_text = QStringLiteral("Answer.");
  std::vector<ChatMessage> rows{hydrated};
  QVERIFY(HistoryContainsAssistant(rows, live));
  PreserveLiveReasoning(&rows, {live});
  QCOMPARE(rows.front().reasoning, live.reasoning);
  QCOMPARE(rows.front().raw_text, QStringLiteral("Answer."));

  // History reasoning wins when it is already present.
  hydrated.reasoning = QStringLiteral("Persisted reasoning.");
  rows = {hydrated};
  PreserveLiveReasoning(&rows, {live});
  QCOMPARE(rows.front().reasoning, QStringLiteral("Persisted reasoning."));

  // A history page fetched right after an injected prompt can predate the
  // user row commit. Keep the optimistic bubble; once history carries the
  // same text, do not append a duplicate.
  ChatMessage pending_user;
  pending_user.role = MessageRole::kUser;
  pending_user.timestamp = now.addSecs(-10);
  pending_user.raw_text = QStringLiteral("injected prompt");
  rows = {hydrated};
  PreservePendingUserMessages(&rows, {pending_user});
  QCOMPARE(rows.size(), std::size_t{2});
  QCOMPARE(rows.back().raw_text, QStringLiteral("injected prompt"));

  ChatMessage persisted_user = pending_user;
  persisted_user.row_id = 42;
  rows = {persisted_user, hydrated};
  PreservePendingUserMessages(&rows, {pending_user});
  QCOMPARE(rows.size(), std::size_t{2});

  // `message.complete` publishes the answer before the REST history row is
  // durable. The 700 ms refresh must keep that completed answer instead of
  // replacing the transcript with the older page.
  ChatMessage completed_user;
  completed_user.row_id = 10;
  completed_user.role = MessageRole::kUser;
  completed_user.timestamp = now.addSecs(-2);
  completed_user.raw_text = QStringLiteral("question");
  ChatMessage completed;
  completed.row_id = 0;
  completed.role = MessageRole::kAssistant;
  completed.timestamp = now;
  completed.raw_text = QStringLiteral("Final answer.");
  std::vector<ChatMessage> lagging{completed_user};
  PreserveLiveAssistant(&lagging, {completed_user, completed});
  QCOMPARE(lagging.size(), std::size_t{2});
  QCOMPARE(lagging.back().raw_text, QStringLiteral("Final answer."));

  // Once history contains the same answer, do not append a duplicate.
  std::vector<ChatMessage> caught_up{completed_user, completed};
  PreserveLiveAssistant(&caught_up, {completed_user, completed});
  QCOMPARE(caught_up.size(), std::size_t{2});

  // A history row can exist before its answer text is projected. Fill the
  // missing content from the live row instead of rendering an empty answer.
  ChatMessage projected = completed;
  projected.row_id = 42;
  projected.raw_text.clear();
  std::vector<ChatMessage> projected_rows{projected};
  PreserveLiveAssistant(&projected_rows, {projected, completed});
  QCOMPARE(projected_rows.front().raw_text, QStringLiteral("Final answer."));

  // If a newer prompt has already reached history, insert the completed
  // answer before it rather than appending it to the wrong turn.
  ChatMessage next_user;
  next_user.row_id = 11;
  next_user.role = MessageRole::kUser;
  next_user.timestamp = now.addSecs(5);
  next_user.raw_text = QStringLiteral("next question");
  std::vector<ChatMessage> next_turn{completed_user, next_user};
  PreserveLiveAssistant(&next_turn, {completed_user, completed, next_user});
  QCOMPARE(next_turn.size(), std::size_t{3});
  QCOMPARE(next_turn[1].raw_text, QStringLiteral("Final answer."));
  QCOMPARE(next_turn[2].raw_text, QStringLiteral("next question"));

  // A page that has moved well past the live row means the live tail is
  // stale; let history win.
  ChatMessage much_newer = next_user;
  much_newer.timestamp = now.addSecs(31);
  std::vector<ChatMessage> stale{completed_user, much_newer};
  PreserveLiveAssistant(&stale, {completed_user, completed});
  QCOMPARE(stale.size(), std::size_t{2});
}

void PreferencesTest::assistantReplySegmentsUpsertInsteadOfDuplicating() {
  using hermes::ui::ApplyAssistantDelta;
  using hermes::ui::ApplyAssistantInterim;
  using hermes::ui::ChatMessage;
  using hermes::ui::FindAssistantSegment;
  using hermes::ui::MessageRole;
  using hermes::ui::PreserveLiveAssistant;

  ChatMessage user;
  user.role = MessageRole::kUser;
  user.raw_text = QStringLiteral("question");
  ChatMessage live;
  live.role = MessageRole::kAssistant;
  live.author = QStringLiteral("Hermes");
  live.timestamp = QDateTime::currentDateTime();
  live.streaming = true;
  live.reply_turn_id = QStringLiteral("turn-1");
  live.reply_segment = 0;
  live.reply_offset = 0;
  live.raw_text = QStringLiteral("Good");
  std::vector<ChatMessage> messages{user, live};

  ApplyAssistantDelta(&messages, QStringLiteral(" morning."), "turn-1", 0, 4);
  QCOMPARE(messages.size(), std::size_t{2});
  QCOMPARE(messages.back().raw_text, QStringLiteral("Good morning."));
  // A replayed delta range is dropped instead of appending a second copy.
  QVERIFY(ApplyAssistantDelta(&messages, QStringLiteral(" morning."), "turn-1",
                              0, 4) == nullptr);
  QVERIFY(ApplyAssistantDelta(&messages, QStringLiteral("Good morning."),
                              "turn-1", 0, 0) == nullptr);
  QCOMPARE(messages.size(), std::size_t{2});
  QCOMPARE(messages.back().raw_text, QStringLiteral("Good morning."));

  // `message.interim` seals the streamed commentary in place; it must not add
  // a duplicate assistant bubble next to the live one.
  ApplyAssistantInterim(&messages, "Good morning, here is the answer.",
                        "turn-1", 0);
  QCOMPARE(messages.size(), std::size_t{2});
  QVERIFY(!messages.back().streaming);
  QCOMPARE(messages.back().raw_text,
           QStringLiteral("Good morning, here is the answer."));
  const int sealed_size = messages.back().raw_text.size();
  QVERIFY(ApplyAssistantDelta(&messages, QStringLiteral(" late"), "turn-1", 0,
                              sealed_size) == nullptr);
  QCOMPARE(messages.size(), std::size_t{2});

  // The post-tool segment gets its own bubble and its replay is deduped too.
  ApplyAssistantDelta(&messages, QStringLiteral("\n\nAll clear."), "turn-1", 1,
                      0);
  QCOMPARE(messages.size(), std::size_t{3});
  QVERIFY(messages.back().streaming);
  QCOMPARE(messages.back().raw_text, QStringLiteral("\n\nAll clear."));
  QVERIFY(ApplyAssistantDelta(&messages, QStringLiteral("\n\nAll clear."),
                              "turn-1", 1, 0) == nullptr);
  QCOMPARE(messages.size(), std::size_t{3});
  QVERIFY(FindAssistantSegment(&messages, "turn-1", 0) != nullptr);

  // A non-streamed interim with no message.start still creates one row, and
  // a replayed interim updates it instead of stacking another.
  std::vector<ChatMessage> non_streamed;
  ApplyAssistantInterim(&non_streamed, QStringLiteral("Checking notes."),
                        QStringLiteral("turn-2"), 0);
  ApplyAssistantInterim(&non_streamed, QStringLiteral("Checking notes."),
                        QStringLiteral("turn-2"), 0);
  QCOMPARE(non_streamed.size(), std::size_t{1});
  QVERIFY(!non_streamed.front().streaming);

  // Older gateways without turn/segment stamps keep streaming into one row.
  std::vector<ChatMessage> unstamped;
  ApplyAssistantDelta(&unstamped, QStringLiteral("Hi"), QString(), -1, -1);
  ApplyAssistantDelta(&unstamped, QStringLiteral(" there"), QString(), -1, -1);
  QCOMPARE(unstamped.size(), std::size_t{1});
  QCOMPARE(unstamped.front().raw_text, QStringLiteral("Hi there"));

  // Hydration carries the identity so a reconnect replay after the row lands
  // still finds it instead of starting another turn.
  ChatMessage hydrated;
  hydrated.row_id = 42;
  hydrated.role = MessageRole::kAssistant;
  hydrated.timestamp = live.timestamp;
  hydrated.raw_text = QStringLiteral("Final answer.");
  ChatMessage completed = hydrated;
  completed.row_id = 0;
  completed.reply_turn_id = QStringLiteral("turn-3");
  completed.reply_segment = 1;
  std::vector<ChatMessage> hydrated_rows{hydrated};
  PreserveLiveAssistant(&hydrated_rows, {completed});
  QCOMPARE(hydrated_rows.front().reply_turn_id, QStringLiteral("turn-3"));
  QCOMPARE(hydrated_rows.front().reply_segment, 1);
}

void PreferencesTest::rightRailStagesUnstagesAndIgnoresFiles() {
  if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()) {
    QSKIP("git is not installed");
  }
  QTemporaryDir repository;
  QVERIFY(repository.isValid());
  const QString root = repository.path();
  const auto write_file = [&root](const QString& name,
                                  const QString& contents) {
    QFile file(QDir(root).filePath(name));
    if (!file.open(QIODevice::WriteOnly)) {
      return false;
    }
    return file.write(contents.toUtf8()) >= 0;
  };
  const auto run_git = [&root](const QStringList& arguments,
                               QString* output = nullptr) {
    QProcess process;
    process.setWorkingDirectory(root);
    process.start(QStringLiteral("git"), arguments);
    if (!process.waitForFinished(5000) || process.exitCode() != 0) {
      qWarning() << process.readAllStandardError();
      return false;
    }
    if (output != nullptr) {
      *output =
          QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
    }
    return true;
  };
  QVERIFY(write_file(QStringLiteral("tracked.txt"),
                     QStringLiteral("initial content")));
  QVERIFY(run_git({QStringLiteral("init")}));
  QVERIFY(run_git({QStringLiteral("config"), QStringLiteral("user.email"),
                   QStringLiteral("test@example.com")}));
  QVERIFY(run_git({QStringLiteral("config"), QStringLiteral("user.name"),
                   QStringLiteral("Hermes Test")}));
  QVERIFY(run_git({QStringLiteral("add"), QStringLiteral("tracked.txt")}));
  QVERIFY(run_git({QStringLiteral("commit"), QStringLiteral("-m"),
                   QStringLiteral("initial")}));

  hermes::ui::RightRail rail(hermes::ui::Theme::Light());
  rail.resize(360, 1000);
  rail.show();
  rail.SetProjectContext(QStringLiteral("ignore-test"),
                         QStringLiteral("Ignore Test"), root, {});

  const auto has_git_path = [&rail](const QString& path) {
    for (QPushButton* button : rail.findChildren<QPushButton*>()) {
      if (button->property("gitChangePath").toBool() &&
          button->text().contains(path)) {
        return true;
      }
    }
    return false;
  };
  const auto git_button = [&rail](const QString& prefix, const QString& path) {
    for (QPushButton* button : rail.findChildren<QPushButton*>()) {
      if (button->objectName().startsWith(prefix) &&
          button->property("gitPath").toString() == path) {
        return button;
      }
    }
    return static_cast<QPushButton*>(nullptr);
  };
  const auto ignore_remove = [&rail](const QString& pattern) {
    for (QPushButton* button : rail.findChildren<QPushButton*>()) {
      if (button->objectName().startsWith(
              QStringLiteral("rightRailGitIgnoreRemove")) &&
          button->property("gitIgnorePattern").toString() == pattern) {
        return button;
      }
    }
    return static_cast<QPushButton*>(nullptr);
  };
  const auto gitignore_contains = [&](const QString& line) {
    QFile file(QDir(root).filePath(QStringLiteral(".gitignore")));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
      return false;
    }
    const QStringList lines =
        QString::fromUtf8(file.readAll()).split(QChar('\n'));
    return lines.contains(line);
  };

  QVERIFY(write_file(QStringLiteral("note.txt"), QStringLiteral("note")));
  QVERIFY(
      write_file(QStringLiteral("commit-me.txt"), QStringLiteral("commit me")));
  QVERIFY(write_file(QStringLiteral("tracked.txt"),
                     QStringLiteral("modified content")));
  QDir(root).mkpath(QStringLiteral("logs"));
  QVERIFY(write_file(QStringLiteral("logs/app.log"), QStringLiteral("log")));
  QVERIFY(write_file(QStringLiteral("scratch.tmp"), QStringLiteral("tmp")));
  auto* refresh =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitRefresh"));
  QVERIFY(refresh != nullptr);
  refresh->click();
  QTRY_VERIFY(has_git_path(QStringLiteral("note.txt")));
  QTRY_VERIFY(has_git_path(QStringLiteral("logs/app.log")));

  auto* diff_view = [&rail]() -> QPlainTextEdit* {
    for (QPlainTextEdit* view : rail.findChildren<QPlainTextEdit*>()) {
      if (view->objectName().startsWith(QStringLiteral("rightRailGitDiff"))) {
        return view;
      }
    }
    return nullptr;
  }();
  QVERIFY(diff_view != nullptr);
  QPushButton* tracked_path = git_button(
      QStringLiteral("rightRailGitChangePath"), QStringLiteral("tracked.txt"));
  QTRY_VERIFY(tracked_path != nullptr);
  tracked_path->click();
  QTRY_VERIFY(
      diff_view->toPlainText().contains(QStringLiteral("-initial content")));
  QVERIFY(
      diff_view->toPlainText().contains(QStringLiteral("+modified content")));
  QPushButton* note_path = git_button(QStringLiteral("rightRailGitChangePath"),
                                      QStringLiteral("note.txt"));
  QTRY_VERIFY(note_path != nullptr);
  note_path->click();
  QTRY_VERIFY(diff_view->toPlainText().contains(QStringLiteral("+note")));
  QPushButton* diff_close = nullptr;
  for (QPushButton* button : rail.findChildren<QPushButton*>()) {
    if (button->objectName().startsWith(
            QStringLiteral("rightRailGitDiffClose"))) {
      diff_close = button;
      break;
    }
  }
  QVERIFY(diff_close != nullptr);
  diff_close->click();
  QTRY_VERIFY(!diff_view->isVisible());

  QPushButton* stage_note = git_button(QStringLiteral("rightRailGitStage"),
                                       QStringLiteral("note.txt"));
  QTRY_VERIFY(stage_note != nullptr);
  stage_note->click();
  QTRY_VERIFY(git_button(QStringLiteral("rightRailGitUnstage"),
                         QStringLiteral("note.txt")) != nullptr);
  QString staged;
  QVERIFY(run_git({QStringLiteral("diff"), QStringLiteral("--cached"),
                   QStringLiteral("--name-only")},
                  &staged));
  QVERIFY(staged.contains(QStringLiteral("note.txt")));
  QPushButton* staged_note_path = git_button(
      QStringLiteral("rightRailGitChangePath"), QStringLiteral("note.txt"));
  QTRY_VERIFY(staged_note_path != nullptr);
  staged_note_path->click();
  QTRY_VERIFY(diff_view->toPlainText().contains(QStringLiteral("+note")));
  QPushButton* unstage_note = git_button(QStringLiteral("rightRailGitUnstage"),
                                         QStringLiteral("note.txt"));
  QVERIFY(unstage_note != nullptr);
  unstage_note->click();
  QTRY_VERIFY(git_button(QStringLiteral("rightRailGitStage"),
                         QStringLiteral("note.txt")) != nullptr);
  QVERIFY(run_git({QStringLiteral("diff"), QStringLiteral("--cached"),
                   QStringLiteral("--name-only")},
                  &staged));
  QVERIFY(!staged.contains(QStringLiteral("note.txt")));

  auto* ignore_input =
      rail.findChild<QLineEdit*>(QStringLiteral("rightRailGitIgnoreInput"));
  auto* ignore_add =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitIgnoreAdd"));
  QVERIFY(ignore_input != nullptr);
  QVERIFY(ignore_add != nullptr);
  ignore_input->setText(QStringLiteral("note.txt"));
  ignore_add->click();
  QTRY_VERIFY(gitignore_contains(QStringLiteral("note.txt")));
  QTRY_VERIFY(!has_git_path(QStringLiteral("note.txt")));

  ignore_input->setText(QStringLiteral("logs/"));
  ignore_add->click();
  QTRY_VERIFY(gitignore_contains(QStringLiteral("logs/")));
  QTRY_VERIFY(!has_git_path(QStringLiteral("logs/app.log")));

  ignore_input->setText(QStringLiteral("*.tmp"));
  ignore_add->click();
  QTRY_VERIFY(gitignore_contains(QStringLiteral("*.tmp")));
  QTRY_VERIFY(!has_git_path(QStringLiteral("scratch.tmp")));

  QPushButton* remove_note = ignore_remove(QStringLiteral("note.txt"));
  QTRY_VERIFY(remove_note != nullptr);
  remove_note->click();
  QTRY_VERIFY(!gitignore_contains(QStringLiteral("note.txt")));
  QTRY_VERIFY(has_git_path(QStringLiteral("note.txt")));

  QPushButton* stage_commit = git_button(QStringLiteral("rightRailGitStage"),
                                         QStringLiteral("commit-me.txt"));
  QTRY_VERIFY(stage_commit != nullptr);
  stage_commit->click();
  QTRY_VERIFY(git_button(QStringLiteral("rightRailGitUnstage"),
                         QStringLiteral("commit-me.txt")) != nullptr);
  auto* message =
      rail.findChild<QPlainTextEdit*>(QStringLiteral("rightRailGitMessage"));
  auto* message_status =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitMessageStatus"));
  auto* commit =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitCommit"));
  QVERIFY(message != nullptr);
  QVERIFY(message_status != nullptr);
  QVERIFY(commit != nullptr);
  message->setPlainText(QStringLiteral("add only the staged file"));
  commit->click();
  QTRY_VERIFY(message->toPlainText().isEmpty());
  QTRY_COMPARE(message_status->text(), QStringLiteral("Committed."));
  QString committed;
  QVERIFY(run_git({QStringLiteral("show"), QStringLiteral("--pretty=format:"),
                   QStringLiteral("--name-only"), QStringLiteral("HEAD")},
                  &committed));
  QVERIFY(committed.contains(QStringLiteral("commit-me.txt")));
  QVERIFY(!committed.contains(QStringLiteral("tracked.txt")));
  QTRY_VERIFY(has_git_path(QStringLiteral("tracked.txt")));
  QTRY_VERIFY(!has_git_path(QStringLiteral("commit-me.txt")));
}

void PreferencesTest::cacheKeyDigestRetainsNothing() {
  // A fresh QCryptographicHash retains ~9 KB of OpenSSL method blocks and never
  // gives them back, so hashing a cache key per write grew the app from 160 MB
  // to 2 GB in a day. Reusing one hasher per thread returns the same bytes and
  // costs nothing: keep it that way.
  const QByteArray value("ceo");
  const QByteArray sha256 =
      QCryptographicHash::hash(value, QCryptographicHash::Sha256);
  const QByteArray sha1 =
      QCryptographicHash::hash(value, QCryptographicHash::Sha1);
  QCOMPARE(hermes::ui::Digest(value, QCryptographicHash::Sha256), sha256);
  QCOMPARE(hermes::ui::Digest(value, QCryptographicHash::Sha1), sha1);
  // Switching algorithms and switching back keeps both digests correct.
  QCOMPARE(hermes::ui::Digest(value, QCryptographicHash::Sha256), sha256);
#if defined(__APPLE__)
  malloc_statistics_t before{};
  malloc_zone_statistics(malloc_default_zone(), &before);
  constexpr int kCalls = 2000;
  for (int i = 0; i < kCalls; ++i) {
    (void)hermes::ui::Digest(value, QCryptographicHash::Sha256);
  }
  malloc_statistics_t after{};
  malloc_zone_statistics(malloc_default_zone(), &after);
  const qint64 retained =
      qint64(after.size_in_use) - qint64(before.size_in_use);
  // The leaking version retained ~18 MB here; a megabyte of slack covers the
  // QByteArray churn of the loop itself.
  QVERIFY2(retained < 1024 * 1024,
           qPrintable(QStringLiteral("digest retained %1 bytes over %2 calls")
                          .arg(retained)
                          .arg(kCalls)));
#endif
}

QTEST_MAIN(PreferencesTest)
#include "preferences_test.moc"

void PreferencesTest::notificationPolicyMatchesDesktopAttentionRules() {
  hermes::ui::NotificationPrefs prefs;
  using hermes::ui::NotificationKind;
  using hermes::ui::ShouldDeliverNotification;

  // Completion alerts only fire for the selected session while the window is
  // in the background, so a busy gateway cannot spam per-session toasts.
  QVERIFY(!ShouldDeliverNotification(NotificationKind::kTurnDone, prefs, false,
                                     true, false));
  QVERIFY(ShouldDeliverNotification(NotificationKind::kTurnDone, prefs, true,
                                    true, false));
  QVERIFY(!ShouldDeliverNotification(NotificationKind::kTurnDone, prefs, true,
                                     false, false));

  // Blocking prompts break through for another chat even while focused.
  QVERIFY(ShouldDeliverNotification(NotificationKind::kApproval, prefs, false,
                                    false, false));
  QVERIFY(!ShouldDeliverNotification(NotificationKind::kApproval, prefs, false,
                                     true, false));
  QVERIFY(ShouldDeliverNotification(NotificationKind::kInput, prefs, true, true,
                                    false));

  // Global notifications have no session and only require backgrounding.
  QVERIFY(ShouldDeliverNotification(NotificationKind::kCredits, prefs, true,
                                    false, true));
  QVERIFY(!ShouldDeliverNotification(NotificationKind::kCredits, prefs, false,
                                     false, true));

  prefs.kinds[hermes::ui::NotificationKindIndex(NotificationKind::kApproval)] =
      false;
  QVERIFY(!ShouldDeliverNotification(NotificationKind::kApproval, prefs, false,
                                     false, false));
  prefs.enabled = false;
  prefs.kinds[hermes::ui::NotificationKindIndex(NotificationKind::kCredits)] =
      true;
  QVERIFY(!ShouldDeliverNotification(NotificationKind::kCredits, prefs, true,
                                     false, true));

  hermes::ui::NotificationThrottle throttle;
  QVERIFY(throttle.Allow(QStringLiteral("turnDone:s1"), 10000));
  QVERIFY(!throttle.Allow(QStringLiteral("turnDone:s1"), 10500));
  QVERIFY(throttle.Allow(QStringLiteral("turnDone:s2"), 10500));
  QVERIFY(throttle.Allow(QStringLiteral("turnDone:s1"), 11000));
}

void PreferencesTest::notificationPromptSummaryKeepsTheOpeningPrompt() {
  using hermes::ui::BeginTurn;
  using hermes::ui::NotificationPromptSummary;
  using hermes::ui::ProfileSnapshot;

  ProfileSnapshot snapshot;
  snapshot.selected_session_id = QStringLiteral("session-a");
  BeginTurn(&snapshot,
            QStringLiteral("  Fix the login bug\n\nand add tests  "));
  QCOMPARE(snapshot.turn_prompt_text,
           QStringLiteral("Fix the login bug\n\nand add tests"));
  // Banner text is one line even when the prompt had paragraphs.
  QCOMPARE(NotificationPromptSummary(snapshot.turn_prompt_text),
           QStringLiteral("Fix the login bug and add tests"));

  // A steer never calls BeginTurn, so appending one cannot replace the prompt
  // that opened the turn.
  hermes::ui::ChatMessage steer;
  steer.role = hermes::ui::MessageRole::kUser;
  hermes::ui::MessageBlock block;
  block.kind = hermes::ui::BlockKind::kParagraph;
  block.text = QStringLiteral("also mention the changelog");
  steer.blocks.push_back(block);
  snapshot.messages.push_back(steer);
  QCOMPARE(NotificationPromptSummary(snapshot.turn_prompt_text),
           QStringLiteral("Fix the login bug and add tests"));

  // Long prompts are cut to a single readable line, not the whole submission.
  const QString long_prompt =
      QStringLiteral("Investigate why the gateway ") + QString(200, 'x') +
      QStringLiteral(" and then summarise every finding for the team");
  const QString summary = NotificationPromptSummary(long_prompt);
  QVERIFY(summary.size() <= 140);
  QVERIFY(summary.endsWith(QChar(0x2026)));
  QVERIFY(!summary.contains(QLatin1Char('\n')));
}

void PreferencesTest::clickedNotificationFindsItsChatThenProjectThenProfile() {
  using hermes::ui::NotificationRoute;
  using hermes::ui::NotificationRouteKind;
  using hermes::ui::NotificationTarget;
  using hermes::ui::ProfileSnapshot;
  using hermes::ui::ProjectIdForSession;
  using hermes::ui::ProjectNode;
  using hermes::ui::ProjectsState;
  using hermes::ui::ResolveNotificationRoute;
  using hermes::ui::SessionSummary;

  ProfileSnapshot profile;
  profile.name = QStringLiteral("aether");
  SessionSummary live;
  live.id = QStringLiteral("session-live");
  live.title = QStringLiteral("Fix the login bug");
  SessionSummary tagged;
  tagged.id = QStringLiteral("session-tagged");
  tagged.project_id = QStringLiteral("proj-tagged");
  profile.sessions.push_back(live);
  profile.sessions.push_back(tagged);

  ProjectsState projects;
  projects.loaded = true;
  ProjectNode project;
  project.id = QStringLiteral("proj-web");
  project.label = QStringLiteral("Web");
  project.session_ids = QStringList{QStringLiteral("session-gone"), live.id};
  // The synthetic Home bucket lists unclaimed chats; it is a view, not a
  // workspace a click should land in.
  ProjectNode home;
  home.id = QStringLiteral("home");
  home.is_no_project = true;
  home.session_ids = QStringList{QStringLiteral("session-unclaimed")};
  projects.tree.push_back(project);
  projects.tree.push_back(home);

  // The chat still exists: the click reopens it, whatever the banner captured.
  NotificationTarget target;
  target.profile = profile.name;
  target.session_id = live.id;
  NotificationRoute route =
      ResolveNotificationRoute(target, &profile, &projects);
  QCOMPARE(route.kind, NotificationRouteKind::kSession);
  QCOMPARE(route.profile, profile.name);
  QCOMPARE(route.session_id, live.id);

  // Chat deleted, nothing captured at delivery: the tree's own membership is
  // still enough to land on the project that held it.
  NotificationTarget deleted;
  deleted.profile = profile.name;
  deleted.session_id = QStringLiteral("session-gone");
  route = ResolveNotificationRoute(deleted, &profile, &projects);
  QCOMPARE(route.kind, NotificationRouteKind::kProject);
  QCOMPARE(route.project_id, project.id);

  // Chat deleted while the tree was still loading: the captured project is
  // trusted, because nothing live can confirm it yet.
  deleted.project_id = project.id;
  ProjectsState loading;
  loading.loaded = false;
  route = ResolveNotificationRoute(deleted, &profile, &loading);
  QCOMPARE(route.kind, NotificationRouteKind::kProject);
  QCOMPARE(route.project_id, project.id);

  // A captured project the live tree contradicts loses to the tree.
  deleted.project_id = QStringLiteral("proj-deleted");
  route = ResolveNotificationRoute(deleted, &profile, &projects);
  QCOMPARE(route.kind, NotificationRouteKind::kProject);
  QCOMPARE(route.project_id, project.id);

  // Both the chat and its project are gone: fall back to the profile rather
  // than opening an empty project.
  NotificationTarget vanished;
  vanished.profile = profile.name;
  vanished.session_id = QStringLiteral("session-nowhere");
  vanished.project_id = QStringLiteral("proj-deleted");
  route = ResolveNotificationRoute(vanished, &profile, &projects);
  QCOMPARE(route.kind, NotificationRouteKind::kProfile);
  QCOMPARE(route.profile, profile.name);
  QVERIFY(route.project_id.isEmpty());

  // A chat that only Home claims has no project to show either.
  NotificationTarget unclaimed;
  unclaimed.profile = profile.name;
  unclaimed.session_id = QStringLiteral("session-unclaimed");
  route = ResolveNotificationRoute(unclaimed, &profile, &projects);
  QCOMPARE(route.kind, NotificationRouteKind::kProfile);

  // A profile that is no longer served, and an empty target, both no-op.
  NotificationTarget orphan;
  orphan.profile = QStringLiteral("retired");
  orphan.session_id = live.id;
  QCOMPARE(ResolveNotificationRoute(orphan, nullptr, nullptr).kind,
           NotificationRouteKind::kIgnore);
  QCOMPARE(
      ResolveNotificationRoute(NotificationTarget(), &profile, &projects).kind,
      NotificationRouteKind::kIgnore);

  // What a banner captures at delivery: the tree's membership first, then the
  // session row's own tag (a local `session.create` names its project before
  // `projects.tree` has claimed the chat).
  QCOMPARE(ProjectIdForSession(profile, &projects, live.id), project.id);
  QCOMPARE(ProjectIdForSession(profile, &projects, tagged.id),
           QStringLiteral("proj-tagged"));
  QVERIFY(ProjectIdForSession(profile, &projects, QString()).isEmpty());
}

void PreferencesTest::turnOutcomeSeparatesSyncErrorsFromTurnFailures() {
  using hermes::ui::ApplyProfileError;
  using hermes::ui::BeginTurn;
  using hermes::ui::CompleteTurn;
  using hermes::ui::ProfileSnapshot;

  ProfileSnapshot snapshot;
  snapshot.selected_session_id = QStringLiteral("session-a");
  BeginTurn(&snapshot);
  QVERIFY(snapshot.running);
  QCOMPARE(snapshot.running_session_id, snapshot.selected_session_id);

  // A control-socket timeout during a background refresh used to clear
  // `running`, which made the shell announce the still-live turn as failed.
  ApplyProfileError(&snapshot,
                    QStringLiteral("gateway control socket returned no reply"),
                    false);
  QVERIFY(snapshot.running);
  QCOMPARE(snapshot.running_session_id, snapshot.selected_session_id);
  QVERIFY(!snapshot.turn_failed);
  QVERIFY(snapshot.turn_error_text.isEmpty());
  QCOMPARE(snapshot.error_text,
           QStringLiteral("gateway control socket returned no reply"));

  CompleteTurn(&snapshot, QString());
  QVERIFY(!snapshot.running);
  QVERIFY(!snapshot.turn_failed);
  QVERIFY(snapshot.error_text.isEmpty());
  QCOMPARE(snapshot.status_text, QStringLiteral("ready"));

  // Fatal prompt submission errors do end the optimistic turn.
  BeginTurn(&snapshot);
  ApplyProfileError(&snapshot, QStringLiteral("Could not submit the prompt"),
                    true);
  QVERIFY(!snapshot.running);
  QVERIFY(snapshot.turn_failed);
  QCOMPARE(snapshot.turn_error_text,
           QStringLiteral("Could not submit the prompt"));

  // A fatal-looking error while idle is only a status error, not a turn.
  ProfileSnapshot idle;
  ApplyProfileError(&idle, QStringLiteral("Gateway created no session id"),
                    true);
  QVERIFY(!idle.running);
  QVERIFY(!idle.turn_failed);
  QCOMPARE(idle.error_text, QStringLiteral("Gateway created no session id"));

  // A fatal stream error closes the streaming bubble so the completion
  // transition is visible even when no `message.complete` follows.
  ProfileSnapshot streaming;
  streaming.selected_session_id = QStringLiteral("session-b");
  hermes::ui::ChatMessage message;
  message.role = hermes::ui::MessageRole::kAssistant;
  message.streaming = true;
  streaming.messages.push_back(message);
  ApplyProfileError(&streaming, QStringLiteral("stream lost"), true);
  QVERIFY(!streaming.messages.back().streaming);
  QVERIFY(streaming.turn_failed);
  QCOMPARE(streaming.turn_error_text, QStringLiteral("stream lost"));
}

void PreferencesTest::cancelledTurnTailIsDiscarded() {
  using hermes::ui::DropCancelledTurnFrame;
  using hermes::ui::IsLiveTurnEvent;

  QVERIFY(IsLiveTurnEvent(QStringLiteral("message.start")));
  QVERIFY(IsLiveTurnEvent(QStringLiteral("message.delta")));
  QVERIFY(IsLiveTurnEvent(QStringLiteral("tool.result")));
  QVERIFY(!IsLiveTurnEvent(QStringLiteral("message.complete")));
  QVERIFY(!IsLiveTurnEvent(QStringLiteral("session.info")));

  // Nothing is dropped before a stop settles.
  QVERIFY(!DropCancelledTurnFrame(false, 7, true, 7));
  // Tail frames of the cancelled claim are dropped, with or without the stamp
  // the gateway usually attaches.
  QVERIFY(DropCancelledTurnFrame(true, 7, true, 7));
  QVERIFY(DropCancelledTurnFrame(true, 7, false, 0));
  // A frame naming a newer claim is real work again: the gateway started the
  // prompt the user sent after the stop.
  QVERIFY(!DropCancelledTurnFrame(true, 7, true, 8));
}

void PreferencesTest::settledStopOwnsTheStatus() {
  using hermes::ui::ApplyRunningSnapshot;
  using hermes::ui::BeginTurn;
  using hermes::ui::ProfileSnapshot;

  // A stop that settled locally (no gateway settlement) leaves the chat idle.
  ProfileSnapshot snapshot;
  snapshot.selected_session_id = QStringLiteral("session-a");
  BeginTurn(&snapshot, QStringLiteral("count the files"));
  snapshot.running = false;
  snapshot.running_session_id.clear();
  snapshot.status_text = QStringLiteral("stopped");

  // The `session.info running:false` the interrupt provokes arrives after the
  // settle; it must not launder "stopped" back into "ready".
  ApplyRunningSnapshot(&snapshot, false);
  QVERIFY(!snapshot.running);
  QCOMPARE(snapshot.status_text, QStringLiteral("stopped"));

  // The next turn takes the chat back to "working".
  ApplyRunningSnapshot(&snapshot, true);
  QVERIFY(snapshot.running);
  QCOMPARE(snapshot.status_text, QStringLiteral("working"));
}

void PreferencesTest::startedAdmissionOwnsRunStatus() {
  using hermes::ui::ApplyRunningSnapshot;
  using hermes::ui::BeginTurn;
  using hermes::ui::HasStartedPendingAdmission;
  using hermes::ui::PendingAdmission;
  using hermes::ui::ProfileSnapshot;

  ProfileSnapshot snapshot;
  snapshot.selected_session_id = QStringLiteral("session-a");
  BeginTurn(&snapshot, QStringLiteral("learn a skill"));

  PendingAdmission started;
  started.admission_id = QStringLiteral("admission-a");
  started.status = QStringLiteral("started");
  snapshot.pending_admissions.push_back(started);

  // A between-phase `session.info running:false` is a projection, not a
  // settlement. The started admission keeps the turn (and "working") alive.
  ApplyRunningSnapshot(&snapshot, false);
  QVERIFY(snapshot.running);
  QCOMPARE(snapshot.running_session_id, snapshot.selected_session_id);
  QCOMPARE(snapshot.status_text, QStringLiteral("working"));
  QVERIFY(HasStartedPendingAdmission(snapshot));
  QVERIFY(HasStartedPendingAdmission(snapshot, QStringLiteral("admission-a")));
  QVERIFY(!HasStartedPendingAdmission(snapshot, QStringLiteral("admission-b")));

  // The followup phase restores "working" even after a prior "ready".
  snapshot.status_text = QStringLiteral("ready");
  ApplyRunningSnapshot(&snapshot, true);
  QVERIFY(snapshot.running);
  QCOMPARE(snapshot.status_text, QStringLiteral("working"));

  // Once the admission is settled (removed from pending), the same false
  // projection is allowed to finish the turn.
  snapshot.pending_admissions.clear();
  ApplyRunningSnapshot(&snapshot, false);
  QVERIFY(!snapshot.running);
  QVERIFY(snapshot.running_session_id.isEmpty());
  QCOMPARE(snapshot.status_text, QStringLiteral("ready"));
}

void PreferencesTest::completionTransitionFollowsItsSession() {
  using hermes::ui::RunningClaimMatchesSelectedSession;

  // Switching from a running chat to an idle one clears the profile-level
  // running projection, but that is navigation, not completion.
  QVERIFY(!RunningClaimMatchesSelectedSession(QStringLiteral("session-a"),
                                              QStringLiteral("session-b")));
  QVERIFY(RunningClaimMatchesSelectedSession(QStringLiteral("session-a"),
                                             QStringLiteral("session-a")));
  // Missing ids are handled by the selected-session stream itself.
  QVERIFY(RunningClaimMatchesSelectedSession(QString(), QStringLiteral("a")));
  QVERIFY(RunningClaimMatchesSelectedSession(QStringLiteral("a"), QString()));
}

void PreferencesTest::runningSessionIdsIncludeBackgroundTurns() {
  hermes::ui::ProfileSnapshot snapshot;
  snapshot.selected_session_id = QStringLiteral("session-b");
  snapshot.running = true;
  snapshot.running_session_id = QStringLiteral("session-b");
  QHash<QString, bool> background;
  background.insert(QStringLiteral("session-a"), true);
  background.insert(QStringLiteral("session-c"), false);
  QCOMPARE(
      hermes::ui::RunningSessionIds(snapshot, background),
      (QStringList{QStringLiteral("session-b"), QStringLiteral("session-a")}));

  // The selected chat's turn runs while the user looks at another chat: the
  // claim names the working session, not the selected one.
  snapshot.selected_session_id = QStringLiteral("session-b");
  snapshot.running_session_id = QStringLiteral("session-a");
  QCOMPARE(hermes::ui::RunningSessionIds(snapshot, {}),
           QStringList{QStringLiteral("session-a")});

  // A late `session.info running:false` must not hide a still-streaming
  // selected chat.
  snapshot.running = false;
  snapshot.running_session_id.clear();
  snapshot.messages.push_back(hermes::ui::ChatMessage{});
  snapshot.messages.back().streaming = true;
  QCOMPARE(
      hermes::ui::RunningSessionIds(snapshot, background),
      (QStringList{QStringLiteral("session-b"), QStringLiteral("session-a")}));

  // Only background chats producing: just those, never the idle selection.
  snapshot.messages.clear();
  QCOMPARE(hermes::ui::RunningSessionIds(snapshot, background),
           QStringList{QStringLiteral("session-a")});
}

void PreferencesTest::backgroundTurnCompletionQueuesOneNoticePerTurn() {
  using hermes::ui::CompleteBackgroundTurn;
  using hermes::ui::CompletionNoticeIsCurrent;
  using hermes::ui::ProfileSnapshot;

  ProfileSnapshot snapshot;
  snapshot.selected_session_id = QStringLiteral("session-b");
  snapshot.running = true;
  snapshot.running_session_id = QStringLiteral("session-a");

  // The user switched away while session-a was still generating. Its
  // completion must clear the profile claim and queue a notice even though its
  // transcript is not on screen.
  CompleteBackgroundTurn(&snapshot, QStringLiteral("session-a"),
                         QStringLiteral("  Fix the login bug  "), QString(),
                         4200);
  QVERIFY(!snapshot.running);
  QVERIFY(snapshot.running_session_id.isEmpty());
  QCOMPARE(snapshot.turn_completions.size(), std::size_t{1});
  const hermes::ui::TurnCompletionNotice& first =
      snapshot.turn_completions.back();
  QCOMPARE(first.serial, quint64{1});
  QCOMPARE(first.session_id, QStringLiteral("session-a"));
  QCOMPARE(first.prompt, QStringLiteral("Fix the login bug"));
  QCOMPARE(first.elapsed_ms, qint64{4200});
  QVERIFY(!first.failed);
  QVERIFY(first.error.isEmpty());
  QVERIFY(first.created_ms > 0);

  // If another chat has since started its own turn, finishing the background
  // one must not steal the running claim. It still queues its own notice.
  snapshot.running = true;
  snapshot.running_session_id = QStringLiteral("session-b");
  CompleteBackgroundTurn(&snapshot, QStringLiteral("session-a"),
                         QStringLiteral("background retry"),
                         QStringLiteral("provider timeout"), 900);
  QVERIFY(snapshot.running);
  QCOMPARE(snapshot.running_session_id, QStringLiteral("session-b"));
  QCOMPARE(snapshot.turn_completions.size(), std::size_t{2});
  const hermes::ui::TurnCompletionNotice& second =
      snapshot.turn_completions.back();
  QCOMPARE(second.serial, quint64{2});
  QCOMPARE(second.session_id, QStringLiteral("session-a"));
  QCOMPARE(second.prompt, QStringLiteral("background retry"));
  QCOMPARE(second.elapsed_ms, qint64{900});
  QVERIFY(second.failed);
  QCOMPARE(second.error, QStringLiteral("provider timeout"));

  // A completion for a turn that began before this UI attached has no prompt
  // and no start stamp. It still settles the claim, but it must not create a
  // phantom "finished in 0.0s" notification.
  snapshot.running = true;
  snapshot.running_session_id = QStringLiteral("session-a");
  const std::size_t before = snapshot.turn_completions.size();
  CompleteBackgroundTurn(&snapshot, QStringLiteral("session-a"), QString(),
                         QString(), 0, false);
  QVERIFY(!snapshot.running);
  QVERIFY(snapshot.running_session_id.isEmpty());
  QCOMPARE(snapshot.turn_completions.size(), before);

  // A notice for the chat that is already running a replacement turn is stale
  // by the time the shell drains it, even when its age is still fresh.
  snapshot.running = true;
  snapshot.running_session_id = QStringLiteral("session-a");
  QVERIFY(!CompletionNoticeIsCurrent(snapshot, second, 0));
  snapshot.running_session_id = QStringLiteral("session-b");
  QVERIFY(CompletionNoticeIsCurrent(snapshot, second, second.created_ms));
  // A notice held behind a modal or an event-loop stall is no longer news.
  QVERIFY(
      !CompletionNoticeIsCurrent(snapshot, second, second.created_ms + 10001));
}

void PreferencesTest::rightRailMultipleProjectGitPanes() {
  if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()) {
    QSKIP("git is not installed");
  }
  QTemporaryDir first;
  QTemporaryDir second;
  QVERIFY(first.isValid());
  QVERIFY(second.isValid());
  const auto write_file = [](const QString& root, const QString& name,
                             const QString& contents) {
    QFile file(QDir(root).filePath(name));
    if (!file.open(QIODevice::WriteOnly)) {
      return false;
    }
    return file.write(contents.toUtf8()) >= 0;
  };
  const auto run_git = [](const QString& root, const QStringList& arguments) {
    QProcess process;
    process.setWorkingDirectory(root);
    process.start(QStringLiteral("git"), arguments);
    if (!process.waitForFinished(5000) || process.exitCode() != 0) {
      qWarning() << process.readAllStandardError();
      return false;
    }
    return true;
  };
  const auto init_repo = [&](const QString& root, const QString& file) {
    if (!write_file(root, file, QStringLiteral("initial content"))) {
      return false;
    }
    return run_git(root, {QStringLiteral("init")}) &&
           run_git(root,
                   {QStringLiteral("config"), QStringLiteral("user.email"),
                    QStringLiteral("test@example.com")}) &&
           run_git(root, {QStringLiteral("config"), QStringLiteral("user.name"),
                          QStringLiteral("Hermes Test")}) &&
           run_git(root, {QStringLiteral("add"), file}) &&
           run_git(root, {QStringLiteral("commit"), QStringLiteral("-m"),
                          QStringLiteral("initial")});
  };
  QVERIFY(init_repo(first.path(), QStringLiteral("first.txt")));
  QVERIFY(init_repo(second.path(), QStringLiteral("second-root.txt")));

  std::vector<hermes::ui::ProjectRepoInfo> repositories;
  repositories.push_back(
      {QStringLiteral("repo-one"), QStringLiteral("One"), first.path()});
  repositories.push_back(
      {QStringLiteral("repo-two"), QStringLiteral("Two"), second.path()});

  hermes::ui::RightRail rail(hermes::ui::Theme::Light());
  rail.resize(360, 900);
  rail.show();
  rail.SetProjectContext(QStringLiteral("multi"), QStringLiteral("Multi"),
                         first.path(), repositories);

  auto* first_branch =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitBranch"));
  auto* second_branch =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitBranch_1"));
  auto* first_summary =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitSummary"));
  auto* second_summary =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitSummary_1"));
  auto* first_message =
      rail.findChild<QPlainTextEdit*>(QStringLiteral("rightRailGitMessage"));
  auto* second_message =
      rail.findChild<QPlainTextEdit*>(QStringLiteral("rightRailGitMessage_1"));
  auto* first_message_status =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitMessageStatus"));
  auto* second_message_status =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitMessageStatus_1"));
  auto* first_refresh =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitRefresh"));
  auto* second_refresh =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitRefresh_1"));
  auto* first_commit =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitCommit"));
  auto* second_generate =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitGenerate_1"));
  auto* first_root =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitRepoRoot"));
  auto* second_root =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitRepoRoot_1"));
  auto* first_name =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitRepoName"));
  auto* second_name =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitRepoName_1"));
  QVERIFY(first_branch != nullptr);
  QVERIFY(second_branch != nullptr);
  QVERIFY(first_summary != nullptr);
  QVERIFY(second_summary != nullptr);
  QVERIFY(first_message != nullptr);
  QVERIFY(second_message != nullptr);
  QVERIFY(first_message_status != nullptr);
  QVERIFY(second_message_status != nullptr);
  QVERIFY(first_refresh != nullptr);
  QVERIFY(second_refresh != nullptr);
  QVERIFY(first_commit != nullptr);
  QVERIFY(second_generate != nullptr);
  QVERIFY(first_root != nullptr);
  QVERIFY(second_root != nullptr);
  QVERIFY(first_name != nullptr);
  QVERIFY(second_name != nullptr);
  QCOMPARE(first_name->text(), QStringLiteral("One"));
  QCOMPARE(second_name->text(), QStringLiteral("Two"));
  QVERIFY(first_root->text().contains(first.path()));
  QVERIFY(second_root->text().contains(second.path()));
  QVERIFY(rail.findChild<QWidget*>(QStringLiteral("rightRailGitRepo_0")) !=
          nullptr);
  QVERIFY(rail.findChild<QWidget*>(QStringLiteral("rightRailGitRepo_1")) !=
          nullptr);

  QTRY_VERIFY(!first_branch->text().isEmpty() &&
              first_branch->text() != QStringLiteral("Checking branch…"));
  QTRY_VERIFY(!second_branch->text().isEmpty() &&
              second_branch->text() != QStringLiteral("Checking branch…"));
  QCOMPARE(first_message_status->text(), QString());
  QCOMPARE(second_message_status->text(), QString());
  const auto repo_has_path = [&rail](const QString& card_name,
                                     const QString& path) {
    auto* card = rail.findChild<QWidget*>(card_name);
    if (card == nullptr) {
      return false;
    }
    for (QPushButton* button : card->findChildren<QPushButton*>()) {
      if (button->property("gitChangePath").toBool() &&
          button->text().contains(path)) {
        return true;
      }
    }
    return false;
  };

  QVERIFY(write_file(first.path(), QStringLiteral("first-change.txt"),
                     QStringLiteral("first change")));
  first_refresh->click();
  QTRY_VERIFY(repo_has_path(QStringLiteral("rightRailGitRepo_0"),
                            QStringLiteral("first-change.txt")));
  QVERIFY(!repo_has_path(QStringLiteral("rightRailGitRepo_1"),
                         QStringLiteral("first-change.txt")));
  auto* first_stage_all =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitStageAll"));
  QVERIFY(first_stage_all != nullptr);
  first_stage_all->click();
  QTRY_VERIFY(first_commit->isEnabled());
  first_message->setPlainText(QStringLiteral("commit first repo"));
  first_commit->click();
  QTRY_VERIFY(first_message->toPlainText().isEmpty());
  QTRY_COMPARE(first_message_status->text(), QStringLiteral("Committed."));
  QCOMPARE(second_message->toPlainText(), QString());
  QCOMPARE(second_message_status->text(), QString());

  QString generated_diff;
  rail.on_generate_commit_message =
      [&generated_diff](
          const QString& diff, const QString&, const QString&,
          std::function<void(const QString&, const QString&)> done) {
        generated_diff = diff;
        done(QStringLiteral("feat: commit the second repo"), QString());
      };
  QVERIFY(write_file(second.path(), QStringLiteral("repo-two.txt"),
                     QStringLiteral("second repo change")));
  second_refresh->click();
  QTRY_VERIFY(repo_has_path(QStringLiteral("rightRailGitRepo_1"),
                            QStringLiteral("repo-two.txt")));
  QTRY_VERIFY(second_generate->isEnabled());
  second_generate->click();
  QTRY_VERIFY(generated_diff.contains(QStringLiteral("repo-two.txt")));
  QTRY_COMPARE(second_message->toPlainText(),
               QStringLiteral("feat: commit the second repo"));
  QCOMPARE(second_message_status->text(),
           QStringLiteral("Generated · review and commit."));
  QCOMPARE(first_message->toPlainText(), QString());
}

void PreferencesTest::rightRailCollapsesRepositoriesAndBadgesChanges() {
  if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()) {
    QSKIP("git is not installed");
  }
  QTemporaryDir first;
  QTemporaryDir second;
  QVERIFY(first.isValid());
  QVERIFY(second.isValid());
  const auto write_file = [](const QString& root, const QString& name,
                             const QString& contents) {
    QFile file(QDir(root).filePath(name));
    if (!file.open(QIODevice::WriteOnly)) {
      return false;
    }
    return file.write(contents.toUtf8()) >= 0;
  };
  const auto run_git = [](const QString& root, const QStringList& arguments) {
    QProcess process;
    process.setWorkingDirectory(root);
    process.start(QStringLiteral("git"), arguments);
    if (!process.waitForFinished(5000) || process.exitCode() != 0) {
      qWarning() << process.readAllStandardError();
      return false;
    }
    return true;
  };
  const auto init_repo = [&](const QString& root, const QString& file) {
    if (!write_file(root, file, QStringLiteral("initial content"))) {
      return false;
    }
    return run_git(root, {QStringLiteral("init")}) &&
           run_git(root,
                   {QStringLiteral("config"), QStringLiteral("user.email"),
                    QStringLiteral("test@example.com")}) &&
           run_git(root, {QStringLiteral("config"), QStringLiteral("user.name"),
                          QStringLiteral("Hermes Test")}) &&
           run_git(root, {QStringLiteral("add"), file}) &&
           run_git(root, {QStringLiteral("commit"), QStringLiteral("-m"),
                          QStringLiteral("initial")});
  };
  QVERIFY(init_repo(first.path(), QStringLiteral("first.txt")));
  QVERIFY(init_repo(second.path(), QStringLiteral("second.txt")));

  std::vector<hermes::ui::ProjectRepoInfo> repositories;
  repositories.push_back(
      {QStringLiteral("repo-one"), QStringLiteral("One"), first.path()});
  repositories.push_back(
      {QStringLiteral("repo-two"), QStringLiteral("Two"), second.path()});

  hermes::ui::RightRail rail(hermes::ui::Theme::Light());
  rail.resize(360, 900);
  rail.show();
  rail.SetProjectContext(QStringLiteral("multi"), QStringLiteral("Multi"),
                         first.path(), repositories);
  QVERIFY(ExpandRailSection(rail, QStringLiteral("git")));

  auto* first_header =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitRepoHeader"));
  auto* second_header =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitRepoHeader_1"));
  auto* first_body =
      rail.findChild<QWidget*>(QStringLiteral("rightRailGitRepoBody"));
  auto* second_body =
      rail.findChild<QWidget*>(QStringLiteral("rightRailGitRepoBody_1"));
  auto* first_badge =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitRepoBadge"));
  auto* second_badge =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitRepoBadge_1"));
  auto* first_summary =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitSummary"));
  auto* second_summary =
      rail.findChild<QLabel*>(QStringLiteral("rightRailGitSummary_1"));
  auto* first_refresh =
      rail.findChild<QPushButton*>(QStringLiteral("rightRailGitRefresh"));
  QVERIFY(first_header != nullptr);
  QVERIFY(second_header != nullptr);
  QVERIFY(first_body != nullptr);
  QVERIFY(second_body != nullptr);
  QVERIFY(first_badge != nullptr);
  QVERIFY(second_badge != nullptr);
  QVERIFY(first_summary != nullptr);
  QVERIFY(second_summary != nullptr);
  QVERIFY(first_refresh != nullptr);
  QTRY_VERIFY(first_body->isVisible());
  QTRY_VERIFY(second_body->isVisible());
  QVERIFY(first_header->property("expanded").toBool());
  QVERIFY(second_header->property("expanded").toBool());
  QTRY_COMPARE(first_summary->text(), QStringLiteral("Working tree clean"));
  QTRY_COMPARE(second_summary->text(), QStringLiteral("Working tree clean"));
  QVERIFY(!first_badge->isVisible());
  QVERIFY(!second_badge->isVisible());

  QVERIFY(write_file(first.path(), QStringLiteral("dirty.txt"),
                     QStringLiteral("dirty")));
  first_refresh->click();
  QTRY_VERIFY(first_badge->isVisible());
  QCOMPARE(first_badge->text(), QStringLiteral("\u25cf 1"));
  QVERIFY(!second_badge->isVisible());

  first_header->click();
  QTRY_VERIFY(!first_body->isVisible());
  QVERIFY(!first_header->property("expanded").toBool());
  QVERIFY(first_badge->isVisible());
  first_header->click();
  QTRY_VERIFY(first_body->isVisible());
  QVERIFY(first_header->property("expanded").toBool());

  second_header->click();
  QTRY_VERIFY(!second_body->isVisible());
  QVERIFY(!second_header->property("expanded").toBool());
  QVERIFY(first_body->isVisible());
}
