# Companion da scrivania 🤖

Una faccina sulla **Cheap Yellow Display** (ESP32-2432S028R, circa 10 €) che cambia umore in base a quello che fa il tuo PC.

| Umore | Quando |
|---|---|
| 😴 Dorme | il PC è a riposo da un minuto |
| 🙂 Tranquillo | tutto normale |
| 🧐 Al lavoro | la scheda video lavora sopra il 40% |
| 🥵 Che caldo | la GPU supera i 72 °C |
| 😱 Panico | la GPU supera gli 85 °C |
| 🥤 Ho sete | ogni 45 minuti: tocca lo schermo quando hai bevuto |
| 🌙 È tardi | la stanza è buia o è dopo mezzanotte |
| 🥳 Evviva | quando gli mandi un evento (un follower nuovo, un lavoro finito...) |
| 🤨 PC non trovato | non arrivano dati dal computer |

Tocca lo schermo per la schermata info (IP, luce della stanza, bicchieri d'acqua di oggi).

## Cosa serve

- Una CYD (ESP32-2432S028R)
- Un PC Windows con [LibreHardwareMonitor](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor) e Python 3
- [PlatformIO](https://platformio.org/) (in VS Code o da riga di comando) per caricare il firmware

## 1. Carica il firmware

```
pio run -e cyd -t upload
```

Se i colori escono strani hai la versione con due porte USB: usa `-e cyd2usb`.

## 2. Collegalo al WiFi

Al primo avvio la CYD crea la rete **Companion-Setup**. Collegati dal telefono, scegli il tuo WiFi e metti la password. Da lì in poi risponde su `http://companion.local`.

Per cambiare rete tieni premuto lo schermo mentre la accendi.

## 3. Manda i dati dal PC

1. Apri LibreHardwareMonitor e attiva **Options → Remote Web Server → Run** (porta 8085).
2. Avvia `pc/avvia_companion.bat` e lascia la finestra aperta.

Se `companion.local` non funziona nella tua rete usa l'IP che vedi sullo schermo:

```
python pc/companion_pc.py --cyd 192.168.1.50
```

Vuoi vedere tutte le facce senza scaldare la GPU? `python pc/companion_pc.py --demo`

## 4. Eventi

Qualsiasi programma può farlo esultare:

```
python pc/companion_pc.py --evento "Nuovo follower!"
```

oppure con una chiamata `POST http://companion.local/event` e il corpo `{"text": "Render finito!", "seconds": 6}`.

## Personalizza

Soglie, intervallo dell'acqua, ore della notte e sensibilità al buio sono in `include/config.h`.

## API

| Metodo | Percorso | Corpo |
|---|---|---|
| POST | `/stats` | `{"gpu_temp": 65, "gpu_load": 80, "cpu_load": 30}` |
| POST | `/event` | `{"text": "Evviva!", "seconds": 6}` |
| GET | `/` | stato attuale in JSON |

## Provarlo senza la scheda (simulatore Wokwi)

1. In VS Code installa l'estensione **Wokwi Simulator**, poi F1 → *Wokwi: Request a New License* (gratis, si rinnova ogni 30 giorni).
2. Compila la versione per il simulatore: `pio run -e wokwi`
3. F1 → *Wokwi: Start Simulator*. Il touch si usa col mouse.
4. Per mandargli i dati dal PC: `python pc/companion_pc.py --cyd localhost:8180 --demo`
