#pragma once
#include <string>
#include "types.h"

// Récupère l'adresse IP locale de la Switch sur le réseau Wi-Fi local.
std::string getLocalIP();

// Démarre le serveur HTTP local d'appairage en arrière-plan sur le port 8080.
void startPairingServer(AppState& state);

// Arrête proprement le serveur HTTP local et rejoint le thread.
void stopPairingServer();

// Indique si le serveur d'appairage est actif.
bool isPairingServerRunning();

enum class PairingServerStatus {
    Waiting,
    Connected,
    Received,
    ErrorInvalid
};

// Récupère le statut actuel du serveur d'appairage.
PairingServerStatus getPairingServerStatus();

// Vérifie si un jeton Puter a été reçu. Si oui, retourne true et remplit outToken.
bool checkNewToken(std::string& outToken);
