// Shared PocketBase auth for Bitrelay Classroom.
// Persists the teacher JWT in localStorage and refreshes it before expiry.
(function (global) {
  "use strict";

  const AUTH_KEY = "bitrelay_auth";
  const REFRESH_INTERVAL_MS = 45 * 60 * 1000;
  const REFRESH_BEFORE_EXP_MS = 6 * 3600 * 1000;
  const REFRESH_IF_SAVED_OLDER_MS = 12 * 3600 * 1000;

  let refreshTimer = null;
  let ensurePromise = null;

  function normUrl(url) {
    return (url || "").replace(/\/+$/, "");
  }

  function authCollection(cfg) {
    return (cfg && cfg.authCollection) || "users";
  }

  function parseJwtExpMs(token) {
    try {
      const part = token.split(".")[1];
      if (!part) return 0;
      const b64 = part.replace(/-/g, "+").replace(/_/g, "/");
      const json = JSON.parse(atob(b64));
      return typeof json.exp === "number" ? json.exp * 1000 : 0;
    } catch {
      return 0;
    }
  }

  function load() {
    try {
      return JSON.parse(localStorage.getItem(AUTH_KEY)) || null;
    } catch {
      return null;
    }
  }

  function save(auth) {
    try {
      localStorage.setItem(AUTH_KEY, JSON.stringify(auth));
    } catch { /* quota / private mode */ }
  }

  function setSession(url, token, record, coll) {
    const auth = {
      url: normUrl(url),
      authCollection: coll || "users",
      token,
      record: record || null,
      savedAt: Date.now(),
    };
    save(auth);
    return auth;
  }

  function clear() {
    try {
      localStorage.removeItem(AUTH_KEY);
    } catch { /* ignore */ }
    ensurePromise = null;
  }

  function matchesCfg(cfg, auth) {
    if (!cfg || !auth || !auth.token) return false;
    return normUrl(cfg.url) === normUrl(auth.url)
      && authCollection(cfg) === (auth.authCollection || "users");
  }

  async function refresh(cfg, auth) {
    const url = normUrl(cfg.url);
    const coll = authCollection(cfg);
    const res = await fetch(url + "/api/collections/" + coll + "/auth-refresh", {
      method: "POST",
      headers: { Authorization: auth.token },
    });
    if (!res.ok) return null;
    let j;
    try {
      j = await res.json();
    } catch {
      return null;
    }
    if (!j.token) return null;
    return setSession(url, j.token, j.record || auth.record || null, coll);
  }

  async function loginWithPassword(cfg) {
    const url = normUrl(cfg.url);
    if (!url) throw new Error("Server URL required");
    if (!cfg.email || !cfg.pass) throw new Error("email and password required");
    const coll = authCollection(cfg);
    const res = await fetch(url + "/api/collections/" + coll + "/auth-with-password", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ identity: cfg.email, password: cfg.pass }),
    });
    if (!res.ok) {
      let detail = "";
      try {
        const e = await res.json();
        detail = e.message || "";
      } catch { /* non-JSON */ }
      throw new Error("auth " + res.status + (detail ? ": " + detail : "") + " [" + coll + "]");
    }
    const j = await res.json();
    return setSession(url, j.token, j.record || null, coll);
  }

  function shouldRefreshNow(auth) {
    const now = Date.now();
    const exp = parseJwtExpMs(auth.token);
    if (exp && now >= exp - 60 * 1000) return true;
    if (exp && now >= exp - REFRESH_BEFORE_EXP_MS) return true;
    if (now - (auth.savedAt || 0) >= REFRESH_IF_SAVED_OLDER_MS) return true;
    return false;
  }

  async function ensure(cfg, { forcePassword = false } = {}) {
    if (!cfg || !normUrl(cfg.url)) throw new Error("Server URL required");
    if (forcePassword) clear();
    if (ensurePromise && !forcePassword) {
      return ensurePromise.then(a => a.token);
    }

    ensurePromise = (async () => {
      const auth = load();
      if (!forcePassword && matchesCfg(cfg, auth)) {
        if (shouldRefreshNow(auth)) {
          const refreshed = await refresh(cfg, auth);
          if (refreshed) return refreshed;
        } else {
          const exp = parseJwtExpMs(auth.token);
          if (!exp || Date.now() < exp - 60 * 1000) return auth;
          const refreshed = await refresh(cfg, auth);
          if (refreshed) return refreshed;
        }
      }
      if (cfg.email && cfg.pass) return loginWithPassword(cfg);
      throw new Error("Session expired — sign in again.");
    })();

    try {
      const auth = await ensurePromise;
      return auth.token;
    } finally {
      ensurePromise = null;
    }
  }

  async function authorizedFetch(cfg, url, init) {
    init = init || {};
    const headers = new Headers(init.headers || {});
    let token = await ensure(cfg);
    headers.set("Authorization", token);
    let res = await fetch(url, Object.assign({}, init, { headers }));
    if (res.status !== 401) return res;
    clear();
    token = await ensure(cfg, { forcePassword: !!cfg.pass });
    headers.set("Authorization", token);
    return fetch(url, Object.assign({}, init, { headers }));
  }

  function startAutoRefresh(cfg) {
    stopAutoRefresh();
    if (!normUrl(cfg && cfg.url)) return;
    refreshTimer = setInterval(async () => {
      const auth = load();
      if (!matchesCfg(cfg, auth)) return;
      try {
        await refresh(cfg, auth);
      } catch { /* offline */ }
    }, REFRESH_INTERVAL_MS);
  }

  function stopAutoRefresh() {
    if (refreshTimer) {
      clearInterval(refreshTimer);
      refreshTimer = null;
    }
  }

  global.BitrelayAuth = {
    AUTH_KEY,
    load,
    save,
    setSession,
    clear,
    matchesCfg,
    ensure,
    loginWithPassword,
    authorizedFetch,
    startAutoRefresh,
    stopAutoRefresh,
  };
})(typeof window !== "undefined" ? window : globalThis);
