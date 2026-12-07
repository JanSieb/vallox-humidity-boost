# Installation und Inbetriebnahme

Diese Anleitung beschreibt den derzeitigen Stand der Firmware. Die Einrichtung erfolgt über die Weboberfläche des ESP32.

## 1. Benötigte Hardware

- ESP32-C3 Super Mini
- USB-Datenkabel (nicht nur Ladekabel)
- USB-Netzteil
- Vallox-Lüftungsanlage im gleichen lokalen Netzwerk wie der ESP

Der bisher getestete Aufbau verwendet einen ESP32-C3 Super Mini ohne externe WLAN-Antenne.

Ein 3D-gedrucktes Gehäuse ist optional. Ein selbst konstruiertes zweiteiliges Gehäuse wird als [ZIP-Archiv mit beiden STL-Dateien](../hardware/case/ESP32-Case-STL.zip) bereitgestellt. Es wurde mit den Platinen des Projektentwicklers erprobt; bei anderen Platinenrevisionen kann die Passform abweichen. Vor dem Druck die Gehäusemaße mit dem eigenen Board vergleichen. Alternativ bieten Thingiverse, MakerWorld und Printables zahlreiche weitere ESP32-C3-Super-Mini-Gehäuse.

## 2. Entwicklungsumgebung

Die Firmware wird mit der Arduino IDE erstellt.

Bisher verwendete Versionen:

- Arduino-ESP32 Core: 3.3.7
- Bibliothek: ArduinoWebsockets 0.5.4

Die übrigen verwendeten Bibliotheken gehören zum ESP32-Arduino-Core beziehungsweise zur Arduino-Umgebung, darunter WiFi, WebServer, DNSServer, Preferences, ESPmDNS und HTTPClient. Die GZIP-Dekompression verwendet `miniz.h`, das in der verwendeten ESP32-Core-Umgebung verfügbar ist.

### Arduino IDE vorbereiten

1. Arduino IDE installieren.
2. Unterstützung für ESP32-Boards über den Boardverwalter installieren.
3. Als Board **ESP32C3 Dev Module** auswählen.
4. Die Bibliothek **ArduinoWebsockets** installieren.
5. Den Sketch-Ordner `firmware/ValloxBoost/` öffnen beziehungsweise die darin liegende Datei `ValloxBoost.ino` in der Arduino IDE öffnen.

Die verwendeten Board-Einstellungen können je nach ESP32-C3-Platinenrevision und Arduino-Core-Version variieren. Wenn ein Upload nicht funktioniert, zuerst USB-Kabel, Port und Boot-Modus der Platine prüfen.

> Die Dokumentation beschreibt die bisher verwendete Entwicklungsumgebung. Ein reproduzierbarer Build mit weiteren Core-Versionen ist noch nicht verifiziert.

## 3. Firmware aufspielen

1. ESP32-C3 per USB mit dem Rechner verbinden.
2. In der Arduino IDE den richtigen COM-Port auswählen.
3. `ValloxBoost.ino` kompilieren und auf den ESP laden.
4. Den seriellen Monitor mit 115200 Baud öffnen.

Beim ersten Start sind noch keine WLAN-Zugangsdaten gespeichert. Der ESP startet deshalb im Setup-Modus. Der Setup-AP ist maximal 3 Minuten aktiv. Wird dieses Zeitfenster verpasst, kann der Setup-Modus jederzeit erneut durch drei schnelle Neustarts ausgelöst werden.

## 4. Mit dem Setup-WLAN verbinden

Der ESP stellt einen geschützten Access-Point bereit:

- WLAN-Name: `Vallox-Setup-<Gerätekennung>`
- WLAN-Passwort: `vallox123` (bei allen Geräten gleich)
- IP-Adresse: `192.168.4.1`

Mit diesem WLAN verbinden und im Browser folgende Adresse öffnen:

`http://192.168.4.1`

Falls das Gerät nicht automatisch eine Einrichtungsseite öffnet, die Adresse manuell eingeben.

## 5. Heim-WLAN speichern

1. Auf der WLAN-Einrichtungsseite das eigene WLAN auswählen.
2. WLAN-Passwort eingeben.
3. **WLAN speichern** auswählen.
4. Der ESP versucht anschließend, sich mit dem Heimnetz zu verbinden.

Die Zugangsdaten werden im nichtflüchtigen Speicher des ESP32 abgelegt und bleiben bei einem Stromausfall erhalten.

Wenn die Verbindung nicht gelingt, bleibt der Setup-AP bis zum Ablauf seiner maximalen Laufzeit von 3 Minuten verfügbar. Danach wird er abgeschaltet. Der ESP versucht anschließend mit den gespeicherten Zugangsdaten die Verbindung herzustellen und wiederholt Verbindungsversuche bei Bedarf alle 30 Sekunden. Ein fehlgeschlagener WLAN-Verbindungsversuch öffnet den Setup-AP nicht automatisch erneut.

## 6. Vallox-Anlage verbinden

Nach erfolgreicher WLAN-Verbindung ist die Weboberfläche normalerweise unter folgender Adresse erreichbar:

`http://vallox-boost.local/`

Alternativ die IP-Adresse des ESP aus der Geräteliste des Routers verwenden.

Auf der Hauptseite die App-Konfiguration öffnen und anschließend **Vallox** auswählen.

- Zunächst kann die automatische Suche verwendet werden.
- Falls die Anlage nicht gefunden wird, ihre IP-Adresse manuell eintragen.
- Eine IP-Adresse wird erst gespeichert, wenn die Vallox-Anlage unter dieser Adresse erreichbar ist und eine passende Antwort liefert.

Es ist sinnvoll, der Vallox im Router eine feste DHCP-Zuordnung zu geben. Andernfalls kann sich ihre IP-Adresse später ändern.

## 7. BOOST-Konfiguration prüfen

Die Standardwerte sind:

- Einschaltschwelle: +5,0 % rF über dem Durchschnitt der Vergleichshistorie
- Ausschaltschwelle: +1,0 % rF über der beim Auslösen eingefrorenen Referenz
- Messintervall: 60 Sekunden
- Vergleichshistorie: 15 Minuten

Die Bedeutung der Werte ist in [Konfiguration](configuration.md) erläutert.

## 8. Funktion kontrollieren

Vor einem unbeaufsichtigten Betrieb sollte die Anlage unter Beobachtung getestet werden:

1. Prüfen, ob aktuelle Feuchte und Vallox-Modus korrekt angezeigt werden.
2. Prüfen, ob der Lüfterverlauf plausible Werte zeigt.
3. Einen kontrollierten Feuchtigkeitsanstieg beobachten.
4. Prüfen, ob BOOST ausgelöst und anschließend das vorherige Profil wiederhergestellt wird.
5. Prüfen, ob ein weiterer Feuchtigkeitssprung während RECOVERY korrekt behandelt wird.

Die aktuelle Firmware enthält außerdem manuelle Diagnosefunktionen zum Umschalten zwischen BOOST und HOME. Diese sind als Testhilfe gedacht und sollten nicht versehentlich betätigt werden.

## 9. Neustart und erneuter Setup-Aufruf

Bei gespeicherten WLAN-Daten kann der Setup-Modus bewusst aktiviert werden, indem der ESP dreimal kurz hintereinander neu gestartet wird: Nach jedem Start muss die Stromversorgung innerhalb von 10 Sekunden erneut unterbrochen werden. Beim dritten Start (Boot-Zählerstand mindestens 3) öffnet der ESP den Setup-AP für maximal 3 Minuten. Der Zähler wird erst nach 10.000 ms Uptime zurückgesetzt.

Bei einem normalen WLAN-Ausfall bleibt der ESP im Client-Modus und versucht alle 30 Sekunden erneut, die gespeicherte Verbindung herzustellen. Er wechselt dabei nicht automatisch in den Setup-Modus.

## 10. Neustart und Rücksetzen

WLAN-Zugangsdaten, Vallox-IP und BOOST-Konfiguration werden dauerhaft gespeichert. Die Messhistorie und der Diagrammverlauf liegen im RAM und beginnen nach einem Neustart neu.

Die Firmware führt bei gültiger Systemzeit täglich um 00:05 Uhr (deutsche Lokalzeit, inklusive Sommerzeit) einen Neustart aus.

Ein Zurücksetzen der Konfiguration sollte nur durchgeführt werden, wenn die Zugangsdaten oder die gespeicherte Zuordnung bewusst gelöscht werden sollen. Die genauen Auswirkungen der Reset-Funktion bitte vor Verwendung in der Firmware prüfen.


## Lizenz und eigene Anpassungen

Das Projekt und das optionale Gehäuse dürfen für nichtkommerzielle Zwecke angepasst und weitergegeben werden. Für die Firmware gilt die PolyForm Noncommercial License 1.0.0, für Dokumentation und Gehäuse CC BY-NC 4.0. Die vollständigen Hinweise stehen in der [Lizenzübersicht](../LICENSES.md).

Das mitgelieferte Gehäuse ist nur ein Vorschlag und wurde mit den Platinen des Projektentwicklers erprobt. Wenn es mit dem eigenen Board nicht passt oder eine andere Bauform gewünscht ist, können eigene Anpassungen vorgenommen oder alternative Modelle auf Thingiverse, MakerWorld und Printables gesucht werden. Bitte bei fremden Modellen immer deren jeweilige Lizenz beachten.
