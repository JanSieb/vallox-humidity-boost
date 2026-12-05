# BOOST-Konfiguration

Die BOOST-Einstellungen werden über die Weboberfläche unter **App-Konfiguration → BOOST** geändert.

Die Werte werden dauerhaft im ESP32 gespeichert und bleiben nach einem Neustart erhalten.

## Einschaltschwelle

**Standard: +5,0 % rF**

Die Einschaltschwelle beschreibt, um wie viele Prozentpunkte die aktuelle relative Luftfeuchtigkeit über dem Durchschnitt der Vergleichshistorie liegen muss, damit BOOST ausgelöst wird.

Beispiel:

- Durchschnitt der Vergleichshistorie: 50,0 % rF
- Einschaltschwelle: +5,0
- BOOST-Auslösung ab 55,0 % rF

Der aktuelle Messwert wird nicht in den Durchschnitt aufgenommen, bevor die Auslöseschwelle geprüft wurde. Bei einer Auslösung wird der bisherige Durchschnitt als Referenz eingefroren.

Zulässiger Einstellbereich: +1,0 bis +15,0.

## Ausschaltschwelle

**Standard: +1,0 % rF**

Die Ausschaltschwelle bezieht sich nicht auf den jeweils aktuellen Durchschnitt, sondern auf die beim Auslösen eingefrorene BOOST-Referenz.

Beispiel:

- Eingefrorene BOOST-Referenz: 50,0 % rF
- Ausschaltschwelle: +1,0
- Rückkehr aus BOOST bei höchstens 51,0 % rF

Damit verschiebt sich die Ausschaltgrenze nicht durch die erhöhten Messwerte während des Dusch- oder Feuchteereignisses.

Zulässiger Einstellbereich: 0,0 bis +10,0.

## Messintervall

**Standard: 60 Sekunden**

Legt fest, wie oft der ESP die Feuchte- und Lüfterdaten von der Vallox abfragt.

Zulässiger Einstellbereich: 10 bis 600 Sekunden.

Ein kürzeres Intervall reagiert schneller, erzeugt aber mehr Netzwerkabfragen. Für den normalen Betrieb ist ein Intervall von einer Minute vorgesehen.

## Vergleichshistorie

**Standard: 15 Minuten**

Legt fest, über welchen zurückliegenden Zeitraum die Vergleichsfeuchte in NORMAL gebildet wird.

Zulässiger Einstellbereich: 5 bis 60 Minuten.

Für eine gültige Vergleichshistorie müssen mindestens **5 erfolgreiche Messwerte** vorhanden sein. Zusätzlich müssen die Messwerte den gesamten eingestellten Vergleichszeitraum zeitlich abdecken. Fehlgeschlagene Vallox-Abfragen zählen nicht und verzögern daher den Aufbau der Historie.

Die Mindestanzahl ist als globale Firmware-Konstante `MINIMUM_HUMIDITY_SAMPLES` definiert und kann im Quellcode angepasst werden. Sie ist keine Einstellung der Weboberfläche.

Die Zahl der im RAM gehaltenen Messwerte wird aus Messintervall und Historienlänge berechnet und zusätzlich durch eine technische Obergrenze begrenzt.

## Zusammenhang der Einstellungen

Die Einschaltschwelle muss größer sein als die Ausschaltschwelle. Die Weboberfläche weist eine ungültige Kombination zurück.

Die Werte sind Startwerte und sollten an Gebäude, Lüftungsanlage und typische Feuchtigkeitsverläufe angepasst werden. Eine zu niedrige Einschaltschwelle kann unnötige BOOST-Ereignisse auslösen; eine zu hohe Schwelle kann kurze oder kleinere Feuchteereignisse übersehen.

## Zustände

- **NORMAL:** Messwerte werden gesammelt und mit dem Durchschnitt der Vergleichshistorie verglichen.
- **BOOST:** Die Vallox wird auf BOOST gehalten, solange die Ausschaltbedingung noch nicht erfüllt ist. Die Vergleichsreferenz bleibt eingefroren.
- **RECOVERY:** Das vorherige Vallox-Profil ist wiederhergestellt. Die alte Referenz bleibt noch Entscheidungsbasis, damit ein erneuter Feuchtigkeitssprung (z. B. eine zweite Dusche) wieder BOOST auslösen kann.

### END BOOST NOW

Auf der Hauptseite beendet die orange Schaltfläche **END BOOST NOW** einen laufenden automatischen BOOST vorzeitig. Nach erfolgreicher Bestätigung des Vallox-Profilwechsels wird das ursprüngliche Profil wiederhergestellt und die Wiedereinschaltung gesperrt.

Die Sperre verwendet unverändert die Referenz des abgebrochenen BOOST-Ereignisses. Erst wenn eine erfolgreiche Feuchtemessung die ursprüngliche Ausschaltschwelle erreicht oder unterschreitet, wird die Sperre aufgehoben. Anschließend läuft RECOVERY normal weiter. Während der Sperre wird auch ein erneuter BOOST durch die automatische RECOVERY-Wiedereinschaltlogik verhindert.

Der manuelle Abbruchzustand ist nur im RAM gespeichert. Nach einem Neustart startet die Firmware wie bisher mit einer frischen Messhistorie; die Mindestanzahl und zeitliche Abdeckung verhindern einen sofortigen BOOST-Start.

Der interne Steuerungszustand wird nach einem Neustart nicht aus dem RAM rekonstruiert. Die Firmware startet mit einer frischen Messhistorie.
