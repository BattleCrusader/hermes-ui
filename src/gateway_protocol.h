// Copyright 2026 The Hermes Qt Spike Authors.

#ifndef HERMES_UI_GATEWAY_PROTOCOL_H_
#define HERMES_UI_GATEWAY_PROTOCOL_H_

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <vector>

#include "src/model.h"

namespace hermes::ui {

struct SessionMutationSpec {
  QString operation;
  QJsonObject payload;
};

// Canonical `session.create` is idempotent per `request_id`, so a retried
// create returns the first session instead of a duplicate. The canonical
// owner rejects the legacy `idempotency_key` field as unknown.
// `model`/`provider` pin the pick made in a fresh-chat composer. A model is a
// session property the gateway resolves at turn time, so a create that omits
// them starts the chat on the profile default no matter what the composer
// showed. Empty means "inherit the profile default".
QJsonObject BuildSessionCreateParams(const QString& profile,
                                     const QString& request_id,
                                     const QString& cwd = QString(),
                                     const QString& provider = QString(),
                                     const QString& model = QString());

// The route a freshly created chat actually runs. `session.create` returns the
// same `info` projection as `session.info`; its `model`/`provider` is the
// profile default unless the create carried a fresh-chat pick. A blank session
// has no `/api/sessions` row yet, so the composer has no other source for it.
struct SessionModelPick {
  QString provider;
  QString model;
  QString reasoning_effort;
};

SessionModelPick ParseSessionModelInfo(const QJsonObject& info);

// A model picked in the composer before the chat existed belongs to that fresh
// chat only. A pin left on the previously selected chat is that chat's
// override and must not ride into a new session.
bool CarryFreshChatModelPin(const QString& pinned_session_id,
                            const QString& pinned_model);

// Revision/generation-fenced canonical mutation.
QJsonObject BuildSessionMutateParams(const QString& session_id,
                                     const QString& request_id,
                                     int expected_revision,
                                     const QString& operation,
                                     const QJsonObject& payload,
                                     int expected_generation);

// Maps a sidebar PATCH body onto the closed `session.mutate` operation set.
SessionMutationSpec SessionMutationForPatch(const QJsonObject& patch);

QJsonObject BuildSessionEventsSinceParams(const QString& session_id,
                                          const QString& profile,
                                          int last_seen);

// Branch helpers. The canonical branch is `session.mutate operation=branch`
// with the clicked row's durable id as `through_message_id`. The legacy
// `session.branch` instead counts the parent's visible user/assistant history,
// not every tool/system row the native transcript folds in. The fallback seed
// (`session.create` with `messages`) needs the same visible prefix so an older
// gateway that lacks both branch forms can still fork.
bool IsBranchableMessage(const ChatMessage& message);
int BranchVisibleCount(const std::vector<ChatMessage>& messages,
                       int end_index);
QJsonArray BuildBranchSeedMessages(const std::vector<ChatMessage>& messages,
                                   int end_index);
bool IsMissingRpcMethodError(const QString& error);

QJsonObject BuildPromptReceiptParams(const QString& session_id,
                                     const QString& admission_id);

// Stop is fenced on the running turn's claim identity. A missing generation is
// rejected by the gateway as `stale_generation`, so only omit it when unknown.
QJsonObject BuildInterruptParams(const QString& session_id,
                                 int execution_generation);

// Desktop `/stop` keeps two meanings: end this chat's turn, then kill the
// terminal processes this chat owns. `process.stop` is session-scoped; the
// registry-wide `kill_all` is intentionally not part of this sequence.
QJsonObject BuildProcessStopParams(const QString& session_id);

struct GatewayCall {
  QString method;
  QJsonObject params;
};

// The exact `/stop` RPC order: interrupt the claim first, then stop processes.
// Both calls carry only the selected session id, so Stop can never kill a
// sibling chat's work.
std::vector<GatewayCall> BuildSessionStopCalls(const QString& session_id,
                                               int execution_generation);

// A cached execution generation can be stale when the event stream was
// detached or reaped. `session.resume` reports the live runtime id and claim
// identity, so Stop refreshes both before fencing its interrupt. Missing
// fields fall back to what the UI already knew.
struct StopResumeTarget {
  QString session_id;
  int execution_generation = -1;
  bool running = false;
};
StopResumeTarget ResolveStopResumeTarget(const QJsonObject& resume,
                                         const QString& fallback_session_id,
                                         int fallback_generation);

// Gateway-owned queue snapshot. `session.resume` and `session.info` publish
// the same row shape; parsing it here keeps the worker and the queue dialog on
// one definition. Rows remain in FIFO order.
std::vector<PendingAdmission> ParsePendingAdmissions(const QJsonArray& rows);

// A same-epoch older snapshot must not prove an admission left the queue. A
// different epoch means the sequences are incomparable and the current owner
// is authoritative. `known_revision < 0` accepts the first snapshot.
bool PendingSnapshotWins(int authority_epoch, int revision, int known_epoch,
                         int known_revision);

QJsonObject BuildPromptCancelParams(const QString& session_id,
                                    const QString& admission_id,
                                    const QString& profile = QString());
QJsonObject BuildPromptSteerQueuedParams(const QString& session_id,
                                         const QString& admission_id,
                                         const QString& profile = QString());
QJsonObject BuildPromptReplaceQueuedParams(const QString& session_id,
                                           const QString& admission_id,
                                           const QString& submission_id,
                                           const QString& text,
                                           const QString& profile = QString());
QJsonObject BuildPromptResolveUnknownParams(const QString& session_id,
                                            const QString& admission_id,
                                            int execution_generation,
                                            const QString& profile = QString());

// `connection.request` / `connection.update` / resume `pending_connection`.
// The operation is backend-owned: this parser only projects the full snapshot,
// and `BuildConnectionRespondParams` wraps the card's per-target answer.
ConnectionOperation ParseConnectionOperation(const QJsonObject& payload);
QJsonObject BuildConnectionRespondParams(const QString& op_id,
                                         const QString& session_id,
                                         const QJsonObject& result,
                                         const QString& profile = QString());

// Desktop /handoff: the platform token is the first word and case-insensitive.
QString NormalizeHandoffPlatform(const QString& args);
QString HandoffStatusText(const QString& state, const QString& platform,
                          const QString& error);

}  // namespace hermes::ui

#endif  // HERMES_UI_GATEWAY_PROTOCOL_H_
