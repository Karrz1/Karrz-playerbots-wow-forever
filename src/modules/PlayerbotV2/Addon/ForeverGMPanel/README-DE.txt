ForeverGM Panel 1.3.0 — Gamemaster-Fenster für WoW-Forever-Server (ForeverCore)
================================================================================
Credits: Tempritscher        Discord: https://discord.gg/QJBM6tR3E4

Ein großes GM-Fenster mit Seitenleiste, Icons und Live-Vorschau für alle, die einen eigenen
WoW-Forever-Server mit dem ForeverCore-Repack (TrinityCore + PlayerbotV2) betreiben.
In 12 Sprachen: Englisch (US/UK), Deutsch, Spanisch (ES/MX), Französisch, Italienisch,
Koreanisch, Portugiesisch (BR), Russisch, Chinesisch (vereinfacht/traditionell).

INSTALLATION
  1. WoW beenden.
  2. Den Ordner "ForeverGMPanel" nach  ...\_forever_\Interface\AddOns\  kopieren
     (es muss ...\Interface\AddOns\ForeverGMPanel\ForeverGMPanel.toc geben).
     Eine ältere Testversion vorher löschen.
  3. WoW starten. /fgm oder der Knopf an der Minimap öffnet das Fenster.

EINSTELLUNGEN
  Wie beim ForeverBots Panel im Optionsmenü des Spiels:
  Optionen > AddOns > ForeverGM Panel  (oder Zahnrad im Fenster, Rechtsklick auf den
  Minimap-Knopf, /fgm settings). Dort: Sprache, Fenstergröße, Immer im Vordergrund,
  Bestätigungen, Fenster sperren, Minimap-Knopf, Befehle im Chat anzeigen.

GM-RECHTE
  Das Panel schickt nur normale GM-Befehle, genau als hättest du sie selbst getippt.
  Was dein Account darf, entscheidet der Server. Volle Rechte in der Worldserver-Konsole:
      account set seclevel <account> 3 -1
  Beim Einloggen schickt das Panel keinen einzigen Befehl. Nach dem Einloggen oder /reload fragt
  es beim ersten Öffnen oder ersten Befehl einmal Sichtbarkeit und GM-Abzeichen ab (".gm visible",
  ".gm chat" ohne Argument: Das meldet nur den Zustand, umgeschaltet wird nichts).

DIE BEREICHE
  GM-Werkzeuge  GM-Modus, Sichtbar, Fliegen, GM-Abzeichen, alle Cheats als Schalter mit
                Statuslicht, Tempo- und Größenregler, Schnellaktionen (Reparieren,
                Wiederbeleben, Töten, Respawn, Abklingzeiten, Auren entfernen/anzeigen,
                Absitzen, Befreien, Speichern ...)
  Spieler       3D-Ansicht des Ziels. Wirkt auf den Namen im Feld, sonst auf dein Ziel,
                sonst auf dich: Herbeirufen, Hinreisen, Wiederbeleben, Stufen, Gold,
                Umbenennen/Aussehen/Volk/Fraktion, Talente, Einfrieren, Stummschalten
                (Dauer + Grund), Kicken, Bannen (Dauer + Grund), Entbannen.
  Gegenstände   Suche auf dem Server (findet auch eigene Items), Qualitäts- und Typfilter
                (Rüstung, Waffen, Reittiere), Favoriten, zuletzt vergeben. Rüstung und Waffen
                werden live an deinem Charakter anprobiert (drehen, zoomen, ausziehen). Geben an dich / dein Ziel / einen
                Namen, Anzahl oder voller Stapel, per Post senden, "Wer hat ihn?".
  Zauber & Talente  Globale Serversuche und Klassenübersicht. Zauber nach Bestätigung dir selbst
                oder deinem Ziel beibringen. Talente sind durchsuchbar; das Lernen eines Zaubers
                vergibt keine Talentpunkte. Reiter "Berufe": alle Berufe auflisten, für dich oder
                dein Ziel (auch Bots) erlernen, eine Stufe festlegen oder auf 300 bringen, optional
                mit allen Rezepten, oder wieder entfernen.
  Kreaturen     Suche, Favoriten, "In der Nähe". Live-3D-Modell jeder Kreatur. Dauerhaft
                oder vorübergehend spawnen — immer mit Bestätigungsfenster samt 3D-Modell.
                Werkzeuge für den anvisierten NPC: Info, Herkommen, Verschieben, Folgen,
                Stufe, Sagen/Schreien, Verwandeln, Töten, Spawn löschen.
  Objekte       Baumeister: Suche, Favoriten, "In der Nähe". Live-3D-Modell (das Panel fragt
                das Modell im Hintergrund beim Server ab). "In der Welt testen" stellt das
                Objekt 30 Sekunden lang vor dich. Dauerhaft platzieren, danach verschieben,
                in deine Richtung drehen, benutzen, löschen.
  Teleport      Orte des Servers durchsuchen (ein Klick auf einen Treffer fragt vorher
                nach), eigene Lesezeichen mit exakter Position,
                Hauptstädte, Forever-Zonen, Spieler teleportieren.
  Server        Infos, Tickets, Ansagen (Chat / Bildschirm / nur GMs), Neustart und
                Herunterfahren mit Verzögerung, Config neu laden, Weltereignisse starten/beenden.
  Events        Weltevents: Suche, Schnellauswahl der Feste, laufende Events anzeigen; das gewählte
                Event starten, stoppen oder Details zeigen — Starten und Stoppen fragen immer nach.
  Bots          PlayerbotV2-Flotte: Berichte, Weltbevölkerung, alle ein-/ausloggen,
                alle herbeirufen, alle auf eine Stufe setzen.
  Konsole       Beliebiger Befehl, Verlauf, gespeicherte Befehle.

SICHERHEIT
  Gefährliche Befehle (Kicken, Bannen, Töten, Löschen, Neustart ...) und alle Spawns öffnen
  ein Bestätigungsfenster mit dem genauen Befehl. Beides ist in den Optionen abschaltbar.

BEFEHLE
  /fgm                ein-/ausblenden          /fgm settings   Einstellungen
  /fgm items          direkt einen Bereich öffnen (gm, player, items, creatures, objects,
                      teleport, server, bots, console)
  /fgm reset          Fenster in die Mitte     /fgm lang de    Sprache
  /fgm minimap        Minimap-Knopf an/aus     /fgm help       Hilfe
  Tastenbelegung per Makro:  /run ForeverGMPanel_Toggle()

HINWEISE
  * Die Suchen laufen über den Server (.lookup ...): Treffer erscheinen nach einem Moment.
  * Im Kampf blockiert der Client Chat aus Addons: Der Befehl landet dann im Chatfeld,
    einfach Enter drücken.
  * Alle Befehle wurden gegen die Befehlstabellen von ForeverCore geprüft
    (github.com/Karrz1/ForeverCore). Der Tooltip jedes Knopfs zeigt den genauen Befehl.
  * Übersetzungen ohne Muttersprachler-Korrektur: Verbesserungen gern in Locales\*.lua.

UNTERSTÜTZEN
  Meine Addons sind kostenlos und bleiben es auch. Spart dir das Panel Zeit, kannst du mir
  einen Kaffee spendieren: https://www.paypal.com/paypalme/tempritscher
  (auch über den Knopf "Kaffee spendieren" im Panel).
