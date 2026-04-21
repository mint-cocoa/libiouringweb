import Layout from "../components/Layout";
import { useEvents } from "../hooks/useEvents";

const STATUS_COLOR: Record<number, string> = {
  200: "text-green-600",
  201: "text-green-600",
  204: "text-green-600",
  400: "text-yellow-600",
  401: "text-yellow-600",
  404: "text-yellow-600",
  502: "text-red-600",
  500: "text-red-600",
  410: "text-gray-400",
};

export default function EventViewer() {
  const { events, clear } = useEvents(5000);

  return (
    <Layout>
      <div className="mx-auto max-w-6xl">
        <div className="mb-4 flex items-center justify-between">
          <h1 className="text-2xl font-bold text-gray-800">Backend Events</h1>
          <div className="flex items-center gap-3">
            <span className="text-sm text-gray-400">{events.length} events</span>
            <button
              onClick={clear}
              className="rounded border px-3 py-1 text-xs text-gray-500 hover:bg-gray-50"
            >
              Clear
            </button>
          </div>
        </div>

        <div className="overflow-x-auto rounded border bg-white shadow-sm">
          <table className="w-full text-left text-sm">
            <thead className="bg-gray-50 text-xs uppercase text-gray-500">
              <tr>
                <th className="px-4 py-3">Time</th>
                <th className="px-4 py-3">Service</th>
                <th className="px-4 py-3">Action</th>
                <th className="px-4 py-3">Path</th>
                <th className="px-4 py-3">Method</th>
                <th className="px-4 py-3">Status</th>
                <th className="px-4 py-3">Details</th>
              </tr>
            </thead>
            <tbody className="divide-y">
              {[...events].reverse().map((e, i) => (
                <tr key={i} className="hover:bg-gray-50">
                  <td className="px-4 py-2 text-xs text-gray-400 whitespace-nowrap">
                    {new Date(e.timestamp_ms).toLocaleTimeString()}
                  </td>
                  <td className="px-4 py-2 font-mono text-xs text-blue-600">
                    {e.service}
                  </td>
                  <td className="px-4 py-2 font-medium text-gray-700">
                    {e.action}
                  </td>
                  <td className="px-4 py-2 text-xs text-gray-500 font-mono">
                    {e.path ?? "-"}
                  </td>
                  <td className="px-4 py-2 text-xs text-gray-500">
                    {e.method ?? "-"}
                  </td>
                  <td className={`px-4 py-2 font-semibold ${e.status ? (STATUS_COLOR[e.status] ?? "text-gray-600") : "text-gray-400"}`}>
                    {e.status ?? "-"}
                  </td>
                  <td className="px-4 py-2 text-xs text-gray-400">
                    {e.details ?? "-"}
                  </td>
                </tr>
              ))}
              {events.length === 0 && (
                <tr>
                  <td
                    colSpan={7}
                    className="py-12 text-center text-gray-400"
                  >
                    No events yet. Polling every 5s...
                  </td>
                </tr>
              )}
            </tbody>
          </table>
        </div>
      </div>
    </Layout>
  );
}
