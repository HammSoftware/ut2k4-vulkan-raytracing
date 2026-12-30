# Vulkan Lab · Kamerafahrt und Leistungsvergleich

`System/HammRoute.u` gehört in den Ordner `System` einer separaten UT2004-Kopie mit `Maps/DM-VulkanLab.ut2`. Der Mutator startet nur im lokalen Einzelspiel auf dieser Karte oder auf der Vorgängerkarte DM-HammLab. Er beendet den Testclient nach dem letzten Motiv selbst. Der Quellcode, die Tests und der Report-Generator sind für das Spiel optional.

## Testprofil

Der Aufruf erfolgt über den isolierten Teststarter mit einem eigenen Profil je Grafiktreiber. Er muss im Fenstermodus ohne Ton laufen und vor dem Start eine bereits laufende Spiel- oder Editorinstanz ausschließen. Der folgende relative Kartenname mit Optionen ist ein Argument für den Starter.

```text
DM-VulkanLab?Game=XGame.xDeathMatch?Mutator=HammRoute.Run?NumBots=0?MinPlayers=0?bAutoNumBots=False
```

Ein vollständiger Durchlauf dauert nach dem Laden ungefähr 32 Sekunden. Für die sechs Referenzbilder ohne Zeitmessung `?Mutator=HammRoute.Run` durch `?Mutator=HammRoute.Stills` ersetzen. Die separate Klasse funktioniert unabhängig davon, welche URL-Optionen die Engine weitergibt. Für jede Messung ein separates Protokoll verwenden, etwa `-log=VulkanLab.log`. Frühere Bilder im Profil vermeiden oder deren Nummern bei der Auswertung überspringen. Im Log schließt `HAMM END 6` einen regulären Durchlauf ab.

## Standbilder und Messstrecken

Die sechs Szenen sind Licht, Spiegel, Schatten, Außenbereich, Bewegung und Materialien. Der Blickwinkel beträgt 90 Grad. Je Szene bleibt die Kamera vor dem Screenshot für 0,75 s in der Mitte der Strecke stehen. Die Aufnahme erfolgt vor der Messung. Nach einer kurzen Wartezeit bewegt sich die Kamera zum Anfang der Strecke und wartet weitere 0,65 s. Die anschließende seitliche Fahrt dauert 3,2 s und nutzt dieselbe zeitabhängige Interpolation auf allen Geräten. Die Kamera springt zwischen den Hallen. Der Rotor mit dem Tag `HammRotor` beginnt für die Fahrt in der Bewegungshalle bei Nullstellung. Andere zeitabhängige Effekte können zwischen den Bildern abweichen.

Der Test speichert die Zeitabstände während der Fahrt in einem vorab reservierten Array. Erst nach der Messung gehen die Daten als Zeilen mit dem Präfix `HAMM US` an das Protokoll. Die Zeilen enthalten die Nummer der Szene, den Index des ersten Frames und höchstens 32 Zeitintervalle in Mikrosekunden. `HAMM SAMPLE` enthält Szenennummer, Anzahl und Dauer laut Systemuhr in Millisekunden. Die Nummerierung beginnt bei Null.

## Auswerten

Python ab 3.9 genügt. Die folgenden Beispiele beziehen sich auf die beiden Testprofile `D3D11` und `Vulkan` im aktuellen Ordner. Der Pfad zu `report.py` kann bei Bedarf angepasst werden.

```powershell
python -B report.py D3D11/System/VulkanLab.log --out Ergebnisse/D3D11 --label D3D11 --shots D3D11/ScreenShots
python -B report.py Vulkan/System/VulkanLab.log --out Ergebnisse/Vulkan --label Vulkan --shots Vulkan/ScreenShots --reference Ergebnisse/D3D11/report.json
```

- `--shots` übernimmt sechs fortlaufende Dateien vom Typ `Shot*.png` oder `Shot*.bmp`. Bei zusätzlichen Bildern wählt `--first 500` beispielsweise Bild 500 bis 505. Ohne `--shots` enthält der Bericht nur Messwerte.
- `--layer Vulkan/System/HammLayer.log` liest optional die abschließenden Geräte- und Swapchain-Zähler aus dem passenden, vollständigen Lauf. `report.json` enthält dann `layer` mit den Einzelsitzungen und Summen. Der HTML-Bericht zeigt die zur Ausgabe übergebenen Bilder über das gesamte Protokoll einschließlich Menü, Aufwärmphase und Standbildern. Die Spiel-Übergaben und die zusätzlichen Zwischenbilder werden addiert. `fg_input` ist eine Teilmenge der Spiel-Übergaben. Ausgelassene Zwischenbilder und Effektdurchläufe werden getrennt aufgeführt. Die tatsächlich angezeigte Bildrate bleibt unbekannt. Für jeden Lauf ein separates Layer-Protokoll verwenden.
- `--reference` verweist auf eine zuvor erzeugte `report.json`. Der Vergleich kopiert deren Standbilder mit relativen Namen in das neue Ziel. Beide Berichte müssen unterschiedliche Zielverzeichnisse erhalten. `report.html` lässt sich mit allen Bildern im selben Ordner offline weitergeben.
- `--map` erlaubt einen expliziten Pfad zur Karte, wenn diese vom Protokoll aus nicht im üblichen Ordner `../Maps` liegt. Der Generator prüft Karten- und Bildprüfsummen, wenn sie vorliegen. Abweichungen der Kamera, doppelte Messungen sowie Lücken in den Stichproben führen zum Abbruch. Unterschiedliche Auflösungen und Builds werden im Bericht markiert.
- `frames.csv` enthält eine Zeile pro Intervall. `report.json` enthält Kennzahlen für jede Halle sowie die gesamte Kamerafahrt. `report.html` zeigt Bilder und den Verlauf der Framezeiten auf einer gemeinsamen Skala. Die Graphen bewahren den höchsten Wert pro Zeitsegment.

## Grenzen der Messung

Die Messung verwendet die vom Spiel gelieferten Tick-Intervalle geteilt durch `Level.TimeDilation`. Die Engine kann lange Intervalle begrenzen. Als unabhängige Plausibilitätskontrolle wird die Anzahl der Ticks durch die Dauer laut Systemuhr geteilt. Bei mehr als fünf Prozent Zeitabweichung warnt der Bericht. Das arithmetische Mittel der langsamsten aufgerundeten ein Prozent aller Intervalle ergibt durch Kehrwert den 1-Prozent-Low-Wert. P99 bezeichnet das 99. Perzentil der Framezeiten in Millisekunden. Die Gesamtwerte verwenden alle Einzelintervalle gemeinsam.

Generierte Zwischenbilder und die tatsächliche Ausgabe am Monitor lassen sich aus UnrealScript allein nicht bestimmen. Deshalb sind `generated_fps` und `displayed_fps` in der JSON-Ausgabe leer. Eine Windows-Messung am Präsentationspfad wäre dafür zusätzlich erforderlich. Bei einem Vergleich sollten Bildgröße, Detailgrad, Framelimit, VSync und Profilkonfiguration übereinstimmen. Wenn mindestens ein Viertel der Intervalle zwischen 996 und 1.004 Mikrosekunden liegt, weist der Bericht auf eine mögliche Begrenzung bei 1.000 FPS hin. In diesem Fall `MaxOfflineFrameRate` im passenden Client-Abschnitt des Testprofils überprüfen und bei Bedarf eine höhere Auflösung auf beiden Systemen testen. Für belastbare Zahlen den ersten Durchlauf zum Aufwärmen nutzen und anschließend mindestens drei vollständige Durchläufe gegeneinander prüfen.

## Erneut bauen

```powershell
.\build.ps1 -GameRoot "D:\Spiele\UT2004"
python -B test_route.py
```

Das Skript verwendet eine frische temporäre Kopie des lokalen Compilers und legt ausschließlich das fertige Paket unter `System` neben diesem Dokument ab. Bei Kompilierfehlern bleibt das Arbeitsverzeichnis samt Build-Protokoll zur Diagnose erhalten. Die Python-Tests überprüfen Auswertung, Fehlerfälle und Bildvergleich mit kleinen synthetischen Testprotokollen.
