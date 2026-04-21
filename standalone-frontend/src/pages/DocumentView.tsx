import { Navigate, useParams } from "react-router-dom";

export default function DocumentView() {
  const { id: workspaceId, docId } = useParams<{
    id: string;
    docId: string;
  }>();

  if (!workspaceId || !docId) {
    return <Navigate to="/" replace />;
  }

  return (
    <Navigate
      to={`/workspaces/${workspaceId}?docId=${docId}`}
      replace
    />
  );
}
