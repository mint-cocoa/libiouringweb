import { useEffect, useState } from "react";
import { Link, useParams } from "react-router-dom";
import Layout from "../components/Layout";
import Modal from "../components/Modal";
import {
  getWorkspace,
  createDocument,
  createFile,
} from "../api/api";
import { Workspace } from "../types";

export default function WorkspaceDetail() {
  const { id } = useParams<{ id: string }>();
  const workspaceId = Number(id);

  const [workspace, setWorkspace] = useState<Workspace | null>(null);
  const [showDocModal, setShowDocModal] = useState(false);
  const [showFileModal, setShowFileModal] = useState(false);

  // doc form
  const [docTitle, setDocTitle] = useState("");
  const [docBody, setDocBody] = useState("");
  const [docError, setDocError] = useState("");

  // file form
  const [fileName, setFileName] = useState("");
  const [fileMime, setFileMime] = useState("application/octet-stream");
  const [fileSize, setFileSize] = useState("");
  const [fileError, setFileError] = useState("");

  const load = () => getWorkspace(workspaceId).then(setWorkspace);

  useEffect(() => {
    load();
  }, [workspaceId]);

  const handleCreateDoc = async (e: React.FormEvent) => {
    e.preventDefault();
    if (!docTitle.trim()) return setDocError("Title is required");
    try {
      await createDocument(workspaceId, docTitle.trim(), docBody.trim() || undefined);
      setDocTitle("");
      setDocBody("");
      setShowDocModal(false);
      setDocError("");
      load();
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
      <div className="mx-auto max-w-4xl">
        <div className="mb-1 flex items-center gap-2 text-sm text-gray-400">
          <Link to="/" className="hover:text-blue-500">Workspaces</Link>
          <span>/</span>
          <span className="text-gray-600">{workspace.name}</span>
        </div>

        <div className="mb-6 flex items-center justify-between">
          <div>
            <h1 className="text-2xl font-bold text-gray-800">{workspace.name}</h1>
            {workspace.description && (
              <p className="text-sm text-gray-500 mt-1">{workspace.description}</p>
            )}
          </div>
        </div>

        {/* Documents */}
        <section className="mb-8">
          <div className="mb-3 flex items-center justify-between">
            <h2 className="text-lg font-semibold text-gray-700">Documents</h2>
            <button
              onClick={() => setShowDocModal(true)}
              className="rounded bg-blue-500 px-3 py-1 text-xs text-white hover:bg-blue-600"
            >
              + New Document
            </button>
          </div>
          <div className="space-y-2">
            {(workspace.documents ?? []).map((doc) => (
              <Link
                key={doc.id}
                to={`/workspaces/${workspaceId}/documents/${doc.id}`}
                className="flex items-center justify-between rounded border bg-white p-4 shadow-sm hover:bg-blue-50"
              >
                <span className="font-medium text-blue-600">{doc.title}</span>
                <span className="text-xs text-gray-400">→</span>
              </Link>
            ))}
            {(workspace.documents ?? []).length === 0 && (
              <p className="py-6 text-center text-sm text-gray-400">No documents yet.</p>
            )}
          </div>
        </section>

        {/* Files */}
        <section>
          <div className="mb-3 flex items-center justify-between">
            <h2 className="text-lg font-semibold text-gray-700">Files</h2>
            <button
              onClick={() => setShowFileModal(true)}
              className="rounded bg-green-500 px-3 py-1 text-xs text-white hover:bg-green-600"
            >
              + Add File
            </button>
          </div>
          <div className="space-y-2">
            {(workspace.files ?? []).map((f) => (
              <div
                key={f.id}
                className="flex items-center justify-between rounded border bg-white p-4 shadow-sm"
              >
                <div>
                  <span className="font-medium">{f.name}</span>
                  <span className="ml-3 text-xs text-gray-400">{f.mime_type}</span>
                </div>
                <span className="text-xs text-gray-400">
                  {(f.size / 1024).toFixed(1)} KB
                </span>
              </div>
            ))}
            {(workspace.files ?? []).length === 0 && (
              <p className="py-6 text-center text-sm text-gray-400">No files yet.</p>
            )}
          </div>
        </section>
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
