# 🤖 ChatbotNX

**Assistant IA sur Nintendo Switch** — Un chatbot homebrew qui utilise [Puter.js](https://puter.com) pour accéder à l'intelligence artificielle, directement depuis votre Switch.

---

## 📋 Comment ça marche

```
┌──────────────────┐     ┌──────────────────┐     ┌──────────────────┐
│   Switch (.nro)  │────▶│   WebApplet      │────▶│   Puter Cloud    │
│   Serveur HTTP   │◀────│   (Navigateur)   │◀────│   (IA gratuite)  │
│   local          │     │   + chat.html    │     │                  │
└──────────────────┘     └──────────────────┘     └──────────────────┘
```

1. L'app `.nro` démarre un **serveur HTTP local** sur la Switch (port 8080)
2. Quand vous appuyez sur **A**, le **navigateur système** (WebApplet) s'ouvre
3. Le navigateur charge la page de chat servie par le serveur local
4. La page utilise **Puter.js** (chargé depuis internet) pour appeler l'IA
5. Vous discutez directement dans le navigateur — le clavier virtuel apparaît en tapant sur le champ de texte

---

## 🎮 Utilisation sur Switch

### Prérequis
- Nintendo Switch avec **Custom Firmware** (Atmosphère)
- Connexion **WiFi** active
- Un **compte Puter** gratuit (créé automatiquement au premier lancement)

### Lancement via NetLoader (nxlink)

Plutôt que de copier le fichier manuellement sur la carte SD, il est recommandé d'utiliser **NetLoader** (via l'application Homebrew Menu sur votre Switch) et **nxlink** sur votre PC pour envoyer et exécuter le `.nro` directement sur le réseau.

1. Lancez le **Homebrew Menu** sur votre Switch.
2. Appuyez sur **Y** (ou le bouton correspondant) pour démarrer le **NetLoader**. L'adresse IP de votre Switch s'affiche à l'écran.
3. Envoyez le fichier depuis votre PC avec la commande suivante :
   
   **Depuis MSYS2 / bash** :
   ```bash
   nxlink chatbotNX.nro -a <IP_DE_LA_SWITCH>
   ```

   **Depuis PowerShell** :
   ```powershell
   & C:\devkitpro\tools\bin\nxlink.exe chatbotNX.nro -s
   ```

> 💡 Le code utilise `nxlinkStdio()` pour rediriger la console de débugging (`printf`) directement sur votre PC dans le terminal où vous avez lancé `nxlink`.

### Contrôles
| Bouton | Action |
|--------|--------|
| **A** | Ouvrir le chatbot (lance le navigateur) |
| **+** | Quitter l'application |
| **B** | Fermer le navigateur (retour au menu) |

### Conseils
- En **mode portable**, tapez sur le champ de texte pour faire apparaître le clavier
- L'historique est **sauvegardé** entre les ouvertures du navigateur (tant que l'app tourne)
- Si vous avez une erreur d'authentification, connectez-vous à votre compte Puter dans le navigateur

---

## 🔧 Compilation

### Prérequis
- [devkitPro](https://devkitpro.org/wiki/Getting_Started) installé avec le package **switch-dev**
- La variable `DEVKITPRO` doit être définie (ex: `C:/devkitpro`)

### Compiler

**Depuis MSYS2** (recommandé — installé avec devkitPro) :
```bash
make clean && make
```

**Depuis PowerShell** (Windows) :
```powershell
make clean; make
```

> ⚠️ **PowerShell** n'accepte pas `&&`. Utilisez `;` à la place, ou ouvrez le terminal **MSYS2** fourni avec devkitPro (menu Démarrer → devkitPro → MSYS2).

### Résultat
Le fichier `chatbotNX.nro` est créé à la racine du projet. C'est le fichier à copier sur la carte SD.

---

## 📁 Structure du projet

```
chatbotNX/
├── Makefile              # Configuration de compilation (devkitPro/libnx)
├── source/
│   └── main.cpp          # App native : serveur HTTP + lancement WebApplet
├── romfs/
│   └── chat.html         # Interface de chat (embarquée dans le .nro)
└── plan_chatbot_nro_puter.txt  # Notes d'architecture (référence)
```

---

## 🛠️ Détails techniques

### Serveur HTTP (main.cpp)
- Serveur HTTP minimal en C++ pur, optimisé pour libnx
- Utilise `select()` pour un shutdown propre (pas de thread zombie)
- Gestion des lectures TCP partielles (boucle recv avec Content-Length)
- Thread-safe : `std::mutex` sur toutes les données partagées
- Routes : `GET /` (page HTML), `POST /save` (sauvegarder l'historique), `GET /history` (restaurer l'historique)

### Interface chat (chat.html)
- UI dark/gaming conçue pour l'écran 1280×720 de la Switch
- CSS avec préfixes `-webkit-` pour le moteur WebKit (NetFront NX) de la Switch
- Conversation multi-tours avec mémoire de contexte
- Timeout de 90 secondes sur les réponses IA
- Pas de dépendance externe sauf Puter.js (chargé depuis CDN)

### WebApplet
- Utilise le **captive portal** (`webWifiCreate`) plutôt que le navigateur standard
- Contourne le test de connectivité Nintendo (compatible 90DNS/Exosphere)
- L'URL locale de la Switch est passée comme `conntest_url` pour éviter la fermeture automatique

---

## ⚠️ Limitations connues

- Le moteur JavaScript du navigateur Switch est **ancien** (WebKit/NetFront NX) — certaines fonctionnalités JS modernes peuvent ne pas fonctionner
- **Puter.js** nécessite une connexion internet et un compte utilisateur
- L'historique de chat est perdu quand l'app `.nro` se ferme (sauvegarde en mémoire uniquement)
- Le clavier virtuel fonctionne mieux en **mode portable** qu'en mode dock

---

## 📄 Licence

Projet personnel / homebrew. Puter.js est utilisé sous sa propre licence ([puter.com](https://puter.com)).
