// ============================================================
// ChatbotNX — main.cpp
// Chatbot IA homebrew pour Nintendo Switch
// Architecture : serveur HTTP local + WebApplet captive portal + Puter.js
// ============================================================

#include <switch.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <sys/time.h>
#include <thread>
#include <atomic>
#include <string>
#include <mutex>
#include <chrono>

// ============================================================
// Configuration
// ============================================================
static const int    HTTP_PORT        = 8080;
static const int    RECV_BUF_SIZE    = 8192;
static const int    ACCEPT_TIMEOUT_S = 1;     // Timeout select() sur accept
static const int    READ_TIMEOUT_S   = 5;     // Timeout select() sur recv
static const size_t MAX_BODY_SIZE    = 512 * 1024;  // 512 Ko max pour POST body

// ============================================================
// État partagé entre threads
// ============================================================
static std::mutex        g_historyMtx;
static std::string       g_chatHistory;     // JSON de l'historique de chat

static std::atomic<bool> g_serverReady{false};
static std::atomic<bool> g_stopServer{false};
static std::atomic<int>  g_serverFd{-1};

static std::string       g_htmlContent;     // Contenu HTML chargé au démarrage

// ============================================================
// Envoi complet (gère les envois partiels TCP)
// ============================================================
static bool sendAll(int fd, const char* data, size_t len) {
    while (len > 0) {
        ssize_t n = send(fd, data, len, 0);
        if (n <= 0) return false;
        data += n;
        len  -= (size_t)n;
    }
    return true;
}

// ============================================================
// Réception complète d'une requête HTTP
// Lit les headers, parse Content-Length, puis lit le body
// ============================================================
static std::string recvRequest(int fd) {
    std::string data;
    char buf[RECV_BUF_SIZE];

    while (true) {
        // select() avec timeout pour ne pas bloquer indéfiniment
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        struct timeval tv;
        tv.tv_sec  = READ_TIMEOUT_S;
        tv.tv_usec = 0;

        if (select(fd + 1, &fds, NULL, NULL, &tv) <= 0) break;

        ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);
        if (n <= 0) break;
        data.append(buf, (size_t)n);

        // Chercher la fin des headers (\r\n\r\n)
        size_t headerEnd = data.find("\r\n\r\n");
        if (headerEnd == std::string::npos) {
            if (data.size() > 64 * 1024) break;  // Protection contre headers géants
            continue;
        }

        // Parser Content-Length (recherche insensible à la casse)
        size_t contentLength = 0;
        size_t pos = 0;
        while (pos < headerEnd) {
            size_t lineEnd = data.find("\r\n", pos);
            if (lineEnd == std::string::npos || lineEnd > headerEnd) break;

            // Comparer en minuscule pour "content-length:"
            std::string line = data.substr(pos, lineEnd - pos);
            std::string lower = line;
            for (size_t j = 0; j < lower.size(); j++) {
                if (lower[j] >= 'A' && lower[j] <= 'Z')
                    lower[j] = (char)(lower[j] + 32);
            }

            if (lower.find("content-length:") == 0) {
                size_t valStart = 15;
                while (valStart < lower.size() && lower[valStart] == ' ') valStart++;
                contentLength = (size_t)atoi(line.c_str() + valStart);
                if (contentLength > MAX_BODY_SIZE) contentLength = MAX_BODY_SIZE;
            }
            pos = lineEnd + 2;
        }

        // Lire le body restant si nécessaire
        size_t bodyStart    = headerEnd + 4;
        size_t bodyReceived = data.size() - bodyStart;

        while (bodyReceived < contentLength) {
            FD_ZERO(&fds);
            FD_SET(fd, &fds);
            tv.tv_sec  = READ_TIMEOUT_S;
            tv.tv_usec = 0;
            if (select(fd + 1, &fds, NULL, NULL, &tv) <= 0) break;

            n = recv(fd, buf, sizeof(buf) - 1, 0);
            if (n <= 0) break;
            data.append(buf, (size_t)n);
            bodyReceived += (size_t)n;
        }
        break;
    }
    return data;
}

// ============================================================
// Envoi d'une réponse HTTP
// ============================================================
static void sendResponse(int fd, int code, const char* status,
                         const char* contentType, const std::string& body) {
    char header[512];
    snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Cache-Control: no-cache, no-store\r\n"
        "Pragma: no-cache\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type\r\n"
        "Connection: close\r\n"
        "\r\n",
        code, status, contentType, body.size());

    sendAll(fd, header, strlen(header));
    if (!body.empty()) {
        sendAll(fd, body.c_str(), body.size());
    }
}

// ============================================================
// Parser HTTP minimal mais robuste
// ============================================================
struct HttpReq {
    std::string method;
    std::string path;
    std::string body;
    bool valid;
};

static HttpReq parseHttp(const std::string& raw) {
    HttpReq r;
    r.valid = false;
    if (raw.size() < 10) return r;

    // Ligne de requête : "METHOD /path HTTP/x.x\r\n"
    size_t sp1 = raw.find(' ');
    if (sp1 == std::string::npos || sp1 > 10) return r;
    r.method = raw.substr(0, sp1);

    size_t sp2 = raw.find(' ', sp1 + 1);
    if (sp2 == std::string::npos) return r;
    r.path = raw.substr(sp1 + 1, sp2 - sp1 - 1);

    // Extraire le body (après \r\n\r\n)
    size_t bodyPos = raw.find("\r\n\r\n");
    if (bodyPos != std::string::npos && bodyPos + 4 < raw.size()) {
        r.body = raw.substr(bodyPos + 4);
    }

    r.valid = true;
    return r;
}

// ============================================================
// Thread du serveur HTTP
// ============================================================
static void serverThread() {
    int sfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sfd < 0) {
        printf("[HTTP] Erreur socket(): %d\n", errno);
        return;
    }

    int opt = 1;
    setsockopt(sfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(HTTP_PORT);

    if (bind(sfd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        printf("[HTTP] Erreur bind(): %d\n", errno);
        close(sfd);
        return;
    }

    if (listen(sfd, 5) < 0) {
        printf("[HTTP] Erreur listen(): %d\n", errno);
        close(sfd);
        return;
    }

    g_serverFd.store(sfd);
    g_serverReady.store(true);
    printf("[HTTP] Serveur demarre (port %d)\n", HTTP_PORT);

    // Boucle d'écoute avec select() pour shutdown propre
    while (!g_stopServer.load()) {
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(sfd, &fds);
        struct timeval tv;
        tv.tv_sec  = ACCEPT_TIMEOUT_S;
        tv.tv_usec = 0;

        int sel = select(sfd + 1, &fds, NULL, NULL, &tv);
        if (sel <= 0) continue;  // Timeout ou erreur → revérifier g_stopServer

        struct sockaddr_in cli;
        socklen_t clilen = sizeof(cli);
        int cfd = accept(sfd, (struct sockaddr*)&cli, &clilen);
        if (cfd < 0) continue;

        // Lire et parser la requête
        std::string raw = recvRequest(cfd);
        HttpReq req = parseHttp(raw);

        if (!req.valid) {
            sendResponse(cfd, 400, "Bad Request", "text/plain", "Bad Request");
        }
        // CORS preflight
        else if (req.method == "OPTIONS") {
            sendResponse(cfd, 200, "OK", "text/plain", "");
        }
        // Page de chat
        else if (req.method == "GET" &&
                 (req.path == "/" || req.path == "/chat.html" || req.path == "/index.html")) {
            sendResponse(cfd, 200, "OK", "text/html; charset=utf-8", g_htmlContent);
        }
        // Sauvegarde de l'historique
        else if (req.method == "POST" && req.path == "/save") {
            {
                std::lock_guard<std::mutex> lk(g_historyMtx);
                g_chatHistory = req.body;
            }
            sendResponse(cfd, 200, "OK", "application/json", "{\"ok\":true}");
        }
        // Récupération de l'historique
        else if (req.method == "GET" && req.path == "/history") {
            std::string h;
            {
                std::lock_guard<std::mutex> lk(g_historyMtx);
                h = g_chatHistory;
            }
            if (h.empty()) h = "[]";
            sendResponse(cfd, 200, "OK", "application/json", h);
        }
        // 404
        else {
            sendResponse(cfd, 404, "Not Found", "text/plain", "Not Found");
        }

        close(cfd);
    }

    close(sfd);
    g_serverReady.store(false);
    printf("[HTTP] Serveur arrete.\n");
}

// ============================================================
// Chargement du HTML depuis le romfs
// ============================================================
static bool loadHtmlFromRomfs() {
    // Essayer chat.html d'abord, puis index.html en fallback
    FILE* f = fopen("romfs:/chat.html", "rb");
    if (!f) f = fopen("romfs:/index.html", "rb");
    if (!f) {
        printf("[ROMFS] Aucun fichier HTML trouve !\n");
        g_htmlContent =
            "<!DOCTYPE html><html><body style='background:#111;color:#fff;padding:40px;font-family:sans-serif'>"
            "<h1>Erreur</h1><p>chat.html introuvable dans romfs.</p></body></html>";
        return false;
    }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);

    g_htmlContent.resize((size_t)sz);
    fread(&g_htmlContent[0], 1, (size_t)sz, f);
    fclose(f);

    printf("[ROMFS] HTML charge (%ld octets)\n", sz);
    return true;
}

// ============================================================
// Lancement du WebApplet standard
// ============================================================
static void openWebApplet(u32 ip) {
    char url[256];
    snprintf(url, sizeof(url), "http://%u.%u.%u.%u:%d/",
             (ip >>  0) & 0xFF, (ip >>  8) & 0xFF,
             (ip >> 16) & 0xFF, (ip >> 24) & 0xFF,
             HTTP_PORT);

    printf("[WEB] URL: %s\n", url);

    // Le portail captif WifiWebAuthApplet est bloqué sur certains firmwares
    // récents. En mode application, utiliser le WebApplet standard comme
    // BrowseNX permet de charger directement l'URL locale.
    if (appletGetAppletType() != AppletType_Application) {
        printf("[WEB] Mode application requis (lancer hbmenu avec R + jeu).\n");
        return;
    }

    WebCommonConfig cfg;
    WebCommonReply ret;
    Result rc = webPageCreate(&cfg, url);
    if (R_FAILED(rc)) {
        printf("[WEB] webPageCreate: 0x%08x\n", rc);
        return;
    }

    rc = webConfigSetWhitelist(&cfg, ".*");
    if (R_FAILED(rc)) {
        printf("[WEB] setWhitelist: 0x%08x\n", rc);
        return;
    }

    rc = webConfigSetJsExtension(&cfg, true);
    if (R_FAILED(rc)) {
        printf("[WEB] setJsExtension: 0x%08x\n", rc);
        return;
    }

    rc = webConfigShow(&cfg, &ret);
    if (R_FAILED(rc)) {
        printf("[WEB] webConfigShow: 0x%08x\n", rc);
        return;
    }

    WebExitReason exitReason;
    Result replyRc = webReplyGetExitReason(&ret, &exitReason);
    if (R_SUCCEEDED(replyRc)) {
        printf("[WEB] WebApplet ferme, ExitReason=0x%x\n", (unsigned int)exitReason);

        if (exitReason == WebExitReason_LastUrl) {
            char lastUrl[1024];
            size_t lastUrlSize = 0;
            Result lastUrlRc = webReplyGetLastUrl(&ret, lastUrl, sizeof(lastUrl), &lastUrlSize);
            if (R_SUCCEEDED(lastUrlRc))
                printf("[WEB] LastUrl (%zu): %s\n", lastUrlSize, lastUrl);
            else
                printf("[WEB] webReplyGetLastUrl: 0x%08x\n", lastUrlRc);
        }
    } else {
        printf("[WEB] webReplyGetExitReason: 0x%08x\n", replyRc);
    }
}

// ============================================================
// Point d'entrée
// ============================================================
int main(int argc, char** argv) {
    // --- Initialisation des services ---
    consoleInit(NULL);
    socketInitializeDefault();
    nxlinkStdio();              // Debug via nxlink (PC), après initialisation réseau
    nifmInitialize(NifmServiceType_User);
    Result romfsRc = romfsInit();

    printf("\n");
    printf("  ========================================\n");
    printf("      ChatbotNX v1.0\n");
    printf("      Assistant IA sur Nintendo Switch\n");
    printf("  ========================================\n\n");

    // --- Charger le HTML ---
    if (R_SUCCEEDED(romfsRc)) {
        loadHtmlFromRomfs();
    } else {
        printf("[!] romfsInit() echoue: 0x%08x\n", romfsRc);
        g_htmlContent =
            "<!DOCTYPE html><html><body style='background:#111;color:#fff;padding:40px;font-family:sans-serif'>"
            "<h1>Erreur romfs</h1><p>Impossible d'initialiser le systeme de fichiers.</p></body></html>";
    }

    // --- Vérifier la connexion WiFi ---
    u32 ip = 0;
    bool wifiOk = R_SUCCEEDED(nifmGetCurrentIpAddress(&ip));

    // Setup pad (utilisé dans tous les chemins)
    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    // --- Démarrer le serveur HTTP (si WiFi OK) ---
    std::thread httpThread;
    bool serverOk = false;

    if (wifiOk) {
        printf("  IP: %u.%u.%u.%u\n\n",
               (ip >>  0) & 0xFF, (ip >>  8) & 0xFF,
               (ip >> 16) & 0xFF, (ip >> 24) & 0xFF);

        httpThread = std::thread(serverThread);

        // Attendre le démarrage du serveur (max 5s)
        for (int i = 0; i < 50 && !g_serverReady.load(); i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));

        serverOk = g_serverReady.load();
    }

    // --- Afficher le statut ---
    if (!wifiOk) {
        printf("  [!] Pas de connexion WiFi !\n");
        printf("      Connectez la Switch au WiFi et relancez.\n\n");
        printf("  Appuyez sur [+] pour quitter.\n");
    } else if (!serverOk) {
        printf("  [!] Le serveur HTTP n'a pas demarre.\n");
        printf("      Port %d peut-etre deja utilise.\n\n", HTTP_PORT);
        printf("  Appuyez sur [+] pour quitter.\n");
    } else {
        printf("  Serveur pret !\n");
        printf("  http://%u.%u.%u.%u:%d/\n\n",
               (ip >>  0) & 0xFF, (ip >>  8) & 0xFF,
               (ip >> 16) & 0xFF, (ip >> 24) & 0xFF, HTTP_PORT);
        printf("  +---------------------------------+\n");
        printf("  |  [A]  Lancer le chatbot         |\n");
        printf("  |  [+]  Quitter                   |\n");
        printf("  +---------------------------------+\n\n");
    }

    // --- Boucle principale ---
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 kDown = padGetButtonsDown(&pad);

        if (kDown & HidNpadButton_Plus) break;

        if (serverOk && (kDown & HidNpadButton_A)) {
            printf(">> Ouverture du chatbot...\n");
            consoleUpdate(NULL);
            openWebApplet(ip);
            printf(">> Retour au menu.\n\n");
            printf("  [A] Relancer  |  [+] Quitter\n\n");
        }

        consoleUpdate(NULL);
    }

    // --- Arrêt propre ---
    printf("Fermeture...\n");
    consoleUpdate(NULL);

    if (httpThread.joinable()) {
        g_stopServer.store(true);
        // Fermer le socket serveur pour débloquer un éventuel accept() en attente
        int sfd = g_serverFd.load();
        if (sfd >= 0) close(sfd);
        httpThread.join();
    }

    if (R_SUCCEEDED(romfsRc)) romfsExit();
    nifmExit();
    socketExit();
    consoleExit(NULL);
    return 0;
}
