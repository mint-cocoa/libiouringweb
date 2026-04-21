import { useEffect, useRef, useCallback } from "react";

export type WsMessage = {
  workspace_id: number;
  document_id: number;
  message: string;
  request_id?: string;
  service?: string;
  from?: string;
  ts?: number;
};

export function useWebSocket(onMessage: (msg: WsMessage) => void) {
  const wsRef = useRef<WebSocket | null>(null);
  const reconnectTimer = useRef<ReturnType<typeof setTimeout> | null>(null);
  const isMounted = useRef(true);

  const connect = useCallback(() => {
    if (!isMounted.current) return;
    const protocol = window.location.protocol === "https:" ? "wss:" : "ws:";
    const ws = new WebSocket(`${protocol}//${window.location.host}/ws`);
    wsRef.current = ws;

    ws.onmessage = (event) => {
      try {
        const data: WsMessage = JSON.parse(event.data);
        onMessage(data);
      } catch {
        // ignore unparseable messages
      }
    };

    ws.onclose = () => {
      if (isMounted.current) {
        reconnectTimer.current = setTimeout(connect, 3000);
      }
    };
  }, [onMessage]);

  useEffect(() => {
    isMounted.current = true;
    connect();
    return () => {
      isMounted.current = false;
      wsRef.current?.close();
      if (reconnectTimer.current) clearTimeout(reconnectTimer.current);
    };
  }, [connect]);
}
