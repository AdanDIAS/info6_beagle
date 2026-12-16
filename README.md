# Test_Auto — Pipeline automatique R5F + C7x sur BeagleY-AI

## Présentation du projet

Le SoC **TI J722S** de la BeagleY-AI contient plusieurs processeurs :

```
┌─────────────────────────────────────────────────────┐
│                    TI J722S (SoC)                   │
│                                                     │
│  ┌─────────────┐  ┌──────────┐  ┌───────────────┐   │
│  │  Cortex-A53 │  │ Cortex   │  │   DSP C7x     │   │
│  │  (Linux)    │  │ R5F      │  │  (Calcul DSP) │   │
│  │  ARM 64-bit │  │ (MCU)    │  │               │   │
│  └─────────────┘  └──────────┘  └───────────────┘   │
│        │               │               │            │
│        └───────────────┼───────────────┘            │
│                        │                            │
│              ┌─────────────────┐                    │
│              │  DDR / Mémoire  │                    │
│              │    partagée     │                    │
│              └─────────────────┘                    │
└─────────────────────────────────────────────────────┘
```

Chaque processeur a un rôle :

| Processeur     | Rôle dans le projet                           | Langage               |
| -------------- | --------------------------------------------- | --------------------- |
| **Cortex-A53** | Exécute Linux + notre programme `Test_Auto`   | C (gcc aarch64)       |
| **Cortex-R5F** | Génère un signal sinusoïdal en temps réel     | C (gcc arm-none-eabi) |
| **DSP C7x**    | Applique un filtre FIR (traitement du signal) | C (TI cl7x)           |

## Comment les processeurs communiquent

Ils partagent une **zone de mémoire DDR** accessible par tous :

```
Adresses mémoire DDR
────────────────────────────────────────────

  0xA2F00000 ┌──────────────────────────┐
             │  Shared_Data_R5F         │
             │  ├── ctrl.cmd     (W)    │  ← Linux écrit les commandes
             │  ├── status.state (R)    │  ← Linux lit l'état
             │  ├── signal (amp,ω,φ)    │  ← Linux configure le signal
             │  └── buffer[1024] (R)    │  ← R5F écrit, Linux lit
             └──────────────────────────┘

  0xA3F00000 ┌──────────────────────────┐
             │  Shared_Data_C7X         │
             │  ├── ctrl.cmd     (W)    │  ← Linux écrit les commandes
             │  ├── status.state (R)    │  ← Linux lit l'état
             │  ├── fir.coef[8]  (W)    │  ← Linux écrit les coefficients
             │  ├── buffer_in[1024] (W) │  ← Linux écrit les données
             │  └── buffer_out[1024](R) │  ← C7x écrit le résultat filtré
             └──────────────────────────┘

  (W) = Linux écrit via mmap(/dev/mem)
  (R) = Linux lit via mmap(/dev/mem)
```

Le programme Linux accède à cette mémoire avec `mmap()` sur `/dev/mem` (nécessite root).

## Le pipeline automatique

### Vue d'ensemble

```
  ┌──────────┐         ┌──────────┐         ┌──────────┐
  │  R5F     │         │  Linux   │         │   C7x    │
  │          │         │Test_Auto │         │          │
  │ Génère   │  buffer │ Copie +  │buffer_in│ Filtre   │
  │ sin(ωt+φ)│────────→│ Orchestre│────────→│  FIR     │
  │          │         │          │         │          │
  │          │         │          │←────────│          │
  └──────────┘         └──────────┘buff_out └──────────┘
                            │
                            ▼
                     Affiche résultat
```

### Déroulement détaillé d'une itération

```
  Linux (Test_Auto)    Mém. partagée R5F     R5F     Mém. partagée C7x    C7x
                       (0xA2F00000)                   (0xA3F00000)
  ─────────────────    ─────────────────     ───     ─────────────────    ───
       │                       │              │               │              │
  1.   │─ signal(amp,ω,φ) ───-→│ signal[]     │               │              │
       │─ cmd=FILL_BUF ───────→│ ctrl.cmd     │               │              │
       │                       │←──── poll ───│               │              │
  2.   │                       │  R5F génère sin(ω·t+φ)       │              │
       │                       │   buffer[] ←─│               │              │
       │                       │              │               │              │
  3.   │─ poll state ──────────→              │               │              │
       │←─ state=FINISH ───────│              │               │              │
       │                       │              │               │              │
  4.   │─ lit buffer[] ────────→              │               │              │
       │─ écrit buffer_in ───────────────────────────────────→│ buffer_in[]  │
       │                       │              │               │              │
  5.   │─ cmd=READ_OK ────────→│ ctrl.cmd     │               │              │
       │                       │←──── poll ───│               │              │
       │                       │   R5F → WAIT_CMD             │              │
  5b.  │─ poll state ──────────→              │               │              │
       │←─ state=WAIT_CMD ─────│              │               │              │
       │                       │              │               │              │
  6.   │─ cmd=RUN_FIR ───────────────────────────────────────→│ ctrl.cmd     │
       │                       │              │               │←──── poll ───│
       │                       │              │    C7x applique FIR          │
       │                       │              │    buffer_out[] ←────────────│
       │                       │              │               │              │
  7.   │─ poll state ────────────────────────────────────────→│              │
       │←─ state=FINISH ──────────────────────────────────────│              │
       │                       │              │               │              │
  8.   │─ lit buffer_out ────────────────────────────────────→│              │
       │  affiche résultat     │              │               │              │
       │                       │              │               │              │
  9.   │─ cmd=READ_OK ───────────────────────────────────────→│ ctrl.cmd     │
       │                       │              │               │←──── poll ───│
       │                       │              │    C7x → WAIT_CMD            │
  9b.  │─ poll state ────────────────────────────────────────→│              │
       │←─ state=WAIT_CMD ────────────────────────────────────│              │
       │                       │              │               │              │
       ▼                       ▼              ▼               ▼              ▼
   (itération suivante...)
```

### Machine à états des coprocesseurs

```
  ┌───────┐  CMD_START   ┌──────────┐  CMD_FILL/RUN  ┌─────────┐
  │ READY │─────────────→│ WAIT_CMD │───────────────→│ WORKING │
  │ 0x01  │              │   0x02   │←───────────────│  0x10   │
  └───────┘              └──────────┘   CMD_READ_OK  └────┬────┘
                              │                           │
                              │                      (terminé)
                              │                           │
                              │                      ┌─────────┐
                              │                      │ FINISH  │
                              │                      │  0x20   │
                              │                      └─────────┘
                              │
                         CMD_STOP_APP
                              │
                         ┌──────────┐
                         │ STOPPED  │  ← FIRMWARE MORT !
                         │0xDEADDEAD│    (ne répond plus)
                         └──────────┘
```

## Compilation et déploiement

### Étape 1 : Compiler sur ton PC

```bash
# Depuis le dossier racine du projet
make -C Linux/Test_Auto clean && make -C Linux/Test_Auto all
```

Ça utilise le **cross-compilateur** `aarch64-linux-gnu-gcc` qui tourne sur ton PC (x86) mais produit un binaire ARM64 pour la BeagleY.

### Étape 2 : Transférer sur la BeagleY

```bash
scp Linux/Test_Auto/Test_Auto.exe debian@192.168.7.2:/home/debian/
```

Mot de passe : `geiiese`

### Étape 3 : Exécuter sur la BeagleY

```bash
ssh debian@192.168.7.2
sudo ./Test_Auto.exe
```

>  **Root obligatoire** : le programme accède à `/dev/mem` pour mapper la mémoire partagée.

>  **Firmwares chargés** : les firmwares R5F et C7x doivent être déjà chargés via remoteproc avant de lancer Test_Auto.

## Options de la ligne de commande

```bash
./Test_Auto.exe [options]
```

| Option     | Description                       | Défaut |
| ---------- | --------------------------------- | ------ |
| `-n N`     | Nombre d'itérations du pipeline   | 10     |
| `-a amp`   | Amplitude du signal R5F           | 1.0    |
| `-w omega` | Pulsation ω du signal R5F         | 0.3142 |
| `-p phi`   | Phase initiale φ                  | 0.0    |
| `-s N`     | Nombre d'échantillons affichés    | 16     |
| `-t ms`    | Timeout par étape (ms)            | 5000   |
| `-x`       | **Tuer les firmwares** en sortant | off    |
| `-h`       | Afficher l'aide                   | -      |

Exemples :

```bash
# 5 itérations, amplitude 2.0
sudo ./Test_Auto.exe -n 5 -a 2.0

# Afficher 32 échantillons par itération
sudo ./Test_Auto.exe -s 32

# Tuer les firmwares à la fin
sudo ./Test_Auto.exe -x
```

## Bug rencontré : 2ème lancement impossible

### Problemes

La 1ère exécution fonctionne. Au 2ème lancement :

```
C7x current state: 0xdeaddead
C7x firmware is STOPPED (0xDEADDEAD).
Pipeline start failed
```

### Cause

```
  1er lancement                    2ème lancement
  ─────────────                    ──────────────

  CMD_STOP_APP                     CMD_START
       │                                │
       ▼                                ▼
  ┌─────────┐                     ┌─────────┐
  │ C7x :   │                     │ C7x :   │
  │ run = 0 │  ← sort du main()   │  MORT   │  ← ne tourne plus !
  │ STOPPED │                     │ 0xDEAD  │    ne répond à rien
  └─────────┘                     └─────────┘
```

Quand le C7x reçoit `CMD_STOP_APP`, il fait `run = 0` et **quitte sa boucle main**. Le firmware est terminé. Il ne traitera plus jamais aucune commande.

Note : le R5F a un **bug** dans son firmware — le `case` du switch teste `STATE_R5F_STOPPED` (0xDEADDEAD) au lieu de `CMD_R5F_STOP_APP` (0xF0000000). La commande stop n'est donc jamais reconnue, et le R5F reste vivant par accident !

### Solution appliquée

1. **Par défaut, on ne tue plus les firmwares.** Les coprocesseurs restent en `WAIT_CMD`, prêts pour le lancement suivant.

2. **Détection intelligente au démarrage :**

```
  État détecté       →   Action
  ──────────────────────────────────────
  READY    (0x01)    →   Envoie CMD_START (1er démarrage)
  WAIT_CMD (0x02)    →   Réutilise directement (relancement)
  STOPPED  (0xDEAD)  →   Erreur + message remoteproc
  Autre              →   Tente CMD_START quand même
```

3. **Option `-x`** pour forcer l'arrêt si besoin (il faudra recharger les firmwares).

## Structure des fichiers

```
Linux/Test_Auto/
├── Makefile              ← Compilation cross ARM64
├── README.md             ← Ce fichier
├── inc/
│   ├── auto_pipeline.h   ← Config + API du pipeline
│   ├── device_c7x.h      ← Interface mémoire partagée C7x
│   └── device_r5f.h      ← Interface mémoire partagée R5F
└── src/
    ├── main.c             ← Point d'entrée + parsing arguments
    ├── auto_pipeline.c    ← Orchestration du pipeline
    ├── device_c7x.c       ← mmap + lecture/écriture C7x
    └── device_r5f.c       ← mmap + lecture/écriture R5F
```
