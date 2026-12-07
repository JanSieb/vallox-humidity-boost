# Vallox Humidity BOOST

Ein ESP32-basierter Feuchtigkeits-Controller für kompatible Vallox-Lüftungsanlagen.

Der ESP überwacht die von der Vallox bereitgestellte relative Luftfeuchtigkeit. Erkennt er einen deutlichen Anstieg gegenüber einer vorherigen Vergleichshistorie, schaltet er die Lüftung auf **BOOST**. Sinkt die Feuchtigkeit wieder ausreichend, stellt er das zuvor aktive Lüftungsprofil wieder her.

> **Projektstatus:** Funktionsfähiger Entwicklungsstand. Die Firmware wurde auf einem ESP32-C3 Super Mini zusammen mit einer Vallox ValloPlus 350 MV (Software 3.1.6) erprobt. Weitere Vallox-Modelle und unterschiedliche WLAN-/Router-Konfigurationen sind noch nicht systematisch getestet.

## Funktionen

- WLAN-Einrichtung über einen eigenen Setup-Access-Point
- WLAN-Zugangsdaten und Vallox-IP dauerhaft im ESP32 speichern
- Vallox im lokalen Netzwerk suchen oder IP-Adresse manuell eintragen
- Kommunikation mit der Vallox über das lokale Netzwerk
- Automatische BOOST-Aktivierung bei einem konfigurierbaren Feuchtigkeitsanstieg
- Wiederherstellung des zuvor aktiven Vallox-Profils
- Erneute BOOST-Aktivierung bei einem weiteren Feuchtigkeitsanstieg während der Erholungsphase
- Weboberfläche mit aktuellem Status, Diagnosewerten und Verlauf
- Verlauf von relativer Luftfeuchtigkeit und Lüfterleistung (24-Stunden-Ringpuffer im RAM)
- Automatischer täglicher Neustart um 00:05 Uhr (lokale deutsche Zeit, sofern die Systemzeit synchronisiert ist)

## Funktionsprinzip

1. Der ESP fragt in einem konfigurierbaren Intervall Messwerte von der Vallox ab.
2. In NORMAL wird aus den vorherigen Messwerten eine Vergleichsfeuchte gebildet.
3. Überschreitet die aktuelle Feuchte die Vergleichsfeuchte um die eingestellte Einschaltschwelle, wird die Vergleichsfeuchte als BOOST-Referenz eingefroren und BOOST eingeschaltet.
4. Während BOOST wird die Referenz nicht durch die erhöhten Messwerte verschoben.
5. Sobald die Feuchte auf die Ausschaltgrenze zurückgeht, wird das zuvor aktive Vallox-Profil wiederhergestellt.
6. Während RECOVERY bleibt die ursprüngliche Referenz erhalten. Ein neuer deutlicher Feuchtigkeitssprung kann BOOST erneut auslösen.

Der Controller kommuniziert über das Netzwerk mit der Vallox. Es ist keine Änderung an der Vallox-Hardware vorgesehen. Der ESP schreibt allerdings aktiv Lüftungsprofile und ist damit ein Steuergerät, nicht nur ein passiver Sensor.

## Hardware

Der bisher erprobte Aufbau besteht aus:

- ESP32-C3 Super Mini (WLAN, ohne externe Antenne)
- USB-Netzteil und passendes USB-Kabel
- Vallox-Lüftungsanlage im selben lokalen Netzwerk

Ein Gehäuse ist optional. Ein selbst konstruiertes, zweiteiliges Gehäuse wird als ZIP-Archiv mit den beiden STL-Dateien [hier zum Download](hardware/case/ESP32-Case-STL.zip) bereitgestellt. Es wurde mit den Platinen des Projektentwicklers erprobt; andere ESP32-C3-Super-Mini-Revisionen können abweichende Abmessungen oder Taster-/USB-Positionen haben.

Wenn das beigefügte Design nicht passt oder andere Gehäuseformen bevorzugt werden, finden sich auf Plattformen wie [Thingiverse](https://www.thingiverse.com/), [MakerWorld](https://makerworld.com/) und [Printables](https://www.printables.com/) zahlreiche alternative ESP32-C3-Super-Mini-Gehäuse. Vor dem Druck die Maße und Ausschnitte mit der eigenen Platine abgleichen.

Weitere Hinweise: [Hardware und Gehäuse](hardware/hardware.md).

## Kompatibilität

**Bisher praktisch erprobt:**

- Vallox ValloPlus 350 MV
- Vallox-Software 3.1.6
- ESP32-C3 Super Mini
- Arduino-ESP32 Core 3.3.7
- ArduinoWebsockets 0.5.4

Andere Vallox-Geräte oder Firmwarestände können abweichende Register, Protokollantworten oder Funktionen haben. Kompatibilität ist daher nicht zugesichert und muss vor einem produktiven Einsatz geprüft werden.

## Installation

Eine Schritt-für-Schritt-Anleitung für Arduino IDE, WLAN-Einrichtung und Vallox-Verbindung steht in [Installation und Inbetriebnahme](docs/installation.md).

Die wichtigsten Einstellungen und ihre Bedeutung sind in [Konfiguration](docs/configuration.md) beschrieben. Eine praktische Abnahme-Checkliste steht unter [Tests](docs/testing.md).

## Weboberfläche

Im Normalbetrieb ist die Oberfläche über mDNS erreichbar:

`http://vallox-boost.local/`

Je nach Netzwerk und Endgerät funktioniert mDNS nicht überall zuverlässig. In diesem Fall kann die im Router angezeigte IP-Adresse des ESP direkt im Browser verwendet werden.

Beim ersten Start ohne gespeicherte WLAN-Daten stellt der ESP einen Setup-Access-Point bereit. Er kann außerdem bewusst durch drei schnelle Neustarts aktiviert werden: Wird der ESP innerhalb von jeweils weniger als 10 Sekunden erneut gestartet, öffnet er beim dritten Start den Setup-AP. Der Boot-Zähler wird erst nach 10.000 ms Uptime zurückgesetzt.

- WLAN-Name: `Vallox-Setup-<Gerätekennung>`
- WLAN-Passwort: `vallox123` (für alle Geräte gleich)
- Setup-Adresse: `http://192.168.4.1`

Der Setup-Access-Point wird nach spätestens 3 Minuten abgeschaltet. Sind WLAN-Daten gespeichert, versucht der ESP danach die Verbindung mit diesen Daten. Bei einem normalen WLAN-Verbindungsverlust versucht er unbegrenzt alle 30 Sekunden erneut, sich zu verbinden. Ein fehlgeschlagener Verbindungsversuch aktiviert niemals automatisch den Setup-AP. Hinweise dazu stehen unter [Sicherheit und Grenzen](docs/security.md).

## Standardwerte

| Einstellung | Standardwert | Zulässiger Bereich |
|---|---:|---:|
| BOOST-Einschaltschwelle | +5,0 % rF | +1,0 bis +15,0 |
| BOOST-Ausschaltschwelle | +1,0 % rF | 0,0 bis +10,0 |
| Messintervall | 60 Sekunden | 10 bis 600 Sekunden |
| Vergleichshistorie | 15 Minuten | 5 bis 60 Minuten |

Die Einschaltschwelle muss größer als die Ausschaltschwelle sein.

## Verlauf und Datenhaltung

- Der Diagrammverlauf enthält relative Luftfeuchtigkeit und Lüfterleistung.
- Die Messwerte werden im ESP zu Minutenwerten zusammengefasst.
- Der Verlauf umfasst maximal 24 Stunden und liegt ausschließlich im RAM.
- Nach einem Neustart beginnt der Diagrammverlauf daher neu.
- WLAN-Daten, Vallox-IP und BOOST-Konfiguration werden dagegen dauerhaft im nichtflüchtigen Speicher des ESP32 abgelegt.

## Sicherheit und wichtige Hinweise

Bitte vor dem Einsatz lesen: [Sicherheit und Grenzen](docs/security.md).

Insbesondere besitzt die aktuelle Weboberfläche keine Benutzeranmeldung und keine HTTPS-Verschlüsselung. Jeder, der Zugriff auf das Setup-WLAN beziehungsweise auf die Weboberfläche im Heimnetz hat, kann die angebotenen Steuerungsfunktionen aufrufen.

Der ESP sollte deshalb nur in einem vertrauenswürdigen, ausreichend abgesicherten lokalen Netzwerk betrieben werden. Der Setup-Access-Point sollte nur während der Einrichtung erreichbar sein.

Die Firmware wurde nicht für sicherheitskritische Lüftungs- oder Brandschutzfunktionen entwickelt. Bestehende Schutz- und Sicherheitsfunktionen der Lüftungsanlage dürfen nicht ersetzt oder beeinträchtigt werden.

## Projektstruktur

```text
firmware/
  ValloxBoost/
    ValloxBoost.ino     ESP32-Firmware

hardware/
  hardware.md           Hardwareübersicht
  case/
    ESP32-Case-STL.zip  Optionales 3D-Gehäuse (zwei STL-Dateien)

docs/
  installation.md       Installation und Inbetriebnahme
  configuration.md      BOOST-Einstellungen
  security.md           Sicherheit, Grenzen und Teststatus

CHANGELOG.md            Änderungen am Projekt
CONTRIBUTING.md         Hinweise für Beiträge
```

## Lizenz und Weiterverwendung

Das Projekt darf für nichtkommerzielle Zwecke verwendet, angepasst und weitergegeben werden. Es gelten je nach Inhalt unterschiedliche Lizenzen:

- **Firmware und Software:** [PolyForm Noncommercial License 1.0.0](LICENSES/POLYFORM-NONCOMMERCIAL-1.0.0.txt). Änderungen und die Weitergabe angepasster Versionen sind für nichtkommerzielle Zwecke erlaubt.
- **Dokumentation, Hardware-Unterlagen und 3D-Gehäuse:** [Creative Commons Attribution-NonCommercial 4.0 International (CC BY-NC 4.0)](LICENSES/CC-BY-NC-4.0.md). Bearbeitung und Weitergabe sind erlaubt, sofern die Urheberschaft genannt, Änderungen kenntlich gemacht und die Materialien nicht kommerziell genutzt werden.

Eine kommerzielle Nutzung, ein kommerzieller Vertrieb oder eine kommerzielle Bereitstellung der lizenzierten Projektbestandteile ist nicht gestattet. Bei Weitergabe bitte die jeweilige Lizenz und den Hinweis auf den Ursprung des Projekts beibehalten.

Die Lizenzen gelten nicht automatisch für externe Bibliotheken, Frameworks, Marken oder sonstige Drittanbieter-Bestandteile. Für diese gelten deren jeweilige Bedingungen.
