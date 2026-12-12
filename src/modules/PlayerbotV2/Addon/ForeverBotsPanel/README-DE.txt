ForeverBots Panel — README
=========================
Version 2.11.0 · WoW Forever / PlayerbotV2
Autor: Tempritscher · Discord: https://discord.gg/QJBM6tR3E4

WAS DAS ADDON MACHT
-------------------
ForeverBots Panel bietet ein großes Steuerungsfenster und eine kompakte Mini-Leiste für deine PlayerbotV2-Gruppe.
Enthalten sind Gruppenbefehle, Steuerung einzelner Bots, Raid-Taktiken und -Markierungen, Questfortschritt,
Ausrüstung und Taschen der Bots, gespeicherte Bots und Twinks. Das Addon nutzt die normalen ForeverBots-Befehle;
es ersetzt nicht das Servermodul.

FOREVERBOTS REMOTE (NEU IN 2.11.0)
----------------------------------
Läuft auf dem Server ForeverBots Remote, bekommt das Bot-Fenster den Reiter Inventar und drei neue Bereiche in der
Seitenleiste: Ausrüstung (alle deine Bots, auch Twinks, mit Itemlevel, Haltbarkeit und ihren Taschen), Berufe (Rezepte,
was ein Bot jetzt herstellen kann, wer die Reagenzien hat, Herstellungsaufträge) und Camp (Camp-Features, Vorräte und
Abenteuer vorbereiten). Jede Aktion prüft der Server; ohne Remote meldet das Panel, dass die Funktion aus ist.

IM TESTPAKET
--------------
Unter Meine Bots → Inventar zeigt „Angelegt“ die Ausrüstung des gewählten Bots. „Ausrüstung“ öffnet den Vergleich aller aktiven Bots einschließlich Twinks. „Reparatur nötig“ zeigt Bots mit höchstens 25 Prozent Haltbarkeit.

Im Bot-Fenster unter „Makros“ (auch /fbp keys) findest du die Befehle mit Icon und Tastenzuweisung.
Suche nach Befehlsnamen oder Chatbefehlen und filtere nach Kategorie, belegten Tasten oder Favoriten.
Die Pfeile tauschen benachbarte Favoriten. Die Belegung bleibt am jeweiligen Platz.
Mit Mausrad oder Schieber blätterst du. Klicke auf „Makro“ und lege es auf deine Aktionsleiste.

Ziehe Mini- und Favoritenleiste am Griff auseinander. Am gold markierten Rand rasten sie wieder ein.
Rechtsklick auf den jeweiligen Griff dreht die Leiste. Vorhandene Favoriten bleiben erhalten.

Unter Bot-Fenster → Bot-Rekrutierung (auch /fbp hire) findest du Klassen, Rollen, Ausrüstung und Gruppenaktionen.
Das Panel liest den Anheuerstatus vom Server, zeigt Preise im Chat und bietet die persönliche Umschaltung an,
wenn der Realm sie erlaubt. Verträge schließt du beim Rekrutierer im Spiel.

INSTALLATION
------------
1. Kopiere den vollständigen Ordner ForeverBotsPanel nach:
   <WoW-Ordner>\_forever_\Interface\AddOns\ForeverBotsPanel
2. Entferne alte Ordner FBPanelEN / FBPanel, damit keine Slash-Befehle doppelt registriert sind.
3. Starte das Spiel neu oder gib /reload ein. Bei einer veralteten Addon-Meldung aktiviere „Veraltete Addons laden“.
4. Öffne das Panel mit /fbp. Der Server muss PlayerbotV2 ausführen; ForeverBots wird empfohlen.

SPRACHEN
--------
Unterstützt werden Englisch (US/UK), Deutsch, Spanisch (Spanien/Mexiko), Französisch, Italienisch, Koreanisch,
Brasilianisches Portugiesisch, Russisch sowie vereinfachtes und traditionelles Chinesisch. Die Sprache stellst du
unter Optionen → AddOns → ForeverBots Panel ein oder mit /fbp lang <code> (en, gb, de, es, mx, fr, it, br, ru, ko,
cn, tw). Beschriftungen und Hilfetexte werden übersetzt; Befehle wie follow, pull und sell junk bleiben in der vom
PlayerbotV2-Server erwarteten Befehlssprache.

SCHNELLSTART
------------
Orders steuert die ganze Gruppe. Bot sendet Befehle per Whisper an deinen anvisierten Bot. Team enthält Gruppenwerkzeuge
und öffnet das ausführliche Botfenster. Die Mini-Leiste bietet fünf Kategorien und bis zu zwölf Favoriten; mit Rechtsklick
heftest du einen Befehl an. Das Botfenster zeigt Ausrüstung, Quests, Gruppenquestfortschritt und Twinks deines Accounts.

Die Anleitung GUIDE-DE.txt erklärt Tabs, Buttons, Einstellungen und Chatbefehle im Detail. Die Einstellungen findest du
unter Optionen → AddOns → ForeverBots Panel oder über den Minimap-Button.

Credits und Lizenzen: Aus ForeverBots übernommene Komponenten bleiben unter GPL-2.0. Details stehen in der Anleitung
und in den Quellcode-Kopfzeilen.
