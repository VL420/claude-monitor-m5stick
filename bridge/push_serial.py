#!/usr/bin/env python3
"""
Push de limites do Claude para o M5StickC Plus via USB serial.

Busca os headers de rate-limit da API da Anthropic e envia JSON
para o M5Stick a cada PUSH_INTERVAL segundos enquanto o cabo estiver
conectado.

Uso:
    python3 push_serial.py                        # detecta porta automaticamente
    python3 push_serial.py /dev/cu.usbserial-XXX  # porta especifica
"""

import glob
import json
import os
import ssl
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

import serial

BAUD          = 115200
PUSH_INTERVAL = 30   # segundos entre envios
PORT_PATTERN  = "/dev/cu.usbserial-*"
ANTHROPIC_API = "https://api.anthropic.com"
OAUTH_CLIENT  = "9d1c250a-e61b-44d9-88ed-5944d1962f5e"

# ---------------------------------------------------------------------------
# SSL
# ---------------------------------------------------------------------------
_ssl = ssl.create_default_context()
for _p in ("/etc/ssl/cert.pem", "/usr/local/etc/openssl/cert.pem"):
    if os.path.exists(_p):
        _ssl = ssl.create_default_context(cafile=_p)
        break


# ---------------------------------------------------------------------------
# Token OAuth
# ---------------------------------------------------------------------------
def _keychain_account() -> str:
    r = subprocess.run(
        ["security", "find-generic-password", "-s", "Claude Code-credentials"],
        capture_output=True, text=True,
    )
    for line in r.stdout.splitlines():
        if '"acct"' in line:
            return line.split('"')[-2]
    return os.environ.get("USER", "")


def _read_keychain() -> dict:
    r = subprocess.run(
        ["security", "find-generic-password", "-s", "Claude Code-credentials", "-w"],
        capture_output=True, text=True,
    )
    if r.returncode != 0:
        raise RuntimeError("Credenciais do Claude Code nao encontradas no Keychain")
    return json.loads(r.stdout.strip())


def _save_keychain(creds: dict):
    raw  = json.dumps(creds)
    acct = _keychain_account()
    subprocess.run(
        ["security", "add-generic-password", "-U",
         "-s", "Claude Code-credentials", "-a", acct, "-w", raw],
        capture_output=True,
    )


def _refresh(refresh_token: str) -> dict:
    body = urllib.parse.urlencode({
        "grant_type":    "refresh_token",
        "refresh_token": refresh_token,
        "client_id":     OAUTH_CLIENT,
    }).encode()
    req = urllib.request.Request(
        f"{ANTHROPIC_API}/v1/oauth/token",
        data=body,
        headers={"Content-Type": "application/x-www-form-urlencoded"},
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=15, context=_ssl) as resp:
        return json.loads(resp.read())


def get_token() -> str:
    creds = _read_keychain()
    oauth = creds["claudeAiOauth"]
    if oauth.get("expiresAt", 0) / 1000 < time.time() + 60:
        refreshed = _refresh(oauth["refreshToken"])
        oauth["accessToken"]  = refreshed["access_token"]
        oauth["refreshToken"] = refreshed["refresh_token"]
        oauth["expiresAt"]    = int(time.time() + refreshed["expires_in"]) * 1000
        creds["claudeAiOauth"] = oauth
        _save_keychain(creds)
        print("Token renovado.")
    return oauth["accessToken"]


# ---------------------------------------------------------------------------
# Rate limits
# ---------------------------------------------------------------------------
def fetch_limits() -> dict:
    token = get_token()
    body  = json.dumps({
        "model": "claude-haiku-4-5-20251001",
        "max_tokens": 1,
        "messages": [{"role": "user", "content": "hi"}],
    }).encode()
    req = urllib.request.Request(
        f"{ANTHROPIC_API}/v1/messages",
        data=body,
        headers={
            "Authorization":     f"Bearer {token}",
            "anthropic-beta":    "oauth-2025-04-20",
            "anthropic-version": "2023-06-01",
            "Content-Type":      "application/json",
        },
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=15, context=_ssl) as resp:
        h = resp.headers

    def g(name, cast=str, default=None):
        v = h.get(name)
        return cast(v) if v is not None else default

    now = int(time.time())
    r5  = g("anthropic-ratelimit-unified-5h-reset", int, 0)
    r7  = g("anthropic-ratelimit-unified-7d-reset",  int, 0)
    return {
        "u5": round(g("anthropic-ratelimit-unified-5h-utilization", float, 0.0), 4),
        "r5": max(0, r5 - now),
        "u7": round(g("anthropic-ratelimit-unified-7d-utilization", float, 0.0), 4),
        "r7": max(0, r7 - now),
    }


# ---------------------------------------------------------------------------
# Serial
# ---------------------------------------------------------------------------
def find_port() -> str:
    ports = sorted(glob.glob(PORT_PATTERN))
    if not ports:
        raise RuntimeError(f"Nenhum dispositivo encontrado em {PORT_PATTERN}")
    return ports[0]


def run(port_path: str):
    print(f"Conectando em {port_path} @ {BAUD}baud...")
    with serial.Serial(port_path, BAUD, timeout=1) as ser:
        print("Conectado. Enviando dados a cada", PUSH_INTERVAL, "s. Ctrl+C para parar.")
        while True:
            try:
                data   = fetch_limits()
                line   = json.dumps(data) + "\n"
                ser.write(line.encode())
                ser.flush()
                print(
                    f"[{time.strftime('%H:%M:%S')}] "
                    f"5h={data['u5']:.0%}  7d={data['u7']:.0%}  "
                    f"→ enviado"
                )
            except serial.SerialException as e:
                print("Serial desconectada:", e)
                break
            except Exception as e:
                print("Erro ao buscar limites:", e)

            time.sleep(PUSH_INTERVAL)


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
if __name__ == "__main__":
    port = sys.argv[1] if len(sys.argv) > 1 else find_port()
    try:
        run(port)
    except KeyboardInterrupt:
        print("\nEncerrado.")
    except Exception as e:
        print("Erro:", e)
        sys.exit(1)
