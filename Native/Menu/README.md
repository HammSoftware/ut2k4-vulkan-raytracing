# Vulkan-Menü für UT2004 3374 Win64

Die fünf neuen Schalter sind anfangs ausgeschaltet. `VULKANMENU LOOK` meldet die Summe der aktiven Werte. Soft bloom hat den Wert 1, Auto exposure 2, Light shafts 4, Frame time graph 8 und HDR output 16. Die zweite Zahl gibt an, ob die Ausgabefläche scRGB unterstützt. Lichtstrahlen benötigen RTGI. Beim Übernehmen speichert der Treiber diese Einstellungen separat in `System\VulkanLook.ini`. Ältere Treiber behalten das bisherige Protokoll.

Das eigenständige UnrealScript-Paket `System\VulkanMenu.u` erweitert die Einstellungen aus Haupt- und Pausenmenü. Die normale Anzeige behält ihre vorhandenen Renderer. Nur wenn sich `VulkanDrv.VulkanRenderDevice` als Klasse von `Engine.RenderDevice` laden lässt, erscheint zusätzlich **Vulkan 0.1.4**. Die Auswahl verwendet weiterhin das normale Wechsel- und Neustartverfahren des Spiels.

Der zusätzliche Reiter **Vulkan** zeigt den Treiberstatus. Die Optionen bleiben gesperrt, bis der native Renderer aktiv ist und die unten beschriebene Statusabfrage gültig beantwortet. Die Erstellung eines Vulkan-Geräts, die Grafikfunktionen und das Speichern aktiver Einstellungen gehören zum nativen Treiber. Dieses Paket enthält ausschließlich Menü und Protokoll. Weder DXVK noch ein eigener Algorithmus zur Frame Generation werden geladen.

Unter **Ray Tracing** schaltet **Ray-traced reflections** die Spiegelungen auf unterstützten Flächen ein und aus. Die Option ist auf kompatibler Hardware standardmäßig aktiv und arbeitet unabhängig von RTGI, RTAO und DLSS. Mit **Apply** übernimmt der Treiber die Auswahl. Der Reiter lädt neu erkannte DLSS-Modi automatisch und behält dabei offene Änderungen an den Effekten bei.

Mit **Reflection bounces** lässt sich bei aktiven Spiegelungen die maximale Zahl der Reflexionen pro Strahl von 1 bis 4 einstellen. Bei 1 ist das erste Spiegelbild sichtbar. Ab 2 kann sich darin eine weitere Fläche spiegeln. Mehr Reflexionen können die Bildrate senken. Der Standardwert ist 2. Beim Abschalten der Spiegelungen bleibt der gewählte Wert gespeichert.

## FPS-Anzeige

`stat fps` schaltet die Spiel-FPS ein und aus. Bei aktiver Frame Generation zeigt die dritte Zeile `gen FPS` die Gesamtrate an. Vulkan zählt die seit dem letzten Spielbild erfolgreich an die Präsentationswarteschlange übergebenen Bilder einschließlich der Zwischenbilder. Die Anzeige aktualisiert sich mit jedem Spielbild. Im Mailbox-Modus können neuere Bilder ältere vor der tatsächlichen Anzeige ersetzen. Der Wert misst daher weder die Monitorfrequenz noch die Eingaberate. `stat fpos` verschiebt die drei Zeilen gemeinsam.

Mit `-SceneCheck Rates` prüft die isolierte Testkopie auf einer GPU mit FG 2× beide Positionen, das Ausblenden und die Rückkehr zur Anzeige ohne Frame Generation. `-SceneCheck Ammo` vergleicht zwölf Munitionsarten und zwei leere Referenzbilder in DM-VulkanLab. Bild 15 zeigt die Raketenkiste von der Seite. `-SceneCheck Seams` prüft die vier Asphaltanschlüsse und die Rundfassade in CTF-Paydor-Alpha-2.

## Lichtquellen am Schreibtisch und Bot-Test

In CTF-Paydor-Alpha-2 verwenden nur die leuchtenden Einsätze des Rechners und die eingeschaltete Bildschirmfläche die Materialien `PDAussen.TowerRGB` und `PDAussen.NulfStart`. Fünf kurze Lichtkegel fassen die Lüfter an Front, Seite und Rückseite zusammen. Zwei weitere Lichtkegel übernehmen die Farben der beiden Bildschirmhälften. Das Spiel meldet die aktiven Quellen in jedem Bild, auch wenn sie knapp außerhalb des Sichtfelds liegen. Beim Wechsel auf `NulfAus` entfallen beide Bildschirmlichter.

`-SceneCheck Furniture -AlphaRoot <Kartenordner>` prüft die Möbel und die Stromabschaltung durch einen Treffer am Tower. Mit `-DisplayFirst` trifft der erste Schuss den Monitor. Der Test vergleicht die Abschaltzeitpunkte beider Lichtgruppen. Die beiden Läufe benötigen die aktuelle Alpha-2 mit dem Möbeltest aus dem benachbarten Kartenprojekt.

`-SceneCheck LabMatch` prüft in DM-VulkanLab den Start als aktiver Spieler mit drei Bots, Waffenwechsel, Schuss und vier Serien kurzlebiger Effekte. Die Testkopie verwendet den isolierten Desktop und Frame Generation 2×.

## Bildzeiten auf CTF-Paydor-Alpha-2

`check_benchmark.ps1 -Reference <alter Ergebnisordner> -Candidate <neuer Ergebnisordner>` vergleicht vorhandene Aufnahmen derselben Kamerareihe ohne Spielstart. Das Skript meldet großflächige Bildänderungen, die bei vertauschten Texturen trotz korrekter Bildzeiten auftreten können. Es prüft jeden achten Pixel in beiden Richtungen. Mehr als fünf Prozent mit über 30 Stufen mittlerer Kanalabweichung oder eine durchschnittliche Abweichung über sechs Stufen erfordern eine Sichtprüfung.

`-Performance -Interiors` prüft die Sichtbarkeit im Wohnzimmer, im Flur und vor dem Haus. Bei Änderungen an Sichtvolumina oder Rendergruppen die Aufnahmen dieser drei Blickpunkte mit dem Ausgangsstand vergleichen. Die Testkopie übernimmt mit `-AlphaRoot` auch `PDSicht.usx`, falls das Paket zur Karte gehört.

`test_menu.ps1 -GameRoot <Spielordner> -StartupDriver <VulkanDrv.dll> -Performance` misst den Blick aus dem Park, die Stadtansicht und eine Kamerafahrt im Park in der isolierten Testkopie. Der zusätzliche Schalter `-Turns` ersetzt diese drei Ansichten durch zwei 360°-Drehungen im Park und an der Straße und schnelle 90°-Blickwechsel an der Brücke. Mit `-AlphaRoot <Kartenordner>` lässt sich ein abweichender Kartenstand samt zugehörigen Mesh-Paketen in der Kopie einsetzen.

Jeder der beiden Durchgänge erfasst pro Ansicht nach 32 Aufwärmbildern 96 aufeinanderfolgende Spielbilder. Mit `-PerformanceFG2` ist Frame Generation 2× aktiv. Die Zeitmessung zählt weiterhin nur Spielbilder. Die Aufnahmen liegen außerhalb der Messintervalle. Unter `Results/Performance-<DLL-Hash>/<Zeitstempel>` enthält `Start.log` die einzelnen Millisekundenwerte in zeitlicher Reihenfolge und `Timing.csv` die Zusammenfassung je Abschnitt. Für Vergleiche die Bildzeiten aus mehreren Läufen zusammenfassen und die Bildzahl durch die gesamte Messzeit teilen. Lange Einzelbilder und die Anzahl der Bilder über 33 ms getrennt ausweisen.

## Einbindung in eine getrennte Testinstallation

1. Spiel und Editor schließen. Die verwendete Spiel-INI sichern und den bisherigen Wert von `GUIController` aufbewahren. Bei einer anderen GUI-Mod zuerst die Kompatibilität der Controller prüfen.
2. `System\VulkanMenu.u` in den Ordner `System` der Testinstallation kopieren. Die bestehende Zeile für den Controller in der aktiven Spiel-INI anpassen.

```ini
[Engine.Engine]
GUIController=VulkanMenu.MenuController
```

3. Der Eintrag für `RenderDevice` bleibt unverändert. Ohne nativen Treiber muss die bisherige Renderer-Auswahl erhalten bleiben und der Vulkan-Reiter den fehlenden Treiber melden.
4. Zum Entfernen bei geschlossenem Spiel den vorherigen Controller wiederherstellen und danach `VulkanMenu.u` entfernen. Bei Standardinstallationen lautet der ursprüngliche Controller `GUI2K4.UT2K4GUIController`. Vor dem separaten Entfernen eines aktiven Grafiktreibers zu einem funktionierenden Renderer zurückwechseln.

Das Menü benötigt weder Serverpaket noch Mutator. Eine bestehende GUI-Mod kann ihren eigenen Controller verwenden. Die Auswahl eines anderen Controllers gilt für die gesamte Oberfläche.

## Befund in den lokal installierten Originalpaketen

Die Quellen wurden mit `UCC batchexport` aus eigenen temporären Kopien von `Engine.u`, `XInterface.u`, `GUI2K4.u` und `Core.u` untersucht.

* `GUI2K4.UT2K4UserMods.LaunchClick` startet eine Mod per Relaunch. Dieser Eintrag öffnet keine Einstellungsseite.
* `UT2K4Tab_DetailSettings.GetComboOptions` erstellt auf Win64 eine feste Liste aus Direct3D 9, Direct3D 11, OpenGL und Anti. Ein zusätzlicher INT-Eintrag allein erweitert diese Liste nicht. `DisplayPanel.InitializeCombos` ruft die Originalmethode auf und ergänzt im Erfolgsfall eine Option mit dem tatsächlichen Klassennamen. `SaveSettings` der Originalklasse ruft `Controller.SetRenderDevice` auf.
* `UT2K4MainMenu` und `UT2K4MidGameMenu` fragen `Controller.GetSettingsPage()` ab. Der abgeleitete Controller verweist auf `OptionsPage`. Diese Klasse erweitert `UT2K4SettingsPageOU` und lässt die anderen sechs Standardreiter und die lokalisierten Beschriftungen intakt.
* Die Schattenauswahl des Originalspiels hat weitere feste Renderer-Prüfungen. Hier werden keine Fähigkeiten des neuen Renderers für diese Altoptionen vorausgesetzt.

## Vertrag mit dem nativen Renderer

`MenuProtocol.h` enthält den unabhängigen C++17-Parser und Antwortformatierer. Im Adapter den ursprünglichen Befehl als `std::string_view`, `std::wstring_view` oder `std::u16string_view` an `utvk::menu::parse` geben. Bei `Action::unrelated` die normale Exec-Verarbeitung fortsetzen. Antworten als einzelne ASCII-Zeile an den Ausgabekanal von `PlayerController.ConsoleCommand` zurückgeben. Alle Protokollversionen verwenden Großschreibung, je ein Leerzeichen und Dezimalzahlen ohne führende Nullen.

| Eingabe | Ausgabe bei Erfolg |
| --- | --- |
| `VULKANMENU LOOK` | `LOOK1 <Maske> <HDR verfügbar>` |
| `VULKANMENU LOOK <Maske>` | `LOOK1 OK` |
| `VULKANMENU STATUS 3` | `VKM3 <VendorID> <Features> <SR> <FG> <RTGI> <RTAO> <Reflections> <Bounces>` |
| `VULKANMENU APPLY 3 <SR> <FG> <RTGI> <RTAO> <Reflections> <Bounces>` | `VKM3 OK` |
| `VULKANMENU STATUS 2` | `VKM2 <VendorID> <Features> <SR> <FG> <RTGI> <RTAO> <Reflections>` |
| `VULKANMENU APPLY 2 <SR> <FG> <RTGI> <RTAO> <Reflections>` | `VKM2 OK` |
| `VULKANMENU STATUS 1` | `VKM1 <VendorID> <Features> <SR> <FG> <RTGI> <RTAO>` |
| `VULKANMENU APPLY 1 <SR> <FG> <RTGI> <RTAO>` | `VKM1 OK` |

Version 3 ergänzt das Pflichtfeld `Bounces` mit einem Wert von 1 bis 4. Die Featuremaske bleibt gegenüber Version 2 unverändert. `APPLY 1` und `APPLY 2` setzen die Reflexionstiefe auf 2. Version 2 unterstützt bereits den Schalter `Reflections`. `STATUS 1` blendet Bit 512 aus. `APPLY 1` aktiviert Spiegelungen bei vorhandener Unterstützung. Antwortet ein älterer Treiber auf `STATUS 3` mit `VKM1 INVALID`, fragt das Menü Version 2 und bei derselben Antwort Version 1 ab. Es sperrt jeweils die fehlenden Einstellungen.

`VendorID` ist die PCI-Herstellerkennung der aktiven GPU in Dezimalform. 4318 steht für NVIDIA, 4098 für AMD und 32902 für Intel. Die Bits 1, 2, 4 und 16 bezeichnen die entsprechenden Modi von DLSS, FSR oder XeSS. AMD und Intel erhalten Bit 32 nur mit verfügbarem FSR Frame Generation. Bits 8 und 64 sind für NVIDIA reserviert. `Features` ist die Summe der freigegebenen Bits. Null bedeutet, dass der Treiber zurzeit keine der Optionen freigibt.

| Bitwert | Funktion | Feld und Wert |
| ---: | --- | --- |
| 1 | Quality | SR 1 |
| 2 | Balanced | SR 2 |
| 4 | Performance | SR 3 |
| 8 | DLSS Ultra Performance | SR 4 |
| 16 | DLAA oder Native AA in nativer Auflösung | SR 5 |
| 32 | NVIDIA oder FSR Frame Generation 2× | FG 2 |
| 64 | NVIDIA Frame Generation 4× | FG 4 |
| 128 | Raytracing Global Illumination | RTGI 1 |
| 256 | Raytracing Ambient Occlusion | RTAO 1 |
| 512 | Ray-traced reflections | Reflections 1 |

Für Frame Generation muss ein temporaler Modus aktiv sein. 2× erzeugt ein Zwischenbild. 4× erfordert NVIDIA NGX mit drei Zwischenbildern. Waffen und HUD werden auf jedes Bild in Ausgabeauflösung gezeichnet.

Für die Schalter und Modi der Tabelle bedeutet 0 „Aus“. Das Feld `Bounces` bleibt auch bei deaktivierten Spiegelungen im Bereich 1 bis 4. In der C++-Integration die SR-Werte ausdrücklich auf die internen Renderer-Modi abbilden. Die Reihenfolge weicht vom internen `utvk::Quality` ab. Unimplementierte Modi bleiben gesperrt.

Vor STATUS und APPLY die aktiven Fähigkeiten für Gerät, Treiber, Präsentationspfad und Auflösung ermitteln. Die VendorID allein schaltet keine Funktion ein. Die jeweilige Laufzeit muss verfügbar sein. Die Freigaben für 2× und 4× sind voneinander unabhängig. Raytracing darf allein für betriebsbereite Pipelines mit passender Hardware gemeldet werden. Ein alternativer Effekt darf das jeweilige Bit nicht setzen.

Der Adapter prüft bei APPLY zusätzlich die gesamte Kombination, aktiviert und speichert sie und liest anschließend die tatsächlich geltenden Einstellungen zurück. Bei Fehlern den letzten gültigen Zustand bewahren. `utvk::menu::reply` liefert nur bei bestätigter Übernahme und passenden aktiven Werten `OK`. Jede Antwort beginnt mit dem Versionskürzel der Anfrage. Die möglichen Fehlerantworten in Version 3 lauten `VKM3 INVALID`, `VKM3 UNAVAILABLE` und `VKM3 ERROR`. Das Menü liest vor und nach APPLY den Status erneut.

## Bauen und prüfen

Im Verzeichnis `Native\Menu` mit Windows PowerShell 5.1 ausführen. Das Skript benötigt eine kompatible Installation als schreibgeschützte Quelle. UCC läuft verborgen aus einer eigenen temporären Kopie. Nur das GUI-Paket landet im Projekt. Das separate Prüfpaket bleibt im temporären Verzeichnis.

```powershell
.\build.ps1 -GameRoot 'D:\Games\UT2004'
```

Der integrierte Commandlet-Test prüft den Menüverweis, die Standardreiter, den fehlenden Treiber, die Syntax, die Herstellerkennung und die Feature-Freigaben. Der separate C++-Test prüft 1.622.016 Kombinationen aller drei Protokollversionen mit zwei Herstellern, allen Masken und gültigen Einstellungswerten sowie zusätzliche ungültige Befehle. Für den C++-Test genügt eine MSVC Developer PowerShell.

```powershell
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /permissive- /Fo:"$env:TEMP\vk_menu_test.obj" /Fe:"$env:TEMP\vk_menu_test.exe" test_protocol.cpp
& "$env:TEMP\vk_menu_test.exe"
```

Diese Prüfungen benötigen weder Spielstart noch eine grafische Oberfläche. Auf der Vorgängerkarte wurde das Menü zusätzlich unter Direct3D 11 auf einem inaktiven Windows-Desktop ohne Ton geöffnet. Die vier bisherigen Renderer blieben erhalten. Ohne VulkanDrv waren beide Auswahllisten, die RTGI- und RTAO-Optionen und die Schaltfläche „Anwenden“ gesperrt. Die Aufnahmen liegen in Results/VulkanRenderers.png und Results/VulkanMenu.png.


## Isolierter Menütest

`test_menu.ps1` legt aus den Originaldateien standardmäßig eine temporäre Kopie ohne VulkanDrv an. Das Skript benötigt Windows, Python 3, UCC, den Patch 3374, das gebaute Menü und die fertige DM-VulkanLab. Die Testkopie verwendet einen eigenen Mutator aus `Smoke/HammRoute`. Alle Spielstarts laufen stumm über `Tools/isolated.py` auf einem inaktiven Desktop. Bei laufendem Spiel oder Editor, fehlender Trennung oder Grafikfehler endet der Test ohne sichtbaren Ersatzstart.

```powershell
.\test_menu.ps1 -GameRoot 'D:\Games\UT2004' -KeepScratch
```

Im Display-Menü prüft der Test die vier Namen, die gewählte Klasse und die Sperre der Vulkan-Funktionen. Er wählt Direct 3D 9, bricht den echten Neustartdialog ab, prüft die wiederhergestellte Auswahl und bestätigt beim zweiten Versuch den Wechsel mit aufgeschobenem Neustart. Anschließend prüft das Skript die gespeicherte Klasse im Abschnitt `[Engine.Engine]` der Test-INI. Mit `-KeepScratch` bleiben die Protokolle und drei Screenshots im ausgegebenen Testordner erhalten. Die Aufnahme des Dialogs liegt unter `Results/RendererRestart.png`.

Ohne nativen Treiber prüft der optionale Schalter `-VerifyRestart` auf Systemen mit Direct3D-9-Unterstützung auf einem inaktiven Desktop einen zweiten Start und den Rückwechsel. Im Test unter Windows lud UT2004 die gewählte D3D9-Klasse beim Folgestart. Deren Initialisierung scheiterte auf diesem Desktop bei `GetDeviceCaps`. Der Rückwechsel blieb deshalb ungeprüft. Der Test erzeugt kein Ersatzmodul und trifft keine Aussage darüber, ob eine konkrete fremde DLL lädt oder absturzfrei arbeitet.

## Test mit nativem VulkanDrv

```powershell
.\test_menu.ps1 -GameRoot 'D:\Games\UT2004' -NativeDriver -VerifyRestart -KeepScratch
```

`-NativeDriver` kopiert den lokalen Build `build\Native\VulkanDrv.dll` in die Testkopie. Der Test startet mit Direct3D 11 und prüft den zusätzlichen Eintrag **Vulkan 0.1.4**. Nach der Abbruchprobe bestätigt er den Wechsel im Spiel mit aufgeschobenem Neustart. Das Skript startet die Kopie über den isolierten Starter erneut und prüft die zuvor im Spiel gewählte Klasse. Es prüft die Antwort auf `VULKANMENU STATUS 2` und vergleicht die Freigabe der fünf Bedienelemente mit der gemeldeten Bitmaske. Falls RTGI und RTAO beide verfügbar und ausgeschaltet sind, aktiviert es beide und schaltet die Spiegelungen aus. Nach **Apply** liest es den Status erneut und kontrolliert die gespeicherten Werte. Danach wählt es wieder Direct3D 11. Mit `-VerifyRestart` folgt ein dritter Start zur Kontrolle von Direct3D 11. Dieser letzte Durchgang wiederholt auch die Auswahl von Vulkan in der temporären INI.

Der zusätzliche Aufruf mit `-StartRenderer Anti -NativeDriver -WithDLSS -VerifyRestart` prüft den Wechsel von Anti über Vulkan zurück zu Anti. Dazu wird die signierte NVIDIA-Laufzeit in die getrennte Spielkopie aufgenommen. Am 28.12.2026 meldete die GeForce RTX 4070 Ti im aktiven Vulkan-Reiter zunächst `VKM1 4318 407 0 0 0 0` und nach dem Anwenden `VKM1 4318 407 1 0 1 1`. Quality, RTGI und RTAO waren aktiv. Die INI wurde gespeichert. Der Test prüft die DLSS-Auswertung im Log. `Results/NativeMenuTests.txt` protokolliert den dabei geprüften Build. Die Neustartschaltfläche wird wegen der Desktop-Trennung nicht direkt betätigt.

Mit `-NativeDriver -WithDLSS -Travel` prüft der Test den Wechsel von DM-VulkanLab nach DM-Rankin und die Fenstergrößen 1920 × 1080, 1280 × 720 und 1600 × 900. Diese Variante kompiliert den Testmutator aus `Smoke/Travel.uc`. Die Klassen für Testabläufe werden nur in der Kopie verwendet.

## Waffenmarkierungen in CTF-Paydor-Alpha-2

`-SceneCheck Fireflies` prüft die goldenen Partikel an 20 Waffenbasen, am Redeemer und am Waffenlager. Der Test hebt eine Link Gun auf und wartet auf ihr Wiedererscheinen. Die sechs Aufnahmen unter `Results/Fireflies-*` zeigen die Brücke, einen Innenraum, den leeren und den wieder belegten Sockel, das Waffenlager und den Redeemer. Der GPU-Test `probe.exe Distance` misst den Lichtschein getrennt von den Originalpartikeln. Die Zusatzbeleuchtung beträgt nach beiden Reduktionen 15 % des Ausgangswerts.

### Wasser und Schatten

`-SceneCheck Foundry` erzeugt 22 Aufnahmen unter `Results/Foundry-*`. Die ersten beiden zeigen das Feuer auf DM-Inferno. Die Paare 3–8 zeigen die Tanks und den Lüftungskanal auf DM-Compressed, 9–16 das Abwasser, den Kanal und die Metallwände auf DM-Corrugation. In jedem Paar sind die Reflexionen zuerst ein- und dann ausgeschaltet. Auf DM-DE-Ironic folgen fünf Standorte im Gang. Bild 22 wiederholt die Kameraposition von Bild 17. Die Kameradaten stehen unter `FOUNDRY_TEST shot` in `Start.log`.

`-SceneCheck Held` prüft in sieben Aufnahmen die Bio Rifle im Leerlauf, beim Aufladen, im Flug und beim Auftreffen des Schleims. Danach folgen der Raketenwerfer und die Lightning Gun bei zwei Beleuchtungsrichtungen. Alle Bilder liegen unter `Results/Held-*`.

`-SceneCheck Sweep` misst auf DM-Compressed, DM-Corrugation, CTF-December, CTF-Face3, CTF-Lostfaith, CTF-Orbital2 und CTF-Smote jeweils zwei volle Drehungen von einem festen Standort. Jede Zeile `SWEEP_TEST turn` in `Start.log` enthält die 240 Zeitabstände in Millisekunden. Die Spieluhr hat Millisekundenauflösung. Die 20 Aufnahmen entstehen außerhalb der Messungen. Bilder 4 und 5 sowie 9 und 10 zeigen denselben Blick mit und ohne Raytracing-Reflexionen. Für Zeitvergleiche `UTVK_TRACE` ungesetzt lassen und den Cache-Zustand beachten.

`-SceneCheck Sparks` zeigt auf DM-VulkanLab in 17 Aufnahmen die Lightning Gun während eines Schusses, den Schild, die Bio Rifle, die Shock Rifle, die Ansicht von hinten und vier Waffensockel. Für die letzten vier Bilder dreht sich die Kamera am selben Ort, bis die Bio-Munition links aus dem Bild wandert. Der Lichtschein am Boden sollte dabei sichtbar bleiben.

`-SceneCheck Water` fährt in der isolierten Arbeitskopie vier Originalkarten an. Er schreibt 24 Aufnahmen unter `Results/Water-*`. Position, Blickrichtung und Profil stehen pro Aufnahme in `Start.log` unter `WATER_TEST shot`. Bei den Wasserpaaren ist die Raytracing-Spiegelung jeweils zuerst aktiv und dann deaktiviert.

* 1–7 zeigen das Becken, die Halle aus zwei Blickwinkeln und die rote Flagge auf CTF-Avaris.
* 8–12 zeigen die Bio-Munition, das Wasser am roten Kristall und den Rückblick auf den Hang auf CTF-Lostfaith.
* 13–20 zeigen die Brücke, den Eiskanal und zwei Innenräume auf CTF-AbsoluteZero. Die Kamera dreht sich für die Paare 13/14, 17/18 und 19/20 jeweils um einen festen Punkt. Bewegte Rauchpartikel und Pickups können die Helligkeit zwischen Aufnahmen verändern.
* 21–24 zeigen das flache Becken zwischen den Sphinxen auf CTF-1on1-Joust.

`probe.exe World` prüft Reflexionsfarbe, Durchsicht, die Begrenzung der Lichtmuster auf untergetauchte Flächen und den ursprünglichen Mischmodus bei deaktivierten Reflexionen. `probe.exe Distance` prüft außerdem die Richtung der Lichtkegel und die unveränderte Helligkeit beim Ein- und Ausblenden eines beleuchteten Objekts.

```powershell
Set-Location Native\Menu
.\test_menu.ps1 -GameRoot 'D:\Games\UT2004' -StartupDriver ..\..\build\Native\VulkanDrv.dll -AlphaRoot ..\..\..\CTF-Paydor -SceneCheck Fireflies
```

## Kartenvorschau und Beschilderung in DM-VulkanLab

Beide Tests starten in der isolierten Kopie auf CTF-Paydor-Alpha-2. `Preview` liest den Eintrag für DM-VulkanLab über den Kartenbrowser, prüft den Titel „Vulkan Lab“, die englische Beschreibung und den Verweis auf `DM-VulkanLab.VulkanLabPreview`. Vor dem Kartenwechsel nimmt der Test das Vorschaubild samt Beschreibung auf.

`LabSign` wechselt zuerst nach DM-VulkanLab. Die ersten zehn Aufnahmen zeigen die Schilder, die Spiegelwand, die Ausrüstung und zwei Testfiguren hinter der Kamera im Spiegel. Bild 11 zeigt die gespiegelte Link Gun samt Sockel, Nachbarwaffe und Munition. Bild 12 zeigt den Schild. In Bild 13 blendet der Test die Link Gun aus, in Bild 14 wieder ein und dreht sie um 90 Grad. Sockel und Beleuchtung bleiben an Ort und Stelle. Bild 15 zeigt die Übersicht. Für die Aufnahmen 16 und 17 versetzt der Test das Gesundheitskreuz und Double Damage aus den Nebenräumen in die Spiegelkammer. Bild 18 zeigt das Super Shield.

Der Test prüft die Zahl der aktiven Pickups und ihrer Klassen sowie den Grafikmodus. Die Aufnahmen liegen in `Results\LabSign-*` und verwenden 1920 × 1200, DLSS Quality, RTGI, RTAO und vier Reflexionsstufen. `check_pickups.ps1` prüft die Silhouetten und Farben in festen Bildbereichen. Es lässt sich auch direkt mit dem Aufnahmeverzeichnis aufrufen. Die Lesbarkeit der Schilder und die übrigen Spiegelbilder müssen visuell geprüft werden.

`Showcase` erfasst 14 Ansichten auf den Originalkarten. Die Route zeigt den Sand auf Face3, Wasser auf Albatross und Grendelkeep, Käfiglampen, ein Sprungpad auf Crash und die Röhrenmonitore und Blitze auf Asbestos. Die Bilder mit ein- und ausgeschalteten Reflexionen liegen in `Results\Showcase-*`.

```powershell
Set-Location Native\Menu
.\test_menu.ps1 -GameRoot 'D:\Games\UT2004' -StartupDriver ..\..\build\Native\VulkanDrv.dll -SceneCheck Preview
.\test_menu.ps1 -GameRoot 'D:\Games\UT2004' -StartupDriver ..\..\build\Native\VulkanDrv.dll -SceneCheck LabSign
.\test_menu.ps1 -GameRoot 'D:\Games\UT2004' -StartupDriver ..\..\build\Native\VulkanDrv.dll -SceneCheck Showcase
```

## Lichtrauschen in DM-VulkanLab

Der Test benötigt den isolierten Desktop-Starter aus dem benachbarten CTF-Paydor-Projekt. Bei laufendem Spiel oder fehlender Desktop-Trennung entfällt der Test.

```powershell
Set-Location Native\Menu
.\test_menu.ps1 -GameRoot 'D:\Games\UT2004' -StartupDriver ..\..\build\Native\VulkanDrv.dll -AlphaRoot ..\..\..\CTF-Paydor -SceneCheck Noise
.\check_noise.ps1 (Get-ChildItem ..\..\Results\Noise-*\* -Directory).FullName | Format-Table -AutoSize
```

Der Lauf erfasst 28 Bilder bei 1920 × 1200 mit DLSS Quality und ohne Frame Generation. Die Kamera blickt zuerst auf den Neonpfosten und dann auf die Materialwand. Der Ablauf wiederholt sich mit ausgeschaltetem Raytracing. Pro Ansicht misst der Auswerter die zeitliche Streuung der Helligkeit über vier Standbilder für einzelne Pixel und für 8 × 8 Pixel große Flächen. Alle Werte beziehen sich auf die Skala von 0 bis 255. `SpatialRMS` vergleicht benachbarte Flächen und erfasst auch Texturdetails. `PanRMS` vergleicht das Bild in der Mitte der Fahrt mit dem Mittelwert der Standbilder bei derselben Kameraposition. Auch die Animation der Materialwand kann diese Werte beeinflussen.

## Wasser, Fahrzeuglicht und Obelisk

Der isolierte Durchlauf verwendet dieselbe getrennte Arbeitskopie wie die Kartentour. Er legt unter `Results\Detail-<Treiberhash>\<Zeit>` die 28 Aufnahmen, die Kamerapositionen und `Lighting.txt` ab.

```powershell
Set-Location Native\Menu
$detail = @{GameRoot='D:\Games\UT2004'; StartupDriver='..\..\build\Native\VulkanDrv.dll'; SceneCheck='Detail'}
.\test_menu.ps1 @detail -DetailFG2 -DetailSpawn
```

Die Bilder 1 bis 10 zeigen die fünf Flüssigkeitsflächen auf DM-Icetomb und das Eis am Ufer. Bild 2 liegt jenseits der ursprünglichen Sichtgrenze von 1.300 Einheiten. Die Bilder 11 bis 18 zeigen die Artillerie auf ONS-Adara, 19 bis 26 das Geschütz. Die Kamera bleibt pro Serie fest. Ohne `-DetailSpawn` wartet die Kamera acht Sekunden, bis der blaue Effekt abgelaufen ist. `-DetailFG2` prüft im Protokoll, ob die GPU Zwischenbilder erzeugt hat. Die PNG-Dateien stammen aus den vom Spiel gerenderten Bildern.

Für jede der vier festen Messflächen steht in `Lighting.txt` die mittlere Helligkeit je Bild, berechnet als (R + 2G + B) / 4. Bei einer Spanne von mehr als drei Stufen auf der Skala von 0 bis 255 schlägt die Prüfung fehl. `-BenchmarkMenu` erlaubt Messungen mit einem älteren Menüpaket und dokumentiert dabei auch größere Abweichungen. Die Bilder 27 und 28 zeigen den Innenhof und den Sockel auf DM-DE-Osiris2. Der CPU-Test in `StreamTests/bsp.cpp` prüft zusätzlich die Schattenprojektion anhand der geladenen Geometrie und aller fünf Sonnen.

`-DetailReference` versucht zusätzlich zehn Bilder von IceTomb mit dem lokal vorhandenen 64-Bit-Direct3D-Treiber auf einem inaktiven Desktop. Bei fehlgeschlagener Grafikinitialisierung entfällt der Vergleich. Die Vulkan-Bilder bleiben erhalten.

### Sprungpads, Scheinwerfer und Laser

`-SceneCheck Pads` nutzt die gleiche Testumgebung und schreibt 26 Bilder unter `Results\Pads-<Treiberhash>\<Zeit>`. Mit `-AlphaRoot` stammen die Alpha-2-Karte und die gelben Flugbahnpunkte aus der angegebenen Projektkopie. Der Test misst die Lichtschwankung an der oberen Liftlampe und ihrer Projektion auf DM-Gael über vier Aufnahmen pro Pixel. Auf ONS-Adara schaltet der Test die Scheinwerfer eines stehenden Scorpions ein. Die Messung prüft die Maske der Pfütze und kontrolliert, ob der Lichtkegel auf der Straße erhalten bleibt. Hinzu kommen das rote Licht unter dem Gitter, die gelbe Flugbahn auf dem Dach und die Farbe der Link Gun in DM-VulkanLab.

`-SceneCheck Room` nimmt 26 Bilder in einer getrennten Spielkopie auf. In Alpha-2 prüft es Sprungpads, Zäune, Teppich und die Straßenkante. Die Glasplatte der Kommode muss in der Mitte und abseits der Diagonale getroffen werden. Nach dem Bruch muss die Kollision verschwinden. Auf ONS-Adara prüft der Test mit Scorpion und Hellbender die Zahl aktiver Lichtkegel und die Helligkeitsänderung am Boden. In DM-VulkanLab folgen zwei Ansichten des Wasserbeckens und sechs Bilder des Translocators. `Lighting.txt` enthält die mittlere Schwankung einzelner Bildpunkte auf Wand und Boden. Die Auswertung schlägt oberhalb von drei Helligkeitsstufen fehl. Die Option `-AlphaRoot` erwartet Karte, PDWohnung, PDZaun, PD6GeoBlick und PaydorAlphaY im Projektverzeichnis.

`-SceneCheck Contact` prüft den Glastisch in Alpha-2 bei 1920 × 1200 mit fünf Kombinationen aus RTGI, RTAO und Reflexionen. `check_contact.ps1` misst die schmalen Linien auf dem Teppich getrennt vom weichen Schatten am Tischfuß. Anschließend prüft der Test die vier Blumentöpfe auf Treffer, drei Bruch-Effekte und das Entfernen von Kollision und Kontaktschatten. Bei einer Testkopie über `-AlphaRoot` das zugehörige `PDAbend.usx` mitgeben.

`-SceneCheck Court` erstellt sechs Aufnahmen des Hofs am Erker. Elf Kollisionsabfragen prüfen die Höhe der Kiesfläche, die schmalen Fugen, das Holzfeld und die Abdeckung am Garagentor. Bei `-AlphaRoot` muss die zur Karte gehörende `PDAussen.usx` vorliegen.

`-SceneCheck Skin` verwendet in der isolierten Testkopie die Figur „Paydor mit Hut“. Drei Aufnahmen zeigen den Badspiegel aus der Ich-Perspektive. Der Test prüft die beiden Teamtexturen, die tatsächlich verwendeten 512 × 512 Pixel für Kopf und Körper und die Sichtbarkeit im Nahbild. Für Vergleichsaufnahmen mit älteren Fassungen kann bei beiden Tests das dazugehörige `VulkanMenu.u` über `-BenchmarkMenu` gewählt werden.

## Rundgang durch die installierten Karten

`tour.py --plan` liest nur die Kartendateien. Der vollständige Test setzt eine installierte CTF-Paydor-Alpha-2, ein geschlossenes Spiel und den isolierten Starter aus dem benachbarten CTF-Paydor-Projekt voraus. Er kopiert Texturen und Static Meshes für die native Raytracing-Szene einmal pro Lauf. UT2004 startet ausschließlich über `ut-isolated.py` auf einem inaktiven Desktop. Bei fehlender Trennung oder Grafikinitialisierung stoppt die gesamte Route.

```powershell
Set-Location Native\Menu
$game = 'D:\Games\UT2004'
python.exe -B .\tour.py --game $game --plan
$tour = @{GameRoot=$game; StartupDriver='..\..\build\Native\VulkanDrv.dll'; SceneCheck='Tour'}
.\test_menu.ps1 @tour -TourBatchSize 10
```

Mit `-TourMaps 'DM-Gael,ONS-Adara'` lässt sich die Auswahl eingrenzen. Für jeden eindeutigen SHA-256-Hash entstehen zwei Bilder bei 1920 × 1200, DLSS Quality, RTGI, RTAO, vier Reflexionsstufen und ausgeschalteter Frame Generation. Ein Schwenk von 1,3 Sekunden liefert eine kurze FPS-Stichprobe. Die Route wählt möglichst freie Blickrichtungen an Spielerstarts oder Navigationspunkten. Für ONS-Adara verwendet sie zwei feste Ansichten am Wasser. Filme, Beispielkarten und automatisch gespeicherte Editorstände laufen einzeln. Einige dieser Pakete haben keine spielbare Kameraposition.

Unter `Results\Tour-<Treiberhash>\<Zeit>` erscheint nach jedem Block ein aktualisiertes `Tour.csv`. Die Unterordner enthalten die Aufnahmen, die Route, die Start- und Renderprotokolle sowie `Warnings.txt`. Das Ergebnis `OK` bestätigt zwei zuordenbare PNG-Dateien und einen abgeschlossenen Schwenk. Die Sichtprüfung der Grafik steht dann noch aus. `Duplicate` verweist auf die bytegleiche Karte in `SameAs`.

Zum Fortsetzen den ausgegebenen Ergebnisordner mit `-TourResume` an denselben Aufruf übergeben. Erneut erfasst werden nur fehlgeschlagene oder ausstehende Karten und Karten mit fehlenden Bildern. Treiber, Menü, Route und Karten müssen weiterhin denselben Hash haben.

Die Tour prüft das Rendering ohne Bots. CTF und Onslaught laufen im jeweiligen Spielmodus, die anderen Karten in Deathmatch. Für die Laderäume gibt es zwei Ausnahmen in der Testkopie. `Entry.ut2` wird bytegleich unter dem Namen `TourEntryCopy.ut2` geladen, weil die Engine den Namen `Entry` reserviert. Auf `NoIntro` verschiebt der Testmutator den automatischen Menüwechsel bis nach den Aufnahmen. Auf `DM-Paydor` umgeht die Zuschaueransicht einen Fehler beim Platzieren der Spielfigur.

## Waffen und Schatten

```powershell
.\test_menu.ps1 -GameRoot 'D:\Games\UT2004' -WeaponsDriver ..\..\build\Native\VulkanDrv.dll -WeaponVulkanOnly -Weapons4K
```

Der Test misst den Strahl der Link Gun, die Brandspur einer Rakete und das Einschussloch des Sturmgewehrs in DM-VulkanLab. Er speichert zusätzlich ein Bild des Schattens einer Spielfigur. Ohne `-Weapons4K` läuft der Test in 1920 × 1080, mit dem Schalter in 3840 × 2160. Der Zusatz `-WithDLSS` aktiviert für diesen Durchlauf DLAA, RTGI und RTAO. Die Messwerte und Aufnahmen liegen unter `Results\Weapons-*`.
