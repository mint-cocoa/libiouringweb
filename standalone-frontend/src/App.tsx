import { useEffect } from "react";
import { Routes, Route, Navigate } from "react-router-dom";
import { useAuthStore } from "./store/useAuthStore";
import Login from "./pages/Login";
import Dashboard from "./pages/Dashboard";
import WorkspaceDetail from "./pages/WorkspaceDetail";
import DocumentView from "./pages/DocumentView";
import EventViewer from "./pages/EventViewer";

function ProtectedRoute({ children }: { children: JSX.Element }) {
  const { isAuthenticated, isLoading, checkSession } = useAuthStore();

  useEffect(() => {
    if (!isAuthenticated) checkSession();
  }, [isAuthenticated, checkSession]);

  if (isLoading)
    return (
      <div className="flex h-screen items-center justify-center">
        Loading...
      </div>
    );

  if (!isAuthenticated && !isLoading) {
    return <Navigate to="/login" replace />;
  }

  return children;
}

export default function App() {
  const { checkSession } = useAuthStore();

  useEffect(() => {
    checkSession();
  }, [checkSession]);

  return (
    <Routes>
      <Route path="/login" element={<Login />} />
      <Route
        path="/"
        element={
          <ProtectedRoute>
            <Dashboard />
          </ProtectedRoute>
        }
      />
      <Route
        path="/workspaces/:id"
        element={
          <ProtectedRoute>
            <WorkspaceDetail />
          </ProtectedRoute>
        }
      />
      <Route
        path="/workspaces/:id/documents/:docId"
        element={
          <ProtectedRoute>
            <DocumentView />
          </ProtectedRoute>
        }
      />
      <Route
        path="/admin/events"
        element={
          <ProtectedRoute>
            <EventViewer />
          </ProtectedRoute>
        }
      />
    </Routes>
  );
}
