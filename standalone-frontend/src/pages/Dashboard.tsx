import { useEffect, useState } from "react";
import { Link } from "react-router-dom";
import Layout from "../components/Layout";
import Modal from "../components/Modal";
import { getWorkspaces, createWorkspace, deleteWorkspace } from "../api/api";
import { Workspace } from "../types";

export default function Dashboard() {
  const [workspaces, setWorkspaces] = useState<Workspace[]>([]);
  const [showCreate, setShowCreate] = useState(false);
  const [name, setName] = useState("");
  const [description, setDescription] = useState("");
  const [error, setError] = useState("");

  const load = () => getWorkspaces().then(setWorkspaces);

  useEffect(() => {
    load();
  }, []);

  const handleCreate = async (e: React.FormEvent) => {
    e.preventDefault();
    if (!name.trim()) return setError("Name is required");
    try {
      await createWorkspace(name.trim(), description.trim() || undefined);
      setName("");
      setDescription("");
      setShowCreate(false);
      setError("");
      load();
    } catch {
      setError("Failed to create workspace");
    }
  };

  const handleDelete = async (id: number) => {
    if (!confirm("Delete this workspace?")) return;
    try {
      await deleteWorkspace(id);
      load();
    } catch {
      alert("Failed to delete workspace");
    }
  };

  return (
    <Layout>
      <div className="mx-auto max-w-4xl">
        <div className="mb-6 flex items-center justify-between">
          <h1 className="text-2xl font-bold text-gray-800">Workspaces</h1>
          <button
            onClick={() => setShowCreate(true)}
            className="rounded bg-blue-500 px-4 py-2 text-sm text-white hover:bg-blue-600"
          >
            + New Workspace
          </button>
        </div>

        <div className="grid grid-cols-1 gap-4 md:grid-cols-2">
          {workspaces.map((w) => (
            <div key={w.id} className="rounded border bg-white p-5 shadow-sm">
              <div className="flex items-start justify-between">
                <Link
                  to={`/workspaces/${w.id}`}
                  className="text-lg font-semibold text-blue-600 hover:underline"
                >
                  {w.name}
                </Link>
                <button
                  onClick={() => handleDelete(w.id)}
                  className="ml-2 text-xs text-red-400 hover:text-red-600"
                >
                  Delete
                </button>
              </div>
              {w.description && (
                <p className="mt-1 text-sm text-gray-500">{w.description}</p>
              )}
              <div className="mt-3 flex gap-4 text-xs text-gray-400">
                <span>{w.document_count} docs</span>
                <span>{w.file_count} files</span>
              </div>
            </div>
          ))}
          {workspaces.length === 0 && (
            <p className="col-span-2 py-12 text-center text-gray-400">
              No workspaces yet. Create one to get started.
            </p>
          )}
        </div>
      </div>

      {showCreate && (
        <Modal title="New Workspace" onClose={() => setShowCreate(false)}>
          <form onSubmit={handleCreate} className="space-y-4">
            {error && <p className="text-sm text-red-500">{error}</p>}
            <div>
              <label className="mb-1 block text-sm font-medium">Name *</label>
              <input
                value={name}
                onChange={(e) => setName(e.target.value)}
                className="w-full rounded border px-3 py-2 text-sm focus:outline-none focus:ring-2 focus:ring-blue-400"
              />
            </div>
            <div>
              <label className="mb-1 block text-sm font-medium">
                Description
              </label>
              <textarea
                value={description}
                onChange={(e) => setDescription(e.target.value)}
                rows={3}
                className="w-full rounded border px-3 py-2 text-sm focus:outline-none focus:ring-2 focus:ring-blue-400"
              />
            </div>
            <div className="flex justify-end gap-2">
              <button
                type="button"
                onClick={() => setShowCreate(false)}
                className="rounded border px-4 py-2 text-sm hover:bg-gray-50"
              >
                Cancel
              </button>
              <button
                type="submit"
                className="rounded bg-blue-500 px-4 py-2 text-sm text-white hover:bg-blue-600"
              >
                Create
              </button>
            </div>
          </form>
        </Modal>
      )}
    </Layout>
  );
}
