// Copyright 2026 The Hermes Qt Spike Authors.

#include "src/profile_worker.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "src/audio_data_url.h"
#include "src/background_task.h"
#include "src/cache_store.h"
#include "src/gateway_events.h"
#include "src/gateway_http.h"
#include "src/gateway_protocol.h"
#include "src/gateway_socket.h"
#include "src/markdown.h"
#include "src/message_history.h"
#include "src/prompt_submit.h"
#include "src/session_usage.h"
#include "src/slash_commands.h"
#include "src/stall_monitor.h"
#include "src/turn_outcome.h"

namespace hermes::ui {
namespace {

// How long a submit held for an attach waits before the worker asks again, and
// how many times it asks before reporting the failure.
constexpr qint64 kAttachRetryIntervalMs = 3000;
constexpr int kAttachRetryLimit = 5;

// `/api/sessions` caps one page at 100. The sidebar mirrors the project tree's
// source filter so project counts and nested rows agree; it walks pages up to
// the same 500-session window instead of stopping at a stale first page.
constexpr int kSessionFetchPageSize = 100;
constexpr int kSessionFetchLimit = 500;
constexpr int kMessageFetchLimit = 500;
// History is paged back through the whole lineage so compaction archives stay
// recallable. Cap the walk so a pathological session cannot stall a profile.
constexpr int kComposerHistoryFetchLimit = 10000;
// The transcript is painted in full on every snapshot. Keep the window small
// until the layout cache lands; the gateway still has the full history.
constexpr int kRenderMessageLimit = 500;
constexpr qint64 kPublishIntervalMs = 120;
// How long a Stop waits for the gateway's own settlement before the worker ends
// the turn locally. Long enough for the relay's interrupt + process.stop pair
// to land, short enough that the composer never feels stuck.
constexpr int kStopSettleDeadlineMs = 1500;

QString Preview(const QString& text, int max_chars = 160) {
  QString flat = text;
  flat.replace('\n', ' ');
  flat = flat.trimmed();
  if (flat.size() > max_chars) {
    flat = flat.left(max_chars - 1) + QChar(0x2026);
  }
  return flat;
}

// `connection.update` sends a full target list, but optional metadata can be
// absent. Copy only omitted fields so a state-only transition cannot erase a
// connect link or install instructions.
void MergeConnectionTargetMetadata(ConnectionTarget* target,
                                   const ConnectionTarget& cached) {
  if (target->detail.isEmpty()) {
    target->detail = cached.detail;
  }
  if (target->instructions.isEmpty()) {
    target->instructions = cached.instructions;
  }
  if (target->discovery_error.isEmpty()) {
    target->discovery_error = cached.discovery_error;
  }
  if (target->connect_url.isEmpty()) {
    target->connect_url = cached.connect_url;
  }
  if (target->connection_id.isEmpty()) {
    target->connection_id = cached.connection_id;
  }
  if (target->alias.isEmpty()) {
    target->alias = cached.alias;
  }
  if (target->tools.empty()) {
    target->tools = cached.tools;
  }
  if (target->required_env.empty()) {
    target->required_env = cached.required_env;
  }
  target->resolved = target->resolved || cached.resolved;
}

// Tool results arrive as JSON envelopes, e.g. {"output":"line1\nline2"}.
// Showing that raw escapes every newline and turns the row into one giant
// line, so unwrap the common envelope keys before display.
bool ExtractToolText(const QJsonValue& value, int depth, QString* out) {
  if (depth > 4) {
    return false;
  }
  if (value.isString()) {
    // One envelope layer only: a tool whose own output is JSON must stay
    // JSON, so do not recurse into the string payload.
    *out = value.toString();
    return true;
  }
  if (value.isObject()) {
    const QJsonObject object = value.toObject();
    for (const char* key :
         {"output", "content", "stdout", "result", "text", "message"}) {
      const auto it = object.find(QLatin1String(key));
      if (it == object.end()) {
        continue;
      }
      if (ExtractToolText(it.value(), depth + 1, out)) {
        return true;
      }
    }
  }
  return false;
}

QString ToolValueText(const QJsonValue& value) {
  if (value.isString()) {
    return value.toString();
  }
  if (value.isObject()) {
    return QString::fromUtf8(
        QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
  }
  if (value.isArray()) {
    return QString::fromUtf8(
        QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
  }
  return value.toVariant().toString();
}

QString ToolOutput(const QString& text) {
  QString output = text;
  const QString trimmed = output.trimmed();
  if (trimmed.startsWith(QLatin1Char('{')) ||
      trimmed.startsWith(QLatin1Char('[')) ||
      trimmed.startsWith(QLatin1Char('"'))) {
    QJsonParseError error;
    const QJsonDocument document =
        QJsonDocument::fromJson(trimmed.toUtf8(), &error);
    if (error.error == QJsonParseError::NoError) {
      const QJsonValue root = document.isObject()
                                  ? QJsonValue(document.object())
                                  : QJsonValue(document.array());
      QString extracted;
      if (ExtractToolText(root, 0, &extracted)) {
        output = extracted;
      }
    }
  }
  while (output.endsWith(QLatin1Char('\n'))) {
    output.chop(1);
  }
  // Safety valve for pathological logs, not for ordinary tool output: 1 MB
  // is far above a terminal pane and still keeps snapshots bounded.
  constexpr int kMaxToolOutputChars = 1024 * 1024;
  if (output.size() > kMaxToolOutputChars) {
    output = output.left(kMaxToolOutputChars) +
             QStringLiteral("\n… output capped at 1 MB");
  }
  return output;
}

QString ArgumentsPreview(const QJsonValue& value) {
  if (value.isString()) {
    return Preview(value.toString(), 90);
  }
  if (value.isObject()) {
    return Preview(
        QString::fromUtf8(
            QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact)),
        90);
  }
  return QString();
}

QDateTime MessageTime(const QJsonObject& row) {
  const double seconds = row.value(QStringLiteral("timestamp")).toDouble(0.0);
  if (seconds <= 0.0) {
    return QDateTime::currentDateTime();
  }
  return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(seconds));
}

QString SessionTitle(const QJsonObject& row) {
  const QString title = row.value(QStringLiteral("title")).toString().trimmed();
  if (!title.isEmpty()) {
    return title;
  }
  const QString preview =
      row.value(QStringLiteral("preview")).toString().trimmed();
  return preview.isEmpty() ? QStringLiteral("Untitled") : Preview(preview, 80);
}

bool IsToday(qint64 seconds) {
  if (seconds <= 0) {
    return false;
  }
  return QDateTime::fromSecsSinceEpoch(seconds).date() == QDate::currentDate();
}

bool SessionsEqual(const std::vector<SessionSummary>& left,
                   const std::vector<SessionSummary>& right) {
  if (left.size() != right.size()) {
    return false;
  }
  for (std::size_t index = 0; index < left.size(); ++index) {
    const SessionSummary& a = left[index];
    const SessionSummary& b = right[index];
    if (a.id != b.id || a.title != b.title || a.preview != b.preview ||
        a.source != b.source || a.project_id != b.project_id ||
        a.cwd != b.cwd || a.model != b.model || a.provider != b.provider ||
        a.reasoning_effort != b.reasoning_effort ||
        a.started_at_secs != b.started_at_secs ||
        a.last_active_secs != b.last_active_secs ||
        a.message_count != b.message_count || a.pinned != b.pinned ||
        a.archived != b.archived || a.unread != b.unread ||
        a.parent_session_id != b.parent_session_id ||
        a.branched_from != b.branched_from || a.reset_from != b.reset_from ||
        a.continuation_kind != b.continuation_kind ||
        a.revision != b.revision) {
      return false;
    }
  }
  return true;
}

QJsonArray DisplayReactions(const QJsonObject& row) {
  QJsonValue metadata = row.value(QStringLiteral("display_metadata"));
  if (metadata.isString()) {
    const QJsonDocument parsed =
        QJsonDocument::fromJson(metadata.toString().toUtf8());
    metadata = parsed.object();
  }
  if (!metadata.isObject()) {
    return QJsonArray();
  }
  return metadata.toObject().value(QStringLiteral("reactions")).toArray();
}

}  // namespace

ProfileWorker::ProfileWorker(QString name, QString home, QColor color,
                             bool is_default, GatewayEndpoint endpoint,
                             QString gateway_version, bool enable_streaming,
                             QObject* parent)
    : QObject(parent),
      name_(std::move(name)),
      home_(std::move(home)),
      color_(std::move(color)),
      is_default_(is_default),
      endpoint_(std::move(endpoint)),
      gateway_version_(std::move(gateway_version)),
      enable_streaming_(enable_streaming) {
  state_.name = name_;
  state_.label = name_;
  state_.home = home_;
  artifacts_root_ = home_;
  state_.color = color_;
  state_.is_default = is_default_;
  state_.gateway_version = gateway_version_;
  state_.status_text = QStringLiteral("connecting");
  published_ = std::make_shared<ProfileSnapshot>(state_);
}

ProfileWorker::~ProfileWorker() {
  if (!shutting_down_) {
    Shutdown();
  }
  delete socket_;
  socket_ = nullptr;
  abort_target_.store(nullptr);
  delete http_;
  http_ = nullptr;
}

void ProfileWorker::AbortRequests() {
  GatewayHttp* http = abort_target_.load();
  if (http != nullptr) {
    http->Abort();
  }
}

void ProfileWorker::Start() {
  if (http_ != nullptr || shutting_down_) {
    return;
  }
  // Tickets are minted by the owner's control socket at the root home; the
  // profile home only names the authority in the ticket request.
  http_ = new GatewayHttp(HermesHome(), name_, endpoint_);
  abort_target_.store(http_);
  // This thread owns a live socket and the transcript's state. Anything that
  // blocks it delays the chat, so watch it whenever probing is on.
  StallMonitor::Install(QStringLiteral("worker-%1").arg(name_));

  refresh_timer_ = new QTimer(this);
  refresh_timer_->setInterval(10000);
  connect(refresh_timer_, &QTimer::timeout, this, &ProfileWorker::Refresh);
  refresh_timer_->start();

  message_refresh_timer_ = new QTimer(this);
  message_refresh_timer_->setSingleShot(true);
  connect(message_refresh_timer_, &QTimer::timeout, this, [this]() {
    if (!state_.selected_session_id.isEmpty()) {
      FetchMessages(state_.selected_session_id);
    }
  });

  cache_timer_ = new QTimer(this);
  cache_timer_->setInterval(3000);
  connect(cache_timer_, &QTimer::timeout, this,
          [this]() { FlushSessionCache(); });
  cache_timer_->start();

  // A Stop is answered on screen by this worker, not by the gateway: the
  // interrupt's own settlement frame can be late, dropped, or swallowed by a
  // between-phase snapshot. Give the relay a moment to land first, then settle
  // regardless so the composer is never stuck on its Stop button.
  stop_settle_timer_ = new QTimer(this);
  stop_settle_timer_->setSingleShot(true);
  stop_settle_timer_->setInterval(kStopSettleDeadlineMs);
  connect(stop_settle_timer_, &QTimer::timeout, this,
          [this]() { SettleStop(stop_session_id_); });

  // Paint the last workspace before the gateway answers. The cached rows are
  // explicitly not `history_loaded_`, so the canonical REST page replaces
  // them as soon as it arrives instead of pinning stale content forever.
  LoadCachedState();
  LoadCachedModelCatalog();

  // Fetch history before opening the socket: a resume replays events, and the
  // REST page is the canonical base for those deltas.
  FetchSessions();

  if (enable_streaming_) {
    socket_ = new GatewaySocket(HermesHome(), name_, endpoint_, this);
    connect(socket_, &GatewaySocket::Connected, this,
            &ProfileWorker::OnSocketConnected);
    connect(socket_, &GatewaySocket::Disconnected, this,
            &ProfileWorker::OnSocketDisconnected);
    connect(socket_, &GatewaySocket::EventReceived, this,
            &ProfileWorker::OnSocketEvent);
    connect(socket_, &GatewaySocket::ResponseReceived, this,
            &ProfileWorker::OnSocketResponse);
    connect(socket_, &GatewaySocket::ReplayGap, this,
            &ProfileWorker::OnReplayGap);
    connect(socket_, &GatewaySocket::SocketError, this,
            [this](const QString& message) { PublishError(message); });
    connect(socket_, &GatewaySocket::ServerRequestReceived, this,
            [this](const QJsonValue& id, const QString& method,
                   const QJsonObject& params) {
              AcceptServerRequest(id, method, params);
            });
    socket_->Connect();
  }
}

void ProfileWorker::Shutdown() {
  shutting_down_ = true;
  if (refresh_timer_ != nullptr) {
    refresh_timer_->stop();
  }
  if (message_refresh_timer_ != nullptr) {
    message_refresh_timer_->stop();
  }
  if (cache_timer_ != nullptr) {
    cache_timer_->stop();
  }
  FlushSessionCache();
  // Abort, do not delete: a GET may be parked in a nested event loop on this
  // thread. The destructor owns both objects once the thread has stopped.
  if (http_ != nullptr) {
    http_->Abort();
  }
  if (socket_ != nullptr) {
    socket_->Close();
  }
}

std::shared_ptr<const ProfileSnapshot> ProfileWorker::Snapshot() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return published_;
}

int ProfileWorker::ExecutionGeneration() const {
  return execution_generation_.load(std::memory_order_relaxed);
}

void ProfileWorker::SetForeground(bool foreground) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (foreground_ == foreground) {
      return;
    }
    foreground_ = foreground;
    if (foreground_ && state_.unread != 0) {
      state_.unread = 0;
      PublishLocked();
    }
  }
  if (foreground && !models_loaded_) {
    // Only the visible profile pays the provider-catalog probe. Six workers
    // fetching the same catalog at once made the REST picker look stuck.
    QTimer::singleShot(0, this, [this]() { FetchModelOptions(); });
  }
  if (foreground) {
    // The background pass only reads the first session page. Hydrate the full
    // recent window now that this profile is visible, then attach the socket
    // on the worker thread where it lives.
    QMetaObject::invokeMethod(
        this, [this]() { FetchSessions(true); }, Qt::QueuedConnection);
    QMetaObject::invokeMethod(this, "AttachIfForeground", Qt::QueuedConnection);
  }
}

void ProfileWorker::AttachIfForeground() {
  QString session_id;
  bool need_history = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!foreground_) {
      return;
    }
    session_id = state_.selected_session_id;
    need_history = !history_loaded_;
  }
  // The catalog is per profile, not per session, so ask for it as soon as the
  // profile is visible -- even before a conversation exists. It used to hang
  // off the attach branch below, and `session.create` sets
  // `attached_session_id_` itself, so a profile whose first session came from
  // New Chat never requested its catalog and stayed on the built-in list
  // (which has no /skills).
  if (socket_ != nullptr && socket_->IsConnected() && !catalog_requested_) {
    FetchSlashCatalog();
  }
  if (session_id.isEmpty()) {
    return;
  }
  if (need_history) {
    FetchMessages(session_id);
  }
  if (socket_ != nullptr && socket_->IsConnected() &&
      attached_session_id_ != session_id) {
    RequestResume(session_id);
  }
}

void ProfileWorker::RequestResume(const QString& stored_session_id) {
  if (socket_ == nullptr || stored_session_id.isEmpty()) {
    return;
  }
  const int id = socket_->ResumeSession(stored_session_id);
  if (id < 0) {
    return;
  }
  // The request is recorded, not the attachment: the answer is the only thing
  // that says the gateway now holds a subscription for this chat (see
  // `subscribed_session_id_`), and a refusal must not leave the next submit
  // believing one landed.
  attached_session_id_ = stored_session_id;
  attach_requested_ms_ = QDateTime::currentMSecsSinceEpoch();
  // Remember which stored id this answer is about. `session.resume` is the one
  // request that re-keys a conversation (compaction hands it a fresh runtime
  // id), so without this the answer cannot be tied back to the sidebar row and
  // the worker keeps every later session-scoped RPC on the dead stored id.
  pending_resume_id_ = id;
  pending_resume_session_ = stored_session_id;
}

void ProfileWorker::FailAttach(const QString& session_id,
                               const QString& error) {
  // This connection is not subscribed to the chat, whatever the request that
  // was refused recorded. Leaving `attached_session_id_` set made every later
  // submit go out to the gateway to be refused with the bare code
  // `permission_denied` until the chat was reselected.
  if (attached_session_id_ == session_id) {
    attached_session_id_.clear();
  }
  if (subscribed_requested_id_ == session_id) {
    subscribed_requested_id_.clear();
    subscribed_session_id_.clear();
  }
  // `storage_unavailable` is the recovery path's catch-up adoption, which the
  // gateway has already scheduled: a moment later the attach succeeds.
  const QString text =
      error.contains(QStringLiteral("storage_unavailable"))
          ? QStringLiteral(
                "This chat is still being restored - send again in a moment")
          : QStringLiteral("Could not open the chat: %1").arg(error);
  PromptOperation* operation = prompt_operations_.Active();
  if (operation != nullptr && operation->awaiting_attach &&
      operation->session_id == session_id) {
    operation->awaiting_attach = false;
    FailActivePromptOperation(
        text, operation->kind == PromptOperation::Kind::kPrompt &&
                  !operation->queued);
  } else {
    PublishError(text);
  }
  constexpr int kAttachRetryDelayMs = 800;
  if (error.contains(QStringLiteral("storage_unavailable")) &&
      attach_retries_ < 1) {
    ++attach_retries_;
    QTimer::singleShot(kAttachRetryDelayMs, this, [this, session_id]() {
      QString selected;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        selected = state_.selected_session_id;
      }
      if (selected != session_id || socket_ == nullptr ||
          !socket_->IsConnected()) {
        return;
      }
      RequestResume(session_id);
    });
  }
}

void ProfileWorker::SelectSession(const QString& session_id) {
  StallMonitor::Activity activity(QStringLiteral("select session"));
  if (session_id.isEmpty()) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_.selected_session_id == session_id && !state_.messages.empty()) {
      return;
    }
    if (state_.selected_session_id != session_id) {
      // Seed the background run state from the claim we are leaving. Without
      // this a stale phase completion could arrive before the gateway sends
      // another `session.info` for the old chat.
      if (!state_.selected_session_id.isEmpty()) {
        background_running_by_session_[state_.selected_session_id] =
            state_.running &&
            (state_.running_session_id.isEmpty() ||
             state_.running_session_id == state_.selected_session_id);
      }
      pinned_session_id_.clear();
      pinned_provider_.clear();
      pinned_model_.clear();
    }
    const bool switched = state_.selected_session_id != session_id;
    state_.selected_session_id = session_id;
    // A stop belongs to the chat it was pressed in; the new selection carries
    // its own claim state.
    stop_settled_ = false;
    stop_pending_ = false;
    stop_generation_ = -1;
    if (stop_settle_timer_ != nullptr) {
      stop_settle_timer_->stop();
    }
    if (switched) {
      // A generation belongs to one session. Carrying it across a switch would
      // make Stop target a claim that is not on screen. Reselecting the same
      // chat (a refresh, a project re-entry) must not forget the live claim.
      execution_generation_ = -1;
    }
    // Never let the previous chat's runtime controls leak into a placeholder
    // session that has not reached /api/sessions yet.
    state_.model.clear();
    state_.provider.clear();
    state_.reasoning_effort = QStringLiteral("medium");
    for (const SessionSummary& session : state_.sessions) {
      if (session.id == session_id) {
        state_.model = session.model;
        state_.provider = session.provider;
        if (!session.reasoning_effort.isEmpty()) {
          state_.reasoning_effort = session.reasoning_effort;
        }
        break;
      }
    }
    // A placeholder/new chat has no row yet; keep showing the profile default
    // restored from the catalog cache instead of blanking both chips.
    if (state_.model.isEmpty()) {
      state_.model = profile_model_;
    }
    if (state_.provider.isEmpty()) {
      state_.provider = profile_provider_;
    }
    state_.messages.clear();
    state_.composer_history.clear();
    state_.unread = 0;
    state_.error_text.clear();
    state_.turn_failed = false;
    state_.turn_error_text.clear();
    state_.status_text = QStringLiteral("loading");
    history_loaded_ = false;
    attached_session_id_.clear();
    subscribed_requested_id_.clear();
    subscribed_session_id_.clear();
    attach_retries_ = 0;
    runtime_session_id_.clear();
    state_.requests.clear();
    state_.todos.clear();
    state_.todo_revision = 0;
    state_.session_control_summary.clear();
    ++state_.session_control_serial;
    state_.pending_admissions.clear();
    state_.pending_authority_epoch = 0;
    state_.pending_revision = -1;
    pending_prompts_.Reset();
    pending_prompts_baseline_ready_ = false;
    admission_id_.clear();
    admission_status_.clear();
    pending_receipt_id_ = -1;
    PublishLocked();
  }
  FetchMessages(session_id);
  AttachIfForeground();
}

void ProfileWorker::SendPrompt(const QString& text) {
  SendPromptInternal(text, 0);
}

void ProfileWorker::SendPromptWithCallback(const QString& text,
                                           SteerCallback done) {
  SendPromptInternal(text, 0, {}, false, std::move(done));
}

void ProfileWorker::QueuePrompt(const QString& text) {
  SendPromptInternal(text, 0, {}, true);
}

void ProfileWorker::TrackBackgroundPrompt(const QString& task_id,
                                          const QString& session_id,
                                          const QString& verb,
                                          const QString& text) {
  if (task_id.trimmed().isEmpty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  BackgroundPrompt* prompt = UpsertBackgroundPrompt(
      &state_.background_prompts, task_id.trimmed(), session_id, verb, text,
      QDateTime::currentMSecsSinceEpoch());
  if (prompt != nullptr) {
    ++state_.background_prompt_serial;
    PublishLocked();
  }
}

void ProfileWorker::SendPromptWithAttachments(const QString& text,
                                              const QStringList& attachments) {
  SendPromptInternal(text, 0, attachments);
}

void ProfileWorker::SendPromptAt(const QString& text,
                                 qint64 rewind_before_row_id) {
  SendPromptInternal(text, rewind_before_row_id);
}

void ProfileWorker::SendPromptAtWithAttachments(
    const QString& text, qint64 rewind_before_row_id,
    const QStringList& attachments) {
  SendPromptInternal(text, rewind_before_row_id, attachments);
}

void ProfileWorker::SendPromptInternal(const QString& text,
                                       qint64 rewind_before_row_id,
                                       const QStringList& attachments,
                                       bool queued, SteerCallback done,
                                       bool after_active,
                                       bool user_row_already_appended,
                                       const QString& display_text) {
  const QString trimmed = text.trimmed();
  if (trimmed.isEmpty()) {
    if (done) {
      done(false, QStringLiteral("A prompt cannot be empty"));
    }
    return;
  }
  // A generated slash prompt is model-facing scaffolding. Keep it on the wire
  // but show the projection the gateway sent (e.g. `/skill fix the leak`).
  const QString visible =
      display_text.trimmed().isEmpty() ? trimmed : display_text.trimmed();

  QString session_id;
  bool missing_session = false;
  bool defer = false;
  bool need_new_session = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (pending_new_session_ || pending_create_id_ >= 0) {
      // New chat was pressed but the create ACK has not landed yet. Hold the
      // prompt so it can never be sent to the previous session; an edit has no
      // row to target in the new session yet, so report that instead.
      if (rewind_before_row_id > 0) {
        missing_session = true;
      } else {
        defer = true;
      }
    } else {
      session_id = state_.selected_session_id;
      if (session_id.isEmpty()) {
        // A rewind without a session is an error; otherwise hold ordinary
        // prompts until NewSession's ACK arrives.
        if (rewind_before_row_id > 0) {
          missing_session = true;
        } else {
          defer = true;
          need_new_session = true;
        }
      }
    }
    if (!defer && !missing_session) {
      if (rewind_before_row_id > 0) {
        auto target =
            std::find_if(state_.messages.begin(), state_.messages.end(),
                         [rewind_before_row_id](const ChatMessage& message) {
                           return message.role == MessageRole::kUser &&
                                  message.row_id == rewind_before_row_id;
                         });
        if (target != state_.messages.end()) {
          state_.messages.erase(target, state_.messages.end());
        }
      }
      if (!queued) {
        if (!user_row_already_appended) {
          ChatMessage message;
          message.role = MessageRole::kUser;
          message.author = QStringLiteral("You");
          message.timestamp = QDateTime::currentDateTime();
          message.raw_text = visible;
          message.blocks = ParseMarkdown(visible);
          state_.messages.push_back(std::move(message));
        }
        // The user is starting a new turn on this chat; whatever they
        // cancelled before is no longer the latest word on screen.
        stop_settled_ = false;
        stop_pending_ = false;
        BeginTurn(&state_, visible);
        NoteTurnStartedLocked(session_id, visible);
        foreground_ = true;
        state_.unread = 0;
      }
      PublishLocked();
    }
  }

  if (missing_session) {
    if (done) {
      done(false, QStringLiteral("No session is selected to edit"));
    }
    PublishError(QStringLiteral("No session is selected to edit"));
    return;
  }
  if (defer) {
    // Keep every prompt submitted before session.create succeeds, in order.
    // The old single pending slot silently dropped all but the last one.
    deferred_prompts_.push_back(
        DeferredPrompt{trimmed, visible, queued, attachments, std::move(done)});
    if (need_new_session) {
      NewSession();
    }
    return;
  }

  PromptOperation operation;
  operation.kind = PromptOperation::Kind::kPrompt;
  operation.session_id = session_id;
  operation.text = trimmed;
  operation.display_text = visible;
  operation.rewind_before_row_id = rewind_before_row_id;
  operation.queued = queued;
  operation.attachments = attachments;
  operation.user_row_already_appended = user_row_already_appended;
  operation.done = std::move(done);
  if (after_active) {
    prompt_operations_.PushAfterActive(std::move(operation));
  } else {
    prompt_operations_.PushBack(std::move(operation));
  }
  StartNextPromptOperation();
}

void ProfileWorker::StartNextPromptOperation() {
  if (shutting_down_ || prompt_operations_.active() ||
      !prompt_operations_.BeginNext()) {
    return;
  }
  if (socket_ == nullptr || !socket_->IsConnected()) {
    const QString error = QStringLiteral("Gateway socket is not connected");
    std::vector<SteerCallback> callbacks;
    QStringList local_bubbles;
    bool ends_turn = false;
    while (true) {
      PromptOperation* operation = prompt_operations_.Active();
      if (operation == nullptr) {
        if (!prompt_operations_.BeginNext()) {
          break;
        }
        operation = prompt_operations_.Active();
      }
      if (operation == nullptr) {
        break;
      }
      ends_turn =
          ends_turn || (operation->kind == PromptOperation::Kind::kPrompt &&
                        !operation->queued);
      if (operation->done) {
        callbacks.push_back(std::move(operation->done));
      }
      if (!operation->local_bubble_id.isEmpty()) {
        local_bubbles.push_back(operation->local_bubble_id);
      }
      prompt_operations_.FinishActive();
    }
    prompt_operations_.Clear();
    if (!local_bubbles.isEmpty()) {
      std::lock_guard<std::mutex> lock(mutex_);
      for (const QString& id : local_bubbles) {
        RemoveLocalPromptBubbleLocked(id);
      }
    }
    for (SteerCallback& done : callbacks) {
      done(false, error);
    }
    PublishError(error, ends_turn);
    return;
  }

  PromptOperation* operation = prompt_operations_.Active();
  if (operation == nullptr) {
    return;
  }
  if (!operation->attachments.isEmpty()) {
    SendActivePromptAttachments();
    return;
  }
  SubmitActivePromptOperation();
}

void ProfileWorker::SendActivePromptAttachments() {
  PromptOperation* operation = prompt_operations_.Active();
  if (operation == nullptr) {
    return;
  }
  if (socket_ == nullptr || !socket_->IsConnected()) {
    FailActivePromptOperation(QStringLiteral("Gateway socket is not connected"),
                              false);
    return;
  }
  operation->attachment_requests.clear();
  operation->attachment_refs.clear();
  operation->attachment_errors.clear();
  for (int index = 0; index < operation->attachments.size(); ++index) {
    const QString& path = operation->attachments[index];
    if (path.trimmed().isEmpty()) {
      continue;
    }
    const QString method = AttachmentAttachMethod(path);
    const int id = socket_->RequestRpc(
        method, BuildAttachmentAttachParams(path, operation->session_id));
    if (id >= 0) {
      operation->attachment_requests[id] =
          PromptOperation::AttachmentRequest{index, method, path};
    } else {
      operation->attachment_errors.append(
          QStringLiteral("%1: could not queue the attachment")
              .arg(QFileInfo(path).fileName()));
    }
  }
  // No attachment verb could be sent: keep the text and submit it without
  // inline tickets rather than dropping the prompt.
  if (operation->attachment_requests.empty()) {
    SubmitActivePromptOperation();
  }
}

void ProfileWorker::SubmitActivePromptOperation() {
  PromptOperation* operation = prompt_operations_.Active();
  if (operation == nullptr) {
    return;
  }
  if (!operation->attachment_errors.isEmpty()) {
    Note(QStringLiteral("Attachment warning: %1")
             .arg(operation->attachment_errors.join(QStringLiteral("; "))));
  }
  if (!operation->attachment_refs_applied) {
    QStringList refs;
    for (int index = 0; index < operation->attachments.size(); ++index) {
      const auto it = operation->attachment_refs.find(index);
      if (it != operation->attachment_refs.end()) {
        refs.append(it->second);
      }
    }
    operation->text = ComposePromptWithAttachmentRefs(operation->text, refs);
    operation->attachment_refs_applied = true;
  }
  if (socket_ == nullptr || !socket_->IsConnected()) {
    FailActivePromptOperation(
        QStringLiteral("Gateway socket is not connected"),
        operation->kind == PromptOperation::Kind::kPrompt &&
            !operation->queued);
    return;
  }

  // A connection the gateway has not subscribed to the chat refuses a submit
  // with the bare code `permission_denied`, and the subscription only exists
  // once a `session.resume` answers. A send that beat that answer (a fast Enter
  // after opening a chat, a reconnect, an attach the gateway refused for a
  // catch-up it had already scheduled) is held here and released by the answer
  // instead of failing, so the code never reaches the status bar.
  if (subscribed_session_id_.isEmpty() ||
      subscribed_requested_id_ != operation->session_id) {
    operation->awaiting_attach = true;
    if (attached_session_id_ != operation->session_id) {
      RequestResume(operation->session_id);
    }
    return;
  }
  // The id the gateway filed this chat's subscription under: a compaction hands
  // the same conversation a fresh runtime id, and a frame naming the older one
  // belongs to a chat this connection is not attached to.
  const QString wire_session_id = subscribed_session_id_;

  if (operation->kind == PromptOperation::Kind::kSteer) {
    const int id = socket_->SteerSession(wire_session_id, operation->text,
                                         operation->execution_generation);
    if (id < 0) {
      FailActivePromptOperation(QStringLiteral("gateway is not connected"),
                                false);
      return;
    }
    operation->request_id = id;
    return;
  }

  if (operation->rewind_before_row_id > 0 && !operation->rewind_done) {
    // The cut travels first: a prompt submitted beside a retired truncation
    // parameter set would be refused, and submitting before the rewind would
    // stack the new turn on the history it was meant to replace.
    StartActivePromptRewind();
    return;
  }
  qInfo("send session=%.12s chars=%lld rewind_row=%lld queued=%d",
        qUtf8Printable(wire_session_id),
        static_cast<qint64>(operation->text.size()),
        operation->rewind_before_row_id, operation->queued ? 1 : 0);
  const int id =
      socket_->SendPrompt(wire_session_id, operation->text, operation->queued);
  if (id < 0) {
    FailActivePromptOperation(QStringLiteral("Could not submit the prompt"),
                              !operation->queued);
    return;
  }
  operation->request_id = id;
}

void ProfileWorker::StartActivePromptRewind() {
  PromptOperation* operation = prompt_operations_.Active();
  if (operation == nullptr) {
    return;
  }
  int revision = 0;
  int generation = -1;
  if (socket_ == nullptr || !socket_->IsConnected() ||
      !FetchMutationFence(operation->session_id, &revision, &generation)) {
    FailActivePromptOperation(
        QStringLiteral("Could not rewind the chat to your message"), true);
    return;
  }
  const int id = socket_->RewindSession(operation->session_id,
                                        operation->rewind_before_row_id,
                                        revision, generation);
  if (id < 0) {
    FailActivePromptOperation(
        QStringLiteral("Could not rewind the chat to your message"), true);
    return;
  }
  operation->rewind_request_id = id;
  qInfo("rewind profile=%s row=%lld revision=%d generation=%d",
        qUtf8Printable(name_), operation->rewind_before_row_id, revision,
        generation);
}

void ProfileWorker::FailActivePromptOperation(const QString& error,
                                              bool ends_turn) {
  PromptOperation* operation = prompt_operations_.Active();
  if (operation == nullptr) {
    return;
  }
  const QString local_bubble_id = operation->local_bubble_id;
  SteerCallback done = std::move(operation->done);
  if (done) {
    done(false, error);
  }
  if (!local_bubble_id.isEmpty()) {
    std::lock_guard<std::mutex> lock(mutex_);
    RemoveLocalPromptBubbleLocked(local_bubble_id);
  }
  PublishError(error, ends_turn);
  FinishActivePromptOperation();
  StartNextPromptOperation();
}

void ProfileWorker::FinishActivePromptOperation() {
  prompt_operations_.FinishActive();
}

bool ProfileWorker::HandleActivePromptResponse(int id,
                                               const QJsonObject& result,
                                               const QString& error) {
  PromptOperation* operation = prompt_operations_.Active();
  if (operation == nullptr) {
    return false;
  }

  if (operation->kind == PromptOperation::Kind::kSteer) {
    if (id != operation->request_id) {
      return false;
    }
    const QString text = operation->text;
    const QString local_bubble_id = operation->local_bubble_id;
    SteerCallback done = std::move(operation->done);
    auto finish = [&done](bool ok, const QString& message) {
      if (done) {
        done(ok, message);
      }
    };
    const QString status = result.value(QStringLiteral("status")).toString();
    const bool delivered =
        result.value(QStringLiteral("delivered")).toBool(true);
    const bool queued = status == QStringLiteral("queued");
    if (!error.isEmpty()) {
      // Never replay failed steer input as a fresh prompt: the gateway may
      // have delivered it despite the error, and a failure is not consent to
      // start a new turn.
      if (error.contains(QStringLiteral("stale_generation"))) {
        execution_generation_ = -1;
      }
      Note(QStringLiteral("steer failed: %1").arg(error));
      if (!local_bubble_id.isEmpty()) {
        std::lock_guard<std::mutex> lock(mutex_);
        RemoveLocalPromptBubbleLocked(local_bubble_id);
      }
      qInfo("steer result profile=%s status=%s error=%s", qUtf8Printable(name_),
            qUtf8Printable(status), qUtf8Printable(error));
      finish(false, error);
      FinishActivePromptOperation();
      StartNextPromptOperation();
      return true;
    }
    if (!queued) {
      // The claim was already gone (a turn that finished between our snapshot
      // and the request): keep the words, deliver them as the next prompt.
      execution_generation_ = -1;
      bool bubble_present = false;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        bubble_present = HasLocalPromptBubbleLocked(local_bubble_id);
      }
      Note(
          QStringLiteral("Steer: the turn had already finished, so the text "
                         "was sent as a new prompt"));
      SendPromptInternal(text, 0, {}, false, {}, true, bubble_present);
      qInfo("steer fallback profile=%s status=%s delivered=%d",
            qUtf8Printable(name_), qUtf8Printable(status), delivered ? 1 : 0);
      finish(true, QStringLiteral("sent as a new prompt"));
      FinishActivePromptOperation();
      StartNextPromptOperation();
      return true;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      // The optimistic steer row is normally already in place. If a history
      // reload replaced the transcript while the request was in flight, add
      // the accepted words back rather than losing them.
      if (state_.selected_session_id == operation->session_id &&
          !HasLocalPromptBubbleLocked(local_bubble_id)) {
        AppendUserPromptLocked(text, local_bubble_id, false);
        PublishLocked();
      }
    }
    Note(
        QStringLiteral("Steer queued — the model reads it after the current "
                       "tool call"));
    qInfo("steer result profile=%s status=%s error=%s", qUtf8Printable(name_),
          qUtf8Printable(status), qUtf8Printable(error));
    qInfo("steer profile=%s text=%s", qUtf8Printable(name_),
          qUtf8Printable(text));
    finish(true, QString());
    FinishActivePromptOperation();
    StartNextPromptOperation();
    return true;
  }

  const auto attachment_request = operation->attachment_requests.find(id);
  if (attachment_request != operation->attachment_requests.end()) {
    const PromptOperation::AttachmentRequest request =
        attachment_request->second;
    operation->attachment_requests.erase(attachment_request);
    if (!AttachmentResultSucceeded(result, error)) {
      const QString failure =
          error.trimmed().isEmpty()
              ? result.value(QStringLiteral("message"))
                    .toString(QStringLiteral("attachment was refused"))
              : error.trimmed();
      const QString retry_method = AttachmentRetryMethod(request.method);
      if (!retry_method.isEmpty() && socket_ != nullptr &&
          socket_->IsConnected()) {
        const int retry = socket_->RequestRpc(
            retry_method,
            BuildAttachmentAttachParams(request.path, operation->session_id));
        if (retry >= 0) {
          operation->attachment_requests[retry] =
              PromptOperation::AttachmentRequest{request.index, retry_method,
                                                 request.path};
          qInfo("profile %s: %s fell back to %s: %s", qUtf8Printable(name_),
                qUtf8Printable(request.method), qUtf8Printable(retry_method),
                qUtf8Printable(failure));
          return true;
        }
      }
      const QString label = QFileInfo(request.path).fileName();
      operation->attachment_errors.append(
          QStringLiteral("%1: %2").arg(label, failure));
      qWarning("profile %s: attachment %s failed: %s", qUtf8Printable(name_),
               qUtf8Printable(request.method), qUtf8Printable(failure));
    } else if (request.method == QStringLiteral("file.attach")) {
      const QString ref = AttachmentRefFromResult(result);
      if (ref.isEmpty()) {
        operation->attachment_errors.append(
            QStringLiteral("%1: gateway returned no file reference")
                .arg(QFileInfo(request.path).fileName()));
      } else {
        operation->attachment_refs[request.index] = ref;
      }
    }
    if (operation->attachment_requests.empty()) {
      SubmitActivePromptOperation();
    }
    return true;
  }

  if (operation->rewind_request_id >= 0 && id == operation->rewind_request_id) {
    operation->rewind_request_id = -1;
    const QString session_id = operation->session_id;
    if (!error.isEmpty()) {
      // A lost race names the counters that won. Re-aim once against them
      // rather than leaving the edit unsent.
      const QJsonObject data = result.value(QStringLiteral("data")).toObject();
      if (!operation->rewind_retried &&
          (error.contains(QStringLiteral("revision_conflict")) ||
           error.contains(QStringLiteral("stale_generation"))) &&
          data.contains(QStringLiteral("revision"))) {
        operation->rewind_retried = true;
        const int revision = data.value(QStringLiteral("revision")).toInt();
        const int generation =
            data.value(QStringLiteral("execution_generation")).toInt(-1);
        const int retry = socket_ == nullptr
                              ? -1
                              : socket_->RewindSession(
                                    session_id, operation->rewind_before_row_id,
                                    revision, generation);
        if (retry >= 0) {
          operation->rewind_request_id = retry;
          qInfo("rewind retry profile=%s revision=%d generation=%d",
                qUtf8Printable(name_), revision, generation);
          return true;
        }
      }
      FailActivePromptOperation(error, !operation->queued);
      // The optimistic cut already erased rows the gateway still holds; load
      // them back so the transcript matches the session again.
      FetchMessages(session_id);
      return true;
    }
    operation->rewind_done = true;
    qInfo("rewound profile=%s row=%lld", qUtf8Printable(name_),
          operation->rewind_before_row_id);
    SubmitActivePromptOperation();
    return true;
  }

  if (id != operation->request_id) {
    return false;
  }
  const bool queued = operation->queued;
  SteerCallback done = std::move(operation->done);
  if (!error.isEmpty()) {
    if (done) {
      done(false, error);
    }
    // A rejected run-after admission must not end the turn that is already
    // running. Only a normal prompt submit owns the turn it starts.
    PublishError(error, !queued);
    FinishActivePromptOperation();
    StartNextPromptOperation();
    return true;
  }
  // prompt.submit returns an admission receipt. Keep it so a reconnect can
  // ask whether the turn started, finished, or was lost.
  admission_id_ = result.value(QStringLiteral("admission_id")).toString();
  admission_status_ = result.value(QStringLiteral("status")).toString();
  // A normal send already appended its user row optimistically. Mark its
  // admission as surfaced so the queued -> started transition does not add a
  // second bubble. Queued sends have no user row yet, so they stay
  // announceable and appear exactly when the gateway starts them.
  if (!queued && !admission_id_.isEmpty()) {
    pending_prompts_.ClaimAnnouncement(admission_id_);
  }
  // A cancel-then-send (Inject) can interrupt the old generation and start a
  // queued one on a freshly re-bound subscription. Re-attach after every
  // submit so the stream follows the new turn and replays anything the old
  // subscription missed.
  attached_session_id_.clear();
  AttachIfForeground();
  if (done) {
    done(true, QString());
  }
  FinishActivePromptOperation();
  StartNextPromptOperation();
  return true;
}

void ProfileWorker::FlushDeferredPrompts() {
  std::deque<DeferredPrompt> deferred = std::move(deferred_prompts_);
  deferred_prompts_.clear();
  for (DeferredPrompt& prompt : deferred) {
    if (prompt.text.trimmed().isEmpty()) {
      if (prompt.done) {
        prompt.done(false, QStringLiteral("A prompt cannot be empty"));
      }
      continue;
    }
    SendPromptInternal(prompt.text, 0, prompt.attachments, prompt.queued,
                       std::move(prompt.done), false, false,
                       prompt.display_text);
  }
}

void ProfileWorker::FailDeferredPrompts(const QString& error) {
  std::deque<DeferredPrompt> deferred = std::move(deferred_prompts_);
  deferred_prompts_.clear();
  for (DeferredPrompt& prompt : deferred) {
    if (prompt.done) {
      prompt.done(false, error);
    }
  }
}

void ProfileWorker::NewSession() { NewSessionInDir(QString()); }

void ProfileWorker::NewSessionInDir(const QString& cwd,
                                    const QString& project_id) {
  if (socket_ == nullptr || !socket_->IsConnected()) {
    // A New chat pressed while the socket is still dialing waits for the
    // connection instead of failing the gesture.
    pending_new_session_ = true;
    pending_new_session_cwd_ = cwd;
    pending_new_session_project_id_ = project_id;
    std::lock_guard<std::mutex> lock(mutex_);
    state_.status_text = QStringLiteral("waiting for gateway");
    PublishLocked();
    return;
  }
  pending_create_project_id_ = project_id;
  pending_create_cwd_ = cwd;
  // A model picked in the fresh-chat composer has no session to be applied to
  // yet, and the create is the only request that can carry it: without it the
  // first turn runs on the profile default while the composer shows the pick.
  // Only a pick with no session behind it is fresh: a pin left on the chat the
  // reader is leaving is that chat's override, not the new chat's.
  QString pinned_provider;
  QString pinned_model;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (CarryFreshChatModelPin(pinned_session_id_, pinned_model_)) {
      pinned_provider = pinned_provider_;
      pinned_model = pinned_model_;
    } else {
      pinned_session_id_.clear();
      pinned_provider_.clear();
      pinned_model_.clear();
      // Show the profile default while the create is in flight instead of
      // leaving the previous chat's model on the composer chip.
      state_.provider = profile_provider_;
      state_.model = profile_model_;
      state_.reasoning_effort = QStringLiteral("medium");
    }
    state_.status_text = QStringLiteral("creating session");
    PublishLocked();
  }
  pending_create_id_ =
      socket_->CreateSession(QString(), cwd, pinned_provider, pinned_model);
  if (pending_create_id_ < 0) {
    pending_create_project_id_.clear();
    pending_create_cwd_.clear();
    FailDeferredPrompts(QStringLiteral("Could not request a new session"));
    PublishError(QStringLiteral("Could not request a new session"));
    return;
  }
}

void ProfileWorker::NoteStopRequested(const QString& session_id) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!session_id.isEmpty() && !state_.selected_session_id.isEmpty() &&
        session_id != state_.selected_session_id) {
      return;
    }
    state_.status_text = QStringLiteral("stopping");
    note_stop_pending_locked();
    PublishLocked();
  }
}

void ProfileWorker::note_stop_pending_locked() {
  stop_session_id_ = state_.selected_session_id;
  stop_generation_ = execution_generation_;
  stop_pending_ = true;
  stop_settled_ = false;
  if (stop_settle_timer_ != nullptr) {
    stop_settle_timer_->start();
  }
}

void ProfileWorker::Interrupt() {
  QString session_id;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    session_id = state_.selected_session_id;
    state_.status_text = QStringLiteral("stopping");
    note_stop_pending_locked();
    PublishLocked();
  }
  if (!session_id.isEmpty() && socket_ != nullptr && socket_->IsConnected()) {
    const int request_id =
        socket_->InterruptSession(session_id, execution_generation_);
    if (request_id >= 0) {
      pending_interrupts_.insert(request_id);
    }
  }
}

void ProfileWorker::Stop() {
  QString session_id;
  int generation = -1;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    session_id = state_.selected_session_id;
    generation = execution_generation_;
    state_.status_text = QStringLiteral("stopping");
    note_stop_pending_locked();
    PublishLocked();
  }
  if (session_id.isEmpty() || socket_ == nullptr || !socket_->IsConnected()) {
    return;
  }
  for (const GatewayCall& call :
       BuildSessionStopCalls(session_id, generation)) {
    const int request_id = socket_->RequestRpc(call.method, call.params);
    if (call.method == QStringLiteral("session.interrupt") && request_id >= 0) {
      pending_interrupts_.insert(request_id);
    }
  }
}

void ProfileWorker::SettleStop(const QString& session_id) {
  if (shutting_down_) {
    return;
  }
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  int settled_generation = -1;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_settle_timer_ != nullptr) {
      stop_settle_timer_->stop();
    }
    if (stop_settled_) {
      return;
    }
    if (!std::exchange(stop_pending_, false)) {
      // The user started a new turn (or switched chats) after the stop: this
      // late answer is about work they already moved on from.
      return;
    }
    if (!session_id.isEmpty() && !state_.selected_session_id.isEmpty() &&
        session_id != state_.selected_session_id) {
      // The user moved to another chat. Its own events settle it; settling
      // here would blank the running claim of a chat that never stopped.
      return;
    }
    if (!state_.running && state_.status_text != QStringLiteral("stopping")) {
      // The turn ended between the click and this answer: nothing to cancel.
      return;
    }
    // The claim may belong to a chat running in the background while the user
    // watches another. Stopping that chat must not blank the background turn's
    // row, so only the on-screen claim is cancelled here.
    const bool claim_on_screen =
        state_.running_session_id.isEmpty() ||
        state_.running_session_id == state_.selected_session_id;
    for (ChatMessage& message : state_.messages) {
      message.streaming = false;
      message.reasoning_streaming = false;
    }
    if (claim_on_screen) {
      // A `started` admission for this chat was the claim the stop cancelled.
      // It is terminal on the gateway from here on, and keeping the row would
      // let the next between-phase snapshot re-arm `running`.
      state_.pending_admissions.erase(
          std::remove_if(state_.pending_admissions.begin(),
                         state_.pending_admissions.end(),
                         [](const PendingAdmission& admission) {
                           return admission.status ==
                                      QStringLiteral("started") &&
                                  !admission.steering;
                         }),
          state_.pending_admissions.end());
      state_.running = false;
      state_.running_session_id.clear();
      state_.requests.clear();
      admission_id_.clear();
      admission_status_.clear();
      pending_receipt_id_ = -1;
      // Nothing may steer/interrupt the claim that just ended.
      execution_generation_ = -1;
    }
    state_.status_text = QStringLiteral("stopped");
    // The user cancelled: an interrupted turn is not a failure to report.
    state_.turn_failed = false;
    state_.turn_error_text.clear();
    state_.error_text.clear();
    stop_settled_ = true;
    settled_generation = stop_generation_;
    last_event_ms_ = now;
    PublishLocked();
  }
  qInfo("stop settled profile=%s session=%.12s generation=%d",
        qUtf8Printable(name_), qUtf8Printable(session_id), settled_generation);
}

void ProfileWorker::Refresh() {
  StallMonitor::Activity activity(QStringLiteral("refresh"));
  if (shutting_down_ || http_ == nullptr) {
    return;
  }
  FetchSessions();
  // The inbox is a small DB read, but it is not part of the session list: give
  // it its own one-minute tick so the unread badge cannot drift.
  {
    const qint64 now_ms = QDateTime::currentMSecsSinceEpoch();
    if (now_ms >= inbox_refresh_due_ms_) {
      inbox_refresh_due_ms_ = now_ms + 60000;
      FetchInbox();
    }
  }
  // The socket event stream is the fast path, but a dropped/detached stream
  // used to freeze the visible turn forever: the 700 ms post-turn refresh is
  // the only history read, and it may race the prompt commit. Reconcile a
  // running foreground session when no event has arrived for a while. The
  // history page is authoritative, so this also recovers turns that started
  // during an Inject cancel/resubmit.
  QString selected;
  bool stale = false;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    selected = state_.selected_session_id;
    stale = foreground_ && history_loaded_ && state_.running &&
            !selected.isEmpty() && last_event_ms_ > 0 &&
            now - last_event_ms_ > 15000;
    if (stale) {
      last_event_ms_ = now;
    }
  }
  if (stale) {
    qInfo("profile %s: reconciling stalled session=%s", qUtf8Printable(name_),
          qUtf8Printable(selected));
    FetchMessages(selected);
    // Re-attach as well: the REST page repairs durable rows, while resume
    // re-delivers the event ring and reports `running`/pending so the spinner
    // and queued rows converge even if the old subscription went silent.
    if (socket_ != nullptr && socket_->IsConnected()) {
      RequestResume(selected);
    }
  }
  // A submit is held until the attach it needs answers. The answer can be lost
  // with the socket still up (a gateway that dropped the request), and nothing
  // else would ask again: re-issue it here rather than leave the composer
  // waiting on a reply that is never coming. This poll runs every 60 ms, so the
  // retry is spaced out and counted: asking on every tick would trade one
  // request storm for another, and an attach that keeps failing is a failure to
  // report rather than something to keep asking about.
  if (PromptOperation* operation = prompt_operations_.Active();
      operation != nullptr && operation->awaiting_attach &&
      socket_ != nullptr && socket_->IsConnected() &&
      now - attach_requested_ms_ > kAttachRetryIntervalMs) {
    if (attach_retries_ >= kAttachRetryLimit) {
      const QString session_id = operation->session_id;
      operation->awaiting_attach = false;
      qInfo("profile %s: giving up the attach to %.12s after %d tries",
            qUtf8Printable(name_), qUtf8Printable(session_id), attach_retries_);
      attached_session_id_.clear();
      FailActivePromptOperation(
          QStringLiteral("Could not open the chat: the gateway is not "
                         "answering its attach"),
          operation->kind == PromptOperation::Kind::kPrompt &&
              !operation->queued);
    } else {
      ++attach_retries_;
      qInfo("profile %s: re-attaching %.12s for a held submit (try %d)",
            qUtf8Printable(name_), qUtf8Printable(operation->session_id),
            attach_retries_);
      attached_session_id_.clear();
      RequestResume(operation->session_id);
    }
  }
}

void ProfileWorker::LoadCachedState() {
  StallMonitor::Activity activity(QStringLiteral("load cached state"));
  // Reading and parsing the workspace cache takes seconds on a profile with a
  // long transcript, and it used to happen on this thread before the socket
  // was even open: the chat sat blank while a file it was about to replace was
  // parsed. The parse runs on the pool and lands here as a call.
  auto cache = std::make_shared<CachedSessionState>();
  const QString profile = name_;
  RunBackgroundTask<bool>(
      this,
      [cache, profile]() { return LoadSessionCache(profile, cache.get()); },
      [this, cache](bool loaded) {
        if (loaded && !shutting_down_) {
          ApplyCachedState(*cache);
        }
      });
}

void ProfileWorker::LoadCachedModelCatalog() {
  auto cache = std::make_shared<CachedModelCatalogState>();
  const QString profile = name_;
  RunBackgroundTask<bool>(
      this,
      [cache, profile]() {
        return LoadModelCatalogCache(profile, cache.get());
      },
      [this, cache](bool loaded) {
        if (!loaded || shutting_down_) {
          return;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        // A live /api/model/options answer is newer than the disk cache.
        if (models_loaded_ || !state_.model_providers.empty()) {
          return;
        }
        state_.model_providers = cache->providers;
        if (cache->model_catalog_serial > 0) {
          state_.model_catalog_serial = cache->model_catalog_serial;
        }
        if (cache->models_loaded) {
          models_loaded_ = true;
        }
        if (profile_provider_.isEmpty()) {
          profile_provider_ = cache->profile_provider;
        }
        if (profile_model_.isEmpty()) {
          profile_model_ = cache->profile_model;
        }
        if (state_.model.isEmpty()) {
          state_.model = profile_model_;
        }
        if (state_.provider.isEmpty()) {
          state_.provider = profile_provider_;
        }
        PublishLocked();
      });
}

void ProfileWorker::ApplyCachedState(CachedSessionState& cache) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    // The gateway may have answered while the file was being read; live state
    // replaces the cache, never the other way round.
    if (history_loaded_ || state_.connected || !state_.sessions.empty()) {
      return;
    }
  }
  if (cache.sessions.empty() && cache.messages.empty() &&
      cache.selected_session_id.isEmpty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  state_.sessions = std::move(cache.sessions);
  state_.selected_session_id = std::move(cache.selected_session_id);
  state_.messages = std::move(cache.messages);
  state_.today_count = 0;
  for (const SessionSummary& session : state_.sessions) {
    if (!IsToday(session.last_active_secs)) {
      break;
    }
    ++state_.today_count;
  }
  for (const SessionSummary& session : state_.sessions) {
    if (session.id == state_.selected_session_id) {
      state_.model = session.model;
      state_.provider = session.provider;
      state_.reasoning_effort = session.reasoning_effort.isEmpty()
                                    ? QStringLiteral("medium")
                                    : session.reasoning_effort;
      break;
    }
  }
  state_.connected = false;
  state_.gateway_ready = false;
  state_.running = false;
  state_.status_text = QStringLiteral("syncing");
  state_.error_text.clear();
  state_.turn_failed = false;
  state_.turn_error_text.clear();
  // Keep history_loaded_ false: the gateway REST page is still authoritative
  // and will replace this snapshot as soon as the worker reaches it.
  history_loaded_ = false;
  PublishLocked();
}

void ProfileWorker::FlushSessionCache() {
  StallMonitor::Activity activity(QStringLiteral("flush session cache"));
  auto cache = std::make_shared<CachedSessionState>();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!cache_dirty_) {
      return;
    }
    cache_dirty_ = false;
    if (state_.sessions.empty() && state_.messages.empty() &&
        state_.selected_session_id.isEmpty()) {
      return;
    }
    // One save at a time: two writers racing on the same file would leave the
    // QSaveFile rotation to decide which snapshot survives.
    if (cache_save_running_) {
      cache_dirty_ = true;
      return;
    }
    cache_save_running_ = true;
    cache->profile = name_;
    cache->selected_session_id = state_.selected_session_id;
    cache->sessions = state_.sessions;
    cache->messages = state_.messages;
  }
  // The snapshot is copied under the lock and written on the pool: a
  // transcript of a few thousand messages is a megabyte of JSON, and building
  // and writing it here stalled the socket that was streaming the next one.
  RunBackgroundTask<QString>(
      this,
      [cache]() {
        QString error;
        SaveSessionCache(*cache, &error);
        return error;
      },
      [this](QString error) {
        {
          std::lock_guard<std::mutex> lock(mutex_);
          cache_save_running_ = false;
        }
        if (!error.isEmpty() && !shutting_down_) {
          qWarning("profile %s: session cache: %s", qUtf8Printable(name_),
                   qUtf8Printable(error));
        }
        if (cache_dirty_ && !shutting_down_) {
          FlushSessionCache();
        }
      });
}

namespace {

// One session row as the list route projects it. Shared by the paged
// session fetch, which parses every page the same way.
std::vector<SessionSummary> ParseSessionRows(const QJsonArray& rows) {
  std::vector<SessionSummary> parsed;
  parsed.reserve(static_cast<std::size_t>(rows.size()));
  for (const QJsonValue& value : rows) {
    const QJsonObject row = value.toObject();
    SessionSummary session;
    session.id = row.value(QStringLiteral("id")).toString();
    session.title = SessionTitle(row);
    session.preview = row.value(QStringLiteral("preview")).toString();
    session.source = row.value(QStringLiteral("source")).toString();
    session.cwd = row.value(QStringLiteral("cwd")).toString();
    session.model = row.value(QStringLiteral("model")).toString();
    session.provider = row.value(QStringLiteral("provider")).toString();
    session.reasoning_effort =
        row.value(QStringLiteral("reasoning_effort")).toString();
    session.started_at_secs =
        static_cast<qint64>(row.value(QStringLiteral("started_at")).toDouble());
    session.last_active_secs = static_cast<qint64>(
        row.value(QStringLiteral("last_active")).toDouble());
    session.message_count = row.value(QStringLiteral("message_count")).toInt();
    session.pinned = row.value(QStringLiteral("pinned")).toBool();
    session.archived = row.value(QStringLiteral("archived")).toBool();
    session.unread = row.value(QStringLiteral("unread")).toBool();
    session.parent_session_id =
        row.value(QStringLiteral("parent_session_id")).toString();
    session.branched_from =
        row.value(QStringLiteral("_branched_from")).toString();
    session.reset_from = row.value(QStringLiteral("_reset_from")).toString();
    session.continuation_kind =
        row.value(QStringLiteral("continuation_kind")).toString();
    session.revision = row.value(QStringLiteral("runtime_revision")).toInt();
    if (!session.id.isEmpty()) {
      parsed.push_back(std::move(session));
    }
  }
  return parsed;
}

}  // namespace

// State of one paged session-list read. The pages are chained through posted
// calls, so nothing on this stack is still alive when the last one lands.
struct ProfileWorker::SessionFetch {
  std::vector<SessionSummary> sessions;
  std::set<QString> seen_ids;
  int total = 0;
  int page_limit = 0;
  QString selection_at_entry;
};

void ProfileWorker::FetchSessions(bool full) {
  StallMonitor::Activity activity(QStringLiteral("fetch sessions"));
  if (shutting_down_ || http_ == nullptr) {
    return;
  }

  // The list is paged, and each page used to park this thread on a semaphore:
  // the worker stopped reading its socket for the length of a `session.list`,
  // which is most of a second on a busy gateway. Pages are chained through
  // posted calls instead, so the thread keeps its loop while the list loads.
  auto fetch = std::make_shared<SessionFetch>();
  fetch->page_limit =
      full || foreground_ ? kSessionFetchLimit : kSessionFetchPageSize;
  // A queued `SelectSession` can land between two pages. Remember which chat
  // this fetch answered for so the apply step cannot overrule a newer pick.
  {
    std::lock_guard<std::mutex> lock(mutex_);
    fetch->selection_at_entry = state_.selected_session_id;
  }
  FetchSessionPage(fetch, 0);
}

void ProfileWorker::FetchSessionPage(const std::shared_ptr<SessionFetch>& fetch,
                                     int offset) {
  if (shutting_down_ || http_ == nullptr) {
    return;
  }
  http_->GetJsonAsync(
      QStringLiteral("/api/sessions?limit=%1&offset=%2&order=recent"
                     "&exclude_sources=acp,cron,kanban,oneshot,subagent,tool")
          .arg(kSessionFetchPageSize)
          .arg(offset),
      this, [this, fetch, offset](const GatewayHttp::Reply& reply) {
        if (shutting_down_) {
          return;
        }
        if (!reply.ok) {
          if (offset == 0) {
            PublishError(reply.error);
            return;
          }
          qWarning("profile %s: session page %d: %s", qUtf8Printable(name_),
                   offset, qUtf8Printable(reply.error));
          ApplySessionFetch(fetch);
          return;
        }
        const QJsonObject page = reply.document.object();
        if (offset == 0) {
          fetch->total = page.value(QStringLiteral("total")).toInt();
        }
        const QJsonArray rows =
            page.value(QStringLiteral("sessions")).toArray();
        for (SessionSummary& session : ParseSessionRows(rows)) {
          if (fetch->seen_ids.insert(session.id).second) {
            fetch->sessions.push_back(std::move(session));
          }
        }
        const bool short_page = rows.size() < kSessionFetchPageSize;
        const bool have_everything =
            fetch->total > 0 &&
            static_cast<int>(fetch->sessions.size()) >= fetch->total;
        if (rows.isEmpty() || short_page || have_everything ||
            offset + kSessionFetchPageSize >= fetch->page_limit) {
          ApplySessionFetch(fetch);
          return;
        }
        FetchSessionPage(fetch, offset + kSessionFetchPageSize);
      });
}

void ProfileWorker::ApplySessionFetch(
    const std::shared_ptr<SessionFetch>& fetch) {
  std::vector<SessionSummary> sessions = std::move(fetch->sessions);
  QString fetch_session_id;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    // /api/sessions carries the model but not the session's provider or
    // reasoning effort. Keep the cached/live values for rows where the list
    // leaves them empty; otherwise every 10 s poll would blank the composer.
    std::map<QString, SessionSummary> previous_sessions;
    for (const SessionSummary& session : state_.sessions) {
      previous_sessions.emplace(session.id, session);
    }
    for (SessionSummary& session : sessions) {
      const auto previous = previous_sessions.find(session.id);
      if (previous == previous_sessions.end()) {
        continue;
      }
      if (session.model.isEmpty()) {
        session.model = previous->second.model;
      }
      if (session.provider.isEmpty()) {
        session.provider = previous->second.provider;
      }
      if (session.reasoning_effort.isEmpty()) {
        session.reasoning_effort = previous->second.reasoning_effort;
      }
      if (session.project_id.isEmpty()) {
        session.project_id = previous->second.project_id;
      }
    }
    // The worker polls sessions every 10 s. Publishing an identical list used
    // to bump the global revision, which rebuilt every visible page and reset
    // scroll positions. Only publish actual changes.
    bool changed = !SessionsEqual(state_.sessions, sessions);
    const QString previous_selection = state_.selected_session_id;
    const QString previous_model = state_.model;
    const QString previous_provider = state_.provider;
    const QString previous_reasoning = state_.reasoning_effort;
    const bool previous_connected = state_.connected;
    const QString previous_status = state_.status_text;
    const int previous_today = state_.today_count;
    state_.sessions = std::move(sessions);
    state_.today_count = 0;
    for (const SessionSummary& session : state_.sessions) {
      if (!IsToday(session.last_active_secs)) {
        break;
      }
      ++state_.today_count;
    }

    bool selected_exists = false;
    for (const SessionSummary& session : state_.sessions) {
      if (session.id == state_.selected_session_id) {
        selected_exists = true;
        break;
      }
    }
    // A pick made while the list was in flight already drives its own
    // transcript fetch; falling back to the newest row here would replace the
    // chat the reader just chose with someone else's conversation.
    const bool selection_moved =
        state_.selected_session_id != fetch->selection_at_entry;
    // This list is paged and source-filtered, so a chat reading fine on screen
    // can be absent from it (a background/kanban session, an older chat past
    // the window, a row committed after the page was read). Keep the open chat
    // instead of teleporting the reader into the newest one.
    const bool selection_on_screen =
        history_loaded_ || !state_.messages.empty() || state_.running;
    if (!selected_exists && !selection_moved && !selection_on_screen) {
      state_.selected_session_id =
          state_.sessions.empty() ? QString() : state_.sessions.front().id;
      state_.messages.clear();
      state_.composer_history.clear();
      history_loaded_ = false;
      // Prefetch the latest transcript for every profile. This is a REST
      // SQLite read (no agent build, no socket resume), so the first profile
      // pick paints history immediately instead of waiting on the network.
      fetch_session_id = state_.selected_session_id;
    } else if (!history_loaded_ && !selection_moved) {
      // The selected session came from the on-disk cache. Refresh it now even
      // if the websocket has not connected yet.
      fetch_session_id = state_.selected_session_id;
    }
    const bool pinned_selection =
        !pinned_model_.isEmpty() &&
        pinned_session_id_ == state_.selected_session_id;
    for (const SessionSummary& session : state_.sessions) {
      if (session.id != state_.selected_session_id) {
        continue;
      }
      if (pinned_selection && session.model == pinned_model_ &&
          (session.provider.isEmpty() ||
           session.provider == pinned_provider_)) {
        // The backend caught up with the pick; stop overriding its rows. A row
        // that does not project a provider cannot disagree about one.
        pinned_session_id_.clear();
        pinned_provider_.clear();
        pinned_model_.clear();
      }
      if (!pinned_model_.isEmpty() &&
          pinned_session_id_ == state_.selected_session_id) {
        state_.model = pinned_model_;
        state_.provider = pinned_provider_;
      } else {
        state_.model = session.model;
        if (!session.provider.isEmpty()) {
          state_.provider = session.provider;
        }
      }
      state_.reasoning_effort = session.reasoning_effort.isEmpty()
                                    ? QStringLiteral("medium")
                                    : session.reasoning_effort;
      break;
    }
    state_.connected = true;
    if (state_.status_text.isEmpty() ||
        state_.status_text == QStringLiteral("connecting")) {
      state_.status_text = QStringLiteral("ready");
    }
    changed = changed || previous_selection != state_.selected_session_id ||
              previous_model != state_.model ||
              previous_provider != state_.provider ||
              previous_reasoning != state_.reasoning_effort ||
              previous_connected != state_.connected ||
              previous_status != state_.status_text ||
              previous_today != state_.today_count;
    if (changed) {
      PublishLocked();
    }
  }

  if (!fetch_session_id.isEmpty() && foreground_) {
    FetchMessages(fetch_session_id);
  }
  if (!models_loaded_ && foreground_) {
    FetchModelOptions();
  }
}

void ProfileWorker::RefreshModelOptions() { FetchModelOptions(true); }

void ProfileWorker::FetchModelOptions(bool refresh) {
  if (shutting_down_ || http_ == nullptr) {
    return;
  }
  QString path = QStringLiteral("/api/model/options?profile=%1")
                     .arg(QString::fromLatin1(QUrl::toPercentEncoding(name_)));
  if (refresh) {
    path += QStringLiteral("&refresh=true");
  }
  // The catalog route is one of the slow ones (it reaches every provider), so
  // it is read off this thread: the worker keeps answering the chat while the
  // picker's list loads.
  const quint64 serial = ++model_fetch_serial_;
  http_->GetJsonAsync(
      path, this, [this, serial](const GatewayHttp::Reply& reply) {
        if (shutting_down_ || serial != model_fetch_serial_) {
          return;
        }
        if (!reply.ok) {
          qInfo("model options profile=%s failed: %s", qUtf8Printable(name_),
                qUtf8Printable(reply.error));
          // The picker's Refresh button waits on the catalog
          // serial, so a failed rebuild has to end the wait too
          // -- otherwise it spins forever.
          std::lock_guard<std::mutex> lock(mutex_);
          ++state_.model_catalog_serial;
          state_.model_catalog_error = reply.error;
          PublishLocked();
          return;
        }
        ApplyModelOptions(reply.document);
      });
}

void ProfileWorker::ApplyModelOptions(const QJsonDocument& document) {
  const QJsonObject root = document.object();
  std::vector<ModelProvider> providers;
  for (const QJsonValue& value :
       root.value(QStringLiteral("providers")).toArray()) {
    const QJsonObject row = value.toObject();
    ModelProvider provider;
    provider.name = row.value(QStringLiteral("name"))
                        .toString(row.value(QStringLiteral("slug")).toString());
    provider.slug = row.value(QStringLiteral("slug")).toString();
    for (const QJsonValue& model :
         row.value(QStringLiteral("models")).toArray()) {
      const QString id =
          model.isString()
              ? model.toString()
              : model.toObject().value(QStringLiteral("id")).toString();
      if (!id.isEmpty()) {
        provider.models.push_back(id);
      }
    }
    if (!provider.slug.isEmpty() && !provider.models.isEmpty()) {
      providers.push_back(std::move(provider));
    }
  }

  const QString root_provider =
      root.value(QStringLiteral("provider")).toString();
  const QString root_model = root.value(QStringLiteral("model")).toString();
  auto cache = std::make_shared<CachedModelCatalogState>();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.model_providers = std::move(providers);
    if (!root_provider.isEmpty()) {
      profile_provider_ = root_provider;
    }
    if (!root_model.isEmpty()) {
      profile_model_ = root_model;
    }
    // Root defaults describe the profile's configured model, not necessarily
    // the model the user picked in this composer. Keep an explicit pick until
    // the session row or the backend confirms it.
    if (pinned_model_.isEmpty()) {
      if (!root_provider.isEmpty()) {
        state_.provider = root_provider;
      }
      if (!root_model.isEmpty()) {
        state_.model = root_model;
      }
    }
    models_loaded_ = true;
    ++state_.model_catalog_serial;
    state_.model_catalog_error.clear();
    cache->profile = name_;
    cache->providers = state_.model_providers;
    cache->models_loaded = models_loaded_;
    cache->model_catalog_serial = state_.model_catalog_serial;
    cache->profile_provider = profile_provider_;
    cache->profile_model = profile_model_;
    PublishLocked();
  }
  // Persist the refreshed catalog off this thread so a slow disk cannot stall
  // the provider probe, and a rebuilt worker paints it before re-fetching.
  RunBackgroundTask<QString>(
      this,
      [cache]() {
        QString error;
        SaveModelCatalogCache(*cache, &error);
        return error;
      },
      [](QString) {});
  qInfo("model options profile=%s providers=%lld", qUtf8Printable(name_),
        static_cast<qint64>(cache->providers.size()));
}

void ProfileWorker::SetModel(const QString& provider, const QString& model) {
  if (provider.isEmpty() || model.isEmpty()) {
    return;
  }
  QString session_id;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    session_id = state_.selected_session_id;
    state_.provider = provider;
    state_.model = model;
    pinned_session_id_ = session_id;
    pinned_provider_ = provider;
    pinned_model_ = model;
    for (SessionSummary& session : state_.sessions) {
      if (session.id == session_id) {
        session.provider = provider;
        session.model = model;
        break;
      }
    }
    PublishLocked();
  }
  if (session_id.isEmpty() || socket_ == nullptr || !socket_->IsConnected()) {
    return;
  }
  // A model pick is a revision-fenced `session.mutate operation=model`. The
  // retired `config.set` spelling of it is refused outright
  // (`use_session_mutation_model`), and a refusal used to leave the pick in the
  // composer only: the chat kept running on the profile default.
  int revision = 0;
  int generation = -1;
  if (!FetchMutationFence(session_id, &revision, &generation)) {
    PublishError(QStringLiteral("Could not switch model: no session fence"));
    return;
  }
  PendingSessionMutation mutation;
  mutation.session_id = session_id;
  mutation.operation = QStringLiteral("model");
  mutation.payload.insert(QStringLiteral("model"), model);
  mutation.payload.insert(QStringLiteral("provider"), provider);
  const int id = SendSessionMutation(std::move(mutation), revision, generation);
  if (id < 0) {
    PublishError(QStringLiteral("Could not switch model: gateway is not up"));
    return;
  }
  qInfo("model profile=%s provider=%s model=%s revision=%d generation=%d",
        qUtf8Printable(name_), qUtf8Printable(provider), qUtf8Printable(model),
        revision, generation);
}

void ProfileWorker::UseDefaultModel() {
  QString provider;
  QString model;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    provider = profile_provider_;
    model = profile_model_;
  }
  if ((provider.isEmpty() || model.isEmpty()) && http_ != nullptr) {
    FetchModelOptions();
    std::lock_guard<std::mutex> lock(mutex_);
    provider = profile_provider_;
    model = profile_model_;
  }
  if (!provider.isEmpty() && !model.isEmpty()) {
    SetModel(provider, model);
  }
}

void ProfileWorker::SetReasoning(const QString& effort) {
  if (effort.isEmpty()) {
    return;
  }
  QString session_id;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    session_id = state_.selected_session_id;
    state_.reasoning_effort = effort;
    for (SessionSummary& session : state_.sessions) {
      if (session.id == session_id) {
        session.reasoning_effort = effort;
        break;
      }
    }
    PublishLocked();
  }
  if (session_id.isEmpty() || socket_ == nullptr || !socket_->IsConnected()) {
    return;
  }
  socket_->SetConfig(session_id, QStringLiteral("reasoning"), effort);
  qInfo("reasoning profile=%s effort=%s", qUtf8Printable(name_),
        qUtf8Printable(effort));
}

void ProfileWorker::FetchSettings() {
  StallMonitor::Activity activity(QStringLiteral("fetch settings"));
  settings_requested_ = true;
  if (http_ == nullptr) {
    return;
  }

  // Two round trips, chained: the record first, the schema second. Neither
  // parks this thread, so the settings page loads while the chat stays live.
  const quint64 serial = ++settings_fetch_serial_;
  // include_defaults=false keeps the record to the user's explicit overrides,
  // which is what the desktop writes back as a sparse patch.
  http_->GetJsonAsync(
      QStringLiteral("/api/config?include_defaults=false"), this,
      [this, serial](const GatewayHttp::Reply& reply) {
        if (shutting_down_ || serial != settings_fetch_serial_) {
          return;
        }
        if (!reply.ok) {
          std::lock_guard<std::mutex> lock(mutex_);
          state_.config_error = reply.error;
          PublishLocked();
          return;
        }
        FetchConfigSchema(reply.document, serial);
      });
}

void ProfileWorker::FetchConfigSchema(const QJsonDocument& config_doc,
                                      quint64 serial) {
  http_->GetJsonAsync(
      QStringLiteral("/api/config/schema"), this,
      [this, config_doc, serial](const GatewayHttp::Reply& reply) {
        if (shutting_down_ || serial != settings_fetch_serial_) {
          return;
        }
        if (!reply.ok) {
          std::lock_guard<std::mutex> lock(mutex_);
          state_.config = config_doc.object();
          state_.config_error = reply.error;
          PublishLocked();
          return;
        }
        ApplySettings(config_doc, reply.document);
      });
}

void ProfileWorker::ApplySettings(const QJsonDocument& config_doc,
                                  const QJsonDocument& schema_doc) {
  const QJsonObject schema_root = schema_doc.object();
  std::lock_guard<std::mutex> lock(mutex_);
  state_.config = config_doc.object();
  state_.config_schema = schema_root.value(QStringLiteral("fields")).toObject();
  state_.config_category_order =
      schema_root.value(QStringLiteral("category_order")).toArray();
  state_.config_loaded = true;
  state_.config_error.clear();
  PublishLocked();
  qInfo("settings profile=%s fields=%lld", qUtf8Printable(name_),
        static_cast<qint64>(state_.config_schema.size()));
}

void ProfileWorker::SaveConfig(const QJsonObject& patch) {
  if (http_ == nullptr) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.config_saving = true;
    PublishLocked();
  }

  // PUT /api/config deep-merges this sparse patch. Echoing the whole cached
  // record would overwrite keys another surface changed since it loaded.
  QJsonDocument response;
  QString error;
  const bool ok =
      http_->PutJson(QStringLiteral("/api/config"),
                     QJsonObject{{"config", patch}}, &response, &error);
  if (!ok) {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.config_saving = false;
    state_.config_error = error;
    PublishLocked();
    qInfo("config save failed: %s", qUtf8Printable(error));
    return;
  }

  QString changed_provider;
  QString changed_model;
  bool model_changed = false;
  const QJsonValue model_patch = patch.value(QStringLiteral("model"));
  if (model_patch.isObject()) {
    const QJsonObject model_object = model_patch.toObject();
    if (model_object.contains(QStringLiteral("default")) ||
        model_object.contains(QStringLiteral("provider"))) {
      model_changed = true;
      changed_provider =
          model_object.value(QStringLiteral("provider")).toString();
      changed_model = model_object.value(QStringLiteral("default")).toString();
    }
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.config_saving = false;
    if (model_changed) {
      if (!changed_provider.isEmpty()) {
        profile_provider_ = changed_provider;
      } else {
        changed_provider = profile_provider_;
      }
      if (!changed_model.isEmpty()) {
        profile_model_ = changed_model;
      } else {
        changed_model = profile_model_;
      }
    }
    PublishLocked();
  }
  if (model_changed && !changed_provider.isEmpty() &&
      !changed_model.isEmpty()) {
    // Saving the profile default is an explicit answer to "which model should
    // this profile use", so move the open chat off any stale per-session
    // override. This is the path that prevents a later turn from restoring the
    // old "primary" and announcing that the configured model was a fallback.
    SetModel(changed_provider, changed_model);
  }
  FetchSettings();
}

namespace {

// The page -> REST source table. Keys are what the page widget reads back from
// PageState::data, so a route change stays in one place.
struct PageSource {
  const char* page;
  const char* key;
  const char* path;
  bool profile_scoped = false;
  int timeout_ms = 0;
};

constexpr PageSource kPageSources[] = {
    {"providers", "options", "/api/model/options"},
    {"providers", "endpoints", "/api/providers/custom-endpoints"},
    {"providers", "env", "/api/env"},
    {"modelaux", "auxiliary", "/api/model/auxiliary", true},
    {"modelmoa", "moa", "/api/model/moa", true},
    {"keys", "env", "/api/env"},
    {"vault", "pool", "/api/credentials/pool"},
    {"gateway", "access", "/api/webapp-access/status"},
    {"gateway", "status", "/api/status"},
    // Memory status is profile-scoped: the configured provider and the
    // built-in MEMORY.md/USER.md layers can differ per profile.
    {"memory", "status", "/api/memory", true},
    {"plugins", "plugins", "/api/dashboard/plugins", false, 60000},
    {"plugins", "hub", "/api/dashboard/plugins/hub", false, 60000},
    // Catalog scans every installed plugin and clones nothing, but it is slow
    // enough to keep off the page's critical path: it has its own lazy state,
    // fetched only when the user asks for it.
    {"plugincatalog", "catalog", "/api/dashboard/plugins/catalog", false,
     120000},
    {"billing", "portal", "/api/portal"},
    {"about", "status", "/api/status"},
    {"update", "update", "/api/hermes/update/check"},
    {"sessions", "stats", "/api/sessions/stats"},
    // Usage reads one route per period: `days` is the window, and the gateway
    // clamps it to 1-365. Each is its own page so switching the window does not
    // re-run the other queries.
    {"usage7d", "analytics", "/api/analytics/usage?days=7", true, 120000},
    {"usage30d", "analytics", "/api/analytics/usage?days=30", true, 120000},
    {"usage90d", "analytics", "/api/analytics/usage?days=90", true, 120000},
    {"cron", "jobs", "/api/cron/jobs"},
    {"cron", "delivery", "/api/cron/delivery-targets"},
    {"cron", "blueprints", "/api/cron/blueprints"},
    {"localmodels", "status", "/api/local-models/status"},
    {"localmodels", "hardware", "/api/local-models/hardware"},
    {"localmodels", "catalog", "/api/local-models/catalog"},
    {"delegation", "routing", "/api/delegation/routing"},
    {"capabilities", "toolsets", "/api/tools/toolsets"},
    {"capabilities", "skills", "/api/skills"},
    {"capabilities", "mcp", "/api/mcp/servers"},
    {"messaging", "platforms", "/api/messaging/platforms"},
    {"profiles", "profiles", "/api/profiles"},
    {"webhooks", "webhooks", "/api/webhooks"},
    {"starmap", "graph", "/api/learning/graph"},
};

}  // namespace

void ProfileWorker::FetchPage(const QString& page) {
  if (shutting_down_ || http_ == nullptr || page.isEmpty()) {
    return;
  }
  if (page == QStringLiteral("artifacts")) {
    FetchArtifacts();
    return;
  }
  // The inbox is gateway RPC (`inbox.list`), not a REST page route: there is no
  // path for kPageSources to hold.
  if (page == QStringLiteral("inbox")) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      PageState& state = state_.pages[page];
      state.loading = true;
      state.error.clear();
      state.notice.clear();
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      PublishLocked();
    }
    FetchInbox();
    return;
  }
  int fetch_serial = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    PageState& state = state_.pages[page];
    state.loading = true;
    state.error.clear();
    state.notice.clear();
    fetch_serial = ++page_fetch_serials_[page];
    PublishLocked();
  }

  // Memory provider configuration is addressed per provider, so it cannot be
  // a static page-source row. The settings page asks for `memory:<name>` and
  // reads the provider's declared schema from PageState::data["config"].
  const QString memory_prefix = QStringLiteral("memory:");
  if (page.startsWith(memory_prefix)) {
    QJsonObject data;
    QString error;
    const QString provider = page.mid(memory_prefix.size()).trimmed();
    if (provider.isEmpty()) {
      error = QStringLiteral("memory provider name is required");
    } else {
      QString source_path =
          QStringLiteral("/api/memory/providers/%1/config?surface=declared")
              .arg(QString::fromLatin1(QUrl::toPercentEncoding(provider)));
      if (!name_.isEmpty()) {
        source_path +=
            QStringLiteral("&profile=%1")
                .arg(QString::fromLatin1(QUrl::toPercentEncoding(name_)));
      }
      http_->GetJsonAsync(
          source_path, this,
          [this, page, fetch_serial, data,
           error](const GatewayHttp::Reply& reply) {
            if (shutting_down_) {
              return;
            }
            QJsonObject merged = data;
            QString merged_error = error;
            if (reply.ok) {
              merged.insert(QStringLiteral("config"),
                            reply.document.isObject()
                                ? QJsonValue(reply.document.object())
                                : QJsonValue(QJsonObject()));
            } else {
              merged_error = reply.error;
            }
            CommitPageFetch(page, fetch_serial, merged, merged_error, true);
            qInfo("settings page profile=%s page=%s sources=%lld error=%s",
                  qUtf8Printable(name_), qUtf8Printable(page),
                  static_cast<qint64>(merged.size()),
                  qUtf8Printable(merged_error));
          });
      return;
    }
    CommitPageFetch(page, fetch_serial, data, error, true);
    qInfo("settings page profile=%s page=%s sources=%lld error=%s",
          qUtf8Printable(name_), qUtf8Printable(page),
          static_cast<qint64>(data.size()), qUtf8Printable(error));
    return;
  }

  // Every static route of this page goes out at once and each reply is painted
  // as it lands. Capability `toolsets` alone takes seconds on a cold gateway
  // cache; reading the three sources in sequence made the page show nothing for
  // the sum of them.
  QStringList paths;
  QStringList keys;
  int timeout_ms = 0;
  for (const PageSource& source : kPageSources) {
    if (page != QLatin1String(source.page)) {
      continue;
    }
    QString source_path = QLatin1String(source.path);
    if ((source.profile_scoped || page == QLatin1String("webhooks") ||
         page == QLatin1String("starmap")) &&
        !name_.isEmpty()) {
      // A route that already carries a query (`/api/analytics/usage?days=7`)
      // takes the profile as a second parameter, not a second `?`.
      const QLatin1Char join = source_path.contains(QLatin1Char('?'))
                                   ? QLatin1Char('&')
                                   : QLatin1Char('?');
      source_path +=
          QStringLiteral("%1profile=%2")
              .arg(QLatin1Char(join),
                   QString::fromLatin1(QUrl::toPercentEncoding(name_)));
    }
    paths.append(source_path);
    keys.append(QLatin1String(source.key));
    timeout_ms = std::max(timeout_ms, source.timeout_ms);
  }
  if (paths.isEmpty()) {
    CommitPageFetch(page, fetch_serial, QJsonObject(),
                    QStringLiteral("no gateway routes registered for this "
                                   "page"),
                    true);
    return;
  }

  // The batch reports from posted calls, so the merged result outlives this
  // frame. The worker keeps its own loop while the answers are outstanding
  // instead of parking in a nested one.
  auto data = std::make_shared<QJsonObject>();
  auto error = std::make_shared<QString>();
  auto remaining = std::make_shared<int>(static_cast<int>(paths.size()));
  http_->GetJsonBatchAsync(
      paths, this,
      [this, page, fetch_serial, keys, data, error, remaining](
          int index, const GatewayHttp::Reply& reply) {
        if (shutting_down_) {
          return;
        }
        const bool ok = reply.ok;
        const QJsonDocument& document = reply.document;
        const QString& source_error = reply.error;
        if (ok) {
          data->insert(keys.at(index), document.isObject()
                                           ? QJsonValue(document.object())
                                           : QJsonValue(document.array()));
        } else {
          const QString labelled =
              QStringLiteral("%1: %2").arg(keys.at(index), source_error);
          *error = error->isEmpty() ? labelled
                                    : *error + QStringLiteral("\n") + labelled;
        }
        if (--*remaining > 0) {
          // Paint what answered so far; the slowest source fills in later.
          CommitPageFetch(page, fetch_serial, *data, QString(), false);
          return;
        }
        if (page == QStringLiteral("cron")) {
          CommitPageFetch(page, fetch_serial, *data, QString(), false);
          const QJsonObject base = *data;
          QTimer::singleShot(0, this, [this, page, fetch_serial, base]() {
            FetchCronRuns(page, fetch_serial, base);
          });
          return;
        }
        CommitPageFetch(page, fetch_serial, *data, *error, true);
        qInfo("settings page profile=%s page=%s sources=%lld error=%s",
              qUtf8Printable(name_), qUtf8Printable(page),
              static_cast<qint64>(data->size()), qUtf8Printable(*error));
      },
      /*authenticate=*/true, timeout_ms);
}

void ProfileWorker::FetchCronRuns(const QString& page, int fetch_serial,
                                  const QJsonObject& base) {
  if (shutting_down_ || http_ == nullptr) {
    return;
  }
  // Cron has no batch run-history route: fetch the last few runs of each job
  // (bounded, so a long job list cannot turn one page load into hundreds).
  QStringList paths;
  QStringList ids;
  for (const QJsonValue& value : base.value(QStringLiteral("jobs")).toArray()) {
    if (ids.size() >= 10) {
      break;
    }
    const QString job_id =
        value.toObject().value(QStringLiteral("id")).toString();
    if (job_id.isEmpty()) {
      continue;
    }
    ids.append(job_id);
    paths.append(QStringLiteral("/api/cron/jobs/%1/runs?limit=5").arg(job_id));
  }
  if (paths.isEmpty()) {
    CommitPageFetch(page, fetch_serial, base, QString(), true);
    return;
  }
  auto runs = std::make_shared<QJsonObject>();
  auto remaining = std::make_shared<int>(static_cast<int>(paths.size()));
  http_->GetJsonBatchAsync(
      paths, this,
      [this, page, fetch_serial, base, ids, runs, remaining](
          int index, const GatewayHttp::Reply& reply) {
        if (shutting_down_) {
          return;
        }
        const bool ok = reply.ok;
        const QJsonDocument& document = reply.document;
        if (ok) {
          const QJsonValue rows =
              document.isObject()
                  ? QJsonValue(document.object().value(QStringLiteral("runs")))
                  : QJsonValue(document.array());
          runs->insert(ids.at(index), rows);
        }
        if (--*remaining > 0) {
          return;
        }
        QJsonObject data = base;
        data.insert(QStringLiteral("runs"), *runs);
        CommitPageFetch(page, fetch_serial, data, QString(), true);
      },
      0);
}

bool ProfileWorker::CommitPageFetch(const QString& page, int fetch_serial,
                                    const QJsonObject& data,
                                    const QString& error, bool done) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (page_fetch_serials_.value(page) != fetch_serial) {
    return false;
  }
  PageState& state = state_.pages[page];
  state.data = data;
  if (done) {
    state.loading = false;
    state.loaded = error.isEmpty();
    state.error = error;
  }
  PublishLocked();
  return true;
}

void ProfileWorker::FetchArtifacts() {
  if (shutting_down_ || http_ == nullptr) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    PageState& state = state_.pages[QStringLiteral("artifacts")];
    state.loading = true;
    state.error.clear();
    state.notice.clear();
    PublishLocked();
  }

  QString cwd;
  QString preview;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    cwd = state_.artifacts_cwd;
    preview = state_.artifacts_preview;
  }
  if (cwd.isEmpty()) {
    // The browser is rooted at the active project, not the gateway process
    // cwd. `SetArtifactsRoot` supplies that path from the scoped project.
    cwd = artifacts_root_.isEmpty() ? home_ : artifacts_root_;
  }

  QJsonObject data;
  QString error;
  QJsonDocument listing;
  QString listing_error;
  if (http_->GetJson(
          QStringLiteral("/api/fs/list?path=%1")
              .arg(QString::fromLatin1(QUrl::toPercentEncoding(cwd))),
          &listing, &listing_error)) {
    data.insert(QStringLiteral("listing"), listing.object());
  } else if (error.isEmpty()) {
    error = listing_error;
  }

  QJsonDocument git_root;
  QString git_error;
  if (http_->GetJson(
          QStringLiteral("/api/fs/git-root?path=%1")
              .arg(QString::fromLatin1(QUrl::toPercentEncoding(cwd))),
          &git_root, &git_error)) {
    data.insert(QStringLiteral("git"), git_root.object());
  }

  if (!preview.isEmpty()) {
    QJsonDocument document;
    QString preview_error;
    if (http_->GetJson(
            QStringLiteral("/api/fs/read-text?path=%1")
                .arg(QString::fromLatin1(QUrl::toPercentEncoding(preview))),
            &document, &preview_error)) {
      data.insert(QStringLiteral("preview"), document.object());
      const QString mime =
          document.object().value(QStringLiteral("mimeType")).toString();
      // Text previews cannot show pixels: fetch a data URL for image (and PDF,
      // which the page hands to the OS viewer) files as well.
      if (mime.startsWith(QStringLiteral("image/")) ||
          mime == QStringLiteral("application/pdf")) {
        QJsonDocument media;
        QString media_error;
        if (http_->GetJson(
                QStringLiteral("/api/fs/read-data-url?path=%1")
                    .arg(QString::fromLatin1(QUrl::toPercentEncoding(preview))),
                &media, &media_error)) {
          data.insert(QStringLiteral("previewMedia"), media.object());
        }
      }
    } else if (error.isEmpty()) {
      error = preview_error;
    }
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.artifacts_cwd = cwd;
    state_.artifacts_preview = preview;
    artifacts_preview_text_ = data.value(QStringLiteral("preview"))
                                  .toObject()
                                  .value(QStringLiteral("text"))
                                  .toString();
    PageState& state = state_.pages[QStringLiteral("artifacts")];
    state.loading = false;
    state.loaded = error.isEmpty();
    state.error = error;
    state.data = data;
    PublishLocked();
  }
  qInfo("artifacts profile=%s cwd=%s preview=%s error=%s",
        qUtf8Printable(name_), qUtf8Printable(cwd), qUtf8Printable(preview),
        qUtf8Printable(error));
}

void ProfileWorker::SetArtifactsRoot(const QString& path) {
  const QString root = path.trimmed().isEmpty() ? home_ : path.trimmed();
  bool refresh = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (artifacts_root_ == root) {
      return;
    }
    artifacts_root_ = root;
    state_.artifacts_cwd = root;
    state_.artifacts_preview.clear();
    artifacts_preview_text_.clear();
    // If the page has been opened before, keep it consistent with the new
    // project instead of showing the previous project's listing.
    refresh = state_.pages.contains(QStringLiteral("artifacts"));
    PublishLocked();
  }
  if (refresh) {
    FetchArtifacts();
  }
}

void ProfileWorker::OpenArtifactsDir(const QString& path) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.artifacts_cwd = path;
    state_.artifacts_preview.clear();
  }
  FetchArtifacts();
}

void ProfileWorker::PreviewArtifact(const QString& path) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.artifacts_preview = path;
  }
  FetchArtifacts();
}

void ProfileWorker::SaveArtifact(const QString& path, const QString& text) {
  if (shutting_down_ || http_ == nullptr || path.isEmpty()) {
    return;
  }
  // Stale-write guard: the route overwrites unconditionally, so compare what
  // is on disk now with what the editor was seeded from before writing.
  QJsonDocument current;
  QString error;
  if (!http_->GetJson(
          QStringLiteral("/api/fs/read-text?path=%1")
              .arg(QString::fromLatin1(QUrl::toPercentEncoding(path))),
          &current, &error)) {
    std::lock_guard<std::mutex> lock(mutex_);
    PageState& state = state_.pages[QStringLiteral("artifacts")];
    state.error = error;
    PublishLocked();
    return;
  }
  const QString on_disk =
      current.object().value(QStringLiteral("text")).toString();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (on_disk != artifacts_preview_text_) {
      PageState& state = state_.pages[QStringLiteral("artifacts")];
      state.error = QStringLiteral("%1 changed on disk — reload before saving.")
                        .arg(QFileInfo(path).fileName());
      PublishLocked();
      return;
    }
  }

  QJsonDocument saved;
  if (!http_->PostJson(QStringLiteral("/api/fs/write-text"),
                       QJsonObject{{QStringLiteral("path"), path},
                                   {QStringLiteral("content"), text}},
                       &saved, &error)) {
    std::lock_guard<std::mutex> lock(mutex_);
    PageState& state = state_.pages[QStringLiteral("artifacts")];
    state.error = error;
    PublishLocked();
    qInfo("artifact save failed %s: %s", qUtf8Printable(path),
          qUtf8Printable(error));
    return;
  }
  artifacts_preview_text_ = text;
  FetchArtifacts();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.pages[QStringLiteral("artifacts")].notice =
        QStringLiteral("Saved %1").arg(QFileInfo(path).fileName());
    PublishLocked();
  }
  qInfo("artifact saved profile=%s path=%s", qUtf8Printable(name_),
        qUtf8Printable(path));
}

void ProfileWorker::PatchSession(const QString& session_id,
                                 const QJsonObject& patch) {
  if (shutting_down_ || http_ == nullptr || session_id.isEmpty()) {
    return;
  }
  QJsonObject body = patch;
  int revision = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const SessionSummary& session : state_.sessions) {
      if (session.id == session_id) {
        revision = session.revision;
        break;
      }
    }
  }
  if (!name_.isEmpty()) {
    body.insert(QStringLiteral("profile"), name_);
  }
  // Session mutations are fenced: the gateway refuses an unfenced write with
  // client_upgrade_required, so each patch carries its own request id and the
  // revision the sidebar last read for the row.
  body.insert(QStringLiteral("request_id"),
              QUuid::createUuid().toString(QUuid::WithoutBraces));
  body.insert(QStringLiteral("expected_revision"), revision);
  QJsonDocument document;
  QString error;
  const QString path =
      QStringLiteral("/api/sessions/%1")
          .arg(QString::fromLatin1(QUrl::toPercentEncoding(session_id)));
  if (!http_->RequestJson(QStringLiteral("PATCH"), path, body, &document,
                          &error) &&
      !error.isEmpty()) {
    PublishError(error);
    return;
  }
  // Reflect the flag locally first so the row reorders without waiting for the
  // round-trip, then re-read the list from the gateway (canonical order).
  // A project-membership PATCH answers with `project_id` and/or
  // `project_membership`; prefer that authoritative answer over the request
  // when reflecting the new owner, and fall back to the requested membership
  // for older gateways that omit the projection.
  const QJsonObject response = document.object();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (SessionSummary& session : state_.sessions) {
      if (session.id != session_id) {
        continue;
      }
      if (patch.contains(QStringLiteral("pinned"))) {
        session.pinned = patch.value(QStringLiteral("pinned")).toBool();
      }
      if (patch.contains(QStringLiteral("archived"))) {
        session.archived = patch.value(QStringLiteral("archived")).toBool();
      }
      if (patch.contains(QStringLiteral("title"))) {
        session.title = patch.value(QStringLiteral("title")).toString();
      }
      if (patch.contains(QStringLiteral("project_membership"))) {
        const QJsonObject requested =
            patch.value(QStringLiteral("project_membership")).toObject();
        QString project_id;
        bool resolved = false;
        if (response.contains(QStringLiteral("project_id"))) {
          const QJsonValue value = response.value(QStringLiteral("project_id"));
          project_id = value.isNull() ? QString() : value.toString();
          resolved = true;
        } else if (response.contains(QStringLiteral("project_membership"))) {
          const QJsonObject membership =
              response.value(QStringLiteral("project_membership")).toObject();
          if (membership.contains(QStringLiteral("project_id"))) {
            project_id =
                membership.value(QStringLiteral("project_id")).toString();
            resolved = true;
          } else if (membership.value(QStringLiteral("state")).toString() ==
                     QStringLiteral("auto")) {
            project_id.clear();
            resolved = true;
          }
        }
        if (!resolved) {
          project_id =
              requested.value(QStringLiteral("state")).toString() ==
                      QStringLiteral("auto")
                  ? QString()
                  : requested.value(QStringLiteral("project_id")).toString();
        }
        session.project_id = project_id;
      }
      if (response.contains(QStringLiteral("cwd"))) {
        session.cwd = response.value(QStringLiteral("cwd")).toString();
      }
      break;
    }
    PublishLocked();
  }
  FetchSessions();
}

bool ProfileWorker::FetchMutationFence(const QString& session_id, int* revision,
                                       int* generation) {
  if (http_ == nullptr || session_id.isEmpty()) {
    return false;
  }
  // A session mutation is fenced on request_id + expected_revision +
  // expected_generation. Without the generation it is `invalid_params`, and a
  // stale one is `revision_conflict`. Read both counters from the snapshot
  // route first (what the desktop does).
  QString profile_query;
  if (!name_.isEmpty()) {
    profile_query =
        QStringLiteral("?profile=%1")
            .arg(QString::fromLatin1(QUrl::toPercentEncoding(name_)));
  }
  QJsonDocument document;
  QString error;
  if (!http_->GetJson(
          QStringLiteral("/api/sessions/%1/mutation-snapshot%2")
              .arg(QString::fromLatin1(QUrl::toPercentEncoding(session_id)),
                   profile_query),
          &document, &error)) {
    if (!error.isEmpty()) {
      PublishError(error);
    }
    return false;
  }
  const QJsonObject snapshot = document.object();
  *revision = snapshot.value(QStringLiteral("runtime_revision")).toInt();
  *generation = snapshot.value(QStringLiteral("runtime_generation")).toInt(-1);
  return true;
}

int ProfileWorker::SendSessionMutation(PendingSessionMutation mutation,
                                       int revision, int generation) {
  if (socket_ == nullptr || !socket_->IsConnected()) {
    return -1;
  }
  const int id = socket_->SessionMutate(mutation.session_id, mutation.operation,
                                        mutation.payload, revision, generation);
  if (id >= 0) {
    pending_session_mutations_[id] = std::move(mutation);
  }
  return id;
}

void ProfileWorker::DeleteSession(const QString& session_id) {
  if (shutting_down_ || http_ == nullptr || session_id.isEmpty()) {
    return;
  }
  int revision = 0;
  int generation = -1;
  if (!FetchMutationFence(session_id, &revision, &generation)) {
    return;
  }
  const QString escaped =
      QString::fromLatin1(QUrl::toPercentEncoding(session_id));
  QJsonDocument document;
  QString error;
  if (socket_ != nullptr && socket_->IsConnected()) {
    PendingSessionMutation pending;
    pending.session_id = session_id;
    pending.operation = QStringLiteral("delete");
    pending.remove = true;
    if (SendSessionMutation(std::move(pending), revision, generation) >= 0) {
      qInfo("session delete rpc id=%s revision=%d generation=%d",
            qUtf8Printable(session_id), revision, generation);
      return;
    }
  }
  QString path =
      QStringLiteral(
          "/api/sessions/%1?request_id=%2&expected_revision=%3&"
          "expected_generation=%4")
          .arg(escaped, QUuid::createUuid().toString(QUuid::WithoutBraces))
          .arg(revision)
          .arg(generation);
  if (!name_.isEmpty()) {
    path += QStringLiteral("&profile=%1")
                .arg(QString::fromLatin1(QUrl::toPercentEncoding(name_)));
  }
  if (!http_->DeleteJson(path, QJsonObject(), &document, &error)) {
    if (!error.isEmpty()) {
      PublishError(error);
    }
    qWarning("session delete failed id=%s revision=%d generation=%d error=%s",
             qUtf8Printable(session_id), revision, generation,
             qUtf8Printable(error));
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = state_.sessions.begin(); it != state_.sessions.end(); ++it) {
      if (it->id == session_id) {
        state_.sessions.erase(it);
        break;
      }
    }
    PublishLocked();
  }
  qInfo("session deleted id=%s revision=%d generation=%d",
        qUtf8Printable(session_id), revision, generation);
  FetchSessions();
}

void ProfileWorker::ExecuteSlash(const QString& command) {
  if (shutting_down_ || socket_ == nullptr || command.trimmed().isEmpty()) {
    return;
  }
  const QString trimmed = command.trimmed();
  // `slash.exec` resolves `session_id` in the gateway's live registry, so it
  // answers `not_found` for a stored id the gateway has not loaded (or has
  // re-keyed after a compaction). The runtime id a resume reported is the key
  // that registry actually holds; fall back to the stored one until we have it.
  QString session_id;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    session_id = runtime_session_id_.isEmpty() ? state_.selected_session_id
                                               : runtime_session_id_;
  }
  // The gateway dispatch verbs take the bare name and the rest of the line.
  QString name = trimmed;
  QString arg;
  const int space = trimmed.indexOf(QLatin1Char(' '));
  if (space >= 0) {
    name = trimmed.left(space);
    arg = trimmed.mid(space + 1).trimmed();
  }
  name = name.trimmed().toLower();
  const int id = socket_->ExecuteSlashCommand(session_id, trimmed);
  if (id < 0) {
    PublishError(QStringLiteral("gateway is not connected"));
    return;
  }
  pending_commands_[id] =
      PendingSlashRequest{trimmed, name, arg, session_id, 0, false, false};
  qInfo("slash profile=%s command=%s", qUtf8Printable(name_),
        qUtf8Printable(trimmed));
}

void ProfileWorker::ExecuteSlashDispatch(const QString& command,
                                         const QString& name,
                                         const QString& arg,
                                         const QString& session_id,
                                         int alias_depth) {
  if (socket_ == nullptr || !socket_->IsConnected()) {
    PublishError(QStringLiteral("gateway is not connected"));
    return;
  }
  QString bare_name = name.trimmed();
  if (bare_name.startsWith(QLatin1Char('/'))) {
    bare_name.remove(0, 1);
  }
  const int id = socket_->RequestRpc(
      QStringLiteral("command.dispatch"),
      QJsonObject{{QStringLiteral("name"), bare_name},
                  {QStringLiteral("arg"), arg},
                  {QStringLiteral("session_id"), session_id}});
  if (id < 0) {
    PublishError(QStringLiteral("gateway is not connected"));
    return;
  }
  pending_commands_[id] = PendingSlashRequest{
      command, name, arg, session_id, alias_depth, true, false};
}

void ProfileWorker::DisplaySlashOutput(const QString& output,
                                       const QString& warning) {
  QString body = output.trimmed();
  if (body.isEmpty()) {
    body = QStringLiteral("(no output)");
  }
  if (!warning.trimmed().isEmpty()) {
    body = QStringLiteral("warning: %1\n%2").arg(warning.trimmed(), body);
  }
  Note(body);
}

void ProfileWorker::RefreshHistoryAfterRewind(const QString& session_id) {
  if (session_id.isEmpty()) {
    return;
  }
  // Rewind is applied to the gateway's warm/durable history before the ACK,
  // but it publishes no transcript event. Re-read once the send has landed so
  // the removed exchange cannot linger in the UI.
  QTimer::singleShot(250, this, [this, session_id]() {
    if (shutting_down_) {
      return;
    }
    bool selected = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      selected = state_.selected_session_id == session_id;
    }
    if (selected) {
      FetchMessages(session_id);
    }
  });
}

bool ProfileWorker::HandleSlashResponse(int id, const QJsonObject& result,
                                        const QString& error) {
  const auto command_it = pending_commands_.find(id);
  if (command_it == pending_commands_.end()) {
    return false;
  }
  const PendingSlashRequest request = command_it->second;
  pending_commands_.erase(command_it);

  if (!error.isEmpty()) {
    // `not_found` means the gateway never held this id: it is a stored session
    // the process has not loaded, or one a compaction re-keyed. `/skills` lives
    // per profile, so it must not fail on a stale key -- resume the stored id
    // and re-issue the command against the live one the answer names.
    if (!request.retried && error.contains(QStringLiteral("not_found"))) {
      QString stored;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        stored = StoredSessionKeyLocked(request.session_id);
        runtime_session_id_.clear();
      }
      reslash_after_resume_.push_back(request);
      RequestResume(stored);
      return true;
    }
    // Only slash.exec's exact "use command.dispatch" refusals fall through.
    // A helper crash/timeout is shown as itself; a mutating command already
    // forwarded by slash.exec must never run twice.
    if (!request.dispatched && ShouldFallbackToSlashDispatch(error)) {
      ExecuteSlashDispatch(request.command, request.name, request.arg,
                           request.session_id, request.alias_depth);
      return true;
    }
    const QString friendly =
        error.contains(QStringLiteral("unsupported_command"))
            ? QStringLiteral("%1 is not available for this session")
                  .arg(request.name)
            : QStringLiteral("%1 failed: %2").arg(request.name, error);
    Note(friendly);
    PublishError(friendly);
    return true;
  }

  ApplySlashResult(request.command, request.name, request.arg,
                   request.session_id, request.alias_depth, result);
  return true;
}

void ProfileWorker::ReissueSlash(const PendingSlashRequest& request) {
  if (socket_ == nullptr || !socket_->IsConnected()) {
    PublishError(
        QStringLiteral("%1: the gateway is not connected").arg(request.name));
    return;
  }
  PendingSlashRequest pending = request;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!runtime_session_id_.isEmpty()) {
      pending.session_id = runtime_session_id_;
    }
  }
  pending.retried = true;
  int id = -1;
  if (request.dispatched) {
    QString bare_name = request.name.trimmed();
    if (bare_name.startsWith(QLatin1Char('/'))) {
      bare_name.remove(0, 1);
    }
    id = socket_->RequestRpc(
        QStringLiteral("command.dispatch"),
        QJsonObject{{QStringLiteral("name"), bare_name},
                    {QStringLiteral("arg"), request.arg},
                    {QStringLiteral("session_id"), pending.session_id}});
  } else {
    id = socket_->ExecuteSlashCommand(pending.session_id, request.command);
  }
  if (id < 0) {
    PublishError(QStringLiteral("gateway is not connected"));
    return;
  }
  pending_commands_[id] = pending;
  qInfo("slash retry profile=%s command=%s", qUtf8Printable(name_),
        qUtf8Printable(request.command));
}

void ProfileWorker::ApplySlashResult(const QString& command,
                                     const QString& name, const QString& arg,
                                     const QString& session_id, int alias_depth,
                                     const QJsonObject& result) {
  // A result that arrives after the user switched chats belongs to the old
  // transcript. Sending it now would put another chat's prompt/question in
  // this one.
  QString selected;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    selected = state_.selected_session_id;
    // The command may have run against the live runtime id (the gateway only
    // holds that key), which still names this conversation.
    if (session_id == runtime_session_id_) {
      selected = session_id;
    }
  }
  if (!session_id.isEmpty() && selected != session_id) {
    Note(QStringLiteral("%1: the chat changed before the result arrived")
             .arg(name));
    return;
  }

  const SlashDispatch dispatch = ParseSlashDispatch(result);
  switch (dispatch.kind) {
    case SlashDispatch::Kind::kNone:
      Note(QStringLiteral("%1: invalid response").arg(name));
      return;
    case SlashDispatch::Kind::kOutput:
    case SlashDispatch::Kind::kExec:
    case SlashDispatch::Kind::kPlugin:
      DisplaySlashOutput(dispatch.output, dispatch.warning);
      return;
    case SlashDispatch::Kind::kAlias: {
      if (alias_depth >= 4) {
        Note(QStringLiteral("%1: alias loop").arg(name));
        return;
      }
      QString target = dispatch.target.trimmed();
      if (!target.startsWith(QLatin1Char('/'))) {
        target.prepend(QLatin1Char('/'));
      }
      const QString next_command =
          arg.isEmpty() ? target : target + QLatin1Char(' ') + arg;
      // Re-enter through slash.exec so a locally owned alias still resolves.
      ExecuteSlash(next_command);
      qInfo("slash alias profile=%s %s -> %s", qUtf8Printable(name_),
            qUtf8Printable(command), qUtf8Printable(next_command));
      return;
    }
    case SlashDispatch::Kind::kPrefill:
      if (!dispatch.notice.trimmed().isEmpty()) {
        Note(dispatch.notice);
      }
      emit SlashPrefillReady(name_, session_id, dispatch.message,
                             dispatch.notice);
      RefreshHistoryAfterRewind(session_id);
      return;
    case SlashDispatch::Kind::kSend:
    case SlashDispatch::Kind::kSkill: {
      if (!dispatch.notice.trimmed().isEmpty()) {
        Note(dispatch.notice);
      }
      if (dispatch.message.trimmed().isEmpty()) {
        Note(QStringLiteral("%1: %2 payload missing message")
                 .arg(name, dispatch.kind == SlashDispatch::Kind::kSkill
                                ? QStringLiteral("skill")
                                : QStringLiteral("send")));
        return;
      }
      SendPromptInternal(dispatch.message, 0, {}, false, {}, false, false,
                         dispatch.display);
      // /retry and /undo mutate durable history before returning their send.
      if (name == QStringLiteral("/retry") || name == QStringLiteral("/undo")) {
        RefreshHistoryAfterRewind(session_id);
      }
      return;
    }
  }
}

void ProfileWorker::Note(const QString& text) {
  if (shutting_down_ || text.trimmed().isEmpty()) {
    return;
  }
  MessageBlock block;
  block.kind = BlockKind::kParagraph;
  block.text = text;
  ChatMessage message;
  message.role = MessageRole::kSystem;
  message.author = QStringLiteral("hermes");
  message.timestamp = QDateTime::currentDateTime();
  message.blocks.push_back(std::move(block));
  std::lock_guard<std::mutex> lock(mutex_);
  state_.messages.push_back(std::move(message));
  PublishLocked();
}

void ProfileWorker::AppendUserPromptLocked(const QString& text,
                                           const QString& local_bubble_id,
                                           bool begin_turn) {
  const QString trimmed = VisibleUserPromptText(text).trimmed();
  if (trimmed.isEmpty()) {
    return;
  }
  // The prompt belongs below the assistant text that is still streaming. Close
  // that message now so later deltas open a fresh assistant bubble instead of
  // continuing above the just-inserted user row.
  if (!state_.messages.empty()) {
    ChatMessage& last = state_.messages.back();
    if (last.role == MessageRole::kAssistant &&
        (last.streaming || last.reasoning_streaming)) {
      last.streaming = false;
      last.reasoning_streaming = false;
    }
  }
  ChatMessage message;
  message.id = local_bubble_id;
  message.role = MessageRole::kUser;
  message.author = QStringLiteral("You");
  message.timestamp = QDateTime::currentDateTime();
  // Keep the authored prompt for the bubble and its copy/edit actions. Blocks
  // drop list markers as presentation metadata, so without this a queued or
  // steered list would render and resend without its numbers/bullets.
  message.raw_text = trimmed;
  message.blocks = ParseMarkdown(trimmed);
  state_.messages.push_back(std::move(message));
  if (begin_turn) {
    BeginTurn(&state_, trimmed);
    NoteTurnStartedLocked(state_.selected_session_id, trimmed);
  }
  foreground_ = true;
  state_.unread = 0;
  NoteActivityLocked();
}

void ProfileWorker::NoteTurnStartedLocked(const QString& session_id,
                                          const QString& prompt) {
  const QString key =
      session_id.isEmpty() ? state_.selected_session_id : session_id;
  if (key.isEmpty()) {
    return;
  }
  turn_prompt_by_session_[key] = prompt.trimmed();
  turn_started_by_session_[key] = QDateTime::currentMSecsSinceEpoch();
}

void ProfileWorker::NoteBackgroundTurnCompleteLocked(const QString& session_id,
                                                     const QString& failure) {
  if (session_id.isEmpty()) {
    return;
  }
  const QString prompt = turn_prompt_by_session_.value(session_id);
  const qint64 started = turn_started_by_session_.value(session_id);
  const qint64 elapsed_ms =
      started > 0 ? QDateTime::currentMSecsSinceEpoch() - started : 0;
  // Only a turn this UI watched begin is news. A replayed or late completion
  // for a turn that started before the app attached has no prompt/start stamp
  // and must not turn into a phantom "finished in 0.0s" banner.
  DeferredBackgroundCompletion deferred;
  deferred.generation = ++background_completion_serial_;
  deferred.prompt = prompt;
  deferred.failure = failure;
  deferred.elapsed_ms = elapsed_ms;
  deferred.notify = started > 0;
  background_completions_.insert(session_id, deferred);
  const quint64 generation = deferred.generation;
  // `message.complete` can end a phase while a goal/auto-continue followup is
  // about to start. Give the gateway a moment to send that followup's
  // `message.start`/delta, or the settlement `session.info running:false`,
  // before treating this as the end of the durable turn.
  QTimer::singleShot(1500, this, [this, session_id, generation]() {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto deferred = background_completions_.constFind(session_id);
    if (deferred == background_completions_.constEnd() ||
        deferred->generation != generation) {
      return;
    }
    const DeferredBackgroundCompletion completion = deferred.value();
    background_completions_.remove(session_id);
    // The user is looking at this chat again; the selected-session stream is
    // responsible for its own completion notice. Also never announce a turn
    // while the background status says it is still producing.
    if (state_.selected_session_id == session_id ||
        background_running_by_session_.value(session_id, false)) {
      return;
    }
    turn_prompt_by_session_.remove(session_id);
    turn_started_by_session_.remove(session_id);
    background_running_by_session_[session_id] = false;
    CompleteBackgroundTurn(&state_, session_id, completion.prompt,
                           completion.failure, completion.elapsed_ms,
                           completion.notify);
    NoteActivityLocked();
    PublishLocked();
    qInfo("background turn complete session=%.12s chars=%lld notify=%d",
          qUtf8Printable(session_id),
          static_cast<qint64>(completion.prompt.size()),
          completion.notify ? 1 : 0);
  });
}

QString ProfileWorker::StoredSessionKeyLocked(const QString& session_id) const {
  if (session_id.isEmpty()) {
    return state_.selected_session_id;
  }
  const auto alias = stored_session_by_runtime_.constFind(session_id);
  return alias == stored_session_by_runtime_.constEnd() ? session_id
                                                        : alias.value();
}

bool ProfileWorker::HasLocalPromptBubbleLocked(
    const QString& local_bubble_id) const {
  if (local_bubble_id.isEmpty()) {
    return false;
  }
  return std::any_of(state_.messages.begin(), state_.messages.end(),
                     [&local_bubble_id](const ChatMessage& message) {
                       return message.id == local_bubble_id;
                     });
}

void ProfileWorker::RemoveLocalPromptBubbleLocked(
    const QString& local_bubble_id) {
  if (local_bubble_id.isEmpty()) {
    return;
  }
  const auto target =
      std::find_if(state_.messages.begin(), state_.messages.end(),
                   [&local_bubble_id](const ChatMessage& message) {
                     return message.id == local_bubble_id;
                   });
  if (target != state_.messages.end()) {
    state_.messages.erase(target);
    PublishLocked();
  }
}

void ProfileWorker::RecordInjectedPrompt(const QString& text,
                                         const QString& admission_id) {
  if (shutting_down_ || text.trimmed().isEmpty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (!admission_id.isEmpty() &&
      !pending_prompts_.ClaimAnnouncement(admission_id)) {
    return;
  }
  AppendUserPromptLocked(text);
  PublishLocked();
}

void ProfileWorker::ForgetPendingAdmission(const QString& admission_id) {
  std::lock_guard<std::mutex> lock(mutex_);
  pending_prompts_.Forget(admission_id);
}

void ProfileWorker::Steer(const QString& text) { SteerWithCallback(text, {}); }

void ProfileWorker::SteerWithCallback(const QString& text, SteerCallback done) {
  // The idle-steer path hands a callback to the prompt queue, which invokes it
  // after the submit acknowledgement. Capture the callback by value so it does
  // not point at this stack frame once the method returns.
  auto finish = [done](bool ok, const QString& message) {
    if (done) {
      done(ok, message);
    }
  };
  if (shutting_down_ || socket_ == nullptr) {
    finish(false, QStringLiteral("gateway is not connected"));
    return;
  }
  if (text.trimmed().isEmpty()) {
    finish(false, QStringLiteral("the steer text is empty"));
    return;
  }
  QString session_id;
  int generation = -1;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    session_id = state_.selected_session_id;
    generation = execution_generation_;
  }
  if (generation < 0) {
    // Nothing has claimed this session since we attached, so there is no turn
    // to steer: send the words as the next prompt instead of erroring (the
    // desktop queues a steer typed at an idle chat the same way). Append now,
    // behind any prompt the user submitted earlier while the steer waits.
    Note(
        QStringLiteral("/steer: no turn is running, so the text was sent as "
                       "a new prompt"));
    SendPromptInternal(
        text, 0, {}, false, [finish](bool ok, const QString& message) {
          finish(ok, message.isEmpty() ? QStringLiteral("sent as a new prompt")
                                       : message);
        });
    return;
  }

  PromptOperation operation;
  operation.kind = PromptOperation::Kind::kSteer;
  operation.session_id = session_id;
  operation.text = text.trimmed();
  operation.execution_generation = generation;
  operation.done = std::move(done);
  operation.local_bubble_id =
      QUuid::createUuid().toString(QUuid::WithoutBraces);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_.selected_session_id == session_id) {
      // Append at submit time, not on the steer ACK. A prompt submitted while
      // the steer waits must appear after it, never before it. The running
      // turn already owns the turn state; do not start a new one here.
      AppendUserPromptLocked(operation.text, operation.local_bubble_id, false);
      PublishLocked();
    } else {
      operation.local_bubble_id.clear();
    }
  }
  // Steers share the prompt queue so an attachment-backed prompt and a steer
  // can never race on the socket. The callback fires from the response handler,
  // in exactly the order the user submitted them.
  prompt_operations_.PushBack(std::move(operation));
  StartNextPromptOperation();
}

void ProfileWorker::FinishHubRequest(quint64 token, const QString& route) {
  if (http_ == nullptr) {
    emit HubRequestFinished(token, QJsonObject(),
                            QStringLiteral("Gateway HTTP is not ready"));
    return;
  }
  QJsonDocument document;
  QString error;
  if (!http_->GetJson(route, &document, &error)) {
    emit HubRequestFinished(token, QJsonObject(), error);
    return;
  }
  emit HubRequestFinished(token, document.object(), QString());
}

void ProfileWorker::FinishActionRequest(quint64 token, const QString& method,
                                        const QString& route,
                                        const QJsonObject& body) {
  if (http_ == nullptr) {
    emit HubRequestFinished(token, QJsonObject(),
                            QStringLiteral("Gateway HTTP is not ready"));
    return;
  }
  QJsonDocument document;
  QString error;
  if (!http_->RequestJson(method, route, body, &document, &error)) {
    emit HubRequestFinished(token, QJsonObject(), error);
    return;
  }
  emit HubRequestFinished(token, document.object(), QString());
}

void ProfileWorker::FetchComputerUseStatus(quint64 token) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  FinishActionRequest(
      token, QStringLiteral("GET"),
      QStringLiteral("/api/tools/computer-use/status?profile=%1").arg(profile),
      QJsonObject());
}

void ProfileWorker::GrantComputerUsePermissions(quint64 token) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  FinishActionRequest(
      token, QStringLiteral("POST"),
      QStringLiteral("/api/tools/computer-use/permissions/grant?profile=%1")
          .arg(profile),
      QJsonObject());
}

void ProfileWorker::FetchActionStatus(quint64 token, const QString& name) {
  FinishActionRequest(
      token, QStringLiteral("GET"),
      QStringLiteral("/api/actions/%1/status?lines=200")
          .arg(QString::fromLatin1(QUrl::toPercentEncoding(name))),
      QJsonObject());
}

void ProfileWorker::SearchSessions(quint64 token, const QString& query,
                                   int limit) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  FinishHubRequest(
      token, QStringLiteral("/api/sessions/search?q=%1&limit=%2&profile=%3")
                 .arg(QString::fromLatin1(QUrl::toPercentEncoding(query)),
                      QString::number(limit), profile));
}

void ProfileWorker::FetchTerminalBackends(quint64 token) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  FinishActionRequest(
      token, QStringLiteral("GET"),
      QStringLiteral("/api/tools/terminal/backends?profile=%1").arg(profile),
      QJsonObject());
}

void ProfileWorker::SelectTerminalBackend(quint64 token,
                                          const QString& backend) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  FinishActionRequest(
      token, QStringLiteral("PUT"),
      QStringLiteral("/api/tools/terminal/backend?profile=%1").arg(profile),
      QJsonObject{{QStringLiteral("backend"), backend}});
}

void ProfileWorker::FetchToolsetModels(quint64 token, const QString& name,
                                       const QString& provider) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  QString route =
      QStringLiteral("/api/tools/toolsets/%1/models?profile=%2")
          .arg(QString::fromLatin1(QUrl::toPercentEncoding(name)), profile);
  if (!provider.isEmpty()) {
    route += QStringLiteral("&provider=%1")
                 .arg(QString::fromLatin1(QUrl::toPercentEncoding(provider)));
  }
  FinishActionRequest(token, QStringLiteral("GET"), route, QJsonObject());
}

void ProfileWorker::SelectToolsetModel(quint64 token, const QString& name,
                                       const QString& model,
                                       const QString& provider) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  FinishActionRequest(
      token, QStringLiteral("PUT"),
      QStringLiteral("/api/tools/toolsets/%1/model?profile=%2")
          .arg(QString::fromLatin1(QUrl::toPercentEncoding(name)), profile),
      QJsonObject{{QStringLiteral("model"), model},
                  {QStringLiteral("provider"), provider}});
}

void ProfileWorker::FetchSkillHubSources(quint64 token) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  FinishHubRequest(
      token, QStringLiteral("/api/skills/hub/sources?profile=%1").arg(profile));
}

void ProfileWorker::SearchSkillHub(quint64 token, const QString& query,
                                   const QString& source, int limit) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  const QString route =
      QStringLiteral(
          "/api/skills/hub/search?q=%1&source=%2&limit=%3&profile=%4")
          .arg(QString::fromLatin1(QUrl::toPercentEncoding(query)),
               QString::fromLatin1(QUrl::toPercentEncoding(source)),
               QString::number(limit), profile);
  FinishHubRequest(token, route);
}

void ProfileWorker::PreviewSkillHub(quint64 token, const QString& identifier) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  FinishHubRequest(
      token, QStringLiteral("/api/skills/hub/preview?identifier=%1&profile=%2")
                 .arg(QString::fromLatin1(QUrl::toPercentEncoding(identifier)),
                      profile));
}

void ProfileWorker::ScanSkillHub(quint64 token, const QString& identifier) {
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  FinishHubRequest(
      token, QStringLiteral("/api/skills/hub/scan?identifier=%1&profile=%2")
                 .arg(QString::fromLatin1(QUrl::toPercentEncoding(identifier)),
                      profile));
}

void ProfileWorker::SendRpc(quint64 token, const QString& method,
                            const QJsonObject& params) {
  if (shutting_down_ || socket_ == nullptr || method.isEmpty()) {
    emit RpcFinished(token, QJsonObject(),
                     QStringLiteral("Gateway is not connected"));
    return;
  }
  const int id = socket_->RequestRpc(method, params);
  if (id < 0) {
    qWarning("rpc not sent method=%s: gateway socket is disconnected",
             qUtf8Printable(method));
    emit RpcFinished(token, QJsonObject(),
                     QStringLiteral("Gateway is not connected"));
    return;
  }
  pending_rpc_[id] = token;
}

void ProfileWorker::BranchSession(quint64 token, const QString& session_id,
                                  qint64 through_message_id) {
  if (shutting_down_ || socket_ == nullptr || !socket_->IsConnected()) {
    emit RpcFinished(token, QJsonObject(),
                     QStringLiteral("Gateway is not connected"));
    return;
  }
  int revision = 0;
  int generation = -1;
  if (!FetchMutationFence(session_id, &revision, &generation)) {
    emit RpcFinished(token, QJsonObject(),
                     QStringLiteral("Could not read the chat's revision"));
    return;
  }
  const QJsonObject payload{
      {QStringLiteral("through_message_id"), through_message_id}};
  const int id = socket_->SessionMutate(session_id, QStringLiteral("branch"),
                                        payload, revision, generation);
  if (id < 0) {
    emit RpcFinished(token, QJsonObject(),
                     QStringLiteral("Gateway is not connected"));
    return;
  }
  qInfo("branch profile=%s row=%lld revision=%d generation=%d",
        qUtf8Printable(name_), static_cast<qint64>(through_message_id),
        revision, generation);
  pending_rpc_[id] = token;
}

void ProfileWorker::SpeakText(quint64 token, const QString& text) {
  if (http_ == nullptr) {
    emit SpeechFinished(token, QJsonObject(),
                        QStringLiteral("Gateway HTTP is not ready"));
    return;
  }
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  const QString route =
      QStringLiteral("/api/audio/speak?profile=%1").arg(profile);
  QJsonDocument document;
  QString error;
  if (!http_->PostJson(route, QJsonObject{{QStringLiteral("text"), text}},
                       &document, &error)) {
    emit SpeechFinished(token, QJsonObject(), error);
    return;
  }
  emit SpeechFinished(token, document.object(), QString());
}

void ProfileWorker::TranscribeAudio(quint64 token, const QString& path) {
  if (http_ == nullptr) {
    emit TranscriptionFinished(token, QJsonObject(),
                               QStringLiteral("Gateway HTTP is not ready"));
    return;
  }
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    emit TranscriptionFinished(token, QJsonObject(),
                               QStringLiteral("Could not read the recording."));
    return;
  }
  constexpr qint64 kMaxUploadBytes = 24 * 1024 * 1024;
  if (file.size() <= 0 || file.size() > kMaxUploadBytes) {
    emit TranscriptionFinished(
        token, QJsonObject(),
        QStringLiteral("Pick a recording smaller than 24 MB."));
    return;
  }
  const QString mime = AudioMimeForFilePath(path);
  if (mime.isEmpty()) {
    emit TranscriptionFinished(
        token, QJsonObject(),
        QStringLiteral("Unsupported recording type. Use WAV, MP3, M4A, OGG, "
                       "FLAC or WebM."));
    return;
  }
  const QString data_url = EncodeAudioDataUrl(file.readAll(), mime);
  if (data_url.isEmpty()) {
    emit TranscriptionFinished(token, QJsonObject(),
                               QStringLiteral("The recording is empty."));
    return;
  }
  const QString profile = QString::fromLatin1(QUrl::toPercentEncoding(name_));
  QJsonDocument document;
  QString error;
  if (!http_->PostJson(
          QStringLiteral("/api/audio/transcribe?profile=%1").arg(profile),
          QJsonObject{{QStringLiteral("data_url"), data_url},
                      {QStringLiteral("mime_type"), mime}},
          &document, &error)) {
    emit TranscriptionFinished(token, QJsonObject(), error);
    return;
  }
  emit TranscriptionFinished(token, document.object(), QString());
}

void ProfileWorker::FetchInbox() {
  if (shutting_down_ || socket_ == nullptr || !socket_->IsConnected() ||
      inbox_unsupported_) {
    return;
  }
  if (pending_inbox_id_ >= 0) {
    return;  // one read in flight at a time
  }
  QJsonObject params{{QStringLiteral("limit"), 200}};
  if (!name_.isEmpty()) {
    params.insert(QStringLiteral("profile"), name_);
  }
  const int id = socket_->RequestRpc(QStringLiteral("inbox.list"), params);
  if (id >= 0) {
    pending_inbox_id_ = id;
  }
}

void ProfileWorker::OnInboxStatus(const QJsonObject& result,
                                  const QString& error) {
  if (!error.isEmpty()) {
    // An older gateway has no inbox RPC; keep the page honest instead of
    // retrying a method that will never exist.
    if (error.contains(QStringLiteral("unknown_method")) ||
        error.contains(QStringLiteral("-32601"))) {
      inbox_unsupported_ = true;
    }
    qInfo("inbox.list failed profile=%s: %s", qUtf8Printable(name_),
          qUtf8Printable(error));
    CommitPageFetch(QStringLiteral("inbox"),
                    page_fetch_serials_.value(QStringLiteral("inbox")),
                    QJsonObject(), error, true);
    return;
  }
  const QJsonArray items = result.value(QStringLiteral("items")).toArray();
  const int unread = result.value(QStringLiteral("unread_count")).toInt();
  qInfo("inbox profile=%s items=%lld unread=%d", qUtf8Printable(name_),
        static_cast<qint64>(items.size()), unread);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.inbox_unread = unread;
  }
  QJsonObject data;
  data.insert(QStringLiteral("items"), items);
  data.insert(QStringLiteral("unread_count"), unread);
  CommitPageFetch(QStringLiteral("inbox"),
                  page_fetch_serials_.value(QStringLiteral("inbox")), data,
                  QString(), true);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    PublishLocked();
  }
}

void ProfileWorker::FetchProviderAuthStatus() {
  if (shutting_down_ || socket_ == nullptr || !socket_->IsConnected()) {
    return;
  }
  const int id = socket_->RequestRpc(
      QStringLiteral("provider.auth.status"),
      name_.isEmpty() ? QJsonObject()
                      : QJsonObject{{QStringLiteral("profile"), name_}});
  if (id < 0) {
    return;
  }
  pending_provider_auth_id_ = id;
}

void ProfileWorker::OnProviderAuthStatus(const QJsonObject& result,
                                         const QString& error) {
  if (!error.isEmpty()) {
    qInfo("provider.auth.status failed profile=%s: %s", qUtf8Printable(name_),
          qUtf8Printable(error));
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<ProviderAuthHealth> next;
  const QJsonArray providers =
      result.value(QStringLiteral("providers")).toArray();
  for (const QJsonValue& value : providers) {
    const QJsonObject payload = value.toObject();
    if (payload.value(QStringLiteral("status"))
            .toString()
            .trimmed()
            .toLower() != QStringLiteral("stale")) {
      continue;
    }
    ProviderAuthHealth entry;
    entry.provider = payload.value(QStringLiteral("provider"))
                         .toString()
                         .trimmed()
                         .toLower();
    if (entry.provider.isEmpty()) {
      continue;
    }
    entry.label =
        payload.value(QStringLiteral("provider_label")).toString().trimmed();
    if (entry.label.isEmpty()) {
      entry.label = entry.provider;
    }
    entry.reason =
        payload.value(QStringLiteral("reason")).toString().trimmed().toLower();
    entry.detail = payload.value(QStringLiteral("detail")).toString().trimmed();
    entry.cli_command =
        payload.value(QStringLiteral("cli_command")).toString().trimmed();
    entry.checked_at = payload.value(QStringLiteral("checked_at")).toDouble();
    next.push_back(std::move(entry));
  }
  const auto same = [](const ProviderAuthHealth& a,
                       const ProviderAuthHealth& b) {
    return a.provider == b.provider && a.reason == b.reason &&
           a.detail == b.detail && a.label == b.label;
  };
  if (next.size() == state_.provider_auth_health.size() &&
      std::equal(next.begin(), next.end(), state_.provider_auth_health.begin(),
                 same)) {
    return;
  }
  state_.provider_auth_health = std::move(next);
  ++state_.provider_auth_serial;
  ++state_.gateway_notice_serial;
  // Warnings are rebuilt from the list rather than patched one provider at a
  // time: the answer is the whole truth, including providers that recovered.
  state_.gateway_notices.erase(
      std::remove_if(state_.gateway_notices.begin(),
                     state_.gateway_notices.end(),
                     [](const GatewayNotice& notice) {
                       return notice.kind == QStringLiteral("provider_auth");
                     }),
      state_.gateway_notices.end());
  for (const ProviderAuthHealth& entry : state_.provider_auth_health) {
    UpsertGatewayNotice(
        &state_.gateway_notices,
        QJsonObject{{QStringLiteral("key"),
                     QStringLiteral("provider.auth.%1").arg(entry.provider)},
                    {QStringLiteral("level"), QStringLiteral("warning")},
                    {QStringLiteral("kind"), QStringLiteral("provider_auth")},
                    {QStringLiteral("text"),
                     ProviderAuthNoticeLine(QJsonObject{
                         {QStringLiteral("provider"), entry.provider},
                         {QStringLiteral("provider_label"), entry.label},
                         {QStringLiteral("reason"), entry.reason},
                         {QStringLiteral("detail"), entry.detail},
                         {QStringLiteral("cli_command"), entry.cli_command}})}},
        state_.gateway_notice_serial);
  }
  PublishLocked();
}

void ProfileWorker::FetchSlashCatalog() {
  if (shutting_down_ || socket_ == nullptr) {
    return;
  }
  QString session_id;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    session_id = state_.selected_session_id;
  }
  // `commands.catalog` resolves the calling session to find its workspace, and
  // answers `not_found` for a cached/durable id this gateway process does not
  // hold. The catalog is per profile, not per session, so an id the gateway
  // already refused is dropped instead of costing the profile its palette.
  if (!session_id.isEmpty() && session_id == catalog_session_rejected_) {
    session_id.clear();
  }
  const int id =
      socket_->FetchCommandCatalog(session_id, !catalog_profile_rejected_);
  if (id < 0) {
    // Not connected, so nothing went out: leave `catalog_requested_` clear and
    // let the next connect ask, instead of freezing this profile on the
    // built-in command list for the rest of the process.
    return;
  }
  catalog_requested_ = true;
  pending_catalog_id_ = id;
  pending_catalog_session_ = session_id;
}

void ProfileWorker::AttachFile(const QString& local_path) {
  if (shutting_down_ || http_ == nullptr || local_path.isEmpty()) {
    return;
  }
  // The gateway's /api/chat/file-upload route is mounted only on the Webapp
  // surface (404 on the native API), and this app runs as the same user on the
  // same host, so stage the file the way the route does: a unique 0600 copy
  // under the profile's uploads/ directory.
  QDir uploads(home_ + QStringLiteral("/uploads"));
  if (!uploads.exists() && !uploads.mkpath(QStringLiteral("."))) {
    PublishError(QStringLiteral("cannot create %1").arg(uploads.path()));
    return;
  }
  const QString staged_name =
      QStringLiteral("native-%1-%2")
          .arg(QUuid::createUuid().toString(QUuid::WithoutBraces).left(12),
               QFileInfo(local_path).fileName());
  const QString uploaded = uploads.filePath(staged_name);
  if (!QFile::copy(local_path, uploaded)) {
    PublishError(QStringLiteral("cannot copy %1").arg(local_path));
    return;
  }
  QFile::setPermissions(uploaded,
                        QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.attachments.append(uploaded);
    ++state_.attachment_serial;
    PublishLocked();
  }
  qInfo("attached profile=%s path=%s", qUtf8Printable(name_),
        qUtf8Printable(uploaded));
}

void ProfileWorker::PageAction(const QString& page, const QString& method,
                               const QString& path, const QJsonObject& body) {
  if (shutting_down_ || http_ == nullptr || path.isEmpty()) {
    return;
  }
  // Session mutations need the worker's fenced paths (request id, expected
  // revision and, for delete, expected generation). A raw PATCH/DELETE from a
  // settings page would otherwise be refused with client_upgrade_required.
  if (page == QStringLiteral("sessions") &&
      (method == QStringLiteral("PATCH") ||
       method == QStringLiteral("DELETE"))) {
    const QString prefix = QStringLiteral("/api/sessions/");
    if (path.startsWith(prefix)) {
      QString session_id = path.mid(prefix.size());
      const int query = session_id.indexOf(QLatin1Char('?'));
      if (query >= 0) {
        session_id = session_id.left(query);
      }
      if (!session_id.isEmpty()) {
        if (method == QStringLiteral("PATCH")) {
          PatchSession(session_id, body);
        } else {
          DeleteSession(session_id);
        }
        FetchPage(page);
        return;
      }
    }
  }
  QJsonDocument document;
  QString error;
  if (!http_->RequestJson(method, path, body, &document, &error)) {
    std::lock_guard<std::mutex> lock(mutex_);
    PageState& state = state_.pages[page];
    state.loading = false;
    state.error = error;
    PublishLocked();
    qInfo("settings action failed profile=%s %s %s: %s", qUtf8Printable(name_),
          qUtf8Printable(method), qUtf8Printable(path), qUtf8Printable(error));
    return;
  }

  qInfo("settings action result profile=%s %s %s -> %s", qUtf8Printable(name_),
        qUtf8Printable(method), qUtf8Printable(path),
        qUtf8Printable(QString::fromUtf8(
            QJsonDocument(document.object()).toJson(QJsonDocument::Compact))));
  // Re-read the page so an action is reflected from the backend's own state
  // rather than an optimistic local edit.
  if (page.startsWith(QStringLiteral("memory:"))) {
    // Saving a provider field also changes the memory status snapshot (secret
    // badges, readiness), so refresh both the provider and its parent page.
    FetchPage(page);
    FetchPage(QStringLiteral("memory"));
  } else {
    FetchPage(page);
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    // A created webhook's secret is returned exactly once, so surface the
    // server's response instead of a generic "applied" notice.
    const QJsonObject result = document.object();
    const QString secret = result.value(QStringLiteral("secret")).toString();
    const QString message = result.value(QStringLiteral("message")).toString();
    const QString action_id =
        result.value(QStringLiteral("action_id")).toString();
    QString notice;
    if (!secret.isEmpty()) {
      notice = QStringLiteral("Secret (copy now): %1").arg(secret);
    } else if (result.value(QStringLiteral("ok")).isBool() &&
               !result.value(QStringLiteral("ok")).toBool()) {
      notice = message.isEmpty()
                   ? result.value(QStringLiteral("error")).toString()
                   : message;
    } else if (!message.isEmpty()) {
      notice = message;
    } else if (result.value(QStringLiteral("already_running")).toBool()) {
      notice = QStringLiteral("Action is already running.");
    } else if (!action_id.isEmpty()) {
      notice = QStringLiteral("%1 started (action %2).").arg(method, action_id);
    } else {
      notice = QStringLiteral("%1 applied").arg(method);
    }
    state_.pages[page].notice = notice;
    PublishLocked();
  }
  qInfo("settings action profile=%s %s %s", qUtf8Printable(name_),
        qUtf8Printable(method), qUtf8Printable(path));
}

// State of one composer-history walk: a chain of pages, read only to fill
// Up-arrow recall, so it runs behind the visible transcript and never blocks
// the worker waiting for its own answers.
struct ProfileWorker::ComposerHistoryWalk {
  QString session_id;
  quint64 serial = 0;
  int offset = 0;
  bool failed = false;
  std::vector<std::pair<qint64, QString>> rows;
};

void ProfileWorker::FetchMessages(const QString& session_id) {
  if (shutting_down_ || http_ == nullptr || session_id.isEmpty()) {
    return;
  }
  StallMonitor::Activity activity(QStringLiteral("fetch messages"));
  // The transcript page is read off this thread. A queued `SelectSession` can
  // land while it is in flight, so the answer is applied under a serial and
  // only if it still answers for the selected chat.
  const quint64 serial = ++messages_fetch_serial_;
  http_->GetJsonAsync(
      QStringLiteral("/api/sessions/%1/messages?limit=%2&order=latest")
          .arg(session_id)
          .arg(kMessageFetchLimit),
      this, [this, session_id, serial](const GatewayHttp::Reply& reply) {
        if (shutting_down_ || serial != messages_fetch_serial_) {
          return;
        }
        if (!reply.ok) {
          PublishError(reply.error);
          return;
        }
        ApplyMessagePage(session_id, reply.document, serial);
      });
}

void ProfileWorker::ApplyMessagePage(const QString& session_id,
                                     const QJsonDocument& document,
                                     quint64 serial) {
  const QJsonArray rows =
      document.object().value(QStringLiteral("messages")).toArray();
  std::vector<ChatMessage> messages;
  messages.reserve(static_cast<std::size_t>(rows.size()));

  for (const QJsonValue& value : rows) {
    const QJsonObject row = value.toObject();
    const QString role = row.value(QStringLiteral("role")).toString();
    const QString content = row.value(QStringLiteral("content")).toString();
    const QString reasoning = ReasoningTextFromRow(row);
    const QDateTime timestamp = MessageTime(row);
    const qint64 row_id =
        static_cast<qint64>(row.value(QStringLiteral("id")).toDouble());
    const std::vector<ChatReaction> reactions =
        ParseChatReactions(DisplayReactions(row));

    if (role == QStringLiteral("user")) {
      const QString visible = VisibleUserPromptText(content);
      ChatMessage message;
      message.row_id = row_id;
      message.role = MessageRole::kUser;
      message.author = QStringLiteral("You");
      message.timestamp = timestamp;
      message.raw_text = visible;
      message.blocks = ParseMarkdown(visible);
      message.reactions = reactions;
      messages.push_back(std::move(message));
      continue;
    }

    if (role == QStringLiteral("assistant")) {
      // A reasoning-only assistant row has no content, but it is still a
      // durable transcript row. Dropping it here made a completed turn lose
      // its thinking section on the refresh 700 ms after completion.
      if (!content.trimmed().isEmpty() || !reasoning.trimmed().isEmpty()) {
        ChatMessage message;
        message.row_id = row_id;
        message.role = MessageRole::kAssistant;
        message.author = QStringLiteral("Hermes");
        message.timestamp = timestamp;
        message.reasoning = reasoning;
        message.raw_text = content;
        message.blocks = ParseMarkdown(content);
        message.reactions = reactions;
        messages.push_back(std::move(message));
      }
      // Tool calls live on the assistant row, but the transcript renders the
      // matching `tool` result row below. Rendering both duplicated every
      // call as an arguments row followed by its result.
      continue;
    }

    if (role == QStringLiteral("tool")) {
      MessageBlock block;
      block.kind = BlockKind::kTool;
      block.text = row.value(QStringLiteral("tool_name"))
                       .toString(QStringLiteral("tool"));
      block.detail = content.trimmed().isEmpty() ? QStringLiteral("completed")
                                                 : ToolOutput(content);
      block.id = row.value(QStringLiteral("tool_call_id")).toString();
      // History repeats one tool row per call; fold consecutive calls into a
      // single message so the transcript can show one collapsed action group.
      const bool append_to_last =
          !messages.empty() &&
          messages.back().role == MessageRole::kAssistant &&
          !messages.back().blocks.empty() &&
          std::all_of(messages.back().blocks.begin(),
                      messages.back().blocks.end(),
                      [](const MessageBlock& existing) {
                        return existing.kind == BlockKind::kTool;
                      });
      if (append_to_last) {
        messages.back().blocks.push_back(std::move(block));
        continue;
      }
      ChatMessage message;
      message.row_id = row_id;
      message.id = block.id;
      message.role = MessageRole::kAssistant;
      message.author = QStringLiteral("Hermes");
      message.timestamp = timestamp;
      message.blocks.push_back(std::move(block));
      messages.push_back(std::move(message));
    }
  }

  const bool transcript_page_complete = rows.size() < kMessageFetchLimit;
  if (messages.size() > kRenderMessageLimit) {
    std::size_t start = messages.size() - kRenderMessageLimit;
    const std::size_t lookback = start > 40 ? start - 40 : 0;
    for (std::size_t index = start; index > lookback; --index) {
      if (messages[index - 1].role == MessageRole::kUser) {
        start = index - 1;
        break;
      }
    }
    messages.erase(messages.begin(),
                   messages.begin() + static_cast<std::ptrdiff_t>(start));
  }

  // The transcript page above intentionally contains only live rows. Ask for
  // the display lineage separately so compaction-archived user prompts remain
  // recallable without painting them into the visible transcript.
  QStringList composer_history;
  bool history_fetched = false;
  const auto cached_history = composer_history_cache_.constFind(session_id);
  if (cached_history != composer_history_cache_.cend()) {
    composer_history = cached_history.value();
    history_fetched = true;
  } else if (transcript_page_complete) {
    // The newest page was not full, so there is no older page. It already
    // contains every user prompt in the session; derive recall from it
    // instead of making another request (and another full page walk) just to
    // rediscover the same rows.
    for (auto it = messages.rbegin(); it != messages.rend(); ++it) {
      if (it->role != MessageRole::kUser || it->raw_text.trimmed().isEmpty()) {
        continue;
      }
      composer_history.append(it->raw_text);
    }
    composer_history_cache_.insert(session_id, composer_history);
    history_fetched = true;
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    // `GetJson` spins a nested event loop on this thread, so a queued
    // `SelectSession` can land while this page is in flight. Applying it now
    // would paint another chat's transcript under the newly selected header.
    if (state_.selected_session_id != session_id) {
      return;
    }
    // REST history is authoritative for completed rows, but its write can
    // land just after `message.complete`. Keep the live transcript for a
    // recent reasoning-only turn the backend has not projected yet instead of
    // blinking the thinking section out (desktop #118755). Once the row lands,
    // the normal hydration path takes over; reasoning omitted from that row is
    // carried across below.
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime newest_hydrated =
        messages.empty() ? QDateTime() : messages.back().timestamp;
    bool keep_live = false;
    for (auto it = state_.messages.rbegin(); it != state_.messages.rend();
         ++it) {
      if (it->role != MessageRole::kAssistant ||
          it->reasoning.trimmed().isEmpty()) {
        continue;
      }
      if (!it->timestamp.isValid() || it->timestamp.secsTo(now) > 10 * 60 ||
          HistoryContainsAssistant(messages, *it)) {
        continue;
      }
      // If REST already carries rows well past this live assistant, the
      // stream is stale (a dropped subscription or a replaced turn). Prefer
      // the page so reconciliation can repair the transcript instead of
      // keeping the frozen live tail.
      if (newest_hydrated.isValid() &&
          it->timestamp.secsTo(newest_hydrated) > 30) {
        continue;
      }
      keep_live = true;
      break;
    }
    PreserveLiveReasoning(&messages, state_.messages);
    // A REST page can be older than the prompt that just went out (the
    // `message.complete` refresh races the commit). Keep the optimistic user
    // row so an injected prompt never disappears after it was accepted.
    PreservePendingUserMessages(&messages, state_.messages);
    // The same race applies to the completed assistant answer: history can
    // return before the backend projects the final row. Keep that live answer
    // until the page contains it, otherwise the transcript appears to lose the
    // turn until the next prompt triggers another refresh.
    PreserveLiveAssistant(&messages, state_.messages);
    if (!keep_live) {
      state_.messages = std::move(messages);
    }
    if (history_fetched) {
      state_.composer_history = std::move(composer_history);
    }
    state_.error_text.clear();
    if (state_.running || HasStartedPendingAdmission(state_)) {
      if (state_.status_text != QStringLiteral("stopping")) {
        state_.status_text = QStringLiteral("working");
      }
    } else if (state_.status_text != QStringLiteral("stopped")) {
      // A settled Stop outranks a between-turn projection: it stays the status
      // of this chat until the next turn replaces it.
      state_.status_text = QStringLiteral("ready");
    }
    history_loaded_ = true;
    // Paint the transcript before looking for older composer history. For a
    // compacted session the history walk can take twenty sequential REST
    // requests; making the visible chat wait on it made long sessions feel
    // stuck on "loading".
    PublishLocked();
  }

  if (!history_fetched) {
    // The newest page is full, so the lineage may continue in older pages.
    // Only Up-arrow recall needs it, so it is read as a chain of background
    // pages rather than twenty blocking round trips on this thread.
    StartComposerHistory(session_id, serial);
  }
}

void ProfileWorker::StartComposerHistory(const QString& session_id,
                                         quint64 serial) {
  auto walk = std::make_shared<ComposerHistoryWalk>();
  walk->session_id = session_id;
  walk->serial = serial;
  FetchComposerHistoryPage(walk);
}

void ProfileWorker::FetchComposerHistoryPage(
    const std::shared_ptr<ComposerHistoryWalk>& walk) {
  if (shutting_down_ || http_ == nullptr) {
    return;
  }
  const int offset = walk->offset;
  http_->GetJsonAsync(
      QStringLiteral("/api/sessions/%1/messages?limit=%2&offset=%3&order=latest"
                     "&include_compacted=true")
          .arg(walk->session_id)
          .arg(kMessageFetchLimit)
          .arg(offset),
      this, [this, walk, offset](const GatewayHttp::Reply& reply) {
        if (shutting_down_ || walk->serial != messages_fetch_serial_) {
          return;
        }
        if (!reply.ok) {
          walk->failed = true;
          FinishComposerHistory(walk);
          return;
        }
        const QJsonArray history_messages =
            reply.document.object().value(QStringLiteral("messages")).toArray();
        for (const QJsonValue& value : history_messages) {
          const QJsonObject row = value.toObject();
          const QString role = row.value(QStringLiteral("role")).toString();
          const QString content =
              row.value(QStringLiteral("content")).toString();
          if (role == QStringLiteral("user") && !content.trimmed().isEmpty()) {
            walk->rows.emplace_back(
                static_cast<qint64>(row.value(QStringLiteral("id")).toDouble()),
                VisibleUserPromptText(content));
          }
        }
        walk->offset = offset + kMessageFetchLimit;
        if (history_messages.size() < kMessageFetchLimit ||
            walk->offset >= kComposerHistoryFetchLimit) {
          FinishComposerHistory(walk);
          return;
        }
        FetchComposerHistoryPage(walk);
      });
}

void ProfileWorker::FinishComposerHistory(
    const std::shared_ptr<ComposerHistoryWalk>& walk) {
  if (walk->rows.empty()) {
    return;
  }
  std::sort(walk->rows.begin(), walk->rows.end(),
            [](const auto& left, const auto& right) {
              return left.first < right.first;
            });
  QStringList composer_history;
  for (auto it = walk->rows.rbegin(); it != walk->rows.rend(); ++it) {
    if (it->second.trimmed().isEmpty()) {
      continue;
    }
    composer_history.append(it->second);
  }
  // A failed HTTP page should be retried on the next refresh. A lineage that
  // merely hit the safety cap is still worth caching so every refresh does not
  // repeat the full walk.
  if (!walk->failed) {
    composer_history_cache_.insert(walk->session_id, composer_history);
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_.selected_session_id != walk->session_id) {
      return;
    }
    state_.composer_history = std::move(composer_history);
    PublishLocked();
  }
}

void ProfileWorker::OnSocketConnected(const QString& subprotocol) {
  Q_UNUSED(subprotocol);
  if (shutting_down_) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.connected = true;
    state_.gateway_ready = false;
    if (state_.running || HasStartedPendingAdmission(state_)) {
      if (state_.status_text != QStringLiteral("stopping")) {
        state_.status_text = QStringLiteral("working");
      }
    } else if (state_.status_text != QStringLiteral("stopped")) {
      state_.status_text = QStringLiteral("ready");
    }
    PublishLocked();
  }
  // A reconnect may land on a gateway with a new registry or a fresh skill
  // root: refetch instead of serving the list from the previous connection.
  catalog_requested_ = false;
  if (pending_new_session_) {
    pending_new_session_ = false;
    const QString cwd = pending_new_session_cwd_;
    const QString project_id = pending_new_session_project_id_;
    pending_new_session_cwd_.clear();
    pending_new_session_project_id_.clear();
    NewSessionInDir(cwd, project_id);
    return;
  }
  AttachIfForeground();
  // The gateway owns OAuth sign-in health; ask on every connect so a provider
  // that expired while this client was away still warns.
  FetchProviderAuthStatus();
  FetchInbox();
}

void ProfileWorker::OnSocketDisconnected() {
  if (shutting_down_) {
    return;
  }
  std::vector<SteerCallback> prompt_callbacks;
  QStringList local_bubbles;
  for (PromptOperation& operation : prompt_operations_.operations()) {
    if (operation.done) {
      prompt_callbacks.push_back(std::move(operation.done));
    }
    if (!operation.local_bubble_id.isEmpty()) {
      local_bubbles.push_back(operation.local_bubble_id);
    }
  }
  prompt_operations_.Clear();
  if (!local_bubbles.isEmpty()) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const QString& id : local_bubbles) {
      RemoveLocalPromptBubbleLocked(id);
    }
  }
  pending_interrupts_.clear();
  pending_commands_.clear();
  for (DeferredPrompt& prompt : deferred_prompts_) {
    if (prompt.done) {
      prompt_callbacks.push_back(std::move(prompt.done));
    }
  }
  deferred_prompts_.clear();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.connected = false;
    state_.gateway_ready = false;
    state_.status_text = QStringLiteral("reconnecting");
    attached_session_id_.clear();
    subscribed_requested_id_.clear();
    subscribed_session_id_.clear();
    attach_retries_ = 0;
    runtime_session_id_.clear();
    stored_session_by_runtime_.clear();
    pending_session_mutations_.clear();
    pending_resume_id_ = -1;
    pending_resume_session_.clear();
    pending_receipt_id_ = -1;
    state_.requests.clear();
    PublishLocked();
  }
  for (auto& done : prompt_callbacks) {
    done(false, QStringLiteral(
                    "Gateway disconnected before the prompt was acknowledged"));
  }
}

void ProfileWorker::OnReplayGap(const QString& session_id) {
  if (shutting_down_) {
    return;
  }
  QString selected;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_.selected_session_id.isEmpty()) {
      return;
    }
    if (!session_id.isEmpty() && session_id != state_.selected_session_id &&
        session_id != runtime_session_id_) {
      return;
    }
    history_loaded_ = false;
    selected = state_.selected_session_id;
  }
  FetchMessages(selected);
}

void ProfileWorker::AcceptConnectionRequest(const QString& session_id,
                                            const QJsonObject& payload) {
  if (shutting_down_) {
    return;
  }
  ConnectionOperation operation = ParseConnectionOperation(payload);
  if (operation.op_id.isEmpty() ||
      (operation.targets.empty() && operation.suggested.empty())) {
    return;
  }
  PendingRequest request;
  request.id = operation.op_id;
  request.method = QStringLiteral("connection");
  request.via_rpc = true;
  request.session_id =
      session_id.isEmpty()
          ? payload.value(QStringLiteral("session_id")).toString()
          : session_id;
  request.title = operation.targets.empty()
                      ? QStringLiteral("Connector directory")
                      : QStringLiteral("Connection needed");
  if (operation.targets.empty()) {
    request.detail = QStringLiteral("Suggested connectors: %1")
                         .arg(operation.suggested.join(QStringLiteral(", ")));
  } else {
    request.detail =
        QStringLiteral("%1 target%2 · backend-owned state")
            .arg(operation.targets.size())
            .arg(operation.targets.size() == 1 ? QString()
                                               : QStringLiteral("s"));
  }
  request.revision = operation.seq;
  request.connection = std::move(operation);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (PendingRequest& existing : state_.requests) {
      if (existing.id == request.id) {
        // A reconnect can re-deliver the request; keep the card but take the
        // newer authoritative snapshot.
        existing.connection = std::move(request.connection);
        ++existing.revision;
        PublishLocked();
        return;
      }
    }
    state_.requests.push_back(std::move(request));
    PublishLocked();
  }
  qInfo("connection request profile=%s op=%s", qUtf8Printable(name_),
        qUtf8Printable(payload.value(QStringLiteral("op_id")).toString()));
}

void ProfileWorker::RememberAccountOperation(const QJsonObject& result) {
  if (shutting_down_) {
    return;
  }
  ConnectionOperation operation = ParseConnectionOperation(result);
  if (operation.op_id.isEmpty()) {
    return;
  }
  operation.owner_type = QStringLiteral("account");
  std::lock_guard<std::mutex> lock(mutex_);
  StoreAccountOperationLocked(std::move(operation));
  PublishLocked();
}

void ProfileWorker::StoreAccountOperationLocked(ConnectionOperation operation) {
  const auto existing = std::find_if(
      state_.account_operations.begin(), state_.account_operations.end(),
      [&operation](const ConnectionOperation& candidate) {
        return candidate.op_id == operation.op_id;
      });
  if (existing != state_.account_operations.end()) {
    // Broadcasts reject equal sequence numbers; replies only reject older
    // ones. Treat equal as an authoritative refresh so both paths converge.
    if (operation.seq > 0 && existing->seq > 0 &&
        operation.seq < existing->seq) {
      return;
    }
    for (ConnectionTarget& target : operation.targets) {
      const auto old =
          std::find_if(existing->targets.begin(), existing->targets.end(),
                       [&target](const ConnectionTarget& candidate) {
                         return candidate.name == target.name;
                       });
      if (old != existing->targets.end()) {
        MergeConnectionTargetMetadata(&target, *old);
      }
    }
    *existing = std::move(operation);
  } else {
    state_.account_operations.push_back(std::move(operation));
  }
  constexpr std::size_t kMaxAccountOperations = 12;
  while (state_.account_operations.size() > kMaxAccountOperations) {
    state_.account_operations.erase(state_.account_operations.begin());
  }
  ++state_.revision;
}

void ProfileWorker::ApplyConnectionUpdate(const QString& session_id,
                                          const QJsonObject& payload) {
  ConnectionOperation operation = ParseConnectionOperation(payload);
  if (operation.op_id.isEmpty()) {
    return;
  }
  if (operation.owner_type == QStringLiteral("account")) {
    std::lock_guard<std::mutex> lock(mutex_);
    StoreAccountOperationLocked(std::move(operation));
    PublishLocked();
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  for (auto it = state_.requests.begin(); it != state_.requests.end(); ++it) {
    if (it->method != QStringLiteral("connection") ||
        it->id != operation.op_id) {
      continue;
    }
    // `seq` is the operation's monotonic write counter. A frame that is not
    // higher than the one the card holds cannot move a row, even when it
    // arrives after a local optimistic state change.
    if (operation.seq > 0 && it->connection.seq > 0 &&
        operation.seq <= it->connection.seq) {
      return;
    }
    if (operation.tool_call_id.isEmpty()) {
      operation.tool_call_id = it->connection.tool_call_id;
    }
    if (operation.suggested.empty()) {
      operation.suggested = it->connection.suggested;
    }
    for (ConnectionTarget& target : operation.targets) {
      const auto old = std::find_if(
          it->connection.targets.begin(), it->connection.targets.end(),
          [&target](const ConnectionTarget& candidate) {
            return candidate.name == target.name;
          });
      if (old != it->connection.targets.end()) {
        MergeConnectionTargetMetadata(&target, *old);
      }
    }
    const bool settled = operation.settled;
    if (settled) {
      state_.requests.erase(it);
    } else {
      it->connection = std::move(operation);
      it->revision = it->connection.seq;
      it->detail =
          QStringLiteral("%1 target%2 · backend-owned state")
              .arg(it->connection.targets.size())
              .arg(it->connection.targets.size() == 1 ? QString()
                                                      : QStringLiteral("s"));
    }
    PublishLocked();
    return;
  }
  (void)session_id;
}

void ProfileWorker::AcceptCanonicalPrompt(const QString& kind,
                                          const QString& session_id,
                                          const QJsonObject& payload) {
  if (shutting_down_ || socket_ == nullptr) {
    return;
  }
  // Gateway API sessions publish these as events (the desktop's canonical
  // path), not as JSON-RPC request frames. `prompt_id` is the correlation id.
  const QString request_id =
      payload.value(QStringLiteral("prompt_id"))
          .toString(payload.value(QStringLiteral("request_id")).toString());
  if (request_id.isEmpty()) {
    return;
  }
  PendingRequest request;
  request.id = request_id;
  request.method = kind;
  request.via_rpc = true;
  request.execution_generation =
      payload.value(QStringLiteral("execution_generation")).toInt(-1);
  request.session_id =
      session_id.isEmpty()
          ? payload.value(QStringLiteral("session_id")).toString()
          : session_id;

  if (kind == QStringLiteral("approval")) {
    request.title = QStringLiteral("Approval required");
    const QString command = payload.value(QStringLiteral("command")).toString();
    const QString description =
        payload.value(QStringLiteral("description")).toString();
    request.detail = description.isEmpty()
                         ? command
                         : command + QStringLiteral("  -  ") + description;
    const QJsonArray choices =
        payload.value(QStringLiteral("choices")).toArray();
    for (const QJsonValue& choice : choices) {
      request.choices.push_back(choice.toString());
    }
    if (request.choices.isEmpty()) {
      request.choices = {QStringLiteral("once"), QStringLiteral("deny")};
    }
  } else {
    request.title = QStringLiteral("Clarification needed");
    const QJsonArray questions =
        payload.value(QStringLiteral("questions")).toArray();
    for (const QJsonValue& value : questions) {
      const QJsonObject row = value.toObject();
      ClarifyQuestion question;
      question.qid = row.value(QStringLiteral("qid")).toString();
      question.question = row.value(QStringLiteral("question")).toString();
      question.multi_select =
          row.value(QStringLiteral("multi_select")).toBool();
      const QJsonArray choices = row.value(QStringLiteral("choices")).toArray();
      for (const QJsonValue& choice : choices) {
        if (!choice.toString().trimmed().isEmpty()) {
          question.choices.push_back(choice.toString());
        }
      }
      if (question.qid.isEmpty()) {
        question.qid = request_id;
      }
      if (!question.question.isEmpty()) {
        request.questions.push_back(std::move(question));
      }
    }
    if (request.questions.empty()) {
      // A single-question canonical event uses the top-level fields.
      ClarifyQuestion question;
      question.qid = payload.value(QStringLiteral("qid")).toString();
      if (question.qid.isEmpty()) {
        question.qid = request_id;
      }
      question.question = payload.value(QStringLiteral("question")).toString();
      question.multi_select =
          payload.value(QStringLiteral("multi_select")).toBool();
      const QJsonArray choices =
          payload.value(QStringLiteral("choices")).toArray();
      for (const QJsonValue& choice : choices) {
        if (!choice.toString().trimmed().isEmpty()) {
          question.choices.push_back(choice.toString());
        }
      }
      if (question.question.isEmpty()) {
        question.question = QStringLiteral("The agent asked a question.");
      }
      request.questions.push_back(std::move(question));
    }
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const PendingRequest& existing : state_.requests) {
      if (existing.id == request_id) {
        return;
      }
    }
    state_.requests.push_back(std::move(request));
    PublishLocked();
  }
  qInfo("prompt profile=%s kind=%s id=%s", qUtf8Printable(name_),
        qUtf8Printable(kind), qUtf8Printable(request_id));
}

void ProfileWorker::AcceptServerRequest(const QJsonValue& id,
                                        const QString& method,
                                        const QJsonObject& params) {
  if (shutting_down_ || socket_ == nullptr) {
    return;
  }
  const QString request_id = id.toString();
  if (request_id.isEmpty()) {
    return;
  }

  PendingRequest request;
  request.id = request_id;
  request.method = method;
  request.session_id = params.value(QStringLiteral("session_id")).toString();

  if (method == QStringLiteral("approval")) {
    request.title = QStringLiteral("Approval required");
    const QString command = params.value(QStringLiteral("command")).toString();
    const QString description =
        params.value(QStringLiteral("description")).toString();
    request.detail = description.isEmpty()
                         ? command
                         : command + QStringLiteral("  -  ") + description;
    const QJsonArray choices =
        params.value(QStringLiteral("choices")).toArray();
    for (const QJsonValue& choice : choices) {
      request.choices.push_back(choice.toString());
    }
    if (request.choices.isEmpty()) {
      request.choices = {QStringLiteral("once"), QStringLiteral("deny")};
    }
  } else if (method == QStringLiteral("clarify")) {
    request.title = QStringLiteral("Clarification needed");
    const QJsonArray questions =
        params.value(QStringLiteral("questions")).toArray();
    for (const QJsonValue& value : questions) {
      const QJsonObject row = value.toObject();
      ClarifyQuestion question;
      question.qid = row.value(QStringLiteral("qid")).toString();
      question.question = row.value(QStringLiteral("question")).toString();
      question.multi_select =
          row.value(QStringLiteral("multi_select")).toBool();
      const QJsonArray choices = row.value(QStringLiteral("choices")).toArray();
      for (const QJsonValue& choice : choices) {
        if (!choice.toString().trimmed().isEmpty()) {
          question.choices.push_back(choice.toString());
        }
      }
      if (!question.qid.isEmpty() && !question.question.isEmpty()) {
        request.questions.push_back(std::move(question));
      }
    }
    if (request.questions.empty()) {
      // A malformed/empty batch has nothing to show; settling it now keeps
      // the agent from blocking for the clarify deadline.
      socket_->Respond(QJsonValue(request_id), QJsonObject());
      return;
    }
  } else if (method == QStringLiteral("sudo")) {
    request.title = QStringLiteral("sudo password");
    request.detail = params.value(QStringLiteral("command")).toString();
    request.placeholder = QStringLiteral("Password");
    request.secret = true;
  } else if (method == QStringLiteral("secret")) {
    request.title = params.value(QStringLiteral("prompt"))
                        .toString(QStringLiteral("Secret required"));
    request.detail = params.value(QStringLiteral("env_var")).toString();
    request.placeholder = QStringLiteral("Value");
    request.secret = true;
  } else if (method == QStringLiteral("vault.unlock_prompt")) {
    request.title = QStringLiteral("Unlock password manager");
    request.detail = params.value(QStringLiteral("display_name")).toString();
    request.placeholder = QStringLiteral("Master password");
    request.secret = true;
  } else if (method == QStringLiteral("vault.code")) {
    request.title = QStringLiteral("Verification code");
    const QString site = params.value(QStringLiteral("site")).toString();
    const QString hint = params.value(QStringLiteral("hint")).toString();
    request.detail =
        site.isEmpty() ? hint : site + QStringLiteral(" - ") + hint;
    request.placeholder = QStringLiteral("Code");
    request.secret = true;
  } else {
    // Preview/terminal/window/tour need a surface this build does not have;
    // setup/theme pickers are onboarding-only. Settle with NOT_SHOWN instead
    // of leaving the agent blocked for its full deadline.
    qInfo("profile %s unsupported server request method=%s id=%s",
          qUtf8Printable(name_), qUtf8Printable(method),
          qUtf8Printable(request_id));
    socket_->RespondError(
        id, 4404,
        QStringLiteral("This Hermes UI build does not implement %1")
            .arg(method));
    return;
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const PendingRequest& existing : state_.requests) {
      if (existing.id == request_id) {
        return;
      }
    }
    state_.requests.push_back(std::move(request));
    PublishLocked();
  }
  qInfo("request profile=%s method=%s id=%s", qUtf8Printable(name_),
        qUtf8Printable(method), qUtf8Printable(request_id));
}

void ProfileWorker::OnSocketEvent(const QString& type,
                                  const QString& session_id,
                                  const QJsonObject& payload) {
  if (shutting_down_) {
    return;
  }
  const QJsonValue generation =
      payload.value(QStringLiteral("execution_generation"));
  if (type == QStringLiteral("voice.status")) {
    const QString status = payload.value(QStringLiteral("state")).toString();
    std::lock_guard<std::mutex> lock(mutex_);
    state_.voice_status = status;
    if (status == QStringLiteral("idle")) {
      state_.voice_recording = false;
      state_.voice_partial.clear();
    } else {
      state_.voice_recording = status == QStringLiteral("listening") ||
                               status == QStringLiteral("recording");
    }
    PublishLocked();
    return;
  }
  if (type == QStringLiteral("voice.partial")) {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.voice_partial = payload.value(QStringLiteral("text")).toString();
    state_.voice_recording = true;
    state_.voice_status = QStringLiteral("recording");
    PublishLocked();
    return;
  }
  if (type == QStringLiteral("voice.transcript")) {
    const QString text = payload.value(QStringLiteral("text")).toString();
    std::lock_guard<std::mutex> lock(mutex_);
    state_.voice_recording = false;
    state_.voice_partial.clear();
    if (payload.value(QStringLiteral("no_speech_limit")).toBool()) {
      state_.voice_status = QStringLiteral("No speech detected");
    } else if (payload.value(QStringLiteral("stop_phrase")).toBool()) {
      state_.voice_status = QStringLiteral("Voice chat ended");
    } else if (!text.trimmed().isEmpty()) {
      state_.voice_status.clear();
      state_.voice_transcript = text;
      ++state_.voice_transcript_serial;
    }
    PublishLocked();
    return;
  }
  if (type == QStringLiteral("approval.request") ||
      type == QStringLiteral("clarify.request")) {
    AcceptCanonicalPrompt(type.startsWith(QStringLiteral("approval"))
                              ? QStringLiteral("approval")
                              : QStringLiteral("clarify"),
                          session_id, payload);
    return;
  }
  if (type == QStringLiteral("connection.request")) {
    AcceptConnectionRequest(session_id, payload);
    return;
  }
  if (type == QStringLiteral("connection.update")) {
    ApplyConnectionUpdate(session_id, payload);
    return;
  }
  if (type == QStringLiteral("request.cancel") ||
      type == QStringLiteral("approval.settled") ||
      type == QStringLiteral("clarify.settled")) {
    std::lock_guard<std::mutex> lock(mutex_);
    const QString request_id =
        payload.value(QStringLiteral("id"))
            .toString(payload.value(QStringLiteral("prompt_id")).toString());
    if (request_id.isEmpty()) {
      state_.requests.clear();
    } else {
      for (auto it = state_.requests.begin(); it != state_.requests.end();
           ++it) {
        if (it->id == request_id) {
          state_.requests.erase(it);
          break;
        }
      }
    }
    PublishLocked();
    return;
  }
  if (type.startsWith(QStringLiteral("subagent."))) {
    std::lock_guard<std::mutex> lock(mutex_);
    ApplySubagentEvent(&state_.subagents, type, session_id, payload,
                       QDateTime::currentMSecsSinceEpoch());
    PublishLocked();
    return;
  }
  if (type == QStringLiteral("todo.updated")) {
    std::vector<TodoItem> todos;
    int revision = 0;
    if (!ParseTodoState(payload, &todos, &revision)) {
      return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (revision < state_.todo_revision) {
      return;
    }
    state_.todos = std::move(todos);
    state_.todo_revision = revision;
    PublishLocked();
    return;
  }
  if (type == QStringLiteral("gateway.ready")) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      state_.gateway_ready = true;
      state_.connected = true;
      if (state_.running || HasStartedPendingAdmission(state_)) {
        if (state_.status_text != QStringLiteral("stopping")) {
          state_.status_text = QStringLiteral("working");
        }
      } else if (state_.status_text != QStringLiteral("stopped")) {
        state_.status_text = QStringLiteral("ready");
      }
      PublishLocked();
    }
    if (pending_new_session_) {
      pending_new_session_ = false;
      const QString cwd = pending_new_session_cwd_;
      const QString project_id = pending_new_session_project_id_;
      pending_new_session_cwd_.clear();
      pending_new_session_project_id_.clear();
      NewSessionInDir(cwd, project_id);
      return;
    }
    AttachIfForeground();
    return;
  }

  if (type == QStringLiteral("background.complete") ||
      type == QStringLiteral("btw.complete")) {
    // Side-agent results carry the parent session id but arrive outside the
    // selected-session stream. Consume them before the session filter so a
    // task started here remains visible after the user switches chats.
    std::lock_guard<std::mutex> lock(mutex_);
    QJsonObject event = payload;
    QString key = event.value(QStringLiteral("session_id")).toString();
    if (key.isEmpty()) {
      key = session_id;
    }
    if (!key.isEmpty()) {
      event.insert(QStringLiteral("session_id"), StoredSessionKeyLocked(key));
    }
    if (event.value(QStringLiteral("verb")).toString().isEmpty()) {
      event.insert(QStringLiteral("verb"),
                   type.startsWith(QStringLiteral("btw"))
                       ? QStringLiteral("btw")
                       : QStringLiteral("background"));
    }
    if (ApplyBackgroundPromptCompletion(&state_.background_prompts, event,
                                        QDateTime::currentMSecsSinceEpoch()) !=
        nullptr) {
      ++state_.background_prompt_serial;
      PublishLocked();
    }
    return;
  }

  if (type == QStringLiteral("provider.auth.changed")) {
    // Account-wide sign-in health: an expired OAuth grant must raise a warning
    // the user can act on, and a recovered one must clear it. The Providers
    // page reads the stale list off the snapshot.
    std::lock_guard<std::mutex> lock(mutex_);
    if (ApplyProviderAuthHealth(&state_.provider_auth_health, payload)) {
      ++state_.provider_auth_serial;
      ++state_.gateway_notice_serial;
      const QString key = ProviderAuthNoticeKey(payload);
      const QString status = payload.value(QStringLiteral("status"))
                                 .toString()
                                 .trimmed()
                                 .toLower();
      if (status == QStringLiteral("stale")) {
        UpsertGatewayNotice(
            &state_.gateway_notices,
            QJsonObject{
                {QStringLiteral("key"), key},
                {QStringLiteral("level"), QStringLiteral("warning")},
                {QStringLiteral("kind"), QStringLiteral("provider_auth")},
                {QStringLiteral("text"), ProviderAuthNoticeLine(payload)}},
            state_.gateway_notice_serial);
      } else {
        ClearGatewayNotice(&state_.gateway_notices, key);
      }
      PublishLocked();
    }
    return;
  }

  if (type == QStringLiteral("notification.show")) {
    // Agent notices are account-wide and often carry no session id, so they
    // must be consumed before the session filter below.
    std::lock_guard<std::mutex> lock(mutex_);
    ++state_.gateway_notice_serial;
    UpsertGatewayNotice(&state_.gateway_notices, payload,
                        state_.gateway_notice_serial);
    PublishLocked();
    return;
  }

  if (type == QStringLiteral("notification.clear")) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (ClearGatewayNotice(&state_.gateway_notices,
                           GatewayNoticeKey(payload))) {
      ++state_.gateway_notice_serial;
      PublishLocked();
    }
    return;
  }

  QString selected;
  QString stored_session;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    selected = state_.selected_session_id;
    // `session.info` may be the first event that reveals the durable id for a
    // background runtime session. Learn it before deciding whether the event
    // belongs to the selected chat.
    if (!session_id.isEmpty()) {
      const QString durable =
          payload.value(QStringLiteral("stored_session_id")).toString();
      if (!durable.isEmpty()) {
        stored_session_by_runtime_[session_id] = durable;
      }
    }
    stored_session = StoredSessionKeyLocked(session_id);
  }
  const bool background_session = !session_id.isEmpty() &&
                                  !selected.isEmpty() &&
                                  stored_session != selected;
  if (background_session) {
    // A turn can finish while the user is reading another chat. Keep its
    // transcript out of the visible page, but only close its running claim and
    // queue a completion notice once no followup activity arrives. A bare
    // `message.complete` can be a between-phase boundary.
    const bool live_activity = type == QStringLiteral("message.start") ||
                               type == QStringLiteral("message.delta") ||
                               type == QStringLiteral("message.interim") ||
                               type == QStringLiteral("reasoning.delta") ||
                               type == QStringLiteral("reasoning.available") ||
                               type.startsWith(QStringLiteral("tool."));
    if (live_activity) {
      std::lock_guard<std::mutex> lock(mutex_);
      const bool was_running =
          background_running_by_session_.value(stored_session, false);
      background_running_by_session_[stored_session] = true;
      background_completions_.remove(stored_session);
      // Only the idle -> running flip changes what the sidebar shows; the
      // streaming deltas that follow must not re-publish every frame.
      if (!was_running) {
        PublishLocked();
      }
    } else if (type == QStringLiteral("session.info")) {
      std::lock_guard<std::mutex> lock(mutex_);
      const bool running = payload.value(QStringLiteral("running")).toBool();
      const bool was_running =
          background_running_by_session_.value(stored_session, false);
      background_running_by_session_[stored_session] = running;
      if (running) {
        background_completions_.remove(stored_session);
      }
      if (was_running != running) {
        PublishLocked();
      }
    } else if (type == QStringLiteral("message.complete")) {
      const QString text = payload.value(QStringLiteral("text")).toString();
      const QString error = payload.value(QStringLiteral("error")).toString();
      const bool failed = payload.value(QStringLiteral("status")).toString() ==
                          QStringLiteral("error");
      const QString failure =
          failed ? (error.isEmpty() ? QStringLiteral("The turn failed") : error)
                 : QString();
      {
        std::lock_guard<std::mutex> lock(mutex_);
        NoteBackgroundTurnCompleteLocked(stored_session, failure);
      }
      qInfo(
          "background turn completion deferred session=%.12s "
          "stored=%.12s chars=%lld error=%d",
          qUtf8Printable(session_id), qUtf8Printable(stored_session),
          static_cast<qint64>(text.size()), failed ? 1 : 0);
      // The visible transcript is another chat, but the sidebar still wants
      // the finished session's unread/running row refreshed.
      QTimer::singleShot(800, this, [this]() { FetchSessions(); });
    }
    return;
  }
  // A settled Stop is final for the claim it cancelled. Text still in flight
  // for that generation (a queued `message.start`, deltas, tool frames) must
  // not restart the working pill or append to a transcript the user just
  // cancelled. A frame that names a newer claim reopens normal handling: that
  // is a queued admission the gateway started, which is real work again.
  {
    bool drop_cancelled = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (stop_settled_ && IsLiveTurnEvent(type)) {
        if (DropCancelledTurnFrame(true, stop_generation_,
                                   generation.isDouble(), generation.toInt())) {
          drop_cancelled = true;
        } else {
          stop_settled_ = false;
        }
      }
    }
    if (drop_cancelled) {
      return;
    }
  }
  // Only a claim for the session on screen may fence Stop/Steer. A late event
  // from a previously attached session carries a different generation and
  // would otherwise make every interrupt look stale.
  if (generation.isDouble()) {
    execution_generation_ = generation.toInt();
  }
  if (qEnvironmentVariableIsSet("HERMES_UI_DEBUG_GEN")) {
    qInfo("event type=%s generation=%d has=%d", qUtf8Printable(type),
          execution_generation_.load(), generation.isDouble() ? 1 : 0);
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    last_event_ms_ = QDateTime::currentMSecsSinceEpoch();
  }

  if (type == QStringLiteral("session.control.update")) {
    const QString summary = SessionControlSummary(
        payload.value(QStringLiteral("control")).toObject());
    std::lock_guard<std::mutex> lock(mutex_);
    state_.session_control_summary = summary;
    ++state_.session_control_serial;
    PublishLocked();
    return;
  }

  if (type == QStringLiteral("moa.reference")) {
    AppendMoaReasoning(MoaReferenceText(payload),
                       payload.value(QStringLiteral("index")).toInt() <= 1);
    return;
  }

  if (type == QStringLiteral("moa.progress")) {
    const QString text = MoaProgressText(payload);
    if (!text.isEmpty()) {
      // Only the start of the fan-out replaces the previous block; later
      // counters must append or they would erase the references already shown.
      AppendMoaReasoning(
          text, payload.value(QStringLiteral("refs_done")).toInt() <= 0);
    }
    return;
  }

  if (type == QStringLiteral("moa.aggregating")) {
    AppendMoaReasoning(QStringLiteral("◇ MoA aggregating…\n"), false);
    return;
  }

  if (type == QStringLiteral("moa.phase")) {
    const QString text = MoaPhaseText(payload);
    if (!text.isEmpty()) {
      AppendMoaReasoning(text, false);
    }
    return;
  }

  if (type == QStringLiteral("reaction")) {
    // Only the affection reaction has a native surface; other kinds are
    // silent acknowledgements, matching the desktop.
    if (payload.value(QStringLiteral("kind")).toString() ==
        QStringLiteral("vibe")) {
      std::lock_guard<std::mutex> lock(mutex_);
      state_.reaction_kind = QStringLiteral("vibe");
      ++state_.reaction_serial;
      PublishLocked();
    }
    return;
  }

  if (type == QStringLiteral("message.reaction")) {
    const qint64 row_id =
        payload.value(QStringLiteral("row_id")).toVariant().toLongLong();
    const QString role = payload.value(QStringLiteral("role")).toString();
    const QJsonArray reactions =
        payload.value(QStringLiteral("reactions")).toArray();
    std::lock_guard<std::mutex> lock(mutex_);
    ChatMessage* target = nullptr;
    for (auto it = state_.messages.rbegin(); it != state_.messages.rend();
         ++it) {
      if (row_id > 0 && it->row_id == row_id) {
        target = &(*it);
        break;
      }
      if (row_id <= 0 && target == nullptr) {
        if ((role == QStringLiteral("user") &&
             it->role == MessageRole::kUser) ||
            (role == QStringLiteral("assistant") &&
             it->role == MessageRole::kAssistant)) {
          target = &(*it);
        }
      }
    }
    if (target != nullptr) {
      target->reactions = ParseChatReactions(reactions);
      PublishLocked();
    }
    return;
  }

  if (type == QStringLiteral("review.summary")) {
    const QString text = ReviewSummaryText(payload);
    if (!text.isEmpty()) {
      Note(QStringLiteral("Review: %1").arg(text));
    }
    return;
  }

  if (type == QStringLiteral("agent.print")) {
    const QString text = AgentPrintText(payload);
    if (!text.isEmpty()) {
      Note(text);
    }
    return;
  }

  if (type == QStringLiteral("message.start")) {
    const QString turn_id = payload.value(QStringLiteral("turn_id")).toString();
    std::lock_guard<std::mutex> lock(mutex_);
    if (FindAssistantSegment(&state_.messages, turn_id, 0) != nullptr) {
      // A replayed start for an already-painted turn must not add a second
      // assistant bubble; keep the live claim and let identity upsert deltas.
      state_.running = true;
      state_.running_session_id = state_.selected_session_id;
      if (state_.status_text != QStringLiteral("stopping")) {
        state_.status_text = QStringLiteral("working");
      }
      NoteActivityLocked();
      MaybePublishLocked();
      return;
    }
    // A queue drain can start the turn a beat before the pending snapshot
    // lands. Flush the row the snapshot dropped so the user sees the prompt
    // above this assistant message.
    if (std::optional<PendingAdmission> processed =
            pending_prompts_.TakeNextAwaiting(
                QDateTime::currentMSecsSinceEpoch())) {
      AppendUserPromptLocked(processed->text);
    }
    // A followup phase starts after a between-turn `session.info
    // running:false`. Restore the live claim here so the status pill cannot
    // stay "ready" while the new phase is visibly streaming.
    state_.running = true;
    state_.running_session_id = state_.selected_session_id;
    if (state_.status_text != QStringLiteral("stopping")) {
      state_.status_text = QStringLiteral("working");
    }
    state_.turn_failed = false;
    state_.turn_error_text.clear();
    if (!state_.messages.empty()) {
      state_.messages.back().streaming = false;
      state_.messages.back().reasoning_streaming = false;
    }
    ChatMessage message;
    message.role = MessageRole::kAssistant;
    message.author = QStringLiteral("Hermes");
    message.timestamp = QDateTime::currentDateTime();
    message.streaming = true;
    message.reply_turn_id = turn_id;
    message.reply_segment = turn_id.isEmpty() ? -1 : 0;
    message.reply_offset = turn_id.isEmpty() ? -1 : 0;
    MessageBlock paragraph;
    paragraph.kind = BlockKind::kParagraph;
    message.blocks.push_back(std::move(paragraph));
    state_.messages.push_back(std::move(message));
    NoteActivityLocked();
    PublishLocked();
    return;
  }

  if (type == QStringLiteral("message.delta")) {
    const QJsonValue segment_value = payload.value(QStringLiteral("segment"));
    const QJsonValue offset_value = payload.value(QStringLiteral("offset"));
    AppendAssistantDelta(payload.value(QStringLiteral("text")).toString(),
                         payload.value(QStringLiteral("turn_id")).toString(),
                         segment_value.isDouble() ? segment_value.toInt() : -1,
                         offset_value.isDouble() ? offset_value.toInt() : -1);
    return;
  }

  if (type == QStringLiteral("reasoning.delta") ||
      type == QStringLiteral("thinking.delta")) {
    AppendReasoningDelta(payload.value(QStringLiteral("text")).toString(),
                         true);
    return;
  }

  if (type == QStringLiteral("reasoning.available")) {
    // The gateway emits the finished reasoning once more when a run produced
    // it without streaming (providers that never send deltas). Treat it as a
    // final, already-complete body instead of appending it twice.
    AppendReasoningDelta(payload.value(QStringLiteral("text")).toString(),
                         false);
    return;
  }

  if (type == QStringLiteral("message.interim")) {
    const QString text = payload.value(QStringLiteral("text")).toString();
    const QString turn_id = payload.value(QStringLiteral("turn_id")).toString();
    const QJsonValue segment_value = payload.value(QStringLiteral("segment"));
    const int segment = segment_value.isDouble() ? segment_value.toInt() : -1;
    std::lock_guard<std::mutex> lock(mutex_);
    if (ChatMessage* interim =
            ApplyAssistantInterim(&state_.messages, text, turn_id, segment)) {
      ReparseStreamingLocked(interim);
      NoteActivityLocked();
      PublishLocked();
    }
    return;
  }

  if (type == QStringLiteral("message.complete")) {
    const QString text = payload.value(QStringLiteral("text")).toString();
    const QString error = payload.value(QStringLiteral("error")).toString();
    const bool failed = payload.value(QStringLiteral("status")).toString() ==
                        QStringLiteral("error");
    const QString failure =
        failed ? (error.isEmpty() ? QStringLiteral("The turn failed") : error)
               : QString();
    const QString body = failed && text.trimmed().isEmpty() ? failure : text;
    CompleteAssistant(
        body, failure, payload.value(QStringLiteral("admission_id")).toString(),
        payload.value(QStringLiteral("response_previewed")).toBool());
    return;
  }

  if (type == QStringLiteral("tool.generating")) {
    const QString text = ToolGeneratingText(payload);
    std::lock_guard<std::mutex> lock(mutex_);
    state_.status_text = text;
    NoteActivityLocked();
    PublishLocked();
    return;
  }

  if (type == QStringLiteral("tool.progress")) {
    const QString id =
        payload.value(QStringLiteral("tool_id"))
            .toString(payload.value(QStringLiteral("id")).toString());
    const QString text = ToolProgressText(payload);
    if (text.isEmpty()) {
      return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    UpdateToolRow(id, text);
    state_.status_text = text;
    PublishLocked();
    return;
  }

  if (type == QStringLiteral("tool.start")) {
    const QString id =
        payload.value(QStringLiteral("id"))
            .toString(payload.value(QStringLiteral("tool_call_id")).toString());
    const QString name =
        payload.value(QStringLiteral("name")).toString(QStringLiteral("tool"));
    QString detail =
        ArgumentsPreview(payload.value(QStringLiteral("arguments")));
    if (detail.isEmpty()) {
      detail = ArgumentsPreview(payload.value(QStringLiteral("input")));
    }
    std::lock_guard<std::mutex> lock(mutex_);
    AppendToolRow(id, name, detail);
    NoteActivityLocked();
    PublishLocked();
    return;
  }

  if (type == QStringLiteral("tool.complete")) {
    const QString id =
        payload.value(QStringLiteral("id"))
            .toString(payload.value(QStringLiteral("tool_call_id")).toString());
    const QString name =
        payload.value(QStringLiteral("name")).toString(QStringLiteral("tool"));
    const QString error = payload.value(QStringLiteral("error")).toString();
    const QJsonValue result = payload.contains(QStringLiteral("result"))
                                  ? payload.value(QStringLiteral("result"))
                                  : payload.value(QStringLiteral("output"));
    const QString result_text = ToolValueText(result);
    const QString detail = !error.isEmpty() ? ToolOutput(error)
                                            : (result_text.trimmed().isEmpty()
                                                   ? QStringLiteral("completed")
                                                   : ToolOutput(result_text));
    std::lock_guard<std::mutex> lock(mutex_);
    UpdateToolRow(id, detail);
    if (id.isEmpty()) {
      AppendToolRow(QString(), name, detail);
    }
    PublishLocked();
    return;
  }

  if (type == QStringLiteral("session.usage")) {
    std::lock_guard<std::mutex> lock(mutex_);
    state_.usage = MergeSessionUsage(state_.usage, payload);
    PublishLocked();
    return;
  }

  if (type == QStringLiteral("session.info")) {
    std::lock_guard<std::mutex> lock(mutex_);
    const QString model = payload.value(QStringLiteral("model")).toString();
    if (!model.isEmpty()) {
      state_.model = model;
    }
    const QString provider =
        payload.value(QStringLiteral("provider")).toString();
    if (!provider.isEmpty()) {
      state_.provider = provider;
    }
    const QString effort =
        payload.value(QStringLiteral("reasoning_effort")).toString();
    if (!effort.isEmpty()) {
      state_.reasoning_effort = effort;
    }
    const QString stored =
        payload.value(QStringLiteral("stored_session_id"))
            .toString(payload.value(QStringLiteral("session_id")).toString());
    const QString runtime_session =
        stored.isEmpty() ? state_.selected_session_id : stored;
    for (SessionSummary& session : state_.sessions) {
      if (session.id != runtime_session) {
        continue;
      }
      if (!model.isEmpty()) {
        session.model = model;
      }
      if (!provider.isEmpty()) {
        session.provider = provider;
      }
      if (!effort.isEmpty()) {
        session.reasoning_effort = effort;
      }
      break;
    }
    if (!session_id.isEmpty() && !stored.isEmpty() &&
        stored == state_.selected_session_id) {
      // Compression can hand the same conversation a fresh runtime id; keep
      // accepting its events for the stored session the sidebar names.
      runtime_session_id_ = session_id;
    }
    if (!session_id.isEmpty() && !stored.isEmpty()) {
      // Even a background session's events carry the runtime id. Remember the
      // durable id so its completion can find the prompt and running claim.
      stored_session_by_runtime_[session_id] = stored;
    }
    if (state_.selected_session_id.isEmpty() && !stored.isEmpty()) {
      state_.selected_session_id = stored;
    }
    // Apply the pending snapshot before folding `running`. The admission ledger
    // is the authority here: a settled between-phase `running:false` must not
    // hide a turn whose admission is still `started`, and `running:true` must
    // restore "working" after such a snapshot left "ready" behind.
    ApplyPendingSnapshotLocked(payload);
    const bool running = payload.value(QStringLiteral("running")).toBool();
    ApplyRunningSnapshot(&state_, running);
    const QString title = payload.value(QStringLiteral("title")).toString();
    if (!title.isEmpty()) {
      for (SessionSummary& session : state_.sessions) {
        if (session.id == state_.selected_session_id) {
          session.title = title;
          break;
        }
      }
    }
    PublishLocked();
    return;
  }

  if (type == QStringLiteral("status.update")) {
    std::lock_guard<std::mutex> lock(mutex_);
    const QString text = payload.value(QStringLiteral("text")).toString();
    if (!text.isEmpty()) {
      state_.status_text = text;
      PublishLocked();
    }
    return;
  }

  if (type == QStringLiteral("error")) {
    PublishError(payload.value(QStringLiteral("message"))
                     .toString(QStringLiteral("Hermes reported an error")),
                 true);
  }
}

void ProfileWorker::OnSocketResponse(int id, const QJsonObject& result,
                                     const QString& error) {
  if (shutting_down_) {
    return;
  }
  // Name the conversation this answer belongs to. `session.resume` is the only
  // request that can re-key a chat, so the stored id it asked about is what
  // ties the answer's runtime id back to the row the sidebar shows.
  QString resume_requested;
  if (id == pending_resume_id_) {
    pending_resume_id_ = -1;
    resume_requested = std::exchange(pending_resume_session_, QString());
  }
  if (id == pending_provider_auth_id_) {
    pending_provider_auth_id_ = -1;
    OnProviderAuthStatus(result, error);
    return;
  }
  if (id == pending_inbox_id_) {
    pending_inbox_id_ = -1;
    OnInboxStatus(result, error);
    return;
  }
  if (HandleActivePromptResponse(id, result, error)) {
    return;
  }
  if (const auto interrupt = pending_interrupts_.find(id);
      interrupt != pending_interrupts_.end()) {
    pending_interrupts_.erase(interrupt);
    if (!error.isEmpty()) {
      if (error.contains(QStringLiteral("stale_generation"))) {
        // The turn settled before this Stop landed. Clear the identity so the
        // next steer does not fence against a generation that is gone.
        execution_generation_ = -1;
        Note(QStringLiteral("The turn had already stopped"));
        qInfo("interrupt stale profile=%s", qUtf8Printable(name_));
      } else {
        PublishError(QStringLiteral("Stop failed: %1").arg(error));
      }
    }
    return;
  }
  if (const auto mutation = pending_session_mutations_.find(id);
      mutation != pending_session_mutations_.end()) {
    const PendingSessionMutation pending = mutation->second;
    pending_session_mutations_.erase(mutation);
    if (!error.isEmpty()) {
      // A lost race names the counters that won. Re-send once against them
      // instead of leaving the composer on a model the session never took.
      const QJsonObject data = result.value(QStringLiteral("data")).toObject();
      if (error.contains(QStringLiteral("revision_conflict")) &&
          !pending.retried && pending.operation == QStringLiteral("model") &&
          data.contains(QStringLiteral("revision"))) {
        PendingSessionMutation retry = pending;
        retry.retried = true;
        const int retry_revision =
            data.value(QStringLiteral("revision")).toInt();
        const int retry_generation =
            data.value(QStringLiteral("execution_generation")).toInt(-1);
        if (SendSessionMutation(std::move(retry), retry_revision,
                                retry_generation) >= 0) {
          qInfo("model retry profile=%s revision=%d generation=%d",
                qUtf8Printable(name_), retry_revision, retry_generation);
          return;
        }
      }
      PublishError(error);
      return;
    }
    if (pending.operation == QStringLiteral("model")) {
      // A guarded target writes nothing; only the owner's ``confirm`` token
      // applies it, and that exchange belongs to an interactive /model. Say so
      // and drop the pin so the composer shows what the session really runs.
      if (result.value(QStringLiteral("status")).toString() ==
          QStringLiteral("confirmation_required")) {
        QString message =
            result.value(QStringLiteral("confirm_message")).toString();
        if (message.trimmed().isEmpty()) {
          message = QStringLiteral("This model needs a confirmation.");
        }
        Note(QStringLiteral("%1\nModel not switched.").arg(message));
        std::lock_guard<std::mutex> lock(mutex_);
        pinned_session_id_.clear();
        pinned_provider_.clear();
        pinned_model_.clear();
      }
      // The switch landed, so the pin now says what the session runs. Keep it
      // until the list row or a session.info reports the same pick: clearing it
      // here lets the next defaults refresh paint the profile model back over
      // the choice the gateway just accepted.
      FetchSessions();
      return;
    }
    if (pending.remove) {
      {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = state_.sessions.begin(); it != state_.sessions.end();
             ++it) {
          if (it->id == pending.session_id) {
            state_.sessions.erase(it);
            break;
          }
        }
        PublishLocked();
      }
      FetchSessions();
    }
    return;
  }
  if (id == pending_receipt_id_) {
    pending_receipt_id_ = -1;
    if (!error.isEmpty()) {
      admission_id_.clear();
      admission_status_.clear();
      receipt_admission_.clear();
      return;
    }
    const QString status = result.value(QStringLiteral("status")).toString();
    admission_status_ = status;
    if (status == QStringLiteral("terminal")) {
      admission_id_.clear();
      receipt_admission_.clear();
    } else if (status == QStringLiteral("unknown")) {
      const QString admission = admission_id_;
      admission_id_.clear();
      receipt_admission_.clear();
      Note(QStringLiteral("Turn admission %1 was not found; refreshed "
                          "history")
               .arg(admission.left(8)));
      if (message_refresh_timer_ != nullptr) {
        message_refresh_timer_->start(0);
      }
    }
    return;
  }
  if (const auto rpc = pending_rpc_.find(id); rpc != pending_rpc_.end()) {
    const quint64 token = rpc->second;
    pending_rpc_.erase(rpc);
    emit RpcFinished(token, result, error);
    return;
  }
  if (id == pending_catalog_id_) {
    pending_catalog_id_ = -1;
    if (!error.isEmpty()) {
      const QString sent_session =
          std::exchange(pending_catalog_session_, QString());
      if (!catalog_profile_rejected_ &&
          error.contains(QStringLiteral("profile_mismatch"))) {
        // The gateway binds a catalog to the ticket's home and wants the bare
        // profile name. A name it will not take (an alias, a renamed home) is
        // answered without `profile` -- exactly what older builds sent.
        catalog_profile_rejected_ = true;
        FetchSlashCatalog();
        return;
      }
      if (!sent_session.isEmpty() &&
          (error.contains(QStringLiteral("not_found")) ||
           error.contains(QStringLiteral("invalid_params")))) {
        // Ask again without the session: a profile must never lose /skills
        // because the id it restored on launch is gone from the gateway.
        catalog_session_rejected_ = sent_session;
        FetchSlashCatalog();
        return;
      }
      // A failed catalog used to latch: `catalog_requested_` stayed set, so the
      // profile never retried and never offered /skills. Clear it and let the
      // next attach (or reconnect) ask again.
      catalog_requested_ = false;
      return;
    }
    std::vector<SlashEntry> entries;
    std::map<QString, QString> canon;
    const QJsonObject canon_object =
        result.value(QStringLiteral("canon")).toObject();
    for (auto it = canon_object.constBegin(); it != canon_object.constEnd();
         ++it) {
      canon[it.key().toLower()] = it.value().toString();
    }
    const QJsonArray categories =
        result.value(QStringLiteral("categories")).toArray();
    // One leading slash, always: skill names arrive already slashed, so
    // prepending unconditionally produced "//some-skill" in the popup.
    auto normalize = [](const QString& name) {
      QString trimmed = name;
      while (trimmed.startsWith(QLatin1Char('/'))) {
        trimmed.remove(0, 1);
      }
      return QStringLiteral("/") + trimmed;
    };
    auto add_pair = [&entries, &canon, &normalize](const QString& name,
                                                   const QString& description,
                                                   const QString& category) {
      SlashEntry entry;
      entry.name = normalize(name);
      entry.description = description;
      entry.category = category;
      for (const auto& alias : canon) {
        if (normalize(alias.second).compare(entry.name, Qt::CaseInsensitive) ==
            0) {
          entry.aliases.append(normalize(alias.first));
        }
      }
      entries.push_back(std::move(entry));
    };
    for (const QJsonValue& value : categories) {
      const QJsonObject category = value.toObject();
      const QString label = category.value(QStringLiteral("name")).toString();
      for (const QJsonValue& row :
           category.value(QStringLiteral("pairs")).toArray()) {
        const QJsonArray pair = row.toArray();
        if (pair.size() >= 2) {
          add_pair(pair.at(0).toString(), pair.at(1).toString(), label);
        }
      }
    }
    // Skills register as slash commands too (they show in the desktop
    // palette and the gateway resolves them), so list them under Skills.
    const QJsonObject skills =
        result.value(QStringLiteral("skills")).toObject();
    for (auto it = skills.constBegin(); it != skills.constEnd(); ++it) {
      const QJsonObject meta = it.value().toObject();
      QString description =
          meta.value(QStringLiteral("description")).toString();
      if (description.isEmpty()) {
        description = QStringLiteral("Skill");
      }
      const QString skill_name = normalize(it.key());
      const bool already_listed = std::any_of(
          entries.begin(), entries.end(),
          [&skill_name](const SlashEntry& entry) {
            return entry.name.compare(skill_name, Qt::CaseInsensitive) == 0;
          });
      if (!already_listed) {
        entries.push_back(
            {skill_name, description, QStringLiteral("Skills"), {}});
      }
    }
    const int command_count = static_cast<int>(entries.size());
    {
      std::lock_guard<std::mutex> lock(mutex_);
      state_.slash_commands = std::move(entries);
      ++state_.slash_catalog_serial;
      PublishLocked();
    }
    if (qEnvironmentVariableIsSet("HERMES_UI_DEBUG_SLASH")) {
      int skills = 0;
      for (const SlashEntry& entry : state_.slash_commands) {
        if (entry.name.contains(QStringLiteral("//"))) {
          qInfo("double-slash: %s", qUtf8Printable(entry.name));
        }
        if (entry.category == QStringLiteral("Skills")) {
          ++skills;
        }
      }
      qInfo("slash skills=%d total=%d", skills,
            static_cast<int>(state_.slash_commands.size()));
    }
    qInfo("slash catalog profile=%s commands=%d", qUtf8Printable(name_),
          command_count);
    return;
  }
  if (HandleSlashResponse(id, result, error)) {
    return;
  }
  if (id == pending_create_id_) {
    pending_create_id_ = -1;
    const QString project_id =
        std::exchange(pending_create_project_id_, QString());
    const QString cwd = std::exchange(pending_create_cwd_, QString());
    if (!error.isEmpty()) {
      FailDeferredPrompts(error);
      PublishError(error);
      return;
    }
    QString session_id = result.value(QStringLiteral("session_id")).toString();
    if (session_id.isEmpty()) {
      session_id = result.value(QStringLiteral("stored_session_id")).toString();
    }
    if (session_id.isEmpty()) {
      FailDeferredPrompts(QStringLiteral("Gateway created no session id"));
      PublishError(QStringLiteral("Gateway created no session id"));
      return;
    }
    const SessionModelPick create_model =
        ParseSessionModelInfo(result.value(QStringLiteral("info")).toObject());
    {
      std::lock_guard<std::mutex> lock(mutex_);
      state_.selected_session_id = session_id;
      // A model picked in the fresh-chat composer is pinned against an empty
      // session id. Adopt the new session here so the first /api/sessions
      // refresh cannot snap the composer back to the default model.
      if (pinned_session_id_.isEmpty() && !pinned_model_.isEmpty()) {
        pinned_session_id_ = session_id;
      }
      // `session.create` returns the route the chat actually runs (the profile
      // default, or the fresh-chat pick it carried). A blank session has no
      // /api/sessions row yet, so without this the composer kept whatever
      // model the previous chat showed -- including a per-session override.
      if (!create_model.model.isEmpty() &&
          (!pinned_model_.isEmpty() &&
           (create_model.model != pinned_model_ ||
            (!create_model.provider.isEmpty() && !pinned_provider_.isEmpty() &&
             create_model.provider != pinned_provider_)))) {
        // The backend did not echo the local pick; its answer is authoritative.
        pinned_session_id_.clear();
        pinned_provider_.clear();
        pinned_model_.clear();
      }
      if (!create_model.model.isEmpty()) {
        state_.model = create_model.model;
      } else if (!pinned_model_.isEmpty()) {
        state_.model = pinned_model_;
      } else if (!profile_model_.isEmpty()) {
        state_.model = profile_model_;
      }
      if (!create_model.provider.isEmpty()) {
        state_.provider = create_model.provider;
      } else if (!pinned_model_.isEmpty()) {
        state_.provider = pinned_provider_;
      } else if (!profile_provider_.isEmpty()) {
        state_.provider = profile_provider_;
      }
      state_.reasoning_effort = create_model.reasoning_effort.isEmpty()
                                    ? QStringLiteral("medium")
                                    : create_model.reasoning_effort;
      state_.messages.clear();
      state_.composer_history.clear();
      state_.todos.clear();
      state_.todo_revision = 0;
      state_.session_control_summary.clear();
      ++state_.session_control_serial;
      state_.pending_admissions.clear();
      state_.pending_authority_epoch = 0;
      state_.pending_revision = -1;
      pending_prompts_.Reset();
      pending_prompts_baseline_ready_ = false;
      ApplyPendingSnapshotLocked(result);
      admission_id_.clear();
      admission_status_.clear();
      pending_receipt_id_ = -1;
      execution_generation_ = -1;
      stop_settled_ = false;
      stop_pending_ = false;
      stop_generation_ = -1;
      state_.running = false;
      state_.running_session_id.clear();
      state_.error_text.clear();
      state_.turn_failed = false;
      state_.turn_error_text.clear();
      state_.status_text = QStringLiteral("ready");
      history_loaded_ = true;
      attached_session_id_ = session_id;
      // `session.create` resumes the new chat on this connection before it
      // answers, so the subscription already exists under the id it returned.
      subscribed_requested_id_ = session_id;
      subscribed_session_id_ = session_id;
      attach_retries_ = 0;
      runtime_session_id_.clear();
      SessionSummary placeholder;
      placeholder.id = session_id;
      placeholder.title = QStringLiteral("New chat");
      placeholder.source = QStringLiteral("local");
      placeholder.project_id = project_id;
      placeholder.cwd = cwd;
      placeholder.model = state_.model;
      placeholder.provider = state_.provider;
      placeholder.reasoning_effort = state_.reasoning_effort;
      placeholder.started_at_secs = QDateTime::currentSecsSinceEpoch();
      placeholder.last_active_secs = placeholder.started_at_secs;
      state_.sessions.insert(state_.sessions.begin(), std::move(placeholder));
      ++state_.today_count;
      PublishLocked();
    }
    qInfo("new session %.12s", qUtf8Printable(session_id));
    FlushDeferredPrompts();
    return;
  }

  if (!error.isEmpty()) {
    if (!resume_requested.isEmpty()) {
      FailAttach(resume_requested, error);
      return;
    }
    PublishError(error);
    return;
  }

  // Everything below describes a `session.resume` answer: the still-open
  // requests it re-delivers, the runtime id and pending snapshot it carries,
  // and the attach it completes. Any other unmatched answer (a replay page, a
  // capability frame, `approval.respond`, ...) must not be folded in: this
  // block re-sends `prompt.receipt` whenever an admission is still open, so a
  // stray answer here started one new request per reply. Each receipt answer
  // was stray by then (the single slot had already been overwritten), which
  // fed the next one -- a self-sustaining 100-1000 req/s gateway flood.
  if (resume_requested.isEmpty()) {
    return;
  }

  // A resume answer carries the still-open requests; re-deliver them so a card
  // survives a dropped socket instead of vanishing until the agent's deadline.
  const QJsonArray open_requests =
      result.value(QStringLiteral("open_requests")).toArray();
  for (const QJsonValue& value : open_requests) {
    const QJsonObject request = value.toObject();
    AcceptServerRequest(request.value(QStringLiteral("id")),
                        request.value(QStringLiteral("method")).toString(),
                        request.value(QStringLiteral("params")).toObject());
  }
  const QJsonObject pending_approval =
      result.value(QStringLiteral("pending_approval")).toObject();
  if (!pending_approval.isEmpty()) {
    AcceptCanonicalPrompt(
        QStringLiteral("approval"),
        pending_approval.value(QStringLiteral("session_id")).toString(),
        pending_approval);
  }
  const QJsonObject pending_clarify =
      result.value(QStringLiteral("pending_clarify")).toObject();
  if (!pending_clarify.isEmpty()) {
    AcceptCanonicalPrompt(
        QStringLiteral("clarify"),
        pending_clarify.value(QStringLiteral("session_id")).toString(),
        pending_clarify);
  }
  const QJsonObject pending_connection =
      result.value(QStringLiteral("pending_connection")).toObject();
  if (!pending_connection.isEmpty()) {
    // The resume snapshot carries the operation but not an envelope, so bind
    // it to the stored session the answers must name as the owner.
    QString connection_session =
        pending_connection.value(QStringLiteral("session_id")).toString();
    if (connection_session.isEmpty()) {
      // The owner is the live UI sid, not the durable stored key.
      connection_session =
          result.value(QStringLiteral("session_id")).toString();
    }
    if (connection_session.isEmpty()) {
      connection_session =
          result.value(QStringLiteral("stored_session_id")).toString();
    }
    if (!connection_session.isEmpty()) {
      AcceptConnectionRequest(connection_session, pending_connection);
    }
  }

  // A resume answer carries the live state; fold the useful bits into the
  // snapshot without replacing the REST-loaded transcript.
  const QJsonObject info = result.value(QStringLiteral("info")).toObject();
  const QString runtime = result.value(QStringLiteral("session_id")).toString();
  const QString stored =
      result.value(QStringLiteral("stored_session_id")).toString();
  QString receipt_session;
  QString receipt_admission;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    // Replay frames are keyed by the runtime id. Adopt it before the replay
    // answer arrives, otherwise the session filter drops every replayed
    // message for a resumed conversation. A compaction hands the same
    // conversation a fresh id, so the answer is trusted whenever it belongs to
    // the resume we sent -- comparing its `stored_session_id` instead would
    // never adopt the new id, leaving every session-scoped RPC (`slash.exec`
    // included) on a key the gateway no longer holds.
    if (!runtime.isEmpty() &&
        (stored == state_.selected_session_id ||
         (!resume_requested.isEmpty() &&
          resume_requested == state_.selected_session_id))) {
      runtime_session_id_ = runtime;
    }
    if (!runtime.isEmpty() && !stored.isEmpty()) {
      stored_session_by_runtime_[runtime] = stored;
    }
    if (state_.selected_session_id.isEmpty() && !stored.isEmpty()) {
      state_.selected_session_id = stored;
    }
    ApplyPendingSnapshotLocked(result);
    if (!admission_id_.isEmpty() && socket_ != nullptr) {
      receipt_session = state_.selected_session_id;
      if (receipt_session.isEmpty()) {
        receipt_session = stored;
      }
      receipt_admission = admission_id_;
    }
    // session.resume carries the authoritative claim identity at the top
    // level. Without it a Stop pressed before the first event would send no
    // generation and the gateway would reject it as stale.
    if (result.contains(QStringLiteral("execution_generation"))) {
      execution_generation_ =
          result.value(QStringLiteral("execution_generation")).toInt(-1);
    }
    if (result.contains(QStringLiteral("running"))) {
      ApplyRunningSnapshot(&state_,
                           result.value(QStringLiteral("running")).toBool());
    } else if (!info.isEmpty() && info.contains(QStringLiteral("running"))) {
      ApplyRunningSnapshot(&state_,
                           info.value(QStringLiteral("running")).toBool());
    }
    if (!info.isEmpty() || result.contains(QStringLiteral("running")) ||
        result.contains(QStringLiteral("execution_generation"))) {
      // Start the quiet-stream clock from the fresh resume report; otherwise a
      // UI that attaches mid-turn with no subsequent event never reconciles.
      last_event_ms_ = QDateTime::currentMSecsSinceEpoch();
      PublishLocked();
    }
  }
  if (!receipt_session.isEmpty() && !receipt_admission.isEmpty() &&
      socket_ != nullptr && receipt_admission_ != receipt_admission) {
    // One poll per admission is enough: the event stream reports the
    // transition, and re-asking on every resume (or re-attach) of the same
    // turn only adds load to a gateway already running it.
    receipt_admission_ = receipt_admission;
    pending_receipt_id_ = socket_->RequestRpc(
        QStringLiteral("prompt.receipt"),
        BuildPromptReceiptParams(receipt_session, receipt_admission));
  }
  // A slash refused with `not_found` waited for this answer: the live id is
  // known now, so run it instead of leaving the user with a dead command.
  std::vector<PendingSlashRequest> reslash;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    reslash.swap(reslash_after_resume_);
  }
  for (const PendingSlashRequest& request : reslash) {
    ReissueSlash(request);
  }
  // The gateway holds a subscription for this chat now, filed under the id its
  // answer names. Record both halves before releasing anything: a submit is
  // gated on the row id it asked about and travels with the id the gateway
  // actually holds, which differ after a compaction.
  {
    std::lock_guard<std::mutex> lock(mutex_);
    subscribed_requested_id_ = resume_requested;
    subscribed_session_id_ = runtime.isEmpty() ? resume_requested : runtime;
    attach_retries_ = 0;
  }
  if (PromptOperation* operation = prompt_operations_.Active();
      operation != nullptr && operation->awaiting_attach &&
      operation->session_id == resume_requested) {
    operation->awaiting_attach = false;
    // Resume the same path `StartNextPromptOperation` would have taken, so a
    // prompt's attachments are still ticketed before its text goes out.
    if (operation->attachments.isEmpty()) {
      SubmitActivePromptOperation();
    } else {
      SendActivePromptAttachments();
    }
  }
}

void ProfileWorker::ApplyPendingSnapshotLocked(const QJsonObject& source) {
  if (!source.contains(QStringLiteral("pending"))) {
    return;
  }
  const int epoch = source.value(QStringLiteral("authority_epoch"))
                        .toInt(state_.pending_authority_epoch);
  const int revision = source.contains(QStringLiteral("revision"))
                           ? source.value(QStringLiteral("revision")).toInt(-1)
                           : -1;
  if (!PendingSnapshotWins(epoch, revision, state_.pending_authority_epoch,
                           state_.pending_revision)) {
    return;
  }
  std::vector<PendingAdmission> pending =
      ParsePendingAdmissions(source.value(QStringLiteral("pending")).toArray());
  pending.erase(std::remove_if(pending.begin(), pending.end(),
                               [this](const PendingAdmission& admission) {
                                 return pending_prompts_.IsForgotten(
                                     admission.admission_id);
                               }),
                pending.end());
  if (!pending_prompts_baseline_ready_) {
    // Reconnect/resume snapshots describe history the UI already has. Seed the
    // baseline without emitting any user rows for admissions already started.
    pending_prompts_.Reset(pending);
    pending_prompts_baseline_ready_ = true;
  } else {
    const qint64 now_ms = QDateTime::currentMSecsSinceEpoch();
    for (const PendingAdmission& admission :
         pending_prompts_.Observe(pending, now_ms)) {
      AppendUserPromptLocked(admission.text);
    }
  }
  state_.pending_admissions = std::move(pending);
  // Revisions are only comparable inside one authority epoch. When a new
  // owner starts numbering over, keep its first revision even if it is zero,
  // otherwise a later snapshot from the new epoch looks older than the old
  // epoch's last revision.
  const bool new_epoch = epoch != state_.pending_authority_epoch;
  state_.pending_authority_epoch = epoch;
  if (new_epoch || revision > 0) {
    state_.pending_revision = revision;
  }
}

ChatMessage* ProfileWorker::StreamingAssistantLocked() {
  for (auto it = state_.messages.rbegin(); it != state_.messages.rend(); ++it) {
    if (it->streaming) {
      return &(*it);
    }
    if (it->role == MessageRole::kUser) {
      break;
    }
  }
  return nullptr;
}

void ProfileWorker::ReparseStreamingLocked(ChatMessage* message) {
  if (message == nullptr) {
    return;
  }
  message->blocks = ParseMarkdown(message->raw_text);
  if (message->blocks.empty()) {
    MessageBlock paragraph;
    paragraph.kind = BlockKind::kParagraph;
    message->blocks.push_back(std::move(paragraph));
  }
}

void ProfileWorker::AppendAssistantDelta(const QString& text,
                                         const QString& turn_id, int segment,
                                         int offset) {
  if (text.isEmpty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  ChatMessage* target =
      ApplyAssistantDelta(&state_.messages, text, turn_id, segment, offset);
  if (target == nullptr) {
    return;
  }
  // Re-parse while the answer is still arriving so headings, lists and fenced
  // code appear as blocks instead of landing all at once on completion.
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (now - last_reparse_ms_ >= 66) {
    last_reparse_ms_ = now;
    ReparseStreamingLocked(target);
  }
  MaybePublishLocked();
}

void ProfileWorker::AppendReasoningDelta(const QString& text, bool streaming) {
  if (text.isEmpty()) {
    return;
  }
  if (!streaming) {
    // `reasoning.available` repeats the whole body when a provider streamed it
    // as deltas. Appending it again doubled the panel (and its scroll height),
    // so a non-streaming update replaces text the deltas already produced.
    std::lock_guard<std::mutex> lock(mutex_);
    ChatMessage* target = StreamingAssistantLocked();
    if (target != nullptr && !target->reasoning.isEmpty()) {
      target->reasoning_streaming = false;
      MaybePublishLocked();
      return;
    }
  }
  std::lock_guard<std::mutex> lock(mutex_);
  ChatMessage* target = StreamingAssistantLocked();
  if (target == nullptr) {
    // Reasoning can start before the first message.delta. Keep it on the
    // answer the deltas will attach to, in the same message.
    ChatMessage message;
    message.role = MessageRole::kAssistant;
    message.author = QStringLiteral("Hermes");
    message.timestamp = QDateTime::currentDateTime();
    message.streaming = true;
    state_.messages.push_back(std::move(message));
    target = &state_.messages.back();
  }
  target->reasoning += text;
  target->reasoning_streaming = streaming;
  MaybePublishLocked();
}

void ProfileWorker::AppendMoaReasoning(const QString& text, bool replace) {
  if (text.isEmpty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  ChatMessage* target = StreamingAssistantLocked();
  if (target == nullptr) {
    ChatMessage message;
    message.role = MessageRole::kAssistant;
    message.author = QStringLiteral("Hermes");
    message.timestamp = QDateTime::currentDateTime();
    message.streaming = true;
    state_.messages.push_back(std::move(message));
    target = &state_.messages.back();
  }
  // The first MoA line replaces stale provider reasoning, and the first
  // reference replaces the aggregate progress block. Later frames append.
  if (replace) {
    target->reasoning.clear();
  }
  target->reasoning += text;
  target->reasoning_streaming = true;
  MaybePublishLocked();
}

void ProfileWorker::CompleteAssistant(const QString& text,
                                      const QString& failure,
                                      const QString& admission_id,
                                      bool response_previewed) {
  const bool error = !failure.isEmpty();
  bool superseded = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto prune_pending = [&](bool clear_steering) {
      for (const PendingAdmission& admission : state_.pending_admissions) {
        const bool completed =
            !admission_id.isEmpty() && admission.admission_id == admission_id;
        const bool terminal = admission.status == QStringLiteral("terminal");
        if (completed || terminal || (clear_steering && admission.steering)) {
          pending_prompts_.Forget(admission.admission_id);
        }
      }
      PrunePendingAdmissionsForCompletion(&state_.pending_admissions,
                                          admission_id, clear_steering);
    };
    const bool was_running = state_.running;
    // A `message.complete` can close one phase of a turn whose durable
    // admission is still `started`: gateway goal/auto-continue followups emit
    // completion frames between nested turns. Keep the running claim and the
    // completion notice for the real settlement; the pending snapshot that
    // retires the admission arrives with the final `session.info`.
    const bool live_admission = HasStartedPendingAdmission(state_);
    qint64 elapsed_ms = 0;
    ChatMessage* target = nullptr;
    // Walk backwards: a user row newer than the streaming answer means this
    // completion belongs to a turn that Inject already replaced. Cancelling a
    // started admission interrupts it, but its `message.complete` can arrive
    // after the replacement prompt was submitted; letting it clear `running`
    // and `admission_id_` here would make the new turn look dead.
    for (auto it = state_.messages.rbegin(); it != state_.messages.rend();
         ++it) {
      if (it->role == MessageRole::kUser) {
        superseded = true;
      }
      if (it->streaming) {
        target = &(*it);
        break;
      }
    }
    if (target == nullptr && response_previewed && !text.trimmed().isEmpty()) {
      // The final reply is the same model response that was already sealed as
      // an interim segment; settle onto it instead of painting it twice.
      for (auto it = state_.messages.rbegin(); it != state_.messages.rend();
           ++it) {
        if (it->role == MessageRole::kUser) {
          break;
        }
        if (it->role == MessageRole::kAssistant &&
            it->raw_text.trimmed() == text.trimmed()) {
          target = &(*it);
          break;
        }
      }
    }
    if (target == nullptr && superseded) {
      qInfo("ignoring completion for superseded turn session=%.12s",
            qUtf8Printable(state_.selected_session_id));
      return;
    }
    if (target == nullptr && text.trimmed().isEmpty() && failure.isEmpty()) {
      // No streaming answer exists and the frame carries neither text nor an
      // error. This is a replayed or relayed close frame, not a turn this UI
      // watched produce anything. Ignore it: painting a blank answer here also
      // queues a phantom "finished in 0.0s" notice right as the next prompt is
      // starting.
      qInfo("ignoring stray empty completion session=%.12s",
            qUtf8Printable(state_.selected_session_id));
      return;
    }
    if (target == nullptr) {
      ChatMessage message;
      message.role = MessageRole::kAssistant;
      message.author = QStringLiteral("Hermes");
      message.timestamp = QDateTime::currentDateTime();
      state_.messages.push_back(std::move(message));
      target = &state_.messages.back();
    }
    if (!text.trimmed().isEmpty()) {
      target->raw_text = text;
      target->blocks = ParseMarkdown(text);
    } else if (!target->raw_text.isEmpty()) {
      target->blocks = ParseMarkdown(target->raw_text);
    }
    if (target->timestamp.isValid()) {
      elapsed_ms = target->timestamp.msecsTo(QDateTime::currentDateTime());
      if (elapsed_ms >= 0) {
        target->duration_secs = static_cast<double>(elapsed_ms) / 1000.0;
      } else {
        elapsed_ms = 0;
      }
    }
    target->streaming = false;
    target->reasoning_streaming = false;
    if (superseded) {
      // Keep the replacement turn's running/admission bookkeeping intact.
      NoteActivityLocked();
      PublishLocked();
      qInfo("turn complete (superseded) session=%.12s chars=%lld error=%d",
            qUtf8Printable(state_.selected_session_id),
            static_cast<qint64>(text.size()), error ? 1 : 0);
      return;
    }
    if (live_admission) {
      NoteActivityLocked();
      PublishLocked();
      qInfo(
          "turn phase complete with live admission session=%.12s "
          "chars=%lld error=%d",
          qUtf8Printable(state_.selected_session_id),
          static_cast<qint64>(text.size()), error ? 1 : 0);
    } else {
      const QString completed_session = state_.selected_session_id;
      const qint64 started = turn_started_by_session_.take(completed_session);
      if (started > 0) {
        elapsed_ms = QDateTime::currentMSecsSinceEpoch() - started;
      }
      const QString completed_prompt =
          turn_prompt_by_session_.take(completed_session);
      state_.running = false;
      state_.running_session_id.clear();
      // The user cancelled this turn. An `interrupted` failure frame is the
      // expected end of a Stop, so keep the settled "stopped" state instead of
      // turning the cancellation red or announcing it as a finished turn.
      const bool cancelled = stop_settled_;
      CompleteTurn(&state_, cancelled ? QString() : failure);
      if (cancelled) {
        state_.status_text = QStringLiteral("stopped");
      }
      // A completion for a turn that began before this UI attached has no start
      // stamp and no prompt. It is still worth folding into the transcript, but
      // a banner for it would arrive as a phantom "finished in 0.0s".
      if (!cancelled && (started > 0 || was_running)) {
        RecordTurnCompletion(&state_, completed_session, completed_prompt,
                             failure, elapsed_ms);
      }
      prune_pending(true);
      NoteActivityLocked();
      state_.requests.clear();
      admission_id_.clear();
      admission_status_.clear();
      pending_receipt_id_ = -1;
      qInfo("turn complete session=%.12s chars=%lld error=%d",
            qUtf8Printable(state_.selected_session_id),
            static_cast<qint64>(text.size()), error ? 1 : 0);
      PublishLocked();
    }
  }
  if (message_refresh_timer_ != nullptr) {
    message_refresh_timer_->start(700);
  }
  QTimer::singleShot(800, this, [this]() { FetchSessions(); });
}

void ProfileWorker::AppendToolRow(const QString& id, const QString& name,
                                  const QString& detail) {
  if (!id.isEmpty()) {
    for (ChatMessage& message : state_.messages) {
      for (MessageBlock& block : message.blocks) {
        if (block.kind == BlockKind::kTool && block.id == id) {
          block.detail = detail;
          return;
        }
      }
    }
  }
  MessageBlock block;
  block.kind = BlockKind::kTool;
  block.text = name;
  block.detail = detail;
  block.id = id;
  // Keep consecutive tool calls in one assistant message: the transcript
  // collapses that run into a single "N actions" row instead of one message
  // and one full-width row per call. A text reply ends the run because the
  // last message then holds prose, not only tool blocks.
  if (!state_.messages.empty()) {
    ChatMessage& last = state_.messages.back();
    const bool tool_only =
        !last.blocks.empty() &&
        std::all_of(last.blocks.begin(), last.blocks.end(),
                    [](const MessageBlock& existing) {
                      return existing.kind == BlockKind::kTool;
                    });
    if (last.role == MessageRole::kAssistant && tool_only) {
      last.blocks.push_back(std::move(block));
      return;
    }
  }
  ChatMessage message;
  message.id = id;
  message.role = MessageRole::kAssistant;
  message.author = QStringLiteral("Hermes");
  message.timestamp = QDateTime::currentDateTime();
  message.blocks.push_back(std::move(block));
  state_.messages.push_back(std::move(message));
}

void ProfileWorker::UpdateToolRow(const QString& id, const QString& detail) {
  if (id.isEmpty()) {
    return;
  }
  for (ChatMessage& message : state_.messages) {
    for (MessageBlock& block : message.blocks) {
      if (block.kind == BlockKind::kTool && block.id == id) {
        block.detail = detail;
        return;
      }
    }
  }
}

void ProfileWorker::RespondRequest(const QString& request_id,
                                   const QJsonObject& result) {
  QString id = request_id;
  QString method;
  QString session_id;
  bool via_rpc = false;
  int execution_generation = -1;
  std::vector<ClarifyQuestion> questions;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = state_.requests.begin(); it != state_.requests.end(); ++it) {
      if (it->id == id) {
        method = it->method;
        session_id = it->session_id;
        via_rpc = it->via_rpc;
        execution_generation = it->execution_generation;
        questions = it->questions;
        if (method == QStringLiteral("connection")) {
          // The operation stays live until a `connection.update` settles it.
          // Mark the answered rows in-flight so the card cannot double-send.
          for (const QJsonValue& value :
               result.value(QStringLiteral("targets")).toArray()) {
            const QJsonObject answer = value.toObject();
            const QString name =
                answer.value(QStringLiteral("name")).toString();
            const QString status =
                answer.value(QStringLiteral("status")).toString();
            for (ConnectionTarget& target : it->connection.targets) {
              if (target.name == name) {
                target.state = status == QStringLiteral("skipped")
                                   ? QStringLiteral("skipped")
                                   : QStringLiteral("initiated");
                break;
              }
            }
          }
          ++it->revision;
        } else {
          state_.requests.erase(it);
        }
        break;
      }
    }
    PublishLocked();
  }
  if (id.isEmpty() || socket_ == nullptr || !socket_->IsConnected()) {
    return;
  }

  if (method == QStringLiteral("connection")) {
    socket_->RespondConnection(id, session_id, result);
    qInfo("connection.respond profile=%s op=%s", qUtf8Printable(name_),
          qUtf8Printable(id));
    return;
  }

  if (via_rpc) {
    // Event-origin prompt: answer through the session RPC, not a JSON-RPC
    // response frame. Batch clarify locks each question; the last one resolves
    // the blocked tool call.
    if (method == QStringLiteral("approval")) {
      QString choice = result.value(QStringLiteral("choice")).toString();
      if (choice.isEmpty()) {
        choice = QStringLiteral("deny");
      }
      socket_->RespondPrompt(QStringLiteral("approval"), session_id,
                             execution_generation, id, choice);
    } else if (method == QStringLiteral("clarify")) {
      const QJsonObject answers =
          result.value(QStringLiteral("answers")).toObject();
      if (questions.size() <= 1) {
        QString answer;
        if (!questions.empty()) {
          answer = answers.value(questions.front().qid).toString();
        } else if (!answers.isEmpty()) {
          answer = answers.begin().value().toString();
        }
        socket_->RespondPrompt(QStringLiteral("clarify"), session_id,
                               execution_generation, id, answer);
      } else {
        for (const ClarifyQuestion& question : questions) {
          socket_->LockClarify(id, question.qid,
                               answers.value(question.qid).toString());
        }
      }
    }
    qInfo("respond-rpc profile=%s method=%s keys=%lld", qUtf8Printable(name_),
          qUtf8Printable(method), static_cast<qint64>(result.size()));
    return;
  }

  socket_->Respond(QJsonValue(id), result);
  // Log the shape, never the values: `result` can carry a secret.
  qInfo("respond profile=%s method=%s keys=%lld", qUtf8Printable(name_),
        qUtf8Printable(method), static_cast<qint64>(result.size()));
}

void ProfileWorker::RefreshRunningSessionIdsLocked() {
  state_.running_session_ids =
      RunningSessionIds(state_, background_running_by_session_);
}

void ProfileWorker::PublishLocked() {
  StallMonitor::Activity activity(QStringLiteral("publish snapshot"));
  ++state_.revision;
  RefreshRunningSessionIdsLocked();
  published_ = std::make_shared<ProfileSnapshot>(state_);
  last_publish_ms_ = QDateTime::currentMSecsSinceEpoch();
  cache_dirty_ = true;
}

void ProfileWorker::MaybePublishLocked() {
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (now - last_publish_ms_ < kPublishIntervalMs) {
    return;
  }
  PublishLocked();
}

void ProfileWorker::PublishError(const QString& error, bool ends_turn) {
  if (shutting_down_) {
    return;
  }
  qWarning("profile %s: %s", qUtf8Printable(name_), qUtf8Printable(error));
  std::lock_guard<std::mutex> lock(mutex_);
  ApplyProfileError(&state_, error, ends_turn);
  PublishLocked();
}

void ProfileWorker::NoteActivityLocked() {
  if (!foreground_) {
    ++state_.unread;
  }
}

}  // namespace hermes::ui
