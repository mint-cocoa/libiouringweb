export interface User {
  id: string;
  name: string;
  email: string;
}

export interface Workspace {
  id: number;
  name: string;
  description?: string;
  document_count: number;
  file_count: number;
  documents?: Document[];
  files?: FileData[];
}

export interface Document {
  id: number;
  title: string;
  workspace_id: number;
  body?: string;
}

export interface FileData {
  id: number;
  workspace_id: number;
  name: string;
  mime_type: string;
  size: number;
}

export interface Message {
  workspace_id: number;
  document_id: number;
  message: string;
  request_id?: string;
  service?: string;
  from?: string;
  ts?: number;
}

export interface TraceEvent {
  request_id: string;
  timestamp_ms: number;
  service: string;
  layer?: string;
  component?: string;
  event?: string;
  action: string;
  from?: string;
  to?: string;
  path?: string;
  method?: string;
  status?: number;
  details?: string;
  origin?: string;
}
