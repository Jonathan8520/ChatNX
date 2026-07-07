# 🤖 ChatbotNX

**Assistant IA sur Nintendo Switch** — Un chatbot homebrew natif (SDL2 + libcurl) qui utilise l'API [Puter](https://puter.com) pour accéder à l'intelligence artificielle, directement depuis votre Switch.

---

## 📋 Comment ça marche

```
┌──────────────────┐     ┌──────────────────┐
│   Switch (.nro)  │────▶│   Puter Cloud    │
│   UI SDL2        │◀────│   (IA gratuite)  │
│   libcurl HTTPS  │     │   OpenAI-compat. │
└──────────────────┘     └──────────────────┘
```

L'app `.nro` fonctionne entièrement en natif :
1. **UI SDL2** avec rendering GPU pour afficher le chat
2. **libcurl** pour appeler l'API Puter en HTTPS directement
3. **Clavier système** (swkbd) pour la saisie de texte
4. **Conversations sauvegardées** sur la carte SD entre les sessions

---

## 🎮 Utilisation sur Switch

### Prérequis
- Nintendo Switch avec **Custom Firmware** (Atmosphère)
- Connexion **WiFi** active
- Un **compte Puter** gratuit + API Token ([puter.com/dashboard](https://puter.com/dashboard))

### Installation

Copiez `chatbotNX.nro` dans le dossier `/switch/` de votre carte SD, ou utilisez **NetLoader** :

```bash
# Depuis MSYS2 / bash
nxlink chatbotNX.nro -a <IP_DE_LA_SWITCH>

# Depuis PowerShell
& C:\devkitpro\tools\bin\nxlink.exe chatbotNX.nro -s
```

### Contrôles

| Bouton | Action |
|--------|--------|
| **A** | Écrire un message / Confirmer |
| **X** | Nouvelle conversation |
| **-** | Liste des conversations |
| **+** | Options |
| **B** | Retour |
| **↑/↓** | Défiler / Naviguer |
| **Y** | Saisir le token (écran config) |

> 💡 En **mode portable**, le tactile est supporté : tapez sur les boutons, scrollez le chat avec le doigt.

---

## 🔧 Compilation

### Prérequis
- [devkitPro](https://devkitpro.org/wiki/Getting_Started) avec le package **switch-dev**
- Packages portlibs : `switch-sdl2`, `switch-sdl2_ttf`, `switch-curl`

### Compiler

```bash
# Depuis MSYS2 (recommandé)
make clean && make

# Depuis PowerShell
make clean; make
```

Le fichier `chatbotNX.nro` est créé à la racine du projet.

---

## 📁 Structure du projet

```
chatbotNX/
├── .gitignore            # Exclut binaires et secrets
├── Makefile              # Configuration de compilation (devkitPro/libnx)
├── config.example.json   # Template de configuration (sans token)
├── source/
│   └── main.cpp          # Application complète (UI + API + persistance)
├── romfs/
│   ├── unifont-17.0.05.otf   # Police Unicode (CJK, arabe, etc.)
│   ├── puter_dashboard_qr.bmp # QR code vers Puter
│   └── UNIFONT-LICENSE.txt
└── README.md
```

### Configuration

Au premier lancement, l'app crée `sdmc:/config/chatbotNX/config.json` :

```json
{
  "puter_token": "VOTRE_TOKEN_ICI",
  "model": "gpt-5.4-nano",
  "language": "fr"
}
```

> ⚠️ **Ne commitez jamais votre token !** Le fichier `config.json` est dans le `.gitignore`.

---

## 🛠️ Détails techniques

### Architecture
- **UI SDL2** : Rendu GPU natif avec rectangles arrondis, scrollbar, animations tactiles
- **libcurl** : Appels HTTPS directs à l'API Puter (pas de WebApplet)
- **Thread-safe** : Requêtes API et chargement de quota dans des threads dédiés avec mutex
- **Persistance** : Format `.cnx` personnalisé pour les conversations (sauvegarde sur carte SD)

### Fonctionnalités
- 7 modèles IA (GPT, Claude, Gemini, DeepSeek)
- 28 langues supportées (UI traduite en 8 langues, réponses IA en 28)
- Analyse de screenshots (album Nintendo → envoi en base64)
- Gestion des conversations (créer, renommer, supprimer avec confirmation)
- Suivi du quota Puter en temps réel

### Sécurité
- Le token n'est jamais affiché dans les logs
- `saveConfig` utilise l'échappement JSON pour prévenir les injections
- Le token est saisi via le clavier mot de passe de la Switch

---

## ⚠️ Limitations connues

- Le quota Puter est partagé entre tous les modèles
- L'historique de chat est conservé tant que l'app tourne et sauvegardé sur la carte SD
- Le clavier virtuel fonctionne mieux en **mode portable** qu'en mode dock
- Certains caractères Unicode (emoji 4 octets) sont filtrés pour compatibilité

---

## 📄 Licence

Projet personnel / homebrew. Puter est utilisé sous sa propre licence ([puter.com](https://puter.com)).
La police Unifont est sous licence GPL avec exception d'intégration (voir `romfs/UNIFONT-LICENSE.txt`).
