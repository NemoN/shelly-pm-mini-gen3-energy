# Verbrauchsmessung mit dem Shelly PM Mini Gen3

[English](README.md) · **Deutsch**

Wie viel Energie verbraucht ein Gerät? Wie sieht sein Einschaltvorgang aus? Diese eigenständige ESPHome-Firmware übermittelt etwa einmal pro Sekunde Messwerte an Home Assistant. Zusätzlich kannst du kurze Stromkurven aufzeichnen und am Rechner auswerten.

**Hardware** — Shelly **PM Mini Gen3** (MiniPMG3, S3PM-001PCEU16), ESP32-C3, BL0942, 50 Hz, Partitionslayout von Shelly 2.2.0. Der 1PM Mini und der EM Gen3 verwenden andere Hardware.

**Stand** — Für den ESP32-C3 kompiliert und mit simuliertem UART-Datenverkehr getestet. Kalibrierung, Messraten und Geräteerkennung müssen noch am echten Gerät überprüft werden. Die Firmware ist für Experimente vorgesehen. Abrechnung und Schutzfunktionen müssen unabhängig davon bleiben.

![Simulierter Einschaltvorgang mit FAST-Verlauf oben und Strommesswerten rund um den Auslöser unten.](docs/example.svg)

*Simulierte Daten aus dem Treibertest. Die gestrichelte Linie markiert den Auslöser. Beide Diagramme zeigen Rohwerte des Messchips.*

## Messwerte und Funktionen

| Ausgabe | Inhalt |
|---|---|
| Home Assistant | Effektivwerte von Spannung und Strom, Wirkleistung mit Vorzeichen, Scheinleistung, Betrag des Leistungsfaktors, Frequenz und Energie in kWh |
| Diagnose | Platinentemperatur, Spitzenwerte von FAST und Stromkurve, tatsächliche Leseraten, UART-Fehler und Sprünge im Energiezähler |
| Aufzeichnung | Bis zu 256 Messwerte vor dem Auslöser und anschließend drei Sekunden FAST- und I_WAVE-Rohwerte mit Zeitstempeln |
| Auswertung am Rechner | CSV-Dateien für Verbrauch und Stromkurven, SVG-Diagramme und experimenteller Vergleich mit bekannten Geräten |

Das [Make-Projekt](https://www.heise.de/-11490992) verwendet einen Shelly EM Gen3 mit ADE7953. Im PM Mini liest die Firmware einen BL0942 über UART aus. Bei 38.400 Baud sind theoretisch höchstens 640 einzelne Registerabfragen pro Sekunde **für beide Kanäle zusammen** möglich. In der Praxis liegt die Rate darunter. Die Firmware erfasst keine synchronen Spannungs- und Stromkurven, Phasenwinkel oder Oberwellenspektren. Aus der schnellen Stromkurve lässt sich keine momentane Leistung in Watt bestimmen.

## Ohne Hardware ausprobieren

Führe die Befehle im Hauptverzeichnis des Repositorys aus. Du brauchst eine POSIX-Shell, einen C++17-Compiler und Python ab 3.10. Die Auswertung kommt mit der Python-Standardbibliothek aus.

```sh
./tests/run.sh --demo
python3 tools/meter.py analyze captures/demo/start.csv
python3 tools/meter.py plot captures/demo/start.csv
```

Öffne anschließend `captures/demo/start.svg`. Die Demo erzeugt auch eine simulierte `meter.csv`. Ein erneuter Durchlauf überschreibt die drei Demodateien.

## Messgerät einrichten

> [!WARNING]
> Netzspannung ist lebensgefährlich. Lass die Installation von einer Elektrofachkraft ausführen. Verbinde niemals USB oder einen seriellen Adapter mit einem am Stromnetz angeschlossenen Gerät. Lies vor dem Flashen die [Hinweise zu Hardware und Firmware](docs/setup.md).

1. Prüfe Modell, Bootloader und Partitionslayout. [Baue die Firmware](docs/setup.md) mit eigenen Zugangsdaten für dieses Gerät. Der originale Shelly-Updater kann eine gewöhnliche ESPHome-Datei nicht als Migrationspaket verwenden.
2. Verbinde **Energy PM** über die [ESPHome-Integration](https://www.home-assistant.io/integrations/esphome/) mit Home Assistant. Warte, bis **Meter online** aktiv ist. Vergleiche die Messwerte mit einem Referenzmessgerät.
3. Wähle bei einem reinen Verbraucher im Energie-Dashboard von Home Assistant unter den Einzelgeräten den Sensor **Energy**. Der Zähler beginnt nach einem ESP-Neustart bei null und zählt Energie in beiden Flussrichtungen positiv. Siehe [Zählweise und Kalibrierung](docs/setup.md#energy-and-calibration).

## Einschaltvorgang aufzeichnen

Starte den folgenden Befehl im Hauptverzeichnis mit der privaten ESPHome-Konfiguration des Geräts. Ersetze bei Bedarf `energy-pm.local` durch seine IP-Adresse.

```sh
uv run --with esphome==2026.12.2 esphome logs energy-pm.yaml --device energy-pm.local --no-states 2>&1 | python3 tools/meter.py record captures
```

1. Aktiviere bei Bedarf **Log meter readings** für eine fortlaufende CSV-Datei. Der Schalter ist nach einem Neustart aus.
2. Beobachte **FAST peak** im Leerlauf und unter Last. Setze **FAST trigger level** auf einen Rohwert dazwischen. Schalte den Verbraucher wieder aus.
3. Drücke **Arm next start** und warte mindestens eine Sekunde. Schalte dann einen einzelnen Verbraucher für mindestens drei Sekunden ein. Mit **Capture now** kannst du eine Aufnahme auch sofort starten.
4. Warte, bis im Terminal der Dateiname erscheint. **Replay capture** überträgt die letzte Aufnahme erneut. Die [Anleitung zur Auswertung](docs/analysis.md) erklärt, wie du Kurven zeichnest, Geräte vergleichst und die Ergebnisse einordnest.

## Quellen

Die Idee stammt aus dem [Shelly-Projekt der Make](https://github.com/MakeMagazinDE/Shelly-Fingerprinting). Dieses Repository enthält eine eigene ESPHome-Komponente und eigene Python-Werkzeuge. Die [Quellenhinweise](docs/setup.md#sources) dokumentieren Messchip und Partitionstabelle einschließlich [Lizenz](third-party/free-shelly-ota/LICENSE) und [Urheberrechtshinweis](third-party/free-shelly-ota/NOTICE).
