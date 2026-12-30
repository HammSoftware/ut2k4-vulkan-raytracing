# DM-VulkanLab

Das Level ist eine eigenständige Deathmatch-Karte für UT2004. Über den Mittelgang erreicht man alle sechs Stationen zu Fuß. Wie CTF-Paydor-Alpha-2 verweist die Karte mit der Eigenschaft `Song="CTF-Orbital-Outpost"` auf den lokal installierten Titel. Das Kartenpaket enthält keine Audiodatei. Eine optionale [Kamerafahrt](../Route/README.md) erzeugt für jede Station ein Referenzbild und eine Messreihe.

Sobald Karte und Materialpaket installiert sind, öffnet **Launch Lab** in der Zeile **Test map** das Level direkt. Der Launcher startet ein lokales DeathMatch gegen drei Bots. Du spielst auch bei aktiviertem Zuschauermodus mit deinem gewählten Charakter. Deine Grafikeinstellungen bleiben erhalten. **Launch game** öffnet weiterhin das normale Spiel.

## Dateien

| Projektdatei | Ziel im Testverzeichnis |
|---|---|
| `DM-VulkanLab.ut2` | `Maps/DM-VulkanLab.ut2` |
| `HammLabMaterials.utx` | `Textures/HammLabMaterials.utx` |
| `DM-VulkanLab.ucl` | `System/DM-VulkanLab.ucl` |

Die Karte benötigt das Materialpaket und die Standardpakete von UT2004. Die UCL-Datei aktualisiert den Eintrag für `DM-VulkanLab` in der Deathmatch-Kartenauswahl. Alle drei Dateien gemeinsam aktualisieren. Das Materialpaket behält seinen bisherigen Namen und enthält 21 eigene Texturen mit Mipmaps. Bei einer verwalteten Installation ersetzt der Installer die bisherige Karte `DM-HammLab` und ihren verwalteten Menüeintrag.

## Hamm Software im Labor

An beiden Enden des Mittelgangs und über dem Spiegel in Raum 02 steht der Schriftzug aus je 51 halbfesten Brushes. Die Metallflächen, die leuchtenden Einsätze und der animierte Steg im H verwenden unterschiedliche Materialien. Drei zusätzliche Leuchten werfen Schatten hinter die Buchstaben. Der Generator setzt die Schriftzüge nach den Raumwänden ein, damit ihre Kanten keine zusätzlichen Schnitte in die Spiegelfläche legen.

Die beiden englischen Tafeln im Mittelgang erklären die Installation mit Vulkan for UT2K4 und den Weg zu den Vulkan-Einstellungen. Sie nennen [Hamm Software](https://www.hamm-software.com/) und das [GitHub-Projekt](https://github.com/HammSoftware/ut2k4-vulkan-raytracing). Die selbstleuchtende Textur `SetupGuide` bleibt mit den Standardtreibern lesbar. `verify.py` prüft die Lage der Tafeln und vergleicht alle Pixel der größten Texturstufe mit der Ausgabe von `hammtiles.py`.

## Vorschau in der Kartenauswahl

Das Vorschaubild und die englische Beschreibung für ein bis sechs Spieler liegen direkt in der Karte. Das Spiel liest dafür `LevelSummary` vor dem Laden des Levels aus. `LevelInfo0` und `LevelSummary` verweisen auf dieselbe eingebettete Textur `DM-VulkanLab.VulkanLabPreview`. Die Beschreibung stammt aus `DESCRIPTION` in [preview.py](preview.py).

Die Vorschau von 0.1.0 zeigt Xan und Gorge mit den Originalmodellen und Animationen von UT2004. Die erste Einstellung von `ReleaseLab.uc` zeigt das Duell und sein Spiegelbild. Die Aufnahme liegt im [Git-Repository](https://github.com/HammSoftware/ut2k4-vulkan-raytracing/blob/v0.1.0/docs/screenshots/lab-duel.png). Der mittige Ausschnitt beginnt in Zeile 120.

Eine einzelne Originalaufnahme aus dem Spiel lässt sich direkt in die gebaute Karte übernehmen. Im Verzeichnis `Benchmark/Map` setzt du `$foto` auf den Pfad zur PNG-Datei. Der zweite Aufruf vergleicht die Aufnahme, [Preview.bmp](Preview.bmp) und alle acht eingebetteten Mipmap-Stufen ohne Schreibzugriff.

```powershell
$foto = '..\..\docs\screenshots\lab-duel.png'
python -B preview.py --frame $foto
python -B preview.py --frame $foto --verify-only
```

Das Skript liest nicht verschachtelte 8-Bit-PNGs in RGB oder deckendem RGBA. Bei 1920 × 1200 Pixeln verwendet es die Zeilen 120 bis 1079. Mit `--top 0` bis `--top 240` lässt sich der 1920 × 960 Pixel große Ausschnitt verschieben. Gib bei der Prüfung denselben Wert an. Bilder im Format 2:1 von 1024 × 512 bis 8192 × 4096 Pixeln bleiben vollständig im Bild. Bei 1024 × 512 übernimmt das Skript die RGB-Werte pixelgenau. Größere Bilder verkleinert es über flächengewichtete Mittelwerte. Für eine spätere Wiederholung bewahre die Originalaufnahme mit der ausgegebenen SHA-256-Prüfsumme und dem Ausschnitt auf.

Mit `--frame` prüft das Skript die neue Vorschau und die Karte vor dem Ersetzen. Es aktualisiert die unkomprimierte 24-Bit-Datei `Preview.bmp`, den Vorschauexport und die Paketkennung der UT2. Alle Objektindizes, Speicherorte, Navigationsdaten und die UCL bleiben erhalten. Für Netzwerkspiele müssen alle Teilnehmer dieselbe Kartenfassung verwenden.

`python -B preview.py --verify-only` prüft den vorhandenen Stand ohne Originalaufnahme. `python -B preview.py` übernimmt eine bereits vorhandene `Preview.bmp` mit 1024 × 512 Pixeln und positiver Höhe und erzeugt auch den UCL-Eintrag neu. Derselbe Einbettungsschritt läuft beim vollständigen Kartenbau.

Der aktuelle Eintrag enthält `ScreenShot=DM-VulkanLab.VulkanLabPreview` und `Description=DM-VulkanLab.LevelSummary.Description`. Für die Prüfung einer Installation akzeptiert `verify.py` die Pfade der UT2, UTX und UCL in dieser Reihenfolge.

## Stationen

| Station | Was sich beim Vergleich beobachten lässt |
|---|---|
| 01 LIGHT | Farbige Beleuchtung, Helligkeitsverlauf auf einer weißen Kugel, dunkle Bereiche hinter den Trennwänden |
| 02 MIRROR | Planarer Wandspiegel, räumliche Verschiebung der Spiegelbilder bei Kamerabewegung, seitliche Glasscheiben und ein flaches Wasserbecken |
| 03 SHADOW | Abschattung an Kisten, Treppenelementen und dicht gestaffelten Lamellen |
| 04 RANGE | Lange Sichtlinie mit Bäumen, 1.024 einzelnen Kristallobjekten und einer Zieltafel am Ende |
| 05 MOTION | Kantenstabilität des Rotors, Spiegelbild der Rotorblätter und Leuchtlamellen im Wasser |
| 06 SURFACE | Gitter, animierte Schmelze, kreideweiße Vergleichsfläche, Glas, Metall, Graustufen und feine Linien |

Der Ausgangszustand nutzt UT2004-Lichtberechnung und klassische Materialien. Beim Vergleich von GI, AO oder Rekonstruktionsverfahren die tatsächlich aktive Renderer-Einstellung und die verwendete Auflösung dokumentieren. Alle sechs Kameras müssen für den Bildvergleich gleich positioniert sein. Zeitabhängige Shader können sich zwischen den Aufnahmen unterscheiden.

## Waffen, Munition und Power-ups

Auf den erhöhten Seitenstreifen direkt an jedem Raumeingang stehen drei Waffen. Die passenden Munitionspakete liegen jeweils 136 Einheiten weiter in Richtung der Rückwand. Die Mitte bleibt für den Spielerstart und die Kamerafahrt frei.

| Station | Waffen | Zusätzliche Pickups |
|---|---|---|
| 01 LIGHT | Assault Rifle, Bio Rifle, Shield Gun | Health Pack, Health Vial, Adrenalin |
| 02 MIRROR | Link Gun, Shock Rifle, Translocator | Shield Pack, Health Vial, Adrenalin |
| 03 SHADOW | Rocket Launcher, Flak Cannon, Grenade Launcher | Double Damage, Adrenalin |
| 04 RANGE | Redeemer, Target Painter, Ion Painter | Super Health, Health Vial, Adrenalin |
| 05 MOTION | Minigun, Mine Layer, AVRiL | Super Shield, Adrenalin |
| 06 SURFACE | Lightning Gun, Sniper Rifle, Super Shock Rifle | Health Vial, Adrenalin |

Die 18 Waffen decken die regulären tragbaren UT2004-Waffen mit eigenem Pickup ab. Fahrzeugwaffen, die Ballkanone aus Bombing Run und reine Mutatorvarianten ohne eigenes Pickup gehören nicht dazu. Die Lightning Gun heißt intern `XWeapons.SniperRifle`, das klassische Scharfschützengewehr `UTClassic.ClassicSniperRifle`. Die Karte nutzt außerdem die Standardpakete `XGame`, `XPickups`, `Onslaught` und `OnslaughtFull`.

Es gibt zwölf unterschiedliche Munitionspakete. Die Packung für das Assault Rifle liefert 50 Schuss und vier Granaten. Shield Gun und Translocator laden selbstständig nach. Die Super Shock Rifle verbraucht keine Munition. Redeemer und beide Painter haben je einen Schuss pro Aufnahme. Sie stehen auf drei passenden `UDamageCharger`-Sockeln mit expliziter Pickup-Klasse und deaktivierter Startverzögerung. Nach der Aufnahme gilt die jeweilige Respawn-Zeit des Spiels.

Für beide Painter eignet sich der freie Mittelstreifen im hinteren Teil von Station 04. Auf den Boden zwischen den Leuchten zielen. Dort sitzt die Ionenkanone in 5.800 Einheiten Höhe und die Decke bei 6.144 Einheiten. Der Target Painter benötigt mindestens 5.000 freie Einheiten über der Markierung und horizontal Platz für den Bomber. Die übrigen Räume sind für diesen Angriff zu niedrig.

## Laufwege für Bots

Das Wegenetz der ausgelieferten Karte verbindet die sechs Spielerstarts, 46 Inventarmarker und 85 Wegpunkte über 503 gerichtete Laufwege. Die Bots können die Waffen und Power-ups von jedem Startplatz aus zu Fuß erreichen. Zusätzliche Zugänge führen auf beiden Seiten des Mittelgangs von Raum zu Raum. In LIGHT und SHADOW führen Wege hinter die Aufbauten, in SURFACE hinter die Materialproben. In MIRROR verläuft der Weg zwischen den Säulen. In MOTION gibt es einen Weg durch das flache Becken und einen Rückweg außen um das Rotorgehäuse. In RANGE führt eine zweite Spur zur Zieltafel.

[navigation.py](navigation.py) definiert die 61 zusätzlichen Wegpunkte und 102 Verbindungen für beide Laufrichtungen. Um die frühere, bereits beleuchtete Karte mit 76 Navigationszielen ohne Editor zu ergänzen, im Ordner `Benchmark/Map` ausführen

```powershell
python -B navigation.py
python -B verify.py
```

Der erste Befehl bearbeitet nur `DM-VulkanLab.ut2` und prüft das Ergebnis vor dem Ersetzen der Datei. Auf der aktuellen Karte wiederholt er nur die Prüfung. Für einen vollständigen Neubau verwendet `generate.py` dieselben Positionen. Der Editor bestimmt die direkten Verbindungen bei `PATHS DEFINE` selbst, daher kann ihre Anzahl nach einem Neubau abweichen.

`verify.py` prüft die aktive Actor-Liste, die Navigationsliste und die Wegverweise der einzelnen Ziele. Es verfolgt in beiden Richtungen nur begehbare Verbindungen mit Platz für eine Spielfigur und prüft die Zuordnung aller Inventarmarker. Für die zusätzlichen Wege kontrolliert es Boden und freien Raum im gebauten BSP mit 48 Einheiten Radius und 80 Einheiten halber Höhe. Die begehbaren Kanten im flachen Becken und auf den Podesten sind höchstens 24 Einheiten hoch. Ob Bots unter Beschuss Deckung suchen oder einem Gegner folgen, lässt sich erst im Spiel beurteilen.

## Spiegel prüfen

Die Wand in Station 02 trägt eine massive Tafel. Ihre Vorderseite liegt bei Y = 1780 und reicht von X = −528 bis +528 und von Z = 48 bis 540. Der Vulkan-Treiber berechnet das Spiegelbild durch reflektierte Strahlen gegen die Geometrie der Welt. Die Karte enthält keine zweite Kamera. Auf Renderern ohne diese Funktion bleibt die dunkle Metalloberfläche `HammLabMaterials.RayMirror` sichtbar.

Für einen direkten Vergleich im Nahbereich bei 90° Sichtfeld die Kamera bei X = 0, Y = 1720 und Z = 100 waagerecht nach +Y richten. An der Farbtafel lassen sich die Auflösung und die Stabilität der feinen Linien beurteilen.

Vor dem Spiegel stehen zwei unterschiedlich hohe Säulen mit einem orangefarbenen und drei grünen Leuchtstreifen. Die Farbtafel über dem Zugang hängt **hinter** der Kamera. Am Startpunkt der Station sollten im Spiegel beide Säulen und die Farbtafel auftauchen. Beim seitlichen Gehen verschieben sich die nahen Säulen schneller als ihre Spiegelbilder. Die Farbtafel im Spiegel bewegt sich nochmals langsamer. Mit aktivierten Reflexionen und passendem Vulkan-Menü sind auch die eigene Spielfigur, der Rotor und der Strahl der Link Gun im Spiegel sichtbar. Die beiden Glasscheiben und die Wasseroberfläche spiegeln die Säulen je nach Blickwinkel unterschiedlich stark.

Bei aktivierten Decals und Projektoren hinterlässt ein Raketentreffer eine Brandspur direkt auf dem Spiegel. Die Spur bleibt beim seitlichen Gehen an der Einschlagstelle. Die Spiegelfläche nimmt Treffer vor dem dahinterliegenden Kollisionsvolumen an.

`verify.py` kontrolliert die Ausrichtung, Position und Materialzuordnung der Spiegelfläche sowie das Kollisionsvolumen. Alte Pakete mit der früheren Spiegelkamera fallen durch die Prüfung. Ob der gewählte Grafiktreiber den reflektierten Blick korrekt zeichnet, zeigt erst die Aufnahme aus dem Spiel.

## Rotor und Wasser in Station 05

Der Rotor dreht sich als `Engine.Mover` um die Y-Achse. Das Originalmodell `ShiptechHardware.Miscellaneous.Miscfan01CS` liefert die Flügel für Treffer und Spielerkollisionen. Die Zwischenräume bleiben frei, die leuchtende Nabe besitzt eine eigene Kollision. Der Tag `HammRotor` ermöglicht der Kamerafahrt weiterhin das Zurücksetzen auf eine feste Drehstellung.

Vor dem Rotor liegt ein begehbares, 640 × 576 Einheiten großes Becken mit sechs leuchtenden Tiefenmarken. Der Boden liegt bei Z = −20, die Wasseroberfläche bei Z = −5. Die niedrige Einfassung lässt sich zu Fuß überqueren. Der Mittelgang und die Waffenplätze bleiben frei. Das Wasser ist zu flach zum Schwimmen.

Die Karte verwendet `Engine.FluidSurfaceInfo` mit einem quadratischen Gitter aus 42 × 38 Punkten und 72 Simulationsschritten pro Sekunde. Zwei `FluidSurfaceOscillator` regen die Oberfläche mit 0,44 und 0,61 Hz über Radien von 96 und 112 Einheiten an. Die zufälligen Einzelimpulse sind deaktiviert. Der Renderer erkennt die Wasserfläche am Material `SC_Water.SC_WaterShader1` und der Position der Oberfläche. Mit aktivierten Reflexionen spiegelt das bewegte Wasser die Geometrie im Raum. Ohne diese Option bleibt der animierte UT2004-Shader aktiv. Das Material ist bereits Teil der Standardinstallation.

Für den Blick auf die Spiegelung die Kamera bei (105, −790, 115) auf (0, −1410, 15) richten. Von (−260, −1060, 85) mit Blick auf (65, −1570, 60) sieht man das Becken schräg von der Seite. `verify.py` prüft das Fluidgitter, die Materialzuordnung und die Fläche des eingelassenen Bodens unter Berücksichtigung der sechs Leuchtmarken.

## Reproduktion unter Windows

Ab dem Verzeichnis `Benchmark/Map`, mit Python 3.9 oder höher und einer eigenen UT2004-Installation mit 3374-Editor:

```powershell
python -B rebuild.py 'D:\Games\UT2004'
python -B verify.py
```

`verify.py` liest offline die Import- und Exporttabellen und prüft neben den Laufwegen Materialien, Metadaten und die Positionen der Pickups aus [loadout.py](loadout.py).

`rebuild.py` legt eine temporäre Kopie an und erzeugt die TGA-Dateien und die T3D-Quelle. UCC importiert die Texturen über `LabTiles.uc` und `materials.txt` in ein gemeinsames UE2-Paket. Der Editor lädt das fertige Paket und baut die Karte über `build.txt`. UCC und Editor laufen auf geprüften inaktiven Windows-Desktops. Ein bereits laufendes UT2004 oder UnrealEd verhindert den Start. UnrealEd verwendet standardmäßig die D3D9-Systembibliothek. Falls die Editoransicht auf einem separaten Desktop scheitert, kann mit `--dxvk` explizit eine lokale x64-D3D9-Bibliothek für die temporäre Editor-Kopie angegeben werden. Der Installer enthält keine solche Datei.

Nach erfolgreicher Prüfung ersetzt das Skript die Ausgabedateien in diesem Projektordner. Die temporäre Kopie bleibt zur Diagnose im ausgegebenen Arbeitsverzeichnis. Während der BSP-Optimierung hat der 3374-Editor `Node side limit reached` protokolliert. Bei Änderungen deshalb besonders auf sichtbare Fugen achten. Die Geometrie und die Platzierung der Objekte sind durch den Generator festgelegt. Binäre Paketkennungen und interne Editor-IDs können bei einem neuen Build abweichen.

Wer nur die T3D-Quelle, Makros und Texturen erzeugen möchte, ruft `generate.py` aus einem leeren Ausgabeordner auf. Dafür wird kein Spiel gestartet.
