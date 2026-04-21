const { createApp, ref, reactive, computed, onMounted, onUnmounted, watch } = Vue;

const TRACE_MAX = 400;
const EVENTS_LIMIT = 200;
const EVENT_POLL_MS = 2500;
const CONNECTION_POLL_MS = 5000;

const FRONTEND_COLOR = "#c65d31";
const BACKEND_COLOR = "#2d7a78";
const RUNTIME_COLOR = "#6f5f44";

const FRONT_HTTP_PATH = ["browser", "edge_ui", "vue_shell", "ui_state", "http_client", "edge"];
const FRONT_WS_PATH = ["browser", "edge_ui", "vue_shell", "ws_client", "edge"];
const RUNTIME_PATH = ["serverweb", "servercore", "io_uring", "linux_runtime"];

const ARCH_NODES = [
  { id: "browser", label: "Browser", layer: "frontend", x: 80, y: 80, desc: "사용자가 직접 상호작용하는 브라우저 환경" },
  { id: "edge_ui", label: "Edge Static UI", layer: "frontend", x: 80, y: 185, desc: "edge가 서빙하는 정적 HTML, CSS, JS" },
  { id: "vue_shell", label: "Vue App Shell", layer: "frontend", x: 80, y: 290, desc: "페이지 셸과 레이아웃을 담당하는 Vue 앱" },
  { id: "ui_state", label: "View State / Orchestrator", layer: "frontend", x: 80, y: 395, desc: "선택 상태와 요청 흐름을 조율하는 논리 계층" },
  { id: "http_client", label: "HTTP Client", layer: "frontend", x: 290, y: 210, desc: "/auth 와 /api 호출을 담당하는 HTTP 계층" },
  { id: "ws_client", label: "WebSocket Client", layer: "frontend", x: 290, y: 380, desc: "/ws 연결과 수신을 담당하는 WS 계층" },
  { id: "edge", label: "edge", layer: "backend", x: 510, y: 160, desc: "정적 파일 서빙과 서비스 라우팅을 담당하는 ingress" },
  { id: "identity", label: "identity", layer: "backend", x: 760, y: 80, desc: "로그인, 세션 확인, 로그아웃을 담당하는 인증 서비스" },
  { id: "app_api", label: "app_api", layer: "backend", x: 760, y: 220, desc: "워크스페이스, 문서, 메시지 API를 담당하는 서비스" },
  { id: "state_store", label: "state_store", layer: "backend", x: 980, y: 220, desc: "문서와 메시지 상태를 보관하는 저장소 서비스" },
  { id: "event_bus", label: "event_bus", layer: "backend", x: 760, y: 360, desc: "구조화 trace event를 모으는 이벤트 수집 서비스" },
  { id: "realtime_gateway", label: "realtime_gateway", layer: "backend", x: 760, y: 500, desc: "WebSocket 연결과 브로드캐스트를 담당하는 실시간 서비스" },
  { id: "serverweb", label: "ServerWeb", layer: "runtime", x: 520, y: 650, desc: "HTTP, WebSocket, middleware를 제공하는 서버 프레임워크" },
  { id: "servercore", label: "ServerCore", layer: "runtime", x: 690, y: 650, desc: "세션, 이벤트 루프, 전송 제어를 담당하는 코어 계층" },
  { id: "io_uring", label: "io_uring", layer: "runtime", x: 860, y: 650, desc: "비동기 I/O를 처리하는 Linux io_uring 계층" },
  { id: "linux_runtime", label: "Linux Runtime", layer: "runtime", x: 1030, y: 650, desc: "프로세스와 네트워크가 실제로 동작하는 Linux 런타임" },
];

const ARCH_EDGES = [
  ["browser", "edge_ui"],
  ["edge_ui", "vue_shell"],
  ["vue_shell", "ui_state"],
  ["ui_state", "http_client"],
  ["ui_state", "ws_client"],
  ["http_client", "edge"],
  ["ws_client", "edge"],
  ["edge", "identity"],
  ["edge", "app_api"],
  ["edge", "realtime_gateway"],
  ["app_api", "state_store"],
  ["state_store", "event_bus"],
  ["event_bus", "realtime_gateway"],
  ["state_store", "realtime_gateway"],
  ["serverweb", "servercore"],
  ["servercore", "io_uring"],
  ["io_uring", "linux_runtime"],
];

const ARCH_NODE_MAP = Object.fromEntries(ARCH_NODES.map(node => [node.id, node]));
const ARCH_EDGE_INFO = ARCH_EDGES.map(([from, to]) => ({
  id: `${from}->${to}`,
  from,
  to,
  x1: ARCH_NODE_MAP[from].x,
  y1: ARCH_NODE_MAP[from].y,
  x2: ARCH_NODE_MAP[to].x,
  y2: ARCH_NODE_MAP[to].y,
}));

const SERVICE_COLORS = {
  edge: "#c65d31",
  identity: "#805ad5",
  app_api: "#2d7a78",
  state_store: "#3f8f6b",
  event_bus: "#c28526",
  realtime_gateway: "#2d6aa0",
};

function safeJson(value) {
  if (typeof value === "object" && value !== null) return value;
  try {
    return JSON.parse(value);
  } catch {
    return null;
  }
}

function toArr(value) {
  return Array.isArray(value) ? value : [];
}

function fmtTime(ms) {
  return ms ? new Date(ms).toLocaleTimeString("ko-KR") : "--:--:--";
}

function shortId(value) {
  if (!value) return "—";
  return String(value).slice(0, 10);
}

function serviceTone(name) {
  return { color: SERVICE_COLORS[name] || "#6b7280" };
}

function serviceColor(name) {
  return SERVICE_COLORS[name] || "#6b7280";
}

function formatBytes(size) {
  const value = Number(size || 0);
  if (!value) return "0 B";
  if (value < 1024) return `${value} B`;
  if (value < 1024 * 1024) return `${(value / 1024).toFixed(1)} KB`;
  return `${(value / (1024 * 1024)).toFixed(1)} MB`;
}

function statusTone(status) {
  const code = Number(status);
  if (!code) return "muted";
  if (code >= 500) return "error";
  if (code >= 400) return "warn";
  if (code >= 200) return "ok";
  return "info";
}

function transportTone(status) {
  if (status === "open" || status === "ok") return "ok";
  if (status === "loading" || status === "connecting") return "info";
  if (status === "idle") return "muted";
  return "error";
}

function eventKey(event) {
  return [
    event.request_id || "",
    event.timestamp_ms || 0,
    event.service || "",
    event.action || "",
    event.event || "",
    event.status || 0,
    event.details || "",
  ].join("|");
}

function mergeEvents(existing, incoming) {
  const seen = new Set();
  const merged = [];
  for (const item of [...toArr(existing), ...toArr(incoming)]) {
    if (!item || typeof item !== "object") continue;
    const key = eventKey(item);
    if (seen.has(key)) continue;
    seen.add(key);
    merged.push(item);
  }
  merged.sort((a, b) => Number(a.timestamp_ms || 0) - Number(b.timestamp_ms || 0));
  return merged.slice(-TRACE_MAX);
}

function chainToEdges(path) {
  const out = [];
  for (let i = 0; i < path.length - 1; i += 1) {
    out.push(`${path[i]}->${path[i + 1]}`);
  }
  return out;
}

function normalizeBackendPath(serviceSet) {
  if (serviceSet.has("identity")) return ["edge", "identity"];

  if (serviceSet.has("app_api")) {
    const path = ["edge", "app_api"];
    if (serviceSet.has("state_store")) path.push("state_store");
    if (serviceSet.has("event_bus")) path.push("event_bus");
    if (serviceSet.has("realtime_gateway")) path.push("realtime_gateway");
    return path;
  }

  if (serviceSet.has("realtime_gateway")) return ["edge", "realtime_gateway"];
  if (serviceSet.has("edge")) return ["edge"];
  return [];
}

function classifyFlow(events) {
  const serviceSet = new Set(events.map(ev => ev.service).filter(Boolean));
  if (serviceSet.has("identity")) return "login";
  if (serviceSet.has("app_api") && serviceSet.has("state_store") && serviceSet.has("realtime_gateway")) return "message";
  if (serviceSet.has("app_api") && serviceSet.has("state_store")) return "query";
  if (serviceSet.has("realtime_gateway")) return "realtime";
  return "edge";
}

function flowTitle(kind) {
  switch (kind) {
    case "login":
      return "로그인 / 세션 확인";
    case "message":
      return "메시지 전송";
    case "query":
      return "워크스페이스 / 문서 조회";
    case "realtime":
      return "실시간 전달";
    default:
      return "Edge 요청";
  }
}

function buildFlow(events) {
  const sorted = [...events].sort((a, b) => Number(a.timestamp_ms || 0) - Number(b.timestamp_ms || 0));
  const requestId = sorted[0]?.request_id || `trace-${Date.now()}`;
  const kind = classifyFlow(sorted);
  const serviceSet = new Set(sorted.map(ev => ev.service).filter(Boolean));
  const backendPath = normalizeBackendPath(serviceSet);
  const transport = kind === "realtime" ? "ws" : "http";
  const frontendPath = transport === "ws" ? FRONT_WS_PATH : FRONT_HTTP_PATH;
  const combinedPath = [...frontendPath, ...backendPath.slice(1)];
  const activeNodes = new Set([...combinedPath, ...RUNTIME_PATH]);
  const activeEdges = new Set([...chainToEdges(combinedPath), ...chainToEdges(RUNTIME_PATH)]);
  const firstEvent = sorted[0] || {};
  const lastEvent = sorted[sorted.length - 1] || {};

  return {
    id: requestId,
    requestId,
    kind,
    title: flowTitle(kind),
    transport,
    route: firstEvent.path || lastEvent.path || "—",
    method: firstEvent.method || lastEvent.method || "GET",
    actor: firstEvent.from || "browser",
    startedAt: firstEvent.timestamp_ms || 0,
    endedAt: lastEvent.timestamp_ms || 0,
    events: sorted,
    services: backendPath.filter(Boolean),
    frontendPath,
    backendPath,
    activeNodes,
    activeEdges,
  };
}

function deriveRequestFlows(events) {
  const groups = new Map();
  for (const event of toArr(events)) {
    if (!event || typeof event !== "object") continue;
    const requestId = event.request_id || `missing-${event.timestamp_ms || 0}`;
    if (!groups.has(requestId)) groups.set(requestId, []);
    groups.get(requestId).push(event);
  }
  return [...groups.values()]
    .map(buildFlow)
    .sort((a, b) => Number(b.startedAt || 0) - Number(a.startedAt || 0));
}

function previewWsPayload(raw) {
  const parsed = safeJson(raw);
  if (parsed && typeof parsed === "object") {
    if (parsed.message) return String(parsed.message).slice(0, 120);
    return JSON.stringify(parsed).slice(0, 120);
  }
  return String(raw || "").slice(0, 120);
}

function nodeTone(layer) {
  if (layer === "frontend") return FRONTEND_COLOR;
  if (layer === "backend") return BACKEND_COLOR;
  return RUNTIME_COLOR;
}

function documentLabel(doc) {
  if (!doc) return "—";
  return doc.title || doc.name || `Document #${doc.id}`;
}

function workspaceLabel(ws) {
  if (!ws) return "—";
  return ws.name || ws.title || `Workspace #${ws.id}`;
}

const mountedApp = window.__serverwebMountedApp;
if (mountedApp) mountedApp.unmount();

const app = createApp({
  setup() {
    const state = reactive({
      isAuthenticated: false,
      user: null,
      workspaces: [],
      documents: [],
      selectedWorkspaceId: null,
      selectedDocumentId: null,
      traceEvents: [],
    });

    const page = ref("workspaces");
    const loginUser = ref("demo");
    const loginPass = ref("password");
    const loggingIn = ref(false);
    const authMsg = ref({ text: "", cls: "info" });

    const composeWsId = ref("");
    const composeDocId = ref("");
    const composeMsg = ref("");
    const composeDocList = ref([]);
    const sending = ref(false);
    const sendResult = ref({ text: "", cls: "info" });
    const sentHistory = ref([]);
    const workspaceView = ref("home");
    const workspaceSection = ref("chat");
    const showWorkspaceCreate = ref(false);
    const newWorkspaceName = ref("");
    const newWorkspaceDescription = ref("");
    const creatingWorkspace = ref(false);
    const deletingWorkspace = ref(false);
    const newDocumentTitle = ref("");
    const newDocumentBody = ref("");
    const creatingDocument = ref(false);
    const uploadingFiles = ref(false);
    const activeRequestOpen = ref(true);
    const recentRequestsOpen = ref(true);
    const wsFeedOpen = ref(true);

    const wsStatus = ref("closed");
    const httpStatus = ref("idle");
    const wsMessages = ref([]);
    const connectionCount = ref(0);
    const loadingWs = ref(false);
    const loadingDocuments = ref(false);
    const loadingDocument = ref(false);
    const toasts = ref([]);
    const eventCursorMs = ref(0);
    const selectedFlowId = ref("");
    const flowPinned = ref(false);

    let toastSeq = 0;
    let workspacesInflight = null;
    let wsRef = null;
    let eventTimer = null;
    let connectionTimer = null;

    function navigate(nextPage) {
      page.value = nextPage;
    }

    async function refreshWorkspaceSurface() {
      await Promise.all([
        loadWorkspaces(state.selectedWorkspaceId || null),
        refreshConnections(),
        refreshEvents(true),
      ]);
    }

    async function openWorkspace(id, section = "chat") {
      if (!id) return;
      workspaceView.value = "detail";
      await selectWorkspace(id, section);
    }

    function goWorkspaceHome() {
      workspaceView.value = "home";
    }

    function toggleWorkspaceCreate(force) {
      if (typeof force === "boolean") {
        showWorkspaceCreate.value = force;
      } else {
        showWorkspaceCreate.value = !showWorkspaceCreate.value;
      }
      if (!showWorkspaceCreate.value) {
        newWorkspaceName.value = "";
        newWorkspaceDescription.value = "";
      }
    }

    function toast(text, cls = "info", ms = 3200) {
      const id = ++toastSeq;
      toasts.value.push({ id, text, cls });
      setTimeout(() => {
        const index = toasts.value.findIndex(item => item.id === id);
        if (index >= 0) toasts.value.splice(index, 1);
      }, ms);
    }

    async function api(path, opts = {}) {
      const res = await fetch(path, {
        headers: { "content-type": "application/json", ...(opts.headers || {}) },
        ...opts,
      });
      if (res.status === 204) return null;
      const text = await res.text();
      if (!res.ok) {
        const err = new Error(text || res.statusText);
        err.status = res.status;
        throw err;
      }
      return text ? safeJson(text) : null;
    }

    async function refreshConnections() {
      try {
        const payload = await api("/api/connections");
        connectionCount.value = Number(payload?.connections || 0);
      } catch {
        connectionCount.value = 0;
      }
    }

    async function refreshEvents(reset = false) {
      httpStatus.value = "loading";
      try {
        const query = reset || !eventCursorMs.value
          ? `?limit=${EVENTS_LIMIT}`
          : `?since=${eventCursorMs.value}&limit=${EVENTS_LIMIT}`;
        const events = toArr(await api(`/api/events${query}`));
        if (reset || !eventCursorMs.value) {
          state.traceEvents = mergeEvents([], events);
        } else {
          state.traceEvents = mergeEvents(state.traceEvents, events);
        }
        eventCursorMs.value = state.traceEvents.reduce(
          (max, event) => Math.max(max, Number(event.timestamp_ms || 0)),
          reset ? 0 : eventCursorMs.value
        );
        httpStatus.value = "ok";
      } catch {
        httpStatus.value = "error";
      }
    }

    async function checkSession() {
      try {
        const me = await api("/auth/me");
        state.isAuthenticated = true;
        state.user = me;
        if (!state.workspaces.length) void loadWorkspaces();
      } catch {
        state.isAuthenticated = false;
        state.user = null;
      }
    }

    async function login() {
      authMsg.value = { text: "", cls: "info" };
      loggingIn.value = true;
      try {
        const me = await api("/auth/login", {
          method: "POST",
          body: JSON.stringify({
            username: loginUser.value.trim() || "demo",
            password: loginPass.value.trim() || "password",
          }),
        });
        state.isAuthenticated = true;
        state.user = me;
        authMsg.value = { text: "로그인 성공", cls: "ok" };
        void loadWorkspaces();
        void refreshEvents(true);
      } catch (err) {
        authMsg.value = { text: `로그인 실패 (${err.status || err.message})`, cls: "err" };
      } finally {
        loggingIn.value = false;
      }
    }

    async function logout() {
      try {
        await api("/auth/logout", { method: "POST" });
      } catch {
        // ignore
      }
      state.isAuthenticated = false;
      state.user = null;
      state.workspaces = [];
      state.documents = [];
      state.selectedWorkspaceId = null;
      state.selectedDocumentId = null;
      composeWsId.value = "";
      composeDocId.value = "";
      composeDocList.value = [];
      workspaceView.value = "home";
      showWorkspaceCreate.value = false;
      connectionCount.value = 0;
    }

    async function loadDocumentDetail(docId) {
      if (!docId) return;
      loadingDocument.value = true;
      try {
        const doc = await api(`/api/documents/${docId}`);
        state.documents = state.documents.map(item => (
          item.id === docId ? { ...item, ...doc } : item
        ));
      } catch (err) {
        toast(`문서 상세 조회 실패: ${err.message}`, "err");
      } finally {
        loadingDocument.value = false;
      }
    }

    async function selectDocument(docId) {
      state.selectedDocumentId = docId;
      const found = state.documents.find(item => item.id === docId);
      if (!found || !found.body) {
        await loadDocumentDetail(docId);
      }
    }

    async function loadWorkspaceDetail(id) {
      state.selectedWorkspaceId = id;
      loadingDocuments.value = true;
      try {
        const ws = await api(`/api/workspaces/${id}`);
        state.workspaces = state.workspaces.map(item => (
          item.id === id ? { ...item, ...ws } : item
        ));
        state.documents = toArr(ws?.documents);
        composeDocList.value = [...state.documents];
        if (state.documents.length) {
          const nextId = state.selectedDocumentId && state.documents.some(item => item.id === state.selectedDocumentId)
            ? state.selectedDocumentId
            : state.documents[0].id;
          composeDocId.value = nextId;
          await selectDocument(nextId);
        } else {
          state.selectedDocumentId = null;
          composeDocId.value = "";
        }
      } catch (err) {
        toast(`워크스페이스 로드 실패: ${err.message}`, "err");
        state.documents = [];
      } finally {
        loadingDocuments.value = false;
      }
    }

    async function loadWorkspaces(preferredId = null) {
      if (workspacesInflight) return workspacesInflight;
      workspacesInflight = (async () => {
        loadingWs.value = true;
        try {
          const data = await api("/api/workspaces");
          state.workspaces = toArr(data);
          const nextId = preferredId
            || (state.selectedWorkspaceId && state.workspaces.some(item => item.id === state.selectedWorkspaceId)
              ? state.selectedWorkspaceId
              : state.workspaces[0]?.id);
          if (nextId) {
            await selectWorkspace(nextId);
          } else {
            state.selectedWorkspaceId = null;
            state.selectedDocumentId = null;
            state.documents = [];
            composeWsId.value = "";
            composeDocId.value = "";
            composeDocList.value = [];
          }
        } catch (err) {
          toast(`워크스페이스 조회 실패: ${err.message}`, "err");
          state.workspaces = [];
        } finally {
          loadingWs.value = false;
          workspacesInflight = null;
        }
      })();
      return workspacesInflight;
    }

    async function selectWorkspace(id, section = "") {
      if (section) workspaceSection.value = section;
      await loadWorkspaceDetail(id);
      composeWsId.value = id;
      composeDocList.value = [...state.documents];
      if (!state.documents.length) {
        composeDocId.value = "";
      } else if (!state.documents.some(item => item.id === Number(composeDocId.value))) {
        composeDocId.value = state.documents[0].id;
      }
    }

    async function goDocuments(workspaceId) {
      await openWorkspace(workspaceId, "documents");
      navigate("workspaces");
    }

    async function goCompose(doc) {
      if (state.selectedWorkspaceId && state.selectedWorkspaceId !== doc.workspace_id) {
        await openWorkspace(doc.workspace_id, "chat");
      }
      await selectDocument(doc.id);
      composeWsId.value = state.selectedWorkspaceId || doc.workspace_id || "";
      composeDocList.value = [...state.documents];
      composeDocId.value = doc.id;
      composeMsg.value = `Hello from ${documentLabel(doc)}`;
      workspaceSection.value = "chat";
      workspaceView.value = "detail";
      navigate("workspaces");
    }

    async function onWsChange() {
      composeDocId.value = "";
      composeDocList.value = [];
      if (!composeWsId.value) return;
      try {
        const ws = await api(`/api/workspaces/${composeWsId.value}`);
        composeDocList.value = toArr(ws?.documents);
        if (composeDocList.value.length) composeDocId.value = composeDocList.value[0].id;
      } catch (err) {
        toast(`문서 목록 실패: ${err.message}`, "err");
      }
    }

    const canSend = computed(() =>
      Boolean(composeWsId.value && composeDocId.value && composeMsg.value.trim())
    );

    async function createWorkspace() {
      const name = newWorkspaceName.value.trim();
      if (!name) {
        toast("워크스페이스 이름을 입력하세요.", "err");
        return;
      }
      creatingWorkspace.value = true;
      try {
        const ws = await api("/api/workspaces", {
          method: "POST",
          body: JSON.stringify({
            name,
            description: newWorkspaceDescription.value.trim(),
          }),
        });
        newWorkspaceName.value = "";
        newWorkspaceDescription.value = "";
        toast("워크스페이스를 만들었습니다.", "ok");
        await loadWorkspaces(ws?.id || null);
        workspaceView.value = "detail";
        showWorkspaceCreate.value = false;
      } catch (err) {
        toast(`워크스페이스 생성 실패: ${err.message}`, "err");
      } finally {
        creatingWorkspace.value = false;
      }
    }

    function onWorkspaceCreateKeyup(event) {
      if (event?.key === "Enter") void createWorkspace();
    }

    async function deleteSelectedWorkspace() {
      const ws = selectedWorkspace.value;
      if (!ws?.id) return;
      if (!window.confirm(`'${workspaceLabel(ws)}' 워크스페이스를 삭제할까요?`)) return;
      deletingWorkspace.value = true;
      try {
        await api(`/api/workspaces/${ws.id}`, { method: "DELETE" });
        toast("워크스페이스를 제거했습니다.", "ok");
        const remaining = state.workspaces.filter(item => item.id !== ws.id);
        const nextId = remaining[0]?.id || null;
        state.workspaces = remaining;
        if (nextId) {
          await loadWorkspaces(nextId);
          workspaceView.value = "home";
        } else {
          state.selectedWorkspaceId = null;
          state.selectedDocumentId = null;
          state.documents = [];
          composeWsId.value = "";
          composeDocId.value = "";
          composeDocList.value = [];
          workspaceView.value = "home";
        }
      } catch (err) {
        toast(`워크스페이스 삭제 실패: ${err.message}`, "err");
      } finally {
        deletingWorkspace.value = false;
      }
    }

    async function createWorkspaceDocument() {
      if (!state.selectedWorkspaceId) return;
      const title = newDocumentTitle.value.trim();
      if (!title) {
        toast("문서 제목을 입력하세요.", "err");
        return;
      }
      creatingDocument.value = true;
      try {
        const doc = await api(`/api/workspaces/${state.selectedWorkspaceId}/documents`, {
          method: "POST",
          body: JSON.stringify({
            title,
            body: newDocumentBody.value.trim(),
          }),
        });
        newDocumentTitle.value = "";
        newDocumentBody.value = "";
        toast("문서를 추가했습니다.", "ok");
        await loadWorkspaceDetail(state.selectedWorkspaceId);
        await selectDocument(doc?.id || state.selectedDocumentId);
        workspaceSection.value = "documents";
      } catch (err) {
        toast(`문서 추가 실패: ${err.message}`, "err");
      } finally {
        creatingDocument.value = false;
      }
    }

    function onWorkspaceDocumentKeyup(event) {
      if (event?.key === "Enter") void createWorkspaceDocument();
    }

    async function uploadDocumentFile(event) {
      const files = toArr(event?.target?.files);
      if (!files.length || !state.selectedWorkspaceId) return;
      creatingDocument.value = true;
      try {
        for (const file of files) {
          const text = typeof file.text === "function" ? await file.text() : "";
          await api(`/api/workspaces/${state.selectedWorkspaceId}/documents`, {
            method: "POST",
            body: JSON.stringify({
              title: file.name,
              body: text,
            }),
          });
        }
        toast("문서 업로드를 반영했습니다.", "ok");
        await loadWorkspaceDetail(state.selectedWorkspaceId);
      } catch (err) {
        toast(`문서 업로드 실패: ${err.message}`, "err");
      } finally {
        creatingDocument.value = false;
        if (event?.target) event.target.value = "";
      }
    }

    async function uploadWorkspaceFiles(event) {
      const files = toArr(event?.target?.files);
      if (!files.length || !state.selectedWorkspaceId) return;
      uploadingFiles.value = true;
      try {
        for (const file of files) {
          await api(`/api/workspaces/${state.selectedWorkspaceId}/files`, {
            method: "POST",
            body: JSON.stringify({
              name: file.name,
              size: file.size,
              mime_type: file.type || "application/octet-stream",
            }),
          });
        }
        toast("파일 메타데이터를 추가했습니다.", "ok");
        await loadWorkspaceDetail(state.selectedWorkspaceId);
        workspaceSection.value = "files";
      } catch (err) {
        toast(`파일 업로드 실패: ${err.message}`, "err");
      } finally {
        uploadingFiles.value = false;
        if (event?.target) event.target.value = "";
      }
    }

    async function sendMessage() {
      if (!canSend.value) return;
      sending.value = true;
      sendResult.value = { text: "", cls: "info" };
      const payload = {
        workspace_id: composeWsId.value,
        document_id: composeDocId.value,
        message: composeMsg.value.trim(),
      };
      try {
        const result = await api("/api/messages", {
          method: "POST",
          body: JSON.stringify(payload),
        });
        addWsMsg("out", result);
        sendResult.value = { text: "전송 성공", cls: "ok" };
        toast("메시지 전송 성공", "ok");
        sentHistory.value.unshift({
          requestId: result?.request_id || "",
          time: new Date().toLocaleTimeString("ko-KR"),
          ok: true,
          wsId: payload.workspace_id,
          docId: payload.document_id,
          msg: payload.message,
        });
        if (sentHistory.value.length > 20) sentHistory.value.pop();
        composeMsg.value = "";
        void refreshEvents();
      } catch (err) {
        sendResult.value = { text: `전송 실패: ${err.status || err.message}`, cls: "err" };
        toast(`전송 실패: ${err.message}`, "err");
        sentHistory.value.unshift({
          time: new Date().toLocaleTimeString("ko-KR"),
          ok: false,
          wsId: payload.workspace_id,
          docId: payload.document_id,
          msg: payload.message,
        });
        if (sentHistory.value.length > 20) sentHistory.value.pop();
      } finally {
        sending.value = false;
      }
    }

    function clearCompose() {
      composeMsg.value = "";
      sendResult.value = { text: "", cls: "info" };
    }

    function clearMonitor() {
      state.traceEvents = [];
      eventCursorMs.value = 0;
      selectedFlowId.value = "";
      flowPinned.value = false;
      wsMessages.value = [];
      httpStatus.value = "idle";
    }

    function addWsMsg(type, text) {
      const payload = safeJson(text);
      const entry = {
        type,
        text: previewWsPayload(payload || text),
        time: new Date().toLocaleTimeString("ko-KR"),
        payload,
        requestId: payload?.request_id || "",
        workspaceId: Number(payload?.workspace_id || 0),
        documentId: Number(payload?.document_id || 0),
        actor: payload?.from || payload?.service || (type === "out" ? "me" : "team"),
      };
      if (entry.requestId) {
        const existing = wsMessages.value.findIndex(item => item.requestId === entry.requestId);
        if (existing >= 0) wsMessages.value.splice(existing, 1);
      }
      wsMessages.value.unshift(entry);
      if (wsMessages.value.length > 120) wsMessages.value.pop();
    }

    function connectWs() {
      const protocol = location.protocol === "https:" ? "wss:" : "ws:";
      wsStatus.value = "connecting";
      try {
        const ws = new WebSocket(`${protocol}//${location.host}/ws`);
        wsRef = ws;
        ws.addEventListener("open", () => {
          wsStatus.value = "open";
          addWsMsg("sys", "WebSocket 연결됨 (/ws)");
          void refreshConnections();
        });
        ws.addEventListener("message", event => {
          addWsMsg("in", event.data);
          void refreshEvents();
          void refreshConnections();
        });
        ws.addEventListener("close", () => {
          wsStatus.value = "closed";
          addWsMsg("sys", "WebSocket 종료됨");
          void refreshConnections();
          if (!document.hidden) setTimeout(connectWs, 2000);
        });
        ws.addEventListener("error", () => {
          wsStatus.value = "error";
          addWsMsg("sys", "WebSocket 오류");
        });
      } catch {
        wsStatus.value = "error";
      }
    }

    const requestFlows = computed(() => deriveRequestFlows(state.traceEvents));

    watch(requestFlows, flows => {
      if (!flows.length) {
        selectedFlowId.value = "";
        return;
      }
      const stillExists = flows.some(flow => flow.id === selectedFlowId.value);
      if (!stillExists || !flowPinned.value) {
        selectedFlowId.value = flows[0].id;
      }
    }, { immediate: true });

    const selectedFlow = computed(() => (
      requestFlows.value.find(flow => flow.id === selectedFlowId.value) || null
    ));

    function selectFlow(flowId) {
      selectedFlowId.value = flowId;
      flowPinned.value = true;
      navigate("architecture");
    }

    function followLatest() {
      flowPinned.value = false;
      if (requestFlows.value.length) {
        selectedFlowId.value = requestFlows.value[0].id;
      }
    }

    const selectedWorkspace = computed(() => (
      state.workspaces.find(item => item.id === state.selectedWorkspaceId) || null
    ));
    const selectedWorkspaceFiles = computed(() => toArr(selectedWorkspace.value?.files));
    const selectedDocument = computed(() => (
      state.documents.find(item => item.id === state.selectedDocumentId) || null
    ));
    const selectedWsName = computed(() => workspaceLabel(selectedWorkspace.value));
    const selectedDocName = computed(() => documentLabel(selectedDocument.value));
    const selectedDocBody = computed(() => {
      const doc = selectedDocument.value;
      return doc?.body || doc?.content || "문서 본문이 아직 로드되지 않았습니다.";
    });
    const selectedDocumentMeta = computed(() => {
      const doc = selectedDocument.value;
      if (!doc) return "선택된 문서 없음";
      return `ID ${doc.id} · workspace ${doc.workspace_id || state.selectedWorkspaceId}`;
    });

    const topSummary = computed(() => [
      { label: "워크스페이스", value: String(state.workspaces.length) },
      { label: "문서", value: String(state.documents.length) },
      { label: "요청 흐름", value: String(requestFlows.value.length) },
      { label: "WS 연결", value: String(connectionCount.value) },
    ]);

    const serviceCounts = computed(() => {
      const counts = new Map();
      for (const event of state.traceEvents) {
        const service = event.service || "unknown";
        counts.set(service, (counts.get(service) || 0) + 1);
      }
      return Object.keys(SERVICE_COLORS).map(name => ({
        name,
        count: counts.get(name) || 0,
      }));
    });

    const rawEvents = computed(() => [...state.traceEvents].slice(-60).reverse());
    const workspaceChatFeed = computed(() => {
      const wsId = Number(state.selectedWorkspaceId || 0);
      if (!wsId) return [];
      return wsMessages.value.filter(item =>
        item.type !== "sys" && Number(item.workspaceId || 0) === wsId
      );
    });
    const workspaceHeroStats = computed(() => {
      const ws = selectedWorkspace.value;
      if (!ws) return [];
      return [
        {
          label: "문서",
          value: String(ws.document_count ?? toArr(ws.documents).length),
        },
        {
          label: "파일",
          value: String(ws.file_count ?? toArr(ws.files).length),
        },
        {
          label: "대화",
          value: String(workspaceChatFeed.value.length),
        },
        {
          label: "연결 상태",
          value: wsStatus.value === "open" ? "정상" : "확인 필요",
        },
      ];
    });

    const boardState = computed(() => {
      const activeNodes = new Set();
      const activeEdges = new Set();
      const liveNodes = new Set();
      const liveEdges = new Set();

      if (selectedFlow.value) {
        selectedFlow.value.activeNodes.forEach(node => activeNodes.add(node));
        selectedFlow.value.activeEdges.forEach(edge => activeEdges.add(edge));
      }

      if (wsStatus.value === "open") {
        const livePath = [...FRONT_WS_PATH, "realtime_gateway"];
        livePath.forEach(node => liveNodes.add(node));
        chainToEdges(livePath).forEach(edge => liveEdges.add(edge));
      }

      return { activeNodes, activeEdges, liveNodes, liveEdges };
    });

    const boardLegend = computed(() => [
      { label: "Frontend Stack", color: FRONTEND_COLOR },
      { label: "Backend Services", color: BACKEND_COLOR },
      { label: "Runtime Stack", color: RUNTIME_COLOR },
    ]);

    const latestFlowPath = computed(() => {
      const flow = selectedFlow.value;
      if (!flow) return "선택된 요청이 없습니다.";
      return [...flow.frontendPath, ...flow.backendPath.slice(1), ...RUNTIME_PATH]
        .map(segment => ARCH_NODE_MAP[segment]?.label || segment)
        .join(" -> ");
    });

    const userInitial = computed(() => {
      const seed = state.user?.name || state.user?.username || state.user?.user_id || "U";
      return String(seed).charAt(0).toUpperCase();
    });

    const dozzleUrl = computed(() => `${location.protocol}//${location.hostname}:9999/`);

    function togglePanel(panel) {
      if (panel === "active") activeRequestOpen.value = !activeRequestOpen.value;
      if (panel === "recent") recentRequestsOpen.value = !recentRequestsOpen.value;
      if (panel === "ws") wsFeedOpen.value = !wsFeedOpen.value;
    }

    onMounted(async () => {
      await checkSession();
      await refreshEvents(true);
      await refreshConnections();
      eventTimer = setInterval(() => {
        if (!document.hidden) void refreshEvents();
      }, EVENT_POLL_MS);
      connectionTimer = setInterval(() => {
        if (!document.hidden) void refreshConnections();
      }, CONNECTION_POLL_MS);
      connectWs();
    });

    onUnmounted(() => {
      if (eventTimer) clearInterval(eventTimer);
      if (connectionTimer) clearInterval(connectionTimer);
      if (wsRef) wsRef.close();
    });

    return {
      activeRequestOpen,
      ARCH_EDGES: ARCH_EDGE_INFO,
      ARCH_NODES,
      boardLegend,
      boardState,
      canSend,
      clearCompose,
      clearMonitor,
      composeDocId,
      composeDocList,
      composeMsg,
      composeWsId,
      connectionCount,
      createWorkspace,
      createWorkspaceDocument,
      creatingDocument,
      creatingWorkspace,
      deleteSelectedWorkspace,
      deletingWorkspace,
      dozzleUrl,
      documentLabel,
      flowPinned,
      followLatest,
      fmtTime,
      formatBytes,
      goCompose,
      goDocuments,
      httpStatus,
      loadingDocument,
      loadingDocuments,
      loadingWs,
      loggingIn,
      login,
      loginPass,
      loginUser,
      logout,
      latestFlowPath,
      loadWorkspaces,
      navigate,
      newDocumentBody,
      newDocumentTitle,
      newWorkspaceDescription,
      newWorkspaceName,
      nodeTone,
      onWsChange,
      onWorkspaceCreateKeyup,
      onWorkspaceDocumentKeyup,
      page,
      rawEvents,
      recentRequestsOpen,
      refreshWorkspaceSurface,
      refreshEvents,
      refreshConnections,
      requestFlows,
      selectDocument,
      selectedDocument,
      selectedDocumentMeta,
      selectedDocBody,
      selectedDocName,
      selectFlow,
      selectedFlow,
      selectedWorkspace,
      selectedWorkspaceFiles,
      selectedWsName,
      selectWorkspace,
      sendMessage,
      sending,
      sendResult,
      sentHistory,
      serviceColor,
      serviceCounts,
      serviceTone,
      shortId,
      state,
      statusTone,
      topSummary,
      toasts,
      togglePanel,
      toggleWorkspaceCreate,
      transportTone,
      uploadDocumentFile,
      uploadingFiles,
      uploadWorkspaceFiles,
      userInitial,
      workspaceHeroStats,
      workspaceLabel,
      workspaceChatFeed,
      workspaceSection,
      workspaceView,
      wsMessages,
      wsFeedOpen,
      wsStatus,
      showWorkspaceCreate,
      openWorkspace,
      goWorkspaceHome,
      authMsg,
    };
  },
});

window.__serverwebMountedApp = app;
app.mount("#app");
