# Claude Monitor — M5StickC Plus

Monitor de limite de uso do Claude Pro em tempo real, direto no pulso.

Mostra as duas janelas de rate limit da API da Anthropic (5 horas e 7 dias) com barras de progresso, percentual e countdown até o reset.

```
┌─────────────────────────────────────┐
│ 5H                              32% │
│ ████████░░░░░░░░░░░░░░░░░░░░░░░░░░ │
│ reset em  4h 32m              [WiFi]│
│ ─────────────────────────────────── │
│ 7D                               3% │
│ ██░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░ │
│ reset em  6d 14h              [Bat] │
└─────────────────────────────────────┘
```

**Cor das barras:** verde → amarelo (>70%) → vermelho (>90%)

---

## Hardware necessário

- [M5StickC Plus](https://docs.m5stack.com/en/core/m5stickc_plus)

---

## Como funciona

O dispositivo se conecta ao WiFi e chama diretamente a API da Anthropic com uma requisição mínima (`max_tokens: 1`) para extrair os headers de rate limit. O OAuth token é armazenado criptografado com AES-256-GCM no flash do ESP32, protegido por um PIN de 4 dígitos.

---

## Setup (primeira vez)

### 1. Obter os tokens OAuth

No Mac com Claude Code instalado:

```bash
security find-generic-password -s "Claude Code-credentials" -w | python3 -c "
import json, sys
oauth = json.load(sys.stdin)['claudeAiOauth']
print('ACCESS :', oauth['accessToken'])
print('REFRESH:', oauth['refreshToken'])
"
```

### 2. Gravar o firmware

```bash
git clone https://github.com/<seu-usuario>/claude-monitor-m5stick
cd claude-monitor-m5stick
pio run -t upload
```

### 3. Configurar o dispositivo

Na primeira inicialização o M5StickC Plus cria uma rede WiFi:

- **Rede:** `Claude-XXXX`
- **Senha:** `setup1234`

Conecte o celular nessa rede. Uma página de configuração abre automaticamente (ou acesse `192.168.4.1`). Preencha:

| Campo | Valor |
|---|---|
| WiFi SSID | Nome da sua rede |
| Senha WiFi | Senha da sua rede |
| OAuth Token | `sk-ant-oat01-...` (passo 1) |
| Refresh Token | `sk-ant-ort01-...` (passo 1) |
| PIN | 4 dígitos à sua escolha |

Clique **Salvar e Reiniciar**.

### 4. Uso diário

Ao ligar, o dispositivo pede o PIN:
- **Botão A** — muda o dígito atual (0→9)
- **Botão B** — confirma e avança

Após o PIN correto, conecta ao WiFi e exibe os dados.

---

## Botões no dashboard

| Botão | Ação |
|---|---|
| A (frontal) | Força atualização imediata |
| B (lateral) | Liga/desliga a tela |

---

## Factory reset

Segure **A + B simultaneamente por 3 segundos** ao ligar. Apaga todas as credenciais e volta ao modo de setup.

---

## Segurança

- O token OAuth é criptografado com **AES-256-GCM** antes de ser salvo no flash
- A chave é derivada do PIN + MAC do dispositivo via SHA-256 (10.000 iterações)
- O PIN nunca é armazenado — autenticação é feita pela verificação do tag GCM
- O Refresh Token permite renovação automática sem reconfiguração

---

## Dependências

- [M5StickCPlus](https://github.com/m5stack/M5StickC-Plus) `^0.1.0`
- [ArduinoJson](https://arduinojson.org/) `^7.0.0`
- mbedTLS, WiFiClientSecure, Preferences, DNSServer, WebServer (inclusas no ESP32 Arduino)
