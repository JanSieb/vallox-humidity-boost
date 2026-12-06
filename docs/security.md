# Sicherheit, Grenzen und Teststatus

## Netzwerkzugriff

Die aktuelle Firmware stellt eine Weboberfläche auf HTTP-Port 80 bereit.

**Derzeit gibt es keine Benutzeranmeldung und keine HTTPS-Verschlüsselung.** Wer Zugriff auf die Weboberfläche im lokalen Netzwerk hat, kann auch die dort angebotenen Steuerungsfunktionen aufrufen.

Der Setup-Access-Point ist mit dem festen WPA2-Passwort `vallox123` geschützt. Dieses Passwort ist bei allen Geräten identisch und daher kein individuelles Gerätegeheimnis. Der AP wird beim Erststart ohne gespeicherte WLAN-Daten oder nach drei schnellen Neustarts aktiviert und nach spätestens 3 Minuten abgeschaltet. Nach erfolgreicher WLAN-Einrichtung wird er bereits vorher beendet. Im Normalbetrieb arbeitet der ESP ausschließlich als WLAN-Client.

Daraus folgen diese Empfehlungen:

- Den ESP nur in einem vertrauenswürdigen Heimnetz betreiben.
- Das Heim-WLAN selbst mit einem sicheren Passwort schützen.
- Das gemeinsame Setup-AP-Passwort `vallox123` nicht als Schutz vor gezielten Angriffen betrachten; es ist ein einfacher Zugangsschutz, kein individuelles Gerätepasswort.
- Setup-Modus bewusst durch drei Neustarts innerhalb der 10-Sekunden-Fenster auslösen. Der AP wird nach spätestens 3 Minuten beendet.
- Keine Portweiterleitung aus dem Internet auf den ESP einrichten.
- Den ESP nicht in ein öffentliches oder untrusted WLAN aufnehmen.
- Vor Weitergabe an Dritte gespeicherte WLAN-Zugangsdaten und Vallox-IP löschen.

Die Weboberfläche verwendet unverschlüsseltes HTTP. Zugangsdaten, die bei der Einrichtung übermittelt werden, sind daher nicht gegen Mitschneiden durch andere Teilnehmer desselben WLANs geschützt. Der Setup-AP verwendet zwar WPA2, aber das Passwort ist für alle Geräte gleich.

## Auswirkungen auf die Lüftungsanlage

Der ESP liest Messwerte von der Vallox und schreibt aktiv Lüftungsprofile. Er ist somit ein Steuergerät.

- Die Firmware wurde bisher mit einer Vallox ValloPlus 350 MV und Software 3.1.6 erprobt.
- Andere Vallox-Modelle und Firmwarestände sind nicht als kompatibel bestätigt.
- Die Firmware ersetzt keine originalen Schutz-, Brand- oder Sicherheitsfunktionen der Lüftungsanlage.
- Die Anlage muss jederzeit auch ohne den ESP regulär bedienbar bleiben.
- Bei Fehlverhalten den ESP vom Strom trennen und die Lüftungsanlage direkt an ihrer normalen Bedienung prüfen.

Die Firmware ist ein privates DIY-Projekt und keine vom Hersteller freigegebene Vallox-Erweiterung.

## WLAN und Funkreichweite

Der bisherige Aufbau verwendet einen ESP32-C3 Super Mini ohne externe Antenne. Die tatsächlich erreichbare WLAN-Verbindung hängt stark von Platinenlayout, Einbauort, Gehäuse, Wandmaterial und Router ab.

Die Funkreichweite muss am endgültigen Montageort geprüft werden. Eine zuverlässige Verbindung in einem Haushalt garantiert keine entsprechende Reichweite in einem anderen Gebäude.

## Datenhaltung und Privatsphäre

- WLAN-Zugangsdaten, Vallox-IP und BOOST-Konfiguration liegen im nichtflüchtigen Speicher des ESP32.
- Feuchtehistorie und Diagrammdaten liegen im RAM und gehen bei einem Neustart verloren.
- Die Firmware sendet die Messwerte nicht an einen Cloud-Dienst. Für die Zeitsynchronisation werden öffentliche NTP-Server verwendet.
- Die Weboberfläche ist im lokalen Netzwerk erreichbar.

## Bekannte Einschränkungen

- Bisher nur eine Vallox-Modell-/Firmwarekombination praktisch erprobt.
- Keine Authentifizierung und kein HTTPS.
- Setup-Access-Point mit gemeinsamem Passwort `vallox123`; Aktivierung beim Erststart ohne WLAN-Daten oder durch drei schnelle Neustarts, automatische Abschaltung nach spätestens 3 Minuten.
- Diagrammverlauf nur im RAM, maximal 24 Stunden.
- mDNS-Adresse `vallox-boost.local` wird nicht von jedem Netzwerk oder Endgerät zuverlässig unterstützt; die IP-Adresse kann als Alternative verwendet werden.
- WLAN-Reichweite des ESP32-C3 Super Mini ohne externe Antenne muss vor Ort geprüft werden.
- Manuelle BOOST/HOME-Diagnosefunktionen sind im aktuellen Entwicklungsstand noch enthalten.

## Teststatus

Die Firmware wurde vom Projektentwickler auf der genannten Hardware aufgebaut, geflasht und schrittweise praktisch getestet. Die vorliegende Dokumentation wurde aus dem aktuellen Quellcode abgeleitet.

Ein unabhängiger Test, eine vollständige Sicherheitsprüfung und ein reproduzierbarer Build durch Dritte liegen nicht vor. Auch wurde die Firmware in diesem Dokumentationsschritt nicht neu kompiliert oder auf zusätzlicher Hardware getestet.
