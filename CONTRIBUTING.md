# Mitwirken

Fehlerberichte, Verbesserungsvorschläge und getestete Kompatibilitätsinformationen sind willkommen.

## Fehlerberichte

Bitte möglichst folgende Informationen angeben:

- ESP32-Board und Platinenrevision, soweit bekannt
- Arduino-ESP32-Core-Version
- ArduinoWebsockets-Version
- Vallox-Modell und Softwarestand
- Beschreibung des erwarteten und tatsächlichen Verhaltens
- relevante serielle Logauszüge
- ob der Fehler reproduzierbar ist

**Bitte niemals WLAN-Passwörter, Zugangsdaten, öffentliche IP-Adressen oder andere private Informationen veröffentlichen.** Private IP-Adressen und Gerätekennungen in Logs vor dem Hochladen möglichst anonymisieren.

## Änderungen am Code

- Änderungen möglichst klein und thematisch getrennt halten.
- Keine Zugangsdaten oder persönlichen Konfigurationsdateien committen.
- Bei Änderungen an der Steuerungslogik die betroffenen Zustände NORMAL, BOOST und RECOVERY berücksichtigen.
- Bei Änderungen am Vallox-Protokoll die verwendeten Modelle und Firmwarestände angeben.
- Änderungen auf echter Hardware testen und das Ergebnis im Pull Request beschreiben.

## Kompatibilitätsmeldungen

Ein weiterer Vallox-Modelltyp sollte erst dann als unterstützt dokumentiert werden, wenn Verbindung, Messwertauslesung, Profilwechsel, Readback und Wiederherstellung des vorherigen Profils praktisch geprüft wurden.
