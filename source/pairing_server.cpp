#include "pairing_server.h"
#include "store.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <atomic>
#include <mutex>
#include <sstream>
#include <SDL2/SDL.h>

static SDL_Thread* g_serverThread = nullptr;
static std::atomic<bool> g_serverRunning(false);
static std::atomic<bool> g_stopServer(false);
static std::atomic<bool> g_hasNewToken(false);
static std::string g_receivedToken;
static std::mutex g_tokenMutex;
static int g_serverSocket = -1;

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
    char ch;
    int ii;
    for (size_t i = 0; i < src.length(); i++) {
        if (src[i] == '%') {
            if (i + 2 < src.length()) {
                std::sscanf(src.substr(i + 1, 2).c_str(), "%x", &ii);
                ch = (char)ii;
                ret += ch;
                i += 2;
            }
        } else if (src[i] == '+') {
            ret += ' ';
        } else {
            ret += src[i];
        }
    }
    return ret;
}

static int SDLCALL serverLoop(void* data) {
    AppState* statePtr = static_cast<AppState*>(data);
    g_serverSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (g_serverSocket < 0) {
        g_serverRunning = false;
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
        g_serverRunning = false;
        return 0;
    }
    
    if (listen(g_serverSocket, 3) < 0) {
        close(g_serverSocket);
        g_serverSocket = -1;
        g_serverRunning = false;
        return 0;
    }
    
    // Set socket to non-blocking so we can check g_stopServer periodically
    fcntl(g_serverSocket, F_SETFL, O_NONBLOCK);
    
    g_serverRunning = true;
    g_pairingStatus = PairingServerStatus::Waiting;
    
    while (!g_stopServer.load()) {
        struct sockaddr_in clientAddr;
        socklen_t addrLen = sizeof(clientAddr);
        int clientSocket = accept(g_serverSocket, (struct sockaddr*)&clientAddr, &addrLen);
        
        if (clientSocket < 0) {
            // No incoming connection right now, sleep and retry
            SDL_Delay(100);
            continue;
        }
        
        // Connection accepted! Update status
        g_pairingStatus = PairingServerStatus::Connected;
        
        // Read client request
        char requestBuffer[2048];
        std::memset(requestBuffer, 0, sizeof(requestBuffer));
        int bytesRead = recv(clientSocket, requestBuffer, sizeof(requestBuffer) - 1, 0);
        
        if (bytesRead > 0) {
            std::string req(requestBuffer);
            std::string response;
            
            if (req.find("GET /save") != std::string::npos) {
                // Parse token from GET URL query params e.g. /save?token=pt_tok_...
                size_t tokenPos = req.find("token=");
                bool valid = false;
                if (tokenPos != std::string::npos) {
                    tokenPos += 6; // length of "token="
                    size_t endPos = req.find_first_of(" &\r\n", tokenPos);
                    std::string tokenParam = req.substr(tokenPos, endPos - tokenPos);
                    std::string token = urlDecode(tokenParam);
                    
                    if (!token.empty() && token.rfind("eyJ", 0) == 0 && token.length() > 30) {
                        valid = true;
                        
                        // Save token directly to SD card config.json
                        Config cfg;
                        cfg.token = token;
                        cfg.model = statePtr->config.model.empty() ? "claude-sonnet-4-6" : statePtr->config.model;
                        cfg.language = statePtr->config.language.empty() ? "fr" : statePtr->config.language;
                        saveConfig(cfg);
                        
                        // Pass token to main loop
                        std::lock_guard<std::mutex> lock(g_tokenMutex);
                        g_receivedToken = token;
                        g_hasNewToken = true;
                        g_pairingStatus = PairingServerStatus::Received;
                    }
                }
                
                if (valid) {
                    // HTML Success response
                    response = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n"
                               "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
                               "<title>ChatNX - Succ&egrave;s</title><style>"
                               "body { font-family: -apple-system, BlinkMacSystemFont, sans-serif; background: #0b0e17; color: #f3f4f6; padding: 40px 20px; text-align: center; }"
                               ".card { max-width: 420px; margin: 0 auto; background: #121623; border: 1px solid #10b981; padding: 30px; border-radius: 12px; box-shadow: 0 10px 25px rgba(0,0,0,0.5); }"
                               "h2 { color: #10b981; } p { color: #9ca3af; font-size: 15px; line-height: 1.5; }"
                               "</style></head><body><div class=\"card\"><h2>Configuration R&eacute;ussie !</h2>"
                               "<p>Votre jeton Puter a &eacute;t&eacute; transmis avec succ&egrave;s &agrave; votre console Nintendo Switch.</p>"
                               "<p>L'application va se lancer automatiquement sur votre &eacute;cran.</p></div></body></html>";
                } else {
                    g_pairingStatus = PairingServerStatus::ErrorInvalid;
                    
                    // HTML Invalid format response
                    response = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n"
                               "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
                               "<title>ChatNX - Erreur</title><style>"
                               "body { font-family: -apple-system, BlinkMacSystemFont, sans-serif; background: #0b0e17; color: #f3f4f6; padding: 40px 20px; text-align: center; }"
                               ".card { max-width: 420px; margin: 0 auto; background: #121623; border: 1px solid #ef4444; padding: 30px; border-radius: 12px; box-shadow: 0 10px 25px rgba(0,0,0,0.5); }"
                               "h2 { color: #ef4444; } p { color: #9ca3af; font-size: 15px; line-height: 1.5; }"
                               "button { background: #ef4444; color: #f3f4f6; border: none; padding: 12px; border-radius: 6px; font-size: 15px; font-weight: bold; cursor: pointer; display: block; width: 100%; box-sizing: border-box; margin-top: 20px; }"
                               "</style></head><body><div class=\"card\"><h2>Jeton Invalide</h2>"
                               "<p>Le jeton Puter doit obligatoirement commencer par <strong>eyJ</strong> et &ecirc;tre valide.</p>"
                               "<p>Veuillez copier le jeton depuis votre presse-papiers et r&eacute;essayer.</p>"
                               "<button onclick=\"history.back()\">Retour</button></div></body></html>";
                }
            } else {
                // Serve standard connection page (GET /) with Puter Dashboard link
                response = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n"
                           "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
                           "<title>ChatNX - Configuration</title><style>"
                           "body { font-family: -apple-system, BlinkMacSystemFont, sans-serif; background: #0b0e17; color: #f3f4f6; padding: 30px 20px; text-align: center; }"
                           ".card { max-width: 420px; margin: 0 auto; background: #121623; border: 1px solid #2d3755; padding: 30px; border-radius: 12px; box-shadow: 0 10px 25px rgba(0,0,0,0.5); }"
                           "h2 { color: #00f0ff; margin-top: 0; } p { color: #9ca3af; font-size: 14px; line-height: 1.5; }"
                           "input { width: 100%; box-sizing: border-box; padding: 12px; margin: 20px 0; border: 1px solid #2d3755; background: #1a2032; color: #00f0ff; border-radius: 6px; font-size: 15px; text-align: center; }"
                           "input:focus { border-color: #00f0ff; outline: none; }"
                           "button { width: 100%; background: #00f0ff; color: #0b0e17; border: none; padding: 12px; border-radius: 6px; font-size: 16px; font-weight: bold; cursor: pointer; transition: background 0.2s; }"
                           "button:hover { background: #33f3ff; } .footer { margin-top: 25px; font-size: 11px; color: #6b7280; }"
                           "a { color: #00f0ff; text-decoration: none; font-weight: bold; }"
                           "a:hover { text-decoration: underline; }"
                           "</style></head><body><div class=\"card\"><h2>Configurer ChatNX</h2>"
                           "<p>Collez votre jeton d'authentification Puter pour connecter votre console Nintendo Switch.</p>"
                           "<p style=\"font-size: 13px; color: #9ca3af; margin: 10px 0;\">Vous pouvez l'obtenir sur le <a href=\"https://puter.com/dashboard\" target=\"_blank\">Tableau de bord Puter</a>.</p>"
                           "<form method=\"GET\" action=\"/save\">"
                           "<input type=\"text\" name=\"token\" placeholder=\"pt_tok_...\" required autocomplete=\"off\" autofocus>"
                           "<button type=\"submit\">Se connecter</button></form></div>"
                           "<div class=\"footer\">D&eacute;velopp&eacute; par Jonathan8520</div></body></html>";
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
    if (g_serverRunning.load()) return;
    
    g_stopServer = false;
    g_hasNewToken = false;
    g_receivedToken.clear();
    g_pairingStatus = PairingServerStatus::Waiting;
    
    g_serverThread = SDL_CreateThreadWithStackSize(
        serverLoop, "pairing-server", 512 * 1024, &state);
}

void stopPairingServer() {
    if (!g_serverRunning.load()) return;
    
    g_stopServer = true;
    if (g_serverThread) {
        int status;
        SDL_WaitThread(g_serverThread, &status);
        g_serverThread = nullptr;
    }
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
