const state = {
  snapshot: null,
  connection: null,
  settings: null,
  audio: null,
  self: null,
  lastError: ""
};

const ui = {
  authTab: "join",
  currentView: "",
  selectedTextChannelId: null,
  localError: "",
  renderCache: {},
  setupModal: {
    open: false,
    justOpened: false
  },
  settingsModal: {
    open: false,
    justOpened: false
  },
  pushToTalkCapture: {
    active: false,
    suppressContextMenu: false
  },
  memberMenu: {
    open: false,
    sessionId: 0,
    x: 0,
    y: 0
  },
  channelMenu: {
    open: false,
    channelId: 0,
    x: 0,
    y: 0
  },
  channelPermissionsModal: {
    open: false,
    justOpened: false,
    channelId: 0,
    permissions: []
  },
  sections: {
    textExpanded: true,
    voiceExpanded: true
  },
  drafts: {
    hostServerName: "",
    hostPort: "",
    hostPassword: "",
    hostProfileMode: "",
    hostProfileId: "",
    joinHost: "",
    joinPort: "",
    joinPassword: "",
    nicknamePrompt: "",
    theme: "discord",
    pushToTalkEnabled: false,
    pushToTalkKey: "KeyV",
    createVoiceChannel: "",
    createTextChannel: "",
    message: "",
    inputDeviceId: "",
    outputDeviceId: "",
    serverName: "",
    serverPassword: ""
  }
};

let settingsAutosaveTimer = null;
let liveAudioPollTimer = null;
let liveAudioPollInFlight = false;

const $ = (id) => document.getElementById(id);

function escapeHtml(value) {
  return String(value ?? "")
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll("\"", "&quot;")
    .replaceAll("'", "&#39;");
}

function initials(value) {
  const letters = String(value ?? "")
    .split(/\s+/)
    .filter(Boolean)
    .slice(0, 2)
    .map((part) => part[0]?.toUpperCase() ?? "")
    .join("");
  return letters || "VC";
}

function pluralize(count, singular, plural = `${singular}s`) {
  return `${count} ${count === 1 ? singular : plural}`;
}

const ICONS = {
  mic: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="M12 3a3 3 0 0 1 3 3v6a3 3 0 1 1-6 0V6a3 3 0 0 1 3-3Z"/>
      <path d="M19 10a7 7 0 0 1-14 0"/>
      <path d="M12 17v4"/>
      <path d="M8 21h8"/>
    </svg>
  `,
  micOff: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="m4 4 16 16"/>
      <path d="M9.2 9.2V12a2.8 2.8 0 0 0 4.78 1.98"/>
      <path d="M15 9V6a3 3 0 0 0-5.12-2.12"/>
      <path d="M19 10a7 7 0 0 1-11.39 5.45"/>
      <path d="M5 10a7 7 0 0 0 11.18 5.63"/>
      <path d="M12 17v4"/>
      <path d="M8 21h8"/>
    </svg>
  `,
  headset: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="M4 12a8 8 0 1 1 16 0"/>
      <rect x="3" y="11" width="4" height="8" rx="2"/>
      <rect x="17" y="11" width="4" height="8" rx="2"/>
      <path d="M7 18a5 5 0 0 0 5 3"/>
    </svg>
  `,
  headsetOff: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="m4 4 16 16"/>
      <path d="M4 12a8 8 0 0 1 12.9-6.25"/>
      <path d="M3 13v4a2 2 0 0 0 2 2h1"/>
      <path d="M18 18h1a2 2 0 0 0 2-2v-4"/>
      <path d="M17 11v6"/>
      <path d="M7 13v5"/>
    </svg>
  `,
  settings: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="M12 3.75 14 5l2.4-.5 1.1 2.2 2.1 1-.3 2.45L20.5 12l-1.2 1.85.3 2.45-2.1 1-1.1 2.2L14 19l-2 1.25L10 19l-2.4.5-1.1-2.2-2.1-1 .3-2.45L3.5 12l1.2-1.85-.3-2.45 2.1-1L7.6 4.5 10 5l2-1.25Z"/>
      <circle cx="12" cy="12" r="3.1"/>
    </svg>
  `,
  disconnect: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="M10 17H5a2 2 0 0 1-2-2V9a2 2 0 0 1 2-2h5"/>
      <path d="M14 7h5a2 2 0 0 1 2 2v6a2 2 0 0 1-2 2h-5"/>
      <path d="m9 12 6-4v8l-6-4Z"/>
    </svg>
  `,
  chevronDown: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">
      <path d="m6 9 6 6 6-6"/>
    </svg>
  `,
  chevronRight: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">
      <path d="m9 6 6 6-6 6"/>
    </svg>
  `,
  copy: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <rect x="9" y="9" width="11" height="11" rx="2"/>
      <path d="M5 15V6a2 2 0 0 1 2-2h9"/>
    </svg>
  `,
  reply: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="m9 17-5-5 5-5"/>
      <path d="M20 18a8 8 0 0 0-8-8H4"/>
    </svg>
  `,
  users: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="M16 21v-2a4 4 0 0 0-4-4H7a4 4 0 0 0-4 4v2"/>
      <circle cx="9.5" cy="7" r="3.5"/>
      <path d="M22 21v-2a4 4 0 0 0-3-3.87"/>
      <path d="M16 3.13a3.5 3.5 0 0 1 0 6.74"/>
    </svg>
  `,
  voiceActivity: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="M4 14v-4"/>
      <path d="M8 17V7"/>
      <path d="M12 20V4"/>
      <path d="M16 17V7"/>
      <path d="M20 14v-4"/>
    </svg>
  `,
  signal: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="M5 19h2"/>
      <path d="M9 15h2"/>
      <path d="M13 11h2"/>
      <path d="M17 7h2"/>
    </svg>
  `,
  close: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="m18 6-12 12"/>
      <path d="m6 6 12 12"/>
    </svg>
  `,
  refresh: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="M21 12a9 9 0 1 1-2.64-6.36"/>
      <path d="M21 3v6h-6"/>
    </svg>
  `,
  micDevice: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="M12 2a3 3 0 0 1 3 3v7a3 3 0 1 1-6 0V5a3 3 0 0 1 3-3Z"/>
      <path d="M19 10a7 7 0 0 1-14 0"/>
      <path d="M12 19v3"/>
    </svg>
  `,
  speaker: `
    <svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round">
      <path d="M5 9v6h4l5 4V5L9 9H5Z"/>
      <path d="M18 9a4 4 0 0 1 0 6"/>
      <path d="M20.5 6.5a7.5 7.5 0 0 1 0 11"/>
    </svg>
  `
};

const THEMES = [
  { id: "light", label: "Light" },
  { id: "discord", label: "Discord" },
  { id: "harbor", label: "Harbor" }
];

function isValidTheme(theme) {
  return THEMES.some((entry) => entry.id === theme);
}

const PUSH_TO_TALK_KEY_LABELS = {
  Space: "Space",
  Enter: "Enter",
  Tab: "Tab",
  Backspace: "Backspace",
  Insert: "Insert",
  Delete: "Delete",
  Home: "Home",
  End: "End",
  PageUp: "Page Up",
  PageDown: "Page Down",
  ArrowUp: "Up Arrow",
  ArrowDown: "Down Arrow",
  ArrowLeft: "Left Arrow",
  ArrowRight: "Right Arrow",
  Minus: "-",
  Equal: "=",
  BracketLeft: "[",
  BracketRight: "]",
  Backslash: "\\",
  Semicolon: ";",
  Quote: "'",
  Comma: ",",
  Period: ".",
  Slash: "/",
  Backquote: "`",
  CapsLock: "Caps Lock",
  NumLock: "Num Lock",
  ScrollLock: "Scroll Lock",
  PrintScreen: "Print Screen",
  Pause: "Pause",
  ContextMenu: "Menu",
  Shift: "Shift",
  Control: "Ctrl",
  Alt: "Alt",
  Meta: "Win",
  NumpadAdd: "Num +",
  NumpadSubtract: "Num -",
  NumpadMultiply: "Num *",
  NumpadDivide: "Num /",
  NumpadDecimal: "Num .",
  MouseLeft: "Left Mouse",
  MouseRight: "Right Mouse",
  MouseMiddle: "Middle Mouse",
  Mouse4: "Mouse 4",
  Mouse5: "Mouse 5"
};

const LEGACY_PUSH_TO_TALK_KEYS = {
  ShiftLeft: "Shift",
  ShiftRight: "Shift",
  ControlLeft: "Control",
  ControlRight: "Control",
  AltLeft: "Alt",
  AltRight: "Alt",
  MetaLeft: "Meta",
  MetaRight: "Meta",
  NumpadEnter: "Enter"
};

function canonicalizePushToTalkKey(key) {
  const raw = String(key ?? "");
  if (!raw) {
    return "";
  }
  if (LEGACY_PUSH_TO_TALK_KEYS[raw]) {
    return LEGACY_PUSH_TO_TALK_KEYS[raw];
  }
  if (PUSH_TO_TALK_KEY_LABELS[raw]) {
    return raw;
  }
  if (/^Key[a-z]$/.test(raw)) {
    return `Key${raw.slice(3).toUpperCase()}`;
  }
  if (/^Key[A-Z]$/.test(raw) || /^Digit[0-9]$/.test(raw) || /^Numpad[0-9]$/.test(raw) || /^F([1-9]|1[0-9]|2[0-4])$/.test(raw)) {
    return raw;
  }
  return "";
}

const CHANNEL_PERMISSION_ROLES = [
  { id: "host", label: "Host", locked: true },
  { id: "moderator", label: "Moderator", locked: false },
  { id: "member", label: "Member", locked: false },
  { id: "guest", label: "Guest", locked: false }
];

function icon(name) {
  return ICONS[name] || "";
}

function encodeData(value) {
  return encodeURIComponent(String(value ?? ""));
}

function decodeData(value) {
  try {
    return decodeURIComponent(String(value ?? ""));
  } catch {
    return String(value ?? "");
  }
}

async function copyText(value) {
  if (navigator.clipboard?.writeText) {
    await navigator.clipboard.writeText(value);
    return;
  }

  const textarea = document.createElement("textarea");
  textarea.value = value;
  textarea.setAttribute("readonly", "true");
  textarea.style.position = "fixed";
  textarea.style.opacity = "0";
  document.body.appendChild(textarea);
  textarea.select();
  document.execCommand("copy");
  textarea.remove();
}

async function invoke(name, payload = {}) {
  if (typeof window[name] !== "function") {
    throw new Error(`Bridge function ${name} is unavailable.`);
  }

  const raw = await window[name](payload);
  const parsed = !raw ? {} : typeof raw === "string" ? JSON.parse(raw) : raw;
  if (parsed && parsed.ok === false) {
    throw new Error(parsed.error || "Request failed.");
  }
  return parsed;
}

function getConnection() {
  return state.connection || { status: "idle", host: "", port: 0 };
}

function getSnapshot() {
  return state.snapshot || { channels: [], members: [], messages: [], serverName: "", selfSessionId: 0 };
}

function getSelf() {
  return state.self || {
    sessionId: 0,
    nickname: state.settings?.nickname || "Guest",
    voiceChannelId: 0,
    muted: false,
    deafened: false,
    speaking: false,
    isAdmin: false
  };
}

function getHostProfiles() {
  return state.settings?.hostProfiles || [];
}

function getSelectedHostProfile() {
  return getHostProfiles().find((profile) => profile.id === ui.drafts.hostProfileId) || null;
}

function getMemberBySessionId(sessionId) {
  return (getSnapshot().members || []).find((member) => member.sessionId === sessionId) || null;
}

function getChannelById(channelId) {
  return (getSnapshot().channels || []).find((channel) => channel.id === channelId) || null;
}

function isWorkspaceMode() {
  const connection = getConnection();
  return Boolean(connection.connected || connection.serverRunning);
}

function getTextChannels() {
  return (getSnapshot().channels || []).filter((channel) => channel.kind === "text");
}

function getVoiceChannels() {
  return (getSnapshot().channels || []).filter((channel) => channel.kind !== "text");
}

function getMessagesForChannel(channelId) {
  return [...(getSnapshot().messages || [])]
    .filter((message) => message.channelId === channelId)
    .sort((left, right) => (left.sentAtMs || 0) - (right.sentAtMs || 0));
}

function getActiveTextChannel() {
  return getTextChannels().find((channel) => channel.id === ui.selectedTextChannelId) || null;
}

function defaultChannelAccess(kind, role) {
  if (role === "host") {
    return { canRead: true, canWrite: true };
  }

  if (kind === "text" && role === "guest") {
    return { canRead: true, canWrite: false };
  }

  return { canRead: true, canWrite: true };
}

function channelAccess(channel, role = roleValue()) {
  if (!channel) {
    return { canRead: false, canWrite: false };
  }

  if (role === "host") {
    return { canRead: true, canWrite: true };
  }

  const entry = (channel.permissions || []).find((permission) => permission.role === role);
  if (entry) {
    return {
      canRead: Boolean(entry.canRead || entry.canWrite),
      canWrite: Boolean(entry.canWrite)
    };
  }

  return defaultChannelAccess(channel.kind, role);
}

function statusLabel() {
  const status = getConnection().status || "idle";
  return status.charAt(0).toUpperCase() + status.slice(1);
}

function connectionSummary() {
  const connection = getConnection();
  if (connection.connected) {
    return `${connection.host}:${connection.port}`;
  }
  if (connection.serverRunning) {
    return `Port ${connection.port}`;
  }
  if (connection.status === "connecting") {
    return `Connecting to ${connection.host}:${connection.port}`;
  }
  return "IP + port";
}

function savedTheme() {
  return isValidTheme(state.settings?.theme) ? state.settings.theme : "discord";
}

function activeTheme() {
  return ui.settingsModal.open ? (ui.drafts.theme || savedTheme()) : savedTheme();
}

function sidebarConnectionSummary() {
  const connection = getConnection();
  if (connection.serverRunning) {
    return `Port ${connection.port} on this machine`;
  }
  if (connection.connected) {
    return `${connection.host}:${connection.port}`;
  }
  return "Voice and text chat";
}

function currentError() {
  return ui.localError || state.lastError || "";
}

function pushToTalkEnabled() {
  return Boolean(ui.drafts.pushToTalkEnabled ?? state.settings?.pushToTalkEnabled);
}

function pushToTalkKey() {
  return canonicalizePushToTalkKey(ui.drafts.pushToTalkKey) || canonicalizePushToTalkKey(state.settings?.pushToTalkKey) || "KeyV";
}

function pushToTalkKeyLabel(key = pushToTalkKey()) {
  const canonical = canonicalizePushToTalkKey(key);
  if (!canonical) {
    return "V";
  }
  if (PUSH_TO_TALK_KEY_LABELS[canonical]) {
    return PUSH_TO_TALK_KEY_LABELS[canonical];
  }
  const letterMatch = canonical.match(/^Key([A-Z])$/);
  if (letterMatch) {
    return letterMatch[1];
  }
  const digitMatch = canonical.match(/^Digit([0-9])$/);
  if (digitMatch) {
    return digitMatch[1];
  }
  const functionMatch = canonical.match(/^F([1-9]|1[0-9]|2[0-4])$/);
  if (functionMatch) {
    return canonical;
  }
  const numpadMatch = canonical.match(/^Numpad([0-9])$/);
  if (numpadMatch) {
    return `Num ${numpadMatch[1]}`;
  }
  return canonical;
}

function capturePushToTalkKeyFromKeyboardEvent(event) {
  if (event.key === "Escape" || event.code === "Escape") {
    return "";
  }
  return canonicalizePushToTalkKey(event.code);
}

function capturePushToTalkKeyFromMouseEvent(event) {
  switch (event.button) {
    case 0:
      return "MouseLeft";
    case 1:
      return "MouseMiddle";
    case 2:
      return "MouseRight";
    case 3:
      return "Mouse4";
    case 4:
      return "Mouse5";
    default:
      return "";
  }
}

function startPushToTalkCapture() {
  ui.pushToTalkCapture.active = true;
  ui.pushToTalkCapture.suppressContextMenu = false;
  updateModal();
}

function cancelPushToTalkCapture() {
  if (!ui.pushToTalkCapture.active) {
    return;
  }
  ui.pushToTalkCapture.active = false;
  ui.pushToTalkCapture.suppressContextMenu = false;
  updateModal();
}

function applyCapturedPushToTalkKey(nextKey, options = {}) {
  const canonical = canonicalizePushToTalkKey(nextKey);
  if (!canonical) {
    return;
  }
  ui.pushToTalkCapture.active = false;
  ui.pushToTalkCapture.suppressContextMenu = Boolean(options.suppressContextMenu);
  ui.drafts.pushToTalkKey = canonical;
  updateModal();
  if (ui.settingsModal.open) {
    withUiError(async () => {
      await persistSettingsDrafts();
    });
  }
}

function currentInputLevel() {
  return Number(state.audio?.inputLevel || 0);
}

function userVolume(sessionId) {
  const volumes = state.audio?.remoteVolumes || {};
  return Number(volumes[String(sessionId)] ?? 1);
}

function roleValue(member = getSelf()) {
  return member?.role || (member?.isAdmin ? "host" : "member");
}

function roleLabel(role) {
  if (role === "host") return "Host";
  if (role === "moderator") return "Mod";
  if (role === "guest") return "Guest";
  return "Member";
}

function roleSortRank(role) {
  if (role === "host") return 0;
  if (role === "moderator") return 1;
  if (role === "member") return 2;
  if (role === "guest") return 3;
  return 4;
}

function memberStateSummary(member, selfSessionId = getSnapshot().selfSessionId) {
  const labels = [];
  if (member.sessionId === selfSessionId) labels.push("You");
  labels.push(roleLabel(roleValue(member)));
  if (member.speaking) labels.push("Speaking");
  else if (member.deafened) labels.push("Deafened");
  else if (member.muted) labels.push("Muted");
  return labels.join(" / ");
}

function memberBadgeLabel(member) {
  if (member.speaking) return "Live";
  if (member.deafened) return "Deafened";
  if (member.muted) return "Muted";
  return roleValue(member) === "member" ? "Ready" : roleLabel(roleValue(member));
}

function memberBadgeClass(member) {
  if (member.speaking) return "live";
  if (member.deafened || member.muted) return "quiet";
  return "";
}

function canManageMembers() {
  const role = roleValue();
  return isWorkspaceMode() && (role === "host" || role === "moderator");
}

function canManageChannels() {
  const role = roleValue();
  return isWorkspaceMode() && (role === "host" || role === "moderator");
}

function canChangeServerSettings() {
  return isWorkspaceMode() && roleValue() === "host";
}

function canAssignRoles() {
  return isWorkspaceMode() && roleValue() === "host";
}

function canSendTextMessages() {
  return channelAccess(getActiveTextChannel()).canWrite;
}

function canActOnMember(member) {
  const actorRole = roleValue();
  const targetRole = roleValue(member);
  if (actorRole === "host") {
    return targetRole !== "host";
  }
  if (actorRole === "moderator") {
    return targetRole === "member" || targetRole === "guest";
  }
  return false;
}

function canManageServer() {
  return canManageMembers() || canChangeServerSettings();
}

function closeMemberMenu() {
  if (!ui.memberMenu.open) {
    return;
  }

  ui.memberMenu.open = false;
  ui.memberMenu.sessionId = 0;
  updateModal();
}

function openMemberMenu(sessionId, x, y) {
  const menuWidth = 360;
  const menuHeight = 460;
  ui.channelMenu.open = false;
  ui.channelMenu.channelId = 0;
  ui.memberMenu.open = true;
  ui.memberMenu.sessionId = sessionId;
  ui.memberMenu.x = Math.max(12, Math.min(x, window.innerWidth - menuWidth - 12));
  ui.memberMenu.y = Math.max(12, Math.min(y, window.innerHeight - menuHeight - 12));
  updateModal();
}

function syncMemberMenu() {
  if (!ui.memberMenu.open) {
    return;
  }

  const member = getMemberBySessionId(ui.memberMenu.sessionId);
  const self = getSelf();
  if (!member || ui.currentView !== "workspace" || ui.setupModal.open || ui.settingsModal.open || member.sessionId === self.sessionId) {
    ui.memberMenu.open = false;
    ui.memberMenu.sessionId = 0;
  }
}

function closeChannelMenu() {
  if (!ui.channelMenu.open) {
    return;
  }

  ui.channelMenu.open = false;
  ui.channelMenu.channelId = 0;
  updateModal();
}

function openChannelMenu(channelId, x, y) {
  const menuWidth = 220;
  const menuHeight = 130;
  ui.memberMenu.open = false;
  ui.memberMenu.sessionId = 0;
  ui.channelMenu.open = true;
  ui.channelMenu.channelId = channelId;
  ui.channelMenu.x = Math.max(12, Math.min(x, window.innerWidth - menuWidth - 12));
  ui.channelMenu.y = Math.max(12, Math.min(y, window.innerHeight - menuHeight - 12));
  updateModal();
}

function buildChannelPermissionDraft(channel) {
  return CHANNEL_PERMISSION_ROLES.map((role) => {
    const access = channelAccess(channel, role.id);
    return {
      role: role.id,
      canRead: access.canRead,
      canWrite: access.canWrite
    };
  });
}

function closeChannelPermissionsModal() {
  if (!ui.channelPermissionsModal.open) {
    return;
  }

  ui.channelPermissionsModal.open = false;
  ui.channelPermissionsModal.justOpened = false;
  ui.channelPermissionsModal.channelId = 0;
  ui.channelPermissionsModal.permissions = [];
  updateModal();
}

function openChannelPermissionsModal(channelId) {
  const channel = getChannelById(channelId);
  if (!channel) {
    return;
  }

  ui.channelPermissionsModal.open = true;
  ui.channelPermissionsModal.justOpened = true;
  ui.channelPermissionsModal.channelId = channelId;
  ui.channelPermissionsModal.permissions = buildChannelPermissionDraft(channel);
  closeChannelMenu();
  updateModal();
}

function syncChannelMenu() {
  if (!ui.channelMenu.open) {
    return;
  }

  const channel = getChannelById(ui.channelMenu.channelId);
  if (!channel || ui.currentView !== "workspace" || ui.setupModal.open || ui.settingsModal.open || ui.channelPermissionsModal.open || !canManageChannels()) {
    ui.channelMenu.open = false;
    ui.channelMenu.channelId = 0;
  }
}

function syncChannelPermissionsModal() {
  if (!ui.channelPermissionsModal.open) {
    return;
  }

  const channel = getChannelById(ui.channelPermissionsModal.channelId);
  if (!channel || ui.currentView !== "workspace" || ui.setupModal.open || ui.settingsModal.open || !canManageChannels()) {
    ui.channelPermissionsModal.open = false;
    ui.channelPermissionsModal.justOpened = false;
    ui.channelPermissionsModal.channelId = 0;
    ui.channelPermissionsModal.permissions = [];
  }
}

function resolveDeviceSelection(devices, ...candidates) {
  const list = devices || [];
  if (!list.length) {
    return "";
  }

  const validIds = new Set(list.map((device) => device.id));
  for (const candidate of candidates) {
    if ((candidate || candidate === "") && validIds.has(candidate)) {
      return candidate;
    }
  }

  return preferredDefaultDeviceId(list);
}

function syncDraftDefaults() {
  const settings = state.settings || {};
  const audio = state.audio || {};
  const inputDevices = audio.inputDevices || [];
  const outputDevices = audio.outputDevices || [];
  const hostProfiles = getHostProfiles();
  const validHostProfileIds = new Set(hostProfiles.map((profile) => profile.id));
  const preferredNickname = settings.nickname || getSelf().nickname || "Guest";
  const preferredTheme = isValidTheme(settings.theme) ? settings.theme : "discord";
  const preferredPushToTalkEnabled = Boolean(settings.pushToTalkEnabled);
  const preferredPushToTalkKey = canonicalizePushToTalkKey(settings.pushToTalkKey) || "KeyV";
  const preferredServerName = getSnapshot().serverName || settings.lastServerName || "HarborChat";
  const preferredHostProfileId = validHostProfileIds.has(settings.lastHostProfileId)
    ? settings.lastHostProfileId
    : hostProfiles[0]?.id || "";

  if (!ui.drafts.hostServerName) ui.drafts.hostServerName = settings.lastServerName || "HarborChat";
  if (!ui.drafts.hostPort) ui.drafts.hostPort = String(settings.lastHostPort || 41000);
  if (!hostProfiles.length) {
    ui.drafts.hostProfileMode = "new";
    ui.drafts.hostProfileId = "";
  } else {
    if (ui.drafts.hostProfileMode !== "new" && ui.drafts.hostProfileMode !== "existing") {
      ui.drafts.hostProfileMode = preferredHostProfileId ? "existing" : "new";
    }
    if (!ui.drafts.hostProfileId || !validHostProfileIds.has(ui.drafts.hostProfileId)) {
      ui.drafts.hostProfileId = preferredHostProfileId;
    }
  }
  if (!ui.drafts.joinPort) ui.drafts.joinPort = "41000";
  if (!ui.setupModal.open && !ui.settingsModal.open) {
    ui.drafts.nicknamePrompt = preferredNickname;
  } else if (!ui.drafts.nicknamePrompt) {
    ui.drafts.nicknamePrompt = preferredNickname;
  }
  if (!ui.settingsModal.open) {
    ui.drafts.theme = preferredTheme;
  } else if (!ui.drafts.theme) {
    ui.drafts.theme = preferredTheme;
  }
  if (!ui.settingsModal.open) {
    ui.drafts.pushToTalkEnabled = preferredPushToTalkEnabled;
    ui.drafts.pushToTalkKey = preferredPushToTalkKey;
    ui.drafts.serverName = preferredServerName;
    ui.drafts.serverPassword = "";
  } else {
    if (!ui.drafts.pushToTalkKey) {
      ui.drafts.pushToTalkKey = preferredPushToTalkKey;
    }
    if (!ui.drafts.serverName) {
      ui.drafts.serverName = preferredServerName;
    }
  }

  ui.drafts.inputDeviceId = resolveDeviceSelection(
    inputDevices,
    ui.drafts.inputDeviceId,
    settings.inputDeviceId,
    audio.selectedInputDeviceId
  );

  ui.drafts.outputDeviceId = resolveDeviceSelection(
    outputDevices,
    ui.drafts.outputDeviceId,
    settings.outputDeviceId,
    audio.selectedOutputDeviceId
  );
}

function ensureSelectedTextChannel() {
  const textChannels = getTextChannels();
  if (!textChannels.length) {
    ui.selectedTextChannelId = null;
    return;
  }

  if (textChannels.some((channel) => channel.id === ui.selectedTextChannelId)) {
    return;
  }

  const general = textChannels.find((channel) => channel.name.toLowerCase() === "general");
  ui.selectedTextChannelId = (general || textChannels[0]).id;
}

function syncSetupPrompt() {
  const setupComplete = Boolean(state.settings?.setupComplete);
  if (!setupComplete) {
    if (!ui.setupModal.open) {
      ui.setupModal.open = true;
      ui.setupModal.justOpened = true;
      ui.settingsModal.open = false;
    }
    ui.drafts.nicknamePrompt = state.settings?.nickname || getSelf().nickname || "Guest";
    return;
  }

  ui.setupModal.open = false;
}

function ensureShellLayout() {
  const root = $("app");
  if (!root || root.dataset.ready === "true") {
    return;
  }

  root.innerHTML = `
    <div id="viewHost" class="view-host"></div>
    <footer id="statusBar" class="status-bar">
      <strong id="statusBarLabel">Status</strong>
      <span id="statusBarText"></span>
    </footer>
    <div id="modalRoot" class="modal-root"></div>
  `;
  root.dataset.ready = "true";
}

function renderLandingSkeleton() {
  return `
    <div class="landing-view">
      <aside class="panel recent-panel landing-sidebar">
        <div class="sidebar-head landing-sidebar-head">
          <div class="server-header-block">
            <p class="overline">HarborChat</p>
            <h1>Servers</h1>
          </div>
          <p class="support-copy">Join or host a server.</p>
        </div>

        <div class="sidebar-scroll landing-sidebar-scroll">
          <section class="recent-panel-body">
            <div class="section-heading">
              <div>
                <p class="overline">Recent</p>
                <h2>Joined</h2>
              </div>
            </div>
            <div id="recentServersList" class="recent-list"></div>
          </section>

        </div>
      </aside>

      <section class="landing-main">
        <section class="panel auth-panel landing-auth-panel">
          <div class="section-heading">
            <div>
              <p class="overline">Connect</p>
              <h2>Join or Host</h2>
            </div>
            <div class="landing-panel-actions">
              <div id="landingStatusPill" class="status-pill"></div>
              <button type="button" class="ghost-button compact-button" data-action="openSettingsModal">
                ${icon("settings")} Settings
              </button>
            </div>
          </div>
          <div class="tab-strip" role="tablist" aria-label="Connection Mode">
            <button id="joinTabButton" type="button" class="tab-button" data-action="setTab" data-tab="join">Join Server</button>
            <button id="hostTabButton" type="button" class="tab-button" data-action="setTab" data-tab="host">Host Server</button>
          </div>
          <p id="landingAuthCopy" class="panel-copy"></p>

          <form id="joinForm" class="auth-form">
            <label>
              <span>Host</span>
              <input id="joinHostInput" data-draft="joinHost" type="text" placeholder="192.168.1.10">
            </label>
            <label>
              <span>Port</span>
              <input id="joinPortInput" data-draft="joinPort" type="number" min="1" max="65535" placeholder="41000">
            </label>
            <label>
              <span>Password</span>
              <input id="joinPasswordInput" data-draft="joinPassword" type="password" placeholder="Optional">
            </label>
            <button class="primary-button" type="submit">Join Server</button>
          </form>

          <form id="hostForm" class="auth-form" hidden>
            <div id="hostModeStrip"></div>
            <div id="hostFormBody"></div>
            <button id="hostSubmitButton" class="primary-button" type="submit">Host Server</button>
          </form>
        </section>
      </section>
    </div>
  `;
}

function renderWorkspaceSkeleton() {
  return `
    <div class="workspace-view">
      <aside class="panel channel-sidebar">
        <div class="sidebar-head">
          <div class="server-header-block">
            <p class="overline">Server</p>
            <h1 id="workspaceServerName"></h1>
          </div>
        </div>

        <div class="sidebar-scroll">
          <section class="sidebar-section">
            <button id="textSectionToggle" type="button" class="section-toggle" data-action="toggleChannelSection" data-section="text"></button>
            <div id="textChannelList" class="channel-stack"></div>
            <form id="textChannelForm" class="inline-form">
              <input id="textChannelInput" data-draft="createTextChannel" type="text" placeholder="Create text channel">
              <button type="submit" class="soft-button">Add</button>
            </form>
          </section>

          <section class="sidebar-section">
            <button id="voiceSectionToggle" type="button" class="section-toggle" data-action="toggleChannelSection" data-section="voice"></button>
            <div id="voiceChannelList" class="channel-stack voice-stack"></div>
            <form id="voiceChannelForm" class="inline-form">
              <input id="voiceChannelInput" data-draft="createVoiceChannel" type="text" placeholder="Create voice channel">
              <button type="submit" class="soft-button">Add</button>
            </form>
          </section>
        </div>

        <div class="self-dock">
          <div class="self-identity">
            <div class="identity-row">
              <div class="identity-profile">
                <div id="selfAvatar" class="member-avatar self-avatar"></div>
                <div>
                  <strong id="selfNickname"></strong>
                  <span id="selfPresence"></span>
                </div>
              </div>
              <div class="identity-tools">
                <button type="button" class="ghost-button compact-button" data-action="openSettingsModal">Settings</button>
                <span id="selfStatusPill" class="status-pill"></span>
              </div>
            </div>
          </div>
          <div class="dock-actions">
            <button id="muteToggleButton" type="button" class="control-button" data-action="toggleMute"></button>
            <button id="deafenToggleButton" type="button" class="control-button" data-action="toggleDeafen"></button>
            <button id="settingsToggleButton" type="button" class="control-button" data-action="openSettingsModal"></button>
            <button id="disconnectButton" type="button" class="control-button danger" data-action="disconnect"></button>
          </div>
        </div>
      </aside>

      <main class="panel chat-panel">
        <header class="chat-header">
          <div class="chat-channel-head">
            <span class="chat-channel-glyph">#</span>
            <div class="chat-channel-copy">
              <h2 id="chatChannelName"></h2>
              <p id="chatChannelTopic" class="panel-copy"></p>
            </div>
          </div>
          <div class="chat-toolbar">
            <span id="chatConnectionState" class="toolbar-pill"></span>
            <strong id="chatMemberCount"></strong>
          </div>
        </header>

        <section id="messageFeed" class="message-feed"></section>

        <form id="messageForm" class="composer">
          <input id="messageInput" data-draft="message" type="text">
          <button id="messageSubmitButton" type="submit" class="primary-button">Send</button>
        </form>
      </main>

      <aside class="panel member-sidebar">
        <div class="section-heading member-sidebar-head">
          <div>
            <p class="overline">Members</p>
            <h2>Users</h2>
          </div>
          <span id="membersOnlinePill" class="status-pill"></span>
        </div>

        <div id="memberGroups" class="member-groups"></div>
      </aside>
    </div>
  `;
}

function ensureViewLayout() {
  const nextView = isWorkspaceMode() ? "workspace" : "landing";
  if (ui.currentView === nextView) {
    return;
  }

  ui.currentView = nextView;
  ui.renderCache = {};
  $("viewHost").innerHTML = nextView === "workspace" ? renderWorkspaceSkeleton() : renderLandingSkeleton();
  syncDraftInputs();
}

function syncDocumentTheme() {
  document.body.classList.toggle("landing-mode", ui.currentView === "landing");
  document.body.classList.toggle("workspace-mode", ui.currentView === "workspace");
  document.body.classList.toggle("theme-light", activeTheme() === "light");
  document.body.classList.toggle("theme-discord", activeTheme() === "discord");
  document.body.classList.toggle("theme-harbor", activeTheme() === "harbor");
}

function syncDraftInputs() {
  document.querySelectorAll("[data-draft]").forEach((element) => {
    const key = element.dataset.draft;
    if (!key) {
      return;
    }

    const nextValue = ui.drafts[key] ?? "";
    if (document.activeElement !== element && element.value !== nextValue) {
      element.value = nextValue;
    }
  });
}

function setText(id, value) {
  const element = $(id);
  if (element && element.textContent !== value) {
    element.textContent = value;
  }
}

function setHtml(id, value, cacheKey) {
  const element = $(id);
  if (!element) {
    return;
  }

  if (ui.renderCache[cacheKey] === value) {
    return;
  }

  element.innerHTML = value;
  ui.renderCache[cacheKey] = value;
}

function setButtonActive(id, active, activeLabel, inactiveLabel) {
  const button = $(id);
  if (!button) {
    return;
  }

  button.className = active ? "soft-button active" : "ghost-button";
  button.textContent = active ? activeLabel : inactiveLabel;
}

function setControlButton(id, label, iconName, options = {}) {
  const button = $(id);
  if (!button) {
    return;
  }

  const className = ["control-button", options.danger ? "danger" : "", options.active ? "active" : ""]
    .filter(Boolean)
    .join(" ");
  if (button.className !== className) {
    button.className = className;
  }

  button.title = label;
  button.setAttribute("aria-label", label);

  const markup = `${icon(iconName)}<span class="sr-only">${escapeHtml(label)}</span>`;
  if (button.innerHTML !== markup) {
    button.innerHTML = markup;
  }
}

function updateStatusBar() {
  const error = currentError();
  const statusBar = $("statusBar");
  if (!statusBar) {
    return;
  }

  statusBar.classList.toggle("error", Boolean(error));
  statusBar.classList.toggle("workspace", ui.currentView === "workspace");
  setText("statusBarLabel", error ? "Attention" : ui.currentView === "workspace" ? "Live" : "Status");
  setText("statusBarText", error || connectionSummary());
}

function renderRecentServers() {
  const recentServers = state.settings?.recentServers || [];
  if (!recentServers.length) {
    return `
      <div class="empty-state compact">
        <strong>No recent servers</strong>
        <span>Joined servers show up here.</span>
      </div>
    `;
  }

  return recentServers.map((server) => `
    <article class="recent-card">
      <div class="recent-copy">
        <strong>${escapeHtml(server.label || server.host)}</strong>
        <span>${escapeHtml(server.host)}:${escapeHtml(server.port)}</span>
      </div>
      <div class="recent-meta">
        <span class="tag">${server.passwordProtected ? "Password" : "Open"}</span>
        <button
          type="button"
          class="ghost-button"
          data-action="joinRecent"
          data-host="${escapeHtml(server.host)}"
          data-port="${escapeHtml(server.port)}"
          data-password-protected="${server.passwordProtected ? "true" : "false"}"
        >
          Join
        </button>
      </div>
    </article>
  `).join("");
}

function renderHostProfileMode() {
  const hasProfiles = getHostProfiles().length > 0;
  return `
    <div class="tab-strip host-mode-strip" role="tablist" aria-label="Host Profile Mode">
      <button
        type="button"
        class="tab-button ${ui.drafts.hostProfileMode === "new" ? "active" : ""}"
        data-action="setHostProfileMode"
        data-mode="new"
      >
        New Server
      </button>
      <button
        type="button"
        class="tab-button ${ui.drafts.hostProfileMode === "existing" ? "active" : ""}"
        data-action="setHostProfileMode"
        data-mode="existing"
        ${hasProfiles ? "" : "disabled"}
      >
        Saved Server
      </button>
    </div>
  `;
}

function renderHostProfilePicker() {
  const hostProfiles = getHostProfiles();
  if (!hostProfiles.length) {
    return `
      <div class="empty-state compact host-profile-empty">
        <strong>No saved servers</strong>
        <span>Create a saved server profile.</span>
      </div>
    `;
  }

  return `
    <div class="host-profile-list">
      ${hostProfiles.map((profile) => `
        <button
          type="button"
          class="host-profile-card ${ui.drafts.hostProfileId === profile.id ? "active" : ""}"
          data-action="selectHostProfile"
          data-profile-id="${escapeHtml(profile.id)}"
        >
          <span class="host-profile-main">
            <strong>${escapeHtml(profile.name)}</strong>
            <span>Port ${escapeHtml(profile.port)}${profile.legacy ? " · Imported" : ""}</span>
          </span>
          <span class="host-profile-meta">
            ${profile.passwordProtected ? '<span class="tag">Password</span>' : ""}
          </span>
        </button>
      `).join("")}
    </div>
  `;
}

function renderManagedHostProfilePicker() {
  const hostProfiles = getHostProfiles();
  if (!hostProfiles.length) {
    return renderHostProfilePicker();
  }

  return `
    <div class="host-profile-list">
      ${hostProfiles.map((profile) => `
        <article class="host-profile-card ${ui.drafts.hostProfileId === profile.id ? "active" : ""}">
          <button
            type="button"
            class="host-profile-select"
            data-action="selectHostProfile"
            data-profile-id="${escapeHtml(profile.id)}"
          >
            <span class="host-profile-main">
              <strong>${escapeHtml(profile.name)}</strong>
              <span>Port ${escapeHtml(profile.port)}${profile.legacy ? " / Imported" : ""}</span>
            </span>
            <span class="host-profile-meta">
              ${profile.passwordProtected ? '<span class="tag">Password</span>' : ""}
              ${profile.legacy ? '<span class="tag">Legacy</span>' : ""}
            </span>
          </button>
          <div class="host-profile-actions">
            <button
              type="button"
              class="${ui.drafts.hostProfileId === profile.id ? "soft-button active" : "ghost-button"} compact-button"
              data-action="selectHostProfile"
              data-profile-id="${escapeHtml(profile.id)}"
            >
              ${ui.drafts.hostProfileId === profile.id ? "Selected" : "Select"}
            </button>
            <button
              type="button"
              class="ghost-button compact-button"
              data-action="renameHostProfile"
              data-profile-id="${escapeHtml(profile.id)}"
            >
              Rename
            </button>
            <button
              type="button"
              class="ghost-button compact-button"
              data-action="duplicateHostProfile"
              data-profile-id="${escapeHtml(profile.id)}"
              data-profile-name="${encodeData(profile.name)}"
            >
              Copy
            </button>
            <button
              type="button"
              class="danger-button compact-button"
              data-action="deleteHostProfile"
              data-profile-id="${escapeHtml(profile.id)}"
              data-profile-name="${encodeData(profile.name)}"
            >
              Delete
            </button>
          </div>
        </article>
      `).join("")}
    </div>
  `;
}

function renderHostFormBody() {
  if (ui.drafts.hostProfileMode === "existing") {
    return `
      <div class="host-profile-stack">
        ${renderManagedHostProfilePicker()}
      </div>
    `;
  }

  return `
    <label>
      <span>Server Name</span>
      <input id="hostServerNameInput" data-draft="hostServerName" type="text" placeholder="HarborChat">
    </label>
    <label>
      <span>Port</span>
      <input id="hostPortInput" data-draft="hostPort" type="number" min="1" max="65535" placeholder="41000">
    </label>
    <label>
      <span>Password</span>
      <input id="hostPasswordInput" data-draft="hostPassword" type="password" placeholder="Optional">
    </label>
  `;
}

function renderSectionToggle(title, count, expanded) {
  return `
    <span class="section-toggle-main">
      <span class="section-toggle-icon">${icon(expanded ? "chevronDown" : "chevronRight")}</span>
      <span class="section-toggle-copy">${escapeHtml(title)}</span>
    </span>
    <span class="section-chip">${escapeHtml(count)}</span>
  `;
}

function renderTextChannelList() {
  const channels = getTextChannels();
  if (!channels.length) {
    return `
      <div class="empty-state compact">
        <strong>No text channels</strong>
        <span>Create one.</span>
      </div>
    `;
  }

  return channels.map((channel) => {
    const selected = channel.id === ui.selectedTextChannelId;
    const messageCount = getMessagesForChannel(channel.id).length;
    const access = channelAccess(channel);
    return `
      <button
        type="button"
        class="channel-row ${selected ? "active" : ""}"
        data-action="selectTextChannel"
        data-channel-id="${channel.id}"
        data-channel-menu="true"
      >
        <span class="channel-main">
          <span class="channel-glyph">#</span>
          <span class="channel-label">${escapeHtml(channel.name)}</span>
        </span>
        <span class="channel-count">${!access.canWrite ? "Read only" : messageCount ? `${messageCount}` : ""}</span>
      </button>
    `;
  }).join("");
}

function renderVoiceChannelList() {
  const self = getSelf();
  const channels = getVoiceChannels();
  if (!channels.length) {
    return `
      <div class="empty-state compact">
        <strong>No voice channels</strong>
        <span>Create one.</span>
      </div>
    `;
  }

  return channels.map((channel) => `
    <div class="voice-row ${self.voiceChannelId === channel.id ? "active" : ""}" data-channel-menu="true" data-channel-id="${channel.id}">
      <div class="voice-main">
        <span class="channel-glyph voice-glyph"></span>
        <div class="voice-copy">
          <strong>${escapeHtml(channel.name)}</strong>
          <span>${escapeHtml(channel.memberCount)} connected${channel.canWrite ? "" : " · listen only"}</span>
        </div>
      </div>
      <div class="voice-actions">
        <span class="voice-occupancy">${escapeHtml(channel.memberCount)}</span>
        <button
          type="button"
          class="${self.voiceChannelId === channel.id ? "soft-button active" : "ghost-button"}"
          data-action="joinVoiceChannel"
          data-channel-id="${channel.id}"
          data-channel-menu="true"
          ${self.voiceChannelId === channel.id ? "disabled" : ""}
        >
          ${self.voiceChannelId === channel.id ? (channel.canWrite ? "Joined" : "Listening") : (channel.canWrite ? "Join" : "Listen")}
        </button>
      </div>
    </div>
  `).join("");
}

function renderMessages() {
  const activeTextChannel = getActiveTextChannel();
  if (!activeTextChannel) {
    return `
      <div class="empty-state">
        <strong>No text channel</strong>
        <span>Select or create one.</span>
      </div>
    `;
  }

  const messages = getMessagesForChannel(activeTextChannel.id);
  if (!messages.length) {
    return `
      <div class="empty-state">
        <strong># ${escapeHtml(activeTextChannel.name)}</strong>
        <span>No messages yet.</span>
      </div>
    `;
  }

  const self = getSelf();
  return messages.map((message) => `
    <article class="message-row ${message.authorSessionId === self.sessionId ? "self" : ""}">
      <div class="message-avatar">${escapeHtml(initials(message.authorNickname))}</div>
      <div class="message-body">
        <div class="message-meta">
          <strong>${escapeHtml(message.authorNickname)}</strong>
          <span>${escapeHtml(new Date(message.sentAtMs || 0).toLocaleTimeString([], { hour: "numeric", minute: "2-digit" }))}</span>
        </div>
        <p>${escapeHtml(message.content)}</p>
      </div>
      <div class="message-actions">
        <button
          type="button"
          class="icon-action"
          data-action="replyToMessage"
          data-author="${encodeData(message.authorNickname)}"
          title="Mention ${escapeHtml(message.authorNickname)}"
          aria-label="Mention ${escapeHtml(message.authorNickname)}"
        >
          ${icon("reply")}
        </button>
        <button
          type="button"
          class="icon-action"
          data-action="copyMessage"
          data-message="${encodeData(message.content)}"
          title="Copy message"
          aria-label="Copy message"
        >
          ${icon("copy")}
        </button>
      </div>
    </article>
  `).join("");
}

function renderActivityMetric(title, value, iconName) {
  return `
    <article class="activity-metric">
      <div class="activity-metric-icon">${icon(iconName)}</div>
      <strong>${escapeHtml(value)}</strong>
      <span>${escapeHtml(title)}</span>
    </article>
  `;
}

function renderActivityOverview() {
  const snapshot = getSnapshot();
  const connection = getConnection();
  const self = getSelf();
  const members = snapshot.members || [];
  const voiceChannels = getVoiceChannels();
  const speakingCount = members.filter((member) => member.speaking).length;
  const inVoiceCount = members.filter((member) => member.channelId).length;
  const activeVoiceChannel = voiceChannels
    .slice()
    .sort((left, right) => (right.memberCount || 0) - (left.memberCount || 0))[0];
  const myVoiceChannel = voiceChannels.find((channel) => channel.id === self.voiceChannelId);
  const sessionLabel = connection.serverRunning
    ? "Hosting"
    : connection.connected
      ? "Connected"
      : "Waiting";
  const sessionAddress = connection.serverRunning
    ? `Port ${connection.port}`
    : connection.connected
      ? `${connection.host}:${connection.port}`
      : "Offline";
  const sessionDetail = myVoiceChannel
    ? `In ${myVoiceChannel.name}`
    : activeVoiceChannel
      ? `${activeVoiceChannel.name} active`
      : "Text only";
  const voiceReadiness = self.deafened
    ? "Audio deafened"
    : self.muted
      ? "Mic muted"
      : state.settings?.pushToTalkEnabled
        ? `Push-to-talk on ${pushToTalkKeyLabel(state.settings?.pushToTalkKey)}`
        : "Voice ready";

  return `
    <section class="activity-card">
      <div class="activity-hero">
        <div class="activity-hero-icon">${icon(connection.serverRunning ? "voiceActivity" : "signal")}</div>
        <div class="activity-hero-copy">
          <p class="overline">Activity</p>
          <h3>${escapeHtml(sessionLabel)}</h3>
          <span>${escapeHtml(sessionAddress)}</span>
        </div>
      </div>

      <div class="activity-metrics">
        ${renderActivityMetric("Online", members.length, "users")}
        ${renderActivityMetric("In Voice", inVoiceCount, "voiceActivity")}
        ${renderActivityMetric("Speaking", speakingCount, "signal")}
      </div>

      <div class="activity-note">
        <strong>${escapeHtml(self.speaking ? "Speaking now" : sessionDetail)}</strong>
        <span>${escapeHtml(voiceReadiness)}</span>
      </div>
    </section>
  `;
}

function renderMemberGroups() {
  const members = getSnapshot().members || [];
  const voiceChannels = getVoiceChannels();
  if (!members.length) {
    return `
      <div class="empty-state compact">
        <strong>No connected users</strong>
        <span>Members will appear here after joining the server.</span>
      </div>
    `;
  }

  const selfSessionId = getSnapshot().selfSessionId;
  const sortMembers = (left, right) => {
    if (left.sessionId === selfSessionId) return -1;
    if (right.sessionId === selfSessionId) return 1;
    const roleDelta = roleSortRank(roleValue(left)) - roleSortRank(roleValue(right));
    if (roleDelta !== 0) return roleDelta;
    return left.nickname.localeCompare(right.nickname);
  };

  const groups = [];
  const lobbyMembers = members
    .filter((member) => !member.channelId || !voiceChannels.some((channel) => channel.id === member.channelId))
    .sort(sortMembers);

  if (lobbyMembers.length) {
    groups.push({
      name: "Online",
      members: lobbyMembers
    });
  }

  voiceChannels.forEach((channel) => {
    const channelMembers = members
      .filter((member) => member.channelId === channel.id)
      .sort(sortMembers);

    if (!channelMembers.length) {
      return;
    }

    groups.push({
      name: channel.name,
      members: channelMembers
    });
  });

  return groups.map((group) => `
    <section class="member-group">
      <div class="member-group-header">
        <strong>${escapeHtml(group.name)}</strong>
        <span>${escapeHtml(pluralize(group.members.length, "user"))}</span>
      </div>
      <div class="member-list">
        ${group.members.map((member) => {
          const summary = memberStateSummary(member, selfSessionId);
          return `
            <article
              class="member-card ${member.speaking ? "speaking" : ""}"
              data-member-session-id="${member.sessionId}"
              data-member-menu="${member.sessionId !== selfSessionId ? "true" : "false"}"
            >
              <div class="member-card-main">
                <div class="member-identity">
                  <div class="member-avatar">${escapeHtml(initials(member.nickname))}</div>
                  <div>
                    <strong>${escapeHtml(member.nickname)}</strong>
                    <span>${escapeHtml(summary)}</span>
                  </div>
                </div>
                <span class="member-status ${memberBadgeClass(member)}">
                  ${escapeHtml(memberBadgeLabel(member))}
                </span>
              </div>
            </article>
          `;
        }).join("")}
      </div>
    </section>
  `).join("");
}

function renderRoleSelectOptions(selectedRole) {
  return [
    { id: "moderator", label: "Moderator" },
    { id: "member", label: "Member" },
    { id: "guest", label: "Guest" }
  ].map((role) => `
    <option value="${role.id}" ${role.id === selectedRole ? "selected" : ""}>
      ${escapeHtml(role.label)}
    </option>
  `).join("");
}

function renderVoiceMoveOptions(selectedChannelId) {
  return getVoiceChannels().map((channel) => `
    <option value="${channel.id}" ${channel.id === selectedChannelId ? "selected" : ""}>
      ${escapeHtml(channel.name)}
    </option>
  `).join("");
}

function renderMemberContextMenu() {
  if (!ui.memberMenu.open) {
    return "";
  }

  const member = getMemberBySessionId(ui.memberMenu.sessionId);
  const self = getSelf();
  if (!member || member.sessionId === self.sessionId) {
    return "";
  }

  const canModerate = canManageMembers() && canActOnMember(member);
  const canChangeRole = canAssignRoles() && canActOnMember(member);
  const voiceChannels = getVoiceChannels();
  const volumePercent = Math.round(userVolume(member.sessionId) * 100);

  return `
    <div class="member-context-menu" style="left:${Math.round(ui.memberMenu.x)}px;top:${Math.round(ui.memberMenu.y)}px;">
      <div class="member-context-head">
        <strong>${escapeHtml(member.nickname)}</strong>
        <span>${escapeHtml(memberStateSummary(member))}</span>
      </div>

      <label class="member-volume member-context-volume">
        <span>Volume ${volumePercent}%</span>
        <input
          type="range"
          min="0"
          max="200"
          step="5"
          value="${volumePercent}"
          data-user-volume="true"
          data-session-id="${member.sessionId}"
        >
      </label>

      ${canChangeRole ? `
        <label class="member-context-select">
          <span>Role</span>
          <select data-admin-role="true" data-session-id="${member.sessionId}">
            ${renderRoleSelectOptions(roleValue(member))}
          </select>
        </label>
      ` : ""}

      ${canModerate && voiceChannels.length ? `
        <label class="member-context-select">
          <span>Move to Voice</span>
          <select data-admin-move="true" data-session-id="${member.sessionId}">
            ${renderVoiceMoveOptions(member.channelId)}
          </select>
        </label>
      ` : ""}

      ${canModerate ? `
        <div class="member-admin-actions member-context-actions">
          <button
            type="button"
            class="ghost-button compact-button"
            data-action="adminToggleMute"
            data-session-id="${member.sessionId}"
            data-muted="${member.muted ? "true" : "false"}"
            data-deafened="${member.deafened ? "true" : "false"}"
          >
            ${icon(member.muted ? "micOff" : "mic")} ${member.muted ? "Unmute" : "Mute"}
          </button>
          <button
            type="button"
            class="ghost-button compact-button"
            data-action="adminToggleDeafen"
            data-session-id="${member.sessionId}"
            data-muted="${member.muted ? "true" : "false"}"
            data-deafened="${member.deafened ? "true" : "false"}"
          >
            ${icon(member.deafened ? "headsetOff" : "headset")} ${member.deafened ? "Undeafen" : "Deafen"}
          </button>
          <button
            type="button"
            class="danger-button compact-button"
            data-action="adminKickMember"
            data-session-id="${member.sessionId}"
          >
            ${icon("disconnect")} Kick
          </button>
          <button
            type="button"
            class="danger-button compact-button"
            data-action="adminBanMember"
            data-session-id="${member.sessionId}"
          >
            Ban
          </button>
        </div>
      ` : ""}
    </div>
  `;
}

function renderChannelContextMenu() {
  if (!ui.channelMenu.open) {
    return "";
  }

  const channel = getChannelById(ui.channelMenu.channelId);
  if (!channel) {
    return "";
  }

  return `
    <div class="member-context-menu channel-context-menu" style="left:${Math.round(ui.channelMenu.x)}px;top:${Math.round(ui.channelMenu.y)}px;">
      <div class="member-context-head">
        <strong>${escapeHtml(channel.name)}</strong>
        <span>${escapeHtml(channel.kind === "text" ? "Text channel" : "Voice channel")}</span>
      </div>
      <div class="member-admin-actions member-context-actions">
        <button
          type="button"
          class="ghost-button compact-button"
          data-action="renameChannelPrompt"
          data-channel-id="${channel.id}"
        >
          Rename
        </button>
        <button
          type="button"
          class="ghost-button compact-button"
          data-action="openChannelPermissions"
          data-channel-id="${channel.id}"
        >
          Permissions
        </button>
      </div>
    </div>
  `;
}

function renderChannelPermissionRows() {
  return CHANNEL_PERMISSION_ROLES.map((role) => {
    const current = ui.channelPermissionsModal.permissions.find((permission) => permission.role === role.id)
      || { role: role.id, canRead: true, canWrite: true };

    return `
      <div class="channel-permission-row ${role.locked ? "locked" : ""}">
        <div class="channel-permission-role">
          <strong>${escapeHtml(role.label)}</strong>
          <span>${escapeHtml(role.locked ? "Always full access" : "Visible and allowed actions")}</span>
        </div>
        <label class="channel-permission-toggle">
          <input
            type="checkbox"
            data-channel-permission-role="${role.id}"
            data-channel-permission-kind="read"
            ${current.canRead ? "checked" : ""}
            ${role.locked ? "disabled" : ""}
          >
          <span>Read</span>
        </label>
        <label class="channel-permission-toggle">
          <input
            type="checkbox"
            data-channel-permission-role="${role.id}"
            data-channel-permission-kind="write"
            ${current.canWrite ? "checked" : ""}
            ${role.locked ? "disabled" : ""}
          >
          <span>Write</span>
        </label>
      </div>
    `;
  }).join("");
}

function renderChannelPermissionsModal() {
  if (!ui.channelPermissionsModal.open) {
    return "";
  }

  const channel = getChannelById(ui.channelPermissionsModal.channelId);
  if (!channel) {
    return "";
  }

  return `
    <div class="modal-backdrop">
      <div class="modal-card settings-modal channel-permissions-modal">
        <div class="modal-topbar">
          <div>
            <p class="overline">Channel</p>
            <h2>${escapeHtml(channel.name)}</h2>
            <p class="modal-copy">${escapeHtml(channel.kind === "text" ? "Read controls visibility, write controls posting." : "Read controls visibility and listening, write controls speaking.")}</p>
          </div>
          <button type="button" class="icon-action modal-close-button" data-action="dismissChannelPermissionsModal" aria-label="Close channel permissions" title="Close channel permissions">
            ${icon("close")}
          </button>
        </div>

        <div class="channel-permission-grid">
          ${renderChannelPermissionRows()}
        </div>

        <div class="modal-actions">
          <button type="button" class="ghost-button" data-action="dismissChannelPermissionsModal">Cancel</button>
          <button type="button" class="primary-button" data-action="applyChannelPermissions" data-channel-id="${channel.id}">Apply</button>
        </div>
      </div>
    </div>
  `;
}

function renderDeviceOptions(devices, selectedId) {
  if (!(devices || []).length) {
    return `
      <option value="" selected>No devices found</option>
    `;
  }

  return (devices || []).map((device) => `
    <option value="${escapeHtml(device.id)}" ${device.id === selectedId ? "selected" : ""}>
      ${escapeHtml(device.name)}
    </option>
  `).join("");
}

function renderThemeToggle() {
  const currentTheme = ui.drafts.theme || savedTheme();
  return `
    <div class="theme-toggle" role="group" aria-label="Theme">
      ${THEMES.map((theme) => `
        <button
          type="button"
          class="theme-option ${currentTheme === theme.id ? "active" : ""}"
          data-action="setTheme"
          data-theme="${theme.id}"
          aria-pressed="${currentTheme === theme.id ? "true" : "false"}"
        >
          ${escapeHtml(theme.label)}
        </button>
      `).join("")}
    </div>
  `;
}

function renderPushToTalkToggle() {
  const enabled = pushToTalkEnabled();
  return `
    <div class="binary-toggle" role="group" aria-label="Push to Talk">
      <button
        type="button"
        class="binary-option ${enabled ? "active" : ""}"
        data-action="setPushToTalkEnabled"
        data-enabled="true"
        aria-pressed="${enabled ? "true" : "false"}"
      >
        On
      </button>
      <button
        type="button"
        class="binary-option ${!enabled ? "active" : ""}"
        data-action="setPushToTalkEnabled"
        data-enabled="false"
        aria-pressed="${!enabled ? "true" : "false"}"
      >
        Off
      </button>
    </div>
  `;
}

function renderPushToTalkKeyPicker() {
  const capturing = ui.pushToTalkCapture.active;
  return `
    <div class="push-to-talk-capture">
      <div class="push-to-talk-capture-row">
        <button
          type="button"
          class="${capturing ? "soft-button active" : "ghost-button"}"
          data-action="startPushToTalkCapture"
        >
          ${escapeHtml(capturing ? "Press a key or mouse button..." : pushToTalkKeyLabel())}
        </button>
        ${capturing ? `
          <button type="button" class="ghost-button" data-action="cancelPushToTalkCapture">
            Cancel
          </button>
        ` : ""}
      </div>
      <span class="settings-inline-note">
        ${capturing ? "Press any key or mouse button. Escape cancels." : "Press any key or mouse button."}
      </span>
    </div>
  `;
}

function renderInputMeter() {
  return `
    <div class="meter-shell" aria-label="Input level">
      <div id="micInputMeterFill" class="meter-fill"></div>
    </div>
  `;
}

function renderVoiceToolsCard() {
  return `
    <div class="settings-sheet-card settings-sheet-card-voice">
      <div class="settings-sheet-head">
        <div class="settings-sheet-icon">${icon("mic")}</div>
        <div>
          <strong>Voice Tools</strong>
          <span>Push-to-talk and mic test.</span>
        </div>
      </div>

      <div class="settings-field-row">
        <label>
          <span>Push to Talk</span>
          ${renderPushToTalkToggle()}
        </label>
        <div class="push-to-talk-capture-field">
          <span>Button</span>
          ${renderPushToTalkKeyPicker()}
        </div>
      </div>

      <div class="settings-field-row">
        <div class="meter-card">
          <span>Input Level</span>
          ${renderInputMeter()}
          <strong id="micInputMeterValue">0%</strong>
        </div>
        <div class="meter-card">
          <span>Mic Test</span>
          <button type="button" id="micTestToggleButton" class="ghost-button" data-action="toggleMicTest">
            Start Test
          </button>
          <strong id="micTestStateLabel">Idle</strong>
        </div>
      </div>
    </div>
  `;
}

function renderServerSettingsCard() {
  if (!canChangeServerSettings()) {
    return "";
  }

  const connection = getConnection();
  const profile = getHostProfiles().find((item) => item.id === connection.hostProfileId);

  return `
    <div class="settings-sheet-card settings-sheet-card-server">
      <div class="settings-sheet-head">
        <div class="settings-sheet-icon">${icon("settings")}</div>
        <div>
          <strong>Server</strong>
          <span>Server settings and saved data.</span>
        </div>
      </div>

      <div class="settings-field-row">
        <label>
          <span>Server Name</span>
          <input id="serverNameInput" data-draft="serverName" type="text" placeholder="HarborChat">
        </label>
        <label>
          <span>Password</span>
          <input id="serverPasswordInput" data-draft="serverPassword" type="password" placeholder="Blank = open server">
        </label>
      </div>

      <div class="settings-inline-note">
        <span>${escapeHtml(profile ? `Profile: ${profile.name}` : "Saved with this server profile.")}</span>
      </div>

      <div class="settings-inline-actions">
        <button type="button" class="soft-button" data-action="applyServerSettings">Apply Server</button>
      </div>
    </div>
  `;
}

function renderModerationCard() {
  if (!canManageMembers()) {
    return "";
  }

  const bannedNicknames = getSnapshot().bannedNicknames || [];
  return `
    <div class="settings-sheet-card settings-sheet-card-moderation">
      <div class="settings-sheet-head">
        <div class="settings-sheet-icon">${icon("users")}</div>
        <div>
          <strong>Roles & Moderation</strong>
          <span>Right-click a member to move, mute, deafen, kick, ban, or change roles.</span>
        </div>
      </div>

      <div class="role-legend">
        <article class="role-legend-card">
          <strong>Host</strong>
          <span>Full server control, settings, role assignment, and moderation.</span>
        </article>
        <article class="role-legend-card">
          <strong>Moderator</strong>
          <span>Can manage channels and moderate members below host.</span>
        </article>
        <article class="role-legend-card">
          <strong>Member</strong>
          <span>Can talk in voice and text.</span>
        </article>
        <article class="role-legend-card">
          <strong>Guest</strong>
          <span>Voice only. Text chat is read-only.</span>
        </article>
      </div>

      <div class="ban-list">
        <div class="ban-list-head">
          <strong>Banned Nicknames</strong>
          <span>${escapeHtml(pluralize(bannedNicknames.length, "entry"))}</span>
        </div>
        ${bannedNicknames.length ? bannedNicknames.map((nickname) => `
          <div class="ban-row">
            <span>${escapeHtml(nickname)}</span>
            <button
              type="button"
              class="ghost-button compact-button"
              data-action="unbanNickname"
              data-nickname="${encodeData(nickname)}"
            >
              Unban
            </button>
          </div>
        `).join("") : `
          <div class="settings-inline-note">
            <span>No banned nicknames.</span>
          </div>
        `}
      </div>
    </div>
  `;
}

function renderSettingsFields(prefix, includeTheme = false) {
  return `
    <section class="settings-sheet ${includeTheme ? "has-theme" : "setup-flow"}">
      ${includeTheme ? `
        <div class="settings-sheet-card settings-sheet-card-theme">
          <div class="settings-sheet-head">
            <div class="settings-sheet-icon">${icon("settings")}</div>
            <div>
              <strong>Theme</strong>
              <span>Choose a theme.</span>
            </div>
          </div>
          ${renderThemeToggle()}
        </div>
      ` : ""}
      <div class="settings-sheet-card settings-sheet-card-profile">
        <div class="settings-sheet-head">
          <div class="settings-sheet-icon">${icon("users")}</div>
          <div>
            <strong>Username</strong>
              <span>Shown to other people.</span>
          </div>
        </div>
        <label>
          <span>Username</span>
          <input id="${prefix}NicknameInput" data-draft="nicknamePrompt" type="text" placeholder="Guest">
        </label>
      </div>

      <div class="settings-sheet-card settings-sheet-card-device">
        <div class="settings-sheet-head">
          <div class="settings-sheet-icon">${icon("micDevice")}</div>
          <div>
            <strong>Microphone</strong>
            <span>Choose your mic.</span>
          </div>
        </div>
        <label>
          <span>Input Device</span>
          <select id="${prefix}InputDeviceSelect" data-draft="inputDeviceId"></select>
        </label>
      </div>

      <div class="settings-sheet-card settings-sheet-card-device">
        <div class="settings-sheet-head">
          <div class="settings-sheet-icon">${icon("speaker")}</div>
          <div>
            <strong>Speakers</strong>
            <span>Choose your output.</span>
          </div>
        </div>
        <label>
          <span>Output Device</span>
          <select id="${prefix}OutputDeviceSelect" data-draft="outputDeviceId"></select>
        </label>
      </div>
      ${renderVoiceToolsCard()}
      ${includeTheme ? renderServerSettingsCard() : ""}
      ${includeTheme ? renderModerationCard() : ""}
    </section>
  `;
}

function preferredDefaultDeviceId(devices) {
  return (devices || []).find((device) => device.isDefault)?.id || devices?.[0]?.id || "";
}

function updateAudioSettings() {
  const audio = state.audio || {};
  const selectedInputId = resolveDeviceSelection(
    audio.inputDevices || [],
    ui.drafts.inputDeviceId,
    state.settings?.inputDeviceId,
    audio.selectedInputDeviceId
  );
  const selectedOutputId = resolveDeviceSelection(
    audio.outputDevices || [],
    ui.drafts.outputDeviceId,
    state.settings?.outputDeviceId,
    audio.selectedOutputDeviceId
  );
  ui.drafts.inputDeviceId = selectedInputId;
  ui.drafts.outputDeviceId = selectedOutputId;
  const inputOptions = renderDeviceOptions(audio.inputDevices || [], selectedInputId);
  const outputOptions = renderDeviceOptions(audio.outputDevices || [], selectedOutputId);
  setHtml("setupInputDeviceSelect", inputOptions, "setupInputDevices");
  setHtml("setupOutputDeviceSelect", outputOptions, "setupOutputDevices");
  setHtml("modalInputDeviceSelect", inputOptions, "modalInputDevices");
  setHtml("modalOutputDeviceSelect", outputOptions, "modalOutputDevices");
}

function updateSettingsLiveControls() {
  const meterFill = $("micInputMeterFill");
  const meterValue = $("micInputMeterValue");
  const micTestButton = $("micTestToggleButton");
  const micTestStateLabel = $("micTestStateLabel");
  const level = Math.round(currentInputLevel() * 100);

  if (meterFill) {
    meterFill.style.width = `${level}%`;
  }
  if (meterValue) {
    meterValue.textContent = `${level}%`;
  }
  if (micTestButton) {
    micTestButton.className = state.audio?.micTestEnabled ? "soft-button active" : "ghost-button";
    micTestButton.textContent = state.audio?.micTestEnabled ? "Stop Test" : "Start Test";
  }
  if (micTestStateLabel) {
    micTestStateLabel.textContent = state.audio?.micTestEnabled ? "Monitoring" : "Idle";
  }
}

async function refreshLiveAudioState() {
  if (liveAudioPollInFlight) {
    return;
  }

  liveAudioPollInFlight = true;
  try {
    const live = await invoke("getLiveAudioState");
    state.audio = {
      ...(state.audio || {}),
      inputLevel: Number(live.inputLevel || 0),
      micTestEnabled: Boolean(live.micTestEnabled),
      pushToTalkPressed: Boolean(live.pushToTalkPressed),
      running: Boolean(live.running)
    };
    updateSettingsLiveControls();
  } catch (error) {
    ui.localError = error.message || String(error);
    updateApp();
  } finally {
    liveAudioPollInFlight = false;
  }
}

function stopLiveAudioPolling() {
  if (liveAudioPollTimer !== null) {
    window.clearInterval(liveAudioPollTimer);
    liveAudioPollTimer = null;
  }
}

function syncLiveAudioPolling() {
  const shouldPoll = ui.setupModal.open || ui.settingsModal.open;
  if (!shouldPoll) {
    stopLiveAudioPolling();
    return;
  }

  if (liveAudioPollTimer !== null) {
    return;
  }

  liveAudioPollTimer = window.setInterval(() => {
    void refreshLiveAudioState();
  }, 150);
  void refreshLiveAudioState();
}

function updateLandingView() {
  if (ui.currentView !== "landing") {
    return;
  }

  $("joinTabButton")?.classList.toggle("active", ui.authTab === "join");
  $("hostTabButton")?.classList.toggle("active", ui.authTab === "host");
  if ($("joinForm")) $("joinForm").hidden = ui.authTab !== "join";
  if ($("hostForm")) $("hostForm").hidden = ui.authTab !== "host";

  setText("landingStatusPill", statusLabel());
  setText(
    "landingAuthCopy",
    ui.authTab === "host"
      ? ui.drafts.hostProfileMode === "existing"
        ? "Start a saved server."
        : "Host a server on this machine."
      : "Connect with an IP + port."
  );
  setHtml("recentServersList", renderRecentServers(), "recentServers");
  setHtml("hostModeStrip", renderHostProfileMode(), "hostModeStrip");
  setHtml(
    "hostFormBody",
    renderHostFormBody(),
    `hostFormBody:${ui.drafts.hostProfileMode}:${ui.drafts.hostProfileId}:${JSON.stringify(getHostProfiles())}`
  );
  setText("hostSubmitButton", ui.drafts.hostProfileMode === "existing" ? "Start Saved Server" : "Create Server");
  if ($("hostSubmitButton")) {
    $("hostSubmitButton").disabled = ui.drafts.hostProfileMode === "existing" && !getSelectedHostProfile();
  }
  updateAudioSettings();
}

function updateWorkspaceView() {
  if (ui.currentView !== "workspace") {
    return;
  }

  const snapshot = getSnapshot();
  const self = getSelf();
  const activeTextChannel = getActiveTextChannel();
  const connection = getConnection();
  const connected = connection.connected;
  const textChannels = getTextChannels();
  const voiceChannels = getVoiceChannels();
  const memberCount = (snapshot.members || []).length;
  const textExpanded = ui.sections.textExpanded;
  const voiceExpanded = ui.sections.voiceExpanded;
  const canManageChannelsNow = canManageChannels();
  const canSendMessagesNow = canSendTextMessages();
  const channelTopic = activeTextChannel
    ? activeTextChannel.canWrite
      ? `${memberCount} online${connection.serverRunning ? " · local" : ""}`
      : "Read only"
    : "Select a text channel";

  setText("workspaceServerName", snapshot.serverName || state.settings?.lastServerName || "HarborChat");
  setHtml("textSectionToggle", renderSectionToggle("Text Channels", textChannels.length, textExpanded), "textSectionToggle");
  setHtml("voiceSectionToggle", renderSectionToggle("Voice Channels", voiceChannels.length, voiceExpanded), "voiceSectionToggle");
  setHtml("textChannelList", renderTextChannelList(), "textChannels");
  setHtml("voiceChannelList", renderVoiceChannelList(), "voiceChannels");
  setHtml("memberGroups", renderMemberGroups(), "members");
  setText("membersOnlinePill", `${memberCount} online`);
  if ($("textChannelList")) $("textChannelList").hidden = !textExpanded;
  if ($("textChannelForm")) $("textChannelForm").hidden = !textExpanded || !canManageChannelsNow;
  if ($("voiceChannelList")) $("voiceChannelList").hidden = !voiceExpanded;
  if ($("voiceChannelForm")) $("voiceChannelForm").hidden = !voiceExpanded || !canManageChannelsNow;
  $("textSectionToggle")?.classList.toggle("collapsed", !textExpanded);
  $("voiceSectionToggle")?.classList.toggle("collapsed", !voiceExpanded);

  setText("chatChannelName", activeTextChannel ? activeTextChannel.name : "server-chat");
  setText("chatChannelTopic", channelTopic);
  setText("chatConnectionState", connected ? "Connected" : "Starting");
  setText("chatMemberCount", `${memberCount} online`);

  const messageInput = $("messageInput");
  const messageSubmitButton = $("messageSubmitButton");
  if (messageInput) {
    messageInput.placeholder = !canSendMessagesNow
      ? activeTextChannel
        ? "Read-only channel"
        : "Pick a text channel to chat"
      : activeTextChannel
        ? `Message #${activeTextChannel.name}`
        : "Pick a text channel to chat";
    messageInput.disabled = !connected || !activeTextChannel || !canSendMessagesNow;
  }
  if (messageSubmitButton) {
    messageSubmitButton.disabled = !connected || !activeTextChannel || !canSendMessagesNow;
  }

  const messageFeed = $("messageFeed");
  if (messageFeed) {
    const wasNearBottom = messageFeed.scrollHeight - messageFeed.scrollTop - messageFeed.clientHeight < 56;
    const nextMessages = renderMessages();
    if (ui.renderCache.messages !== nextMessages) {
      messageFeed.innerHTML = nextMessages;
      ui.renderCache.messages = nextMessages;
      if (wasNearBottom || ui.renderCache.messageChannelId !== (activeTextChannel?.id || 0)) {
        messageFeed.scrollTop = messageFeed.scrollHeight;
      }
    }
    ui.renderCache.messageChannelId = activeTextChannel?.id || 0;
  }

  setText("selfAvatar", initials(self.nickname || "Guest"));
  setText("selfNickname", self.nickname || "Guest");
  setText(
    "selfPresence",
    self.speaking
      ? "Speaking"
      : self.deafened
        ? "Deafened"
      : self.muted
          ? "Muted"
          : state.settings?.pushToTalkEnabled
            ? `PTT: ${pushToTalkKeyLabel(state.settings?.pushToTalkKey)}`
            : roleLabel(roleValue(self))
  );
  setText(
    "selfStatusPill",
    connection.serverRunning ? "Host" : self.speaking ? "Live" : self.deafened ? "Away" : self.muted ? "Mute" : connected ? roleLabel(roleValue(self)) : statusLabel()
  );
  setControlButton("muteToggleButton", self.muted ? "Unmute microphone" : "Mute microphone", self.muted ? "micOff" : "mic", { active: self.muted });
  setControlButton("deafenToggleButton", self.deafened ? "Undeafen audio" : "Deafen audio", self.deafened ? "headsetOff" : "headset", { active: self.deafened });
  setControlButton("settingsToggleButton", "Open settings", "settings");
  setControlButton("disconnectButton", "Disconnect", "disconnect", { danger: true });

  updateAudioSettings();
}

function renderSetupModal() {
  if (!ui.setupModal.open) {
    return "";
  }

  return `
    <div class="modal-backdrop">
      <div class="modal-card settings-modal setup-modal">
        <div class="modal-topbar">
          <div>
            <p class="overline">Welcome</p>
            <h2>Set up HarborChat</h2>
            <p class="modal-copy">Choose your name and devices.</p>
          </div>
        </div>
        <form id="setupForm" class="auth-form settings-form">
          ${renderSettingsFields("setup")}
          <div class="modal-actions">
            <button type="button" class="ghost-button" data-action="refreshDevices">${icon("refresh")} Refresh</button>
            <button type="submit" class="primary-button">Continue</button>
          </div>
        </form>
      </div>
    </div>
  `;
}

function renderSettingsModal() {
  if (!ui.settingsModal.open) {
    return "";
  }

  return `
    <div class="modal-backdrop">
      <div class="modal-card settings-modal">
        <div class="modal-topbar">
          <div>
            <p class="overline">Settings</p>
            <h2>Settings</h2>
            <p class="modal-copy">Profile, audio, and server settings.</p>
          </div>
          <button type="button" class="icon-action modal-close-button" data-action="dismissSettingsModal" aria-label="Close settings" title="Close settings">
            ${icon("close")}
          </button>
        </div>
        <form id="settingsForm" class="auth-form settings-form">
          ${renderSettingsFields("modal", true)}
          <div class="modal-actions">
            <button type="button" class="ghost-button" data-action="refreshDevices">${icon("refresh")} Refresh</button>
            <button type="button" class="ghost-button" data-action="resetSettingsDefaults">Reset Defaults</button>
          </div>
        </form>
      </div>
    </div>
  `;
}

function renderActiveModal() {
  const layers = [];
  if (ui.setupModal.open) {
    layers.push(renderSetupModal());
  }
  if (!ui.setupModal.open && ui.settingsModal.open) {
    layers.push(renderSettingsModal());
  }
  if (!ui.setupModal.open && !ui.settingsModal.open && ui.channelPermissionsModal.open) {
    layers.push(renderChannelPermissionsModal());
  }
  if (!ui.setupModal.open && !ui.settingsModal.open && !ui.channelPermissionsModal.open) {
    layers.push(renderMemberContextMenu());
    layers.push(renderChannelContextMenu());
  }
  return layers.join("");
}

function updateModal() {
  const modalRoot = $("modalRoot");
  if (!modalRoot) {
    return;
  }

  const nextModal = renderActiveModal();
  if (ui.renderCache.activeModal !== nextModal) {
    modalRoot.innerHTML = nextModal;
    ui.renderCache.activeModal = nextModal;
    updateAudioSettings();
  }

  updateSettingsLiveControls();

  if (ui.setupModal.open && ui.setupModal.justOpened) {
    ui.setupModal.justOpened = false;
    queueMicrotask(() => {
      const input = $("setupNicknameInput");
      input?.focus();
      input?.select();
    });
  }

  if (ui.settingsModal.open && ui.settingsModal.justOpened) {
    ui.settingsModal.justOpened = false;
    queueMicrotask(() => {
      $("modalNicknameInput")?.focus();
      $("modalNicknameInput")?.select();
    });
  }

  if (ui.channelPermissionsModal.open && ui.channelPermissionsModal.justOpened) {
    ui.channelPermissionsModal.justOpened = false;
    queueMicrotask(() => {
      document.querySelector("[data-channel-permission-role='moderator'][data-channel-permission-kind='read']")?.focus();
    });
  }

  syncLiveAudioPolling();
}

function updateApp() {
  syncDraftDefaults();
  ensureSelectedTextChannel();
  syncMemberMenu();
  syncChannelMenu();
  syncChannelPermissionsModal();
  ensureShellLayout();
  ensureViewLayout();
  syncDocumentTheme();
  updateStatusBar();
  updateLandingView();
  updateWorkspaceView();
  updateModal();
  syncLiveAudioPolling();
  syncDraftInputs();
}

window.harborchat = {
  receiveState(nextState) {
    state.snapshot = nextState.snapshot;
    state.connection = nextState.connection;
    state.settings = nextState.settings;
    state.audio = nextState.audio;
    state.self = nextState.self;
    state.lastError = nextState.lastError;
    ui.localError = "";
    if (!nextState.snapshot?.channels?.length) {
      ui.selectedTextChannelId = null;
    }
    syncSetupPrompt();
    updateApp();
  }
};

function openSettingsModal() {
  closeMemberMenu();
  closeChannelMenu();
  closeChannelPermissionsModal();
  ui.settingsModal.open = true;
  ui.settingsModal.justOpened = true;
  ui.pushToTalkCapture.active = false;
  ui.pushToTalkCapture.suppressContextMenu = false;
  ui.drafts.nicknamePrompt = state.settings?.nickname || getSelf().nickname || "Guest";
  ui.drafts.theme = savedTheme();
  ui.drafts.pushToTalkEnabled = Boolean(state.settings?.pushToTalkEnabled);
  ui.drafts.pushToTalkKey = canonicalizePushToTalkKey(state.settings?.pushToTalkKey) || "KeyV";
  ui.drafts.serverName = getSnapshot().serverName || state.settings?.lastServerName || "HarborChat";
  ui.drafts.serverPassword = "";
  updateModal();
  updateAudioSettings();
  syncDocumentTheme();
  syncDraftInputs();
}

function closeSetupModal() {
  ui.setupModal.open = false;
  ui.pushToTalkCapture.active = false;
  ui.pushToTalkCapture.suppressContextMenu = false;
  updateModal();
}

function closeSettingsModal() {
  ui.settingsModal.open = false;
  ui.pushToTalkCapture.active = false;
  ui.pushToTalkCapture.suppressContextMenu = false;
  ui.drafts.theme = savedTheme();
  ui.drafts.pushToTalkEnabled = Boolean(state.settings?.pushToTalkEnabled);
  ui.drafts.pushToTalkKey = canonicalizePushToTalkKey(state.settings?.pushToTalkKey) || "KeyV";
  ui.drafts.serverPassword = "";
  updateModal();
  syncDocumentTheme();
}

async function commitSettingsToBackend(setupComplete) {
  const nickname = ui.drafts.nicknamePrompt.trim();
  if (!nickname) {
    throw new Error("Username cannot be empty.");
  }

  await invoke("saveSettings", {
    nickname,
    theme: ui.drafts.theme || savedTheme(),
    pushToTalkEnabled: Boolean(ui.drafts.pushToTalkEnabled),
    pushToTalkKey: pushToTalkKey(),
    inputDeviceId: ui.drafts.inputDeviceId,
    outputDeviceId: ui.drafts.outputDeviceId,
    setupComplete
  });
}

function resetSettingsDraftsToDefaults() {
  const audio = state.audio || {};
  ui.drafts.nicknamePrompt = "Guest";
  ui.drafts.theme = "discord";
  ui.drafts.pushToTalkEnabled = false;
  ui.drafts.pushToTalkKey = "KeyV";
  ui.pushToTalkCapture.active = false;
  ui.pushToTalkCapture.suppressContextMenu = false;
  ui.drafts.inputDeviceId = preferredDefaultDeviceId(audio.inputDevices || []);
  ui.drafts.outputDeviceId = preferredDefaultDeviceId(audio.outputDevices || []);
}

async function persistSettingsDrafts() {
  await commitSettingsToBackend(state.settings?.setupComplete ?? true);
}

function cancelSettingsAutosave() {
  if (settingsAutosaveTimer !== null) {
    window.clearTimeout(settingsAutosaveTimer);
    settingsAutosaveTimer = null;
  }
}

function queueSettingsAutosave(delayMs = 320) {
  cancelSettingsAutosave();
  settingsAutosaveTimer = window.setTimeout(() => {
    settingsAutosaveTimer = null;
    withUiError(async () => {
      await persistSettingsDrafts();
    });
  }, delayMs);
}

function flushSettingsAutosave() {
  if (settingsAutosaveTimer === null) {
    return;
  }

  cancelSettingsAutosave();
  withUiError(async () => {
    await persistSettingsDrafts();
  });
}

async function applyServerSettings() {
  const serverName = ui.drafts.serverName.trim();
  if (!serverName) {
    throw new Error("Server name cannot be empty.");
  }

  await invoke("setServerSettings", {
    serverName,
    password: ui.drafts.serverPassword
  });
}

function isEditableTarget(target) {
  return target instanceof HTMLInputElement
    || target instanceof HTMLTextAreaElement
    || target instanceof HTMLSelectElement
    || target?.isContentEditable;
}

async function submitJoin() {
  await invoke("joinServer", {
    host: ui.drafts.joinHost.trim(),
    port: Number(ui.drafts.joinPort || 41000),
    password: ui.drafts.joinPassword,
    inputDeviceId: ui.drafts.inputDeviceId,
    outputDeviceId: ui.drafts.outputDeviceId
  });
}

async function submitHost() {
  const createNew = ui.drafts.hostProfileMode !== "existing";
  await invoke("hostServer", {
    createNew,
    profileId: createNew ? "" : ui.drafts.hostProfileId,
    serverName: createNew ? ui.drafts.hostServerName.trim() : "",
    port: Number(ui.drafts.hostPort || 41000),
    password: createNew ? ui.drafts.hostPassword : "",
    inputDeviceId: ui.drafts.inputDeviceId,
    outputDeviceId: ui.drafts.outputDeviceId
  });
}

async function joinRecentServer(target) {
  const host = target.dataset.host || "";
  const port = Number(target.dataset.port || 41000);
  const passwordProtected = target.dataset.passwordProtected === "true";

  if (passwordProtected && !ui.drafts.joinPassword.trim()) {
    ui.authTab = "join";
    ui.drafts.joinHost = host;
    ui.drafts.joinPort = String(port);
    ui.localError = "Enter the server password, then press Join.";
    updateApp();
    queueMicrotask(() => $("joinPasswordInput")?.focus());
    return;
  }

  await invoke("joinServer", {
    host,
    port,
    password: passwordProtected ? ui.drafts.joinPassword : "",
    inputDeviceId: ui.drafts.inputDeviceId,
    outputDeviceId: ui.drafts.outputDeviceId
  });
}

function focusMessageInput() {
  queueMicrotask(() => {
    $("messageInput")?.focus();
  });
}

async function withUiError(task) {
  try {
    ui.localError = "";
    await task();
    updateApp();
  } catch (error) {
    ui.localError = error.message || String(error);
    updateApp();
  }
}

document.addEventListener("click", (event) => {
  if (ui.memberMenu.open && !event.target.closest(".member-context-menu")) {
    closeMemberMenu();
  }
  if (ui.channelMenu.open && !event.target.closest(".channel-context-menu")) {
    closeChannelMenu();
  }

  const target = event.target.closest("[data-action]");
  if (!target) {
    return;
  }

  const action = target.dataset.action;
  if (action === "setTab") {
    ui.authTab = target.dataset.tab || "join";
    updateLandingView();
    syncDraftInputs();
    return;
  }

  if (action === "setHostProfileMode") {
    const mode = target.dataset.mode === "existing" ? "existing" : "new";
    if (mode === "existing" && !getHostProfiles().length) {
      return;
    }
    ui.drafts.hostProfileMode = mode;
    updateLandingView();
    syncDraftInputs();
    return;
  }

  if (action === "selectHostProfile") {
    ui.drafts.hostProfileMode = "existing";
    ui.drafts.hostProfileId = target.dataset.profileId || "";
    updateLandingView();
    syncDraftInputs();
    return;
  }

  if (action === "renameHostProfile") {
    const profileId = target.dataset.profileId || "";
    const currentProfile = getHostProfiles().find((profile) => profile.id === profileId);
    const nextName = window.prompt("Rename saved server", currentProfile?.name || "HarborChat");
    if (nextName === null) {
      return;
    }
    withUiError(async () => {
      await invoke("manageHostProfile", { action: "rename", profileId, name: nextName.trim() });
    });
    return;
  }

  if (action === "duplicateHostProfile") {
    const profileId = target.dataset.profileId || "";
    const currentName = decodeData(target.dataset.profileName || "");
    const nextName = window.prompt("Copy saved server as", `${currentName || "HarborChat"} Copy`);
    if (nextName === null) {
      return;
    }
    withUiError(async () => {
      const result = await invoke("manageHostProfile", { action: "duplicate", profileId, name: nextName.trim() });
      ui.drafts.hostProfileMode = "existing";
      if (result.profileId) {
        ui.drafts.hostProfileId = result.profileId;
      }
    });
    return;
  }

  if (action === "deleteHostProfile") {
    const profileId = target.dataset.profileId || "";
    const currentName = decodeData(target.dataset.profileName || "");
    if (!window.confirm(`Delete saved server "${currentName || "this profile"}"?`)) {
      return;
    }
    withUiError(async () => {
      await invoke("manageHostProfile", { action: "delete", profileId });
    });
    return;
  }

  if (action === "selectTextChannel") {
    ui.selectedTextChannelId = Number(target.dataset.channelId || 0);
    updateWorkspaceView();
    return;
  }

  if (action === "toggleChannelSection") {
    const section = target.dataset.section || "";
    if (section === "text") {
      ui.sections.textExpanded = !ui.sections.textExpanded;
    }
    if (section === "voice") {
      ui.sections.voiceExpanded = !ui.sections.voiceExpanded;
    }
    updateWorkspaceView();
    return;
  }

  if (action === "openSettingsModal") {
    openSettingsModal();
    return;
  }

  if (action === "dismissSettingsModal") {
    closeSettingsModal();
    flushSettingsAutosave();
    return;
  }

  if (action === "dismissChannelPermissionsModal") {
    closeChannelPermissionsModal();
    return;
  }

  if (action === "setPushToTalkEnabled") {
    ui.drafts.pushToTalkEnabled = target.dataset.enabled === "true";
    if (!ui.drafts.pushToTalkEnabled) {
      void invoke("setPushToTalkPressed", { pressed: false });
    }
    updateModal();
    withUiError(async () => {
      await persistSettingsDrafts();
    });
    return;
  }

  if (action === "startPushToTalkCapture") {
    startPushToTalkCapture();
    return;
  }

  if (action === "cancelPushToTalkCapture") {
    cancelPushToTalkCapture();
    return;
  }

  if (action === "setTheme") {
    ui.drafts.theme = target.dataset.theme || "discord";
    syncDocumentTheme();
    updateModal();
    if (ui.settingsModal.open) {
      withUiError(async () => {
        await persistSettingsDrafts();
      });
    }
    return;
  }

  if (action === "resetSettingsDefaults") {
    resetSettingsDraftsToDefaults();
    syncDocumentTheme();
    updateModal();
    updateAudioSettings();
    syncDraftInputs();
    withUiError(async () => {
      await persistSettingsDrafts();
    });
    return;
  }

  if (action === "toggleMicTest") {
    withUiError(async () => {
      await invoke("setMicTest", { enabled: !(state.audio?.micTestEnabled) });
    });
    return;
  }

  if (action === "applyServerSettings") {
    withUiError(async () => {
      await applyServerSettings();
      ui.drafts.serverPassword = "";
      updateModal();
      syncDraftInputs();
    });
    return;
  }

  if (action === "renameChannelPrompt") {
    const channelId = Number(target.dataset.channelId || 0);
    const channel = getChannelById(channelId);
    const nextName = window.prompt("Rename channel", channel?.name || "");
    if (nextName === null) {
      return;
    }
    withUiError(async () => {
      await invoke("renameChannel", { channelId, name: nextName.trim() });
      closeChannelMenu();
    });
    return;
  }

  if (action === "openChannelPermissions") {
    const channelId = Number(target.dataset.channelId || 0);
    openChannelPermissionsModal(channelId);
    return;
  }

  if (action === "replyToMessage") {
    const author = decodeData(target.dataset.author || "");
    ui.drafts.message = author ? `@${author} ` : "";
    syncDraftInputs();
    focusMessageInput();
    return;
  }

  withUiError(async () => {
    if (action === "joinRecent") {
      await joinRecentServer(target);
      return;
    }

    if (action === "joinVoiceChannel") {
      await invoke("joinVoiceChannel", { channelId: Number(target.dataset.channelId || 0) });
      return;
    }

    if (action === "adminToggleMute") {
      const sessionId = Number(target.dataset.sessionId || 0);
      const muted = target.dataset.muted === "true";
      const deafened = target.dataset.deafened === "true";
      await invoke("adminSetMemberState", { sessionId, muted: !muted, deafened });
      closeMemberMenu();
      return;
    }

    if (action === "adminToggleDeafen") {
      const sessionId = Number(target.dataset.sessionId || 0);
      const muted = target.dataset.muted === "true";
      const deafened = target.dataset.deafened === "true";
      const nextDeafened = !deafened;
      await invoke("adminSetMemberState", {
        sessionId,
        muted: nextDeafened ? true : muted,
        deafened: nextDeafened
      });
      closeMemberMenu();
      return;
    }

    if (action === "adminKickMember") {
      await invoke("adminKickMember", { sessionId: Number(target.dataset.sessionId || 0) });
      closeMemberMenu();
      return;
    }

    if (action === "adminBanMember") {
      await invoke("adminBanMember", { sessionId: Number(target.dataset.sessionId || 0) });
      closeMemberMenu();
      return;
    }

    if (action === "applyChannelPermissions") {
      await invoke("setChannelPermissions", {
        channelId: Number(target.dataset.channelId || 0),
        permissions: ui.channelPermissionsModal.permissions
      });
      closeChannelPermissionsModal();
      return;
    }

    if (action === "unbanNickname") {
      await invoke("adminUnbanNickname", { nickname: decodeData(target.dataset.nickname || "") });
      return;
    }

    if (action === "toggleMute") {
      await invoke("setMute", { muted: !getSelf().muted });
      return;
    }

    if (action === "toggleDeafen") {
      await invoke("setDeafen", { deafened: !getSelf().deafened });
      return;
    }

    if (action === "disconnect") {
      await invoke("disconnect");
      ui.selectedTextChannelId = null;
      closeSettingsModal();
      closeMemberMenu();
      closeChannelMenu();
      closeChannelPermissionsModal();
      return;
    }

    if (action === "refreshDevices") {
      await invoke("listAudioDevices");
      return;
    }

    if (action === "copyMessage") {
      await copyText(decodeData(target.dataset.message || ""));
    }
  });
});

document.addEventListener("submit", (event) => {
  const form = event.target;
  if (!(form instanceof HTMLFormElement)) {
    return;
  }

  event.preventDefault();

  withUiError(async () => {
    if (form.id === "joinForm") {
      await submitJoin();
      return;
    }

    if (form.id === "hostForm") {
      await submitHost();
      return;
    }

    if (form.id === "setupForm") {
      await commitSettingsToBackend(true);
      closeSetupModal();
      return;
    }

    if (form.id === "settingsForm") {
      await persistSettingsDrafts();
      return;
    }

    if (form.id === "voiceChannelForm") {
      const name = ui.drafts.createVoiceChannel.trim();
      if (!name) return;
      await invoke("createVoiceChannel", { name });
      ui.drafts.createVoiceChannel = "";
      if ($("voiceChannelInput")) {
        $("voiceChannelInput").value = "";
      }
      return;
    }

    if (form.id === "textChannelForm") {
      const name = ui.drafts.createTextChannel.trim();
      if (!name) return;
      await invoke("createTextChannel", { name });
      ui.drafts.createTextChannel = "";
      if ($("textChannelInput")) {
        $("textChannelInput").value = "";
      }
      return;
    }

    if (form.id === "messageForm") {
      const activeTextChannel = getActiveTextChannel();
      const content = ui.drafts.message.trim();
      if (!activeTextChannel || !content) return;
      await invoke("sendTextMessage", { channelId: activeTextChannel.id, content });
      ui.drafts.message = "";
      if ($("messageInput")) {
        $("messageInput").value = "";
      }
      return;
    }
  });
});

document.addEventListener("input", (event) => {
  const target = event.target;
  if (!(target instanceof HTMLInputElement || target instanceof HTMLTextAreaElement || target instanceof HTMLSelectElement)) {
    return;
  }

  if (target instanceof HTMLInputElement && target.dataset.userVolume === "true") {
    const sessionId = Number(target.dataset.sessionId || 0);
    const volume = Number(target.value || 100) / 100;
    void invoke("setUserVolume", { sessionId, volume }).catch((error) => {
      ui.localError = error.message || String(error);
      updateApp();
    });
    return;
  }

  const key = target.dataset.draft;
  if (!key) {
    return;
  }

  ui.drafts[key] = target.value;

  if (ui.settingsModal.open && key === "nicknamePrompt") {
    queueSettingsAutosave();
  }
});

document.addEventListener("change", (event) => {
  const target = event.target;
  if (!(target instanceof HTMLInputElement || target instanceof HTMLSelectElement)) {
    return;
  }

  if (target instanceof HTMLInputElement && target.dataset.channelPermissionRole) {
    const role = target.dataset.channelPermissionRole;
    const kind = target.dataset.channelPermissionKind;
    ui.channelPermissionsModal.permissions = ui.channelPermissionsModal.permissions.map((permission) => {
      if (permission.role !== role) {
        return permission;
      }

      const next = { ...permission };
      if (kind === "read") {
        next.canRead = target.checked;
        if (!next.canRead) {
          next.canWrite = false;
        }
      }
      if (kind === "write") {
        next.canWrite = target.checked;
        if (next.canWrite) {
          next.canRead = true;
        }
      }
      return next;
    });
    updateModal();
    return;
  }

  if (target instanceof HTMLSelectElement && target.dataset.adminRole === "true") {
    withUiError(async () => {
      await invoke("adminSetMemberRole", {
        sessionId: Number(target.dataset.sessionId || 0),
        role: target.value
      });
    });
    return;
  }

  if (target instanceof HTMLSelectElement && target.dataset.adminMove === "true") {
    withUiError(async () => {
      await invoke("adminMoveMember", {
        sessionId: Number(target.dataset.sessionId || 0),
        channelId: Number(target.value || 0)
      });
    });
    return;
  }

  const key = target.dataset.draft;
  if (!key || !ui.settingsModal.open) {
    return;
  }

  if (key === "nicknamePrompt" || key === "inputDeviceId" || key === "outputDeviceId") {
    withUiError(async () => {
      await persistSettingsDrafts();
    });
  }
});

document.addEventListener("mousedown", (event) => {
  if (!ui.pushToTalkCapture.active) {
    return;
  }

  if (event.target.closest("[data-action='startPushToTalkCapture']") || event.target.closest("[data-action='cancelPushToTalkCapture']")) {
    return;
  }

  const nextKey = capturePushToTalkKeyFromMouseEvent(event);
  if (!nextKey) {
    return;
  }

  event.preventDefault();
  event.stopPropagation();
  applyCapturedPushToTalkKey(nextKey, { suppressContextMenu: event.button === 2 });
});

document.addEventListener("contextmenu", (event) => {
  if (ui.pushToTalkCapture.suppressContextMenu) {
    ui.pushToTalkCapture.suppressContextMenu = false;
    event.preventDefault();
    return;
  }

  if (ui.pushToTalkCapture.active) {
    event.preventDefault();
    return;
  }

  const channelTarget = event.target.closest("[data-channel-menu='true']");
  if (channelTarget && canManageChannels()) {
    const channelId = Number(channelTarget.dataset.channelId || 0);
    const channel = getChannelById(channelId);
    if (channel) {
      event.preventDefault();
      openChannelMenu(channelId, event.clientX, event.clientY);
      return;
    }
  }

  const target = event.target.closest(".member-card[data-member-menu='true']");
  if (!target) {
    closeMemberMenu();
    closeChannelMenu();
    return;
  }

  const sessionId = Number(target.dataset.memberSessionId || 0);
  const member = getMemberBySessionId(sessionId);
  if (!member || member.sessionId === getSnapshot().selfSessionId) {
    closeMemberMenu();
    closeChannelMenu();
    return;
  }

  event.preventDefault();
  openMemberMenu(sessionId, event.clientX, event.clientY);
});

document.addEventListener("keydown", (event) => {
  if (ui.pushToTalkCapture.active) {
    if (event.key === "Escape" || event.code === "Escape") {
      event.preventDefault();
      cancelPushToTalkCapture();
      return;
    }

    const nextKey = capturePushToTalkKeyFromKeyboardEvent(event);
    if (nextKey) {
      event.preventDefault();
      event.stopPropagation();
      applyCapturedPushToTalkKey(nextKey);
      return;
    }
  }

  if (event.key !== "Escape") {
    return;
  }

  if (ui.channelPermissionsModal.open) {
    closeChannelPermissionsModal();
    return;
  }

  if (ui.memberMenu.open) {
    closeMemberMenu();
    return;
  }

  if (ui.channelMenu.open) {
    closeChannelMenu();
    return;
  }

  if (ui.setupModal.open) {
    return;
  }

  if (ui.settingsModal.open) {
    closeSettingsModal();
    flushSettingsAutosave();
  }
});

window.addEventListener("resize", () => {
  closeMemberMenu();
  closeChannelMenu();
});
window.addEventListener("scroll", () => {
  closeMemberMenu();
  closeChannelMenu();
}, true);
window.addEventListener("beforeunload", () => {
  stopLiveAudioPolling();
});

async function bootstrap() {
  updateApp();
  const appState = await invoke("getAppState");
  window.harborchat.receiveState(appState);
}

document.addEventListener("DOMContentLoaded", () => {
  bootstrap().catch((error) => {
    ui.localError = error.message || String(error);
    updateApp();
  });
});
