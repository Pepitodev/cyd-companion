#pragma once
// ---------------------------------------------------------------
//  Tutte le cose che puoi cambiare senza toccare il resto del codice
// ---------------------------------------------------------------

// Nome sulla rete: il companion risponde su http://companion.local
#define DEVICE_NAME "companion"
// Rete WiFi che crea al primo avvio per farsi configurare
#define AP_NAME "Companion-Setup"

// Soglie della scheda video
#define TEMP_HOT 72          // gradi: inizia a sudare
#define TEMP_PANIC 85        // gradi: panico
#define LOAD_WORK 40         // % di carico: "al lavoro"
#define LOAD_IDLE 8          // % sotto cui il PC e' a riposo
#define IDLE_SECONDS_TO_SLEEP 60   // dopo quanto riposo si addormenta
#define STATS_TIMEOUT_MS 15000     // senza dati dal PC per 15 s = "PC non trovato"

// Promemoria acqua
#define WATER_INTERVAL_MIN 45

// Notte: si addormenta tra queste ore o quando la stanza e' buia
#define NIGHT_FROM_HOUR 0
#define NIGHT_TO_HOUR 6
#define TIMEZONE "CET-1CEST,M3.5.0,M10.5.0/3"   // Italia

// Sensore di luce (dietro lo schermo). Piu' alto = piu' buio.
// Guarda il valore nella schermata info (tocca lo schermo) e regola.
#define LDR_PIN 34
#define LDR_DARK 300

// Pin della CYD (ESP32-2432S028R)
#define BACKLIGHT_PIN 21
#define LED_R 4
#define LED_G 16
#define LED_B 17
#define TOUCH_CLK 25
#define TOUCH_MISO 39
#define TOUCH_MOSI 32
#define TOUCH_CS 33
#define TOUCH_IRQ 36
