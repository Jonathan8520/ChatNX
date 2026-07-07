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
//  DESIGN SYSTEM — Palette de couleurs cohérente
// ============================================================================

namespace Theme {
    // Fond principal — dégradé sombre cohérent
    static constexpr SDL_Color bgDeep      = {10, 10, 18, 255};
    static constexpr SDL_Color bgCard      = {22, 22, 35, 255};
    static constexpr SDL_Color bgElevated  = {30, 30, 48, 255};
    static constexpr SDL_Color bgHover     = {40, 38, 65, 255};

    // Accent principal — violet vif
    static constexpr SDL_Color accentPrimary   = {109, 40, 217, 255};   // Violet intense
    static constexpr SDL_Color accentLight     = {139, 92, 246, 255};   // Violet clair
    static constexpr SDL_Color accentSubtle    = {67, 56, 202, 255};    // Violet moyen
    static constexpr SDL_Color accentGlow      = {167, 139, 250, 255};  // Lavande

    // Texte
    static constexpr SDL_Color textPrimary     = {240, 240, 245, 255};
    static constexpr SDL_Color textSecondary   = {180, 180, 195, 255};
    static constexpr SDL_Color textMuted       = {120, 120, 140, 255};
    static constexpr SDL_Color textAccent      = {199, 210, 254, 255};

    // Sémantique
    static constexpr SDL_Color success      = {74, 222, 128, 255};
    static constexpr SDL_Color warning      = {251, 191, 36, 255};
    static constexpr SDL_Color error        = {248, 113, 113, 255};
    static constexpr SDL_Color errorBg      = {60, 15, 15, 255};

    // Bulles de chat
    static constexpr SDL_Color bubbleUser      = {79, 70, 229, 255};
    static constexpr SDL_Color bubbleAssistant = {30, 30, 45, 255};

    // Scrollbar
    static constexpr SDL_Color scrollTrack     = {25, 25, 40, 255};
    static constexpr SDL_Color scrollThumb     = {80, 70, 180, 200};

    // Dimensions
    static constexpr int headerH     = 64;
    static constexpr int footerH     = 80;
    static constexpr int borderR     = 12;   // Border radius
    static constexpr int bubbleR     = 10;
    static constexpr int scrollW     = 6;
    static constexpr int chatPad     = 48;
    static constexpr int modalPadX   = 220;
    static constexpr int modalPadY   = 90;
    static constexpr int modalW      = 840;
    static constexpr int modalH      = 540;
    static constexpr int menuItemH   = 48;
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
    {"pl", "Polski"}, {"ru", "Русский"}, {"uk", "Українська"}, {"cs", "Čeština"},
    {"ro", "Română"}, {"el", "Ελληνικά"}, {"ar", "العربية"}, {"he", "עברית"},
    {"hi", "हिन्दी"}, {"id", "Bahasa Indonesia"}, {"vi", "Tiếng Việt"}, {"th", "ไทย"},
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
//  INTERNATIONALISATION — Système i18n complet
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
    // Touches / statuts
    if (!strcmp(key, "ready")) return uiChoice(cfg,"READY","PRÊT","LISTO","BEREIT","PRONTO","PRONTO","HAZIR","GEREED");
    if (!strcmp(key, "thinking")) return uiChoice(cfg,"THINKING...","RÉFLEXION...","PENSANDO...","DENKT NACH...","RIFLESSIONE...","PENSANDO...","DÜŞÜNÜYOR...","DENKT NA...");
    if (!strcmp(key, "welcome")) return uiChoice(cfg,"Welcome to ChatbotNX","Bienvenue sur ChatbotNX","Bienvenido a ChatbotNX","Willkommen bei ChatbotNX","Benvenuto su ChatbotNX","Bem-vindo ao ChatbotNX","ChatbotNX'e hoş geldiniz","Welkom bij ChatbotNX");
    if (!strcmp(key, "start")) return uiChoice(cfg,"Press A to start a conversation.","Appuyez sur A pour commencer une conversation.","Pulsa A para iniciar una conversación.","Drücke A, um ein Gespräch zu beginnen.","Premi A per iniziare una conversazione.","Prima A para iniciar uma conversa.","Sohbet başlatmak için A'ya basın.","Druk op A om een gesprek te starten.");
    if (!strcmp(key, "write")) return uiChoice(cfg,"A  Write","A  Écrire","A  Escribir","A  Schreiben","A  Scrivi","A  Escrever","A  Yaz","A  Schrijven");
    if (!strcmp(key, "new")) return uiChoice(cfg,"X  New","X  Nouveau","X  Nuevo","X  Neu","X  Nuovo","X  Novo","X  Yeni","X  Nieuw");
    if (!strcmp(key, "conversations")) return uiChoice(cfg,"-  Conversations","-  Conversations","-  Conversaciones","-  Gespräche","-  Conversazioni","-  Conversas","-  Sohbetler","-  Gesprekken");
    if (!strcmp(key, "scroll")) return uiChoice(cfg,"Up/Down  Scroll","Haut/Bas  Défiler","Arriba/Abajo  Desplazar","Hoch/Runter  Scrollen","Su/Giù  Scorri","Cima/Baixo  Rolar","Yukarı/Aşağı  Kaydır","Omhoog/Omlaag  Scrollen");
    if (!strcmp(key, "options")) return uiChoice(cfg,"Options","Options","Opciones","Optionen","Opzioni","Opções","Seçenekler","Opties");
    if (!strcmp(key, "back")) return uiChoice(cfg,"B  Back","B  Retour","B  Volver","B  Zurück","B  Indietro","B  Voltar","B  Geri","B  Terug");
    if (!strcmp(key, "model")) return uiChoice(cfg,"AI model","Modèle IA","Modelo de IA","KI-Modell","Modello IA","Modelo de IA","Yapay zekâ modeli","AI-model");
    if (!strcmp(key, "language")) return uiChoice(cfg,"Language","Langue","Idioma","Sprache","Lingua","Idioma","Dil","Taal");
    if (!strcmp(key, "usage")) return uiChoice(cfg,"Usage and quota","Usage et quota","Uso y cuota","Nutzung und Kontingent","Utilizzo e quota","Uso e cota","Kullanım ve kota","Gebruik en quotum");
    if (!strcmp(key, "token")) return uiChoice(cfg,"Change Puter token","Modifier le jeton Puter","Cambiar token de Puter","Puter-Token ändern","Cambia token Puter","Alterar token Puter","Puter jetonunu değiştir","Puter-token wijzigen");
    if (!strcmp(key, "analyze")) return uiChoice(cfg,"Analyze latest screenshot","Analyser la dernière capture","Analizar última captura","Letzten Screenshot analysieren","Analizza ultima schermata","Analisar última captura","Son ekran görüntüsünü analiz et","Laatste screenshot analyseren");
    if (!strcmp(key, "quit")) return uiChoice(cfg,"Quit ChatbotNX","Quitter ChatbotNX","Salir de ChatbotNX","ChatbotNX beenden","Esci da ChatbotNX","Sair do ChatbotNX","ChatbotNX'ten çık","ChatbotNX afsluiten");
    // Modèles
    if (!strcmp(key, "choose_model")) return uiChoice(cfg,"Choose AI model","Choisir le modèle IA","Elegir modelo de IA","KI-Modell wählen","Scegli modello IA","Escolher modelo de IA","Yapay zekâ modelini seçin","AI-model kiezen");
    if (!strcmp(key, "model_note")) return uiChoice(cfg,"Cost and capabilities vary by model.","Le coût et les capacités varient selon le modèle.","El coste y las capacidades varían según el modelo.","Kosten und Fähigkeiten variieren je nach Modell.","Costi e capacità variano per modello.","Custo e capacidades variam conforme o modelo.","Maliyet ve yetenekler modele göre değişir.","Kosten en mogelijkheden variëren per model.");
    if (!strcmp(key, "choose")) return uiChoice(cfg,"A Select     B Back","A Choisir     B Retour","A Elegir     B Volver","A Wählen     B Zurück","A Scegli     B Indietro","A Escolher     B Voltar","A Seç     B Geri","A Kiezen     B Terug");
    // Langues
    if (!strcmp(key, "response_language")) return uiChoice(cfg,"Response language","Langue des réponses","Idioma de respuesta","Antwortsprache","Lingua di risposta","Idioma de resposta","Yanıt dili","Antwoordtaal");
    if (!strcmp(key, "languages_available")) return uiChoice(cfg,"28 languages available","28 langues disponibles","28 idiomas disponibles","28 Sprachen verfügbar","28 lingue disponibili","28 idiomas disponíveis","28 dil mevcut","28 talen beschikbaar");
    // Usage
    if (!strcmp(key, "usage_title")) return uiChoice(cfg,"ChatbotNX usage","Usage ChatbotNX","Uso de ChatbotNX","ChatbotNX-Nutzung","Utilizzo ChatbotNX","Uso do ChatbotNX","ChatbotNX kullanımı","ChatbotNX-gebruik");
    if (!strcmp(key, "refresh")) return uiChoice(cfg,"A Refresh","A Actualiser","A Actualizar","A Aktualisieren","A Aggiorna","A Atualizar","A Yenile","A Vernieuwen");
    if (!strcmp(key, "usage_quota")) return uiChoice(cfg,"Quota used","Quota utilisé","Cuota utilizada","Kontingent genutzt","Quota utilizzata","Cota utilizada","Kota kullanıldı","Quotum gebruikt");
    if (!strcmp(key, "remaining")) return uiChoice(cfg,"Remaining","Restant","Restante","Verbleibend","Rimanente","Restante","Kalan","Resterend");
    if (!strcmp(key, "usage_info")) return uiChoice(cfg,"Monthly data provided by Puter in real time.","Données mensuelles fournies par Puter en temps réel.","Datos mensuales proporcionados por Puter en tiempo real.","Monatliche Daten von Puter in Echtzeit.","Dati mensili forniti da Puter in tempo reale.","Dados mensais fornecidos por Puter em tempo real.","Puter tarafından gerçek zamanlı aylık veriler.","Maandelijkse gegevens van Puter in realtime.");
    // Conversations
    if (!strcmp(key, "saved_conversations")) return uiChoice(cfg,"Saved conversations","Conversations sauvegardées","Conversaciones guardadas","Gespeicherte Gespräche","Conversazioni salvate","Conversas salvas","Kayıtlı sohbetler","Opgeslagen gesprekken");
    if (!strcmp(key, "none_saved")) return uiChoice(cfg,"No saved conversations","Aucune conversation sauvegardée","Sin conversaciones guardadas","Keine gespeicherten Gespräche","Nessuna conversazione salvata","Nenhuma conversa salva","Kayıtlı sohbet yok","Geen opgeslagen gesprekken");
    if (!strcmp(key, "manage_conversation")) return uiChoice(cfg,"Manage conversation","Gérer la conversation","Gestionar conversación","Gespräch verwalten","Gestisci conversazione","Gerenciar conversa","Sohbeti yönet","Gesprek beheren");
    if (!strcmp(key, "rename")) return uiChoice(cfg,"Rename","Renommer","Renombrar","Umbenennen","Rinomina","Renomear","Yeniden adlandır","Hernoemen");
    if (!strcmp(key, "delete")) return uiChoice(cfg,"Delete","Supprimer","Eliminar","Löschen","Elimina","Excluir","Sil","Verwijderen");
    if (!strcmp(key, "conv_actions")) return uiChoice(cfg,"A Open    + Manage    X New    B Back","A Ouvrir    + Gérer    X Nouveau    B Retour","A Abrir    + Gestionar    X Nuevo    B Volver","A Öffnen    + Verwalten    X Neu    B Zurück","A Apri    + Gestisci    X Nuovo    B Indietro","A Abrir    + Gerenciar    X Novo    B Voltar","A Aç    + Yönet    X Yeni    B Geri","A Open    + Beheer    X Nieuw    B Terug");
    if (!strcmp(key, "confirm_actions")) return uiChoice(cfg,"A Confirm     B Back","A Valider     B Retour","A Confirmar     B Volver","A Bestätigen     B Zurück","A Conferma     B Indietro","A Confirmar     B Voltar","A Onayla     B Geri","A Bevestigen     B Terug");
    // Labels chat
    if (!strcmp(key, "you")) return uiChoice(cfg,"YOU","VOUS","TÚ","DU","TU","VOCÊ","SEN","JIJ");
    if (!strcmp(key, "error_label")) return uiChoice(cfg,"ERROR","ERREUR","ERROR","FEHLER","ERRORE","ERRO","HATA","FOUT");
    if (!strcmp(key, "assistant_label")) return "CHATBOTNX";
    // Nouvelles conversations
    if (!strcmp(key, "new_conversation")) return uiChoice(cfg,"New conversation","Nouvelle conversation","Nueva conversación","Neues Gespräch","Nuova conversazione","Nova conversa","Yeni sohbet","Nieuw gesprek");
    if (!strcmp(key, "new_conv_status")) return uiChoice(cfg,"New conversation.","Nouvelle conversation.","Nueva conversación.","Neues Gespräch.","Nuova conversazione.","Nova conversa.","Yeni sohbet.","Nieuw gesprek.");
    if (!strcmp(key, "response_received")) return uiChoice(cfg,"Response received. A : continue","Réponse reçue. A : continuer","Respuesta recibida. A : continuar","Antwort erhalten. A : weiter","Risposta ricevuta. A : continua","Resposta recebida. A : continuar","Yanıt alındı. A : devam","Antwoord ontvangen. A : doorgaan");
    if (!strcmp(key, "request_failed")) return uiChoice(cfg,"Request failed.","La requête a échoué.","La solicitud ha fallado.","Anfrage fehlgeschlagen.","Richiesta fallita.","A solicitação falhou.","İstek başarısız.","Verzoek mislukt.");
    if (!strcmp(key, "ai_thinking")) return uiChoice(cfg,"Puter is thinking...","Puter réfléchit...","Puter está pensando...","Puter denkt nach...","Puter sta riflettendo...","Puter está pensando...","Puter düşünüyor...","Puter denkt na...");
    if (!strcmp(key, "loading_quota")) return uiChoice(cfg,"Loading Puter quota...","Chargement du quota Puter...","Cargando cuota de Puter...","Lade Puter-Kontingent...","Caricamento quota Puter...","Carregando cota Puter...","Puter kotası yükleniyor...","Puter-quotum laden...");
    if (!strcmp(key, "model_selected")) return uiChoice(cfg,"Model selected: ","Modèle sélectionné : ","Modelo seleccionado: ","Modell ausgewählt: ","Modello selezionato: ","Modelo selecionado: ","Model seçildi: ","Model geselecteerd: ");
    if (!strcmp(key, "lang_selected")) return uiChoice(cfg,"Language selected: ","Langue sélectionnée : ","Idioma seleccionado: ","Sprache ausgewählt: ","Lingua selezionata: ","Idioma selecionado: ","Dil seçildi: ","Taal geselecteerd: ");
    if (!strcmp(key, "no_capture")) return uiChoice(cfg,"No capture found in Nintendo/Album.","Aucune capture trouvée dans Nintendo/Album.","Ninguna captura encontrada en Nintendo/Album.","Kein Screenshot in Nintendo/Album gefunden.","Nessuna cattura trovata in Nintendo/Album.","Nenhuma captura encontrada em Nintendo/Album.","Nintendo/Album'da ekran görüntüsü bulunamadı.","Geen screenshot gevonden in Nintendo/Album.");
    if (!strcmp(key, "capture_title")) return uiChoice(cfg,"Screenshot analysis","Analyse d'une capture","Análisis de captura","Screenshot-Analyse","Analisi screenshot","Análise de captura","Ekran görüntüsü analizi","Screenshot-analyse");
    // Delete confirmation
    if (!strcmp(key, "confirm_delete")) return uiChoice(cfg,"Really delete this conversation?","Supprimer cette conversation ?","¿Eliminar esta conversación?","Dieses Gespräch wirklich löschen?","Eliminare questa conversazione?","Excluir esta conversa?","Bu sohbeti silmek istediğinize emin misiniz?","Dit gesprek echt verwijderen?");
    if (!strcmp(key, "yes_delete")) return uiChoice(cfg,"A  Yes, delete","A  Oui, supprimer","A  Sí, eliminar","A  Ja, löschen","A  Sì, elimina","A  Sim, excluir","A  Evet, sil","A  Ja, verwijderen");
    if (!strcmp(key, "no_cancel")) return uiChoice(cfg,"B  Cancel","B  Annuler","B  Cancelar","B  Abbrechen","B  Annulla","B  Cancelar","B  İptal","B  Annuleren");
    // Config screen
    if (!strcmp(key, "config_required")) return uiChoice(cfg,"Puter configuration required","Configuration Puter requise","Configuración de Puter necesaria","Puter-Konfiguration erforderlich","Configurazione Puter necessaria","Configuração do Puter necessária","Puter yapılandırması gerekli","Puter-configuratie vereist");
    if (!strcmp(key, "scan_qr")) return uiChoice(cfg,"Scan this QR code with your phone","Scannez ce QR code avec votre téléphone","Escanee este código QR con su teléfono","Scannen Sie diesen QR-Code mit Ihrem Handy","Scansiona questo codice QR con il tuo telefono","Escaneie este código QR com seu celular","Bu QR kodunu telefonunuzla tarayın","Scan deze QR-code met uw telefoon");
    if (!strcmp(key, "step1")) return uiChoice(cfg,"1. Open the Puter dashboard","1. Ouvrez le tableau de bord Puter","1. Abra el panel de Puter","1. Öffnen Sie das Puter-Dashboard","1. Apri la dashboard di Puter","1. Abra o painel do Puter","1. Puter panelini açın","1. Open het Puter-dashboard");
    if (!strcmp(key, "step2")) return uiChoice(cfg,"2. Create an API Token","2. Créez un API Token","2. Cree un token de API","2. Erstellen Sie einen API-Token","2. Crea un API Token","2. Crie um API Token","2. Bir API Jetonu oluşturun","2. Maak een API-token aan");
    if (!strcmp(key, "step3")) return uiChoice(cfg,"3. Save it in config.json","3. Enregistrez-le dans config.json","3. Guárdelo en config.json","3. Speichern Sie ihn in config.json","3. Salvalo in config.json","3. Salve-o em config.json","3. config.json'a kaydedin","3. Sla het op in config.json");
    if (!strcmp(key, "reload_config")) return uiChoice(cfg,"A  Reload configuration","A  Recharger la configuration","A  Recargar configuración","A  Konfiguration neu laden","A  Ricarica configurazione","A  Recarregar configuração","A  Yapılandırmayı yeniden yükle","A  Configuratie herladen");
    if (!strcmp(key, "enter_token")) return uiChoice(cfg,"Y  Enter token manually","Y  Saisir le jeton manuellement","Y  Introducir token manualmente","Y  Token manuell eingeben","Y  Inserisci token manualmente","Y  Inserir token manualmente","Y  Jetonu elle girin","Y  Token handmatig invoeren");
    if (!strcmp(key, "token_hidden")) return uiChoice(cfg,"The token is hidden and never shown in logs.","Le jeton est masqué et ne sera jamais affiché dans les logs.","El token está oculto y nunca se muestra en los registros.","Das Token ist verborgen und wird nie in den Logs angezeigt.","Il token è nascosto e non viene mai mostrato nei log.","O token está oculto e nunca é mostrado nos logs.","Jeton gizlidir ve hiçbir zaman günlüklerde gösterilmez.","Het token is verborgen en wordt nooit in de logs getoond.");
    if (!strcmp(key, "token_missing")) return uiChoice(cfg,"Token missing: edit /config/chatbotNX/config.json on SD card.","Jeton manquant: editez /config/chatbotNX/config.json sur la carte SD.","Token ausente: edite /config/chatbotNX/config.json en la tarjeta SD.","Token fehlt: Bearbeiten Sie /config/chatbotNX/config.json auf der SD-Karte.","Token mancante: modifica /config/chatbotNX/config.json sulla scheda SD.","Token ausente: edite /config/chatbotNX/config.json no cartão SD.","Jeton eksik: SD karttaki /config/chatbotNX/config.json'ı düzenleyin.","Token ontbreekt: bewerk /config/chatbotNX/config.json op de SD-kaart.");
    if (!strcmp(key, "token_saved")) return uiChoice(cfg,"Puter token saved. A : start","Jeton Puter enregistré. A : commencer","Token de Puter guardado. A : iniciar","Puter-Token gespeichert. A : starten","Token Puter salvato. A : inizia","Token Puter salvo. A : iniciar","Puter jetonu kaydedildi. A : başla","Puter-token opgeslagen. A : starten");
    if (!strcmp(key, "config_reloaded")) return uiChoice(cfg,"Configuration reloaded.","Configuration rechargée.","Configuración recargada.","Konfiguration neu geladen.","Configurazione ricaricata.","Configuração recarregada.","Yapılandırma yeniden yüklendi.","Configuratie herladen.");
    if (!strcmp(key, "add_token_first")) return uiChoice(cfg,"Add your Puter token to config.json first.","Ajoutez d'abord votre jeton Puter dans config.json.","Añada primero su token Puter en config.json.","Fügen Sie zuerst Ihr Puter-Token in config.json hinzu.","Aggiungi prima il tuo token Puter in config.json.","Adicione primeiro o seu token Puter em config.json.","Önce Puter jetonunuzu config.json'a ekleyin.","Voeg eerst uw Puter-token toe aan config.json.");
    if (!strcmp(key, "save_error")) return uiChoice(cfg,"Unable to save config.json.","Impossible d'enregistrer config.json.","No se puede guardar config.json.","config.json konnte nicht gespeichert werden.","Impossibile salvare config.json.","Não foi possível salvar config.json.","config.json kaydedilemedi.","Kan config.json niet opslaan.");

    return key;
}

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

enum class Screen { Chat, Options, Conversations, ConversationActions, ConfirmDelete, Models, Languages, Usage };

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
    // Touch feedback
    Uint32 touchFlashUntil = 0;
    int touchFlashIndex = -1;
    // Quota loading (async)
    std::atomic<bool> quotaBusy{false};
    std::mutex quotaMutex;
    bool quotaResultReady = false;
};

// ============================================================================
//  UTILITAIRES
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

// ============================================================================
//  PERSISTANCE (CONVERSATIONS & CONFIG)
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

// FIX: Lecture dynamique sans buffer fixe — plus de troncation silencieuse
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
    // Read header line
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

static void storeCurrentConversation(AppState& state) {
    if (state.conversationId.empty() || state.messages.empty()) return;
    std::string updated = nowText();
    auto it = std::find_if(state.conversations.begin(), state.conversations.end(),
        [&](const Conversation& c) { return c.id == state.conversationId; });
    Conversation snapshot{state.conversationId, state.conversationTitle,
        state.conversationCreated, updated, state.messages};
    if (it == state.conversations.end()) state.conversations.insert(state.conversations.begin(), snapshot);
    else {
        *it = snapshot;
        std::rotate(state.conversations.begin(), it, it + 1);
    }
    saveConversations(state.conversations);
}

static void beginConversation(AppState& state) {
    storeCurrentConversation(state);
    state.messages.clear();
    state.conversationId = newId();
    state.conversationTitle = uiText(state.config, "new_conversation");
    state.conversationCreated = nowText();
    state.scrollOffset = 0;
}

static void loadConversation(AppState& state, int index) {
    if (index < 0 || index >= (int)state.conversations.size()) return;
    const Conversation c = state.conversations[index];
    storeCurrentConversation(state);
    state.conversationId = c.id; state.conversationTitle = c.title;
    state.conversationCreated = c.created; state.messages = c.messages;
    state.scrollOffset = 1000000;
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
//  JSON — Échappement et parsing
// ============================================================================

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

// FIX: saveConfig utilise jsonEscape pour prévenir l'injection JSON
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

static void appendUtf8(std::string& out, unsigned int cp) {
    if (cp <= 0x7F) out += (char)cp;
    else if (cp <= 0x7FF) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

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
                appendUtf8(out, cp);
                break;
            }
            default: return false;
        }
    }
    return false;
}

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

// ============================================================================
//  ALBUM / IMAGE
// ============================================================================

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

static unsigned long long albumDateKey(const CapsAlbumFileDateTime& d) {
    return (((((((unsigned long long)d.year * 13 + d.month) * 32 + d.day) * 24 + d.hour)
        * 60 + d.minute) * 60 + d.second) * 256 + d.id);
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
        printf("[ALBUM] stockage=%d count=%llu rc=0x%08x\n", (int)storage,
               (unsigned long long)count, rc);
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
        } else printf("[ALBUM] chargement: 0x%08x\n", rc);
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
    printf("[ALBUM] fallback SD: %s\n", path.empty() ? "aucune image" : path.c_str());
    return path;
}

// ============================================================================
//  API PUTER
// ============================================================================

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

// FIX: fetchPuterUsage retourne maintenant le résultat sans toucher directement au state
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

// FIX: Thread dédié pour le chargement du quota — plus de freeze UI
struct QuotaJob {
    AppState* state;
    std::string token;
};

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
    printf("[API] Initialisation HTTPS...\n");
    fflush(stdout);
    CURL* curl = curl_easy_init();
    if (!curl) {
        error = "Impossible d'initialiser le client HTTPS.";
        return false;
    }
    std::string response;
    std::string body = buildRequest(cfg, history, imagePath);
    printf("[API] Requete prete (%zu octets, %zu messages)\n", body.size(), history.size());
    fflush(stdout);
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

    printf("[API] Connexion a Puter...\n");
    fflush(stdout);
    CURLcode cc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    printf("[API] Termine: curl=%d, HTTP=%ld, reponse=%zu octets\n",
           (int)cc, status, response.size());
    fflush(stdout);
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
        printf("[API] Reponse inattendue (%zu octets)\n", response.size());
        return false;
    }
    answer = cleanAssistantText(answer);
    return true;
}

struct RequestJob {
    AppState* state;
    Config config;
    std::vector<Message> history;
    std::string imagePath;
};

static int SDLCALL requestThread(void* userdata) {
    RequestJob* job = static_cast<RequestJob*>(userdata);
    printf("[API] Thread demarre avec une pile dediee.\n");
    fflush(stdout);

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
    printf("[API] Creation du thread reseau...\n");
    fflush(stdout);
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
//  CLAVIER SWITCH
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
//  RENDERING — Primitives de dessin améliorées
// ============================================================================

static SDL_Color sdlColor(Uint8 r, Uint8 g, Uint8 b, Uint8 a = 255) {
    return SDL_Color{r, g, b, a};
}

static void fillRect(SDL_Renderer* renderer, int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    SDL_Rect rect{x, y, w, h};
    SDL_RenderFillRect(renderer, &rect);
}

// Dessine un cercle rempli (pour les coins arrondis)
static void fillCircleQuadrants(SDL_Renderer* renderer, int cx, int cy, int radius) {
    for (int dy = -radius; dy <= radius; dy++) {
        int dx = (int)std::sqrt((double)(radius * radius - dy * dy));
        SDL_RenderDrawLine(renderer, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

// Rectangle avec coins arrondis — l'amélioration UI la plus visible
static void fillRoundedRect(SDL_Renderer* renderer, int x, int y, int w, int h, int r, SDL_Color c) {
    if (r <= 0 || w <= 0 || h <= 0) { fillRect(renderer, x, y, w, h, c); return; }
    r = std::min(r, std::min(w / 2, h / 2));
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    // Corps central + flancs
    SDL_Rect rects[3] = {
        {x + r, y, w - 2 * r, h},
        {x, y + r, r, h - 2 * r},
        {x + w - r, y + r, r, h - 2 * r}
    };
    SDL_RenderFillRects(renderer, rects, 3);
    // Quatre coins arrondis
    int cx[4] = {x + r, x + w - r - 1, x + r, x + w - r - 1};
    int cy[4] = {y + r, y + r, y + h - r - 1, y + h - r - 1};
    for (int corner = 0; corner < 4; corner++) {
        for (int dy = -r; dy <= 0; dy++) {
            int dx = (int)std::sqrt((double)(r * r - dy * dy));
            // Top corners
            if (corner < 2) {
                int startX = (corner == 0) ? cx[corner] - dx : cx[corner] - dx;
                int endX = cx[corner] + dx;
                SDL_RenderDrawLine(renderer, startX, cy[corner] + dy, endX, cy[corner] + dy);
            }
        }
        for (int dy = 0; dy <= r; dy++) {
            int dx = (int)std::sqrt((double)(r * r - dy * dy));
            // Bottom corners
            if (corner >= 2) {
                int startX = cx[corner] - dx;
                int endX = cx[corner] + dx;
                SDL_RenderDrawLine(renderer, startX, cy[corner] + dy, endX, cy[corner] + dy);
            }
        }
    }
}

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

static int messageHeight(TTF_Font* font, const Message& message, int width) {
    return 42 + (int)wrapText(font, message.text, width - 36).size() * 27;
}

static bool languageNeedsUnicodeFont(const std::string& code) {
    return code == "ar" || code == "he" || code == "hi" || code == "vi" || code == "th" ||
           code == "zh-CN" || code == "zh-TW" || code == "ko";
}

// Dessine une scrollbar verticale élégante
static void drawScrollbar(SDL_Renderer* renderer, int x, int viewH, int contentH, int scrollOffset) {
    if (contentH <= viewH) return;  // Pas besoin de scrollbar
    int trackH = viewH - 20;
    int thumbH = std::max(30, trackH * viewH / contentH);
    int maxScroll = contentH - viewH;
    int thumbY = 10 + (scrollOffset * (trackH - thumbH)) / std::max(1, maxScroll);

    // Track (piste)
    fillRoundedRect(renderer, x, Theme::headerH + 10, Theme::scrollW, trackH,
                    Theme::scrollW / 2, Theme::scrollTrack);
    // Thumb (curseur)
    fillRoundedRect(renderer, x, Theme::headerH + thumbY, Theme::scrollW, thumbH,
                    Theme::scrollW / 2, Theme::scrollThumb);
}

// ============================================================================
//  RENDERING — Application principale
// ============================================================================

static void renderApp(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* small,
                      TTF_Font* unicodeFont, TTF_Font* unicodeSmall,
                      SDL_Texture* qrTexture, AppState& state) {
    const int width = 1280;
    const int chatAreaTop = Theme::headerH + 2;
    const int chatAreaH = 720 - chatAreaTop - Theme::footerH;
    TTF_Font* bodyFont = languageNeedsUnicodeFont(state.config.language) && unicodeFont ? unicodeFont : font;
    TTF_Font* bodySmall = languageNeedsUnicodeFont(state.config.language) && unicodeSmall ? unicodeSmall : small;

    // Fond principal
    SDL_SetRenderDrawColor(renderer, Theme::bgDeep.r, Theme::bgDeep.g, Theme::bgDeep.b, 255);
    SDL_RenderClear(renderer);

    // ─── HEADER ───
    // Gradient header subtil (deux bandes)
    fillRect(renderer, 0, 0, width, Theme::headerH / 2, sdlColor(28, 26, 62));
    fillRect(renderer, 0, Theme::headerH / 2, width, Theme::headerH / 2, sdlColor(22, 21, 52));
    // Ligne accent
    fillRect(renderer, 0, Theme::headerH - 2, width, 2, Theme::accentLight);
    // Logo
    fillRoundedRect(renderer, 22, 11, 42, 42, 8, Theme::accentPrimary);
    drawText(renderer, font, "NX", 27, 17, Theme::textPrimary);
    drawText(renderer, font, "ChatbotNX", 80, 16, Theme::textAccent);
    // Titre de la conversation (tronqué)
    drawText(renderer, small, state.conversationTitle, 260, 23, Theme::accentGlow);
    // Indicateur de statut
    SDL_Color statusColor = state.busy.load() ? Theme::warning : Theme::success;
    const char* statusLabel = uiText(state.config, state.busy.load() ? "thinking" : "ready");
    // Pastille de statut (petit cercle)
    fillRoundedRect(renderer, 1095, 26, 10, 10, 5, statusColor);
    drawText(renderer, small, statusLabel, 1112, 22, statusColor);

    // ─── ZONE DE CHAT ───
    SDL_Rect clip{0, chatAreaTop, width, chatAreaH};
    SDL_RenderSetClipRect(renderer, &clip);
    int contentWidth = 820;
    int totalHeight = 26;
    for (const Message& m : state.messages) totalHeight += messageHeight(bodyFont, m, contentWidth);
    int maxScroll = std::max(0, totalHeight - chatAreaH + 20);
    state.scrollOffset = std::max(0, std::min(state.scrollOffset, maxScroll));
    int y = chatAreaTop + 20 - state.scrollOffset;

    if (state.messages.empty()) {
        // Écran d'accueil
        drawText(renderer, font, uiText(state.config, "welcome"), 430, 280, Theme::textPrimary);
        drawText(renderer, small, uiText(state.config, "start"), 405, 318, Theme::textMuted);
    } else {
        for (const Message& m : state.messages) {
            bool user = m.role == "user";
            bool isError = m.role == "error";
            std::vector<std::string> lines = wrapText(bodyFont, m.text, contentWidth - 36);
            int bubbleH = 30 + (int)lines.size() * 27;
            int x = user ? width - contentWidth - Theme::chatPad : Theme::chatPad;
            int bubbleW = contentWidth;
            SDL_Color bg = user ? Theme::bubbleUser : (isError ? Theme::errorBg : Theme::bubbleAssistant);

            // Bulle avec coins arrondis
            fillRoundedRect(renderer, x, y, bubbleW, bubbleH, Theme::bubbleR, bg);

            // Label (traduit)
            std::string label = user ? uiText(state.config, "you")
                              : (isError ? uiText(state.config, "error_label")
                                         : uiText(state.config, "assistant_label"));
            if (!m.timestamp.empty()) label += "  " + m.timestamp;
            drawText(renderer, bodySmall, label,
                     x + 18, y + 8, user ? Theme::textAccent : Theme::accentGlow);
            int textY = y + 32;
            for (const std::string& line : lines) {
                drawText(renderer, bodyFont, line, x + 18, textY, Theme::textPrimary);
                textY += 27;
            }
            y += bubbleH + 12;
        }
    }
    SDL_RenderSetClipRect(renderer, nullptr);

    // Scrollbar
    drawScrollbar(renderer, width - 14, chatAreaH, totalHeight, state.scrollOffset);

    // ─── FOOTER ───
    fillRect(renderer, 0, 720 - Theme::footerH, width, Theme::footerH, sdlColor(14, 14, 26));
    fillRect(renderer, 0, 720 - Theme::footerH, width, 1, Theme::accentSubtle);
    drawText(renderer, small, state.status, 26, 720 - Theme::footerH + 12, Theme::textMuted);

    int footerY = 720 - Theme::footerH + 42;
    drawText(renderer, font, uiText(state.config, "write"), 26, footerY, Theme::textPrimary);
    drawText(renderer, font, uiText(state.config, "new"), 190, footerY, Theme::textPrimary);
    drawText(renderer, font, uiText(state.config, "conversations"), 390, footerY, Theme::textPrimary);
    drawText(renderer, font, uiText(state.config, "scroll"), 700, footerY, Theme::textPrimary);
    drawText(renderer, font, std::string("+  ") + uiText(state.config, "options"), 1050, footerY, Theme::textPrimary);

    // ─── MODAL: Token manquant ───
    if (state.config.token.empty()) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        fillRect(renderer, 0, 0, width, 720, sdlColor(0, 0, 0, 185));
        fillRoundedRect(renderer, 150, 92, 980, 536, Theme::borderR, Theme::bgCard);
        fillRect(renderer, 150, 92, 980, 4, Theme::accentPrimary);
        drawText(renderer, font, uiText(state.config, "config_required"), 190, 120, Theme::textAccent);
        if (qrTexture) {
            SDL_Rect qrDst{190, 175, 288, 288};
            SDL_RenderCopy(renderer, qrTexture, nullptr, &qrDst);
        }
        drawText(renderer, small, uiText(state.config, "scan_qr"), 190, 476, Theme::textMuted);
        drawText(renderer, small, "puter.com/dashboard#account", 190, 504, Theme::accentGlow);
        drawText(renderer, font, uiText(state.config, "step1"), 535, 188, Theme::textPrimary);
        drawText(renderer, font, uiText(state.config, "step2"), 535, 233, Theme::textPrimary);
        drawText(renderer, font, uiText(state.config, "step3"), 535, 278, Theme::textPrimary);
        drawText(renderer, small, "/config/chatbotNX/config.json", 565, 316, Theme::accentGlow);
        drawText(renderer, font, uiText(state.config, "reload_config"), 535, 400, Theme::success);
        drawText(renderer, font, uiText(state.config, "enter_token"), 535, 445, Theme::warning);
        drawText(renderer, font, "+  Quit", 535, 490, Theme::textPrimary);
        drawText(renderer, small, uiText(state.config, "token_hidden"), 535, 550, Theme::textMuted);
    }

    // ─── MODALES D'OPTIONS ───
    auto modal = [&](const std::string& title) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        fillRect(renderer, 0, 0, width, 720, sdlColor(0, 0, 0, 190));
        fillRoundedRect(renderer, Theme::modalPadX, Theme::modalPadY, Theme::modalW, Theme::modalH,
                        Theme::borderR, Theme::bgCard);
        fillRect(renderer, Theme::modalPadX, Theme::modalPadY, Theme::modalW, 4, Theme::accentLight);
        drawText(renderer, font, title, Theme::modalPadX + 40, Theme::modalPadY + 30, Theme::textAccent);
        drawText(renderer, small, uiText(state.config, "back"), Theme::modalPadX + Theme::modalW - 120,
                 Theme::modalPadY + 33, Theme::textMuted);
    };

    auto row = [&](const std::string& text, int index, int yPos, bool highlighted = false) {
        Uint32 now = SDL_GetTicks();
        bool touchFlash = (state.touchFlashIndex == index && now < state.touchFlashUntil);
        if (state.menuSelection == index || touchFlash) {
            fillRoundedRect(renderer, Theme::modalPadX + 20, yPos - 7,
                            Theme::modalW - 40, 42, 8,
                            touchFlash ? Theme::accentLight : Theme::accentSubtle);
        }
        drawText(renderer, font, text, Theme::modalPadX + 45, yPos, Theme::textPrimary);
    };

    if (!state.config.token.empty() && state.screen == Screen::Options) {
        modal(uiText(state.config, "options"));
        std::string languageName = state.config.language;
        for (const auto& language : LANGUAGES) if (state.config.language == language.code) languageName = language.name;
        int baseY = Theme::modalPadY + 90;
        row(std::string(uiText(state.config, "model")) + "     " + state.config.model, 0, baseY);
        row(std::string(uiText(state.config, "language")) + "        " + languageName, 1, baseY + Theme::menuItemH);
        row(uiText(state.config, "usage"), 2, baseY + Theme::menuItemH * 2);
        row(uiText(state.config, "token"), 3, baseY + Theme::menuItemH * 3);
        row(uiText(state.config, "analyze"), 4, baseY + Theme::menuItemH * 4);
        row(uiText(state.config, "quit"), 5, baseY + Theme::menuItemH * 5);
        drawText(renderer, small, uiText(state.config, "choose"),
                 Theme::modalPadX + 40, Theme::modalPadY + Theme::modalH - 50, Theme::textMuted);

    } else if (state.screen == Screen::Models) {
        modal(uiText(state.config, "choose_model"));
        int baseY = Theme::modalPadY + 80;
        for (int i = 0; i < MODEL_COUNT; ++i) row(MODELS[i], i, baseY + i * Theme::menuItemH);
        drawText(renderer, small, uiText(state.config, "model_note"),
                 Theme::modalPadX + 40, Theme::modalPadY + Theme::modalH - 70, Theme::textMuted);
        drawText(renderer, small, uiText(state.config, "choose"),
                 Theme::modalPadX + 40, Theme::modalPadY + Theme::modalH - 40, Theme::textMuted);

    } else if (state.screen == Screen::Languages) {
        modal(uiText(state.config, "response_language"));
        int first = std::max(0, state.languageSelection - 7);
        int baseY = Theme::modalPadY + 80;
        for (int i = first; i < LANGUAGE_COUNT && i < first + 8; ++i) {
            state.menuSelection = state.languageSelection;
            int yPos = baseY + (i - first) * Theme::menuItemH;
            if (state.menuSelection == i)
                fillRoundedRect(renderer, Theme::modalPadX + 20, yPos - 7,
                                Theme::modalW - 40, 42, 8, Theme::accentSubtle);
            drawText(renderer, unicodeFont ? unicodeFont : font, LANGUAGES[i].name,
                     Theme::modalPadX + 45, yPos, Theme::textPrimary);
        }
        drawText(renderer, small,
                 std::string(uiText(state.config, "languages_available")) + "     " + uiText(state.config, "choose"),
                 Theme::modalPadX + 40, Theme::modalPadY + Theme::modalH - 40, Theme::textMuted);

    } else if (state.screen == Screen::Usage) {
        modal(uiText(state.config, "usage_title"));
        int baseY = Theme::modalPadY + 90;
        if (state.quotaBusy.load()) {
            drawText(renderer, font, uiText(state.config, "loading_quota"), Theme::modalPadX + 50, baseY + 30, Theme::warning);
        } else if (state.quotaLoaded) {
            double used = state.quotaAllowance - state.quotaRemaining;
            double percent = state.quotaAllowance > 0 ? used * 100.0 / state.quotaAllowance : 0;
            char line[128];
            snprintf(line, sizeof(line), "%s : %.1f %%", uiText(state.config, "usage_quota"), percent);
            drawText(renderer, font, line, Theme::modalPadX + 50, baseY + 10, Theme::textPrimary);
            snprintf(line, sizeof(line), "%s : %.2f / %.2f USD",
                     uiText(state.config, "remaining"),
                     state.quotaRemaining / 100000000.0,
                     state.quotaAllowance / 100000000.0);
            drawText(renderer, font, line, Theme::modalPadX + 50, baseY + 60, Theme::success);
            // Barre de progression arrondie
            int barX = Theme::modalPadX + 50;
            int barW = Theme::modalW - 100;
            fillRoundedRect(renderer, barX, baseY + 110, barW, 18, 9, Theme::bgElevated);
            int filledW = (int)(barW * std::min(1.0, used / state.quotaAllowance));
            if (filledW > 0)
                fillRoundedRect(renderer, barX, baseY + 110, filledW, 18, 9, Theme::accentPrimary);
        } else {
            drawText(renderer, font, state.quotaError, Theme::modalPadX + 50, baseY + 30, Theme::error);
        }
        drawText(renderer, small, uiText(state.config, "usage_info"),
                 Theme::modalPadX + 50, Theme::modalPadY + Theme::modalH - 130, Theme::textMuted);
        drawText(renderer, small, uiText(state.config, "refresh"),
                 Theme::modalPadX + 50, Theme::modalPadY + Theme::modalH - 90, Theme::accentGlow);
        drawText(renderer, small, uiText(state.config, "back"),
                 Theme::modalPadX + 50, Theme::modalPadY + Theme::modalH - 50, Theme::textMuted);

    } else if (state.screen == Screen::Conversations) {
        modal(uiText(state.config, "saved_conversations"));
        int baseY = Theme::modalPadY + 80;
        if (state.conversations.empty())
            drawText(renderer, font, uiText(state.config, "none_saved"),
                     Theme::modalPadX + 50, baseY + 30, Theme::textMuted);
        int first = std::max(0, state.conversationSelection - 7);
        for (int i = first; i < (int)state.conversations.size() && i < first + 8; ++i) {
            state.menuSelection = state.conversationSelection;
            const Conversation& c = state.conversations[i];
            row(c.title + "   " + c.updated, i, baseY + (i - first) * Theme::menuItemH);
        }
        drawText(renderer, small, uiText(state.config, "conv_actions"),
                 Theme::modalPadX + 40, Theme::modalPadY + Theme::modalH - 40, Theme::textMuted);

    } else if (state.screen == Screen::ConversationActions) {
        modal(uiText(state.config, "manage_conversation"));
        if (state.conversationSelection < (int)state.conversations.size())
            drawText(renderer, small, state.conversations[state.conversationSelection].title,
                     Theme::modalPadX + 50, Theme::modalPadY + 80, Theme::accentGlow);
        int baseY = Theme::modalPadY + 130;
        row(uiText(state.config, "rename"), 0, baseY);
        row(uiText(state.config, "delete"), 1, baseY + Theme::menuItemH + 10);
        drawText(renderer, small, uiText(state.config, "confirm_actions"),
                 Theme::modalPadX + 40, Theme::modalPadY + Theme::modalH - 40, Theme::textMuted);

    } else if (state.screen == Screen::ConfirmDelete) {
        // Dialogue de confirmation de suppression
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        fillRect(renderer, 0, 0, width, 720, sdlColor(0, 0, 0, 200));
        int dlgW = 560, dlgH = 240;
        int dlgX = (width - dlgW) / 2, dlgY = (720 - dlgH) / 2;
        fillRoundedRect(renderer, dlgX, dlgY, dlgW, dlgH, Theme::borderR, Theme::bgCard);
        fillRect(renderer, dlgX, dlgY, dlgW, 4, Theme::error);
        drawText(renderer, font, uiText(state.config, "confirm_delete"),
                 dlgX + 30, dlgY + 40, Theme::textPrimary);
        if (state.conversationSelection < (int)state.conversations.size())
            drawText(renderer, small, state.conversations[state.conversationSelection].title,
                     dlgX + 30, dlgY + 80, Theme::accentGlow);
        drawText(renderer, font, uiText(state.config, "yes_delete"), dlgX + 30, dlgY + 140, Theme::error);
        drawText(renderer, font, uiText(state.config, "no_cancel"), dlgX + 30, dlgY + 185, Theme::textMuted);
    }

    SDL_RenderPresent(renderer);
}

// ============================================================================
//  BOUCLE PRINCIPALE
// ============================================================================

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
        state.status = std::string("A : ") + uiText(state.config, "write") + "  |  " + state.config.model;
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
    TTF_Font* small = TTF_OpenFontRW(rwSmall, 1, 17);
    TTF_Font* unicodeFont = R_SUCCEEDED(romfsRc) ? TTF_OpenFont("romfs:/unifont-17.0.05.otf", 22) : nullptr;
    TTF_Font* unicodeSmall = R_SUCCEEDED(romfsRc) ? TTF_OpenFont("romfs:/unifont-17.0.05.otf", 17) : nullptr;
    SDL_Texture* qrTexture = nullptr;
    if (R_SUCCEEDED(romfsRc)) {
        SDL_Surface* qrSurface = SDL_LoadBMP("romfs:/puter_dashboard_qr.bmp");
        if (qrSurface) {
            qrTexture = SDL_CreateTextureFromSurface(renderer, qrSurface);
            SDL_FreeSurface(qrSurface);
        } else {
            printf("[QR] SDL_LoadBMP: %s\n", SDL_GetError());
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
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_FINGERDOWN) {
                int tx = (int)(event.tfinger.x * 1280.0f);
                int ty = (int)(event.tfinger.y * 720.0f);
                state.touchActive = true; state.lastTouchY = event.tfinger.y;
                if (state.config.token.empty()) {
                    if (tx > 500 && ty >= 380 && ty < 445) down |= HidNpadButton_A;
                    else if (tx > 500 && ty >= 445 && ty < 500) down |= HidNpadButton_Y;
                    else if (tx > 500 && ty >= 500 && ty < 550) down |= HidNpadButton_Plus;
                } else if (state.screen != Screen::Chat && state.screen != Screen::ConfirmDelete
                           && tx > 900 && ty < 165) {
                    down |= HidNpadButton_B;
                } else if (state.screen == Screen::Chat && ty >= 720 - Theme::footerH) {
                    if (tx < 175) down |= HidNpadButton_A;
                    else if (tx < 380) down |= HidNpadButton_X;
                    else if (tx < 680) down |= HidNpadButton_Minus;
                    else if (tx > 990) down |= HidNpadButton_Plus;
                } else if (state.screen == Screen::Chat && ty > 70 && ty < 620 && state.messages.empty()) {
                    down |= HidNpadButton_A;
                } else if (state.screen == Screen::Options && ty >= 155 && ty <= 500) {
                    state.menuSelection = std::min(5, std::max(0, (ty - 155) / 55));
                    state.touchFlashIndex = state.menuSelection;
                    state.touchFlashUntil = SDL_GetTicks() + 200;
                    down |= HidNpadButton_A;
                } else if (state.screen == Screen::Models && ty >= 150 && ty <= 525) {
                    state.modelSelection = std::min(MODEL_COUNT - 1, std::max(0, (ty - 150) / 48));
                    state.menuSelection = state.modelSelection;
                    state.touchFlashIndex = state.modelSelection;
                    state.touchFlashUntil = SDL_GetTicks() + 200;
                    down |= HidNpadButton_A;
                } else if (state.screen == Screen::Languages && ty >= 150 && ty <= 535) {
                    int first = std::max(0, state.languageSelection - 7);
                    state.languageSelection = std::min(LANGUAGE_COUNT - 1,
                        first + std::max(0, (ty - 150) / 48));
                    state.menuSelection = state.languageSelection;
                    state.touchFlashIndex = state.languageSelection;
                    state.touchFlashUntil = SDL_GetTicks() + 200;
                    down |= HidNpadButton_A;
                } else if (state.screen == Screen::Usage && ty >= 380 && ty <= 455) {
                    down |= HidNpadButton_A;
                } else if (state.screen == Screen::Conversations && ty >= 560) {
                    if (tx < 430) down |= HidNpadButton_B;
                    else if (tx < 760) down |= HidNpadButton_X;
                    else down |= HidNpadButton_Plus;
                } else if (state.screen == Screen::Conversations && ty >= 150 && ty <= 555) {
                    int first = std::max(0, state.conversationSelection - 7);
                    state.conversationSelection = std::min((int)state.conversations.size() - 1,
                        first + std::max(0, (ty - 150) / 48));
                    if (state.conversationSelection >= 0) down |= HidNpadButton_A;
                } else if (state.screen == Screen::ConversationActions && ty >= 210 && ty <= 335) {
                    state.menuSelection = ty < 275 ? 0 : 1; down |= HidNpadButton_A;
                } else if (state.screen == Screen::ConfirmDelete) {
                    int dlgY = (720 - 240) / 2;
                    if (ty >= dlgY + 130 && ty < dlgY + 175) down |= HidNpadButton_A;
                    else if (ty >= dlgY + 175 && ty < dlgY + 220) down |= HidNpadButton_B;
                }
            } else if (event.type == SDL_FINGERMOTION && state.touchActive && state.screen == Screen::Chat) {
                float delta = event.tfinger.y - state.lastTouchY;
                state.scrollOffset -= (int)(delta * 900.0f);
                state.lastTouchY = event.tfinger.y;
            } else if (event.type == SDL_FINGERUP) state.touchActive = false;
        }
        const u64 upMask = HidNpadButton_Up | HidNpadButton_StickLUp | HidNpadButton_StickRUp;
        const u64 downMask = HidNpadButton_Down | HidNpadButton_StickLDown | HidNpadButton_StickRDown;
        if (!(held & (upMask | downMask))) state.repeatDirection = 0;
        bool navUp = repeatNavigation(state, down, held, upMask, -1);
        bool navDown = repeatNavigation(state, down, held, downMask, 1);

        // ─── GESTION DES ÉCRANS ───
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
        } else if (state.screen == Screen::Chat) {
            if (down & HidNpadButton_Plus) { state.screen = Screen::Options; state.menuSelection = 0; }
            if (down & HidNpadButton_Minus) {
                storeCurrentConversation(state);
                state.screen = Screen::Conversations; state.conversationSelection = 0;
                state.menuSelection = 0;
            }
            if ((down & HidNpadButton_X) && !state.busy.load()) {
                beginConversation(state);
                state.status = uiText(state.config, "new_conv_status");
            }
            if ((down & HidNpadButton_A) && !state.busy.load()) {
                std::string input;
                if (openKeyboard(input)) {
                    if (state.messages.empty()) {
                        state.conversationTitle = input.substr(0, std::min((size_t)36, input.size()));
                    }
                    state.messages.push_back({"user", input, nowText()});
                    state.estimatedTokens += (unsigned long)(input.size() / 4 + 1);
                    storeCurrentConversation(state);
                    state.scrollOffset = 1000000;
                    startRequest(state);
                }
            }
            if (held & (HidNpadButton_Up | HidNpadButton_StickLUp)) state.scrollOffset -= 12;
            if (held & (HidNpadButton_Down | HidNpadButton_StickLDown)) state.scrollOffset += 12;

        } else if (state.screen == Screen::Options) {
            if (navUp) state.menuSelection = std::max(0, state.menuSelection - 1);
            if (navDown) state.menuSelection = std::min(5, state.menuSelection + 1);
            if (down & HidNpadButton_B) state.screen = Screen::Chat;
            if (down & HidNpadButton_A) {
                if (state.menuSelection == 0) {
                    state.screen = Screen::Models;
                    state.modelSelection = 0;
                    for (int i = 0; i < MODEL_COUNT; ++i) if (state.config.model == MODELS[i]) state.modelSelection = i;
                    state.menuSelection = state.modelSelection;
                } else if (state.menuSelection == 1) {
                    state.screen = Screen::Languages;
                    state.languageSelection = 0;
                    for (int i = 0; i < LANGUAGE_COUNT; ++i)
                        if (state.config.language == LANGUAGES[i].code) state.languageSelection = i;
                    state.menuSelection = state.languageSelection;
                } else if (state.menuSelection == 2) {
                    state.status = uiText(state.config, "loading_quota");
                    startQuotaFetch(state);  // FIX: async au lieu de bloquant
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
            if (navUp) state.modelSelection = std::max(0, state.modelSelection - 1);
            if (navDown) state.modelSelection = std::min(MODEL_COUNT - 1, state.modelSelection + 1);
            state.menuSelection = state.modelSelection;
            if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 0; }
            if (down & HidNpadButton_A) {
                state.config.model = MODELS[state.modelSelection]; saveConfig(state.config);
                state.status = uiText(state.config, "model_selected") + state.config.model;
                state.screen = Screen::Chat;
            }
        } else if (state.screen == Screen::Languages) {
            if (navUp)
                state.languageSelection = std::max(0, state.languageSelection - 1);
            if (navDown)
                state.languageSelection = std::min(LANGUAGE_COUNT - 1, state.languageSelection + 1);
            state.menuSelection = state.languageSelection;
            if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 1; }
            if (down & HidNpadButton_A) {
                state.config.language = LANGUAGES[state.languageSelection].code;
                saveConfig(state.config);
                state.status = uiText(state.config, "lang_selected")
                    + std::string(LANGUAGES[state.languageSelection].name);
                state.screen = Screen::Chat;
            }
        } else if (state.screen == Screen::Usage) {
            if (down & HidNpadButton_A) startQuotaFetch(state);  // FIX: async
            if (down & HidNpadButton_B) { state.screen = Screen::Options; state.menuSelection = 2; }
        } else if (state.screen == Screen::Conversations) {
            int last = std::max(0, (int)state.conversations.size() - 1);
            if (navUp) state.conversationSelection = std::max(0, state.conversationSelection - 1);
            if (navDown) state.conversationSelection = std::min(last, state.conversationSelection + 1);
            if (down & HidNpadButton_B) state.screen = Screen::Chat;
            if (down & HidNpadButton_X) { beginConversation(state); state.screen = Screen::Chat; }
            if ((down & HidNpadButton_A) && !state.conversations.empty()) {
                loadConversation(state, state.conversationSelection); state.screen = Screen::Chat;
            }
            if ((down & HidNpadButton_Plus) && !state.conversations.empty()) {
                state.screen = Screen::ConversationActions; state.menuSelection = 0;
            }
        } else if (state.screen == Screen::ConversationActions) {
            if (navUp) state.menuSelection = 0;
            if (navDown) state.menuSelection = 1;
            if (down & HidNpadButton_B) { state.screen = Screen::Conversations; state.menuSelection = state.conversationSelection; }
            if ((down & HidNpadButton_A) && state.conversationSelection < (int)state.conversations.size()) {
                if (state.menuSelection == 0) {
                    // Renommer
                    Conversation& selected = state.conversations[state.conversationSelection];
                    std::string name;
                    if (openKeyboard(name) && !name.empty()) {
                        selected.title = name.substr(0, std::min((size_t)48, name.size()));
                        if (selected.id == state.conversationId) state.conversationTitle = selected.title;
                        saveConversations(state.conversations);
                    }
                    state.screen = Screen::Conversations;
                } else {
                    // FIX: Confirmation avant suppression
                    state.screen = Screen::ConfirmDelete;
                }
            }
        } else if (state.screen == Screen::ConfirmDelete) {
            if (down & HidNpadButton_B) {
                // Annuler
                state.screen = Screen::ConversationActions;
                state.menuSelection = 1;
            }
            if (down & HidNpadButton_A) {
                // Confirmer la suppression
                if (state.conversationSelection < (int)state.conversations.size()) {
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
                state.screen = Screen::Conversations;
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

        // Résultat quota async
        {
            std::lock_guard<std::mutex> lock(state.quotaMutex);
            if (state.quotaResultReady) {
                state.quotaResultReady = false;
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
