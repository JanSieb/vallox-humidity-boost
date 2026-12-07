# Hardware

## Bisher erprobter Aufbau

| Komponente | Stand |
|---|---|
| Mikrocontroller | ESP32-C3 Super Mini |
| WLAN | 2,4-GHz-WLAN des ESP32-C3 |
| Antenne | Platinenantenne, keine externe Antenne |
| Versorgung | USB-Netzteil |
| Lüftungsanlage | Vallox ValloPlus 350 MV |
| Vallox-Software | 3.1.6 |

Die genaue Platinenrevision des ESP32-C3 Super Mini kann je nach Lieferant variieren. Vor dem Kauf oder Nachbau sollten USB-Anschluss, Abmessungen, Tasterpositionen und Antennenlayout mit der verwendeten Gehäusekonstruktion abgeglichen werden.

## Gehäuse

Ein 3D-gedrucktes Gehäuse ist optional. Das selbst konstruierte, zweiteilige Gehäuse steht als ZIP-Archiv mit zwei STL-Dateien bereit:

- [ESP32-Case-STL.zip herunterladen](case/ESP32-Case-STL.zip)
- `ESP32 Case Base V0_1.stl` – Gehäuseunterteil
- `ESP32 Case Lid V0_2.stl` – Gehäusedeckel

Das Design ist ein unverbindlicher Vorschlag und wurde mit den ESP32-C3-Super-Mini-Platinen des Projektentwicklers praktisch erprobt. Die Passform anderer Platinenrevisionen ist nicht geprüft und kann insbesondere bei Platinenabmessungen, USB-Buchse oder Tasterpositionen abweichen. Vor dem Druck daher die eigene Platine mit den STL-Abmessungen vergleichen und die Passform zunächst testen.

Bei der Konstruktion und Montage sollten außerdem folgende Punkte berücksichtigt werden:

- USB-Anschluss muss auch im eingebauten Zustand erreichbar bleiben.
- Reset- und Boot-Taster dürfen nicht dauerhaft verdeckt werden, sofern sie für die eigene Platine benötigt werden.
- Die Platinenantenne sollte nicht direkt von Metall oder leitfähigen Teilen abgeschirmt werden.
- Das Gehäuse sollte den ESP nicht unnötig thermisch einschließen.
- Die WLAN-Verbindung muss nach Montage am endgültigen Standort geprüft werden.

Wenn dieses Gehäuse nicht zur eigenen Platine passt oder eine andere Form bevorzugt wird, gibt es auf 3D-Modell-Plattformen wie [Thingiverse](https://www.thingiverse.com/), [MakerWorld](https://makerworld.com/) und [Printables](https://www.printables.com/) zahlreiche alternative ESP32-C3-Super-Mini-Gehäuse. Auch diese Modelle sollten vor dem Druck auf die konkrete Platinenrevision geprüft werden.

## Anschluss

Der ESP wird über USB versorgt. Eine elektrische Verbindung zur Vallox-Steuerplatine ist für das hier dokumentierte Konzept nicht vorgesehen. Die Kommunikation mit der Vallox erfolgt über das lokale Netzwerk.

Es dürfen keine Leitungen an interne Vallox-Klemmen angeschlossen werden, sofern dies nicht separat fachgerecht geplant und geprüft wurde.


## Lizenz

Die Gehäusedateien in diesem Verzeichnis stehen unter **CC BY-NC 4.0**. Sie dürfen für nichtkommerzielle Zwecke angepasst und weitergegeben werden. Bitte bei Weitergabe den Urheber und das ursprüngliche Projekt nennen, Änderungen kenntlich machen und die [Lizenzbedingungen](../LICENSES/CC-BY-NC-4.0.md) beilegen beziehungsweise verlinken. Kommerzielle Nutzung ist nicht gestattet.
