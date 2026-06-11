#include "provision.h"
#include "config.h"
#include "crypto.h"
#include <Arduino.h>
#include <WiFi.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <Preferences.h>
#include <esp_efuse.h>
#include <esp_system.h>

static DNSServer  dns;
static WebServer  server(80);

// HTML da pagina de configuracao (servido pelo AP)
static const char SETUP_HTML[] PROGMEM = R"HTML(
<!DOCTYPE html><html><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Claude Monitor - Setup</title>
<style>
  body{font-family:system-ui,sans-serif;max-width:420px;margin:40px auto;padding:0 20px;background:#111;color:#eee}
  h2{color:#FD7C20;margin-bottom:4px}
  p{color:#888;font-size:.9em;margin-top:0}
  label{display:block;margin:16px 0 4px;font-size:.85em;color:#aaa;text-transform:uppercase;letter-spacing:.05em}
  input{width:100%;box-sizing:border-box;padding:10px;border:1px solid #333;border-radius:8px;background:#1a1a1a;color:#fff;font-size:1em}
  input:focus{outline:none;border-color:#FD7C20}
  button{margin-top:24px;width:100%;padding:12px;background:#FD7C20;color:#111;border:none;border-radius:8px;font-size:1em;font-weight:600;cursor:pointer}
  button:active{opacity:.8}
  .hint{font-size:.8em;color:#555;margin-top:4px}
  #msg{margin-top:16px;padding:10px;border-radius:8px;display:none}
  .ok{background:#1a3a1a;color:#4f4;border:1px solid #2a5a2a}
  .err{background:#3a1a1a;color:#f44;border:1px solid #5a2a2a}
</style>
</head><body>
<h2>Claude Monitor</h2>
<p>Configure o dispositivo uma unica vez.</p>

<label>WiFi SSID</label>
<input id="ssid" type="text" placeholder="Nome da rede">

<label>Senha WiFi</label>
<input id="wpass" type="password" placeholder="Senha (em branco se aberta)">

<label>OAuth Token do Claude Code</label>
<input id="token" type="password" placeholder="sk-ant-oat01-...">

<label>Refresh Token</label>
<input id="rtoken" type="password" placeholder="sk-ant-ort01-...">
<div class="hint">Ambos obtidos com: python3 get_tokens.py</div>

<label>PIN (4 digitos)</label>
<input id="pin" type="number" maxlength="4" placeholder="Ex: 1234">
<div class="hint">Criptografa o token. Obrigatorio a cada boot.</div>

<button onclick="submit()">Salvar e Reiniciar</button>
<div id="msg"></div>

<script>
function submit(){
  const ssid=document.getElementById('ssid').value.trim();
  const wpass=document.getElementById('wpass').value;
  const token=document.getElementById('token').value.trim();
  const pin=document.getElementById('pin').value.trim();
  const msg=document.getElementById('msg');

  if(!ssid||!token||!rtoken||pin.length!==4||!/^\d{4}$/.test(pin)){
    msg.className='err';msg.style.display='block';
    msg.textContent='Preencha todos os campos. PIN deve ter exatamente 4 digitos.';
    return;
  }
  const body=`ssid=${encodeURIComponent(ssid)}&pass=${encodeURIComponent(wpass)}&token=${encodeURIComponent(token)}&rtoken=${encodeURIComponent(rtoken)}&pin=${encodeURIComponent(pin)}`;
  fetch('/provision',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body})
    .then(r=>r.text())
    .then(t=>{msg.className='ok';msg.style.display='block';msg.textContent=t;})
    .catch(e=>{msg.className='err';msg.style.display='block';msg.textContent='Erro: '+e;});
}
</script>
</body></html>
)HTML";

static void handleRoot() {
    server.send_P(200, "text/html", SETUP_HTML);
}

static void handleProvision() {
    String ssid   = server.arg("ssid");
    String pass   = server.arg("pass");
    String token  = server.arg("token");
    String rtoken = server.arg("rtoken");
    String pin    = server.arg("pin");

    if (ssid.isEmpty() || token.isEmpty() || rtoken.isEmpty() || pin.length() != 4) {
        server.send(400, "text/plain", "Campos invalidos.");
        return;
    }

    // Guarda access + refresh juntos: "access\nrefresh"
    String combined = token + "\n" + rtoken;

    EncryptedBlob blob;
    if (!encryptToken(combined.c_str(), pin.c_str(), blob)) {
        server.send(500, "text/plain", "Erro ao criptografar token.");
        return;
    }

    // Salvar no NVS
    Preferences prefs;
    prefs.begin(NVS_NS, false);
    prefs.putString(NVS_SSID, ssid);
    prefs.putString(NVS_PASS, pass);
    prefs.putBytes(NVS_BLOB, &blob, sizeof(blob));
    prefs.putBool(NVS_PROVISIONED, true);
    prefs.end();

    server.send(200, "text/plain", "Salvo! Reiniciando em 2 segundos...");
    delay(2000);
    ESP.restart();
}

static void handleNotFound() {
    // Redireciona tudo para a pagina de setup (comportamento de captive portal)
    server.sendHeader("Location", "http://192.168.4.1/", true);
    server.send(302, "text/plain", "");
}

void runProvision() {
    // Gera SSID do AP com os ultimos 2 bytes do MAC
    uint8_t mac[6];
    esp_efuse_mac_get_default(mac);
    char apName[20];
    snprintf(apName, sizeof(apName), "Claude-%02X%02X", mac[4], mac[5]);

    WiFi.mode(WIFI_AP);
    WiFi.softAP(apName, AP_PASS);

    dns.start(53, "*", WiFi.softAPIP());

    server.on("/", HTTP_GET,  handleRoot);
    server.on("/provision", HTTP_POST, handleProvision);
    server.onNotFound(handleNotFound);
    server.begin();

    while (true) {
        dns.processNextRequest();
        server.handleClient();
        delay(5);
    }
}
