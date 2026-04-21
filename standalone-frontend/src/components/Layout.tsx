import { Link, useNavigate } from "react-router-dom";
import { useAuthStore } from "../store/useAuthStore";

export default function Layout({ children }: { children: React.ReactNode }) {
  const { user, logout } = useAuthStore();
  const navigate = useNavigate();

  const handleLogout = async () => {
    await logout();
    navigate("/login");
  };

  return (
    <div className="flex h-screen flex-col bg-gray-50">
      <header className="flex items-center justify-between bg-white px-6 py-3 shadow">
        <div className="flex items-center gap-6">
          <Link to="/" className="text-lg font-bold text-gray-800">
            LibIORingWeb
          </Link>
          <nav className="flex gap-4 text-sm text-gray-600">
            <Link to="/" className="hover:text-blue-600">
              Workspaces
            </Link>
            <Link to="/admin/events" className="hover:text-blue-600">
              Events
            </Link>
          </nav>
        </div>
        <div className="flex items-center gap-4 text-sm text-gray-500">
          <span>{user?.name}</span>
          <button
            onClick={handleLogout}
            className="rounded bg-red-500 px-3 py-1 text-white hover:bg-red-600"
          >
            Logout
          </button>
        </div>
      </header>
      <main className="flex-1 overflow-auto p-6">{children}</main>
    </div>
  );
}
