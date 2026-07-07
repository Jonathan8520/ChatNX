#include <switch.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>
#include <dirent.h>
#include <sys/stat.h>

// ============================================================================
//  DESIGN SYSTEM — Palette de couleurs Cyber-Dark premium
// ============================================================================

namespace Theme {
    // Fonds d'écran
    static constexpr SDL_Color bgDeep         = {11, 14, 23, 255};    // Fond principal ultra sombre
    static constexpr SDL_Color bgSidebar      = {18, 22, 35, 255};    // Sidebar un peu plus claire
    static constexpr SDL_Color bgCard         = {26, 32, 50, 255};    // Cartes & Éléments de menu
    static constexpr SDL_Color bgElevated     = {35, 43, 67, 255};    // Boutons et champs actifs
    static constexpr SDL_Color bgHover        = {48, 59, 90, 255};    // État hover

    // Accents néon
    static constexpr SDL_Color accentCyan     = {0, 240, 255, 255};   // Cyan néon pour le glow / sélection
    static constexpr SDL_Color accentPurple   = {147, 51, 234, 255};  // Violet néon (secondaire)
    static constexpr SDL_Color accentMuted    = {45, 55, 85, 255};    // Bordures subtiles

    // Texte
    static constexpr SDL_Color textPrimary    = {243, 244, 246, 255}; // Blanc pur
    static constexpr SDL_Color textSecondary  = {156, 163, 175, 255}; // Gris clair
    static constexpr SDL_Color textMuted      = {107, 114, 128, 255}; // Gris sombre
    static constexpr SDL_Color textAccent     = {165, 243, 252, 255}; // Cyan clair

    // Sémantique
    static constexpr SDL_Color success        = {16, 185, 129, 255};
    static constexpr SDL_Color warning        = {245, 158, 11, 255};
    static constexpr SDL_Color error          = {239, 68, 68, 255};
    static constexpr SDL_Color errorBg        = {69, 26, 26, 255};

    // Bulles de chat
    static constexpr SDL_Color bubbleUser     = {59, 130, 246, 255};  // Bleu électrique
    static constexpr SDL_Color bubbleAssist   = {31, 41, 55, 255};    // Gris ardoise sombre

    // Scrollbar
    static constexpr SDL_Color scrollTrack     = {25, 25, 40, 255};
    static constexpr SDL_Color scrollThumb     = {80, 70, 180, 200};
    static constexpr int scrollW     = 6;

    // Boutons physiques Switch (Palette exacte)
    static constexpr SDL_Color btnA           = {239, 68, 68, 255};   // Rouge Switch
    static constexpr SDL_Color btnB           = {245, 158, 11, 255};  // Orange/Jaune Switch
    static constexpr SDL_Color btnX           = {59, 130, 246, 255};  // Bleu Switch
    static constexpr SDL_Color btnY           = {16, 185, 129, 255};  // Vert Switch
    static constexpr SDL_Color btnSystem      = {107, 114, 128, 255}; // Gris

    // Dimensions de mise en page
    static constexpr int sidebarW    = 320;   // Largeur de la barre latérale
    static constexpr int headerH     = 70;    // En-tête
    static constexpr int inputH      = 80;    // Zone de texte en bas
    static constexpr int borderR     = 10;    // Rayon des angles
}

// ============================================================================
//  CONFIGURATION & CONSTANTES
// ============================================================================

static const char* CONFIG_DIR  = "sdmc:/config/chatbotNX";
static const char* CONFIG_PATH = "sdmc:/config/chatbotNX/config.json";
static const char* HISTORY_PATH = "sdmc:/config/chatbotNX/conversations.cnx";
static const char* API_URL = "https://api.puter.com/puterai/openai/v1/chat/completions";
static const char* USAGE_URL = "https://api.puter.com/metering/usage";
static const char* MODELS[] = {
    "gpt-5.4-nano", "gpt-5-nano", "gpt-5-mini",
    "claude-haiku-4-5", "claude-sonnet-4-6", "gemini-2.5-flash", "deepseek-chat"
};
static const int MODEL_COUNT = sizeof(MODELS) / sizeof(MODELS[0]);
struct LanguageChoice { const char* code; const char* name; };
static const LanguageChoice LANGUAGES[] = {
    {"fr", "Français"}, {"en", "English"}, {"es", "Español"}, {"de", "Deutsch"},
    {"it", "Italiano"}, {"pt", "Português"}, {"nl", "Nederlands"}, {"tr", "Türkçe"},
    {"pl", "Polski"}, {"ru", "Russkiy"}, {"uk", "Ukraïns'ka"}, {"cs", "Čeština"},
    {"ro", "Română"}, {"el", "Elliniká"}, {"ar", "Al-'Arabiyyah"}, {"he", "Ivrit"},
    {"hi", "Hindi"}, {"id", "Bahasa Indonesia"}, {"vi", "Tiếng Việt"}, {"th", "Thai"},
    {"zh-CN", "简体中文"}, {"zh-TW", "繁體中文"}, {"ja", "日本語"}, {"ko", "한국어"},
    {"sv", "Svenska"}, {"no", "Norsk"}, {"da", "Dansk"}, {"fi", "Suomi"}
};
static const int LANGUAGE_COUNT = sizeof(LANGUAGES) / sizeof(LANGUAGES[0]);

struct Config {
    std::string token;
    std::string model = "gpt-5.4-nano";
    std::string language = "fr";
};

// ============================================================================
//  STRUCTURES DE DONNÉES
// ============================================================================

struct Message {
    std::string role;
    std::string text;
    std::string timestamp;
};

struct Conversation {
    std::string id;
    std::string title;
    std::string created;
    std::string updated;
    std::vector<Message> messages;
};

enum class Screen { Chat, Options, Models, Languages, Usage, ConfirmDelete };

struct AppState {
    Config config;
    std::vector<Message> messages;
    std::vector<Conversation> conversations;
    std::string conversationId;
    std::string conversationTitle;
    std::string conversationCreated;
    Screen screen = Screen::Chat;
    int menuSelection = 0;
    int conversationSelection = 0;
    int modelSelection = 0;
    int languageSelection = 0;
    unsigned long requestCount = 0;
    unsigned long estimatedTokens = 0;
    double quotaAllowance = 0;
    double quotaRemaining = 0;
    bool quotaLoaded = false;
    std::string quotaError;
    bool touchActive = false;
    float lastTouchY = 0;
    int repeatDirection = 0;
    Uint32 repeatAt = 0;
    std::atomic<bool> busy{false};
    std::mutex resultMutex;
    bool resultReady = false;
    std::string resultText;
    bool resultError = false;
    std::string status;
    int scrollOffset = 0;
    
    // UI Focus & Navigation System
    bool sidebarActive = false;
    int sidebarSelection = 1;       // 0: Model selector, 1: Conversation list, 2: Bottom buttons
    int sidebarBottomSelection = 0; // 0: New chat, 1: Options
    bool sidebarVisible = true;
    int sidebarOffset = 0;
    
    // Touch feedback
    Uint32 touchFlashUntil = 0;
    int touchFlashIndex = -1;
    
    // Quota loading (async)
    std::atomic<bool> quotaBusy{false};
    std::mutex quotaMutex;
    bool quotaResultReady = false;
};

struct QuotaJob {
    AppState* state;
    std::string token;
};

struct RequestJob {
    AppState* state;
    Config config;
    std::vector<Message> history;
    std::string imagePath;
};

// ============================================================================
//  INTERNATIONALISATION (i18n)
// ============================================================================

static const char* uiChoice(const Config& cfg, const char* en, const char* fr, const char* es,
                            const char* de, const char* it, const char* pt, const char* tr, const char* nl) {
    if (cfg.language == "fr") return fr;
    if (cfg.language == "es") return es;
    if (cfg.language == "de") return de;
    if (cfg.language == "it") return it;
    if (cfg.language == "pt") return pt;
    if (cfg.language == "tr") return tr;
    if (cfg.language == "nl") return nl;
    return en;
}

static const char* uiText(const Config& cfg, const char* key) {
    if (!strcmp(key, "ready")) return uiChoice(cfg,"READY","PRÊT","LISTO","BEREIT","PRONTO","PRONTO","HAZIR","GEREED");
    if (!strcmp(key, "thinking")) return uiChoice(cfg,"THINKING...","RÉFLEXION...","PENSANDO...","DENKT NACH...","RIFLESSIONE...","PENSANDO...","DÜŞÜNÜYOR...","DENKT NA...");
    if (!strcmp(key, "welcome")) return uiChoice(cfg,"Welcome to ChatbotNX","Bienvenue sur ChatbotNX","Bienvenido a ChatbotNX","Willkommen bei ChatbotNX","Benvenuto su ChatbotNX","Bem-vindo ao ChatbotNX","ChatbotNX'e hoş geldiniz","Welkom bij ChatbotNX");
    if (!strcmp(key, "start")) return uiChoice(cfg,"Press A to write a message.","Appuyez sur A pour écrire un message.","Pulsa A para escribir un mensaje.","Drücke A, um eine Nachricht zu schreiben.","Premi A per scrivere un messaggio.","Prima A para escrever uma mensagem.","Mesaj yazmak için A'ya basın.","Druk op A om een bericht te schrijven.");
    if (!strcmp(key, "write")) return uiChoice(cfg,"A  Write","A  Écrire","A  Escribir","A  Schreiben","A  Scrivi","A  Escrever","A  Yaz","A  Schrijven");
    if (!strcmp(key, "new")) return uiChoice(cfg,"X  New","X  Nouveau","X  Nuevo","X  Neu","X  Nuovo","X  Novo","X  Yeni","X  Nieuw");
    if (!strcmp(key, "conversations")) return uiChoice(cfg,"Conversations","Conversations","Conversaciones","Gespräche","Conversazioni","Conversas","Sohbetler","Gesprekken");
    if (!strcmp(key, "options")) return uiChoice(cfg,"Options","Options","Opciones","Optionen","Opzioni","Opções","Seçenekler","Opties");
    if (!strcmp(key, "back")) return uiChoice(cfg,"B  Back","B  Retour","B  Volver","B  Zurück","B  Indietro","B  Voltar","B  Geri","B  Terug");
    if (!strcmp(key, "model")) return uiChoice(cfg,"AI model","Modèle IA","Modelo de IA","KI-Modell","Modello IA","Modelo de IA","Yapay zekâ modeli","AI-model");
    if (!strcmp(key, "language")) return uiChoice(cfg,"Language","Langue","Idioma","Sprache","Lingua","Idioma","Dil","Taal");
    if (!strcmp(key, "usage")) return uiChoice(cfg,"Usage and quota","Usage et quota","Uso y cuota","Nutzung und Kontingent","Utilizzo e quota","Uso e cota","Kullanım ve kota","Gebruik en quotum");
    if (!strcmp(key, "token")) return uiChoice(cfg,"Change Puter token","Modifier le jeton Puter","Cambiar token de Puter","Puter-Token ändern","Cambia token Puter","Alterar token Puter","Puter jetonunu değiştir","Puter-token wijzigen");
    if (!strcmp(key, "analyze")) return uiChoice(cfg,"Analyze latest screenshot","Analyser la dernière capture","Analizar última captura","Letzten Screenshot analysieren","Analizza ultima schermata","Analisar última captura","Son ekran görüntüsünü analiz et","Laatste screenshot analyseren");
    if (!strcmp(key, "quit")) return uiChoice(cfg,"Quit ChatbotNX","Quitter ChatbotNX","Salir de ChatbotNX","ChatbotNX beenden","Esci da ChatbotNX","Sair do ChatbotNX","ChatbotNX'ten çık","ChatbotNX afsluiten");
    if (!strcmp(key, "choose_model")) return uiChoice(cfg,"Choose AI model","Choisir le modèle IA","Elegir modelo de IA","KI-Modell wählen","Scegli modèle IA","Escolher modelo de IA","Yapay zekâ modelini seçin","AI-model kiezen");
    if (!strcmp(key, "model_note")) return uiChoice(cfg,"Cost and capabilities vary by model.","Le coût et les capacités varient selon le modèle.","El coste y las capacités varían según le modèle.","Kosten und Fähigkeiten variieren je nach Modell.","Costi e capacità variano per modèle.","Custo e capacités variam conforme le modèle.","Maliyet ve yetenekler modele göre değişir.","Kosten en mogelijkheden variëren per model.");
    if (!strcmp(key, "response_language")) return uiChoice(cfg,"Response language","Langue des réponses","Idioma de respuesta","Antwortsprache","Lingua di risposta","Idioma de resposta","Yanıt dili","Antwoordtaal");
    if (!strcmp(key, "languages_available")) return uiChoice(cfg,"28 languages available","28 langues disponibles","28 idiomas disponibles","28 Sprachen verfügbar","28 lingue disponibili","28 idiomas disponíveis","28 dil mevcut","28 talen beschikbaar");
    if (!strcmp(key, "usage_title")) return uiChoice(cfg,"ChatbotNX usage","Usage ChatbotNX","Uso de ChatbotNX","ChatbotNX-Nutzung","Utilizzo ChatbotNX","Uso do ChatbotNX","ChatbotNX kullanımı","ChatbotNX-gebruik");
    if (!strcmp(key, "refresh")) return uiChoice(cfg,"A Refresh","A Actualiser","A Actualizar","A Aktualisieren","A Aggiorna","A Atualizar","A Yenile","A Vernieuwen");
    if (!strcmp(key, "usage_quota")) return uiChoice(cfg,"Quota used","Quota utilisé","Cuota utilizada","Kontingent genutzt","Quota utilizzata","Cota utilizada","Kota kullanıldı","Quotum gebruikt");
    if (!strcmp(key, "remaining")) return uiChoice(cfg,"Remaining","Restant","Restante","Verbleibend","Rimanente","Restante","Kalan","Resterend");
    if (!strcmp(key, "usage_info")) return uiChoice(cfg,"Monthly data provided by Puter in real time.","Données mensuelles fournies par Puter en temps réel.","Datos mensuales proporcionados por Puter en tiempo real.","Monatliche Daten von Puter in Echtzeit.","Dati mensili forniti da Puter in tempo reale.","Dados mensais fornecidos por Puter em tempo real.","Puter tarafından gerçek zamanlı aylık veriler.","Maandelijkse gegevens van Puter in realtime.");
    if (!strcmp(key, "saved_conversations")) return uiChoice(cfg,"Saved conversations","Conversations sauvegardées","Conversaciones guardadas","Gespeicherte Gespräche","Conversazioni salvate","Conversas salvas","Kayıtlı sohbetler","Opgeslagen gesprekken");
    if (!strcmp(key, "none_saved")) return uiChoice(cfg,"No saved conversations","Aucune conversation sauvegardée","Sin conversaciones guardadas","Keine gespeicherten Gespräche","Nessuna conversazione salvata","Nenhuma conversa salva","Kayıtlı sohbet yok","Geen opgeslagen gesprekken");
    if (!strcmp(key, "manage_conversation")) return uiChoice(cfg,"Manage conversation","Gérer la conversation","Gestionar conversación","Gespräch verwalten","Gestisci conversazione","Gerenciar conversa","Sohbeti yönet","Gesprek beheren");
    if (!strcmp(key, "rename")) return uiChoice(cfg,"Rename","Renommer","Renombrar","Umbenennen","Rinomina","Renomear","Yeniden adlandır","Hernoemen");
    if (!strcmp(key, "delete")) return uiChoice(cfg,"Delete","Supprimer","Eliminar","Löschen","Elimina","Excluir","Sil","Verwijderen");
    if (!strcmp(key, "you")) return uiChoice(cfg,"YOU","VOUS","TÚ","DU","TU","VOCÊ","SEN","JIJ");
    if (!strcmp(key, "error_label")) return uiChoice(cfg,"ERROR","ERREUR","ERROR","FEHLER","ERRORE","ERRO","HATA","FOUT");
    if (!strcmp(key, "assistant_label")) return "CHATBOTNX";
    if (!strcmp(key, "new_conversation")) return uiChoice(cfg,"New conversation","Nouvelle conversation","Nueva conversación","Neues Gespräch","Nuova conversazione","Nova conversa","Yeni sohbet","Nieuw gesprek");
    if (!strcmp(key, "new_conv_status")) return uiChoice(cfg,"New conversation.","Nouvelle conversation.","Nueva conversación.","Neues Gespräch.","Nuova conversazione.","Nova conversa.","Yeni sohbet.","Nieuw gesprek.");
    if (!strcmp(key, "response_received")) return uiChoice(cfg,"Response received. A: continue","Réponse reçue. A: continuer","Respuesta recibida. A: continuar","Antwort erhalten. A: weiter","Risposta ricevuta. A: continua","Resposta recebida. A: continuar","Yanıt alındı. A: devam","Antwoord ontvangen. A: doorgaan");
    if (!strcmp(key, "request_failed")) return uiChoice(cfg,"Request failed.","La requête a échoué.","La solicitud ha fallado.","Anfrage fehlgeschlagen.","Richiesta fallita.","A solicitação falhou.","İstek başarısız.","Verzoek mislukt.");
    if (!strcmp(key, "ai_thinking")) return uiChoice(cfg,"Puter is thinking...","Puter réfléchit...","Puter está pensando...","Puter denkt nach...","Puter sta riflettendo...","Puter está pensando...","Puter düşünüyor...","Puter denkt na...");
    if (!strcmp(key, "loading_quota")) return uiChoice(cfg,"Loading Puter quota...","Chargement du quota Puter...","Cargando cuota de Puter...","Lade Puter-Kontingent...","Caricamento quota Puter...","Carregando cota Puter...","Puter kotası yükleniyor...","Puter-quotum laden...");
    if (!strcmp(key, "model_selected")) return uiChoice(cfg,"Model selected: ","Modèle sélectionné : ","Modelo seleccionado: ","Modell ausgewählt: ","Modello selezionato: ","Modelo selecionado: ","Model seçildi: ","Model geselecteerd: ");
    if (!strcmp(key, "lang_selected")) return uiChoice(cfg,"Language selected: ","Langue sélectionnée : ","Idioma seleccionado: ","Sprache ausgewählt: ","Lingua selezionata: ","Idioma selecionado: ","Dil seçildi: ","Taal geselecteerd: ");
    if (!strcmp(key, "no_capture")) return uiChoice(cfg,"No capture found in Nintendo/Album.","Aucune capture trouvée dans Nintendo/Album.","Ninguna captura encontrada en Nintendo/Album.","Kein Screenshot in Nintendo/Album gefunden.","Nessuna cattura trouvée dans Nintendo/Album.","Nenhuma captura encontrada em Nintendo/Album.","Nintendo/Album'da ekran görüntüsü bulunamadı.","Geen screenshot gevonden in Nintendo/Album.");
    if (!strcmp(key, "capture_title")) return uiChoice(cfg,"Screenshot analysis","Analyse d'une capture","Análisis de captura","Screenshot-Analyse","Analisi screenshot","Análise de captura","Ekran görüntüsü analizi","Screenshot-analyse");
    if (!strcmp(key, "confirm_delete")) return uiChoice(cfg,"Really delete this conversation?","Supprimer cette conversation ?","¿Eliminar esta conversación?","Dieses Gespräch wirklich löschen?","Eliminare questa conversazione?","Excluir esta conversa?","Bu sohbeti silmek istediğinize emin misiniz?","Dit gesprek echt verwijderen?");
    if (!strcmp(key, "yes_delete")) return uiChoice(cfg,"A  Yes, delete","A  Oui, supprimer","A  Sí, eliminar","A  Ja, löschen","A  Sì, elimina","A  Sim, excluir","A  Evet, sil","A  Ja, verwijderen");
    if (!strcmp(key, "no_cancel")) return uiChoice(cfg,"B  Cancel","B  Annuler","B  Cancelar","B  Abbrechen","B  Annulla","B  Cancelar","B  İptal","B  Annuleren");
    if (!strcmp(key, "config_required")) return uiChoice(cfg,"Puter configuration required","Configuration Puter requise","Configuración de Puter necesaria","Puter-Konfiguration erforderlich","Configurazione Puter necessaria","Configuração do Puter nécessaire","Puter yapılandırması gerekli","Puter-configuratie vereist");
    if (!strcmp(key, "scan_qr")) return uiChoice(cfg,"Scan this QR code with your phone","Scannez ce QR code avec votre téléphone","Escanee este código QR con su teléfono","Scannen Sie diesen QR-Code mit Ihrem Handy","Scansiona questo codice QR con il tuo telefono","Escaneie este código QR com seu celular","Bu QR kodunu telefonunuzla tarayın","Scan deze QR-code met uw telefoon");
    if (!strcmp(key, "step1")) return uiChoice(cfg,"1. Open the Puter dashboard","1. Ouvrez le tableau de bord Puter","1. Abra el panel de Puter","1. Öffnen Sie das Puter-Dashboard","1. Apri la dashboard di Puter","1. Abra o painel do Puter","1. Puter panelini açın","1. Open het Puter-dashboard");
    if (!strcmp(key, "step2")) return uiChoice(cfg,"2. Create an API Token","2. Créez un API Token","2. Cree un token de API","2. Erstellen Sie einen API-Token","2. Crea un API Token","2. Crie um API Token","2. Bir API Jetonu oluşturun","2. Maak een API-token aan");
    if (!strcmp(key, "step3")) return uiChoice(cfg,"3. Save it in config.json","3. Enregistrez-le dans config.json","3. Guárdelo en config.json","3. Speichern Sie ihn in config.json","3. Salvalo in config.json","3. Salve-o em config.json","3. config.json'a kaydedin","3. Sla het op in config.json");
    if (!strcmp(key, "reload_config")) return uiChoice(cfg,"A  Reload configuration","A  Recharger la configuration","A  Recargar configuración","A  Konfiguration neu laden","A  Ricarica configurazione","A  Recarregar configuração","A  Yapılandırmayı yeniden yükle","A  Configuratie herladen");
    if (!strcmp(key, "enter_token")) return uiChoice(cfg,"Y  Enter token manually","Y  Saisir le jeton manuellement","Y  Introducir token manualmente","Y  Token manuell eingeben","Y  Inserisci token manualmente","Y  Inserir token manualmente","Y  Jetonu elle girin","Y  Token handmatig invoeren");
    if (!strcmp(key, "token_hidden")) return uiChoice(cfg,"The token is hidden and never shown in logs.","Le jeton est masqué et ne sera jamais affiché dans les logs.","El token está oculto y nunca se muestra en los registros.","Das Token is verborgen und wird nie in den Logs angezeigt.","Il token è nascosto et ne sera jamais affiché dans les logs.","O token está oculto e nunca é shown nos logs.","Jeton gizlidir et ne sera jamais affiché dans les logs.","Het token is verborgen en wordt nooit in de logs getoond.");
    if (!strcmp(key, "token_missing")) return uiChoice(cfg,"Token missing: edit /config/chatbotNX/config.json on SD card.","Jeton manquant: editez /config/chatbotNX/config.json sur la carte SD.","Token ausente: edite /config/chatbotNX/config.json en la tarjeta SD.","Token fehlt: Bearbeiten Sie /config/chatbotNX/config.json auf der SD-Karte.","Token mancante: modifica /config/chatbotNX/config.json sulla scheda SD.","Token ausente: edite /config/chatbotNX/config.json no cartão SD.","Jeton eksik: SD karttaki /config/chatbotNX/config.json'ı düzenleyin.","Token ontbreekt: bewerk /config/chatbotNX/config.json op de SD-kaart.");
    if (!strcmp(key, "token_saved")) return uiChoice(cfg,"Puter token saved. A: start","Jeton Puter enregistré. A: commencer","Token de Puter guardado. A: iniciar","Puter-Token gespeichert. A: starten","Token Puter salvato. A: inizia","Token Puter salvo. A: iniciar","Puter jetonu kaydedildi. A: başla","Puter-token opgeslagen. A: starten");
    if (!strcmp(key, "config_reloaded")) return uiChoice(cfg,"Configuration reloaded.","Configuration rechargée.","Configuración recargada.","Konfiguration neu geladen.","Configurazione ricaricata.","Configuração recarregada.","Yapılandırma yeniden yüklendi.","Configuratie herladen.");
    if (!strcmp(key, "add_token_first")) return uiChoice(cfg,"Add your Puter token to config.json first.","Ajoutez d'abord votre jeton Puter dans config.json.","Añada primero su token Puter en config.json.","Fügen Sie zuerst Ihr Puter-Token in config.json hinzu.","Aggiungi prima il tuo token Puter in config.json.","Adicione primeiro o seu token Puter em config.json.","Önce Puter jetonunuzu config.json'a ekleyin.","Voeg eerst uw Puter-token toe aan config.json.");
    if (!strcmp(key, "save_error")) return uiChoice(cfg,"Unable to save config.json.","Impossible d'enregistrer config.json.","No se puede guardar config.json.","config.json konnte nicht gespeichert werden.","Impossibile salvare config.json.","Não foi possível salvare config.json.","config.json kaydedilemedi.","Kan config.json niet opslaan.");
    
    // New UX keys
    if (!strcmp(key, "selected_model_label")) return uiChoice(cfg, "SELECTED MODEL", "MODÈLE SÉLECTIONNÉ", "MODELO SELECCIONADO", "AUSGEWÄHLTES MODELL", "MODELLO SELEZIONATO", "MODELO SELECIONADO", "SEÇİLEN MODEL", "GESELECTEERD MODEL");
    if (!strcmp(key, "active_label")) return uiChoice(cfg, "Active", "Actif", "Activo", "Aktiv", "Attivo", "Ativo", "Aktif", "Actief");
    if (!strcmp(key, "usage_desc")) return uiChoice(cfg, "Check your Puter monthly usage", "Consulter le quota mensuel gratuit", "Consultar la cuota mensual gratuita", "Überprüfen Sie Ihr monatliches Kontingent", "Controlla la tua quota mensile", "Verifique sua cota mensal", "Aylık kotanızı kontrol edin", "Controleer uw maandelijkse quotum");
    if (!strcmp(key, "token_desc")) return uiChoice(cfg, "Update your Puter API token", "Mettre à jour le jeton d'accès Puter", "Actualizar el token de API de Puter", "Puter-API-Token aktualisieren", "Aggiorna il token API Puter", "Atualizar o token API Puter", "Puter API jetonunu güncelle", "Puter API-token bijwerken");
    if (!strcmp(key, "analyze_desc")) return uiChoice(cfg, "Analyze the latest album screenshot", "Analyser la dernière capture d'écran", "Analizar la última captura de pantalla", "Letzten Screenshot analysieren", "Analizza l'ultimo screenshot", "Analisar a última captura de tela", "Son ekran görüntüsünü analiz et", "Laatste screenshot analyseren");
    if (!strcmp(key, "quit_desc")) return uiChoice(cfg, "Exit ChatbotNX safely", "Quitter proprement l'application", "Salir de la aplicación de forma segura", "ChatbotNX sicher beenden", "Esci da ChatbotNX in sicurezza", "Sair do ChatbotNX com segurança", "ChatbotNX'ten güvenli bir şekilde çık", "ChatbotNX veilig afsluiten");
    if (!strcmp(key, "validate")) return uiChoice(cfg, "A  Validate", "A  Valider", "A  Validar", "A  Bestätigen", "A  Conferma", "A  Validar", "A  Doğrula", "A  Valideren");
    if (!strcmp(key, "choose")) return uiChoice(cfg, "A  Choose", "A  Choisir", "A  Elegir", "A  Wählen", "A  Scegli", "A  Escolher", "A  Seç", "A  Kiezen");

    return key;
}

// ============================================================================
//  UTILITAIRES BAS NIVEAU
// ============================================================================

static std::string nowText() {
    std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    char out[32];
    std::strftime(out, sizeof(out), "%Y-%m-%d %H:%M", &tm);
    return out;
}

static std::string newId() {
    static unsigned counter = 0;
    return std::to_string((unsigned long long)std::time(nullptr)) + "-" + std::to_string(++counter);
}

static std::string storageEscape(const std::string& value) {
    std::string out;
    for (char c : value) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out += c;
    }
    return out;
}

static std::string storageUnescape(const std::string& value) {
    std::string out;
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '\\' || i + 1 >= value.size()) { out += value[i]; continue; }
        char c = value[++i];
        if (c == 'n') out += '\n';
        else if (c == 'r') out += '\r';
        else if (c == 't') out += '\t';
        else out += c;
    }
    return out;
}

static std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t end = line.find('\t', start);
        out.push_back(line.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

static std::string jsonEscape(const std::string& value) {
    std::string out;
    out.reserve(value.size() + 16);
    for (unsigned char c : value) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c >= 0x20) out += (char)c;
                break;
        }
    }
    return out;
}

static std::string base64Encode(const std::string& data) {
    static const char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        unsigned value = (unsigned char)data[i] << 16;
        if (i + 1 < data.size()) value |= (unsigned char)data[i + 1] << 8;
        if (i + 2 < data.size()) value |= (unsigned char)data[i + 2];
        out += chars[(value >> 18) & 63]; out += chars[(value >> 12) & 63];
        out += i + 1 < data.size() ? chars[(value >> 6) & 63] : '=';
        out += i + 2 < data.size() ? chars[value & 63] : '=';
    }
    return out;
}

static bool imageExtension(const std::string& path) {
    size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return false;
    std::string ext = path.substr(dot);
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    return ext == ".jpg" || ext == ".jpeg" || ext == ".png";
}

static unsigned long long albumDateKey(const CapsAlbumFileDateTime& d) {
    return (((((((unsigned long long)d.year * 13 + d.month) * 32 + d.day) * 24 + d.hour)
        * 60 + d.minute) * 60 + d.second) * 256 + d.id);
}

// ============================================================================
//  DESSIN PRINCIPAL (FONCTIONS GRAPHIQUES)
// ============================================================================

static void drawText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text,
                     int x, int y, SDL_Color c) {
    if (text.empty()) return;
    SDL_Surface* surface = TTF_RenderUTF8_Blended(font, text.c_str(), c);
    if (!surface) return;
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
    if (texture) {
        SDL_Rect dst{x, y, surface->w, surface->h};
        SDL_RenderCopy(renderer, texture, nullptr, &dst);
        SDL_DestroyTexture(texture);
    }
    SDL_FreeSurface(surface);
}

static std::vector<std::string> wrapText(TTF_Font* font, const std::string& text, int maxWidth) {
    std::vector<std::string> lines;
    size_t paragraphStart = 0;
    while (paragraphStart <= text.size()) {
        size_t paragraphEnd = text.find('\n', paragraphStart);
        std::string paragraph = text.substr(paragraphStart,
            paragraphEnd == std::string::npos ? std::string::npos : paragraphEnd - paragraphStart);
        std::string line;
        size_t pos = 0;
        while (pos < paragraph.size()) {
            while (pos < paragraph.size() && paragraph[pos] == ' ') ++pos;
            size_t end = paragraph.find(' ', pos);
            std::string word = paragraph.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
            std::string candidate = line.empty() ? word : line + " " + word;
            int width = 0;
            TTF_SizeUTF8(font, candidate.c_str(), &width, nullptr);
            if (!line.empty() && width > maxWidth) {
                lines.push_back(line);
                line = word;
            } else {
                line = candidate;
            }
            if (end == std::string::npos) break;
            pos = end + 1;
        }
        if (!line.empty()) lines.push_back(line);
        else if (paragraph.empty()) lines.push_back("");
        if (paragraphEnd == std::string::npos) break;
        paragraphStart = paragraphEnd + 1;
    }
    return lines;
}

static void fillRect(SDL_Renderer* renderer, int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    SDL_Rect rect{x, y, w, h};
    SDL_RenderFillRect(renderer, &rect);
}

static void fillRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c) {
    if (r <= 0 || w <= 0 || h <= 0) { fillRect(renderer, x, y, w, h, c); return; }
    r = std::min(r, std::min(w / 2, h / 2));
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    
    SDL_Rect rects[3] = {
        {x + r, y, w - 2 * r, h},
        {x, y + r, r, h - 2 * r},
        {x + w - r, y + r, r, h - 2 * r}
    };
    SDL_RenderFillRects(renderer, rects, 3);
    
    for (int dy = 0; dy < r; dy++) {
        int dx = (int)std::sqrt((double)(r * r - (r - dy) * (r - dy)));
        SDL_RenderDrawLine(renderer, x + r - dx, y + dy, x + r, y + dy);
        SDL_RenderDrawLine(renderer, x + w - r, y + dy, x + w - r + dx - 1, y + dy);
        SDL_RenderDrawLine(renderer, x + r - dx, y + h - dy - 1, x + r, y + h - dy - 1);
        SDL_RenderDrawLine(renderer, x + w - r, y + h - dy - 1, x + w - r + dx - 1, y + h - dy - 1);
    }
}

static void drawRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c) {
    if (r <= 0 || w <= 0 || h <= 0) {
        SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
        SDL_Rect rect{x, y, w, h};
        SDL_RenderDrawRect(renderer, &rect);
        return;
    }
    r = std::min(r, std::min(w / 2, h / 2));
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    
    SDL_RenderDrawLine(renderer, x + r, y, x + w - r - 1, y);
    SDL_RenderDrawLine(renderer, x + r, y + h - 1, x + w - r - 1, y + h - 1);
    SDL_RenderDrawLine(renderer, x, y + r, x, y + h - r - 1);
    SDL_RenderDrawLine(renderer, x + w - 1, y + r, x + w - 1, y + h - r - 1);
    
    for (int dy = 0; dy < r; dy++) {
        int dx = (int)std::sqrt((double)(r * r - (r - dy) * (r - dy)));
        SDL_RenderDrawPoint(renderer, x + r - dx, y + dy);
        SDL_RenderDrawPoint(renderer, x + w - r + dx - 1, y + dy);
        SDL_RenderDrawPoint(renderer, x + r - dx, y + h - dy - 1);
        SDL_RenderDrawPoint(renderer, x + w - r + dx - 1, y + h - dy - 1);
    }
}

static void drawButtonIcon(SDL_Renderer* renderer, TTF_Font* font, const std::string& label, int cx, int cy, SDL_Color bg) {
    int r = 13;
    fillRoundedRect(renderer, cx - r, cy - r, r * 2, r * 2, r, bg);
    int w = 0, h = 0;
    TTF_SizeUTF8(font, label.c_str(), &w, &h);
    drawText(renderer, font, label, cx - w / 2, cy - h / 2 - 1, Theme::textPrimary);
}

static void drawShoulderButtonIcon(SDL_Renderer* renderer, TTF_Font* font, const std::string& label, int cx, int cy, SDL_Color bg) {
    int w = 32, h = 18;
    fillRoundedRect(renderer, cx - w / 2, cy - h / 2, w, h, 5, bg);
    drawRoundedRect(renderer, cx - w / 2, cy - h / 2, w, h, 5, Theme::accentMuted);
    int tw = 0, th = 0;
    TTF_SizeUTF8(font, label.c_str(), &tw, &th);
    drawText(renderer, font, label, cx - tw / 2, cy - th / 2 - 1, Theme::textPrimary);
}

static void drawSwitchActionButton(SDL_Renderer* renderer, TTF_Font* font, const std::string& btnText, const std::string& labelText, int x, int y, int w, int h, SDL_Color btnBg, bool focused) {
    fillRoundedRect(renderer, x, y, w, h, 8, Theme::bgCard);
    drawRoundedRect(renderer, x, y, w, h, 8, focused ? Theme::accentCyan : Theme::accentMuted);
    
    int cy = y + h / 2;
    drawButtonIcon(renderer, font, btnText, x + 24, cy, btnBg);
    
    int tw = 0, th = 0;
    TTF_SizeUTF8(font, labelText.c_str(), &tw, &th);
    drawText(renderer, font, labelText, x + 48, cy - th / 2 - 1, Theme::textPrimary);
}

static bool languageNeedsUnicodeFont(const std::string& code) {
    return code == "ar" || code == "he" || code == "hi" || code == "vi" || code == "th" ||
           code == "zh-CN" || code == "zh-TW" || code == "ko";
}

static int messageHeight(TTF_Font* font, const Message& message, int width) {
    return 44 + (int)wrapText(font, message.text, width - 36).size() * 27;
}

static void drawScrollbar(SDL_Renderer* renderer, int x, int viewY, int viewH, int contentH, int scrollOffset) {
    if (contentH <= viewH) return;
    int trackH = viewH - 20;
    int thumbH = std::max(30, trackH * viewH / contentH);
    int maxScroll = contentH - viewH;
    int thumbY = 10 + (scrollOffset * (trackH - thumbH)) / std::max(1, maxScroll);

    fillRoundedRect(renderer, x, viewY + 10, Theme::scrollW, trackH, Theme::scrollW / 2, Theme::scrollTrack);
    fillRoundedRect(renderer, x, viewY + thumbY, Theme::scrollW, thumbH, Theme::scrollW / 2, Theme::scrollThumb);
}

// ============================================================================
//  ALBUM PHOTO RECURSIF
// ============================================================================

static void findLatestImageRec(const std::string& directory, int depth,
                               std::string& bestPath, time_t& bestTime) {
    if (depth > 6) return;
    DIR* dir = opendir(directory.c_str());
    if (!dir) return;
    dirent* entry;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        std::string path = directory + "/" + entry->d_name;
        struct stat st{};
        if (stat(path.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) findLatestImageRec(path, depth + 1, bestPath, bestTime);
        else if (imageExtension(path) && st.st_mtime >= bestTime) { bestTime = st.st_mtime; bestPath = path; }
    }
    closedir(dir);
}

static std::string loadLatestImageFromAlbumService() {
    Result rc = capsaInitialize();
    if (R_FAILED(rc)) { printf("[ALBUM] capsaInitialize: 0x%08x\n", rc); return {}; }
    CapsAlbumEntry best{};
    bool found = false;
    unsigned long long bestKey = 0;
    for (CapsAlbumStorage storage : {CapsAlbumStorage_Sd, CapsAlbumStorage_Nand}) {
        u64 count = 0;
        rc = capsaGetAlbumFileCount(storage, &count);
        if (R_FAILED(rc) || count == 0 || count > 20000) continue;
        std::vector<CapsAlbumEntry> entries((size_t)count);
        u64 written = 0;
        rc = capsaGetAlbumFileList(storage, &written, entries.data(), count);
        if (R_FAILED(rc)) continue;
        for (u64 i = 0; i < written; ++i) {
            u8 type = entries[i].file_id.content;
            if (type != CapsAlbumFileContents_ScreenShot && type != CapsAlbumFileContents_ExtraScreenShot) continue;
            unsigned long long key = albumDateKey(entries[i].file_id.datetime);
            if (!found || key > bestKey) { best = entries[i]; bestKey = key; found = true; }
        }
    }
    std::string result;
    if (found && best.size > 0 && best.size <= 16 * 1024 * 1024) {
        std::vector<unsigned char> bytes((size_t)best.size);
        u64 actual = 0;
        rc = capsaLoadAlbumFile(&best.file_id, &actual, bytes.data(), bytes.size());
        if (R_SUCCEEDED(rc) && actual > 0) {
            result = std::string(CONFIG_DIR) + "/latest_capture.jpg";
            FILE* f = fopen(result.c_str(), "wb");
            if (!f || fwrite(bytes.data(), 1, (size_t)actual, f) != actual) result.clear();
            if (f) fclose(f);
        }
    }
    capsaExit();
    return result;
}

static std::string findLatestAlbumImage() {
    std::string serviceImage = loadLatestImageFromAlbumService();
    if (!serviceImage.empty()) return serviceImage;
    std::string path;
    time_t latest = 0;
    findLatestImageRec("sdmc:/Nintendo/Album", 0, path, latest);
    return path;
}

// ============================================================================
//  PERSISTANCE / CONVERSATIONS / CONFIG
// ============================================================================

static bool saveConversations(const std::vector<Conversation>& conversations) {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(HISTORY_PATH, "wb");
    if (!f) return false;
    fputs("CHATBOTNX2\n", f);
    for (const Conversation& c : conversations) {
        fprintf(f, "C\t%s\t%s\t%s\t%s\n", storageEscape(c.id).c_str(),
                storageEscape(c.title).c_str(), storageEscape(c.created).c_str(),
                storageEscape(c.updated).c_str());
        for (const Message& m : c.messages)
            fprintf(f, "M\t%s\t%s\t%s\n", storageEscape(m.role).c_str(),
                    storageEscape(m.timestamp).c_str(), storageEscape(m.text).c_str());
        fputs("E\n", f);
    }
    fclose(f);
    return true;
}

static std::string readLineFromFile(FILE* f) {
    std::string line;
    int c;
    while ((c = fgetc(f)) != EOF) {
        if (c == '\n') break;
        if (c != '\r') line += (char)c;
    }
    return line;
}

static std::vector<Conversation> loadConversations() {
    std::vector<Conversation> out;
    FILE* f = fopen(HISTORY_PATH, "rb");
    if (!f) return out;
    Conversation current;
    bool active = false;
    readLineFromFile(f);
    while (!feof(f)) {
        std::string line = readLineFromFile(f);
        if (line.empty() && feof(f)) break;
        std::vector<std::string> p = splitTabs(line);
        if (p.size() >= 5 && p[0] == "C") {
            current = Conversation{};
            current.id = storageUnescape(p[1]); current.title = storageUnescape(p[2]);
            current.created = storageUnescape(p[3]); current.updated = storageUnescape(p[4]);
            active = true;
        } else if (active && p.size() >= 4 && p[0] == "M") {
            current.messages.push_back({storageUnescape(p[1]), storageUnescape(p[3]), storageUnescape(p[2])});
        } else if (active && p[0] == "E") {
            out.push_back(current); active = false;
        }
    }
    if (active) out.push_back(current);
    fclose(f);
    return out;
}

static std::string readFile(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return {};
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::string out;
    if (size > 0) {
        out.resize((size_t)size);
        fread(&out[0], 1, out.size(), f);
    }
    fclose(f);
    return out;
}

static std::string jsonStringValue(const std::string& json, const char* key) {
    std::string marker = std::string("\"") + key + "\"";
    size_t pos = json.find(marker);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + marker.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    std::string value;
    bool escape = false;
    for (size_t i = pos + 1; i < json.size(); ++i) {
        char c = json[i];
        if (escape) {
            switch (c) {
                case 'n': value += '\n'; break;
                case 'r': value += '\r'; break;
                case 't': value += '\t'; break;
                case '"': value += '"'; break;
                case '\\': value += '\\'; break;
                default: value += c; break;
            }
            escape = false;
        } else if (c == '\\') {
            escape = true;
        } else if (c == '"') {
            return value;
        } else {
            value += c;
        }
    }
    return {};
}

static bool writeConfigTemplate() {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(CONFIG_PATH, "wb");
    if (!f) return false;
    const char* tpl =
        "{\n"
        "  \"puter_token\": \"COLLEZ_VOTRE_JETON_ICI\",\n"
        "  \"model\": \"gpt-5.4-nano\",\n"
        "  \"language\": \"fr\"\n"
        "}\n";
    fwrite(tpl, 1, strlen(tpl), f);
    fclose(f);
    return true;
}

static Config loadConfig(bool& created) {
    created = false;
    std::string json = readFile(CONFIG_PATH);
    if (json.empty()) {
        created = writeConfigTemplate();
        json = readFile(CONFIG_PATH);
    }
    Config cfg;
    cfg.token = jsonStringValue(json, "puter_token");
    std::string model = jsonStringValue(json, "model");
    std::string language = jsonStringValue(json, "language");
    if (!model.empty()) cfg.model = model;
    if (!language.empty()) cfg.language = language;
    if (cfg.token == "COLLEZ_VOTRE_JETON_ICI") cfg.token.clear();
    return cfg;
}

static bool saveConfig(const Config& cfg) {
    mkdir("sdmc:/config", 0777);
    mkdir(CONFIG_DIR, 0777);
    FILE* f = fopen(CONFIG_PATH, "wb");
    if (!f) return false;
    std::string json = "{\n  \"puter_token\": \"" + jsonEscape(cfg.token)
        + "\",\n  \"model\": \"" + jsonEscape(cfg.model)
        + "\",\n  \"language\": \"" + jsonEscape(cfg.language) + "\"\n}\n";
    bool ok = fwrite(json.data(), 1, json.size(), f) == json.size();
    fclose(f);
    return ok;
}

static void updateSelectionToCurrent(AppState& state) {
    for (size_t i = 0; i < state.conversations.size(); ++i) {
        if (state.conversations[i].id == state.conversationId) {
            state.conversationSelection = (int)i;
            return;
        }
    }
}

static void storeCurrentConversation(AppState& state) {
    if (state.conversationId.empty() || state.messages.empty()) return;
    std::string updated = nowText();
    auto it = std::find_if(state.conversations.begin(), state.conversations.end(),
        [&](const Conversation& c) { return c.id == state.conversationId; });
    Conversation snapshot{state.conversationId, state.conversationTitle,
        state.conversationCreated, updated, state.messages};
    if (it == state.conversations.end()) {
        state.conversations.insert(state.conversations.begin(), snapshot);
    } else {
        *it = snapshot;
        std::rotate(state.conversations.begin(), it, it + 1);
    }
    saveConversations(state.conversations);
    updateSelectionToCurrent(state);
}

static void beginConversation(AppState& state) {
    storeCurrentConversation(state);
    state.messages.clear();
    state.conversationId = newId();
    state.conversationTitle = uiText(state.config, "new_conversation");
    state.conversationCreated = nowText();
    state.scrollOffset = 0;
    state.conversationSelection = 0;
}

static void loadConversation(AppState& state, int index) {
    if (index < 0 || index >= (int)state.conversations.size()) return;
    const Conversation target = state.conversations[index];
    storeCurrentConversation(state);
    state.conversationId = target.id; 
    state.conversationTitle = target.title;
    state.conversationCreated = target.created; 
    state.messages = target.messages;
    state.scrollOffset = 1000000;
    updateSelectionToCurrent(state);
}

static std::string cleanAssistantText(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size();) {
        unsigned char c = (unsigned char)text[i];
        if (i + 1 < text.size() && ((text[i] == '*' && text[i+1] == '*') ||
            (text[i] == '_' && text[i+1] == '_'))) { i += 2; continue; }
        if (text[i] == '`') { ++i; continue; }
        if ((i == 0 || text[i-1] == '\n') && text[i] == '#') {
            while (i < text.size() && (text[i] == '#' || text[i] == ' ')) ++i;
            continue;
        }
        int bytes = c < 0x80 ? 1 : ((c & 0xE0) == 0xC0 ? 2 : ((c & 0xF0) == 0xE0 ? 3 : 4));
        if (bytes == 4) { i += std::min((size_t)4, text.size() - i); continue; }
        out.append(text, i, std::min((size_t)bytes, text.size() - i));
        i += bytes;
    }
    return out;
}

// ============================================================================
//  JSON PARSING
// ============================================================================

static bool parseJsonStringAt(const std::string& json, size_t quote, std::string& out) {
    if (quote >= json.size() || json[quote] != '"') return false;
    out.clear();
    for (size_t i = quote + 1; i < json.size(); ++i) {
        char c = json[i];
        if (c == '"') return true;
        if (c != '\\') {
            out += c;
            continue;
        }
        if (++i >= json.size()) return false;
        c = json[i];
        switch (c) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                if (i + 4 >= json.size()) return false;
                unsigned int cp = 0;
                for (int j = 0; j < 4; ++j) {
                    char h = json[++i];
                    cp <<= 4;
                    if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                    else return false;
                }
                // inline helper cp to utf8
                if (cp <= 0x7F) out += (char)cp;
                else if (cp <= 0x7FF) {
                    out += (char)(0xC0 | (cp >> 6));
                    out += (char)(0x80 | (cp & 0x3F));
                } else {
                    out += (char)(0xE0 | (cp >> 12));
                    out += (char)(0x80 | ((cp >> 6) & 0x3F));
                    out += (char)(0x80 | (cp & 0x3F));
                }
                break;
            }
            default: return false;
        }
    }
    return false;
}

// ============================================================================
//  API CLIENT ET PROTOCOLE PUTER
// ============================================================================

static std::string extractAssistantText(const std::string& json) {
    size_t choices = json.find("\"choices\"");
    if (choices == std::string::npos) return {};
    size_t message = json.find("\"message\"", choices);
    if (message == std::string::npos) return {};
    size_t content = json.find("\"content\"", message);
    if (content == std::string::npos) return {};
    size_t colon = json.find(':', content + 9);
    if (colon == std::string::npos) return {};
    size_t quote = json.find('"', colon + 1);
    std::string out;
    if (!parseJsonStringAt(json, quote, out)) return {};
    return out;
}

static std::string extractApiError(const std::string& json) {
    size_t error = json.find("\"error\"");
    size_t message = json.find("\"message\"", error == std::string::npos ? 0 : error);
    if (message == std::string::npos) return {};
    size_t colon = json.find(':', message + 9);
    size_t quote = json.find('"', colon + 1);
    std::string out;
    parseJsonStringAt(json, quote, out);
    return out;
}

static std::string buildRequest(const Config& cfg, const std::vector<Message>& history,
                                const std::string& imagePath) {
    std::string body = "{\"model\":\"" + jsonEscape(cfg.model) + "\",\"messages\":[";
    body += "{\"role\":\"system\",\"content\":\"Tu es ChatbotNX, un assistant utile et amical sur Nintendo Switch. Réponds exclusivement dans la langue demandée, de façon concise. Code de langue: " + jsonEscape(cfg.language) + "\"}";
    size_t start = history.size() > 16 ? history.size() - 16 : 0;
    for (size_t i = start; i < history.size(); ++i) {
        body += ",{\"role\":\"" + jsonEscape(history[i].role) + "\",\"content\":";
        if (!imagePath.empty() && i + 1 == history.size() && history[i].role == "user") {
            std::string bytes = readFile(imagePath.c_str());
            std::string mime = imagePath.size() >= 4 && imagePath.substr(imagePath.size() - 4) == ".png"
                ? "image/png" : "image/jpeg";
            std::string encoded = base64Encode(bytes);
            body += "[{\"type\":\"text\",\"text\":\"" + jsonEscape(history[i].text) + "\"},";
            if (cfg.model.find("claude") != std::string::npos) {
                body += "{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\""
                    + mime + "\",\"data\":\"" + encoded + "\"}}]";
            } else {
                body += "{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:" + mime
                    + ";base64," + encoded + "\"}}]";
            }
        } else body += "\"" + jsonEscape(history[i].text) + "\"";
        body += "}";
    }
    body += "],\"temperature\":0.4,\"max_tokens\":700}";
    return body;
}

static size_t curlWrite(char* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t bytes = size * nmemb;
    static_cast<std::string*>(userdata)->append(ptr, bytes);
    return bytes;
}

static double jsonNumberAfter(const std::string& json, const char* key, size_t start = 0) {
    size_t pos = json.find(std::string("\"") + key + "\"", start);
    if (pos == std::string::npos || (pos = json.find(':', pos)) == std::string::npos) return 0;
    return std::strtod(json.c_str() + pos + 1, nullptr);
}

static bool fetchPuterUsageImpl(const std::string& token, double& allowance, double& remaining, std::string& error) {
    CURL* curl = curl_easy_init();
    if (!curl) { error = "Client HTTPS indisponible."; return false; }
    std::string response;
    std::string auth = "Authorization: Bearer " + token;
    curl_slist* headers = curl_slist_append(nullptr, auth.c_str());
    curl_easy_setopt(curl, CURLOPT_URL, USAGE_URL);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    CURLcode cc = curl_easy_perform(curl);
    long status = 0; curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers); curl_easy_cleanup(curl);
    if (cc != CURLE_OK || status != 200) {
        error = cc != CURLE_OK ? curl_easy_strerror(cc) : "HTTP " + std::to_string(status);
        return false;
    }
    size_t info = response.find("\"allowanceInfo\"");
    allowance = jsonNumberAfter(response, "monthUsageAllowance", info);
    remaining = jsonNumberAfter(response, "remaining", info);
    if (allowance <= 0) { error = "Réponse Puter illisible."; return false; }
    return true;
}

static int SDLCALL quotaThread(void* userdata) {
    QuotaJob* job = static_cast<QuotaJob*>(userdata);
    double allowance = 0, remaining = 0;
    std::string error;
    bool ok = fetchPuterUsageImpl(job->token, allowance, remaining, error);
    {
        std::lock_guard<std::mutex> lock(job->state->quotaMutex);
        if (ok) {
            job->state->quotaAllowance = allowance;
            job->state->quotaRemaining = remaining;
            job->state->quotaLoaded = true;
            job->state->quotaError.clear();
        } else {
            job->state->quotaLoaded = false;
            job->state->quotaError = error;
        }
        job->state->quotaResultReady = true;
    }
    job->state->quotaBusy.store(false);
    delete job;
    return 0;
}

static void startQuotaFetch(AppState& state) {
    if (state.quotaBusy.exchange(true)) return;
    state.quotaResultReady = false;
    QuotaJob* job = new QuotaJob{&state, state.config.token};
    SDL_Thread* t = SDL_CreateThread(quotaThread, "quota-http", job);
    if (!t) { delete job; state.quotaBusy.store(false); return; }
    SDL_DetachThread(t);
}

static bool callPuter(const Config& cfg, const std::vector<Message>& history,
                      const std::string& imagePath, std::string& answer, std::string& error) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        error = "Impossible d'initialiser le client HTTPS.";
        return false;
    }
    std::string response;
    std::string body = buildRequest(cfg, history, imagePath);
    std::string auth = "Authorization: Bearer " + cfg.token;
    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, auth.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json; charset=utf-8");

    curl_easy_setopt(curl, CURLOPT_URL, API_URL);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 90L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChatbotNX/2.0");

    CURLcode cc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (cc != CURLE_OK) {
        error = std::string("Erreur reseau: ") + curl_easy_strerror(cc);
        return false;
    }
    if (status < 200 || status >= 300) {
        error = extractApiError(response);
        if (error.empty()) error = "Erreur Puter HTTP " + std::to_string(status);
        return false;
    }
    answer = extractAssistantText(response);
    if (answer.empty()) {
        error = "Réponse Puter illisible.";
        return false;
    }
    answer = cleanAssistantText(answer);
    return true;
}

static int SDLCALL requestThread(void* userdata) {
    RequestJob* job = static_cast<RequestJob*>(userdata);
    std::string answer, error;
    bool ok = callPuter(job->config, job->history, job->imagePath, answer, error);
    {
        std::lock_guard<std::mutex> lock(job->state->resultMutex);
        job->state->resultText = ok ? answer : error;
        job->state->resultError = !ok;
        job->state->resultReady = true;
    }
    job->state->busy.store(false);
    delete job;
    return 0;
}

static void startRequest(AppState& state, const std::string& imagePath = {}) {
    if (state.busy.exchange(true)) return;
    state.status = uiText(state.config, "ai_thinking");
    RequestJob* job = new RequestJob{&state, state.config, state.messages, imagePath};
    SDL_Thread* thread = SDL_CreateThreadWithStackSize(
        requestThread, "puter-http", 2 * 1024 * 1024, job);
    if (!thread) {
        delete job;
        state.busy.store(false);
        std::lock_guard<std::mutex> lock(state.resultMutex);
        state.resultText = std::string("Impossible de lancer la requête : ") + SDL_GetError();
        state.resultError = true;
        state.resultReady = true;
        return;
    }
    SDL_DetachThread(thread);
}

// ============================================================================
//  CLAVIER SYSTEM
// ============================================================================

static bool openKeyboard(std::string& output) {
    SwkbdConfig keyboard;
    Result rc = swkbdCreate(&keyboard, 0);
    if (R_FAILED(rc)) return false;
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, "Message pour ChatbotNX");
    swkbdConfigSetGuideText(&keyboard, "Ecrivez votre message puis validez.");
    swkbdConfigSetOkButtonText(&keyboard, "Envoyer");
    swkbdConfigSetStringLenMax(&keyboard, 1800);
    std::vector<char> buffer(2048, 0);
    rc = swkbdShow(&keyboard, buffer.data(), buffer.size());
    swkbdClose(&keyboard);
    if (R_FAILED(rc) || buffer[0] == '\0') return false;
    output.assign(buffer.data());
    return true;
}

static bool openTokenKeyboard(std::string& output) {
    SwkbdConfig keyboard;
    Result rc = swkbdCreate(&keyboard, 0);
    if (R_FAILED(rc)) return false;
    swkbdConfigMakePresetPassword(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, "Jeton Puter");
    swkbdConfigSetGuideText(&keyboard, "Saisissez le jeton créé depuis le tableau de bord Puter.");
    swkbdConfigSetOkButtonText(&keyboard, "Enregistrer");
    swkbdConfigSetStringLenMax(&keyboard, 1024);
    std::vector<char> buffer(1100, 0);
    rc = swkbdShow(&keyboard, buffer.data(), buffer.size());
    swkbdClose(&keyboard);
    if (R_FAILED(rc) || buffer[0] == '\0') return false;
    output.assign(buffer.data());
    return true;
}

// ============================================================================
//  RENDERING — Rendu App
// ============================================================================

static void renderApp(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* small,
                      TTF_Font* unicodeFont, TTF_Font* unicodeSmall,
                      SDL_Texture* qrTexture, AppState& state) {
    const int width = 1280;
    const int chatAreaTop = Theme::headerH;
    const int chatAreaH = 720 - Theme::headerH - Theme::inputH;
    
    // Dynamic X and Width of right panel based on sliding sidebar animation
    const int mainPaneX = Theme::sidebarW + state.sidebarOffset;
    const int mainPaneW = width - mainPaneX;
    
    TTF_Font* bodyFont = languageNeedsUnicodeFont(state.config.language) && unicodeFont ? unicodeFont : font;
    TTF_Font* bodySmall = languageNeedsUnicodeFont(state.config.language) && unicodeSmall ? unicodeSmall : small;

    // Fond global
    SDL_SetRenderDrawColor(renderer, Theme::bgDeep.r, Theme::bgDeep.g, Theme::bgDeep.b, 255);
    SDL_RenderClear(renderer);

    // ==========================================
    //  1. SIDEBAR (GAUCHE - 320px)
    // ==========================================
    fillRect(renderer, state.sidebarOffset, 0, Theme::sidebarW, 720, Theme::bgSidebar);
    fillRect(renderer, Theme::sidebarW - 1 + state.sidebarOffset, 0, 1, 720, Theme::accentMuted); // Séparateur

    // En-tête Sidebar
    fillRoundedRect(renderer, 15 + state.sidebarOffset, 12, 40, 40, 8, Theme::accentCyan);
    drawText(renderer, font, "NX", 22 + state.sidebarOffset, 19, Theme::bgDeep);
    drawText(renderer, font, "ChatbotNX", 68 + state.sidebarOffset, 18, Theme::textPrimary);

    // Bouton de modèle dans la Sidebar (Interactif)
    drawText(renderer, bodySmall, uiText(state.config, "selected_model_label"), 20 + state.sidebarOffset, 68, Theme::textMuted);
    fillRoundedRect(renderer, 15 + state.sidebarOffset, 88, Theme::sidebarW - 30, 48, 8, Theme::bgCard);
    
    bool modelFocused = (state.sidebarActive && state.sidebarSelection == 0);
    drawRoundedRect(renderer, 15 + state.sidebarOffset, 88, Theme::sidebarW - 30, 48, 8, modelFocused ? Theme::accentCyan : Theme::accentMuted);
    drawText(renderer, small, state.config.model, 30 + state.sidebarOffset, 102, Theme::textAccent);
    drawText(renderer, small, "v", Theme::sidebarW - 35 + state.sidebarOffset, 101, Theme::textSecondary); // flèche bas

    // Section Conversations
    drawText(renderer, bodySmall, uiText(state.config, "conversations"), 20 + state.sidebarOffset, 152, Theme::textMuted);
    
    int convY = 172;
    int first = std::max(0, state.conversationSelection - 7);
    
    if (state.conversations.empty()) {
        drawText(renderer, small, uiText(state.config, "none_saved"), 30 + state.sidebarOffset, convY + 10, Theme::textMuted);
    } else {
        for (int i = first; i < (int)state.conversations.size() && i < first + 7; ++i) {
            const Conversation& c = state.conversations[i];
            bool active = (c.id == state.conversationId);
            bool focused = (state.sidebarActive && state.sidebarSelection == 1 && state.conversationSelection == i);
            
            SDL_Color itemBg = active ? Theme::bgElevated : (focused ? Theme::bgHover : Theme::bgSidebar);
            
            fillRoundedRect(renderer, 15 + state.sidebarOffset, convY, Theme::sidebarW - 30, 52, 6, itemBg);
            if (active) {
                fillRect(renderer, 15 + state.sidebarOffset, convY + 8, 3, 36, Theme::accentCyan);
            }
            if (focused) {
                drawRoundedRect(renderer, 15 + state.sidebarOffset, convY, Theme::sidebarW - 30, 52, 6, Theme::accentCyan);
            }
            
            std::string displayTitle = c.title;
            if (displayTitle.size() > 24) displayTitle = displayTitle.substr(0, 21) + "...";
            drawText(renderer, small, displayTitle, 30 + state.sidebarOffset, convY + 10, Theme::textPrimary);
            drawText(renderer, bodySmall, c.updated, 30 + state.sidebarOffset, convY + 30, Theme::textMuted);
            
            convY += 58;
        }
    }

    // Bas de la Sidebar (Boutons d'action)
    fillRect(renderer, state.sidebarOffset, 630, Theme::sidebarW, 90, Theme::bgSidebar);
    fillRect(renderer, state.sidebarOffset, 630, Theme::sidebarW - 1, 1, Theme::accentMuted);

    // X : Nouveau Chat
    bool newBtnFocused = (state.sidebarActive && state.sidebarSelection == 2 && state.sidebarBottomSelection == 0);
    drawSwitchActionButton(renderer, small, "X", uiText(state.config, "new"), 15 + state.sidebarOffset, 646, 135, 48, Theme::btnX, newBtnFocused);

    // + : Options
    bool optBtnFocused = (state.sidebarActive && state.sidebarSelection == 2 && state.sidebarBottomSelection == 1);
    drawSwitchActionButton(renderer, small, "+", uiText(state.config, "options"), 168 + state.sidebarOffset, 646, 135, 48, Theme::btnSystem, optBtnFocused);

    // Guide [L] Supprimer contextuel
    if (state.sidebarActive && state.sidebarSelection == 1 && !state.conversations.empty()) {
        int cyL = 604;
        drawShoulderButtonIcon(renderer, small, "L", 35 + state.sidebarOffset, cyL, Theme::btnSystem);
        int delW = 0, delH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "delete"), &delW, &delH);
        drawText(renderer, small, uiText(state.config, "delete"), 58 + state.sidebarOffset, cyL - delH / 2 - 1, Theme::textPrimary);
    }

    // ==========================================
    //  2. PANNEAU DE CHAT DROITE (960px)
    // ==========================================
    
    // Si la configuration initiale est requise
    if (state.config.token.empty()) {
        fillRoundedRect(renderer, mainPaneX + 40, 40, mainPaneW - 80, 640, Theme::borderR, Theme::bgCard);
        drawRoundedRect(renderer, mainPaneX + 40, 40, mainPaneW - 80, 640, Theme::borderR, Theme::accentMuted);
        
        drawText(renderer, font, uiText(state.config, "config_required"), mainPaneX + 80, 80, Theme::textAccent);
        
        if (qrTexture) {
            SDL_Rect qrDst{mainPaneX + 80, 150, 260, 260};
            SDL_RenderCopy(renderer, qrTexture, nullptr, &qrDst);
        }
        drawText(renderer, small, uiText(state.config, "scan_qr"), mainPaneX + 80, 430, Theme::textMuted);
        drawText(renderer, small, "puter.com/dashboard#account", mainPaneX + 80, 455, Theme::accentCyan);

        int listX = mainPaneX + 380;
        drawText(renderer, font, uiText(state.config, "step1"), listX, 150, Theme::textPrimary);
        drawText(renderer, font, uiText(state.config, "step2"), listX, 205, Theme::textPrimary);
        drawText(renderer, font, uiText(state.config, "step3"), listX, 260, Theme::textPrimary);
        drawText(renderer, small, "/config/chatbotNX/config.json", listX + 30, 295, Theme::textAccent);

        int btnY = 380;
        fillRoundedRect(renderer, listX, btnY, 400, 46, 8, Theme::bgElevated);
        drawButtonIcon(renderer, small, "A", listX + 25, btnY + 23, Theme::btnA);
        
        int rclW = 0, rclH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "reload_config"), &rclW, &rclH);
        drawText(renderer, small, uiText(state.config, "reload_config"), listX + 55, btnY + 23 - rclH / 2 - 1, Theme::textPrimary);

        fillRoundedRect(renderer, listX, btnY + 60, 400, 46, 8, Theme::bgElevated);
        drawButtonIcon(renderer, small, "Y", listX + 25, btnY + 83, Theme::btnY);
        
        int entW = 0, entH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "enter_token"), &entW, &entH);
        drawText(renderer, small, uiText(state.config, "enter_token"), listX + 55, btnY + 83 - entH / 2 - 1, Theme::textPrimary);

        drawText(renderer, small, uiText(state.config, "token_hidden"), mainPaneX + 80, 620, Theme::textMuted);
        SDL_RenderPresent(renderer);
        return;
    }

    // ─── ÉCRAN : CHAT ACTIF ───
    if (state.screen == Screen::Chat) {
        fillRect(renderer, mainPaneX, 0, mainPaneW, Theme::headerH, Theme::bgDeep);
        fillRect(renderer, mainPaneX, Theme::headerH - 1, mainPaneW, 1, Theme::accentMuted);
        
        drawText(renderer, font, state.conversationTitle, mainPaneX + 40, 20, Theme::textPrimary);
        
        // Remplacement de la pastille robotique PRET par un message IA uniquement si occupé
        if (state.busy.load()) {
            int th = 0;
            TTF_SizeUTF8(small, uiText(state.config, "thinking"), nullptr, &th);
            drawText(renderer, small, uiText(state.config, "thinking"), width - 180, Theme::headerH / 2 - th / 2, Theme::warning);
        }

        // Rendu des messages
        SDL_Rect clip{mainPaneX, chatAreaTop, mainPaneW, chatAreaH};
        SDL_RenderSetClipRect(renderer, &clip);
        
        int chatPadX = 40;
        int maxBubbleW = 680;
        
        int totalHeight = 26;
        for (const Message& m : state.messages) totalHeight += messageHeight(bodyFont, m, maxBubbleW);

        // CLAMPING DU SCROLLOFFSET : Résout le bug des bulles de chat invisibles
        int maxScroll = std::max(0, totalHeight - chatAreaH + 20);
        state.scrollOffset = std::max(0, std::min(state.scrollOffset, maxScroll));

        if (state.messages.empty()) {
            drawText(renderer, font, uiText(state.config, "welcome"), mainPaneX + 280, 260, Theme::textPrimary);
            drawText(renderer, small, uiText(state.config, "start"), mainPaneX + 270, 305, Theme::textMuted);
        } else {
            int y = chatAreaTop + 20 - state.scrollOffset;
            for (const Message& m : state.messages) {
                bool user = m.role == "user";
                bool isError = m.role == "error";
                
                std::string label = user ? uiText(state.config, "you")
                                  : (isError ? uiText(state.config, "error_label")
                                             : uiText(state.config, "assistant_label"));
                if (!m.timestamp.empty()) label += "  " + m.timestamp;
                
                // Mesure du label d'en-tête pour éviter tout dépassement
                int lw_label = 0;
                TTF_SizeUTF8(bodySmall, label.c_str(), &lw_label, nullptr);
                
                std::vector<std::string> lines = wrapText(bodyFont, m.text, maxBubbleW - 36);
                
                int actualMaxW = lw_label; // Clampe la largeur minimale de la bulle à la largeur de l'en-tête
                for (const auto& line : lines) {
                    int lw = 0;
                    TTF_SizeUTF8(bodyFont, line.c_str(), &lw, nullptr);
                    if (lw > actualMaxW) actualMaxW = lw;
                }
                int bubbleW = std::max(120, actualMaxW + 36);
                int bubbleH = 32 + (int)lines.size() * 27;
                
                int x = user ? width - bubbleW - chatPadX - 10 : mainPaneX + chatPadX;
                SDL_Color bg = user ? Theme::bubbleUser : (isError ? Theme::errorBg : Theme::bubbleAssist);
                
                fillRoundedRect(renderer, x, y, bubbleW, bubbleH, Theme::borderR, bg);
                if (!user && !isError) {
                    drawRoundedRect(renderer, x, y, bubbleW, bubbleH, Theme::borderR, Theme::accentMuted);
                }

                drawText(renderer, bodySmall, label, x + 18, y + 8, user ? Theme::textAccent : Theme::accentCyan);
                
                int textY = y + 32;
                for (const std::string& line : lines) {
                    drawText(renderer, bodyFont, line, x + 18, textY, Theme::textPrimary);
                    textY += 27;
                }
                
                y += bubbleH + 15;
            }
        }
        SDL_RenderSetClipRect(renderer, nullptr);

        drawScrollbar(renderer, width - 12, chatAreaTop, chatAreaH, totalHeight, state.scrollOffset);

        // Barre d'envoi en bas
        int sendY = 720 - Theme::inputH;
        fillRect(renderer, mainPaneX, sendY, mainPaneW, Theme::inputH, Theme::bgSidebar);
        fillRect(renderer, mainPaneX, sendY, mainPaneW, 1, Theme::accentMuted);

        fillRoundedRect(renderer, mainPaneX + 30, sendY + 16, mainPaneW - 60, 48, 8, Theme::bgDeep);
        drawRoundedRect(renderer, mainPaneX + 30, sendY + 16, mainPaneW - 60, 48, 8, Theme::accentMuted);
        
        int cy = sendY + 16 + 24; // Center Y of send box
        drawButtonIcon(renderer, small, "A", mainPaneX + 55, cy, Theme::btnA);
        
        int stW = 0, stH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "start"), &stW, &stH);
        drawText(renderer, small, uiText(state.config, "start"), mainPaneX + 85, cy - stH / 2 - 1, Theme::textSecondary);

    // ─── ÉCRAN : REGLAGES/OPTIONS ───
    } else if (state.screen == Screen::Options) {
        fillRect(renderer, mainPaneX, 0, mainPaneW, Theme::headerH, Theme::bgDeep);
        fillRect(renderer, mainPaneX, Theme::headerH - 1, mainPaneW, 1, Theme::accentMuted);
        drawText(renderer, font, uiText(state.config, "options"), mainPaneX + 40, 20, Theme::textAccent);

        int baseY = 100;
        int cardH = 68;
        int gap = 16;
        
        auto renderOptionCard = [&](const std::string& title, const std::string& desc, int index) {
            int yPos = baseY + index * (cardH + gap);
            bool focused = (state.menuSelection == index && !state.sidebarActive);
            
            SDL_Color cardBg = focused ? Theme::bgHover : Theme::bgCard;
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, cardH, 8, cardBg);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, cardH, 8, focused ? Theme::accentCyan : Theme::accentMuted);
            
            drawText(renderer, font, title, mainPaneX + 68, yPos + 12, Theme::textPrimary);
            drawText(renderer, small, desc, mainPaneX + 68, yPos + 40, Theme::textSecondary);
            
            drawText(renderer, small, ">", width - 80, yPos + 24, Theme::textMuted);
        };

        std::string langName = state.config.language;
        for (const auto& l : LANGUAGES) if (state.config.language == l.code) langName = l.name;

        renderOptionCard(uiText(state.config, "model"), state.config.model, 0);
        renderOptionCard(uiText(state.config, "language"), langName, 1);
        renderOptionCard(uiText(state.config, "usage"), uiText(state.config, "usage_desc"), 2);
        renderOptionCard(uiText(state.config, "token"), uiText(state.config, "token_desc"), 3);
        renderOptionCard(uiText(state.config, "analyze"), uiText(state.config, "analyze_desc"), 4);
        renderOptionCard(uiText(state.config, "quit"), uiText(state.config, "quit_desc"), 5);

        int footerY = 720 - Theme::inputH;
        fillRect(renderer, mainPaneX, footerY, mainPaneW, Theme::inputH, Theme::bgSidebar);
        fillRect(renderer, mainPaneX, footerY, mainPaneW, 1, Theme::accentMuted);
        
        int cy = footerY + Theme::inputH / 2;
        drawButtonIcon(renderer, small, "A", mainPaneX + 50, cy, Theme::btnA);
        int valW = 0, valH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "validate"), &valW, &valH);
        drawText(renderer, small, uiText(state.config, "validate"), mainPaneX + 80, cy - valH / 2 - 1, Theme::textPrimary);
        
        drawButtonIcon(renderer, small, "B", mainPaneX + 200, cy, Theme::btnB);
        int bckW = 0, bckH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "back"), &bckW, &bckH);
        drawText(renderer, small, uiText(state.config, "back"), mainPaneX + 230, cy - bckH / 2 - 1, Theme::textPrimary);

    // ─── ÉCRAN : CHOIX DU MODÈLE ───
    } else if (state.screen == Screen::Models) {
        fillRect(renderer, mainPaneX, 0, mainPaneW, Theme::headerH, Theme::bgDeep);
        fillRect(renderer, mainPaneX, Theme::headerH - 1, mainPaneW, 1, Theme::accentMuted);
        drawText(renderer, font, uiText(state.config, "choose_model"), mainPaneX + 40, 20, Theme::textAccent);

        int baseY = 100;
        int itemH = 50;
        for (int i = 0; i < MODEL_COUNT; ++i) {
            int yPos = baseY + i * 60;
            bool activeModel = (state.config.model == MODELS[i]);
            bool focused = (state.modelSelection == i && !state.sidebarActive);
            
            SDL_Color itemBg = focused ? Theme::bgHover : (activeModel ? Theme::bgElevated : Theme::bgCard);
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, itemH, 6, itemBg);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, itemH, 6, activeModel ? Theme::accentCyan : Theme::accentMuted);
            
            drawText(renderer, font, MODELS[i], mainPaneX + 70, yPos + 12, Theme::textPrimary);
            if (activeModel) {
                drawText(renderer, small, uiText(state.config, "active_label"), width - 120, yPos + 16, Theme::success);
            }
        }
        
        drawText(renderer, small, uiText(state.config, "model_note"), mainPaneX + 40, 600, Theme::textMuted);

        int footerY = 720 - Theme::inputH;
        fillRect(renderer, mainPaneX, footerY, mainPaneW, Theme::inputH, Theme::bgSidebar);
        fillRect(renderer, mainPaneX, footerY, mainPaneW, 1, Theme::accentMuted);
        
        int cy = footerY + Theme::inputH / 2;
        drawButtonIcon(renderer, small, "A", mainPaneX + 50, cy, Theme::btnA);
        int chsW = 0, chsH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "choose"), &chsW, &chsH);
        drawText(renderer, small, uiText(state.config, "choose"), mainPaneX + 80, cy - chsH / 2 - 1, Theme::textPrimary);
        
        drawButtonIcon(renderer, small, "B", mainPaneX + 200, cy, Theme::btnB);
        int bckW = 0, bckH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "back"), &bckW, &bckH);
        drawText(renderer, small, uiText(state.config, "back"), mainPaneX + 230, cy - bckH / 2 - 1, Theme::textPrimary);

    // ─── ÉCRAN : CHOIX DE LA LANGUE ───
    } else if (state.screen == Screen::Languages) {
        fillRect(renderer, mainPaneX, 0, mainPaneW, Theme::headerH, Theme::bgDeep);
        fillRect(renderer, mainPaneX, Theme::headerH - 1, mainPaneW, 1, Theme::accentMuted);
        drawText(renderer, font, uiText(state.config, "response_language"), mainPaneX + 40, 20, Theme::textAccent);

        int firstL = std::max(0, state.languageSelection - 7);
        int baseY = 100;
        int itemH = 50;
        
        for (int i = firstL; i < LANGUAGE_COUNT && i < firstL + 8; ++i) {
            int yPos = baseY + (i - firstL) * 58;
            bool activeLang = (state.config.language == LANGUAGES[i].code);
            bool focused = (state.languageSelection == i && !state.sidebarActive);
            
            SDL_Color itemBg = focused ? Theme::bgHover : (activeLang ? Theme::bgElevated : Theme::bgCard);
            fillRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, itemH, 6, itemBg);
            drawRoundedRect(renderer, mainPaneX + 40, yPos, mainPaneW - 80, itemH, 6, activeLang ? Theme::accentCyan : Theme::accentMuted);
            
            drawText(renderer, font, LANGUAGES[i].name, mainPaneX + 70, yPos + 12, Theme::textPrimary);
            if (activeLang) {
                drawText(renderer, small, uiText(state.config, "active_label"), width - 120, yPos + 16, Theme::success);
            }
        }

        int footerY = 720 - Theme::inputH;
        fillRect(renderer, mainPaneX, footerY, mainPaneW, Theme::inputH, Theme::bgSidebar);
        fillRect(renderer, mainPaneX, footerY, mainPaneW, 1, Theme::accentMuted);
        
        int cy = footerY + Theme::inputH / 2;
        drawButtonIcon(renderer, small, "A", mainPaneX + 50, cy, Theme::btnA);
        int chsW = 0, chsH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "choose"), &chsW, &chsH);
        drawText(renderer, small, uiText(state.config, "choose"), mainPaneX + 80, cy - chsH / 2 - 1, Theme::textPrimary);
        
        drawButtonIcon(renderer, small, "B", mainPaneX + 200, cy, Theme::btnB);
        int bckW = 0, bckH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "back"), &bckW, &bckH);
        drawText(renderer, small, uiText(state.config, "back"), mainPaneX + 230, cy - bckH / 2 - 1, Theme::textPrimary);

    // ─── ÉCRAN : QUOTA & STATS ───
    } else if (state.screen == Screen::Usage) {
        fillRect(renderer, mainPaneX, 0, mainPaneW, Theme::headerH, Theme::bgDeep);
        fillRect(renderer, mainPaneX, Theme::headerH - 1, mainPaneW, 1, Theme::accentMuted);
        drawText(renderer, font, uiText(state.config, "usage_title"), mainPaneX + 40, 20, Theme::textAccent);

        int cardY = 120;
        fillRoundedRect(renderer, mainPaneX + 40, cardY, mainPaneW - 80, 420, Theme::borderR, Theme::bgCard);
        drawRoundedRect(renderer, mainPaneX + 40, cardY, mainPaneW - 80, 420, Theme::borderR, Theme::accentMuted);

        if (state.quotaBusy.load()) {
            drawText(renderer, font, uiText(state.config, "loading_quota"), mainPaneX + 80, cardY + 50, Theme::warning);
        } else if (state.quotaLoaded) {
            double used = state.quotaAllowance - state.quotaRemaining;
            double percent = state.quotaAllowance > 0 ? used * 100.0 / state.quotaAllowance : 0;
            
            char line[128];
            snprintf(line, sizeof(line), "%s : %.1f %%", uiText(state.config, "usage_quota"), percent);
            drawText(renderer, font, line, mainPaneX + 80, cardY + 50, Theme::textPrimary);
            
            snprintf(line, sizeof(line), "%s : %.2f / %.2f USD",
                     uiText(state.config, "remaining"),
                     state.quotaRemaining / 100000000.0,
                     state.quotaAllowance / 100000000.0);
            drawText(renderer, font, line, mainPaneX + 80, cardY + 110, Theme::success);
            
            int barW = mainPaneW - 240;
            fillRoundedRect(renderer, mainPaneX + 80, cardY + 180, barW, 24, 12, Theme::bgDeep);
            int fillW = (int)(barW * std::min(1.0, used / state.quotaAllowance));
            if (fillW > 0) {
                fillRoundedRect(renderer, mainPaneX + 80, cardY + 180, fillW, 24, 12, Theme::accentCyan);
            }
            
            char statsStr[256];
            snprintf(statsStr, sizeof(statsStr), "Requêtes effectuées : %lu", state.requestCount);
            drawText(renderer, small, statsStr, mainPaneX + 80, cardY + 250, Theme::textSecondary);
            snprintf(statsStr, sizeof(statsStr), "Tokens estimés envoyés : %lu tokens", state.estimatedTokens);
            drawText(renderer, small, statsStr, mainPaneX + 80, cardY + 290, Theme::textSecondary);
        } else {
            drawText(renderer, font, state.quotaError, mainPaneX + 80, cardY + 50, Theme::error);
        }

        drawText(renderer, small, uiText(state.config, "usage_info"), mainPaneX + 80, cardY + 360, Theme::textMuted);

        int footerY = 720 - Theme::inputH;
        fillRect(renderer, mainPaneX, footerY, mainPaneW, Theme::inputH, Theme::bgSidebar);
        fillRect(renderer, mainPaneX, footerY, mainPaneW, 1, Theme::accentMuted);
        
        int cy = footerY + Theme::inputH / 2;
        drawButtonIcon(renderer, small, "A", mainPaneX + 50, cy, Theme::btnA);
        int refW = 0, refH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "refresh"), &refW, &refH);
        drawText(renderer, small, uiText(state.config, "refresh"), mainPaneX + 80, cy - refH / 2 - 1, Theme::textPrimary);
        
        drawButtonIcon(renderer, small, "B", mainPaneX + 200, cy, Theme::btnB);
        int bckW = 0, bckH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "back"), &bckW, &bckH);
        drawText(renderer, small, uiText(state.config, "back"), mainPaneX + 230, cy - bckH / 2 - 1, Theme::textPrimary);
    }

    // ─── DIALOGUE : CONFIRMER LA SUPPRESSION ───
    if (state.screen == Screen::ConfirmDelete) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_Color maskColor = {0, 0, 0, 180};
        fillRect(renderer, 0, 0, width, 720, maskColor);
        
        int dlgW = 540, dlgH = 260;
        int dlgX = (width - dlgW) / 2;
        int dlgY = (720 - dlgH) / 2;
        
        fillRoundedRect(renderer, dlgX, dlgY, dlgW, dlgH, Theme::borderR, Theme::bgCard);
        drawRoundedRect(renderer, dlgX, dlgY, dlgW, dlgH, Theme::borderR, Theme::error);
        
        drawText(renderer, font, uiText(state.config, "confirm_delete"), dlgX + 40, dlgY + 40, Theme::textPrimary);
        if (state.conversationSelection < (int)state.conversations.size()) {
            std::string delTitle = state.conversations[state.conversationSelection].title;
            if (delTitle.size() > 36) delTitle = delTitle.substr(0, 33) + "...";
            drawText(renderer, small, delTitle, dlgX + 40, dlgY + 90, Theme::accentCyan);
        }
        
        int btnW = 460;
        fillRoundedRect(renderer, dlgX + 40, dlgY + 135, btnW, 46, 6, Theme::errorBg);
        drawRoundedRect(renderer, dlgX + 40, dlgY + 135, btnW, 46, 6, Theme::error);
        
        int cyA = dlgY + 135 + 23;
        drawButtonIcon(renderer, small, "A", dlgX + 65, cyA, Theme::btnA);
        int delW = 0, delH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "yes_delete"), &delW, &delH);
        drawText(renderer, small, uiText(state.config, "yes_delete"), dlgX + 95, cyA - delH / 2 - 1, Theme::textPrimary);

        fillRoundedRect(renderer, dlgX + 40, dlgY + 190, btnW, 46, 6, Theme::bgElevated);
        drawRoundedRect(renderer, dlgX + 40, dlgY + 190, btnW, 46, 6, Theme::accentMuted);
        
        int cyB = dlgY + 190 + 23;
        drawButtonIcon(renderer, small, "B", dlgX + 65, cyB, Theme::btnB);
        int canW = 0, canH = 0;
        TTF_SizeUTF8(small, uiText(state.config, "no_cancel"), &canW, &canH);
        drawText(renderer, small, uiText(state.config, "no_cancel"), dlgX + 95, cyB - canH / 2 - 1, Theme::textPrimary);
    }

    // Modal global transparent de secours
    if (state.screen != Screen::Chat && state.screen != Screen::Options && state.screen != Screen::Models &&
        state.screen != Screen::Languages && state.screen != Screen::Usage && state.screen != Screen::ConfirmDelete) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_Color fallbackMask = {0, 0, 0, 190};
        fillRect(renderer, 0, 0, width, 720, fallbackMask);
    }

    SDL_RenderPresent(renderer);
}

// ============================================================================
//  MAIN METHOD / LOOP
// ============================================================================

static bool repeatNavigation(AppState& state, u64 down, u64 held, u64 mask, int direction) {
    Uint32 now = SDL_GetTicks();
    if (down & mask) {
        state.repeatDirection = direction;
        state.repeatAt = now + 360;
        return true;
    }
    if ((held & mask) && state.repeatDirection == direction && now >= state.repeatAt) {
        state.repeatAt = now + 90;
        return true;
    }
    return false;
}

int main(int argc, char** argv) {
    socketInitializeDefault();
    nxlinkStdio();
    fsdevMountSdmc();
    curl_global_init(CURL_GLOBAL_DEFAULT);
    Result romfsRc = romfsInit();

    bool configCreated = false;
    AppState state;
    state.config = loadConfig(configCreated);
    state.conversations = loadConversations();
    state.conversationId = newId();
    state.conversationTitle = uiText(state.config, "new_conversation");
    state.conversationCreated = nowText();
    
    for (const Conversation& c : state.conversations) {
        for (const Message& m : c.messages) {
            state.estimatedTokens += (unsigned long)(m.text.size() / 4 + 1);
            if (m.role == "assistant") ++state.requestCount;
        }
    }
    
    if (state.config.token.empty()) {
        state.status = uiText(state.config, "token_missing");
    } else {
        state.status = std::string("A: ") + uiText(state.config, "write") + "  |  " + state.config.model;
    }
    
    printf("[CFG] %s, modele=%s, token=%s\n", CONFIG_PATH, state.config.model.c_str(),
           state.config.token.empty() ? "absent" : "present");

    Result plRc = plInitialize(PlServiceType_User);
    if (R_FAILED(plRc)) {
        printf("[FONT] plInitialize: 0x%08x\n", plRc);
        return 1;
    }
    PlFontData fontData{};
    Result fontRc = plGetSharedFontByType(&fontData, PlSharedFontType_Standard);
    if (R_FAILED(fontRc)) {
        printf("[FONT] plGetSharedFontByType: 0x%08x\n", fontRc);
        plExit();
        return 1;
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0 || TTF_Init() != 0) {
        printf("[SDL] Init: %s / %s\n", SDL_GetError(), TTF_GetError());
        plExit();
        return 1;
    }
    
    SDL_Window* window = SDL_CreateWindow("ChatbotNX", SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED, 1280, 720, SDL_WINDOW_FULLSCREEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    
    SDL_RWops* rwFont = SDL_RWFromConstMem(fontData.address, (int)fontData.size);
    SDL_RWops* rwSmall = SDL_RWFromConstMem(fontData.address, (int)fontData.size);
    
    TTF_Font* font = TTF_OpenFontRW(rwFont, 1, 22);
    TTF_Font* small = TTF_OpenFontRW(rwSmall, 1, 16);
    TTF_Font* unicodeFont = R_SUCCEEDED(romfsRc) ? TTF_OpenFont("romfs:/unifont-17.0.05.otf", 22) : nullptr;
    TTF_Font* unicodeSmall = R_SUCCEEDED(romfsRc) ? TTF_OpenFont("romfs:/unifont-17.0.05.otf", 16) : nullptr;
    
    SDL_Texture* qrTexture = nullptr;
    if (R_SUCCEEDED(romfsRc)) {
        SDL_Surface* qrSurface = SDL_LoadBMP("romfs:/puter_dashboard_qr.bmp");
        if (qrSurface) {
            qrTexture = SDL_CreateTextureFromSurface(renderer, qrSurface);
            SDL_FreeSurface(qrSurface);
        }
    }
    
    if (!window || !renderer || !font || !small) {
        printf("[SDL] Creation UI: %s / %s\n", SDL_GetError(), TTF_GetError());
        return 1;
    }

    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);

    bool running = true;
    while (running && appletMainLoop()) {
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad);
        u64 held = padGetButtons(&pad);
        SDL_Event event;
        
        int first = std::max(0, state.conversationSelection - 7);
        int firstL = std::max(0, state.languageSelection - 7);
        
        int mainPaneX = Theme::sidebarW + state.sidebarOffset;

        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_FINGERDOWN) {
                int tx = (int)(event.tfinger.x * 1280.0f);
                int ty = (int)(event.tfinger.y * 720.0f);
                state.touchActive = true; 
                state.lastTouchY = event.tfinger.y;
                
                // ─── 1. INTERACTION TACTILE SUR LA SIDEBAR ───
                // N'autorise le clic sur la sidebar que si elle est dépliée
                if (tx < Theme::sidebarW + state.sidebarOffset) {
                    if (state.config.token.empty()) {
                        // Pas d'actions
                    } else if (ty >= 88 && ty < 136) {
                        state.screen = Screen::Models;
                        state.modelSelection = 0;
                        state.sidebarActive = false;
                        for (int i = 0; i < MODEL_COUNT; ++i) if (state.config.model == MODELS[i]) state.modelSelection = i;
                    } else if (ty >= 172 && ty < 580) {
                        int idx = first + (ty - 172) / 58;
                        if (idx >= 0 && idx < (int)state.conversations.size()) {
                            state.conversationSelection = idx;
                            loadConversation(state, idx);
                            state.screen = Screen::Chat;
                            state.sidebarActive = false;
                        }
                    } else if (ty >= 646 && ty < 694) {
                        if (tx < 150 + state.sidebarOffset) {
                            down |= HidNpadButton_X;
                        } else if (tx >= 168 + state.sidebarOffset) {
                            down |= HidNpadButton_Plus;
                        }
                    }
                }
                // ─── 2. INTERACTION TACTILE SUR LE PANNEAU DROIT ───
                else {
                    if (state.config.token.empty()) {
                        int listX = mainPaneX + 380;
                        if (tx >= listX && tx < listX + 400) {
                            if (ty >= 380 && ty < 426) down |= HidNpadButton_A;
                            else if (ty >= 440 && ty < 486) down |= HidNpadButton_Y;
                        }
                    } else if (state.screen == Screen::Chat) {
                        if (ty >= 720 - Theme::inputH) {
                            down |= HidNpadButton_A;
                        }
                    } else if (state.screen == Screen::Options && ty >= 100 && ty < 600) {
                        int opt = (ty - 100) / 84;
                        if (opt >= 0 && opt <= 5) {
                            state.menuSelection = opt;
                            state.touchFlashIndex = opt;
                            state.touchFlashUntil = SDL_GetTicks() + 200;
                            state.sidebarActive = false;
                            down |= HidNpadButton_A;
                        }
                    } else if (state.screen == Screen::Models && ty >= 100 && ty < 550) {
                        int idx = (ty - 100) / 60;
                        if (idx >= 0 && idx < MODEL_COUNT) {
                            state.modelSelection = idx;
                            state.sidebarActive = false;
                            down |= HidNpadButton_A;
                        }
                    } else if (state.screen == Screen::Languages && ty >= 100 && ty < 580) {
                        int idx = firstL + (ty - 100) / 58;
                        if (idx >= 0 && idx < LANGUAGE_COUNT) {
                            state.languageSelection = idx;
                            state.sidebarActive = false;
                            down |= HidNpadButton_A;
                        }
                    } else if (state.screen == Screen::Usage) {
                        int footerY = 720 - Theme::inputH;
                        if (ty >= footerY) {
                            if (tx >= mainPaneX + 50 && tx < mainPaneX + 180) down |= HidNpadButton_A; // Refresh
                            else if (tx >= mainPaneX + 200 && tx < mainPaneX + 320) down |= HidNpadButton_B; // Back
                        }
                    } else if (state.screen == Screen::ConfirmDelete) {
                        int dlgY = (720 - 260) / 2;
                        if (ty >= dlgY + 135 && ty < dlgY + 181) down |= HidNpadButton_A;
                        else if (ty >= dlgY + 190 && ty < dlgY + 236) down |= HidNpadButton_B;
                    }
                }
            } else if (event.type == SDL_FINGERMOTION && state.touchActive) {
                float delta = event.tfinger.y - state.lastTouchY;
                state.lastTouchY = event.tfinger.y;
                
                int tx = (int)(event.tfinger.x * 1280.0f);
                
                // Défilement tactile dynamique pour toutes les listes
                if (tx < Theme::sidebarW + state.sidebarOffset) {
                    static float dragAccumSide = 0;
                    dragAccumSide -= delta * 18.0f;
                    int totalConv = state.conversations.size();
                    if (totalConv > 0 && std::abs(dragAccumSide) >= 1.0f) {
                        int step = (int)dragAccumSide;
                        state.conversationSelection = std::min(totalConv - 1, std::max(0, state.conversationSelection + step));
                        dragAccumSide -= step;
                    }
                } else {
                    if (state.screen == Screen::Chat) {
                        state.scrollOffset -= (int)(delta * 900.0f);
                    } else if (state.screen == Screen::Languages) {
                        static float dragAccum = 0;
                        dragAccum -= delta * 15.0f;
                        if (std::abs(dragAccum) >= 1.0f) {
                            int step = (int)dragAccum;
                            state.languageSelection = std::min(LANGUAGE_COUNT - 1, std::max(0, state.languageSelection + step));
                            dragAccum -= step;
                        }
                    } else if (state.screen == Screen::Models) {
                        static float dragAccum = 0;
                        dragAccum -= delta * 15.0f;
                        if (std::abs(dragAccum) >= 1.0f) {
                            int step = (int)dragAccum;
                            state.modelSelection = std::min(MODEL_COUNT - 1, std::max(0, state.modelSelection + step));
                            dragAccum -= step;
                        }
                    } else if (state.screen == Screen::Options) {
                        static float dragAccum = 0;
                        dragAccum -= delta * 15.0f;
                        if (std::abs(dragAccum) >= 1.0f) {
                            int step = (int)dragAccum;
                            state.menuSelection = std::min(5, std::max(0, state.menuSelection + step));
                            dragAccum -= step;
                        }
                    }
                }
            } else if (event.type == SDL_FINGERUP) state.touchActive = false;
        }

        const u64 upMask = HidNpadButton_Up | HidNpadButton_StickLUp | HidNpadButton_StickRUp;
        const u64 downMask = HidNpadButton_Down | HidNpadButton_StickLDown | HidNpadButton_StickRDown;
        if (!(held & (upMask | downMask))) state.repeatDirection = 0;
        bool navUp = repeatNavigation(state, down, held, upMask, -1);
        bool navDown = repeatNavigation(state, down, held, downMask, 1);

        // Animation de glissement fluide de la Sidebar (Vitesse augmentée à 40px/frame)
        if (state.sidebarVisible) {
            if (state.sidebarOffset < 0) {
                state.sidebarOffset += 40;
                if (state.sidebarOffset > 0) state.sidebarOffset = 0;
            }
        } else {
            if (state.sidebarOffset > -Theme::sidebarW) {
                state.sidebarOffset -= 40;
                if (state.sidebarOffset < -Theme::sidebarW) state.sidebarOffset = -Theme::sidebarW;
            }
        }

        // ─── LOGIQUE DE CONTRÔLE PRINCIPALE ───
        if (state.config.token.empty()) {
            if (down & HidNpadButton_Plus) running = false;
            if ((down & HidNpadButton_A) && !state.busy.load()) {
                bool created = false;
                state.config = loadConfig(created);
                state.status = state.config.token.empty()
                    ? uiText(state.config, "add_token_first")
                    : uiText(state.config, "config_reloaded");
            }
            if ((down & HidNpadButton_Y) && !state.busy.load()) {
                std::string token;
                if (openTokenKeyboard(token)) {
                    state.config.token = token;
                    if (saveConfig(state.config)) state.status = uiText(state.config, "token_saved");
                    else { state.config.token.clear(); state.status = uiText(state.config, "save_error"); }
                }
            }
        } else {
            // Touche X : Commencer un nouveau chat
            if (down & HidNpadButton_X) {
                if (!state.busy.load()) {
                    beginConversation(state);
                    state.status = uiText(state.config, "new_conv_status");
                    state.screen = Screen::Chat;
                    state.sidebarActive = false;
                }
            }
            
            // Touche Plus (+) : Ouvre les options
            if (down & HidNpadButton_Plus) {
                state.screen = Screen::Options;
                state.menuSelection = 0;
                state.sidebarActive = false;
            }

            // Touche Moins (-) : Plie/Déplie la Sidebar avec animation fluide
            if (down & HidNpadButton_Minus) {
                state.sidebarVisible = !state.sidebarVisible;
            }

            // Touche L : Supprime la conversation (contextuel, actif globalement)
            if (down & HidNpadButton_L) {
                if (state.screen == Screen::Chat) {
                    if (state.sidebarActive && state.sidebarSelection == 1) {
                        if (!state.conversations.empty() && state.conversationSelection >= 0 && state.conversationSelection < (int)state.conversations.size()) {
                            state.screen = Screen::ConfirmDelete;
                        }
                    } else {
                        for (size_t i = 0; i < state.conversations.size(); ++i) {
                            if (state.conversations[i].id == state.conversationId) {
                                state.conversationSelection = (int)i;
                                state.screen = Screen::ConfirmDelete;
                                break;
                            }
                        }
                    }
                }
            }

            // Commutation de focus (D-Pad / Sticks Gauche / Droite)
            const u64 leftMask = HidNpadButton_Left | HidNpadButton_StickLLeft | HidNpadButton_StickRLeft;
            const u64 rightMask = HidNpadButton_Right | HidNpadButton_StickLRight | HidNpadButton_StickRRight;
            if (down & leftMask) {
                if (!state.sidebarActive && state.sidebarVisible) {
                    state.sidebarActive = true;
                    state.sidebarSelection = 1; // Focus par défaut sur la liste des conversations
                }
            }
            if (down & rightMask) {
                if (state.sidebarActive) {
                    state.sidebarActive = false;
                }
            }

            // ──────── Navigation dans la Sidebar ────────
            if (state.sidebarActive) {
                int convCount = state.conversations.size();
                
                if (navUp) {
                    if (state.sidebarSelection == 0) { // Du modèle -> Bottom buttons
                        state.sidebarSelection = 2;
                        state.sidebarBottomSelection = 0;
                    } else if (state.sidebarSelection == 1) { // Dans la liste
                        if (state.conversationSelection > 0) {
                            state.conversationSelection--;
                        } else {
                            state.sidebarSelection = 0; // Remonte au sélecteur
                        }
                    } else if (state.sidebarSelection == 2) { // Des boutons du bas -> liste
                        if (convCount > 0) {
                            state.sidebarSelection = 1;
                            state.conversationSelection = convCount - 1;
                        } else {
                            state.sidebarSelection = 0;
                        }
                    }
                }
                
                if (navDown) {
                    if (state.sidebarSelection == 0) { // Du modèle -> liste ou bottom
                        if (convCount > 0) {
                            state.sidebarSelection = 1;
                            state.conversationSelection = 0;
                        } else {
                            state.sidebarSelection = 2;
                            state.sidebarBottomSelection = 0;
                        }
                    } else if (state.sidebarSelection == 1) {
                        if (state.conversationSelection < convCount - 1) {
                            state.conversationSelection++;
                        } else {
                            state.sidebarSelection = 2;
                            state.sidebarBottomSelection = 0;
                        }
                    } else if (state.sidebarSelection == 2) { // Boutons -> modèle
                        state.sidebarSelection = 0;
                    }
                }

                if (state.sidebarSelection == 2) {
                    if (down & (HidNpadButton_Left | HidNpadButton_StickLLeft)) {
                        state.sidebarBottomSelection = 0; // New
                    }
                    if (down & (HidNpadButton_Right | HidNpadButton_StickLRight)) {
                        state.sidebarBottomSelection = 1; // Options
                    }
                }

                if (down & HidNpadButton_A) {
                    if (state.sidebarSelection == 0) {
                        state.screen = Screen::Models;
                        state.modelSelection = 0;
                        state.sidebarActive = false;
                        for (int i = 0; i < MODEL_COUNT; ++i) if (state.config.model == MODELS[i]) state.modelSelection = i;
                    } else if (state.sidebarSelection == 1) {
                        if (state.conversationSelection >= 0 && state.conversationSelection < convCount) {
                            loadConversation(state, state.conversationSelection);
                            state.screen = Screen::Chat;
                            state.sidebarActive = false;
                        }
                    } else if (state.sidebarSelection == 2) {
                        if (state.sidebarBottomSelection == 0) { // New
                            if (!state.busy.load()) {
                                beginConversation(state);
                                state.status = uiText(state.config, "new_conv_status");
                                state.screen = Screen::Chat;
                                state.sidebarActive = false;
                            }
                        } else { // Options
                            state.screen = Screen::Options;
                            state.menuSelection = 0;
                            state.sidebarActive = false;
                        }
                    }
                }
                
                if (down & HidNpadButton_B) {
                    state.sidebarActive = false;
                }

            // ──────── Navigation dans le Panneau Principal ────────
            } else {
                if (state.screen == Screen::Chat) {
                    if ((down & HidNpadButton_A) && !state.busy.load()) {
                        std::string input;
                        if (openKeyboard(input)) {
                            if (state.messages.empty()) {
                                state.conversationTitle = input.substr(0, std::min((size_t)28, input.size()));
                            }
                            state.messages.push_back({"user", input, nowText()});
                            state.estimatedTokens += (unsigned long)(input.size() / 4 + 1);
                            storeCurrentConversation(state);
                            state.scrollOffset = 1000000;
                            startRequest(state);
                        }
                    }
                    
                    if (held & (HidNpadButton_Up | HidNpadButton_StickLUp | HidNpadButton_StickRUp)) state.scrollOffset -= 24;
                    if (held & (HidNpadButton_Down | HidNpadButton_StickLDown | HidNpadButton_StickRDown)) state.scrollOffset += 24;
                    


                } else if (state.screen == Screen::Options) {
                    // Navigation circulaire wrap-around
                    if (navUp) state.menuSelection = (state.menuSelection - 1 + 6) % 6;
                    if (navDown) state.menuSelection = (state.menuSelection + 1) % 6;
                    if (down & HidNpadButton_B) state.screen = Screen::Chat;
                    if (down & HidNpadButton_A) {
                        if (state.menuSelection == 0) {
                            state.screen = Screen::Models;
                            state.modelSelection = 0;
                            for (int i = 0; i < MODEL_COUNT; ++i) if (state.config.model == MODELS[i]) state.modelSelection = i;
                        } else if (state.menuSelection == 1) {
                            state.screen = Screen::Languages;
                            state.languageSelection = 0;
                            for (int i = 0; i < LANGUAGE_COUNT; ++i)
                                if (state.config.language == LANGUAGES[i].code) state.languageSelection = i;
                        } else if (state.menuSelection == 2) {
                            state.status = uiText(state.config, "loading_quota");
                            startQuotaFetch(state);
                            state.screen = Screen::Usage;
                        } else if (state.menuSelection == 3) {
                            std::string token;
                            if (openTokenKeyboard(token)) { state.config.token = token; saveConfig(state.config); }
                        } else if (state.menuSelection == 4) {
                            std::string image = findLatestAlbumImage();
                            if (image.empty()) {
                                state.status = uiText(state.config, "no_capture");
                                state.screen = Screen::Chat;
                            } else {
                                std::string question;
                                if (openKeyboard(question)) {
                                    if (state.messages.empty()) state.conversationTitle = uiText(state.config, "capture_title");
                                    state.messages.push_back({"user", "[Capture] " + question, nowText()});
                                    state.estimatedTokens += (unsigned long)(question.size() / 4 + 1);
                                    storeCurrentConversation(state);
                                    state.screen = Screen::Chat;
                                    state.scrollOffset = 1000000;
                                    startRequest(state, image);
                                }
                            }
                        } else running = false;
                    }
                } else if (state.screen == Screen::Models) {
                    // Navigation circulaire wrap-around
                    if (navUp) state.modelSelection = (state.modelSelection - 1 + MODEL_COUNT) % MODEL_COUNT;
                    if (navDown) state.modelSelection = (state.modelSelection + 1) % MODEL_COUNT;
                    if (down & HidNpadButton_B) state.screen = Screen::Options;
                    if (down & HidNpadButton_A) {
                        state.config.model = MODELS[state.modelSelection];
                        saveConfig(state.config);
                        state.status = uiText(state.config, "model_selected") + state.config.model;
                        state.screen = Screen::Chat;
                    }
                } else if (state.screen == Screen::Languages) {
                    // Navigation circulaire wrap-around
                    if (navUp) state.languageSelection = (state.languageSelection - 1 + LANGUAGE_COUNT) % LANGUAGE_COUNT;
                    if (navDown) state.languageSelection = (state.languageSelection + 1) % LANGUAGE_COUNT;
                    if (down & HidNpadButton_B) state.screen = Screen::Options;
                    if (down & HidNpadButton_A) {
                        state.config.language = LANGUAGES[state.languageSelection].code;
                        saveConfig(state.config);
                        state.status = uiText(state.config, "lang_selected") + std::string(LANGUAGES[state.languageSelection].name);
                        state.screen = Screen::Chat;
                    }
                } else if (state.screen == Screen::Usage) {
                    if (down & HidNpadButton_A) startQuotaFetch(state);
                    if (down & HidNpadButton_B) state.screen = Screen::Options;
                } else if (state.screen == Screen::ConfirmDelete) {
                    if (down & HidNpadButton_B) {
                        state.screen = Screen::Chat;
                    }
                    if (down & HidNpadButton_A) {
                        int convCount = state.conversations.size();
                        if (state.conversationSelection >= 0 && state.conversationSelection < convCount) {
                            bool wasCurrent = state.conversations[state.conversationSelection].id == state.conversationId;
                            state.conversations.erase(state.conversations.begin() + state.conversationSelection);
                            saveConversations(state.conversations);
                            if (wasCurrent) {
                                state.messages.clear();
                                state.conversationId = newId();
                                state.conversationTitle = uiText(state.config, "new_conversation");
                                state.conversationCreated = nowText();
                            }
                            state.conversationSelection = std::min(state.conversationSelection,
                                std::max(0, (int)state.conversations.size() - 1));
                        }
                        state.screen = Screen::Chat;
                    }
                }
            }
        }

        // ─── RÉSULTATS ASYNCHRONES ───
        {
            std::lock_guard<std::mutex> lock(state.resultMutex);
            if (state.resultReady) {
                state.messages.push_back({state.resultError ? "error" : "assistant", state.resultText, nowText()});
                if (!state.resultError) {
                    ++state.requestCount;
                    state.estimatedTokens += (unsigned long)(state.resultText.size() / 4 + 1);
                }
                state.status = state.resultError
                    ? uiText(state.config, "request_failed")
                    : uiText(state.config, "response_received");
                state.resultReady = false;
                state.scrollOffset = 1000000;
                storeCurrentConversation(state);
            }
        }

        renderApp(renderer, font, small, unicodeFont, unicodeSmall, qrTexture, state);
        SDL_Delay(16);
    }

    while (state.busy.load()) SDL_Delay(20);
    storeCurrentConversation(state);
    if (qrTexture) SDL_DestroyTexture(qrTexture);
    if (unicodeSmall) TTF_CloseFont(unicodeSmall);
    if (unicodeFont) TTF_CloseFont(unicodeFont);
    TTF_CloseFont(small);
    TTF_CloseFont(font);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    TTF_Quit();
    SDL_Quit();
    plExit();
    curl_global_cleanup();
    if (R_SUCCEEDED(romfsRc)) romfsExit();
    fsdevUnmountAll();
    socketExit();
    return 0;
}
