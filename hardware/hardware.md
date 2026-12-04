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

Ein 3D-gedrucktes Gehäuse ist optional. Bei der Konstruktion sollten berücksichtigt werden:

- USB-Anschluss muss auch im eingebauten Zustand erreichbar bleiben.
- Reset- und Boot-Taster dürfen nicht dauerhaft verdeckt werden.
- Die Platinenantenne sollte nicht direkt von Metall oder leitfähigen Teilen abgeschirmt werden.
- Das Gehäuse sollte den ESP nicht unnötig thermisch einschließen.
- Die WLAN-Verbindung muss nach Montage am endgültigen Standort geprüft werden.

Es ist derzeit noch keine geprüfte STL-Datei Bestandteil dieses Repositorys.

## Anschluss

Der ESP wird über USB versorgt. Eine elektrische Verbindung zur Vallox-Steuerplatine ist für das hier dokumentierte Konzept nicht vorgesehen. Die Kommunikation mit der Vallox erfolgt über das lokale Netzwerk.

Es dürfen keine Leitungen an interne Vallox-Klemmen angeschlossen werden, sofern dies nicht separat fachgerecht geplant und geprüft wurde.
