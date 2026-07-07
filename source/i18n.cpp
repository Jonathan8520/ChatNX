#include "i18n.h"

#include <cstring>

// The UI is translated into 8 languages. `uiChoice` maps the argument order;
// any language not listed (among the 28 offered for AI responses) falls back
// cleanly to English.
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

const char* uiText(const Config& cfg, const char* key) {
    if (!strcmp(key, "ready"))    return uiChoice(cfg,"READY","PRÊT","LISTO","BEREIT","PRONTO","PRONTO","HAZIR","GEREED");
    if (!strcmp(key, "thinking")) return uiChoice(cfg,"THINKING...","RÉFLEXION...","PENSANDO...","DENKT NACH...","RIFLESSIONE...","A PENSAR...","DÜŞÜNÜYOR...","DENKT NA...");
    if (!strcmp(key, "welcome"))  return uiChoice(cfg,"Welcome to ChatbotNX","Bienvenue sur ChatbotNX","Bienvenido a ChatbotNX","Willkommen bei ChatbotNX","Benvenuto su ChatbotNX","Bem-vindo ao ChatbotNX","ChatbotNX'e hoş geldiniz","Welkom bij ChatbotNX");
    if (!strcmp(key, "start"))    return uiChoice(cfg,"Press A to write a message.","Appuyez sur A pour écrire un message.","Pulsa A para escribir un mensaje.","Drücke A, um eine Nachricht zu schreiben.","Premi A per scrivere un messaggio.","Prima A para escrever uma mensagem.","Mesaj yazmak için A'ya basın.","Druk op A om een bericht te schrijven.");
    if (!strcmp(key, "write"))    return uiChoice(cfg,"A  Write","A  Écrire","A  Escribir","A  Schreiben","A  Scrivi","A  Escrever","A  Yaz","A  Schrijven");
    if (!strcmp(key, "new"))      return uiChoice(cfg,"X  New","X  Nouveau","X  Nuevo","X  Neu","X  Nuovo","X  Novo","X  Yeni","X  Nieuw");
    if (!strcmp(key, "conversations")) return uiChoice(cfg,"Conversations","Conversations","Conversaciones","Gespräche","Conversazioni","Conversas","Sohbetler","Gesprekken");
    if (!strcmp(key, "options"))  return uiChoice(cfg,"Options","Options","Opciones","Optionen","Opzioni","Opções","Seçenekler","Opties");
    if (!strcmp(key, "back"))     return uiChoice(cfg,"B  Back","B  Retour","B  Volver","B  Zurück","B  Indietro","B  Voltar","B  Geri","B  Terug");
    if (!strcmp(key, "list"))     return uiChoice(cfg,"-  List","-  Liste","-  Lista","-  Liste","-  Elenco","-  Lista","-  Liste","-  Lijst");
    if (!strcmp(key, "model"))    return uiChoice(cfg,"AI model","Modèle IA","Modelo de IA","KI-Modell","Modello IA","Modelo de IA","Yapay zekâ modeli","AI-model");
    if (!strcmp(key, "language")) return uiChoice(cfg,"Language","Langue","Idioma","Sprache","Lingua","Idioma","Dil","Taal");
    if (!strcmp(key, "usage"))    return uiChoice(cfg,"Usage and quota","Usage et quota","Uso y cuota","Nutzung und Kontingent","Utilizzo e quota","Uso e cota","Kullanım ve kota","Gebruik en quotum");
    if (!strcmp(key, "token"))    return uiChoice(cfg,"Change Puter token","Modifier le jeton Puter","Cambiar token de Puter","Puter-Token ändern","Cambia token Puter","Alterar token Puter","Puter jetonunu değiştir","Puter-token wijzigen");
    if (!strcmp(key, "analyze"))  return uiChoice(cfg,"Analyze latest screenshot","Analyser la dernière capture","Analizar última captura","Letzten Screenshot analysieren","Analizza ultima schermata","Analisar última captura","Son ekran görüntüsünü analiz et","Laatste screenshot analyseren");
    if (!strcmp(key, "quit"))     return uiChoice(cfg,"Quit ChatbotNX","Quitter ChatbotNX","Salir de ChatbotNX","ChatbotNX beenden","Esci da ChatbotNX","Sair do ChatbotNX","ChatbotNX'ten çık","ChatbotNX afsluiten");
    if (!strcmp(key, "choose_model")) return uiChoice(cfg,"Choose AI model","Choisir le modèle IA","Elegir modelo de IA","KI-Modell wählen","Scegli il modello IA","Escolher modelo de IA","Yapay zekâ modelini seçin","AI-model kiezen");
    if (!strcmp(key, "model_note")) return uiChoice(cfg,"Cost and capabilities vary by model.","Le coût et les capacités varient selon le modèle.","El coste y las capacidades varían según el modelo.","Kosten und Fähigkeiten variieren je nach Modell.","Costi e capacità variano in base al modello.","O custo e as capacidades variam conforme o modelo.","Maliyet ve yetenekler modele göre değişir.","Kosten en mogelijkheden variëren per model.");
    if (!strcmp(key, "response_language")) return uiChoice(cfg,"Response language","Langue des réponses","Idioma de respuesta","Antwortsprache","Lingua di risposta","Idioma de resposta","Yanıt dili","Antwoordtaal");
    if (!strcmp(key, "languages_available")) return uiChoice(cfg,"28 languages available","28 langues disponibles","28 idiomas disponibles","28 Sprachen verfügbar","28 lingue disponibili","28 idiomas disponíveis","28 dil mevcut","28 talen beschikbaar");
    if (!strcmp(key, "usage_title")) return uiChoice(cfg,"ChatbotNX usage","Usage ChatbotNX","Uso de ChatbotNX","ChatbotNX-Nutzung","Utilizzo ChatbotNX","Uso do ChatbotNX","ChatbotNX kullanımı","ChatbotNX-gebruik");
    if (!strcmp(key, "refresh"))  return uiChoice(cfg,"A  Refresh","A  Actualiser","A  Actualizar","A  Aktualisieren","A  Aggiorna","A  Atualizar","A  Yenile","A  Vernieuwen");
    if (!strcmp(key, "usage_quota")) return uiChoice(cfg,"Quota used","Quota utilisé","Cuota utilizada","Kontingent genutzt","Quota utilizzata","Cota utilizada","Kota kullanıldı","Quotum gebruikt");
    if (!strcmp(key, "remaining")) return uiChoice(cfg,"Remaining","Restant","Restante","Verbleibend","Rimanente","Restante","Kalan","Resterend");
    if (!strcmp(key, "usage_info")) return uiChoice(cfg,"Monthly data provided by Puter in real time.","Données mensuelles fournies par Puter en temps réel.","Datos mensuales proporcionados por Puter en tiempo real.","Monatliche Daten von Puter in Echtzeit.","Dati mensili forniti da Puter in tempo reale.","Dados mensais fornecidos pelo Puter em tempo real.","Puter tarafından gerçek zamanlı aylık veriler.","Maandelijkse gegevens van Puter in realtime.");
    if (!strcmp(key, "none_saved")) return uiChoice(cfg,"No saved conversations","Aucune conversation sauvegardée","Sin conversaciones guardadas","Keine gespeicherten Gespräche","Nessuna conversazione salvata","Nenhuma conversa salva","Kayıtlı sohbet yok","Geen opgeslagen gesprekken");
    if (!strcmp(key, "delete"))   return uiChoice(cfg,"Delete","Supprimer","Eliminar","Löschen","Elimina","Excluir","Sil","Verwijderen");
    if (!strcmp(key, "you"))      return uiChoice(cfg,"YOU","VOUS","TÚ","DU","TU","VOCÊ","SEN","JIJ");
    if (!strcmp(key, "error_label")) return uiChoice(cfg,"ERROR","ERREUR","ERROR","FEHLER","ERRORE","ERRO","HATA","FOUT");
    if (!strcmp(key, "assistant_label")) return "CHATBOTNX";
    if (!strcmp(key, "new_conversation")) return uiChoice(cfg,"New conversation","Nouvelle conversation","Nueva conversación","Neues Gespräch","Nuova conversazione","Nova conversa","Yeni sohbet","Nieuw gesprek");
    if (!strcmp(key, "new_conv_status")) return uiChoice(cfg,"New conversation.","Nouvelle conversation.","Nueva conversación.","Neues Gespräch.","Nuova conversazione.","Nova conversa.","Yeni sohbet.","Nieuw gesprek.");
    if (!strcmp(key, "response_received")) return uiChoice(cfg,"Response received. A: continue","Réponse reçue. A: continuer","Respuesta recibida. A: continuar","Antwort erhalten. A: weiter","Risposta ricevuta. A: continua","Resposta recebida. A: continuar","Yanıt alındı. A: devam","Antwoord ontvangen. A: doorgaan");
    if (!strcmp(key, "request_failed")) return uiChoice(cfg,"Request failed.","La requête a échoué.","La solicitud ha fallado.","Anfrage fehlgeschlagen.","Richiesta fallita.","A solicitação falhou.","İstek başarısız.","Verzoek mislukt.");
    if (!strcmp(key, "ai_thinking")) return uiChoice(cfg,"Generating a response...","Génération de la réponse...","Generando respuesta...","Antwort wird erstellt...","Generazione risposta...","A gerar resposta...","Yanıt oluşturuluyor...","Antwoord genereren...");
    if (!strcmp(key, "loading_quota")) return uiChoice(cfg,"Loading Puter quota...","Chargement du quota Puter...","Cargando cuota de Puter...","Lade Puter-Kontingent...","Caricamento quota Puter...","A carregar cota Puter...","Puter kotası yükleniyor...","Puter-quotum laden...");
    if (!strcmp(key, "model_selected")) return uiChoice(cfg,"Model selected: ","Modèle sélectionné : ","Modelo seleccionado: ","Modell ausgewählt: ","Modello selezionato: ","Modelo selecionado: ","Model seçildi: ","Model geselecteerd: ");
    if (!strcmp(key, "lang_selected")) return uiChoice(cfg,"Language selected: ","Langue sélectionnée : ","Idioma seleccionado: ","Sprache ausgewählt: ","Lingua selezionata: ","Idioma selecionado: ","Dil seçildi: ","Taal geselecteerd: ");
    if (!strcmp(key, "no_capture")) return uiChoice(cfg,"No screenshot found in Nintendo/Album.","Aucune capture trouvée dans Nintendo/Album.","Ninguna captura encontrada en Nintendo/Album.","Kein Screenshot in Nintendo/Album gefunden.","Nessuno screenshot trovato in Nintendo/Album.","Nenhuma captura encontrada em Nintendo/Album.","Nintendo/Album'da ekran görüntüsü bulunamadı.","Geen screenshot gevonden in Nintendo/Album.");
    if (!strcmp(key, "capture_title")) return uiChoice(cfg,"Screenshot analysis","Analyse d'une capture","Análisis de captura","Screenshot-Analyse","Analisi screenshot","Análise de captura","Ekran görüntüsü analizi","Screenshot-analyse");
    if (!strcmp(key, "confirm_delete")) return uiChoice(cfg,"Really delete this conversation?","Supprimer cette conversation ?","¿Eliminar esta conversación?","Dieses Gespräch wirklich löschen?","Eliminare questa conversazione?","Excluir esta conversa?","Bu sohbeti silmek istediğinize emin misiniz?","Dit gesprek echt verwijderen?");
    if (!strcmp(key, "yes_delete")) return uiChoice(cfg,"A  Yes, delete","A  Oui, supprimer","A  Sí, eliminar","A  Ja, löschen","A  Sì, elimina","A  Sim, excluir","A  Evet, sil","A  Ja, verwijderen");
    if (!strcmp(key, "no_cancel")) return uiChoice(cfg,"B  Cancel","B  Annuler","B  Cancelar","B  Abbrechen","B  Annulla","B  Cancelar","B  İptal","B  Annuleren");
    if (!strcmp(key, "config_required")) return uiChoice(cfg,"Puter configuration required","Configuration Puter requise","Configuración de Puter necesaria","Puter-Konfiguration erforderlich","Configurazione Puter necessaria","Configuração do Puter necessária","Puter yapılandırması gerekli","Puter-configuratie vereist");
    if (!strcmp(key, "scan_qr"))  return uiChoice(cfg,"Scan this QR code with your phone","Scannez ce QR code avec votre téléphone","Escanea este código QR con tu teléfono","Scanne diesen QR-Code mit deinem Handy","Scansiona questo codice QR col telefono","Digitalize este QR code com o telemóvel","Bu QR kodunu telefonunuzla tarayın","Scan deze QR-code met je telefoon");
    if (!strcmp(key, "step1"))    return uiChoice(cfg,"1. Open the Puter dashboard","1. Ouvrez le tableau de bord Puter","1. Abre el panel de Puter","1. Öffne das Puter-Dashboard","1. Apri la dashboard di Puter","1. Abra o painel do Puter","1. Puter panelini açın","1. Open het Puter-dashboard");
    if (!strcmp(key, "step2"))    return uiChoice(cfg,"2. Create an API token","2. Créez un jeton API","2. Crea un token de API","2. Erstelle einen API-Token","2. Crea un token API","2. Crie um token de API","2. Bir API jetonu oluşturun","2. Maak een API-token aan");
    if (!strcmp(key, "step3"))    return uiChoice(cfg,"3. Enter it below (Y)","3. Saisissez-le ci-dessous (Y)","3. Introdúcelo abajo (Y)","3. Gib ihn unten ein (Y)","3. Inseriscilo qui sotto (Y)","3. Introduza-o abaixo (Y)","3. Aşağıya girin (Y)","3. Voer het hieronder in (Y)");
    if (!strcmp(key, "reload_config")) return uiChoice(cfg,"A  Reload configuration","A  Recharger la configuration","A  Recargar configuración","A  Konfiguration neu laden","A  Ricarica configurazione","A  Recarregar configuração","A  Yapılandırmayı yeniden yükle","A  Configuratie herladen");
    if (!strcmp(key, "enter_token")) return uiChoice(cfg,"Y  Enter token","Y  Saisir le jeton","Y  Introducir token","Y  Token eingeben","Y  Inserisci token","Y  Inserir token","Y  Jetonu gir","Y  Token invoeren");
    if (!strcmp(key, "token_hidden")) return uiChoice(cfg,"The token stays hidden and never appears in logs.","Le jeton reste masqué et n'apparaît jamais dans les logs.","El token permanece oculto y nunca aparece en los registros.","Das Token bleibt verborgen und erscheint nie in den Logs.","Il token resta nascosto e non compare mai nei log.","O token fica oculto e nunca aparece nos logs.","Jeton gizli kalır ve günlüklerde asla görünmez.","Het token blijft verborgen en verschijnt nooit in de logs.");
    if (!strcmp(key, "token_missing")) return uiChoice(cfg,"Token missing: press Y to enter it.","Jeton manquant : appuyez sur Y pour le saisir.","Falta el token: pulsa Y para introducirlo.","Token fehlt: drücke Y zum Eingeben.","Token mancante: premi Y per inserirlo.","Token em falta: prima Y para inseri-lo.","Jeton eksik: girmek için Y'ye basın.","Token ontbreekt: druk op Y om het in te voeren.");
    if (!strcmp(key, "token_saved")) return uiChoice(cfg,"Puter token saved. A: start","Jeton Puter enregistré. A: commencer","Token de Puter guardado. A: iniciar","Puter-Token gespeichert. A: starten","Token Puter salvato. A: inizia","Token Puter salvo. A: iniciar","Puter jetonu kaydedildi. A: başla","Puter-token opgeslagen. A: starten");
    if (!strcmp(key, "config_reloaded")) return uiChoice(cfg,"Configuration reloaded.","Configuration rechargée.","Configuración recargada.","Konfiguration neu geladen.","Configurazione ricaricata.","Configuração recarregada.","Yapılandırma yeniden yüklendi.","Configuratie herladen.");
    if (!strcmp(key, "add_token_first")) return uiChoice(cfg,"Add your Puter token first (Y).","Ajoutez d'abord votre jeton Puter (Y).","Añade primero tu token Puter (Y).","Füge zuerst deinen Puter-Token hinzu (Y).","Aggiungi prima il tuo token Puter (Y).","Adicione primeiro o seu token Puter (Y).","Önce Puter jetonunuzu ekleyin (Y).","Voeg eerst je Puter-token toe (Y).");
    if (!strcmp(key, "save_error")) return uiChoice(cfg,"Unable to save config.json.","Impossible d'enregistrer config.json.","No se puede guardar config.json.","config.json konnte nicht gespeichert werden.","Impossibile salvare config.json.","Não foi possível salvar config.json.","config.json kaydedilemedi.","Kan config.json niet opslaan.");

    if (!strcmp(key, "selected_model_label")) return uiChoice(cfg,"MODEL","MODÈLE","MODELO","MODELL","MODELLO","MODELO","MODEL","MODEL");
    if (!strcmp(key, "active_label")) return uiChoice(cfg,"Active","Actif","Activo","Aktiv","Attivo","Ativo","Aktif","Actief");
    if (!strcmp(key, "validate")) return uiChoice(cfg,"A  Select","A  Choisir","A  Elegir","A  Wählen","A  Scegli","A  Escolher","A  Seç","A  Kiezen");
    if (!strcmp(key, "choose"))   return uiChoice(cfg,"A  Select","A  Choisir","A  Elegir","A  Wählen","A  Scegli","A  Escolher","A  Seç","A  Kiezen");
    if (!strcmp(key, "requests")) return uiChoice(cfg,"Requests sent","Requêtes envoyées","Solicitudes enviadas","Gesendete Anfragen","Richieste inviate","Pedidos enviados","Gönderilen istekler","Verzonden verzoeken");
    if (!strcmp(key, "tokens_est")) return uiChoice(cfg,"Estimated tokens sent","Tokens estimés envoyés","Tokens estimados enviados","Geschätzte gesendete Tokens","Token stimati inviati","Tokens estimados enviados","Gönderilen tahmini token","Geschatte verzonden tokens");

    // System keyboards
    if (!strcmp(key, "kbd_msg_header")) return uiChoice(cfg,"Message to ChatbotNX","Message pour ChatbotNX","Mensaje para ChatbotNX","Nachricht an ChatbotNX","Messaggio per ChatbotNX","Mensagem para ChatbotNX","ChatbotNX'e mesaj","Bericht aan ChatbotNX");
    if (!strcmp(key, "kbd_msg_guide")) return uiChoice(cfg,"Type your message, then confirm.","Écrivez votre message puis validez.","Escribe tu mensaje y confirma.","Nachricht eingeben und bestätigen.","Scrivi il messaggio e conferma.","Escreva a mensagem e confirme.","Mesajınızı yazın ve onaylayın.","Typ je bericht en bevestig.");
    if (!strcmp(key, "kbd_msg_ok")) return uiChoice(cfg,"Send","Envoyer","Enviar","Senden","Invia","Enviar","Gönder","Verzenden");
    if (!strcmp(key, "kbd_token_header")) return uiChoice(cfg,"Puter token","Jeton Puter","Token de Puter","Puter-Token","Token Puter","Token Puter","Puter jetonu","Puter-token");
    if (!strcmp(key, "kbd_token_guide")) return uiChoice(cfg,"Paste the token from your Puter dashboard.","Collez le jeton créé sur le tableau de bord Puter.","Pega el token creado en el panel de Puter.","Füge den Token aus dem Puter-Dashboard ein.","Incolla il token dalla dashboard Puter.","Cole o token do painel do Puter.","Puter panelinden jetonu yapıştırın.","Plak het token uit het Puter-dashboard.");
    if (!strcmp(key, "kbd_token_ok")) return uiChoice(cfg,"Save","Enregistrer","Guardar","Speichern","Salva","Guardar","Kaydet","Opslaan");

    return key;
}
