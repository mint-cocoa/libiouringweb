import { useEffect, useRef, useState, useCallback } from "react";
import { Link, useParams } from "react-router-dom";
import Layout from "../components/Layout";
import { getDocument, postMessage, getConnections } from "../api/api";
import { useWebSocket, WsMessage } from "../hooks/useWebSocket";
import { Document, Message } from "../types";

export default function DocumentView() {
  const { id: workspaceId, docId } = useParams<{
    id: string;
    docId: string;
  }>();
  const wsId = Number(workspaceId);
  const dId = Number(docId);

  const [doc, setDoc] = useState<Document | null>(null);
  const [messages, setMessages] = useState<Message[]>([]);
  const [input, setInput] = useState("");
  const [sending, setSending] = useState(false);
  const [connections, setConnections] = useState<number>(0);
  const bottomRef = useRef<HTMLDivElement>(null);

  useEffect(() => {
    getDocument(dId).then(setDoc);
  }, [dId]);

  // Poll connection count every 5s
  useEffect(() => {
    const tick = () => getConnections().then((r) => setConnections(r.connections));
    tick();
    const id = setInterval(tick, 5000);
    return () => clearInterval(id);
  }, []);

  // Scroll to bottom on new messages
  useEffect(() => {
    bottomRef.current?.scrollIntoView({ behavior: "smooth" });
  }, [messages]);

  const handleWsMessage = useCallback((msg: WsMessage) => {
    if (msg.workspace_id === wsId && msg.document_id === dId) {
      setMessages((prev) => [...prev, msg as Message]);
    }
  }, [wsId, dId]);

  useWebSocket(handleWsMessage);

  const handleSend = async (e: React.FormEvent) => {
    e.preventDefault();
    if (!input.trim() || sending) return;
    setSending(true);
    try {
      await postMessage(wsId, dId, input.trim());
      setInput("");
    } finally {
      setSending(false);
    }
  };

  if (!doc) {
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
      <div className="mx-auto flex h-full max-w-4xl flex-col">
        {/* Breadcrumb */}
        <div className="mb-1 flex items-center gap-2 text-sm text-gray-400">
          <Link to="/" className="hover:text-blue-500">Workspaces</Link>
          <span>/</span>
          <Link to={`/workspaces/${wsId}`} className="hover:text-blue-500">
            Workspace {wsId}
          </Link>
          <span>/</span>
          <span className="text-gray-600">{doc.title}</span>
        </div>

        {/* Doc header */}
        <div className="mb-4 flex items-center justify-between">
          <h1 className="text-2xl font-bold text-gray-800">{doc.title}</h1>
          <span className="text-xs text-gray-400">
            {connections} connected
          </span>
        </div>

        {/* Doc body */}
        {doc.body && (
          <div className="mb-4 rounded border bg-white p-4 text-sm text-gray-700 shadow-sm">
            {doc.body}
          </div>
        )}

        {/* Chat */}
        <div className="flex flex-1 flex-col rounded border bg-white shadow-sm overflow-hidden">
          <div className="border-b px-4 py-2 text-xs font-semibold uppercase tracking-wide text-gray-500">
            Messages
          </div>
          <div className="flex-1 overflow-y-auto p-4 space-y-3">
            {messages.length === 0 && (
              <p className="text-center text-sm text-gray-400 py-8">
                No messages yet. Send one below.
              </p>
            )}
            {messages.map((m, i) => {
              const isSelf = m.from === "app_api";
              return (
                <div key={i} className={`flex ${isSelf ? "justify-end" : "justify-start"}`}>
                  <div
                    className={`max-w-sm rounded-lg px-4 py-2 text-sm shadow-sm ${
                      isSelf
                        ? "bg-blue-500 text-white"
                        : "bg-gray-100 text-gray-800"
                    }`}
                  >
                    {!isSelf && (
                      <div className="mb-1 text-xs font-semibold text-gray-500">
                        {m.from}
                      </div>
                    )}
                    <p>{m.message}</p>
                    {m.ts && (
                      <div className={`mt-1 text-xs ${isSelf ? "text-blue-100" : "text-gray-400"}`}>
                        {new Date(m.ts).toLocaleTimeString()}
                      </div>
                    )}
                  </div>
                </div>
              );
            })}
            <div ref={bottomRef} />
          </div>
          <form onSubmit={handleSend} className="flex gap-2 border-t p-3">
            <input
              value={input}
              onChange={(e) => setInput(e.target.value)}
              placeholder="Type a message..."
              className="flex-1 rounded border px-3 py-2 text-sm focus:outline-none focus:ring-2 focus:ring-blue-400"
            />
            <button
              type="submit"
              disabled={sending}
              className="rounded bg-blue-500 px-4 py-2 text-sm text-white hover:bg-blue-600 disabled:opacity-50"
            >
              Send
            </button>
          </form>
        </div>
      </div>
    </Layout>
  );
}
