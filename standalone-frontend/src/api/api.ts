import { apiClient } from "./client";
import { Workspace, Document, FileData } from "../types";

// --- Workspaces ---
export const getWorkspaces = () =>
  apiClient.get<Workspace[]>("/api/workspaces").then((r) => r.data);

export const getWorkspace = (id: number) =>
  apiClient.get<Workspace>(`/api/workspaces/${id}`).then((r) => r.data);

export const createWorkspace = (name: string, description?: string) =>
  apiClient
    .post<Workspace>("/api/workspaces", { name, description })
    .then((r) => r.data);

export const deleteWorkspace = (id: number) =>
  apiClient.delete(`/api/workspaces/${id}`).then((r) => r.data);

// --- Documents ---
export const getDocuments = () =>
  apiClient.get<Document[]>("/api/documents").then((r) => r.data);

export const getDocument = (id: number) =>
  apiClient.get<Document>(`/api/documents/${id}`).then((r) => r.data);

export const createDocument = (
  workspaceId: number,
  title: string,
  body?: string,
) =>
  apiClient
    .post<Document>(`/api/workspaces/${workspaceId}/documents`, {
      title,
      body,
    })
    .then((r) => r.data);

// --- Files ---
export const createFile = (
  workspaceId: number,
  name: string,
  mime_type?: string,
  size?: number,
) =>
  apiClient
    .post<FileData>(`/api/workspaces/${workspaceId}/files`, {
      name,
      mime_type,
      size,
    })
    .then((r) => r.data);

// --- Messages ---
export const postMessage = (
  workspace_id: number,
  document_id: number,
  message: string,
) =>
  apiClient
    .post("/api/messages", { workspace_id, document_id, message })
    .then((r) => r.data);

// --- Connections ---
export const getConnections = () =>
  apiClient.get<{ connections: number }>("/api/connections").then((r) => r.data);
