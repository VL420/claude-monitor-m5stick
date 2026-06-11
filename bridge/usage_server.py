#!/usr/bin/env python3
"""
Bridge de limite de uso do Claude para o M5StickC Plus.

Busca os headers de rate-limit reais da API da Anthropic (janelas 5h e 7d)
usando o OAuth token do Claude Code armazenado no Keychain do macOS.
Refresca o token automaticamente quando expirado.

Serve JSON em :8770 com utilization (0.0-1.0) e timestamps de reset.

Uso:
    python3 usage_server.py
    PORT=9000 python3 usage_server.py
"""

import json
import os
import ssl
import subprocess
import time
import urllib.error
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

# macOS Python nao tem certificados embutidos — usa os do sistema.
_SSL_CTX = ssl.create_default_context()
try:
    import certifi
    _SSL_CTX = ssl.create_default_context(cafile=certifi.where())
except ImportError:
    # Tenta o bundle do macOS via /etc/ssl/cert.pem
    import os as _os
    for _path in ("/etc/ssl/cert.pem", "/usr/local/etc/openssl/cert.pem"):
        if _os.path.exists(_path):
            _SSL_CTX = ssl.create_default_context(cafile=_path)
            break
    else:
        # Ultimo recurso: desativa verificacao (so para uso local)
        _SSL_CTX.check_hostname = False
        _SSL_CTX.verify_mode = ssl.CERT_NONE

PORT = int(os.environ.get("PORT", "8770"))

# A cada quantos segundos buscar novos dados da API (custa 1 requisição Haiku).
POLL_INTERVAL = 30

# Client ID do Claude Code (público, usado no fluxo OAuth).
OAUTH_CLIENT_ID = "9d1c250a-e61b-44d9-88ed-5944d1962f5e"
ANTHROPIC_API    = "https://api.anthropic.com"

# ---------------------------------------------------------------------------
# Token OAuth
# ---------------------------------------------------------------------------

def _keychain_account() -> str:
    """Retorna o account name do item no Keychain (geralmente o login do usuario)."""
    result = subprocess.run(
        ["security", "find-generic-password", "-s", "Claude Code-credentials"],
        capture_output=True, text=True,
    )
    for line in result.stdout.splitlines():
        if '"acct"' in line:
            # formato: "acct"<blob>="vl"
            return line.split('"')[-2]
    import os
    return os.environ.get("USER", "")


def _read_keychain() -> dict:
    result = subprocess.run(
        ["security", "find-generic-password", "-s", "Claude Code-credentials", "-w"],
        capture_output=True, text=True,
    )
    if result.returncode != 0:
        raise RuntimeError("Keychain: credenciais do Claude Code nao encontradas")
    return json.loads(result.stdout.strip())


def _save_keychain(creds: dict):
    raw = json.dumps(creds)
    acct = _keychain_account()
    subprocess.run(
        ["security", "add-generic-password", "-U",
         "-s", "Claude Code-credentials", "-a", acct, "-w", raw],
        capture_output=True,
    )


def _refresh_token(refresh_token: str) -> dict:
    body = urllib.parse.urlencode({
        "grant_type":    "refresh_token",
        "refresh_token": refresh_token,
        "client_id":     OAUTH_CLIENT_ID,
    }).encode()
    req = urllib.request.Request(
        f"{ANTHROPIC_API}/v1/oauth/token",
        data=body,
        headers={"Content-Type": "application/x-www-form-urlencoded"},
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=15, context=_SSL_CTX) as resp:
        return json.loads(resp.read())


def get_access_token() -> str:
    creds = _read_keychain()
    oauth = creds.get("claudeAiOauth", {})

    expires_at = oauth.get("expiresAt", 0) / 1000  # ms -> s
    if expires_at < time.time() + 60:  # renova com 1 min de margem
        refreshed = _refresh_token(oauth["refreshToken"])
        oauth["accessToken"]  = refreshed["access_token"]
        oauth["refreshToken"] = refreshed["refresh_token"]
        oauth["expiresAt"]    = int(time.time() + refreshed["expires_in"]) * 1000
        creds["claudeAiOauth"] = oauth
        _save_keychain(creds)
        print("Token OAuth renovado.")

    return oauth["accessToken"]


# ---------------------------------------------------------------------------
# Busca rate-limit headers
# ---------------------------------------------------------------------------

def fetch_limits() -> dict:
    token = get_access_token()

    body = json.dumps({
        "model":     "claude-haiku-4-5-20251001",
        "max_tokens": 1,
        "messages":  [{"role": "user", "content": "hi"}],
    }).encode()

    req = urllib.request.Request(
        f"{ANTHROPIC_API}/v1/messages",
        data=body,
        headers={
            "Authorization":    f"Bearer {token}",
            "anthropic-beta":   "oauth-2025-04-20",
            "anthropic-version": "2023-06-01",
            "Content-Type":     "application/json",
        },
        method="POST",
    )

    with urllib.request.urlopen(req, timeout=15, context=_SSL_CTX) as resp:
        headers = resp.headers

    def hdr(name, cast=str, default=None):
        v = headers.get(name)
        if v is None:
            return default
        try:
            return cast(v)
        except (ValueError, TypeError):
            return default

    now = int(time.time())

    reset_5h = hdr("anthropic-ratelimit-unified-5h-reset", int, 0)
    reset_7d  = hdr("anthropic-ratelimit-unified-7d-reset",  int, 0)

    return {
        "5h": {
            "utilization": hdr("anthropic-ratelimit-unified-5h-utilization", float, 0.0),
            "reset":       reset_5h,
            "reset_in":    max(0, reset_5h - now),
            "status":      hdr("anthropic-ratelimit-unified-5h-status", str, "unknown"),
        },
        "7d": {
            "utilization": hdr("anthropic-ratelimit-unified-7d-utilization", float, 0.0),
            "reset":       reset_7d,
            "reset_in":    max(0, reset_7d - now),
            "status":      hdr("anthropic-ratelimit-unified-7d-status", str, "unknown"),
        },
        "updated": now,
        "error": None,
    }


# ---------------------------------------------------------------------------
# Cache
# ---------------------------------------------------------------------------
_cache = {"data": None, "ts": 0.0}


def get_limits_cached() -> dict:
    now = time.time()
    if _cache["data"] is None or (now - _cache["ts"]) >= POLL_INTERVAL:
        try:
            _cache["data"] = fetch_limits()
            _cache["ts"]   = now
            u5 = _cache["data"]["5h"]["utilization"]
            u7 = _cache["data"]["7d"]["utilization"]
            print(f"[{time.strftime('%H:%M:%S')}] 5h={u5:.0%}  7d={u7:.0%}")
        except Exception as e:
            print(f"Erro ao buscar limites: {e}")
            if _cache["data"] is None:
                _cache["data"] = {"error": str(e), "5h": {}, "7d": {}, "updated": int(now)}
            else:
                _cache["data"]["error"] = str(e)
    return _cache["data"]


# ---------------------------------------------------------------------------
# HTTP server
# ---------------------------------------------------------------------------

class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        try:
            payload = json.dumps(get_limits_cached()).encode()
        except Exception as e:
            self.send_response(500)
            self.end_headers()
            self.wfile.write(str(e).encode())
            return
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()
        self.wfile.write(payload)

    def log_message(self, *args):
        pass


def main():
    print(f"Claude Usage Bridge rodando em http://0.0.0.0:{PORT}/")
    print(f"Atualizando a cada {POLL_INTERVAL}s (1 req Haiku por ciclo).")
    print("Ctrl+C para parar.")
    server = ThreadingHTTPServer(("0.0.0.0", PORT), Handler)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nEncerrando.")
        server.shutdown()


if __name__ == "__main__":
    main()
