import { useEffect, useRef, useState } from "react";
import { apiClient } from "../api/client";
import { TraceEvent } from "../types";

export function useEvents(intervalMs = 5000) {
  const [events, setEvents] = useState<TraceEvent[]>([]);
  const sinceRef = useRef<number>(0);

  useEffect(() => {
    const fetch = async () => {
      const res = await apiClient.get<TraceEvent[]>(
        `/api/events?since=${sinceRef.current}&limit=200`,
      );
      if (res.data.length > 0) {
        sinceRef.current = res.data[res.data.length - 1].timestamp_ms;
        setEvents((prev) => [...prev, ...res.data].slice(-1000));
      }
    };

    fetch();
    const id = setInterval(fetch, intervalMs);
    return () => clearInterval(id);
  }, [intervalMs]);

  return { events, clear: () => setEvents([]) };
}
