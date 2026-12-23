"""Manda temperatura e carico di GPU e CPU al companion sulla scrivania.

Legge i sensori da LibreHardwareMonitor (Opzioni > Remote Web Server > Run,
porta 8085) e li invia alla CYD ogni 2 secondi. Usa solo Python standard.

Esempi:
    python companion_pc.py                      # cerca companion.local
    python companion_pc.py --cyd 192.168.1.50   # IP preciso del companion
    python companion_pc.py --demo               # simula temperature, per provare tutte le facce
    python companion_pc.py --evento "Nuovo follower!"
"""

import argparse
import json
import math
import re
import time
import urllib.request

GPU_WORDS = re.compile(r"radeon|geforce|nvidia|rtx|gtx|\brx\s?\d|arc\s?a\d", re.I)
CPU_WORDS = re.compile(r"ryzen|intel|core\s?i\d|core\s?ultra|xeon|threadripper|athlon|cpu", re.I)
NUMBER = re.compile(r"-?\d+(?:[.,]\d+)?")


def leggi_json(url, timeout=3):
    with urllib.request.urlopen(url, timeout=timeout) as risposta:
        return json.loads(risposta.read().decode("utf-8", "replace"))


def manda_json(url, dati, timeout=3):
    corpo = json.dumps(dati).encode("utf-8")
    richiesta = urllib.request.Request(url, data=corpo, headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(richiesta, timeout=timeout) as risposta:
        return risposta.read()


def numero(testo):
    m = NUMBER.search(str(testo or ""))
    return float(m.group(0).replace(",", ".")) if m else None


def sensori(nodo, antenati=()):
    """Restituisce (antenati, gruppo, nome, valore) per ogni sensore dell'albero di LibreHardwareMonitor."""
    figli = nodo.get("Children") or []
    testo = nodo.get("Text", "")
    if not figli and antenati:
        valore = numero(nodo.get("Value"))
        if valore is not None:
            yield antenati, antenati[-1], testo, valore
    for figlio in figli:
        yield from sensori(figlio, antenati + (testo,))


def trova(dati, parole, gruppo, nomi_preferiti):
    candidati = []
    for antenati, grp, nome, valore in sensori(dati):
        if grp.lower() != gruppo.lower():
            continue
        if not any(parole.search(a) for a in antenati):
            continue
        candidati.append((nome, valore))
    for preferito in nomi_preferiti:
        for nome, valore in candidati:
            if nome.lower() == preferito.lower():
                return valore
    return candidati[0][1] if candidati else None


def leggi_sensori(url_lhm):
    dati = leggi_json(url_lhm)
    return {
        "gpu_temp": trova(dati, GPU_WORDS, "Temperatures", ["GPU Core", "GPU Hot Spot"]),
        "gpu_load": trova(dati, GPU_WORDS, "Load", ["GPU Core", "D3D 3D"]),
        "cpu_load": trova(dati, CPU_WORDS, "Load", ["CPU Total"]),
    }


def demo(t):
    """Fa salire e scendere la temperatura in un giro di 60 secondi: riposo, lavoro, caldo, panico."""
    fase = (t % 60) / 60
    temp = 40 + 50 * math.sin(fase * math.pi)
    carico = max(0.0, min(100.0, (temp - 40) * 2.2))
    return {"gpu_temp": round(temp, 1), "gpu_load": round(carico, 1), "cpu_load": round(carico / 3, 1)}


def main():
    p = argparse.ArgumentParser(description="Collega il PC al companion da scrivania")
    p.add_argument("--cyd", default="companion.local", help="nome o IP del companion (predefinito companion.local)")
    p.add_argument("--lhm", default="http://localhost:8085/data.json", help="indirizzo di LibreHardwareMonitor")
    p.add_argument("--ogni", type=float, default=2.0, help="secondi tra un invio e l'altro")
    p.add_argument("--demo", action="store_true", help="simula i dati per provare tutte le facce")
    p.add_argument("--evento", help="mostra una faccina felice con questo testo e esce")
    args = p.parse_args()

    base = f"http://{args.cyd}"

    if args.evento:
        manda_json(f"{base}/event", {"text": args.evento, "seconds": 6})
        print("Evento mandato.")
        return

    print(f"Mando i dati a {base} ogni {args.ogni} s. Ctrl+C per fermare.")
    while True:
        try:
            valori = demo(time.time()) if args.demo else leggi_sensori(args.lhm)
            dati = {k: (v if v is not None else -1) for k, v in valori.items()}
            manda_json(f"{base}/stats", dati)
            print(f"\rGPU {dati['gpu_temp']:>5} C  {dati['gpu_load']:>5} %   CPU {dati['cpu_load']:>5} %   ", end="")
        except Exception as errore:  # il PC continua a provare anche se il companion e' spento
            print(f"\rNon riesco: {errore}".ljust(70), end="")
        time.sleep(args.ogni)


if __name__ == "__main__":
    main()
