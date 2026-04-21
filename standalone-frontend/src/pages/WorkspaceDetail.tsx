import { useCallback, useEffect, useRef, useState } from "react";
import { Link, useParams, useSearchParams } from "react-router-dom";
import Layout from "../components/Layout";
import Modal from "../components/Modal";
import {
  getWorkspace,
  createDocument,
  createFile,
  getConnections,
  postMessage,
} from "../api/api";
import { useWebSocket, WsMessage } from "../hooks/useWebSocket";
import { Document, Message, Workspace } from "../types";

export default function WorkspaceDetail() {
  const { id } = useParams<{ id: string }>();
  const workspaceId = Number(id);
  const [searchParams, setSearchParams] = useSearchParams();

  const [workspace, setWorkspace] = useState<Workspace | null>(null);
  const [showDocModal, setShowDocModal] = useState(false);
  const [showFileModal, setShowFileModal] = useState(false);
  const [messagesByDocument, setMessagesByDocument] = useState<
    Record<number, Message[]>
  >({});
  const [chatInput, setChatInput] = useState("");
  const [sending, setSending] = useState(false);
  const [connections, setConnections] = useState(0);
  const bottomRef = useRef<HTMLDivElement>(null);

  // doc form
  const [docTitle, setDocTitle] = useState("");
  const [docBody, setDocBody] = useState("");
  const [docError, setDocError] = useState("");

  // file form
  const [fileName, setFileName] = useState("");
  const [fileMime, setFileMime] = useState("application/octet-stream");
  const [fileSize, setFileSize] = useState("");
  const [fileError, setFileError] = useState("");

  const selectedDocId = Number(searchParams.get("docId"));

  const load = () => getWorkspace(workspaceId).then(setWorkspace);

  useEffect(() => {
    load();
  }, [workspaceId]);

  useEffect(() => {
    const tick = () =>
      getConnections().then((res) => setConnections(res.connections));
    tick();
    const intervalId = setInterval(tick, 5000);
    return () => clearInterval(intervalId);
  }, []);

  useEffect(() => {
    bottomRef.current?.scrollIntoView({ behavior: "smooth" });
  }, [selectedDocId, messagesByDocument]);

  useEffect(() => {
    const documents = workspace?.documents ?? [];
    if (documents.length === 0) return;
    const hasSelected = documents.some((doc) => doc.id === selectedDocId);
    if (hasSelected) return;
    setSearchParams({ docId: String(documents[0].id) }, { replace: true });
  }, [workspace, selectedDocId, setSearchParams]);

  const handleWsMessage = useCallback(
    (msg: WsMessage) => {
      if (msg.workspace_id !== workspaceId || !msg.document_id) return;
      setMessagesByDocument((prev) => ({
        ...prev,
        [msg.document_id]: [...(prev[msg.document_id] ?? []), msg as Message],
      }));
    },
    [workspaceId],
  );

  useWebSocket(handleWsMessage);

  const handleCreateDoc = async (e: React.FormEvent) => {
    e.preventDefault();
    if (!docTitle.trim()) return setDocError("Title is required");
    try {
      await createDocument(workspaceId, docTitle.trim(), docBody.trim() || undefined);
      setDocTitle("");
      setDocBody("");
      setShowDocModal(false);
      setDocError("");
      const nextWorkspace = await getWorkspace(workspaceId);
      setWorkspace(nextWorkspace);
      const createdDoc = nextWorkspace.documents?.[
        (nextWorkspace.documents?.length ?? 1) - 1
      ];
      if (createdDoc) {
        setSearchParams({ docId: String(createdDoc.id) });
      }
    } catch {
      setDocError("Failed to create document");
    }
  };

  const handleCreateFile = async (e: React.FormEvent) => {
    e.preventDefault();
    if (!fileName.trim()) return setFileError("Name is required");
    try {
      await createFile(
        workspaceId,
        fileName.trim(),
        fileMime || undefined,
        fileSize ? Number(fileSize) : undefined,
      );
      setFileName("");
      setFileMime("application/octet-stream");
      setFileSize("");
      setShowFileModal(false);
      setFileError("");
      load();
    } catch {
      setFileError("Failed to create file");
    }
  };

  const documents = workspace?.documents ?? [];
  const files = workspace?.files ?? [];
  const selectedDocument =
    documents.find((doc) => doc.id === selectedDocId) ?? null;
  const selectedMessages = selectedDocument
    ? messagesByDocument[selectedDocument.id] ?? []
    : [];

  const handleSend = async (e: React.FormEvent) => {
    e.preventDefault();
    if (!selectedDocument || !chatInput.trim() || sending) return;
    setSending(true);
    try {
      await postMessage(workspaceId, selectedDocument.id, chatInput.trim());
      setChatInput("");
    } finally {
      setSending(false);
    }
  };

  const renderMessageBubble = (message: Message, index: number) => {
    const isSelf = message.from === "app_api";
    return (
      <div
        key={`${message.document_id}-${message.ts ?? index}-${index}`}
        className={`flex ${isSelf ? "justify-end" : "justify-start"}`}
      >
        <div
          className={`max-w-xl rounded-2xl px-4 py-3 text-sm shadow-sm ${
            isSelf
              ? "bg-blue-600 text-white"
              : "border border-gray-200 bg-white text-gray-800"
          }`}
        >
          {!isSelf && (
            <div className="mb-1 text-xs font-semibold uppercase tracking-wide text-gray-400">
              {message.from || "system"}
            </div>
          )}
          <p className="whitespace-pre-wrap leading-6">{message.message}</p>
          {message.ts && (
            <div
              className={`mt-2 text-xs ${
                isSelf ? "text-blue-100" : "text-gray-400"
              }`}
            >
              {new Date(message.ts).toLocaleTimeString()}
            </div>
          )}
        </div>
      </div>
    );
  };

  if (!workspace) {
    return (
      <Layout>
        <div className="flex h-full items-center justify-center text-gray-400">
          Loading...
        </div>
      </Layout>
    );
  }

  return (
    <Layout>
      <div className="mx-auto flex min-h-[calc(100vh-7.5rem)] max-w-7xl flex-col">
        <div className="mb-4 flex items-center gap-2 text-sm text-gray-400">
          <Link to="/" className="hover:text-blue-500">
            Workspaces
          </Link>
          <span>/</span>
          <span className="text-gray-600">{workspace.name}</span>
        </div>

        <div className="mb-6 flex items-end justify-between gap-4">
          <div>
            <h1 className="text-3xl font-bold tracking-tight text-gray-900">
              {workspace.name}
            </h1>
            {workspace.description && (
              <p className="mt-2 max-w-3xl text-sm leading-6 text-gray-500">
                {workspace.description}
              </p>
            )}
          </div>
          <div className="rounded-full border border-gray-200 bg-white px-4 py-2 text-xs font-semibold uppercase tracking-wide text-gray-500 shadow-sm">
            {connections} active connection{connections === 1 ? "" : "s"}
          </div>
        </div>

        <div className="grid flex-1 gap-6 lg:grid-cols-[320px_minmax(0,1fr)]">
          <aside className="rounded-3xl border border-gray-200 bg-white p-5 shadow-sm">
            <div className="mb-6">
              <div className="mb-3 flex items-center justify-between">
                <h2 className="text-sm font-semibold uppercase tracking-[0.24em] text-gray-400">
                  Documents
                </h2>
                <button
                  onClick={() => setShowDocModal(true)}
                  className="rounded-full bg-blue-600 px-3 py-1.5 text-xs font-semibold text-white hover:bg-blue-700"
                >
                  + New
                </button>
              </div>

              <div className="space-y-2">
                {documents.map((doc: Document) => {
                  const isActive = doc.id === selectedDocument?.id;
                  return (
                    <button
                      key={doc.id}
                      type="button"
                      onClick={() =>
                        setSearchParams({ docId: String(doc.id) })
                      }
                      className={`w-full rounded-2xl border px-4 py-3 text-left transition ${
                        isActive
                          ? "border-blue-200 bg-blue-50 shadow-sm"
                          : "border-gray-200 bg-gray-50 hover:border-blue-200 hover:bg-blue-50/60"
                      }`}
                    >
                      <div className="text-sm font-semibold text-gray-900">
                        {doc.title}
                      </div>
                      <div className="mt-1 text-xs text-gray-400">
                        Conversation enabled
                      </div>
                    </button>
                  );
                })}
                {documents.length === 0 && (
                  <div className="rounded-2xl border border-dashed border-gray-200 bg-gray-50 px-4 py-6 text-center text-sm text-gray-400">
                    No documents yet.
                  </div>
                )}
              </div>
            </div>

            <div>
              <div className="mb-3 flex items-center justify-between">
                <h2 className="text-sm font-semibold uppercase tracking-[0.24em] text-gray-400">
                  Files
                </h2>
                <button
                  onClick={() => setShowFileModal(true)}
                  className="rounded-full bg-emerald-600 px-3 py-1.5 text-xs font-semibold text-white hover:bg-emerald-700"
                >
                  + Add
                </button>
              </div>

              <div className="space-y-2">
                {files.map((file) => (
                  <div
                    key={file.id}
                    className="rounded-2xl border border-gray-200 bg-gray-50 px-4 py-3"
                  >
                    <div className="truncate text-sm font-semibold text-gray-900">
                      {file.name}
                    </div>
                    <div className="mt-1 text-xs text-gray-400">
                      {file.mime_type}
                    </div>
                    <div className="mt-2 text-xs font-medium text-gray-500">
                      {(file.size / 1024).toFixed(1)} KB
                    </div>
                  </div>
                ))}
                {files.length === 0 && (
                  <div className="rounded-2xl border border-dashed border-gray-200 bg-gray-50 px-4 py-6 text-center text-sm text-gray-400">
                    No files yet.
                  </div>
                )}
              </div>
            </div>
          </aside>

          <section className="flex min-h-[40rem] flex-col overflow-hidden rounded-3xl border border-gray-200 bg-white shadow-sm">
            {selectedDocument ? (
              <>
                <div className="border-b border-gray-200 px-6 py-5">
                  <div className="flex items-start justify-between gap-4">
                    <div>
                      <div className="text-xs font-semibold uppercase tracking-[0.28em] text-blue-500">
                        Chat
                      </div>
                      <h2 className="mt-2 text-2xl font-semibold text-gray-900">
                        {selectedDocument.title}
                      </h2>
                    </div>
                    <Link
                      to={`/workspaces/${workspaceId}/documents/${selectedDocument.id}`}
                      className="rounded-full border border-gray-200 px-4 py-2 text-sm font-medium text-gray-600 hover:border-blue-200 hover:text-blue-600"
                    >
                      Direct link
                    </Link>
                  </div>
                  <div className="mt-4 rounded-2xl bg-gray-50 p-4 text-sm leading-6 text-gray-600">
                    {selectedDocument.body?.trim() ||
                      "No document body yet. Start the conversation and use this area as working context."}
                  </div>
                </div>

                <div className="flex flex-1 flex-col bg-gray-50/70">
                  <div className="flex-1 space-y-4 overflow-y-auto px-6 py-6">
                    {selectedMessages.length === 0 && (
                      <div className="rounded-2xl border border-dashed border-gray-200 bg-white px-6 py-10 text-center text-sm text-gray-400">
                        No messages yet. Start chatting in the center panel.
                      </div>
                    )}
                    {selectedMessages.map(renderMessageBubble)}
                    <div ref={bottomRef} />
                  </div>

                  <form
                    onSubmit={handleSend}
                    className="border-t border-gray-200 bg-white p-4"
                  >
                    <div className="flex items-end gap-3">
                      <textarea
                        value={chatInput}
                        onChange={(e) => setChatInput(e.target.value)}
                        placeholder={`Message ${selectedDocument.title}...`}
                        rows={3}
                        className="min-h-[5.5rem] flex-1 resize-none rounded-2xl border border-gray-200 px-4 py-3 text-sm leading-6 text-gray-700 focus:border-blue-300 focus:outline-none focus:ring-4 focus:ring-blue-100"
                      />
                      <button
                        type="submit"
                        disabled={sending || !chatInput.trim()}
                        className="rounded-2xl bg-blue-600 px-5 py-3 text-sm font-semibold text-white hover:bg-blue-700 disabled:cursor-not-allowed disabled:opacity-50"
                      >
                        {sending ? "Sending..." : "Send"}
                      </button>
                    </div>
                  </form>
                </div>
              </>
            ) : (
              <div className="flex flex-1 items-center justify-center px-6 text-center">
                <div className="max-w-md">
                  <div className="text-xs font-semibold uppercase tracking-[0.28em] text-gray-400">
                    Workspace Chat
                  </div>
                  <h2 className="mt-3 text-2xl font-semibold text-gray-900">
                    Select a document to start the conversation
                  </h2>
                  <p className="mt-3 text-sm leading-6 text-gray-500">
                    Documents and files stay visible on the left, and the center
                    panel becomes the active chat area for the selected
                    document.
                  </p>
                </div>
              </div>
            )}
          </section>
        </div>
      </div>

      {showDocModal && (
        <Modal title="New Document" onClose={() => setShowDocModal(false)}>
          <form onSubmit={handleCreateDoc} className="space-y-4">
            {docError && <p className="text-sm text-red-500">{docError}</p>}
            <div>
              <label className="mb-1 block text-sm font-medium">Title *</label>
              <input
                value={docTitle}
                onChange={(e) => setDocTitle(e.target.value)}
                className="w-full rounded border px-3 py-2 text-sm focus:outline-none focus:ring-2 focus:ring-blue-400"
              />
            </div>
            <div>
              <label className="mb-1 block text-sm font-medium">Body</label>
              <textarea
                value={docBody}
                onChange={(e) => setDocBody(e.target.value)}
                rows={4}
                className="w-full rounded border px-3 py-2 text-sm focus:outline-none focus:ring-2 focus:ring-blue-400"
              />
            </div>
            <div className="flex justify-end gap-2">
              <button type="button" onClick={() => setShowDocModal(false)} className="rounded border px-4 py-2 text-sm hover:bg-gray-50">Cancel</button>
              <button type="submit" className="rounded bg-blue-500 px-4 py-2 text-sm text-white hover:bg-blue-600">Create</button>
            </div>
          </form>
        </Modal>
      )}

      {showFileModal && (
        <Modal title="Add File" onClose={() => setShowFileModal(false)}>
          <form onSubmit={handleCreateFile} className="space-y-4">
            {fileError && <p className="text-sm text-red-500">{fileError}</p>}
            <div>
              <label className="mb-1 block text-sm font-medium">File Name *</label>
              <input
                value={fileName}
                onChange={(e) => setFileName(e.target.value)}
                className="w-full rounded border px-3 py-2 text-sm focus:outline-none focus:ring-2 focus:ring-blue-400"
              />
            </div>
            <div>
              <label className="mb-1 block text-sm font-medium">MIME Type</label>
              <input
                value={fileMime}
                onChange={(e) => setFileMime(e.target.value)}
                className="w-full rounded border px-3 py-2 text-sm focus:outline-none focus:ring-2 focus:ring-blue-400"
              />
            </div>
            <div>
              <label className="mb-1 block text-sm font-medium">Size (bytes)</label>
              <input
                type="number"
                value={fileSize}
                onChange={(e) => setFileSize(e.target.value)}
                className="w-full rounded border px-3 py-2 text-sm focus:outline-none focus:ring-2 focus:ring-blue-400"
              />
            </div>
            <div className="flex justify-end gap-2">
              <button type="button" onClick={() => setShowFileModal(false)} className="rounded border px-4 py-2 text-sm hover:bg-gray-50">Cancel</button>
              <button type="submit" className="rounded bg-green-500 px-4 py-2 text-sm text-white hover:bg-green-600">Add</button>
            </div>
          </form>
        </Modal>
      )}
    </Layout>
  );
}
