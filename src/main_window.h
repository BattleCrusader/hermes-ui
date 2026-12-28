// Copyright 2026 The Hermes Qt Spike Authors.

#ifndef HERMES_UI_MAIN_WINDOW_H_
#define HERMES_UI_MAIN_WINDOW_H_

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "src/appearance_prefs.h"
#include "src/background_task.h"
#include "src/model.h"
#include "src/notification_nav.h"
#include "src/notification_prefs.h"
#include "src/projects.h"
#include "src/supervisor.h"
#include "src/theme.h"

class QLabel;
class QLineEdit;
class QShortcut;
class QSplitter;
#ifdef HERMES_HAS_MULTIMEDIA
class QAudioOutput;
class QMediaPlayer;
class QSoundEffect;
#endif
class QTemporaryFile;
class QTimer;

namespace hermes::ui {

class ChatView;
class CommandPalette;
class Composer;
class DetachedChatWindow;
class NotificationService;
class PagesView;
class PetOverlay;
class QuickEntryDialog;
class BrowserAutomationDialog;
class SessionSearchBar;
class RightRail;
class SettingsView;
class Sidebar;
class StatusBar;
class TitleBar;

// Top-level shell: title bar, sidebar, transcript, composer and status bar.
// Profile switching only rebinds the transcript to another warm snapshot.
class MainWindow : public QWidget {
  Q_OBJECT

 public:
  explicit MainWindow(ThemeMode mode, bool enable_streaming = true,
                      QWidget* parent = nullptr);
  ~MainWindow() override;

  void SetThemeMode(ThemeMode mode);
  void SetThemePreset(const QString& preset_id);
  void ActivateProfile(int index);
  void ActivateProfileByName(const QString& name);
  void SubmitText(const QString& text);
  // Composer slash commands. Returns true when the command was handled
  // locally; unknown commands fall through to the agent as plain prompts.
  bool RunSlashCommand(const QString& text);
  void ApplySlashPrefill(const QString& profile, const QString& session_id,
                         const QString& text, const QString& notice);
  void ShowSlashHelp();
  void CycleSession(int delta);
  void RegisterShortcut(const QString& action, const QKeySequence& sequence,
                        const std::function<void()>& handler);
  void NewSession();
  QString NewSessionCwd() const;
  void SetAutoApprove(bool auto_approve);
  void SetAutoClarify(const QString& answer);
  void ShowCommandPalette();
  void ShowPreferences();
  void ShowSettings();
  void ShowSettingsPage(const QString& page);
  void ShowWorkspacePage(const QString& page);
  void ShowQuickEntry();
  void ShowDetachedChat();
  void ShowBrowserAutomation();
  void RequestHandoff(const QString& platform);
  void TogglePetOverlay();
  void ShowFindBar();
  void HideFindBar();
  void Dictate();
  void ToggleLiveVoice();
  void SubmitQuickEntry(const QString& text);
  void ShowAddProfile();
  void HandleSessionAction(const QString& session_id, const QString& action);
  // Probe hook: pin a session through the same worker path the row menu uses.
  void PinSessionForProbe(const QString& session_id);
  void AttachFileForProbe(const QString& local_path);
  void SelectSessionForProbe(const QString& session_id);
  // Probe hook: hand the shell the payload an OS banner would carry, so the
  // click path can be exercised without a mouse and a real notification.
  void OpenNotificationTargetForProbe(const QString& target);
  void ShowDemoTranscript();
  void SetComposerTextForProbe(const QString& text);
  void RunSlashForProbe(const QString& command);
  void SteerForProbe(const QString& text);
  void RunSteerProbe();
  void PurgeProbeSessions();
  void SetDemoRunningForProbe(bool running);
  void DemoCompleteForProbe();
  void PressKeyForProbe(const QString& sequence);
  void ClickForProbe(const QString& target_name);
  void SetFontScale(double scale);
  void ApplyKeybinds(const QHash<QString, QString>& overrides);
  // "action<TAB>sequence" per registered window shortcut, for --key-audit.
  QStringList ShortcutAudit() const;

  // Runs `iterations` synchronous profile switches and prints the measured
  // model+paint distribution. Used by --bench.
  void BenchSwitch(int iterations);

  QString ActiveProfileLabel() const;

 protected:
  void closeEvent(QCloseEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;

 private:
  void BuildUi();
  void ApplyTheme();
  void ApplyAppearancePreferences();
  void Refresh();
  void RefreshProfileRoster();
  void UpdateSidebarChips();
  void UpdateStatus();
  void CheckProfileCompletions();
  // A clicked OS notification: reopen its chat, else the project that held it,
  // else the profile it ran under.
  void OpenNotificationTarget(const NotificationTarget& target);
  // Project to remember on a completion/approval banner so a click can still
  // find the workspace after the chat itself is gone.
  QString NotificationProjectId(const ProfileSnapshot& snapshot,
                                const QString& session_id) const;
  int ProfileIndexOfName(const QString& name) const;
  void ShowQueuedPromptsDialog();
  void RecordSteeredPrompt(const QString& text);
  // Gateway-owned pending admissions are the queue; legacy local entries only
  // survive for gateways without prompt.cancel. Started rows are no longer
  // queue items and are hidden, matching the desktop queue panel.
  int PendingQueueCount(const ProfileSnapshot& snapshot) const;
  void SyncComposerQueueBadge(int override_count = -1);
  void StopActiveSession();
  void QueuePromptText(const QString& text);
  // Start a gateway side agent (`prompt.background` / `prompt.btw`). The ACK
  // carries a task id; the answer arrives later as a completion event.
  void StartBackgroundPrompt(const QString& text, const QString& verb,
                             Supervisor::SteerCallback done = {});
  void RefreshProjects(bool force = false);
  void LoadProjectCacheForProfile(const QString& profile);
  void ScheduleProjectCacheSave();
  void PersistProjectCacheNow();
  void ApplyProjectState();
  // A copy of the project rows with sessions re-homed to the most specific
  // declared folder. The gateway tree resolves duplicate parent/child folder
  // declarations by scan order; the sidebar must follow the chat's cwd.
  std::vector<ProjectNode> SidebarProjectRows() const;
  void RefreshSidebarProjectRows();
  void SyncArtifactsRoot();
  void SyncRightRailProject();
  // Sidebar/right-rail panes are splitter children. Collapse flips a pinned
  // rail width; expansion restores the last user width from native prefs.
  void SetSidebarCollapsed(bool collapsed);
  void SetRightRailEnabled(bool visible);
  // Follow a link clicked in the transcript: a `MEDIA:` delivery link opens the
  // file it names with the system default app; everything else goes to the
  // default browser/mail client.
  void OpenTranscriptUrl(const QString& url);
  void ApplyPaneLayout(bool restore_widths);
  void PersistPaneLayout();
  void OnPaneSplitterMoved();
  void SetProjectScope(const QString& project_id, bool ensure_session = true);
  void EnsureSessionForProjectScope();
  void MoveSessionToProject(const QString& session_id,
                            const QString& project_id);
  void SetProjectOrderIds(const QStringList& order_ids);
  void HandleProjectAction(const QString& project_id, const QString& action);
  void ShowProjectAppearance(const QString& project_id);
  void DismissAutoProject(const QString& project_id);
  void RestoreHiddenProjects();
  void CreateProject(const QString& initial_name = QString(),
                     const QStringList& initial_folders = QStringList(),
                     const QString& adopt_from = QString());
  void EditProject(const ProjectInfo& project);
  void DeleteProject(const ProjectInfo& project);
  void SetActiveProject(const QString& project_id);
  void AddProjectFolder(const ProjectInfo& project);
  void RemoveProjectFolder(const ProjectInfo& project);
  void SetProjectPrimaryFolder(const ProjectInfo& project);
  const ProjectInfo* FindProject(const QString& project_id) const;
  QString ProjectPath(const QString& project_id) const;
  // Relative `@`/`/` path completion follows the active project's working
  // directory; an unscoped profile falls back to its home directory.
  QString ComposerMentionRoot() const;
  void UpdateRequest(const ProfileSnapshot& snapshot);
  void UpdateFindBar();
  void UpdateComposerHistory(const ProfileSnapshot& snapshot);
  // Crash-safe drafts are keyed by profile + session. Programmatic history
  // recall does not overwrite them, so Up-arrow keeps its own browsing state.
  void SyncComposerDraft(Composer* composer, const QString& profile,
                         const QString& session_id, const QString& prefix,
                         QString* key);
  void SyncComposerDraft(const ProfileSnapshot& snapshot);
  void SyncDetachedComposerDraft(const ProfileSnapshot& snapshot);
  // Composer input history is per session and kept in submission order, so a
  // local slash command is just as recoverable as a gateway prompt.
  QString ComposerHistoryKey(const ProfileSnapshot& snapshot) const;
  QStringList SessionComposerHistory(const ProfileSnapshot& snapshot);
  void RememberComposerInput(const QString& text);
  void LoadComposerSessionHistory();
  void SaveComposerSessionHistory();
  void BackfillComposerSessionHistory(const QString& session_key,
                                      const QStringList& entries);
  void ApplyRunIndicators(const ProfileSnapshot& snapshot);
  void ApplyVoiceState(const ProfileSnapshot& snapshot);
  void ApplyGatewayEvents(const ProfileSnapshot& snapshot);
  // Runs a blocking gateway/filesystem operation on the thread pool. The
  // captured request scope keeps profile switching from racing the worker.
  void RunPageBackground(
      std::function<BackgroundResult()> work,
      std::function<void(const QJsonObject&, const QString&)> done);

  Theme theme_;
  ThemeMode mode_ = ThemeMode::kLight;
  AppearancePreferences appearance_;
  QColor user_bubble_base_;
  QString default_ui_family_;
  QString default_mono_family_;
  Supervisor supervisor_;
  TitleBar* title_bar_ = nullptr;
  Sidebar* sidebar_ = nullptr;
  ChatView* chat_view_ = nullptr;
  CommandPalette* command_palette_ = nullptr;
  SettingsView* settings_view_ = nullptr;
  PagesView* pages_view_ = nullptr;
  Composer* composer_ = nullptr;
  QWidget* composer_host_ = nullptr;
  bool composer_history_ready_ = false;
  QString composer_history_session_;
  std::size_t composer_history_message_count_ = 0;
  qsizetype composer_history_prompt_count_ = 0;
  qint64 composer_history_last_row_ = -1;
  QString composer_history_tail_;
  QString composer_draft_key_;
  QString detached_composer_draft_key_;
  QHash<QString, QStringList> composer_input_history_;
  // Persisted history is keyed by profile + session, never by profile alone.
  // Up-arrow recall must stay inside the chat the composer belongs to.
  QHash<QString, QStringList> composer_session_history_;
  // Local history edits/dismissals for gateway side tasks. The gateway owns
  // the running agent, so these never mutate it; they only shape the review
  // list until the task is re-run.
  QHash<QString, QString> background_prompt_edits_;
  QSet<QString> dismissed_background_prompts_;
  bool composer_session_history_loaded_ = false;
  SessionSearchBar* session_search_ = nullptr;
  RightRail* right_rail_ = nullptr;
  QSplitter* body_splitter_ = nullptr;
  QTimer* pane_prefs_timer_ = nullptr;
  int sidebar_width_ = 0;
  int right_rail_width_ = 0;
  bool sidebar_collapsed_ = false;
  bool right_rail_enabled_ = false;
  bool right_rail_collapsed_ = false;
  bool applying_pane_layout_ = false;
  bool pane_layout_ready_ = false;
  QuickEntryDialog* quick_entry_ = nullptr;
  PetOverlay* pet_overlay_ = nullptr;
  DetachedChatWindow* detached_chat_ = nullptr;
  BrowserAutomationDialog* browser_automation_ = nullptr;
  bool browser_consent_muted_ = false;
  QTimer* handoff_poll_timer_ = nullptr;
  QString handoff_session_;
  QString handoff_platform_;
  int handoff_poll_ticks_ = 0;
  QTimer* pet_poll_timer_ = nullptr;
  bool pet_fetch_pending_ = false;
  QString pet_revision_;
  StatusBar* status_bar_ = nullptr;
  QTimer* poll_timer_ = nullptr;
  // The gateway can start serving a profile after the app's first handshake
  // (or `/api/status` can be transiently unavailable at launch). Reconcile the
  // served roster off the UI thread instead of freezing the startup list.
  QTimer* profile_refresh_timer_ = nullptr;
  bool profile_refresh_pending_ = false;
  std::vector<QString> drafts_;
  int last_revision_ = -1;
  int last_unread_sum_ = -1;
  int last_attachment_serial_ = 0;
  // Keyed by profile name, not by a single counter: every worker numbers its
  // catalog from 1, so a shared last-serial made the composer keep the previous
  // profile's commands whenever the two serials matched.
  QHash<QString, int> last_slash_catalog_serial_;
  // Last `status_text` announced per profile name. A stop settles locally in
  // the worker ("stopped"); the status bar's work timer vanishes with it, so
  // the transition is announced once instead of passing silently.
  QHash<QString, QString> last_status_text_;
  quint64 last_voice_transcript_serial_ = 0;
  quint64 last_notice_serial_ = 0;
  quint64 last_reaction_serial_ = 0;
  std::vector<QString> pinned_context_;
  std::vector<bool> last_running_;
  // Last completion serial announced per profile name. Profile indexes can be
  // reordered when the supervisor reloads, so serials must not be keyed by
  // position or a stale notice from one profile fires under another.
  QHash<QString, quint64> last_turn_completion_serial_;
  QStringList queued_prompts_;
  // Recently steered prompts, newest last. They are already delivered, so the
  // review dialog shows them read-only but can load one back for editing.
  QStringList steered_prompts_;
  ProjectsState project_state_;
  QString project_scope_ = AllProjectsId();
  // Guards a project entry that is already waiting on `session.create`, so a
  // repeated row click cannot mint a second blank chat.
  QString pending_auto_project_session_;
  qint64 pending_auto_project_session_ms_ = 0;
  QStringList dismissed_auto_project_ids_;
  // Manual sidebar order (persisted native.project_order). Applied by the
  // sidebar on top of the backend tree order, with Home pinned first.
  QStringList project_order_ids_;
  bool project_list_pending_ = false;
  bool project_tree_pending_ = false;
  bool project_cache_dirty_ = false;
  quint64 project_cache_generation_ = 0;
  QTimer* project_cache_timer_ = nullptr;
  qint64 last_project_fetch_ms_ = 0;
  qint64 run_started_ms_ = 0;
  // Per-profile start stamp for the turn that is actually running. Switching
  // chats must not restart the composer's "generating Ns" timer.
  std::map<QString, qint64> run_started_by_profile_;
  // Session id captured when each profile's turn started; the worker clears it
  // on completion, so the notification name must be saved here.
  std::map<QString, QString> running_session_by_profile_;
  // A raw running -> idle transition is only a guess until the gateway has had
  // a moment to emit a settlement. Keep the fallback notice here and cancel it
  // if a followup turn starts, so a between-phase snapshot cannot announce a
  // still-live turn as finished. Keyed by profile + session so switching chats
  // cannot overwrite another turn's pending notice.
  QHash<QString, TurnCompletionNotice> deferred_completion_notices_;
  QSoundEffect* completion_sound_ = nullptr;
#ifdef HERMES_HAS_MULTIMEDIA
  QMediaPlayer* read_aloud_player_ = nullptr;
  QAudioOutput* read_aloud_output_ = nullptr;
  std::unique_ptr<QTemporaryFile> read_aloud_file_;
#endif
  std::unique_ptr<NotificationService> notifications_;
  QSet<QString> notified_requests_;
  NotificationThrottle notification_throttle_;
  void OnGenerationFinished(const ProfileSnapshot& snapshot,
                            const TurnCompletionNotice& completion,
                            int profile_index = -1);
  void NotifyPendingRequests(const ProfileSnapshot& snapshot);
  void EditMessage(const ChatMessage& message, const QString& text);
  void RegenerateMessage(const ChatMessage& message);
  void ReadAloud(const ChatMessage& message, const QString& text);
  void ApplyAudioOutputDevice(const QString& device_id);
  void RefreshPetOverlay();
  void PollPetOverlay();
  void PollHandoffState();
  void HidePetOverlay();
  void ApplyPetState(const ProfileSnapshot& snapshot);
  void PinMessage(const ChatMessage& message, const QString& text);
  void PinLastAssistantMessage();
  void ClearPinnedContext();
  void BranchFromMessage(const ChatMessage& message);
  void RewindLastTurn(const ChatMessage& message);
  void ReactToMessage(const ChatMessage& message, const QString& emoji);
  void DeleteConversation();
  QString ActiveSessionId() const;
  void SendEditedPrompt(const QString& text, qint64 user_row_id);
  bool completion_sound_enabled_ = true;
  bool completion_flash_enabled_ = true;
  void ToggleCompletionPref(const QString& key, bool* target);
  int last_active_ = -1;
  int last_connected_ = -1;
  QString last_running_signature_;
  QString last_profile_signature_;
  double last_switch_ms_ = 0.0;
  double font_scale_ = 1.0;
  QString theme_preset_;
  // Shortcuts are dispatched from an application-level event filter rather
  // than QShortcut: a modal popup, a focused QTextEdit or a tool window can
  // swallow a window-level shortcut, which is what made Cmd+K look dead.
  struct KeyBinding {
    QString action;
    QKeySequence sequence;
    QString text;
    std::function<void()> handler;
  };
  std::vector<KeyBinding> key_bindings_;
  QSet<QString> shortcut_keys_;

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  bool demo_mode_ = false;
  bool auto_approve_ = false;
  QString auto_clarify_;
  QString auto_answered_id_;
};

}  // namespace hermes::ui

#endif  // HERMES_UI_MAIN_WINDOW_H_
