# Desktop feature inventory (generated)

Source: `~/.hermes/hermes-agent/apps/desktop` and the gateway's `hermes_cli/web_routers`. Regenerate with `python3 scripts/gen_feature_inventory.py`. Every list below is the actual file/route set on disk, so it is the parity checklist rather than a summary.
## Routes and app views

- App routes (15): session-import, new, settings, command-center, connections, capabilities, messaging, webhooks, artifacts, cron, inbox, profiles, agents, starmap, design-system
- App views (16): session-import, agents, artifacts, capabilities, chat, command-center, connections, cron, design-system, extension, inbox, messaging, profiles, settings, starmap, webhooks
- Session routes are `/<session-id>`; reserved app paths are excluded from the session-id parser.

## App areas (33)

- agent-settings (39 non-test files)
- agents (1 non-test files)
- artifacts (3 non-test files)
- capabilities (137 non-test files)
- chat (381 non-test files)
- command-center (3 non-test files)
- command-palette (11 non-test files)
- context-menu (5 non-test files)
- contrib (43 non-test files)
- cron (14 non-test files)
- discovery (27 non-test files)
- gateway (17 non-test files)
- hooks (10 non-test files)
- hud (10 non-test files)
- inbox (1 non-test files)
- learning (1 non-test files)
- library (7 non-test files)
- messaging (12 non-test files)
- overlays (10 non-test files)
- pet-generate (11 non-test files)
- pet-overlay (2 non-test files)
- profiles (5 non-test files)
- quick-entry (3 non-test files)
- redesign (46 non-test files)
- right-sidebar (46 non-test files)
- routines (23 non-test files)
- session (112 non-test files)
- session-import (2 non-test files)
- settings (181 non-test files)
- shell (48 non-test files)
- starmap (16 non-test files)
- wake-indicator (2 non-test files)
- webhooks (1 non-test files)

## Settings files (181)

- src/app/settings/about-settings.tsx
- src/app/settings/agent-config-fields.tsx
- src/app/settings/agent-settings-link.tsx
- src/app/settings/appearance-contrib.tsx
- src/app/settings/appearance-overview.tsx
- src/app/settings/appearance-settings.tsx
- src/app/settings/appearance-theme-rows.tsx
- src/app/settings/aux-task-rows.tsx
- src/app/settings/backup-settings.tsx
- src/app/settings/backup-transfer-views.tsx
- src/app/settings/billing/account-row-value.tsx
- src/app/settings/billing/current-plan-card.tsx
- src/app/settings/billing/index.tsx
- src/app/settings/billing/inline-feedback.tsx
- src/app/settings/billing/keep-going-on-credits-row.tsx
- src/app/settings/billing/plans-view.tsx
- src/app/settings/billing/tier-art.tsx
- src/app/settings/browser-real-profile-panel.tsx
- src/app/settings/chat-font-setting.tsx
- src/app/settings/cli-login-accounts.tsx
- src/app/settings/cloud-machines-panel.tsx
- src/app/settings/cloud-mode-panel.tsx
- src/app/settings/cloud-sign-in-pending.tsx
- src/app/settings/combobox-input.tsx
- src/app/settings/computer-use-panel.tsx
- src/app/settings/config-field.tsx
- src/app/settings/config-settings.tsx
- src/app/settings/config-transfer.tsx
- src/app/settings/connection-editor.tsx
- src/app/settings/connection-row.tsx
- src/app/settings/connections-registry.tsx
- src/app/settings/credential-key-ui.tsx
- src/app/settings/custom-endpoints-settings.tsx
- src/app/settings/delegation/model-route-dialog.tsx
- src/app/settings/delegation/model-routes.tsx
- src/app/settings/delegation/profile-routes.tsx
- src/app/settings/delegation/routing-section.tsx
- src/app/settings/delegation/subagent-model-gate.tsx
- src/app/settings/delegation-model-provider-field.tsx
- src/app/settings/delegation-route-row.tsx
- src/app/settings/env-credentials.tsx
- src/app/settings/env-var-actions-menu.tsx
- src/app/settings/fallback-models-field.tsx
- src/app/settings/gateway-autostart-setting.tsx
- src/app/settings/gateway-mode-section.tsx
- src/app/settings/gateway-settings.tsx
- src/app/settings/host-gated-config-field.tsx
- src/app/settings/hud-modifier-settings.tsx
- src/app/settings/index.tsx
- src/app/settings/interface-mode-settings.tsx
- src/app/settings/keybind-settings.tsx
- src/app/settings/keychain-encryption-setting.tsx
- src/app/settings/keys-settings.tsx
- src/app/settings/live-voice-access.tsx
- src/app/settings/local-model-download-progress.tsx
- src/app/settings/local-models-browse.tsx
- src/app/settings/local-models-hardware-section.tsx
- src/app/settings/local-models-model-rows.tsx
- src/app/settings/local-models-models-section.tsx
- src/app/settings/local-models-quickstart.tsx
- src/app/settings/local-models-runtime-section.tsx
- src/app/settings/local-models-section.tsx
- src/app/settings/local-models-settings.tsx
- src/app/settings/machine-version-rows.tsx
- src/app/settings/machine-version.tsx
- src/app/settings/managed-updates-section.tsx
- src/app/settings/memory/connect.tsx
- src/app/settings/memory/field-control.tsx
- src/app/settings/memory/memory-layers.tsx
- src/app/settings/memory/provider-config-modal.tsx
- src/app/settings/memory/provider-config-panel.tsx
- src/app/settings/minimize-to-tray-setting.tsx
- src/app/settings/model-select.tsx
- src/app/settings/model-settings-unified.tsx
- src/app/settings/model-settings.tsx
- src/app/settings/notifications-settings.tsx
- src/app/settings/onboarding-settings.tsx
- src/app/settings/page-header-slot.tsx
- src/app/settings/personality-field.tsx
- src/app/settings/pet-settings.tsx
- src/app/settings/plugin-install-capabilities.tsx
- src/app/settings/plugin-install-details.tsx
- src/app/settings/plugin-install-modal.tsx
- src/app/settings/plugin-settings-form.tsx
- src/app/settings/plugin-settings.tsx
- src/app/settings/portal-safety-fields.tsx
- src/app/settings/primitives.tsx
- src/app/settings/profile-scope.tsx
- src/app/settings/providers-settings.tsx
- src/app/settings/quick-entry-settings.tsx
- src/app/settings/screenshot-settings.tsx
- src/app/settings/searchable-select.tsx
- src/app/settings/sessions-settings.tsx
- src/app/settings/settings-card.tsx
- src/app/settings/settings-home.tsx
- src/app/settings/settings-page-search.tsx
- src/app/settings/settings-subview-tabs.tsx
- src/app/settings/shared-metrics-settings.tsx
- src/app/settings/simplified-agent-feedback.tsx
- src/app/settings/stt-provider-field.tsx
- src/app/settings/subpage-navigation.tsx
- src/app/settings/system/index.tsx
- src/app/settings/terminal-backend-panel.tsx
- src/app/settings/terminal-font-setting.tsx
- src/app/settings/toolset-config-panel.tsx
- src/app/settings/toolset-oauth.tsx
- src/app/settings/uninstall-section.tsx
- src/app/settings/update-channel-row.tsx
- src/app/settings/usage/index.tsx
- src/app/settings/vault-rows.tsx
- src/app/settings/vault-settings.tsx
- src/app/settings/voice-desktop-rows.tsx
- src/app/settings/voice-provider-fields.tsx
- src/app/settings/web-access-settings.tsx
- src/app/settings/webapp-gateway-settings.tsx
- src/app/settings/webapp-oauth-paste-field.tsx
- src/app/settings/advanced-search.ts
- src/app/settings/appearance-advanced-copy.ts
- src/app/settings/appearance-overview-copy.ts
- src/app/settings/appearance-search.ts
- src/app/settings/appearance-subpages.ts
- src/app/settings/appearance-theme-copy.ts
- src/app/settings/auto-archive.ts
- src/app/settings/backup-agent-pick.ts
- src/app/settings/backup-install-login.ts
- src/app/settings/backup-palette.ts
- src/app/settings/billing/api.ts
- src/app/settings/billing/dev-fixtures.ts
- src/app/settings/billing/errors.ts
- src/app/settings/billing/open-external.ts
- src/app/settings/billing/simulated-api.ts
- src/app/settings/billing/types.ts
- src/app/settings/billing/use-billing-state.ts
- src/app/settings/billing/use-charge-poller.ts
- src/app/settings/billing/use-step-up.ts
- src/app/settings/billing/use-subscription-change.ts
- src/app/settings/cloud-machines-copy.ts
- src/app/settings/cloud-machines-state.ts
- src/app/settings/cloud-sign-in-link.ts
- src/app/settings/command-center-redirect.ts
- src/app/settings/config-draft.ts
- src/app/settings/config-owned-writes.ts
- src/app/settings/config-subpages.ts
- src/app/settings/connection-status.ts
- src/app/settings/constants.ts
- src/app/settings/delegation/plugin-actions.ts
- src/app/settings/delegation/routes.ts
- src/app/settings/delegation/routing-data.ts
- src/app/settings/delegation-route-draft.ts
- src/app/settings/disconnect-connection.ts
- src/app/settings/field-copy.ts
- src/app/settings/helpers.ts
- src/app/settings/local-models-actions.ts
- src/app/settings/local-models-owner.ts
- src/app/settings/machine-version-copy.ts
- src/app/settings/moved-tabs.ts
- src/app/settings/other-subpages.ts
- src/app/settings/page-search-focus.ts
- src/app/settings/personalities.ts
- src/app/settings/plugin-install-run.ts
- src/app/settings/redesign-navigation-copy.ts
- src/app/settings/redesign-navigation.ts
- src/app/settings/settings-back.ts
- src/app/settings/settings-home-copy.ts
- src/app/settings/settings-manifest.ts
- src/app/settings/settings-owner-request.ts
- src/app/settings/settings-pages-copy.ts
- src/app/settings/settings-search.ts
- src/app/settings/ssh-agent-tools-copy.ts
- src/app/settings/ssh-host-selection.ts
- src/app/settings/stale-aux-dismissal.ts
- src/app/settings/subpages.ts
- src/app/settings/system/status-items-context.ts
- src/app/settings/types.ts
- src/app/settings/usage/aggregate.ts
- src/app/settings/usage/load.ts
- src/app/settings/use-deep-link-highlight.ts
- src/app/settings/use-plugin-probe.ts
- src/app/settings/use-setting-deep-link.ts
- src/app/settings/use-settings-search.ts
- src/app/settings/voice-kinds-copy.ts

## Chat modules

- composer/ (163)
- hooks/ (5)
- items/ (5)
- overlay/ (6)
- right-rail/ (32)
- sidebar/ (121)

## right-sidebar (46 non-test files)

- src/app/right-sidebar/file-actions.tsx
- src/app/right-sidebar/files/remote-picker.tsx
- src/app/right-sidebar/files/tree.tsx
- src/app/right-sidebar/index.tsx
- src/app/right-sidebar/review/churn-bar.tsx
- src/app/right-sidebar/review/file-tree.tsx
- src/app/right-sidebar/review/index.tsx
- src/app/right-sidebar/review/scope-row.tsx
- src/app/right-sidebar/review/ship-bar.tsx
- src/app/right-sidebar/terminal/chrome.tsx
- src/app/right-sidebar/terminal/instance.tsx
- src/app/right-sidebar/terminal/persistent.tsx
- src/app/right-sidebar/terminal/rail-new-terminal.tsx
- src/app/right-sidebar/terminal/rail.tsx
- src/app/right-sidebar/terminal/workspace.tsx
- src/app/right-sidebar/files/dnd-manager.ts
- src/app/right-sidebar/files/ipc.ts
- src/app/right-sidebar/files/prefs.ts
- src/app/right-sidebar/files/use-project-tree.ts
- src/app/right-sidebar/review/tree-data.ts
- src/app/right-sidebar/store.ts
- src/app/right-sidebar/terminal/active-resize.ts
- src/app/right-sidebar/terminal/agent-terminal-stream.ts
- src/app/right-sidebar/terminal/buffer.ts
- src/app/right-sidebar/terminal/clipboard.ts
- src/app/right-sidebar/terminal/cwd-tracking.ts
- src/app/right-sidebar/terminal/links.ts
- src/app/right-sidebar/terminal/pty-output.ts
- src/app/right-sidebar/terminal/remote-terminal-api.ts
- src/app/right-sidebar/terminal/reveal-focus.ts
- src/app/right-sidebar/terminal/revive-history.ts
- src/app/right-sidebar/terminal/revive-snapshot.ts
- src/app/right-sidebar/terminal/run-in-terminal.ts
- src/app/right-sidebar/terminal/selection.ts
- src/app/right-sidebar/terminal/snapshot-persister.ts
- src/app/right-sidebar/terminal/terminal-api-stage.ts
- src/app/right-sidebar/terminal/terminal-context-menu.ts
- src/app/right-sidebar/terminal/terminal-drop.ts
- src/app/right-sidebar/terminal/terminal-font.ts
- src/app/right-sidebar/terminal/terminal-gateway.ts
- src/app/right-sidebar/terminal/terminal-input-bindings.ts
- src/app/right-sidebar/terminal/terminal-session-attempt.ts
- src/app/right-sidebar/terminal/terminals.ts
- src/app/right-sidebar/terminal/use-agent-terminal.ts
- src/app/right-sidebar/terminal/use-terminal-font.ts
- src/app/right-sidebar/terminal/use-terminal-session.ts

## overlays (10 non-test files)

- src/app/overlays/overlay-breadcrumb-header.tsx
- src/app/overlays/overlay-chrome.tsx
- src/app/overlays/overlay-split-layout.tsx
- src/app/overlays/overlay-view.tsx
- src/app/overlays/page-frame-fallback.tsx
- src/app/overlays/page-header-skeleton.tsx
- src/app/overlays/page-sidebar.tsx
- src/app/overlays/page-toolbar.tsx
- src/app/overlays/panel.tsx
- src/app/overlays/page-frame-copy.ts

## command-palette (11 non-test files)

- src/app/command-palette/highlight-watcher.tsx
- src/app/command-palette/index.tsx
- src/app/command-palette/marketplace-theme-page.tsx
- src/app/command-palette/pet-palette-page.tsx
- src/app/command-palette/status-row.tsx
- src/app/command-palette/agent-settings-items.ts
- src/app/command-palette/contrib.ts
- src/app/command-palette/interface-mode-rows.ts
- src/app/command-palette/old-name-rows.ts
- src/app/command-palette/settings-destinations.ts
- src/app/command-palette/use-update-row-label.ts

## shell (48 non-test files)

- src/app/shell/approval-mode-menu.tsx
- src/app/shell/butterbar.tsx
- src/app/shell/compact-nav.tsx
- src/app/shell/context-usage-panel.tsx
- src/app/shell/gateway-menu-panel.tsx
- src/app/shell/hooks/use-statusbar-items.tsx
- src/app/shell/local-setup-menu-row.tsx
- src/app/shell/model-catalog-menu.tsx
- src/app/shell/model-edit-submenu.tsx
- src/app/shell/model-menu-panel.tsx
- src/app/shell/model-menu-row-decorations.tsx
- src/app/shell/model-picker/benchmark-help-popover.tsx
- src/app/shell/model-picker/filter-controls.tsx
- src/app/shell/model-picker/model-catalog-footer.tsx
- src/app/shell/model-picker/portal-layer.tsx
- src/app/shell/panel-reveal.tsx
- src/app/shell/portal-session-tab.tsx
- src/app/shell/prompt-cache-statusbar.tsx
- src/app/shell/reasoning-menu-panel.tsx
- src/app/shell/shell-sheet-view.tsx
- src/app/shell/sidebar-label.tsx
- src/app/shell/statusbar-controls.tsx
- src/app/shell/system-resources-statusbar.tsx
- src/app/shell/terms-butterbar.tsx
- src/app/shell/titlebar-controls.tsx
- src/app/shell/titlebar-icon.tsx
- src/app/shell/window-controls.tsx
- src/app/shell/workspace-statusbar-item.tsx
- src/app/shell/approval-owner.ts
- src/app/shell/band-tools.ts
- src/app/shell/group-setter.ts
- src/app/shell/history-position.ts
- src/app/shell/hooks/use-change-workspace.ts
- src/app/shell/hooks/use-compact-conversation.ts
- src/app/shell/hooks/use-context-breakdown.ts
- src/app/shell/hooks/use-focused-session-row.ts
- src/app/shell/hooks/use-overlay-routing.ts
- src/app/shell/hooks/use-status-snapshot.ts
- src/app/shell/hooks/use-window-controls-overlay-width.ts
- src/app/shell/model-picker/copy.ts
- src/app/shell/model-picker/filter-state.ts
- src/app/shell/model-picker/telemetry.ts
- src/app/shell/model-picker/use-model-picker-filters.ts
- src/app/shell/session-history.ts
- src/app/shell/shell-sheet.ts
- src/app/shell/titlebar.ts
- src/app/shell/use-model-menu-controller.ts
- src/app/shell/use-touch-titlebar.ts

## hooks (10 non-test files)

- src/app/hooks/use-config-record.ts
- src/app/hooks/use-debounced.ts
- src/app/hooks/use-host-support.ts
- src/app/hooks/use-keybinds.ts
- src/app/hooks/use-on-profile-switch.ts
- src/app/hooks/use-presence-route.ts
- src/app/hooks/use-profile-switch-latch.ts
- src/app/hooks/use-refresh-hotkey.ts
- src/app/hooks/use-route-enum-param.ts
- src/app/hooks/use-route-overlay-active.ts

## contrib (43 non-test files)

- src/app/contrib/context.tsx
- src/app/contrib/controller.tsx
- src/app/contrib/developer-rail.tsx
- src/app/contrib/frozen-location.tsx
- src/app/contrib/main-window-overlays.tsx
- src/app/contrib/mcp-install-deeplink-dialog.tsx
- src/app/contrib/panes.tsx
- src/app/contrib/plugin-preview-consent-dialog.tsx
- src/app/contrib/route-cover.tsx
- src/app/contrib/shell-frame.tsx
- src/app/contrib/simplified-navigation-surface.tsx
- src/app/contrib/surfaces.tsx
- src/app/contrib/terminal-host.tsx
- src/app/contrib/wiring.tsx
- src/app/contrib/workspace-frame.tsx
- src/app/contrib/workspace-page-header.tsx
- src/app/contrib/archive-session-actions.ts
- src/app/contrib/bots-pane-shell.ts
- src/app/contrib/close-files-pane.ts
- src/app/contrib/dev/credits-notice-demo.ts
- src/app/contrib/hooks/desktop-onboarding-metrics.ts
- src/app/contrib/hooks/remembered-session.ts
- src/app/contrib/hooks/use-background-sync.ts
- src/app/contrib/hooks/use-desktop-integrations.ts
- src/app/contrib/hooks/use-desktop-metrics.ts
- src/app/contrib/hooks/use-first-run-onboarding.ts
- src/app/contrib/hooks/use-live-work-roster.ts
- src/app/contrib/hooks/use-new-project-session-request.ts
- src/app/contrib/hooks/use-pet-bridge.ts
- src/app/contrib/hooks/use-preview-signins-boot.ts
- src/app/contrib/hooks/use-quick-entry-bridge.ts
- src/app/contrib/hooks/use-remembered-navigation.ts
- src/app/contrib/hooks/use-scoped-sessions-change-sync.ts
- src/app/contrib/hooks/use-session-tile-delegate.ts
- src/app/contrib/index.ts
- src/app/contrib/layout-presets.ts
- src/app/contrib/layout-sides.ts
- src/app/contrib/session-rpc-dispatcher.ts
- src/app/contrib/status-requester.ts
- src/app/contrib/types.ts
- src/app/contrib/wake-routing.ts
- src/app/contrib/wiring-effects.ts
- src/app/contrib/wiring-routing.ts

## Capabilities subpages

- catalog/ (37)
- connectors/ (61)
- mcp/ (7)
- plugins/ (10)
- skills/ (6)
- toolsets/ (5)
- ui/ (4)

## Keybind actions (24)

- composer.cancel
- composer.dictate
- composer.focus
- composer.help
- composer.history
- composer.mention
- composer.newline
- composer.queue
- composer.send
- composer.slash
- composer.steer
- composer.voice
- nav.agents
- nav.artifacts
- nav.capabilities
- nav.cron
- nav.messaging
- nav.profiles
- nav.settings
- profile.create
- profile.default
- profile.next
- profile.prev
- session.archive

## Gateway REST routes (365)

```
DELETE /api/credentials/pool/{provider}/{index}
DELETE /api/cron/jobs/{job_id}
DELETE /api/dashboard/agent-plugins/{name:path}
DELETE /api/env
DELETE /api/files
DELETE /api/gateway-connections/{connection_id}
DELETE /api/gateway-connections/{connection_id}/oauth
DELETE /api/gateway-connections/{connection_id}/ssh
DELETE /api/learning/node
DELETE /api/local-models/models/{model_id}
DELETE /api/mcp/oauth/flows/{flow_id}
DELETE /api/mcp/servers/{name}
DELETE /api/messaging/relay/{platform}/accounts/{platform_user_id}
DELETE /api/messaging/telegram/onboarding/{pairing_id}
DELETE /api/messaging/whatsapp/onboarding/{pairing_id}
DELETE /api/ops/hooks
DELETE /api/profiles/{name}
DELETE /api/providers/custom-endpoints/{endpoint_id}
DELETE /api/providers/oauth/sessions/{session_id}
DELETE /api/providers/oauth/{provider_id}
DELETE /api/providers/oauth/{provider_id}/accounts/{entry_id}
DELETE /api/sessions/empty
DELETE /api/sessions/{session_id}
DELETE /api/webhooks/{name}
GET    /api/actions/{name}/status
GET    /api/analytics/models
GET    /api/analytics/usage
GET    /api/audio/elevenlabs/voices
GET    /api/audio/voice-config
GET    /api/audio/voice-live/gemini/models
GET    /api/audio/voice-live/status
GET    /api/chat/workspaces
GET    /api/cloud/agents
GET    /api/cloud/machines
GET    /api/config
GET    /api/config/defaults
GET    /api/config/issues
GET    /api/config/raw
GET    /api/config/schema
GET    /api/credentials/pool
GET    /api/cron/blueprints
GET    /api/cron/delivery-targets
GET    /api/cron/jobs
GET    /api/cron/jobs/paused/{draft_id}
GET    /api/cron/jobs/{job_id}
GET    /api/cron/jobs/{job_id}/runs
GET    /api/curator
GET    /api/dashboard/font
GET    /api/dashboard/plugins
GET    /api/dashboard/plugins/auto-update
GET    /api/dashboard/plugins/catalog
GET    /api/dashboard/plugins/hub
GET    /api/dashboard/plugins/rescan
GET    /api/dashboard/themes
GET    /api/delegation/routing
GET    /api/desktop-plugins/list
GET    /api/desktop-plugins/read
GET    /api/desktop-plugins/root
GET    /api/egress/status
GET    /api/env
GET    /api/files
GET    /api/files/download
GET    /api/files/read
GET    /api/files/stream
GET    /api/fs/default-cwd
GET    /api/fs/download
GET    /api/fs/export-report/preflight
GET    /api/fs/git-root
GET    /api/fs/list
GET    /api/fs/read-data-url
GET    /api/fs/read-text
GET    /api/fs/stat
GET    /api/gateway-connections
GET    /api/gateway-connections/{connection_id}/oauth
GET    /api/gateway-connections/{connection_id}/ssh
GET    /api/gateway/migrate/backends/plan
GET    /api/gateway/migrate/backends/status
GET    /api/gateway/migrate/plan
GET    /api/git/base-branches
GET    /api/git/branches
GET    /api/git/file-diff
GET    /api/git/gh-auth
GET    /api/git/github-pr
GET    /api/git/review/commit-context
GET    /api/git/review/diff
GET    /api/git/review/list
GET    /api/git/review/rev-parse
GET    /api/git/review/ship-info
GET    /api/git/status
GET    /api/git/worktrees
GET    /api/health
GET    /api/health/idle
GET    /api/hermes/update/active-work
GET    /api/hermes/update/check
GET    /api/hermes/update/receipt
GET    /api/host/identity
GET    /api/learning/graph
GET    /api/learning/node
GET    /api/linear/issue
GET    /api/local-models/catalog
GET    /api/local-models/hardware
GET    /api/local-models/jobs
GET    /api/local-models/jobs/{job_id}
GET    /api/local-models/search
GET    /api/local-models/search/files
GET    /api/local-models/status
GET    /api/logs
GET    /api/mcp/catalog
GET    /api/mcp/oauth/callback/{server_name:path}
GET    /api/mcp/oauth/flows/{flow_id}
GET    /api/mcp/servers
GET    /api/media
GET    /api/media/proxy
GET    /api/memory
GET    /api/memory/providers/{name}/config
GET    /api/messaging/platforms
GET    /api/messaging/platforms/signature
GET    /api/messaging/relay
GET    /api/messaging/relay/link/{code}
GET    /api/messaging/telegram/onboarding/{pairing_id}
GET    /api/messaging/whatsapp/onboarding/{pairing_id}
GET    /api/model/auxiliary
GET    /api/model/info
GET    /api/model/moa
GET    /api/model/options
GET    /api/model/recommended-default
GET    /api/ops/backup/chunk
GET    /api/ops/backup/download
GET    /api/ops/checkpoints
GET    /api/ops/hooks
GET    /api/ops/transfer/profiles
GET    /api/ops/transfer/profiles/status
GET    /api/pairing
GET    /api/portal
GET    /api/profiles
GET    /api/profiles/active
GET    /api/profiles/projects/tree
GET    /api/profiles/sessions
GET    /api/profiles/sessions/sidebar
GET    /api/profiles/{name}/desktop-overlay
GET    /api/profiles/{name}/setup-command
GET    /api/profiles/{name}/soul
GET    /api/providers/custom-endpoints
GET    /api/providers/oauth
GET    /api/providers/oauth/nous/handoff
GET    /api/providers/oauth/{provider_id}/accounts
GET    /api/providers/oauth/{provider_id}/poll/{session_id}
GET    /api/sessions
GET    /api/sessions/empty/count
GET    /api/sessions/search
GET    /api/sessions/stats
GET    /api/sessions/{session_id}
GET    /api/sessions/{session_id}/export
GET    /api/sessions/{session_id}/latest-descendant
GET    /api/sessions/{session_id}/messages
GET    /api/sessions/{session_id}/messages/around
GET    /api/sessions/{session_id}/messages/{message_id}
GET    /api/sessions/{session_id}/mutation-snapshot
GET    /api/sessions/{session_id}/timeline
GET    /api/shared-metrics/consent
GET    /api/skills
GET    /api/skills/content
GET    /api/skills/hub/official
GET    /api/skills/hub/preview
GET    /api/skills/hub/scan
GET    /api/skills/hub/search
GET    /api/skills/hub/sources
GET    /api/skills/hub/updates
GET    /api/ssh/ownership
GET    /api/status
GET    /api/system/stats
GET    /api/tools/computer-use/status
GET    /api/tools/terminal/backends
GET    /api/tools/toolsets
GET    /api/tools/toolsets/{name}/config
GET    /api/tools/toolsets/{name}/models
GET    /api/ui-preferences
GET    /api/webapp-access/status
GET    /api/webhooks
GET    /dashboard-plugins/@{profile}/{plugin_name}/{file_path:path}
GET    /dashboard-plugins/{plugin_name}/{file_path:path}
GET    /webapp/launch
GET    /webapp/window
PATCH  /api/profiles/{name}
PATCH  /api/sessions/{session_id}
PATCH  /api/ui-preferences
POST   /api/audio/speak
POST   /api/audio/stt-lease
POST   /api/audio/transcribe
POST   /api/audio/tts-lease
POST   /api/audio/voice-live/release
POST   /api/audio/voice-live/session
POST   /api/chat/file-upload
POST   /api/chat/image-upload
POST   /api/chat/media-upload
POST   /api/cloud/agents/{agent_id}/connect
POST   /api/cloud/agents/{agent_id}/start
POST   /api/cloud/agents/{agent_id}/token
POST   /api/cloud/machines/refresh
POST   /api/credentials/pool
POST   /api/cron/blueprints/instantiate
POST   /api/cron/fire
POST   /api/cron/jobs
POST   /api/cron/jobs/paused/{draft_id}
POST   /api/cron/jobs/{job_id}/cancel
POST   /api/cron/jobs/{job_id}/pause
POST   /api/cron/jobs/{job_id}/resume
POST   /api/cron/jobs/{job_id}/trigger
POST   /api/curator/run
POST   /api/dashboard/agent-plugins/activate
POST   /api/dashboard/agent-plugins/install
POST   /api/dashboard/agent-plugins/update-all
POST   /api/dashboard/agent-plugins/{name:path}/disable
POST   /api/dashboard/agent-plugins/{name:path}/enable
POST   /api/dashboard/agent-plugins/{name:path}/update
POST   /api/dashboard/plugins/{name:path}/visibility
POST   /api/desktop-plugins/adopt
POST   /api/desktop-plugins/reconcile
POST   /api/env/reveal
POST   /api/files/mkdir
POST   /api/files/ticket
POST   /api/files/upload
POST   /api/files/upload-stream
POST   /api/fs/export-report
POST   /api/fs/rename
POST   /api/fs/write-text
POST   /api/gateway-connections
POST   /api/gateway-connections/last-used
POST   /api/gateway-connections/launch-mode
POST   /api/gateway-connections/{connection_id}/oauth/complete
POST   /api/gateway-connections/{connection_id}/oauth/start
POST   /api/gateway-connections/{connection_id}/primary
POST   /api/gateway-connections/{connection_id}/ssh
POST   /api/gateway-connections/{connection_id}/test
POST   /api/gateway/drain
POST   /api/gateway/migrate
POST   /api/gateway/migrate/backends/apply
POST   /api/gateway/migrate/backends/restore
POST   /api/gateway/restart
POST   /api/gateway/start
POST   /api/gateway/stop
POST   /api/git/branch/switch
POST   /api/git/review/commit
POST   /api/git/review/create-pr
POST   /api/git/review/pr-list
POST   /api/git/review/push
POST   /api/git/review/revert
POST   /api/git/review/stage
POST   /api/git/review/unstage
POST   /api/git/worktree/add
POST   /api/git/worktree/remove
POST   /api/health/retirement
POST   /api/hermes/update
POST   /api/hermes/update/cancel
POST   /api/hermes/update/channel
POST   /api/local-models/activate
POST   /api/local-models/download
POST   /api/local-models/download-browsed
POST   /api/local-models/download/pause
POST   /api/local-models/download/resume
POST   /api/local-models/eject
POST   /api/local-models/quickstart
POST   /api/local-models/runtime/install
POST   /api/local-models/server
POST   /api/local-models/sideload
POST   /api/mcp/catalog/install
POST   /api/mcp/servers
POST   /api/mcp/servers/{name:path}/auth
POST   /api/mcp/servers/{name}/test
POST   /api/memory/providers/{name}/setup
POST   /api/memory/reset
POST   /api/messaging/catalog/{name}/install
POST   /api/messaging/platforms/{platform_id}/test
POST   /api/messaging/relay/{platform}/link
POST   /api/messaging/telegram/onboarding/start
POST   /api/messaging/telegram/onboarding/{pairing_id}/apply
POST   /api/messaging/whatsapp/onboarding/start
POST   /api/messaging/whatsapp/onboarding/{pairing_id}/apply
POST   /api/model/set
POST   /api/ops/backup
POST   /api/ops/checkpoints/prune
POST   /api/ops/config-migrate
POST   /api/ops/debug-share
POST   /api/ops/doctor
POST   /api/ops/dump
POST   /api/ops/hooks
POST   /api/ops/import
POST   /api/ops/import-upload
POST   /api/ops/prompt-size
POST   /api/ops/security-audit
POST   /api/ops/transfer/chunk
POST   /api/ops/transfer/pack
POST   /api/ops/transfer/pack/discard
POST   /api/ops/transfer/profiles
POST   /api/ops/transfer/profiles/undo
POST   /api/ops/transfer/restore
POST   /api/pairing/approve
POST   /api/pairing/clear-pending
POST   /api/pairing/revoke
POST   /api/profiles
POST   /api/profiles/active
POST   /api/profiles/import
POST   /api/profiles/sessions/pull-requests
POST   /api/profiles/{name}/describe-auto
POST   /api/profiles/{name}/export
POST   /api/profiles/{name}/export/download
POST   /api/profiles/{name}/open-terminal
POST   /api/providers/custom-endpoints
POST   /api/providers/custom-endpoints/validate
POST   /api/providers/custom-endpoints/{endpoint_id}/activate
POST   /api/providers/oauth/{provider_id}/start
POST   /api/providers/oauth/{provider_id}/submit
POST   /api/providers/validate
POST   /api/sessions/bulk-delete
POST   /api/sessions/import
POST   /api/sessions/owner-backfill
POST   /api/sessions/prune
POST   /api/skills
POST   /api/skills/hub/install
POST   /api/skills/hub/uninstall
POST   /api/skills/hub/update
POST   /api/tools/computer-use/permissions/grant
POST   /api/tools/toolsets/{name}/post-setup
POST   /api/webapp-access/restart
POST   /api/webapp-access/start
POST   /api/webapp-access/stop
POST   /api/webapp/experiments/evaluate
POST   /api/webapp/socket-ticket
POST   /api/webapp/window-ticket
POST   /api/webhooks
POST   /api/webhooks/enable
POST   /webapp/window-session
PUT    /api/config
PUT    /api/config/raw
PUT    /api/cron/jobs/{job_id}
PUT    /api/curator/paused
PUT    /api/dashboard/font
PUT    /api/dashboard/plugin-providers
PUT    /api/dashboard/plugins/auto-update
PUT    /api/dashboard/theme
PUT    /api/delegation/backend
PUT    /api/delegation/backends/model_map
PUT    /api/delegation/backends/profile_routes
PUT    /api/env
PUT    /api/learning/node
PUT    /api/mcp/servers
PUT    /api/mcp/servers/{name}/enabled
PUT    /api/mcp/servers/{name}/tools
PUT    /api/memory/provider
PUT    /api/memory/providers/{name}/config
PUT    /api/messaging/platforms/{platform_id}
PUT    /api/model/moa
PUT    /api/profiles/{name}/description
PUT    /api/profiles/{name}/model
PUT    /api/profiles/{name}/soul
PUT    /api/shared-metrics/consent
PUT    /api/skills/content
PUT    /api/skills/lock
PUT    /api/skills/toggle
PUT    /api/tools/terminal/backend
PUT    /api/tools/toolsets/{name}
PUT    /api/tools/toolsets/{name}/env
PUT    /api/tools/toolsets/{name}/model
PUT    /api/tools/toolsets/{name}/provider
PUT    /api/webhooks/{name}/enabled
```

## Gateway event methods (27)

- agent.print
- approval.request
- clarify
- clarify.request
- connection.request
- connection.update
- message.delta
- message.interim
- notification.clear
- notification.show
- provider.auth.changed
- reaction
- reasoning.available
- reasoning.delta
- review.summary
- secret
- session.control.update
- sudo
- thinking.delta
- todo.updated
- tool.complete
- tool.generating
- tool.progress
- tool.start
- vault.code
- vault.save_login
- vault.unlock_prompt

## Native source (measured)

| file | lines |
|---|---:|
| appearance_prefs.h | 162 |
| artifacts.cc | 411 |
| artifacts.h | 70 |
| audio_data_url.cc | 111 |
| audio_data_url.h | 29 |
| background_task.cc | 30 |
| background_task.h | 57 |
| browser_automation.cc | 1210 |
| browser_automation.h | 229 |
| cache_store.cc | 645 |
| cache_store.h | 80 |
| chat_view.cc | 4236 |
| chat_view.h | 162 |
| click_target.h | 25 |
| client_identity.cc | 45 |
| client_identity.h | 33 |
| command_palette.cc | 324 |
| command_palette.h | 67 |
| composer.cc | 2040 |
| composer.h | 258 |
| composer_history.h | 122 |
| detached_chat.cc | 113 |
| detached_chat.h | 48 |
| digest.h | 43 |
| fallback_models.cc | 60 |
| fallback_models.h | 20 |
| flow_layout.h | 149 |
| gateway_endpoint.cc | 222 |
| gateway_endpoint.h | 60 |
| gateway_events.cc | 371 |
| gateway_events.h | 59 |
| gateway_http.cc | 1032 |
| gateway_http.h | 219 |
| gateway_protocol.cc | 471 |
| gateway_protocol.h | 159 |
| gateway_replay.cc | 65 |
| gateway_replay.h | 43 |
| gateway_socket.cc | 524 |
| gateway_socket.h | 138 |
| input_cache.cc | 537 |
| input_cache.h | 38 |
| interrupt_relay.cc | 283 |
| interrupt_relay.h | 108 |
| kanban_model.cc | 797 |
| kanban_model.h | 243 |
| kanban_view.cc | 4024 |
| kanban_view.h | 177 |
| main.cc | 583 |
| main_window.cc | 6660 |
| main_window.h | 415 |
| markdown.cc | 694 |
| markdown.h | 24 |
| markdown_preview_style.h | 90 |
| message_history.cc | 523 |
| message_history.h | 87 |
| model.h | 506 |
| model_visibility.cc | 53 |
| model_visibility.h | 25 |
| native_prefs.cc | 41 |
| native_prefs.h | 21 |
| notification_nav.cc | 102 |
| notification_nav.h | 67 |
| notification_prefs.cc | 148 |
| notification_prefs.h | 73 |
| notification_service.cc | 111 |
| notification_service.h | 53 |
| notification_text.h | 36 |
| pages_view.cc | 317 |
| pages_view.h | 185 |
| paint_utils.cc | 73 |
| paint_utils.h | 37 |
| pending_prompt_tracker.h | 173 |
| pet_overlay.cc | 287 |
| pet_overlay.h | 83 |
| pet_sprite.cc | 209 |
| pet_sprite.h | 51 |
| preferences_dialog.cc | 190 |
| preferences_dialog.h | 52 |
| profile_selection.cc | 19 |
| profile_selection.h | 18 |
| profile_worker.cc | 6380 |
| profile_worker.h | 536 |
| project_appearance.cc | 253 |
| project_appearance.h | 55 |
| project_dialog.cc | 233 |
| project_dialog.h | 62 |
| projects.cc | 689 |
| projects.h | 201 |
| prompt_history_dialog.cc | 776 |
| prompt_history_dialog.h | 127 |
| prompt_operation_queue.h | 129 |
| prompt_submit.cc | 121 |
| prompt_submit.h | 70 |
| qr_code.cc | 45 |
| qr_code.h | 19 |
| quick_entry.cc | 104 |
| quick_entry.h | 46 |
| request_bar.cc | 837 |
| request_bar.h | 95 |
| right_rail.cc | 4476 |
| right_rail.h | 359 |
| search_completion.h | 49 |
| session_search_bar.cc | 277 |
| session_search_bar.h | 73 |
| session_transfer.cc | 47 |
| session_transfer.h | 21 |
| session_usage.cc | 104 |
| session_usage.h | 20 |
| settings_pages.cc | 8936 |
| settings_pages.h | 240 |
| settings_view.cc | 2583 |
| settings_view.h | 148 |
| sidebar.cc | 1804 |
| sidebar.h | 204 |
| slash_commands.cc | 193 |
| slash_commands.h | 69 |
| stall_monitor.cc | 167 |
| stall_monitor.h | 57 |
| status_bar.cc | 210 |
| status_bar.h | 78 |
| subagents.cc | 435 |
| subagents.h | 74 |
| supervisor.cc | 2117 |
| supervisor.h | 318 |
| terminal_widget.cc | 2233 |
| terminal_widget.h | 297 |
| theme.cc | 201 |
| theme.h | 93 |
| theme_presets.cc | 208 |
| theme_presets.h | 31 |
| title_bar.cc | 265 |
| title_bar.h | 64 |
| todo_state.cc | 119 |
| todo_state.h | 33 |
| turn_outcome.h | 245 |
| widget_theme.cc | 162 |
| widget_theme.h | 23 |
