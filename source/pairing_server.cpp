#include "pairing_server.h"
#include "store.h"
#include "util.h"
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <mutex>
#include <SDL2/SDL.h>

static SDL_Thread* g_serverThread = nullptr;
static std::atomic<bool> g_serverRunning(false);
static std::atomic<bool> g_stopServer(false);
static std::atomic<bool> g_hasNewToken(false);
static std::string g_receivedToken;
static std::mutex g_tokenMutex;
static int g_serverSocket = -1;
static std::atomic<bool> g_serverStarted(false);  // guards against re-spawn while booting
static std::string g_lang = "fr";   // app language, snapshotted at server start

static std::atomic<PairingServerStatus> g_pairingStatus(PairingServerStatus::Waiting);

std::string getLocalIP() {
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) return "127.0.0.1";

    struct sockaddr_in serv;
    std::memset(&serv, 0, sizeof(serv));
    serv.sin_family = AF_INET;
    serv.sin_addr.s_addr = inet_addr("8.8.8.8");
    serv.sin_port = htons(80);

    if (connect(sock, (struct sockaddr*)&serv, sizeof(serv)) < 0) {
        close(sock);
        return "127.0.0.1";
    }

    struct sockaddr_in name;
    socklen_t namelen = sizeof(name);
    if (getsockname(sock, (struct sockaddr*)&name, &namelen) < 0) {
        close(sock);
        return "127.0.0.1";
    }

    char buffer[INET_ADDRSTRLEN];
    const char* p = inet_ntop(AF_INET, &name.sin_addr, buffer, sizeof(buffer));
    close(sock);
    return p ? p : "127.0.0.1";
}

static std::string urlDecode(const std::string& src) {
    std::string ret;
    for (size_t i = 0; i < src.length(); i++) {
        if (src[i] == '%' && i + 2 < src.length()) {
            int ii = 0;
            if (std::sscanf(src.substr(i + 1, 2).c_str(), "%x", &ii) == 1) {
                ret += (char)ii;
                i += 2;
            } else {
                ret += src[i];
            }
        } else if (src[i] == '+') {
            ret += ' ';
        } else {
            ret += src[i];
        }
    }
    return ret;
}

// ---- Served pages (phone-facing) -------------------------------------------
// Pages are self-contained (inline CSS/JS), mobile-first, and follow the app's
// Cyber-Dark palette. Language mirrors the console: French when the app is set
// to French, English otherwise.

static bool langFr() { return g_lang.rfind("fr", 0) == 0; }
static std::string L(const char* fr, const char* en) {
    return langFr() ? std::string(fr) : std::string(en);
}

static std::string httpOk(const std::string& body) {
    return "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
           "Cache-Control: no-store\r\nConnection: close\r\n\r\n" + body;
}

static const char* PAGE_HEAD =
    R"HTML(<!DOCTYPE html><html><head><meta charset="utf-8">)HTML"
    R"HTML(<meta name="viewport" content="width=device-width, initial-scale=1"><title>ChatNX</title><style>)HTML"
    R"HTML(:root{--bg:#0b0e17;--card:#121623;--line:#2d3755;--cyan:#00f0ff;--text:#f3f4f6;--muted:#9ca3af;--ok:#10b981;}
*{box-sizing:border-box}
body{font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--text);margin:0;min-height:100vh;padding:26px 18px;display:flex;align-items:center;justify-content:center;}
.card{width:100%;max-width:440px;background:var(--card);border:1px solid var(--line);border-radius:16px;padding:30px 24px;box-shadow:0 12px 30px rgba(0,0,0,.5);}
.logo{font-weight:800;font-size:22px;letter-spacing:.5px;text-align:center;}
.logo span{color:var(--cyan);}
h2{font-size:17px;font-weight:600;text-align:center;margin:16px 0 6px;}
p{color:var(--muted);font-size:14px;line-height:1.55;margin:8px 0;text-align:center;}
a{color:var(--cyan);text-decoration:none;font-weight:600;}
label{display:block;font-size:12px;color:var(--muted);margin:18px 0 6px;}
input{width:100%;padding:13px;border:1px solid var(--line);background:#1a2032;color:var(--cyan);border-radius:10px;font-size:15px;font-family:ui-monospace,Menlo,Consolas,monospace;}
input:focus{border-color:var(--cyan);outline:none;}
.hint{font-size:12px;min-height:16px;margin-top:8px;text-align:left;}
.hint.bad{color:#f59e0b;} .hint.ok{color:var(--ok);}
button{width:100%;margin-top:18px;background:var(--cyan);color:var(--bg);border:none;padding:14px;border-radius:10px;font-size:16px;font-weight:700;cursor:pointer;transition:opacity .15s;}
button:disabled{opacity:.45;cursor:not-allowed;}
.badge{width:56px;height:56px;border-radius:50%;margin:0 auto 8px;display:flex;align-items:center;justify-content:center;font-size:30px;font-weight:700;}
.footer{text-align:center;margin-top:24px;font-size:11px;color:#6b7280;}
</style></head><body><div class="card"><div class="logo">Chat<span>NX</span></div>)HTML";

static std::string pageConfig() {
    return httpOk(
        std::string(PAGE_HEAD)
        + R"HTML(<h2>)HTML" + L("Connecter votre Switch", "Connect your Switch")
        + R"HTML(</h2><p>)HTML"
        + L("Collez votre jeton Puter ci-dessous. Pour le générer, ouvrez ",
            "Paste your Puter token below. To create one, open ")
        + R"HTML(<a href="https://puter.com/dashboard#account" target="_blank" rel="noopener">puter.com/dashboard#account</a>)HTML"
        + L(", puis cliquez sur le bouton « Create Token ».",
            ", then click the \"Create Token\" button.")
        + R"HTML(</p><form method="GET" action="/save" id="f"><label>)HTML"
        + L("Jeton Puter", "Puter token")
        + R"HTML(</label><input id="t" name="token" type="text" autocomplete="off" autocapitalize="off" spellcheck="false" autofocus placeholder="eyJ..." data-msg=")HTML"
        + L("Le jeton doit commencer par eyJ.", "The token must start with eyJ.")
        + R"HTML(" data-send=")HTML" + L("Envoi...", "Sending...")
        + R"HTML("><div class="hint" id="h"></div><button id="b" type="submit" disabled>)HTML"
        + L("Se connecter", "Connect")
        + R"HTML(</button></form><div class="footer">ChatNX &middot; Jonathan8520</div></div><script>
var t=document.getElementById('t'),b=document.getElementById('b'),h=document.getElementById('h'),f=document.getElementById('f');
function chk(){var v=t.value.trim();if(v!==t.value)t.value=v;var ok=v.indexOf('eyJ')===0&&v.length>30;b.disabled=!ok;if(!v){h.textContent='';h.className='hint';}else if(ok){h.textContent='✓';h.className='hint ok';}else{h.textContent=t.getAttribute('data-msg');h.className='hint bad';}}
t.addEventListener('input',chk);
f.addEventListener('submit',function(e){var v=t.value.trim();if(v.indexOf('eyJ')!==0||v.length<=30){e.preventDefault();chk();}else{b.disabled=true;b.textContent=b.getAttribute('data-send');}});
chk();
</script></body></html>)HTML"
    );
}

static std::string pageSuccess() {
    return httpOk(
        std::string(PAGE_HEAD)
        + R"HTML(<div class="badge" style="background:rgba(16,185,129,.15);color:#10b981;">&#10003;</div><h2 style="color:#10b981;">)HTML"
        + L("Configuration réussie", "All set")
        + R"HTML(</h2><p>)HTML"
        + L("Votre jeton Puter a été transmis à votre Switch. L'application démarre automatiquement sur votre écran.",
            "Your Puter token was sent to your Switch. The app is starting on your screen.")
        + R"HTML(</p><div class="footer">ChatNX &middot; Jonathan8520</div></div></body></html>)HTML"
    );
}

static std::string pageInvalid() {
    return httpOk(
        std::string(PAGE_HEAD)
        + R"HTML(<div class="badge" style="background:rgba(239,68,68,.15);color:#ef4444;">!</div><h2 style="color:#ef4444;">)HTML"
        + L("Jeton invalide", "Invalid token")
        + R"HTML(</h2><p>)HTML"
        + L("Le jeton Puter doit commencer par eyJ. Vérifiez que vous l'avez copié en entier, puis réessayez.",
            "The Puter token must start with eyJ. Make sure you copied it in full, then try again.")
        + R"HTML(</p><button onclick="history.back()" style="max-width:220px;margin:18px auto 0;display:block;">)HTML"
        + L("Retour", "Back")
        + R"HTML(</button><div class="footer">ChatNX &middot; Jonathan8520</div></div></body></html>)HTML"
    );
}

static int SDLCALL serverLoop(void* data) {
    (void)data;
    g_serverSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (g_serverSocket < 0) {
        g_serverRunning = false; g_serverStarted = false;
        return 0;
    }

    int opt = 1;
    setsockopt(g_serverSocket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in address;
    std::memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(8080);

    if (bind(g_serverSocket, (struct sockaddr*)&address, sizeof(address)) < 0) {
        close(g_serverSocket);
        g_serverSocket = -1;
        g_serverRunning = false; g_serverStarted = false;
        return 0;
    }

    if (listen(g_serverSocket, 3) < 0) {
        close(g_serverSocket);
        g_serverSocket = -1;
        g_serverRunning = false; g_serverStarted = false;
        return 0;
    }

    // Non-blocking accept so we can poll g_stopServer between connections.
    fcntl(g_serverSocket, F_SETFL, O_NONBLOCK);

    g_serverRunning = true;
    g_pairingStatus = PairingServerStatus::Waiting;

    while (!g_stopServer.load()) {
        struct sockaddr_in clientAddr;
        socklen_t addrLen = sizeof(clientAddr);
        int clientSocket = accept(g_serverSocket, (struct sockaddr*)&clientAddr, &addrLen);

        if (clientSocket < 0) {
            SDL_Delay(100);  // nothing pending, back off and retry
            continue;
        }

        // Bound recv so a half-open client can't wedge the thread (which would
        // otherwise hang the join in stopPairingServer -> the whole app freezes).
        struct timeval rcvto; rcvto.tv_sec = 3; rcvto.tv_usec = 0;
        setsockopt(clientSocket, SOL_SOCKET, SO_RCVTIMEO, &rcvto, sizeof(rcvto));

        // Read until the request headers are complete. A Puter token is a long
        // JWT, so "GET /save?token=..." can exceed one TCP segment or a single
        // recv() buffer; a lone recv() would truncate the token and pairing would
        // fail intermittently with "invalid token". Accumulate until the blank
        // line that ends the headers, capped so a hostile client can't grow it.
        std::string req;
        char chunk[2048];
        while (req.size() < 16384) {
            int n = recv(clientSocket, chunk, sizeof(chunk), 0);
            if (n <= 0) break;   // timeout, error, or client closed the connection
            req.append(chunk, n);
            if (req.find("\r\n\r\n") != std::string::npos) break;  // headers done
        }

        if (!req.empty()) {
            std::string response;

            if (req.find("GET /favicon") != std::string::npos) {
                // The browser's favicon prefetch shouldn't be treated as a page.
                response = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
            } else if (req.find("GET /save") != std::string::npos) {
                g_pairingStatus = PairingServerStatus::Connected;
                // Token arrives as /save?token=eyJ...
                size_t tokenPos = req.find("token=");
                bool valid = false;
                if (tokenPos != std::string::npos) {
                    tokenPos += 6;  // length of "token="
                    size_t endPos = req.find_first_of(" &\r\n", tokenPos);
                    std::string token = urlDecode(req.substr(tokenPos, endPos - tokenPos));

                    if (isValidPuterToken(token)) {
                        valid = true;
                        // ONLY signal the token to the main thread; it writes
                        // config.json there. File I/O must stay single-threaded --
                        // concurrent fsdev writes (main saving conversations) crash
                        // Horizon's newlib layer.
                        std::lock_guard<std::mutex> lock(g_tokenMutex);
                        g_receivedToken = token;
                        g_hasNewToken = true;
                        g_pairingStatus = PairingServerStatus::Received;
                    }
                }
                if (valid) {
                    response = pageSuccess();
                    // One good token is all we need. Stop listening right after we
                    // answer this client, so the window in which any other device on
                    // the LAN could push a token onto the console shrinks to seconds.
                    g_stopServer = true;
                } else {
                    g_pairingStatus = PairingServerStatus::ErrorInvalid;
                    response = pageInvalid();
                }
            } else {
                g_pairingStatus = PairingServerStatus::Connected;
                response = pageConfig();
            }

            send(clientSocket, response.c_str(), response.length(), 0);
        }

        close(clientSocket);
    }

    close(g_serverSocket);
    g_serverSocket = -1;
    g_serverRunning = false;
    return 0;
}

void startPairingServer(AppState& state) {
    // Idempotent: while the server thread is still booting, g_serverRunning is
    // false but g_serverStarted is already true, so repeated calls (the main loop
    // calls this every frame until it's up) no longer spawn a second thread that
    // fights over the same port/socket.
    if (g_serverStarted.exchange(true)) return;

    g_stopServer = false;
    g_hasNewToken = false;
    g_receivedToken.clear();
    g_pairingStatus = PairingServerStatus::Waiting;
    g_lang = state.config.language.empty() ? "fr" : state.config.language;

    g_serverThread = SDL_CreateThreadWithStackSize(
        serverLoop, "pairing-server", 512 * 1024, &state);
    if (!g_serverThread) g_serverStarted = false;  // spawn failed; allow a retry
}

void stopPairingServer() {
    if (!g_serverStarted.exchange(false)) return;

    g_stopServer = true;
    if (g_serverThread) {
        int status;
        SDL_WaitThread(g_serverThread, &status);
        g_serverThread = nullptr;
    }
    g_serverRunning = false;
}

bool isPairingServerRunning() {
    return g_serverRunning.load();
}

PairingServerStatus getPairingServerStatus() {
    return g_pairingStatus.load();
}

bool checkNewToken(std::string& outToken) {
    if (!g_hasNewToken.load()) return false;

    std::lock_guard<std::mutex> lock(g_tokenMutex);
    outToken = g_receivedToken;
    g_hasNewToken = false;
    return true;
}
