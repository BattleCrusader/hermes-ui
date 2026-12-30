// Copyright 2026 The Hermes Qt Spike Authors.

#ifndef HERMES_UI_PROFILE_WORKER_H_
#define HERMES_UI_PROFILE_WORKER_H_

#include <QColor>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

#include "src/gateway_endpoint.h"
#include "src/model.h"
#include "src/pending_prompt_tracker.h"
#include "src/prompt_operation_queue.h"

class QTimer;

namespace hermes::ui {

struct CachedModelCatalogState;
struct CachedSessionState;

class GatewayHttp;
class GatewaySocket;

// One warm profile. The object lives on a dedicated QThread with its own Qt
// event loop; its QNetworkAccessManager and QWebSocket are created there. The
// UI only reads immutable snapshots under a short mutex.
class ProfileWorker : public QObject {
  Q_OBJECT

 public:
  ProfileWorker(QString name, QString home, QColor color, bool is_default,
                GatewayEndpoint endpoint, QString gateway_version,
                bool enable_streaming, QObject* parent = nullptr);
  ~ProfileWorker() override;

  ProfileWorker(const ProfileWorker&) = delete;
  ProfileWorker& operator=(const ProfileWorker&) = delete;

  std::shared_ptr<const ProfileSnapshot> Snapshot() const;
  // Current claim identity. Read from the UI thread when Stop is pressed so a
  // blocked worker cannot hand the relay a generation from a later turn.
  int ExecutionGeneration() const;
  // Cancels the request the worker is parked on so Shutdown can run. Safe from
  // another thread: a worker waiting on a fetch is not servicing its queue.
  void AbortRequests();
  void SetForeground(bool foreground);

  // `session.steer` is asynchronous. The callback reports whether the gateway
  // accepted the steer; the fallback path (no running turn) is also success
  // because it sends the text as a normal prompt.
  using SteerCallback = std::function<void(bool ok, const QString& message)>;

 public slots:
  void Start();
  void Shutdown();
  void SelectSession(const QString& session_id);
  void SendPrompt(const QString& text);
  // Send a normal prompt and report the prompt.submit ACK. The callback never
  // turns the text into a steer or a queued admission.
  void SendPromptWithCallback(const QString& text, SteerCallback done);
  // Queue behind the running turn. The gateway owns the admission; `queued`
  // forces queue mode so run-after input can never become a live steer.
  void QueuePrompt(const QString& text);
  // Record a `prompt.background` / `prompt.btw` receipt so side-task output
  // remains visible even after the user switches chats. Completion events
  // upsert the same row by task id.
  void TrackBackgroundPrompt(const QString& task_id, const QString& session_id,
                             const QString& verb, const QString& text);
  // Image/PDF/files are queued on the gateway (image.attach / pdf.attach /
  // file.attach) before the prompt is submitted, so the model receives real
  // image tickets instead of only paths in the text.
  void SendPromptWithAttachments(const QString& text,
                                 const QStringList& attachments);
  // Edit-and-resend / regenerate: cut the transcript back to the target user
  // row with `session.mutate operation="rewind"`, then submit the replacement
  // text as an ordinary prompt.
  void SendPromptAt(const QString& text, qint64 rewind_before_row_id);
  void SendPromptAtWithAttachments(const QString& text,
                                   qint64 rewind_before_row_id,
                                   const QStringList& attachments);
  void NewSession();
  // Project-scoped new chat: `session.create` carries cwd/cwd_explicit so the
  // gateway starts the session in the project's primary folder. `project_id`
  // tags the local placeholder so the sidebar can keep it under the project
  // that started it before `projects.tree` reports the row.
  void NewSessionInDir(const QString& cwd,
                       const QString& project_id = QString());
  void Interrupt();
  // Desktop `/stop`: interrupt the turn, then stop this session's processes.
  void Stop();
  // Mark the chat "stopping" and arm the local settle deadline. The relay does
  // the actual interrupting on its own thread, so this is what keeps the screen
  // honest when the relay's answer is slow or never arrives.
  void NoteStopRequested(const QString& session_id);
  // The stop path has finished (relay answer, or the deadline armed by Stop).
  // The cancelled claim is terminal for this chat: end the turn locally so the
  // composer returns to Send and the status reads "stopped" instead of hanging
  // on "stopping" until an event the interrupted turn may never send.
  void SettleStop(const QString& session_id);
  void Refresh();
  void AttachIfForeground();
  void RespondRequest(const QString& request_id, const QJsonObject& result);
  // `connectors.connect` returns the initial account-operation snapshot before
  // any broadcast arrives; keep it so the Capabilities page survives a rebuild.
  void RememberAccountOperation(const QJsonObject& result);
  void SetModel(const QString& provider, const QString& model);
  // Recover from a stale per-session model override: switch this chat back to
  // the profile's configured model.default/model.provider.
  void UseDefaultModel();
  // Bust the gateway's 1h model-id cache and republish the provider catalog.
  void RefreshModelOptions();
  void SetReasoning(const QString& effort);
  void FetchSettings();
  void FetchConfigSchema(const QJsonDocument& config_doc, quint64 serial);
  void ApplySettings(const QJsonDocument& config_doc,
                     const QJsonDocument& schema_doc);
  void SaveConfig(const QJsonObject& patch);
  // Settings data pages. The worker owns the route table so the view only
  // names a page ("providers", "cron", ...) and a source key.
  void FetchPage(const QString& page);
  // Second phase of the cron page: the run history is per job id, so it can
  // only fan out once the job list has landed. Bounded to the same ten jobs the
  // page shows.
  void FetchCronRuns(const QString& page, int fetch_serial,
                     const QJsonObject& base);
  // Applies one page read. A read that has been superseded by a newer
  // FetchPage for the same page is dropped (`fetch_serial` decides).
  bool CommitPageFetch(const QString& page, int fetch_serial,
                       const QJsonObject& data, const QString& error,
                       bool done);
  void PageAction(const QString& page, const QString& method,
                  const QString& path, const QJsonObject& body);
  void FetchArtifacts();
  // Root the file browser at the active project (or the user's home when no
  // project is scoped). Navigating inside the page does not change the root;
  // switching projects resets the browser to the new root.
  void SetArtifactsRoot(const QString& path);
  void OpenArtifactsDir(const QString& path);
  void PreviewArtifact(const QString& path);
  // Spot editor save. Re-reads the file first and refuses when the bytes on
  // disk differ from what the editor was seeded with (stale-write guard).
  void SaveArtifact(const QString& path, const QString& text);
  void PatchSession(const QString& session_id, const QJsonObject& patch);
  void DeleteSession(const QString& session_id);
  void AttachFile(const QString& local_path);
  void ExecuteSlash(const QString& command);
  void Steer(const QString& text);
  void SteerWithCallback(const QString& text, SteerCallback done);
  // Appends a queued prompt that the gateway has moved into the running turn.
  // `admission_id` deduplicates against the pending-snapshot transition.
  void RecordInjectedPrompt(const QString& text,
                            const QString& admission_id = QString());
  // Cancelled/replaced admissions must not resurface from stale snapshots.
  void ForgetPendingAdmission(const QString& admission_id);
  void Note(const QString& text);
  void FetchSlashCatalog();
  // `provider.auth.status`: the gateway's own view of every OAuth provider's
  // sign-in health. Read on connect and after a Refresh so the Providers page
  // shows the authority's state, not a client-side guess.
  void FetchProviderAuthStatus();
  // Applies one `provider.auth.status` answer: keeps the stale providers, and
  // rebuilds their warnings from the answer rather than patching per provider.
  void OnProviderAuthStatus(const QJsonObject& result, const QString& error);
  // `inbox.list` — finished scheduled-job runs, newest first, with the
  // backend's read watermark. Read on connect, on a slow tick and whenever the
  // Inbox page asks, so the sidebar badge and the page agree with the gateway.
  void FetchInbox();
  // Applies one `inbox.list` answer: the page data plus the unread count the
  // sidebar badge shows.
  void OnInboxStatus(const QJsonObject& result, const QString& error);
  // Remote skill-hub operations run on this worker thread and report through
  // HubRequestFinished, so a slow network search never freezes the shell.
  void FetchSkillHubSources(quint64 token);
  void SearchSkillHub(quint64 token, const QString& query,
                      const QString& source, int limit);
  void PreviewSkillHub(quint64 token, const QString& identifier);
  void ScanSkillHub(quint64 token, const QString& identifier);
  // Computer Use probes and polls can spawn cua-driver; keep them off the UI.
  void FetchComputerUseStatus(quint64 token);
  void GrantComputerUsePermissions(quint64 token);
  void FetchActionStatus(quint64 token, const QString& name);
  // Global right-rail search; FTS can scan a large store, so it stays here.
  void SearchSessions(quint64 token, const QString& query, int limit);
  void FetchTerminalBackends(quint64 token);
  void SelectTerminalBackend(quint64 token, const QString& backend);
  void FetchToolsetModels(quint64 token, const QString& name,
                          const QString& provider);
  void SelectToolsetModel(quint64 token, const QString& name,
                          const QString& model, const QString& provider);
  // Read-aloud synthesis runs here too: TTS providers can take seconds.
  void SpeakText(quint64 token, const QString& text);
  // Dictation: read a recorded clip, wrap it as a data URL, and let the
  // gateway's STT provider transcribe it off the UI thread.
  void TranscribeAudio(quint64 token, const QString& path);
  // Canonical RPC pass-through for session lifecycle mutations.
  void SendRpc(quint64 token, const QString& method, const QJsonObject& params);
  // Fenced `session.mutate operation=branch`: read the revision/generation
  // fence from the mutation snapshot, then send the mutate.
  void BranchSession(quint64 token, const QString& session_id,
                     qint64 through_message_id);

 signals:
  void HubRequestFinished(quint64 token, const QJsonObject& result,
                          const QString& error);
  void SpeechFinished(quint64 token, const QJsonObject& result,
                      const QString& error);
  void TranscriptionFinished(quint64 token, const QJsonObject& result,
                             const QString& error);
  void RpcFinished(quint64 token, const QJsonObject& result,
                   const QString& error);
  void SteerFinished(quint64 token, bool ok, const QString& message);
  void PromptFinished(quint64 token, bool ok, const QString& message);
  // `/undo` (and other prefill dispatches) return text for the composer, not a
  // transcript row. The shell applies it only if the originating session is
  // still selected.
  void SlashPrefillReady(const QString& profile, const QString& session_id,
                         const QString& text, const QString& notice);

 private:
  void FinishActionRequest(quint64 token, const QString& method,
                           const QString& route, const QJsonObject& body);
  void SendPromptInternal(const QString& text, qint64 rewind_before_row_id,
                          const QStringList& attachments = {},
                          bool queued = false, SteerCallback done = {},
                          bool after_active = false,
                          bool user_row_already_appended = false,
                          const QString& display_text = {});
  void StartNextPromptOperation();
  void SendActivePromptAttachments();
  void SubmitActivePromptOperation();
  // Send the rewind for the active edit/regenerate, or fail the operation when
  // the fence cannot be read. The prompt follows from its response.
  void StartActivePromptRewind();
  bool HandleActivePromptResponse(int id, const QJsonObject& result,
                                  const QString& error);
  // Slash commands share one response contract: slash.exec for worker
  // commands, command.dispatch for quick/plugin/bundle/skill built-ins.
  // Returns true when `id` belonged to a slash request.
  bool HandleSlashResponse(int id, const QJsonObject& result,
                           const QString& error);
  void ExecuteSlashDispatch(const QString& command, const QString& name,
                            const QString& arg, const QString& session_id,
                            int alias_depth);
  void ApplySlashResult(const QString& command, const QString& name,
                        const QString& arg, const QString& session_id,
                        int alias_depth, const QJsonObject& result);
  void DisplaySlashOutput(const QString& output, const QString& warning = {});
  void RefreshHistoryAfterRewind(const QString& session_id);
  void FailActivePromptOperation(const QString& error, bool ends_turn);
  void FinishActivePromptOperation();
  // A refused `session.resume`: drop the attachment it claimed, tell the user
  // in words, and retry once when the refusal named a catch-up still running.
  void FailAttach(const QString& session_id, const QString& error);
  void FlushDeferredPrompts();
  void FailDeferredPrompts(const QString& error);
  // `full` hydrates the whole recent-session window. Background profiles only
  // need the first page for their rail badge and switch preview; walking five
  // pages per profile every ten seconds made foreground loads contend with
  // four idle workers.
  void FetchSessions(bool full = false);
  void LoadCachedState();
  void ApplyCachedState(CachedSessionState& cache);
  void LoadCachedModelCatalog();
  struct SessionFetch;
  void FetchSessionPage(const std::shared_ptr<SessionFetch>& fetch, int offset);
  void ApplySessionFetch(const std::shared_ptr<SessionFetch>& fetch);
  void FlushSessionCache();
  void FetchMessages(const QString& session_id);
  struct ComposerHistoryWalk;
  void ApplyMessagePage(const QString& session_id,
                        const QJsonDocument& document, quint64 serial);
  void StartComposerHistory(const QString& session_id, quint64 serial);
  void FetchComposerHistoryPage(
      const std::shared_ptr<ComposerHistoryWalk>& walk);
  void FinishComposerHistory(const std::shared_ptr<ComposerHistoryWalk>& walk);
  void FetchModelOptions(bool refresh = false);
  void ApplyModelOptions(const QJsonDocument& document);
  void OnSocketConnected(const QString& subprotocol);
  void OnSocketDisconnected();
  void OnSocketEvent(const QString& type, const QString& session_id,
                     const QJsonObject& payload);
  // Folds a canonical snapshot/`session.info` payload's pending admissions
  // into the UI snapshot, ignoring an older same-epoch revision.
  void ApplyPendingSnapshotLocked(const QJsonObject& source);
  void OnReplayGap(const QString& session_id);
  void OnSocketResponse(int id, const QJsonObject& result,
                        const QString& error);
  void AcceptServerRequest(const QJsonValue& id, const QString& method,
                           const QJsonObject& params);
  void AcceptCanonicalPrompt(const QString& kind, const QString& session_id,
                             const QJsonObject& payload);
  void AcceptConnectionRequest(const QString& session_id,
                               const QJsonObject& payload);
  void ApplyConnectionUpdate(const QString& session_id,
                             const QJsonObject& payload);
  void StoreAccountOperationLocked(ConnectionOperation operation);
  void ApplySessions(const QJsonArray& rows);
  void ApplyMessages(const QJsonArray& rows);
  void AppendToolRow(const QString& id, const QString& name,
                     const QString& detail);
  void UpdateToolRow(const QString& id, const QString& detail);
  void AppendAssistantDelta(const QString& text, const QString& turn_id,
                            int segment, int offset);
  void AppendUserPromptLocked(const QString& text,
                              const QString& local_bubble_id = {},
                              bool begin_turn = true);
  // Remember which prompt opened a session's turn and when. A completion can
  // arrive after the user switched chats, so it cannot read the selected
  // session's `turn_prompt_text`.
  void NoteTurnStartedLocked(const QString& session_id, const QString& prompt);
  void NoteBackgroundTurnCompleteLocked(const QString& session_id,
                                        const QString& failure);
  // A session's live runtime id can differ from the durable id the sidebar
  // shows (owner resume, compression). Events carry the runtime id, while
  // prompt/start stamps and the running claim use the stored id.
  QString StoredSessionKeyLocked(const QString& session_id) const;
  bool HasLocalPromptBubbleLocked(const QString& local_bubble_id) const;
  void RemoveLocalPromptBubbleLocked(const QString& local_bubble_id);
  void AppendReasoningDelta(const QString& text, bool streaming);
  void AppendMoaReasoning(const QString& text, bool replace);
  ChatMessage* StreamingAssistantLocked();
  void ReparseStreamingLocked(ChatMessage* message);
  void CompleteAssistant(const QString& text, const QString& failure,
                         const QString& admission_id, bool response_previewed);
  void PublishLocked();
  void MaybePublishLocked();
  // Recompute `state_.running_session_ids`: the selected chat's live turn plus
  // every background chat the gateway is still producing for. Called under
  // mutex_ from PublishLocked so the sidebar always sees the full set.
  void RefreshRunningSessionIdsLocked();
  // Arm the stop deadline for the chat on screen. Caller holds mutex_.
  void note_stop_pending_locked();
  void PublishError(const QString& error, bool ends_turn = false);
  void NoteActivityLocked();
  void FinishHubRequest(quint64 token, const QString& route);

  QString name_;
  QString home_;
  QString artifacts_root_;
  QColor color_;
  bool is_default_;
  GatewayEndpoint endpoint_;
  QString gateway_version_;
  bool enable_streaming_ = true;

  GatewayHttp* http_ = nullptr;
  // Read by AbortRequests from the supervisor thread.
  std::atomic<GatewayHttp*> abort_target_{nullptr};
  GatewaySocket* socket_ = nullptr;
  QTimer* refresh_timer_ = nullptr;
  QTimer* message_refresh_timer_ = nullptr;
  QTimer* cache_timer_ = nullptr;
  // Backstop for a Stop whose relay answer never arrives (socket stuck in
  // reconnect backoff, wedged gateway). The stop must still end on screen.
  QTimer* stop_settle_timer_ = nullptr;
  QString stop_session_id_;

  mutable std::mutex mutex_;
  ProfileSnapshot state_;
  std::shared_ptr<const ProfileSnapshot> published_;
  bool foreground_ = false;
  bool shutting_down_ = false;
  qint64 last_publish_ms_ = 0;
  qint64 last_reparse_ms_ = 0;
  // Last event accepted for the selected session. Refresh() uses it to refetch
  // history when the socket stream goes quiet mid-turn.
  qint64 last_event_ms_ = 0;
  QString attached_session_id_;
  QString runtime_session_id_;
  // The subscription the gateway confirmed for this connection: the row id the
  // `session.resume` asked about, and the id its answer filed the subscription
  // under. A compaction hands the same chat a fresh runtime id, so the two can
  // differ, and a submit must name the second. Both stay empty until an attach
  // actually lands -- `attached_session_id_` only records that one was asked
  // for, and a refused attach leaves it set unless it is cleared here.
  QString subscribed_requested_id_;
  QString subscribed_session_id_;
  // Transient attach refusals (`storage_unavailable` names a compression
  // catch-up the gateway has already scheduled) get one automatic retry, and a
  // submit held for an attach that never answers is retried on a spaced timer.
  int attach_retries_ = 0;
  // When the newest `session.resume` went out, so the retry cannot fall into
  // the 60 ms refresh poll and turn a stuck attach into a request storm.
  qint64 attach_requested_ms_ = 0;
  QHash<QString, QString> stored_session_by_runtime_;
  int pending_create_id_ = -1;
  QString pending_create_project_id_;
  QString pending_create_cwd_;
  int pending_catalog_id_ = -1;
  // The in-flight `provider.auth.status`; its answer is the authority on which
  // OAuth providers are sign-in expired.
  int pending_provider_auth_id_ = -1;
  // The in-flight `inbox.list`, and when the slow inbox tick is next due (the
  // list is a DB read, so it does not belong on the 10 s session tick).
  int pending_inbox_id_ = -1;
  qint64 inbox_refresh_due_ms_ = 0;
  bool inbox_unsupported_ = false;
  // The session id the in-flight catalog request carried, so a `not_found`
  // answer can name it and the retry can drop it.
  QString pending_catalog_session_;
  // Session id the gateway already refused (`not_found`): every later fetch
  // omits it. The catalog is per profile, so the id only sharpens the scope.
  QString catalog_session_rejected_;
  // The in-flight `session.resume`: its request id, and the stored id it asked
  // about. The answer names the live runtime id, which can differ after a
  // compaction, and only this pairing ties it back to the sidebar's row.
  int pending_resume_id_ = -1;
  QString pending_resume_session_;
  bool catalog_requested_ = false;
  // Set once the gateway refuses `commands.catalog` with `profile_mismatch`:
  // every later fetch then omits `profile` instead of failing again.
  bool catalog_profile_rejected_ = false;
  // Execution identity of the turn currently claimed on this session; the
  // gateway fences session.steer / session.interrupt on it. Atomic because the
  // UI reads it when Stop must leave immediately.
  std::atomic<int> execution_generation_{-1};
  // Send `session.resume` and remember which stored id it is about, so the
  // answer's (possibly different) runtime id can be adopted for that chat.
  void RequestResume(const QString& stored_session_id);
  struct PendingSlashRequest {
    QString command;
    QString name;
    QString arg;
    QString session_id;
    int alias_depth = 0;
    bool dispatched = false;
    // A `not_found` rejection is retried once after a resume; the flag keeps a
    // gateway that keeps refusing from looping.
    bool retried = false;
  };
  // Re-issue a slash command that was refused with `not_found` once the resume
  // answer has named the live runtime id for its chat.
  void ReissueSlash(const PendingSlashRequest& request);
  std::map<int, PendingSlashRequest> pending_commands_;
  // Slash commands that hit `not_found` because the gateway did not hold the
  // stored id; they are re-issued against the runtime id the resume returns.
  std::vector<PendingSlashRequest> reslash_after_resume_;
  // session.interrupt answers are not user-facing: a turn that settled between
  // the click and the RPC is a normal race, not an error.
  std::set<int> pending_interrupts_;
  // A stop was asked for and has not been settled yet. Any turn this client
  // starts, or a session switch, cancels the pending settle: the deadline must
  // never end a turn the user began after the stop.
  bool stop_pending_ = false;
  // True between a settled Stop and the next turn this client starts. The
  // cancelled claim's tail frames (`message.start`/deltas queued behind the
  // interrupt) must not resurrect the working pill or append to a transcript
  // the user just cancelled.
  bool stop_settled_ = false;
  // Generation of the claim the settled Stop cancelled.
  int stop_generation_ = -1;
  std::map<int, quint64> pending_rpc_;
  struct PendingSessionMutation {
    QString session_id;
    QString operation;
    bool remove = false;
    // A model pick is fenced, so a lost race answers `revision_conflict` with
    // the counters that won. Re-sent once against those, then left alone.
    QJsonObject payload;
    bool retried = false;
  };
  std::map<int, PendingSessionMutation> pending_session_mutations_;
  // Revision/generation fence for a `session.mutate`, read from the same
  // snapshot route the sidebar's delete uses. Returns false (and reports) when
  // the counters cannot be read, because an unfenced mutate is rejected.
  bool FetchMutationFence(const QString& session_id, int* revision,
                          int* generation);
  // Send a fenced `session.mutate` and track its answer.
  int SendSessionMutation(PendingSessionMutation mutation, int revision,
                          int generation);
  // Outbound prompt/steer work is serialized: one RPC acknowledgement at a
  // time, in submission order. Deferred prompts wait for session.create, then
  // enter the same queue.
  PromptOperationQueue prompt_operations_;
  struct DeferredPrompt {
    QString text;
    QString display_text;
    bool queued = false;
    QStringList attachments;
    SteerCallback done;
  };
  std::deque<DeferredPrompt> deferred_prompts_;
  QString admission_id_;
  QString admission_status_;
  // Per-session prompt/start stamps. Guarded by mutex_. Entries are consumed
  // by the completion that closes the turn.
  QHash<QString, QString> turn_prompt_by_session_;
  QHash<QString, qint64> turn_started_by_session_;
  // `message.complete` can be a between-phase boundary, not the end of the
  // durable turn. Background sessions must therefore wait for settlement
  // before announcing a completion; a followup `message.start`/delta cancels
  // the pending announcement. Keyed by stored session id.
  struct DeferredBackgroundCompletion {
    quint64 generation = 0;
    QString prompt;
    QString failure;
    qint64 elapsed_ms = 0;
    bool notify = false;
  };
  QHash<QString, DeferredBackgroundCompletion> background_completions_;
  QHash<QString, bool> background_running_by_session_;
  // Last FetchPage generation per page, so a slow read cannot overwrite the
  // fresh one that a second navigation started.
  QHash<QString, int> page_fetch_serials_;
  quint64 background_completion_serial_ = 0;
  PendingPromptTracker pending_prompts_;
  bool pending_prompts_baseline_ready_ = false;
  int pending_receipt_id_ = -1;
  // The admission `pending_receipt_id_`/the last poll asked about. A resume of
  // the same turn must not stack a second `prompt.receipt` on top.
  QString receipt_admission_;
  bool history_loaded_ = false;
  // Full prompt lineage per session, built by paging backwards through
  // include_compacted messages once per worker lifetime.
  QHash<QString, QStringList> composer_history_cache_;
  bool cache_dirty_ = false;
  // Guarded by mutex_. A save runs on the pool; the flag keeps a second one
  // from racing it on the same file.
  bool cache_save_running_ = false;
  // Newest `/api/model/options` read; an older answer is dropped.
  quint64 model_fetch_serial_ = 0;
  // Newest settings read; an older answer is dropped.
  quint64 settings_fetch_serial_ = 0;
  // Newest transcript read; an older answer is dropped so two in-flight pages
  // cannot interleave.
  quint64 messages_fetch_serial_ = 0;
  bool pending_new_session_ = false;
  QString pending_new_session_cwd_;
  QString pending_new_session_project_id_;
  bool models_loaded_ = false;
  // A composer model pick is locally authoritative until the backend echoes
  // it back or the user changes sessions. Polls must not revert it to the
  // profile default or a stale session row.
  QString pinned_session_id_;
  QString pinned_provider_;
  QString pinned_model_;
  // Root defaults from /api/model/options. The composer's "Use profile
  // default" action and a Settings model save both target these, not whatever
  // per-session override the current chat happens to carry.
  QString profile_provider_;
  QString profile_model_;
  bool settings_requested_ = false;
  // Bytes the spot editor was seeded with, so a save can detect an
  // out-of-band edit instead of clobbering it.
  QString artifacts_preview_text_;
};

}  // namespace hermes::ui

#endif  // HERMES_UI_PROFILE_WORKER_H_
