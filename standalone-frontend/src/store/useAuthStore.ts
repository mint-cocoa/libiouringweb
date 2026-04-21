import { create } from "zustand";
import { apiClient } from "../api/client";
import { User } from "../types";

interface AuthState {
  user: User | null;
  isAuthenticated: boolean;
  isLoading: boolean;
  login: (username: string, password: string) => Promise<void>;
  logout: () => Promise<void>;
  checkSession: () => Promise<void>;
}

export const useAuthStore = create<AuthState>((set) => ({
  user: null,
  isAuthenticated: false,
  isLoading: true,
  login: async (username, password) => {
    const res = await apiClient.post<User>("/auth/login", {
      username,
      password,
    });
    set({ user: res.data, isAuthenticated: true });
  },
  logout: async () => {
    await apiClient.post("/auth/logout");
    set({ user: null, isAuthenticated: false });
  },
  checkSession: async () => {
    try {
      const res = await apiClient.get<User>("/auth/me");
      set({ user: res.data, isAuthenticated: true, isLoading: false });
    } catch {
      set({ user: null, isAuthenticated: false, isLoading: false });
    }
  },
}));
