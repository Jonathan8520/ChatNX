#include <switch.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <thread>
#include <atomic>
#include <string>

std::atomic<bool> g_serverRunning(false);
std::atomic<int> g_serverSocket(-1);
std::string g_iaResponse = "Pas encore de reponse.";

const char* INDEX_HTML = 
"<!DOCTYPE html>\n"
"<html>\n"
"<head>\n"
"    <meta charset=\"utf-8\">\n"
"    <title>Puter Switch Test</title>\n"
"    <script src=\"https://js.puter.com/v2/\"></script>\n"
"    <style>\n"
"        body { font-family: sans-serif; padding: 20px; background-color: #f0f0f0; }\n"
"        #log { background: white; padding: 10px; border-radius: 5px; height: 300px; overflow-y: auto; border: 1px solid #ccc; }\n"
"    </style>\n"
"</head>\n"
"<body>\n"
"    <h1>Test Puter.js sur Switch</h1>\n"
"    <div id=\"log\">Chargement en cours...</div>\n"
"    <script>\n"
"        const log = document.getElementById('log');\n"
"        function addLog(msg) {\n"
"            log.innerHTML += '<div>' + msg + '</div>';\n"
"        }\n"
"        async function testPuter() {\n"
"            try {\n"
"                addLog(\"Initialisation...\");\n"
"                addLog(\"Test de puter.ai.chat...\");\n"
"                const response = await puter.ai.chat(\"Dis 'Bonjour depuis la Switch' de maniere creative.\");\n"
"                addLog(\"<b>Reponse IA :</b> \" + response);\n"
"                addLog(\"Envoi de la reponse au serveur local...\");\n"
"                await fetch('/response', {\n"
"                    method: 'POST',\n"
"                    body: response\n"
"                });\n"
"                addLog(\"Test reussi ! Vous pouvez fermer cette fenetre (B ou +).\");\n"
"            } catch (err) {\n"
"                addLog(\"<span style='color:red'>Erreur : \" + err.message + \"</span>\");\n"
"            }\n"
"        }\n"
"        setTimeout(testPuter, 1000);\n"
"    </script>\n"
"</body>\n"
"</html>";

void sendResponse(int client_fd, const char* status, const char* content_type, const char* body) {
    char header[512];
    snprintf(header, sizeof(header), 
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "\r\n", status, content_type, strlen(body));
    send(client_fd, header, strlen(header), 0);
    send(client_fd, body, strlen(body), 0);
}

void httpServerThread() {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) return;

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(8080);

    if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        close(server_fd);
        return;
    }

    if (listen(server_fd, 5) < 0) {
        close(server_fd);
        return;
    }

    g_serverSocket = server_fd;
    g_serverRunning = true;

    while (g_serverRunning) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);
        
        if (client_fd < 0) {
            continue;
        }

        char buffer[2048] = {0};
        int valread = recv(client_fd, buffer, sizeof(buffer)-1, 0);
        
        if (valread > 0) {
            std::string req(buffer);
            if (req.find("GET /index.html") == 0 || req.find("GET / ") == 0) {
                sendResponse(client_fd, "200 OK", "text/html", INDEX_HTML);
            } else if (req.find("POST /response") == 0) {
                // Extract body simply
                size_t body_pos = req.find("\r\n\r\n");
                if (body_pos != std::string::npos) {
                    g_iaResponse = req.substr(body_pos + 4);
                }
                sendResponse(client_fd, "200 OK", "text/plain", "OK");
            } else {
                sendResponse(client_fd, "404 Not Found", "text/plain", "Not Found");
            }
        }
        close(client_fd);
    }
    close(server_fd);
}

void launchWebApplet() {
    WebWifiConfig config;
    
    u32 ip_address = 0;
    Result rc_nifm = nifmGetCurrentIpAddress(&ip_address);
    if (R_FAILED(rc_nifm)) {
        printf("Erreur nifmGetCurrentIpAddress: %08x\n", rc_nifm);
        return;
    }
    
    char url[256];
    snprintf(url, sizeof(url), "http://%d.%d.%d.%d:8080/index.html",
        (ip_address >> 0) & 0xFF, 
        (ip_address >> 8) & 0xFF, 
        (ip_address >> 16) & 0xFF, 
        (ip_address >> 24) & 0xFF);
        
    printf("URL du WebApplet: %s\n", url);
    
    Uuid uuid = {0};
    // Utiliser l'applet Captive Portal (WifiWebAuthApplet) pour esquiver
    // la verification des serveurs Nintendo (90DNS/Exosphere)
    // IMPORTANT: on passe 'url' aussi comme conntest_url, sinon il teste
    // les serveurs Nintendo et se ferme tout seul s'il a deja internet !
    webWifiCreate(&config, url, url, uuid, 0);
    
    WebWifiReturnValue reply;
    printf("Lancement de l'applet web (Wifi)...\n");
    Result rc = webWifiShow(&config, &reply);
    
    if (R_FAILED(rc)) {
        printf("Erreur webWifiShow : %08x\n", rc);
    } else {
        printf("Applet web quitte avec succes.\n");
    }
}

int main(int argc, char **argv) {
    consoleInit(NULL);
    nxlinkStdio(); // Rediriger stdout vers nxlink (PC)
    socketInitializeDefault();
    nifmInitialize(NifmServiceType_User);

    printf("Chatbot NRO Spike - Phase 0\n\n");
    printf("Demarrage du serveur HTTP local...\n");

    std::thread serverThread(httpServerThread);

    while (!g_serverRunning) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    printf("Serveur ecoute sur http://127.0.0.1:8080/\n\n");
    printf("Appuyez sur A pour lancer le WebApplet.\n");
    printf("Appuyez sur + pour quitter.\n\n");

    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    while(appletMainLoop()) {
        padUpdate(&pad);
        u64 kDown = padGetButtonsDown(&pad);

        if (kDown & HidNpadButton_Plus) break;

        if (kDown & HidNpadButton_A) {
            launchWebApplet();
            printf("Derniere reponse de l'IA recuperee :\n%s\n\n", g_iaResponse.c_str());
        }

        consoleUpdate(NULL);
    }

    printf("Fermeture...\n");
    g_serverRunning = false;
    if (g_serverSocket != -1) {
        close(g_serverSocket);
    }
    
    // serverThread.join(); // Might block on accept
    serverThread.detach();

    nifmExit();
    socketExit();
    consoleExit(NULL);
    return 0;
}
