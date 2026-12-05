# Test- und Abnahmecheckliste

Diese Checkliste ist für die Inbetriebnahme eines neuen ESP32 und für Tests nach Firmwareänderungen gedacht.

## Vor dem Test

- [ ] ESP32-C3 Super Mini und USB-Versorgung geprüft
- [ ] Richtige serielle Schnittstelle ausgewählt
- [ ] Firmware kompiliert und geflasht
- [ ] Serieller Monitor auf 115200 Baud geöffnet
- [ ] Keine WLAN-Passwörter oder privaten Zugangsdaten in Screenshots/Logs sichtbar

## WLAN und Weboberfläche

- [ ] Setup-Access-Point wird beim Erststart angezeigt
- [ ] Setup-Seite unter `http://192.168.4.1` erreichbar
- [ ] Heim-WLAN lässt sich auswählen und speichern
- [ ] ESP verbindet sich mit dem Heimnetz
- [ ] Weboberfläche über die IP-Adresse erreichbar
- [ ] mDNS-Adresse `http://vallox-boost.local/` erreichbar, sofern das Netzwerk mDNS unterstützt
- [ ] Gespeicherte WLAN-Daten bleiben nach einem Neustart erhalten

## Vallox-Verbindung

- [ ] Vallox wird automatisch gefunden oder manuell eingetragen
- [ ] Falsche oder nicht erreichbare IP wird nicht als gültige Vallox-Verbindung gespeichert
- [ ] Aktuelle Feuchte wird plausibel angezeigt
- [ ] Aktuelles Vallox-Profil wird plausibel angezeigt
- [ ] Lüfterleistung wird plausibel angezeigt

## BOOST-Verhalten

- [ ] NORMAL sammelt Messwerte und bildet die Vergleichsfeuchte
- [ ] BOOST bleibt gesperrt, solange weniger als `MINIMUM_HUMIDITY_SAMPLES` erfolgreiche Messwerte vorliegen
- [ ] BOOST bleibt gesperrt, solange die Messwerte den konfigurierten Vergleichszeitraum zeitlich noch nicht abdecken
- [ ] Fehlgeschlagene Vallox-Abfragen werden nicht als Messwerte gezählt
- [ ] BOOST wird erst oberhalb der konfigurierten Einschaltschwelle ausgelöst
- [ ] Die Referenz bleibt während BOOST unverändert
- [ ] Vallox wird auf BOOST geschaltet und der Profilwechsel wird per Readback geprüft
- [ ] Eine externe Profiländerung während BOOST wird erkannt und BOOST bei weiter erfüllter Bedingung wiederhergestellt
- [ ] Beim Erreichen der Ausschaltbedingung wird das vorherige Profil wiederhergestellt
- [ ] Ein erneuter Feuchtigkeitssprung während RECOVERY kann BOOST erneut auslösen
- [ ] **END BOOST NOW** stellt nach erfolgreichem Profil-Readback das vorherige Vallox-Profil wieder her
- [ ] Während der manuellen Wiedereinschaltsperre wird BOOST auch bei weiterhin hoher Feuchte nicht erneut aktiviert
- [ ] Die Sperre bleibt an die ursprüngliche Referenz und deren Ausschaltschwelle gebunden
- [ ] Erst bei Erreichen/Unterschreiten der ursprünglichen Ausschaltschwelle wird die Sperre aufgehoben
- [ ] Nach Aufhebung läuft RECOVERY normal weiter und kann bei einem neuen Feuchtesprung wieder BOOST auslösen
- [ ] Wenn der Vallox-Profilwechsel beim Not-Aus nicht bestätigt wird, bleibt der bisherige BOOST-Zustand erhalten

## Verlauf und Neustart

- [ ] Diagramm zeigt Feuchte und Lüfterleistung
- [ ] Fehlende Messwerte werden nicht als künstliche Messpunkte dargestellt
- [ ] Diagramm aktualisiert sich im Browser
- [ ] Neustart leert den RAM-Verlauf wie erwartet
- [ ] Täglicher Neustart erfolgt nur bei gültiger Systemzeit und zur vorgesehenen lokalen Uhrzeit

## Nach jeder Änderung

- [ ] Änderung mit genauer Firmwareversion/Commit dokumentiert
- [ ] Kompilierung mit verwendeter Arduino-ESP32-Core-Version geprüft
- [ ] Relevante Funktionen auf echter Hardware getestet
- [ ] Testresultate und bekannte Einschränkungen dokumentiert

Ein erfolgreicher Kompiliervorgang allein bestätigt noch nicht, dass die Kommunikation mit jeder Vallox-Anlage korrekt funktioniert.
