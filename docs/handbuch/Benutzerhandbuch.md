<!--
  Benutzerhandbuch von evolution-groupwise als Markdown zum Bearbeiten.
  Quelle für das PDF bleibt Benutzerhandbuch.html; Claude überträgt die
  Änderungen dorthin. Menünamen stehen in `Backticks`, **fett** und *kursiv*
  wie gewohnt, Hinweiskästen als Zitat (> ...), Bilder als ![Beschreibung](Datei.png)
  (die Beschreibung wird zur Bildunterschrift). Das Inhaltsverzeichnis
  entsteht automatisch aus den Überschriften.
-->

# evolution-groupwise

Benutzerhandbuch

GroupWise-Postfächer in Evolution: E-Mail, Adressbücher, Kalender, Aufgaben und Notizen über die SOAP-Schnittstelle des GroupWise Post Office Agent.

Version 1.3.1 · Dezember 2026 bond Software Entwicklung GmbH Lizenz: GNU Lesser General Public License 2.1 oder neuer

# 1 Überblick

evolution-groupwise bindet GroupWise-Postfächer direkt in das E-Mail- und Groupware-Programm **Evolution** ein. Es spricht mit dem GroupWise Post Office Agent (POA) über dessen SOAP-Schnittstelle, also auf dem gleichen Weg wie GroupWise Web. Ein zusätzlicher Dienst oder Umweg über IMAP ist nicht nötig.

Mit einer einzigen Anmeldung stehen zur Verfügung:

- **E-Mail**: alle Ordner des Postfachs, lesen und schreiben, verschieben, kopieren, löschen, Entwürfe, Senden über GroupWise – die Empfänger erhalten eine echte GroupWise-Nachricht.

- **Adressbücher**: das GroupWise-Adressbuch (nur lesen), „Häufige Kontakte“ und die persönlichen Adressbücher (lesen und schreiben), mit Autovervollständigung beim Schreiben.

- **Kalender**: Termine, ganztägige Termine, Serien, Erinnerungen, Besprechungen mit Einladungen und Antworten, Frei/Belegt-Suche; die eigenen Unterkalender, Proxy-Kalender und für Sie freigegebene Kalender als eigene Kalender.

- **Proxy-Zugriff**: Postfächer anderer Benutzer, die Ihnen Proxy-Rechte gegeben haben, als eigene Konten neben Ihrem – Mail, Kalender, Aufgaben, Notizen und Adressbücher, lesen und in deren Namen schreiben; und die Verwaltung, wer auf Ihr eigenes Postfach zugreifen darf.

- **Aufgaben und Notizen** aus dem GroupWise-Kalender.

- **Kategorien** von GroupWise als Beschriftungen (E-Mail) und Kategorien (Kalender).

## Begriffe: GroupWise und Evolution

Evolution und der GroupWise-Client nennen dieselben Dinge teils verschieden – und das Wort „Termin“ bedeutet im Deutschen in beiden etwas anderes (im Englischen heißt die Besprechung in beiden „Meeting“). Die Tabelle stellt die Bezeichnungen gegenüber; in Klammern die englischen, wie sie in englisch eingestellten Programmen stehen.

| Evolution | GroupWise-Client | Was es ist |
|---|---|---|
| Termin (Appointment) | Persönlicher Termin (Personal Appointment) | Eintrag nur im eigenen Kalender, ohne Teilnehmer |
| Besprechung (Meeting) | Termin (Meeting) | Termin mit Teilnehmern, der als Einladung gesendet wird |
| Ganztagstermin (All Day Appointment); im Editor die Option `Ganztägiger Termin` | Option `Ganztägiges Ereignis` (All Day Event) beim Anlegen eines Termins, persönlich oder mit Teilnehmern | Termin ohne Uhrzeit, über ganze Tage. GroupWise zeigt ein ganztägiges Ereignis als „frei“, sodass an dem Tag weitere Termine ohne Konflikt möglich sind (die Messe über drei Tage und die Termine auf der Messe). Evolution macht sonst jeden Termin „beschäftigt“; in einem GroupWise-Kalender ist ein neuer Ganztagstermin wie im GroupWise-Client von vornherein frei. Mit `Optionen → Zeit als beschäftigt anzeigen` im Editor ändern Sie das; es kommt in GroupWise als „frei“ oder „beschäftigt“ an, und umgekehrt. |
| Aufgabe (Task) | Persönlicher Job (Personal Task) | Aufgabe nur für sich selbst |
| Zugewiesene Aufgabe (Assigned Task) | Job (Task) | Aufgabe, die an andere gesendet wird |
| Notiz (Memo) | Persönliche Notiz (Personal Reminder) | Notiz an einem Tag, nur für sich selbst |
| Gemeinsame Notiz (Shared Memo) | Notiz (Reminder) | Notiz an einem Tag, die an andere gesendet wird |
| – | Haftnotiz (Sticky Note) | Persönliche Notiz ohne Datum; in Evolution gibt es dafür keine Entsprechung |
| E-Mail-Nachricht (Mail Message) | Mail | Nachricht |
| Telefonnachricht (Phone Message) | Telefonnachricht (Phone Message), „Während Sie weg waren“ (While You Were Out) und die persönliche Telefonnachricht | Nachricht mit zusätzlichen Feldern für Anrufer, Firma, Telefonnummer und Ankreuzfeldern (hat angerufen, bitte zurückrufen, dringend …). Evolution zeigt eine empfangene als Nachricht; die Felder stehen als eigener Absatz über dem Nachrichtentext. Geschrieben wird sie mit `Datei → Neu → Telefonnachricht` ([4.2](#mail-telefon)). |
| GroupWise-Sendeoptionen (Knopf im Nachrichtenfenster, Menü Optionen) | Sendeoptionen (Send Options) | Privat, Klassifizierung, Antwort angefordert, Verfallsdatum, verzögerte Zustellung und mehr für eine Nachricht ([4.2](#mail-sendeoptionen)) |
| Aufgaben (Tasks), die Ansicht | Jobliste (Tasklist) | Liste der offenen Aufgaben; die GroupWise-Jobliste enthält zusätzlich Nachrichten, die Sie zur Nachverfolgung markiert haben |
| Organisator (Organizer) | Absender (From) | Wer eine Besprechung ansetzt |
| Teilnehmer (Attendees) | Empfänger: An, Kopie (CC), Blindkopie (BC) | Wer eingeladen ist; Evolution unterscheidet stattdessen erforderliche und optionale Teilnehmer |
| Beschriftung (Label) bei E-Mail, Kategorie (Category) im Kalender | Kategorie (Category) | Farbige Kennzeichnung |
| Suchordner (Search Folder) | Suchergebnisordner (Find Results Folder) | Ordner, der das Ergebnis einer gespeicherten Suche zeigt |

In diesem Handbuch stehen die Bezeichnungen von Evolution; wo es der Klarheit dient, ist die von GroupWise dazu genannt.

## Voraussetzungen

| Komponente | Anforderung |
|---|---|
| Evolution und evolution-data-server | 3.52 oder neuer (z. B. openSUSE Leap 16, openSUSE Tumbleweed, Ubuntu 24.04, aktuelles Fedora). Die Funktion „Wiederherstellen“ im Papierkorb benötigt Evolution 3.56. |
| GroupWise | Post Office Agent mit aktiver SOAP-Schnittstelle (Standardport 7191); entwickelt und getestet mit GroupWise 26.2. |
| Zugangsdaten | GroupWise-Benutzer-ID und Passwort. |

# 2 Installation

## Installation aus einem Paket

Für openSUSE und Fedora gibt es RPM-Pakete, für Debian und Ubuntu ein .deb-Paket. Installieren Sie das Paket mit der Paketverwaltung Ihres Systems, zum Beispiel unter openSUSE:

```
sudo zypper install ./evolution-groupwise-1.3.1-0.x86_64.rpm \
                    ./evolution-groupwise-lang-1.3.1-0.noarch.rpm
```

oder unter Debian/Ubuntu:

```
sudo apt install ./evolution-groupwise_1.3.1_amd64.deb
```

Das Paket `evolution-groupwise-lang` enthält die deutsche Übersetzung (zurzeit; weitere Sprachen folgen). Starten Sie danach Evolution und die Hintergrunddienste neu, am einfachsten durch Ab- und Anmelden oder mit:

```
evolution --force-shutdown
```

## Installation als Flatpak

Auf jeder Distribution läuft die Flatpak-Fassung. Sie ist eine Erweiterung für das Evolution von [Flathub](https://flathub.org/apps/org.gnome.Evolution): Evolution selbst kommt von Flathub und wird dort aktualisiert; die Erweiterung liegt als Datei `evolution-groupwise-1.3.1.flatpak` beim Release. Installieren Sie beides für Ihren Benutzer, zuerst Evolution, dann die Erweiterung:

```
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user flathub org.gnome.Evolution
flatpak install --user ./evolution-groupwise-1.3.1.flatpak
```

Starten Sie dann Evolution aus dem Anwendungsmenü oder mit `flatpak run org.gnome.Evolution`. Entfernen lässt sich die Erweiterung mit `flatpak uninstall --user org.gnome.Evolution.Extension.evolution-groupwise`.

Gegenüber der Installation aus einem Paket gibt es drei Unterschiede:

- **Eigene Daten.** Evolution im Flatpak hat seine Konten und Daten für sich, unter `~/.var/app/org.gnome.Evolution`; Konten richten Sie dort neu ein. Ein Evolution aus der Distribution kann daneben installiert bleiben. Verwenden Sie dasselbe GroupWise-Konto aber nicht in beiden zugleich mit der Kontooption „Den Server alle … Sekunden nach Änderungen im Postfach fragen“: Beide gelten als derselbe Rechner und nähmen sich gegenseitig die Änderungen weg (siehe „Mehrere Rechner am selben Postfach“ in Kapitel 3).

**Firewall.** Aus dem Flatpak heraus kann Evolution die Firewall des Rechners nicht ändern. Kommen die Sofort-Meldungen des Servers nicht an (Kontooption „Der Server meldet Änderungen sofort“), nennt Evolution die Befehle dafür, statt den Port selbst zu öffnen; `Kopieren` legt sie in die Zwischenablage. Am einfachsten öffnen Sie ihn mit dem Skript `evolution-groupwise-open-port.sh`, das ebenfalls beim Release liegt, in einem Terminal des Rechners (nicht im Flatpak); es kennt firewalld (openSUSE, Fedora) und ufw (Ubuntu, Debian) und fragt mit `sudo` nach Ihrem Passwort:

```
sh evolution-groupwise-open-port.sh            # Port 5221
sh evolution-groupwise-open-port.sh 5300       # ein anderer Port
sh evolution-groupwise-open-port.sh --close    # Port wieder schließen
```

- **Passende Evolution-Version.** Die Erweiterung ist für die Evolution-Version gebaut, die Flathub beim Release anbietet (zurzeit 3.62). Wechselt Flathub zu einer neuen Hauptversion, installieren Sie die Erweiterung aus dem nächsten Release von evolution-groupwise neu.

## Aus den Quellen bauen

Für Entwickler und zum Testen lässt sich das Modul mit CMake bauen und ohne Administratorrechte in das Heimatverzeichnis installieren. Die Befehle dafür stehen in der Datei `README.de.md` der Quellen. Eine solche Entwicklerinstallation muss vor der Installation eines Pakets wieder entfernt werden, sonst lädt Evolution jedes Modul doppelt.

# 3 Konto einrichten

1. Wählen Sie in Evolution `Datei → Neu → E-Mail-Konto`.

2. Geben Sie Ihren Namen und Ihre E-Mail-Adresse ein.

3. Wählen Sie als Servertyp **GroupWise**. Server, Port (7191) und Benutzername werden aus der E-Mail-Adresse vorbelegt: aus *benutzer@firma.de* wird der Benutzer *benutzer* auf dem Server *mail.firma.de*. Korrigieren Sie die Werte, wenn Ihre GroupWise-Benutzer-ID oder der POA anders heißen.

4. Schließen Sie den Assistenten ab und geben Sie beim ersten Verbinden Ihr Passwort ein. Evolution kann es im Schlüsselbund speichern.

![Kontoassistent, Seite „Abrufen von E-Mails“](Kontoassistent.png)

Eine Seite für den Postausgang gibt es nicht: Nachrichten werden über GroupWise selbst versendet. Das Konto erscheint anschließend in der E-Mail-Ansicht, und seine Adressbücher, Kalender, Aufgaben- und Notizlisten stehen unter der Überschrift des Kontos in den jeweiligen Ansichten.

## Zertifikat des POA

Ob der POA eine verschlüsselte Verbindung (SSL/TLS) verlangt, stellt Evolution selbst fest, bevor es das Passwort sendet; das Passwort geht nie unverschlüsselt über das Netz, wenn der POA SSL verlangt. Das Konto merkt sich SSL dann dauerhaft. Ist der POA nicht erreichbar (unterwegs ohne VPN), meldet Evolution das nach etwa zehn Sekunden und arbeitet offline weiter ([4.7](#mail-offline)).

GroupWise stellt die Zertifikate seiner Agenten meist mit einer eigenen, internen Zertifizierungsstelle (CA) aus, der Linux zunächst nicht vertraut. Evolution fragt deshalb beim ersten Verbinden, wie der GroupWise-Client auch, ob es dem Zertifikat des POA vertrauen soll. Prüfen Sie die angezeigten Angaben und wählen Sie `Dauerhaft akzeptieren`; die Zustimmung gilt für das ganze Konto mit seinen Kalendern und Adressbüchern. Wird das Zertifikat des POA später erneuert, fragt Evolution einmal neu – ebenfalls wie der GroupWise-Client.

Das Zertifikat muss auf den Namen ausgestellt sein, unter dem Sie den POA ansprechen (zum Beispiel *mail.example.com*); sonst lehnt Evolution die Verbindung trotz Zustimmung als unsicher ab. Stammt es von einer öffentlichen CA und fehlt nur das Zwischenzertifikat, holt Evolution dieses selbst nach und fragt nicht.

> **Für Administratoren:** Ist die CA des GroupWise-Systems bekannt, entfällt auch die Rückfrage nach einer Erneuerung. Legen Sie die CA-Datei (PEM)

- > für alle Benutzer eines Rechners nach `/etc/pki/trust/anchors/` (openSUSE) bzw. `/usr/local/share/ca-certificates/` (Debian/Ubuntu) und führen Sie `sudo update-ca-certificates` aus, oder

- > nur für einen Benutzer nach `~/.config/evolution-groupwise/ca/`.

> Der POA liefert die CA nicht mit, wohl aber der GroupWise-Administrationsdienst (Port 9710) in seiner Zertifikatskette. Vergleichen Sie vor dem Einsetzen den Fingerabdruck mit dem in der GroupWise-Administration:

```
openssl s_client -connect mail.example.com:9710 -showcerts </dev/null 2>/dev/null \
  | awk '/BEGIN CERT/{n++} n==2{print} /END CERT/ && n==2{exit}' > groupwise-ca.pem
openssl x509 -in groupwise-ca.pem -noout -subject -fingerprint -sha256
```

## Kontooptionen

Unter `Bearbeiten → Einstellungen → E-Mail-Konten → Bearbeiten` finden Sie:

| Option | Bedeutung |
|---|---|
| Den Server alle … Sekunden nach Änderungen fragen | GroupWise notiert auf Wunsch, was im Postfach geschieht: neue, gelesene, verschobene und gelöschte Nachrichten. Mit dieser Option fragt Evolution diese Liste im eingestellten Abstand ab (Vorgabe 60 Sekunden, mindestens 15) und gleicht nur die betroffenen Ordner ab. Neue Nachrichten und alles, was Sie im GroupWise-Client oder am Mobilgerät tun, erscheinen dann innerhalb dieses Abstands statt erst beim nächsten Abruf des ganzen Kontos; die Abfrage selbst ist klein. Besonders bei Proxy-Konten spart das Zeit. Der gewohnte Abruf bleibt zusätzlich bestehen. Die Option gilt auch für **Kalender, Aufgaben und Notizen** des Kontos: Termine, die Sie im GroupWise-Client oder am Mobilgerät anlegen, ändern oder löschen, und eingehende Einladungen erscheinen ebenso schnell statt erst beim nächsten Abgleich der Kalender (alle 15 Minuten) – solange Evolution läuft. Aus, solange Sie es nicht einschalten; schalten Sie es wieder aus, entfernt Evolution die Notizen aus dem Postfach. Ihre Proxy-Konten (Abschnitt 4.8) übernehmen diese Einstellung von Ihrem eigenen Konto, auch den Abstand: Sie stellen sie nur dort ein. |
| Der Server meldet Änderungen sofort an Port … | Zusätzlich zur Abfrage oben: GroupWise meldet sich von selbst bei Evolution, sobald im Postfach etwas geschieht; neue Nachrichten erscheinen dann nach ein bis zwei Sekunden. Dazu baut der GroupWise-Server (POA) eine Verbindung *zu Ihrem Rechner* auf, an den angegebenen TCP-Port (Vorgabe 5221). Das funktioniert nur, wenn der Server Ihren Rechner erreicht – im Firmennetz, nicht hinter einem Heimrouter –, und wenn die Firewall Ihres Rechners den Port hereinlässt. Stellt Evolution fest, dass die Meldungen nicht ankommen, fragt es, ob es den Port in der Firewall öffnen soll (`Port öffnen`, `Nicht jetzt`, `Nicht mehr fragen`); das System fragt dafür nach dem Administrator-Passwort. Im Flatpak kann Evolution die Firewall nicht ändern und nennt stattdessen die Befehle dafür (siehe [Installation als Flatpak](#flatpak)). Ohne ankommende Meldungen gilt einfach der Abstand der Abfrage oben. Nach dem Einschalten oder Ändern einer der beiden Optionen dauert es einige Minuten, bis der Server auch Nachrichten von außen und Aktionen im GroupWise-Client sofort meldet. Nur zusammen mit der Abfrage wählbar; aus, solange Sie es nicht einschalten. Auch diese Einstellung übernehmen Ihre Proxy-Konten. Ob die Meldungen ankommen, zeigt und prüft die Registerkarte [Benachrichtigung](#benachrichtigung) der GroupWise-Einstellungen. |
| Filter und Junk-Prüfung auf neue Nachrichten in der Mailbox anwenden | Evolutions eigene Filterregeln und die Junk-Erkennung laufen über neu eingegangene Nachrichten. Dafür lädt Evolution jede neue Nachricht vollständig; deshalb ist die Option ausgeschaltet, solange Sie sie nicht brauchen. |
| Ordnerinhalte für den Offline-Betrieb lokal kopieren | Nachrichten werden vorab heruntergeladen, damit sie auch ohne Verbindung lesbar sind. |
| Schreibgeschützt: nie etwas auf dem Server ändern | Evolution liest nur. Gelesen-Status, Verschieben, Löschen und Senden werden nicht auf den Server übertragen – nützlich zum Ausprobieren. |
| Regeln für Starten und Beenden beim Start und Ende von Evolution ausführen | Siehe Abschnitt „Regeln“: Evolution lässt GroupWise die Regeln mit dem Ereignis *Starten* bzw. *Beenden* ausführen. Aus, solange Sie es nicht einschalten. |
| Regeln für das Öffnen und Schließen von Ordnern ausführen | Ebenso für die Ereignisse *Ordner öffnen* und *Ordner schließen*. |

![Konteneditor, Seite „Empfangsoptionen“](Kontooptionen.png)

> **Mehrere Rechner am selben Postfach:** Für die Abfrage der Änderungen legt Evolution im Postfach einen Merkzettel an, der zu genau einem Rechner gehört; sein Name enthält eine Kennung des Rechners (aus der Maschinen-ID des Systems) und Ihren Anmeldenamen. Greifen Sie von zwei Rechnern auf dasselbe Postfach zu, hat jeder seinen eigenen – das funktioniert. Problematisch sind **geklonte Rechner** (kopierte virtuelle Maschinen, ausgerollte Images): Sie haben dieselbe Maschinen-ID und nehmen sich gegenseitig die Änderungen weg, sodass sie bei jedem nur zum Teil ankommen; auch die Sofort-Meldung geht dann nur an einen von beiden. Geben Sie einem geklonten Rechner eine neue Maschinen-ID. Schalten Sie dazu vorher die Option in Evolution aus (dann entfernt Evolution den alten Merkzettel aus dem Postfach), setzen Sie als Administrator die Maschinen-ID neu, starten Sie den Rechner neu und schalten Sie die Option wieder ein:

```
sudo rm -f /etc/machine-id /var/lib/dbus/machine-id
sudo systemd-machine-id-setup
```

> Die Maschinen-ID verwenden auch andere Teile des Systems; setzen Sie sie am besten gleich nach dem Klonen neu, noch bevor Sie Evolution einrichten.

## GroupWise-Einstellungen

Einstellungen, die der GroupWise-Server selbst für Ihr Postfach hält, bearbeiten Sie im Fenster **GroupWise-Einstellungen**: Klicken Sie in der Ordnerliste mit der rechten Maustaste auf den Namen des GroupWise-Kontos und wählen Sie `GroupWise-Einstellungen …`. Das Fenster liest die Einstellungen beim Öffnen vom Server und schreibt Ihre Änderungen mit `OK` zurück; sie gelten dann für alle Programme, auch für den GroupWise-Client und GroupWise Web. Es hat die Registerkarten **Abwesenheit**, **Regeln** (siehe unten), **Junkmail** (siehe Abschnitt 4.5), **Signaturen** (siehe Abschnitt 4.2), **Proxy-Konten** (siehe Abschnitt 4.8), **Proxy-Zugriff**, **Postfach und Passwort**, **Benachrichtigung** und **Filr** (alle vier siehe unten). Im GroupWise-Client finden Sie dieselben Einstellungen im Menü *Werkzeuge*.

Bei einem Proxy-Konto (Abschnitt 4.8) zeigt `GroupWise-Einstellungen …` die Abwesenheit und die Junk-Mail-Einstellungen des anderen Postfachs. Das setzt voraus, dass der andere Benutzer Ihnen das Proxy-Recht „Einstellungen, Regeln und Ordner ändern“ gegeben hat; sonst meldet das Fenster dies. Die Registerkarten „Proxy-Konten“ und „Proxy-Zugriff“ gibt es dort nicht.

## Abwesenheit

Die Registerkarte **Abwesenheit** entspricht der Abwesenheitsregel des GroupWise-Clients:

![GroupWise-Einstellungen, Registerkarte Abwesenheit](Einstellungen-Abwesenheit.png)

- **Meine Abwesenheitsregel einschalten** – solange die Regel eingeschaltet ist (und der Zeitraum läuft, falls einer gesetzt ist), beantwortet GroupWise eingehende Mail automatisch, jeden Sender nur einmal.

- **Nur in diesem Zeitraum** – von und bis zu einem Tag (**Ganze Tage**) oder zu einer Uhrzeit. GroupWise trägt für den Zeitraum einen Termin mit dem Status *Abwesend* in Ihren Kalender ein und entfernt ihn wieder, wenn Sie die Regel ausschalten. Nach dem Ende des Zeitraums antwortet GroupWise nicht mehr, auch wenn die Regel eingeschaltet bleibt.

- **Antwort** – Betreff und Text der automatischen Antwort; der Betreff erscheint in Klammern hinter dem Betreff der ursprünglichen Nachricht. Wahlweise wird die Nachricht des Senders in die Antwort aufgenommen.

- **Externe Benutzer** – ob auch Sendern außerhalb des GroupWise-Systems geantwortet wird, allen oder nur Ihren Kontakten, mit einem eigenen Betreff und Text (der Text der Registerkarte „Antwort“ gilt für sie nicht).

## Regeln

Die Registerkarte **Regeln** entspricht *Werkzeuge → Regeln* im GroupWise-Client. GroupWise führt die Regeln selbst aus, für alle Programme, in der Reihenfolge der Liste.

![GroupWise-Einstellungen, Registerkarte Regeln](Einstellungen-Regeln.png)

- **Liste**: das Häkchen *Aktiv* schaltet eine Regel ein oder aus; `Nach oben` und `Nach unten` ändern die Reihenfolge; `Neu …`, `Bearbeiten …` (oder Doppelklick), `Kopieren` und `Entfernen` wie gewohnt. Alle Änderungen überträgt Evolution mit `OK` an GroupWise.

- `Ausführen …` lässt GroupWise die gespeicherte Regel sofort auf die Objekte Ihres Postfachs anwenden (nach einer Rückfrage), zum Beispiel eine benutzeraktivierte Regel.

Der **Regel-Editor** hat nicht ganz den Umfang des GroupWise-Clients, ist dafür aber deutlich einfacher zu bedienen und sollte im Alltag ausreichen:

![Der Regel-Editor](Regel-Editor.png)

- **Ereignis**: *Neues Objekt* (mit den Quellen Empfangen, Gesendet, Persönlich, Entwurf), *Abgelegtes Objekt*, *Ordner öffnen*, *Ordner schließen* (jeweils für einen Ordner oder jeden), *Erledigtes Objekt*, *Starten*, *Beenden* und *Benutzeraktiviert*.

- **Objekttypen**: Mail, Telefonnachricht, Termin, Aufgabe, Erinnerungsnotiz; für Termine auch, ob die Regel nur ohne oder nur bei einem Terminkonflikt greift.

**Bedingungen**: beliebig viele, verknüpft mit „Alle Bedingungen müssen zutreffen (und)“ oder „Eine Bedingung muss zutreffen (oder)“ (eine Ebene, ohne verschachtelte Gruppen). Die Felder heißen wie im GroupWise-Client:

   - Texte (enthält, enthält nicht, beginnt mit, entspricht, ist nicht): Von, An, CC, Betreff, Mein Betreff, Nachricht, Ort, Anlagen, Anmerkung, Aufgegeben von, Konto, Name, Firma und Telefonnummer des Anrufers;

   - Datumsangaben, verglichen mit heute plus einer Anzahl Tage (z. B. „vor heute plus −3“ = älter als drei Tage): Erstellt, Zugestellt, Angefangen, Ende, Erledigen bis, In Auftrag gegeben am, Abschlussdatum;

   - Zahlen (=, ≠, >, ≥, <, ≤): Größe, % abgeschlossen, Jobpriorität; Jobkategorie (ein Buchstabe);

   - Zähler versendeter Objekte – Akzeptierte, Beantwortete, Erledigte, Gelöschte, Geöffnete Anzahl, Empfänger gesamt – mit einer Zahl oder mit einem anderen Zähler (plus einem Zuschlag), etwa „Erledigte Anzahl = Feld Empfänger gesamt“: alle Empfänger haben die Aufgabe erledigt;

   - Auswahlfelder: Priorität (Hoch, Standard, Niedrig), Kopieart (An, CC, BC), Status d. Nachricht (Akzeptiert, Erledigt, Geöffnet, Gelesen, Privat), Erweiterter Status der Nachricht (Zustände der Archivierung durch Drittanbieter), Thread-Zustand (Komprimiert, Beobachtet, Ignoriert), Anlagenliste und Persönliche Anlagen (Datei, Audio, Film, Objekt (OLE), Dokumentverweis, Mail, Termin, Job, Notiz, Tel. Nachricht), Erwähnt (ich), Sendeoptionen (Antwort erbeten).

- Felder für Dokumente und Bibliotheken sowie X-Felder von Internet-Mails bietet der Editor nicht an.

- **Aktionen**, in ihrer Reihenfolge: Mail senden, Weiterleiten, Als Anlage weiterleiten, Delegieren, Antworten, Akzeptieren, Kategorie, Löschen/Ablehnen, Nachricht tilgen, In Ordner verschieben, Mit Ordner verknüpfen, Als privat markieren, Als gelesen markieren, Als ungelesen markieren, Regelverarbeitung beenden und zuletzt **Unbedingt antworten (gefährlich)**.

> **Antworten und unbedingt antworten:** *Antworten* ist die automatische Antwort von GroupWise: sie antwortet jedem Absender höchstens einmal am Tag und vermeidet Nachrichtenschleifen. *Unbedingt antworten (gefährlich)* ist deren Vorläufer und antwortet ohne jede Einschränkung auf jede Nachricht – zwei solche Regeln, eine Mailingliste oder eine andere Abwesenheitsnotiz können sich endlos gegenseitig antworten. Verwenden Sie sie nur, wenn Sie sie wirklich brauchen.

Regeln mit Bestandteilen, die der Editor nicht darstellen kann (verschachtelte Bedingungsgruppen, Dokument- oder X-Felder, andere Aktionen wie Archivieren), zeigt er nur an; Sie können sie aber ein- und ausschalten, verschieben, ausführen und entfernen. Bearbeiten Sie sie im GroupWise-Client.

Die Ereignisse *Starten*, *Beenden*, *Ordner öffnen* und *Ordner schließen* löst in GroupWise der Client aus, nicht der Server. Mit den beiden Kontrollkästchen unter der Liste (auch in den Kontooptionen) bestimmen Sie, ob Evolution das übernimmt: beim Start und Ende von Evolution bzw. beim Öffnen und Verlassen eines Ordners. Beide sind anfangs aus – bedenken Sie, dass solche Regeln zum Beispiel Nachrichten endgültig löschen können.

## Proxy-Zugriff auf Ihr Postfach

Die Registerkarte **Proxy-Zugriff** entspricht dem Proxy-Zugriff in den Sicherheitsoptionen des GroupWise-Clients: Sie legt fest, wer Ihr Postfach als Proxy öffnen darf und mit welchen Rechten.

![GroupWise-Einstellungen, Registerkarte Proxy-Zugriff](Einstellungen-Proxy-Zugriff.png)

- Die Liste zeigt die Benutzer mit Zugriff; ganz oben steht **Alle Benutzer**, die Rechte für jeden im GroupWise-System (typisch: Termine lesen, für die Frei/Belegt-Planung).

- `Benutzer hinzufügen …` fragt nach der E-Mail-Adresse oder dem Namen eines GroupWise-Benutzers; er bekommt zunächst das Recht, Mail und Termine zu lesen. `Benutzer entfernen` nimmt ihm den Zugriff.

- Für den ausgewählten Benutzer setzen Sie darunter die Rechte: **Lesen** und **Schreiben** für Mail/Telefon, Termine, Erinnerungsnotizen und Aufgaben (Schreiben schließt Lesen ein), dazu *Meine Alarme abonnieren*, *Meine Benachrichtigungen abonnieren*, *Optionen, Regeln und Ordner ändern*, *Als privat markierte Objekte lesen* und *Sicherheitsoptionen ändern*.

Mit `OK` überträgt Evolution die Änderungen an GroupWise.

## Postfach und Passwort

Die Registerkarte **Postfach und Passwort** der GroupWise-Einstellungen zeigt das Postfach in Zahlen, wie *Werkzeuge → Mailbox-Größe überprüfen* im GroupWise-Client:

- **Speicherplatz**: wie viel das Postfach belegt und wie groß es werden darf, als Balken und in Megabyte, dazu die Schwelle, ab der GroupWise Sie warnt. Hat das Postfach keine Größenbegrenzung, steht dort nur der belegte Platz.

- **Inhalt**: die Zahl der Nachrichten in den Ordnern und der ungelesenen darunter, die Einträge im Kalender, die Zahl der Ordner, Kalender und Adressbücher sowie der Kontakte darin.

- Eine **Liste der Ordner** mit Nachrichten und Ungelesenen, die vollsten zuerst; ein Klick auf eine Spaltenüberschrift sortiert um. GroupWise zählt die Mailbox, den Kalender, „In Arbeit“ und die von Ihnen angelegten Ordner; die Ausgangsnachrichten, andere Sichten auf das Postfach und Ordner, die andere Benutzer für Sie freigegeben haben, zählt es nicht.

![GroupWise-Einstellungen, Registerkarte Postfach und Passwort](Einstellungen-Postfach.png)

Die Zahlen sind der Stand beim Öffnen des Fensters. Bei einem Proxy-Konto beschreiben sie das andere Postfach.

`Passwort ändern …` öffnet den Dialog **Passwort des Postfachs ändern**: altes Passwort, neues Passwort und dessen Wiederholung, dann `Ändern`. GroupWise ändert das Passwort sofort – unabhängig von `OK` oder `Abbrechen` des Einstellungsfensters. Evolution merkt sich das neue Passwort im Schlüsselbund, auch für Ihre Proxy-Konten; andere Programme und Geräte, die das Postfach nutzen (GroupWise Web, Mobilgeräte), brauchen es ebenfalls. Den Knopf gibt es nur bei Ihrem eigenen Konto.

> **Passwörter aus einem Verzeichnisdienst:** Prüft Ihr GroupWise-System die Passwörter gegen einen Verzeichnisdienst (LDAP), ändern Sie das Passwort dort; GroupWise lehnt die Änderung hier dann ab, und der Dialog zeigt die Meldung des Servers.

## Erweiterte Authentifizierung (AAF)

Verlangt Ihr GroupWise-System neben dem Passwort einen **zweiten Faktor** (Advanced Authentication, AAF – etwa eine Bestätigung per App, ein Einmalkennwort oder eine Push-Meldung), kommt Evolution damit zurecht. Sie müssen nichts einrichten: Evolution erkennt beim Anmelden selbst, dass der Server den zweiten Faktor verlangt, und stellt die Anmeldeart des Kontos automatisch um. Konten ohne AAF melden sich wie bisher allein mit dem Passwort an.

So läuft es ab:

- **Beim ersten Anmelden nach dem Start** öffnet Evolution ein Fenster mit der Anmeldeseite Ihres Access Managers und führt Sie durch den zweiten Faktor – genau wie im Browser. Nach dem Bestätigen wird **das ganze Konto mit einer einzigen Anmeldung** verbunden: Mail, Kalender, Aufgaben, Notizen, Adressbücher und die GroupWise-Einstellungen. Evolution öffnet dazu gleich alle GroupWise-Kalender und -Adressbücher des Kontos im Hintergrund, auch solche, die Sie erst später anklicken. **Ein** zweiter Faktor genügt also, nicht einer je Ordner oder Kalender.

- **Auswahl der Anmeldeart:** Sind Ihnen mehrere Anmeldearten zugeordnet (etwa Einmalkennwort und Smartphone-App), zeigt das Fenster zuerst die Auswahl, wie GroupWise Web und der GroupWise-Client. Evolution löst keine Smartphone-Bestätigung aus, die Sie nicht gewählt haben.

- **Das Passwort** ist dabei der erste Faktor wie gewohnt; Evolution merkt es sich im Schlüsselbund. Nur der zweite Faktor läuft über das Anmeldefenster.

- **Stille Folge-Anmeldungen:** Besteht Ihre Anmeldung beim Access Manager noch (etwa direkt nach dem zweiten Faktor), meldet sich Evolution ohne Fenster an. Sie bemerken dann höchstens eine kurze Verzögerung.

- **Selbstheilung:** Läuft die Sitzung nach längerer Pause ab und Sie öffnen danach einen Kalender, die Kontakte oder die GroupWise-Einstellungen, meldet sich Evolution von selbst erneut an – still, solange Ihre Anmeldung beim Access Manager besteht, sonst wieder mit Fenster und zweitem Faktor.

> **Hinweis:** Die Anmeldeseite läuft in einem Fenster von Evolution. Deren Zertifikat muss Ihr System kennen; stammt es von einer eigenen Zertifizierungsstelle, muss diese im System hinterlegt sein. Anmeldungen ohne zweiten Faktor (nur Passwort) sind davon nicht betroffen.

## Benachrichtigung

Die Registerkarte **Benachrichtigung** zeigt, wie Evolution von Änderungen im Postfach erfährt, und prüft, ob die Sofort-Meldungen des Servers ankommen. Eingeschaltet werden beide Wege in den Kontooptionen (siehe oben); die Registerkarte selbst ändert keine Einstellung des Servers.

| Angabe | Bedeutung |
|---|---|
| Abfrage der Änderungen | der eingestellte Abstand der Abfrage, oder „aus“ |
| Sofort-Meldung | der Port, an dem der Server melden soll, oder „aus“ |
| Der Server meldet an | die Adresse dieses Rechners und der Port, die der Server kennt; „noch nicht eingerichtet“ bis zur ersten Abfrage nach dem Start |
| Empfang | ob Evolution an dem Port wartet; ist er von einem anderen Programm belegt, steht das hier |
| Letzte Meldung | wann zuletzt eine Sofort-Meldung des Servers ankam |
| Letzte Abfrage | wann Evolution zuletzt nach Änderungen gefragt hat |

![GroupWise-Einstellungen, Registerkarte Benachrichtigung](Einstellungen-Benachrichtigung.png)

Die Angaben laufen mit, solange die Registerkarte offen ist. `Benachrichtigung prüfen` setzt bei einer Nachricht der Mailbox eine Kategorie und nimmt sie sofort wieder weg; danach ist die Nachricht wie vorher. Eine solche Änderung meldet der Server sofort. Kommt seine Meldung innerhalb von 15 Sekunden an, nennt die Registerkarte, nach wie vielen Sekunden; sonst lässt wahrscheinlich die Firewall dieses Rechners den Server nicht herein, oder der Server erreicht den Rechner gar nicht, etwa von außerhalb des Firmennetzes.

Darunter hilft die Registerkarte mit der Firewall: `Port in der Firewall öffnen` öffnet den Port (das System fragt nach dem Administrator-Passwort). Im Flatpak stehen dort stattdessen die Befehle, mit `Kopieren` für die Zwischenablage (siehe [Installation als Flatpak](#flatpak)). Haben Sie bei der Frage nach der Firewall `Nicht mehr fragen` gewählt, nimmt `Wieder fragen` das zurück.

## Filr

Große Anlagen können statt mit der Nachricht über einen OpenText-Filr-Server gehen: Die Nachricht enthält dann Links zu den Dateien (siehe [4.2, „Große Anlagen über Filr“](#mail-filr)). Auf der Registerkarte **Filr** richten Sie das ein. Die Angaben gelten für dieses Konto in Evolution; der GroupWise-Server und der GroupWise-Client wissen davon nichts.

| Angabe | Bedeutung |
|---|---|
| Filr-Server | die Adresse, die Sie auch im Browser benutzen, zum Beispiel *filr.example.com*. Die Verbindung ist immer verschlüsselt (https). Leer: Die Funktion ist ausgeschaltet. |
| Benutzername | Ihr Benutzername in Filr; leer: der des GroupWise-Kontos |
| Passwort | Ihr Filr-Passwort. Evolution legt es im Schlüsselbund ab. Bleibt das Feld leer, gilt das gespeicherte Passwort. Gibt es keins und ist der Benutzername derselbe wie in GroupWise, nimmt Evolution das Passwort des GroupWise-Kontos, denn meist melden sich beide am selben Verzeichnis (etwa eDirectory) an. Passt auch das nicht, fragt Evolution beim ersten Hochladen. |
| Nachfragen, wenn Anlagen größer sind als | ab welcher Gesamtgröße Evolution beim Senden fragt |

`Verbindung prüfen` meldet sich an, zeigt die Filr-Version und wie lange Links gelten, und übernimmt die Größe, die die Filr-Administration für Mail-Anlagen vorgibt. Gespeichert wird mit `OK`.

Die Filr-Vorgaben, die die GroupWise-Administration in den Client-Optionen macht (Filr aktivieren, Filr-URL, Speichern der Anhänge in Filr erzwingen), erreichen Evolution nicht: Der GroupWise-Server gibt sie an andere Programme nicht weiter. Tragen Sie die Adresse deshalb hier selbst ein.

> **Zertifikat des Filr-Servers:** Sendet der Server sein Zwischenzertifikat nicht mit, holt Evolution es wie Windows von der Adresse, die im Zertifikat steht, und prüft die ganze Kette gegen die Zertifizierungsstellen des Systems. Stammt das Zertifikat von einer eigenen CA, legen Sie diese (PEM) nach `~/.config/evolution-groupwise/ca/`. Ist es selbstsigniert, wie in Test- und Schulungsumgebungen üblich, fragt Evolution bei `Verbindung prüfen` oder beim ersten Hochladen wie beim POA, ob es dem Zertifikat vertrauen soll. `Dauerhaft akzeptieren` merkt sich das Zertifikat beim Konto, bis der Server ein anderes vorlegt. Anmeldungen über Single Sign-on oder mit zweitem Faktor unterstützt das Plugin nicht.

## Evolution wie den GroupWise-Client einstellen

Einige Vorgaben von Evolution weichen von dem ab, was Sie aus dem GroupWise-Client gewohnt sind. Sie gelten für alle Konten in Evolution, nicht nur für GroupWise; deshalb ändert das Plugin sie nicht selbst. Stellen Sie sie unter `Bearbeiten → Einstellungen → Editoreinstellungen` um:

| Einstellung | Empfohlen | Warum |
|---|---|---|
| Nachricht formatieren als | **HTML** | Evolution schreibt sonst reinen Text. Mit HTML fügt Evolution Ihre GroupWise-Signaturen mit Formatierung und Bildern ein, so wie GroupWise sie speichert (siehe [4.2](#mail-senden), „Signaturen“). |
| Signatur über der Original-Nachricht behalten | **an** | Beim Antworten und Weiterleiten setzt GroupWise die Signatur direkt unter Ihren eigenen Text, über die zitierte Nachricht. Evolution setzt sie ohne diese Einstellung ans Ende der ganzen Nachricht, unter das Zitat, wo man sie leicht übersieht. |
| Unten mit dem Schreiben beginnen | **aus** (Vorgabe) | Wie im GroupWise-Client schreiben Sie Ihre Antwort über die zitierte Nachricht. |

## Schriftgröße der Oberfläche

Unter `Bearbeiten → Einstellungen → E-Mail-Einstellungen` ändern Sie nur die Schrift des Nachrichtentextes. Ordnerbaum und Nachrichtenliste verwenden die Schrift der Arbeitsumgebung. Auch das gilt für Evolution insgesamt, nicht nur für GroupWise. Es gibt drei Wege:

**Für alle Programme.** Ändern Sie die Schrift der Arbeitsumgebung: in KDE in den Systemeinstellungen unter „Schriftarten“, in GNOME im Programm „Optimierungen“ (gnome-tweaks) über den Skalierungsfaktor der Schriften.

**Für ganz Evolution.** Beenden Sie Evolution und starten Sie es mit einem Faktor, hier 20 % größer:

```
evolution --force-shutdown
GDK_DPI_SCALE=1.2 evolution
```

Beim Flatpak stellen Sie den Faktor dauerhaft ein; er gilt ab dem nächsten Start:

```
flatpak override --user --env=GDK_DPI_SCALE=1.2 org.gnome.Evolution
```

**Nur für Ordnerbaum und Nachrichtenliste.** Ergänzen Sie am Ende der Datei `gtk.css` diese Zeilen und starten Sie Evolution neu; gibt es die Datei nicht, legen Sie sie an:

```
treeview { font-size: 13pt; }
MessageList { font-size: 12pt; }
```

`treeview` steht für den Ordnerbaum, `MessageList` für die Nachrichtenliste. Die Datei liegt bei der Installation aus einem Paket unter `~/.config/gtk-3.0/gtk.css`, beim Flatpak unter `~/.var/app/org.gnome.Evolution/config/gtk-3.0/gtk.css`. `treeview` ändert auch andere Baum- und Listenansichten: beim Flatpak nur die von Evolution, bei der Installation aus einem Paket auch die anderer GTK-3-Programme.

# 4 E-Mail

## 4.1 Ordner und Nachrichten

Evolution zeigt alle Ordner des GroupWise-Postfachs, wie der GroupWise-Client zuerst die Systemordner in seiner Reihenfolge – Mailbox, Ausgangsnachrichten, Jobliste, In Arbeit (Entwürfe), Junkmail, Papierkorb, Aktenschrank mit allen Unterordnern –, darunter Ihre eigenen Ordner und die Suchergebnisordner nach Namen. Die Systemordner tragen die Namen, die auch der GroupWise-Client in Ihrer Sprache zeigt. Legen Sie in Evolution selbst eine Reihenfolge fest (Kontextmenü eines Ordners, `Sortierreihenfolge bearbeiten …`), gilt diese. Freigegebene Ordner anderer Benutzer, deren übergeordneter Ordner nicht mehr existiert, blendet Evolution wie der GroupWise-Client aus. Ordner lassen sich anlegen, umbenennen, verschieben und löschen. Systemordner wie die Mailbox oder der Papierkorb bleiben, wie sie sind.

- **Nachrichtenliste**: Absender, Betreff, Datum, Größe, Anhangs-Symbol, Priorität und Gelesen-Status kommen direkt aus GroupWise. Der Inhalt einer Nachricht wird erst beim Öffnen geladen.

- **Originalnachricht**: Von außen eingegangene Nachrichten zeigt Evolution so, wie sie ankamen, mit allen Kopfzeilen.

- **Geänderter Betreff**: Haben Sie den Betreff einer Nachricht im GroupWise-Client geändert, zeigt Evolution den geänderten Betreff.

- **Gelesen/ungelesen** wird in beide Richtungen abgeglichen. Das bloße Ansehen in der Liste markiert nichts als gelesen.

- **Zahl der Ungelesenen**: Wie im GroupWise-Client steht hinter jedem Ordner, wie viele ungelesene Nachrichten er enthält – auch bei Ordnern, die Sie noch nicht geöffnet haben. Für diese ist es der Stand des letzten Abgleichs der Ordnerliste (beim Start und bei `Abrufen`); ein geöffneter Ordner zählt laufend mit. Ordner, die andere Benutzer für Sie freigegeben haben, zählt der Server erst, wenn Sie sie öffnen.

- **Verschieben und Kopieren** innerhalb des Kontos geschieht auf dem Server: Eine kopierte Nachricht ist in GroupWise dieselbe Nachricht in einem weiteren Ordner.

- **Einladungen** in der Mailbox erscheinen als Nachrichten; beantworten Sie sie in der Nachrichtenansicht, im Kalender oder wie im GroupWise-Client direkt in der Nachrichtenliste: Ganz oben im Kontextmenü eines Termins, einer Aufgabe oder einer Notiz stehen `Akzeptieren`, `Vorläufig akzeptieren` (nur bei Terminen), `Ablehnen` und `Ablehnen mit Nachricht …`. Sie gelten für alle markierten Einladungen. Bei `Ablehnen mit Nachricht …` schreiben Sie dem Organisator, warum Sie ablehnen; er sieht den Text wie im GroupWise-Client im Zustellstatus der Besprechung. Hat er in seinen Sendeoptionen eine Benachrichtigung bei Ablehnung eingestellt, erhält er außerdem eine Nachricht. `Akzeptieren` übernimmt die Verfügbarkeit, die der Organisator vorgeschlagen hat (etwa „Beschäftigt“ oder „Frei“). Beantwortete Einladungen verschwinden wie im GroupWise-Client aus der Mailbox.

- **Delegieren**: `Delegieren und löschen …` im selben Kontextmenü gibt eine Einladung an andere weiter, die an Ihrer Stelle teilnehmen. Wählen Sie die Delegierten aus (mit Adressvervollständigung, über `Delegierte:` auch aus dem Adressbuch) und schreiben Sie auf Wunsch einen Kommentar an den Organisator. GroupWise lädt die Delegierten ein, ihre Einladung trägt den Zusatz „-Delegated“ im Betreff; der Organisator erhält die Mitteilung, dass Teilnehmer hinzugekommen sind, und sieht Ihren Kommentar im Zustellstatus. Ihre Einladung wird danach gelöscht (sie kommt in den Papierkorb), damit sie nicht ein zweites Mal delegiert werden kann; eine gesendete Kopie der Delegierung steht in Ihrem Kalender – wie im GroupWise-Client.

![Kontextmenü einer Einladung in der Mailbox](Kontextmenue-Einladung.png)

![Delegieren und löschen](Delegieren.png)

Evolution prüft regelmäßig auf neue Nachrichten. Zwischen zwei vollständigen Abgleichen (höchstens alle 15 Minuten) fragt es nur die Änderungen seit dem letzten Mal ab.

## 4.2 Schreiben und Senden

Nachrichten werden über GroupWise versendet: Interne Empfänger erhalten eine native GroupWise-Nachricht, externe eine normale E-Mail. Die gesendete Nachricht liegt danach in den Ausgangsnachrichten.

- **HTML und Text**, eingebettete Bilder, Anhänge und die Priorität werden übernommen.

- **Entwürfe** werden im Ordner *In Arbeit* gespeichert und sind so auch im GroupWise-Client zu sehen.

- **Weiterleiten als Anhang**: Leiten Sie eine GroupWise-Nachricht als Anhang weiter, hängt GroupWise die Nachricht selbst an, wie der GroupWise-Client. Interne Empfänger sehen sie als GroupWise-Nachricht und nicht als MIME-Datei.

- **Antworten** auf eine Nachricht des Kontos verknüpft GroupWise mit dem Original, wie beim GroupWise-Client: Das Original ist dort als beantwortet markiert, und die Antwort steht in der Diskussionsansicht unter ihm. Antworten Sie mit einem anderen Postfach als Absender ([4.8](#mail-absender)), geht die Antwort ohne diese Verknüpfung.

- **Absender**: Gesendet wird immer über das Konto, zu dem die gewählte Absenderidentität gehört. Mehrere GroupWise-Konten nebeneinander sind möglich.

### Zustellstatus und Zurückziehen

Wie im GroupWise-Client sehen Sie bei gesendeten Nachrichten, was bei den Empfängern damit geschah, und können sie zurückziehen. Beides steht im Ordner *Ausgangsnachrichten* eines GroupWise-Kontos im Kontextmenü einer Nachricht und im Menü `Nachricht`:

- `Zustellstatus …` öffnet für die ausgewählte Nachricht ein Fenster mit allen Empfängern (An, CC, BC) und darunter jedem Ereignis mit Zeitpunkt: zugestellt, geöffnet, gelöscht, beantwortet, weitergeleitet, zurückgezogen, bei Terminen angenommen oder abgelehnt (mit Kommentar) und weitere. Bei Empfängern außerhalb von GroupWise steht meist nur „Übertragen“.

- `Neu senden …` öffnet die Nachricht wie im GroupWise-Client in einem neuen Nachrichtenfenster, in dem Sie sie ändern können. Die Signatur steht auf „Keine“, weil die Nachricht ihre Signatur schon enthält. Beim `Senden` fragt Evolution, ob die ursprüngliche Nachricht bei den Empfängern zurückgezogen werden soll: `Zurückziehen`, `Nicht zurückziehen` oder `Abbrechen` (zurück ins Nachrichtenfenster).

- `Zurückziehen …` holt die ausgewählten Nachrichten nach einer Rückfrage aus den Postfächern der Empfänger in GroupWise zurück. Die gesendete Nachricht bleibt in den Ausgangsnachrichten; ihr Zustellstatus zeigt die Empfänger dann als „Zurückgezogen“. Empfänger außerhalb von GroupWise haben die Nachricht bereits erhalten. Bei einem nur lesbaren Konto fehlt der Eintrag.

![Zustellstatus einer gesendeten Nachricht](Zustellstatus.png)

### GroupWise-Sendeoptionen

Die Sendeoptionen des GroupWise-Clients für Mail stellen Sie im Nachrichtenfenster mit dem Knopf **GroupWise-Sendeoptionen** in der Kopfzeile ein, links neben dem Menüknopf, oder mit `Optionen → GroupWise-Sendeoptionen …`. Knopf und Eintrag gibt es nur, solange im Feld „Von“ ein GroupWise-Konto steht. Die Auswahl gilt für diese eine Nachricht:

![GroupWise-Sendeoptionen im Nachrichtenfenster](Sendeoptionen.png)

| Option | Wirkung |
|---|---|
| Privat | Wer Proxy-Zugriff auf das Postfach eines Empfängers hat, sieht die Nachricht nicht. |
| Klassifizierung | Normal, Firmeneigen, Vertraulich, Geheim, Streng geheim oder Nur für Sie persönlich. Der GroupWise-Client zeigt sie den Empfängern an; wer die Nachricht lesen darf, schränkt sie nicht ein. |
| Kategorien | Die Beschriftungen von Evolution, jede mit ihrer Farbe; sie sind die Kategorien von GroupWise ([4.4](#mail-beschriftungen)). Die Nachricht trägt sie in Ihren Ausgangsnachrichten, und GroupWise gibt sie an Empfänger im GroupWise-System weiter. Senden Sie aus einem anderen Postfach (Proxy-Konto oder ein anderes Postfach im Feld „Von“, [4.8](#mail-proxy)), stehen nur die vier Kategorien zur Wahl, die jedes Postfach hat: Wichtig, Persönlich, Zu erledigen und Später. |
| Antwort angefordert | „Sobald möglich“ oder „Innerhalb von *n* Tagen“; die Empfänger sehen im GroupWise-Client, dass und bis wann Sie eine Antwort erwarten. |
| Verfällt nach *n* Tagen | GroupWise entfernt die Nachricht danach aus den Postfächern der Empfänger. |
| Zustellung verzögern bis | Die Nachricht liegt sofort in Ihren Ausgangsnachrichten, die Empfänger erhalten sie aber erst zum angegebenen Zeitpunkt. Evolution kann dafür geschlossen sein; GroupWise stellt sie selbst zu. |
| Betreff verbergen | Der GroupWise-Client zeigt den Empfängern den Betreff nur in der geöffneten Nachricht, in der Liste bleibt er verborgen. Evolution zeigt einen verborgenen Betreff normal an. |
| Per Mail benachrichtigen, wenn ein Empfänger die Nachricht löscht | GroupWise legt Ihnen dann eine Nachricht „*Name* deleted *Betreff*“ in die Mailbox. |

Die Tage für „Antwort angefordert“ und „Verfällt nach“ zählen ab dem Senden. Ein Entwurf behält die Sendeoptionen nicht; setzen Sie sie vor dem Senden erneut. Die Optionen wirken bei Empfängern im GroupWise-System; Empfänger im Internet erhalten eine gewöhnliche E-Mail. Priorität und Lesebestätigung stellen Sie wie gewohnt im Menü `Optionen` ein (siehe unten). `Optionen → Zustellstatusbenachrichtigung anfordern` fehlt bei GroupWise-Konten: Sie richtet sich an einen SMTP-Server; GroupWise verfolgt jede Nachricht selbst, siehe `Zustellstatus …` oben.

Bei einer *empfangenen* Nachricht zeigt Evolution die Optionen des Absenders als eigenen Absatz über dem Nachrichtentext, wie die Felder einer Telefonnachricht, zum Beispiel:

```
Privat
Klassifizierung: Vertraulich
Antwort angefordert bis 14.12.2026
Verfällt am 10.01.2027 14:23
```

![Empfangene Nachricht mit den Sendeoptionen des Absenders](Sendeoptionen-empfangen.png)

In den Ausgangsnachrichten steht bei einer verzögerten Nachricht „Zustellung verzögert bis …“. Nachrichten ohne Optionen bleiben unverändert. Der Absatz entsteht, wenn Evolution die Nachricht vom Server lädt; eine schon vorher geladene Nachricht zeigt ihn nicht.

### Benachrichtigung, wenn der Empfänger öffnet

Kreuzen Sie im Editor `Optionen → Lesebestätigung anfordern` an, fordert Evolution bei GroupWise die **Rückmeldung „Wenn geöffnet“** als Mail an (im GroupWise-Client: *Sendeoptionen → Rückmeldung → Wenn geöffnet: Mail-Empfang*). Sobald ein Empfänger im GroupWise-System die Nachricht öffnet, legt GroupWise Ihnen eine Nachricht „*Name* opened *Betreff*“ in die Mailbox – ohne Zutun des Empfängers; er wird nicht gefragt. Für Empfänger im Internet fordert GroupWise eine gewöhnliche Lesebestätigung an, über die deren Mailprogramm entscheidet.

Soll das für jede Nachricht gelten, schalten Sie unter `Bearbeiten → Einstellungen → Editoreinstellungen → Allgemein` „Lesebestätigung immer anfordern“ ein. Unabhängig davon zeigt `Zustellstatus …` in den Ausgangsnachrichten jederzeit, wer eine Nachricht zugestellt bekommen, geöffnet oder gelöscht hat.

### Telefonnachrichten

Eine Telefonnachricht hält für jemanden fest, wer in seiner Abwesenheit angerufen hat. Wählen Sie `Datei → Neu → Telefonnachricht` oder denselben Eintrag im Aufklappmenü des Knopfs `Neu` in der Werkzeugleiste – in jeder Ansicht, wie im GroupWise-Client. Der Dialog **Telefonnachricht**:

- **Von** – das Postfach, aus dem gesendet wird; die Auswahl erscheint nur, wenn Sie neben Ihrem Konto Proxy-Konten haben. Vorgewählt ist das Konto des in der E-Mail-Ansicht ausgewählten Ordners, sonst Ihr eigenes.

- **An** – die Empfänger: getippt, mit Ergänzung aus den Adressbüchern, oder über `Adressbuch …` ausgewählt.

- **Anrufer**, **Firma**, **Telefon**.

- Die Ankreuzfelder **Hat angerufen**, **Bitte zurückrufen**, **Ruft wieder an**, **Hat zurückgerufen**, **Möchte Sie sprechen**, **War hier** und **Dringend**.

- **Nachricht** – der Text.

![Der Dialog Telefonnachricht](Telefonnachricht.png)

`Senden` schickt sie über GroupWise ab. Einen eigenen Betreff hat eine Telefonnachricht nicht: Wie im GroupWise-Client stehen dafür der Anrufer und die Telefonnummer. Die Empfänger sehen sie im GroupWise-Client als Telefonnachricht und in Evolution als Nachricht mit den Angaben zum Anruf über dem Text; bei Ihnen liegt sie in den Ausgangsnachrichten. Nötig sind mindestens ein Empfänger und der Anrufer oder ein Text.

### Signaturen

Ihre Signaturen aus GroupWise stehen in Evolution zur Verfügung: im Feld `Signatur:` des Nachrichten-Editors und unter `Bearbeiten → Einstellungen → Editoreinstellungen → Signaturen`, mit Bildern. Die Standardsignatur von GroupWise fügt Evolution in neue Nachrichten, Antworten und Weiterleitungen des Kontos ein, auch wenn GroupWise vor dem Senden fragen soll; im Editor wählen Sie eine andere oder „Keine“. Die Signaturen eines Proxy-Kontos tragen den Namen des Kontos, etwa „Karl – Karl Napp (Proxy)“.

Signaturen bearbeiten Sie im Fenster **GroupWise-Einstellungen**, Registerkarte **Signaturen**:

![GroupWise-Einstellungen, Registerkarte Signaturen](Einstellungen-Signaturen.png)

- `Hinzufügen …` und `Bearbeiten …` öffnen Evolutions Signatur-Editor; beim Speichern überträgt Evolution die Signatur an GroupWise.

- `Entfernen` löscht die Signatur, auch in GroupWise.

- `Als Standard` macht die ausgewählte Signatur mit `OK` zur Standardsignatur in GroupWise und zur Signatur des Kontos in Evolution.

Auch Änderungen und Löschungen unter `Editoreinstellungen → Signaturen` überträgt Evolution an GroupWise. Neue Signaturen, die Sie dort mit `Hinzufügen` anlegen, bleiben dagegen nur in Evolution, weil sie keinem Konto zugeordnet sind. Änderungen im GroupWise-Client übernimmt Evolution beim nächsten Verbinden des Kontos. Entfernen Sie ein ganzes Konto, bleiben seine Signaturen in GroupWise erhalten.

> **Empfehlung: Nachrichten in HTML schreiben.** Schreiben Sie im GroupWise-Client eine einfache Nachricht, verwendet er ein eigenes, erweitertes Textformat, das noch aus den Anfängen von GroupWise stammt. Dieses Format kann Evolution nicht verarbeiten; eine Nur-Text-Nachricht ist bei Evolution daher wirklich nur Text. Sinnvoller ist das HTML-Format, der heutige Standard für E-Mail. Stellen Sie unter `Bearbeiten → Einstellungen → Editoreinstellungen` die Auswahl `Nachricht formatieren als` auf **HTML**. Dann fügt Evolution die Signatur mit Formatierung und Bildern ein, so wie GroupWise sie speichert. Schreiben Sie dagegen im Format „Einfacher Text“, fügt Evolution die Textfassung der Signatur ein, und die bleibt auch dann reiner Text, wenn Sie das Format in der Auswahl über dem Nachrichtentext nachträglich auf HTML umschalten; erst eine erneute Auswahl der Signatur (zum Beispiel „Keine“ und dann wieder die Signatur) holt die HTML-Fassung.

Damit die Signatur in Antworten wie bei GroupWise über der zitierten Nachricht steht und nicht ganz unten, schalten Sie `Signatur über der Original-Nachricht behalten` ein (siehe [Evolution wie den GroupWise-Client einstellen](#gw-gewohnheiten)).

### Große Anlagen über Filr

Ist für das Konto ein Filr-Server eingerichtet ([Kapitel 3](#filr)), fragt Evolution beim Senden, sobald die Anlagen zusammen größer sind als eingestellt:

- `Hochladen und Links senden` lädt die angekreuzten Dateien nach Filr, setzt Links mit dem Ablaufdatum in den Text (unter Ihren eigenen Text, vor Signatur und zitierte Nachricht) und sendet die Nachricht ohne diese Anlagen.

- `Als Anlagen senden` sendet die Nachricht wie bisher.

- `Abbrechen` führt zurück ins Nachrichtenfenster.

Mit `Optionen → Anlagen als Filr-Links …` geht das jederzeit und auch für kleinere Dateien; die Links stehen dann im Text, und Sie können weiterschreiben.

Einzelne Anlagen schicken Sie unabhängig von ihrer Größe über Filr, indem Sie sie in der Anlagenleiste auswählen und im Kontextmenü (rechte Maustaste) `Als Filr-Link senden` wählen. Das hilft bei Empfängern, deren Mailserver bestimmte Anlagen, etwa Programme oder Archive, nicht annimmt. Die Datei wird sofort hochgeladen, und ihr Link steht im Text.

Wer den Link hat, kann die Datei ohne Anmeldung herunterladen, bis er abläuft; die Dauer gibt die Filr-Administration vor. Die Dateien liegen in einem versteckten Ordner Ihres Filr-Kontos. Gelingt das Hochladen nicht oder brechen Sie es ab, wird nichts gesendet, die Anlagen bleiben an der Nachricht, und Evolution löscht schon hochgeladene Dateien wieder.

Filr selbst löscht eine Datei nicht, wenn ihr Link abgelaufen ist; sie belegt weiter Platz in Ihrem Konto. Deshalb räumt Evolution den versteckten Ordner auf: zwei Minuten nach dem Start und danach einmal am Tag, solange Evolution online ist. Es löscht dort jede Datei, deren Links alle abgelaufen sind. Dateien ohne Link oder mit einem Link, der noch gilt oder nie abläuft, bleiben liegen. Das geht im Hintergrund und ohne Rückfrage; ohne gespeichertes Passwort entfällt es.

Bei signierten oder verschlüsselten Nachrichten fragt Evolution nicht, denn die Dateien in Filr sind weder das eine noch das andere. Der Menüeintrag steht auch dort zur Verfügung und weist darauf hin.

Der GroupWise-Client macht es beim Senden anders: Er ersetzt jede Datei durch eine kleine HTML-Anlage mit dem Namen der Datei und der Endung *.htm*, in der der Link steht. Evolution zeigt solche Anlagen als HTML-Dokument, das sich in der Nachricht aufklappen lässt; darin steht der Link zum Herunterladen. Evolution selbst schreibt die Links in den Text, weil das auch Empfänger mit anderen Mailprogrammen ohne Weiteres verstehen.

### Signieren und verschlüsseln (S/MIME, PGP)

Evolution signiert und verschlüsselt Nachrichten selbst, mit S/MIME-Zertifikaten oder PGP-Schlüsseln. Das Zertifikat bzw. die Schlüssel-ID tragen Sie einmal beim Konto ein: `Bearbeiten → Einstellungen → E-Mail-Konten`, das GroupWise-Konto `Bearbeiten`, Seite `Sicherheit`. Im Nachrichtenfenster schalten Sie dann im Menü `Optionen` `Mit S/MIME signieren`, `Mit S/MIME verschlüsseln` bzw. `Mit PGP signieren`, `Mit PGP verschlüsseln` ein.

Eine signierte oder verschlüsselte Nachricht geht unverändert an die Empfänger im Internet: Das Plugin gibt sie GroupWise als Original mit, und der GWIA sendet dieses Original statt einer selbst gebauten Nachricht. Die Signatur bleibt damit gültig. Unter Gesendete Objekte zeigt Evolution die Nachricht ebenfalls als signiert bzw. verschlüsselt an.

Empfänger im eigenen GroupWise-System, die den GroupWise-Client benutzen, sehen eine S/MIME-Nachricht wie eine aus dem GroupWise-Client: Der Client prüft die Signatur bzw. entschlüsselt die Nachricht, wenn er das passende Zertifikat hat. Das Symbol für signiert bzw. verschlüsselt erscheint in seiner Nachrichtenliste allerdings erst, nachdem die Nachricht einmal geöffnet wurde. Mit PGP verschlüsselte Nachrichten kann der GroupWise-Client nicht lesen; er zeigt nur einen Hinweis.

Signierte und verschlüsselte Nachrichten aus dem Internet prüft bzw. entschlüsselt Evolution beim Lesen selbst.

**S/MIME-Zertifikate** verwaltet Evolution selbst: `Bearbeiten → Einstellungen → Zertifikate`. Das eigene Zertifikat (mit privatem Schlüssel, meist eine `.p12`- oder `.pfx`-Datei) importieren Sie unter `Ihre Zertifikate`; das Zertifikat der ausstellenden Stelle, falls Evolution sie nicht schon kennt, unter `Zertifizierungsstellen`, mit dem Vertrauen für E-Mail-Benutzer. Evolution bietet in der Kontoeinstellung nur Zertifikate an, die für E-Mail gültig sind und deren Aussteller es vertraut.

**PGP-Schlüssel** liegen im Schlüsselbund von GnuPG (`~/.gnupg`), auch beim Flatpak. Erzeugt und importiert werden sie mit einem eigenen Programm, zum Beispiel Kleopatra (KDE), „Passwörter und Schlüssel“ (GNOME) oder `gpg --import`. In der Kontoeinstellung tragen Sie die Schlüssel-ID unter `Pretty Good Privacy (OpenPGP)` im Feld `OpenPGP-Schlüsselkennung` ein; mit `Schlüsseln des eigenen Schlüsselbunds beim Verschlüsseln immer vertrauen` fragt Evolution nicht bei jedem noch nicht beglaubigten Empfängerschlüssel nach.

## 4.3 Löschen und Papierkorb

Gelöschte Nachrichten wandern in den GroupWise-Papierkorb, wie im GroupWise-Client.

- **Wiederherstellen**: Markieren Sie Nachrichten im Papierkorb und wählen Sie `Wiederherstellen` ganz oben im Kontextmenü oder unter `Bearbeiten → Wiederherstellen`. Die Nachrichten kehren in die Ordner zurück, aus denen sie gelöscht wurden. Existiert ein Ordner nicht mehr, kommen sie in die Mailbox. (Benötigt Evolution 3.56.)

- **Papierkorb leeren** (Kontextmenü des Papierkorbs bzw. des Kontos, `Papierkorb leeren`) löscht endgültig, was in keinem anderen Ordner mehr liegt. Nachrichten, die noch in einem anderen Ordner liegen (weil nur eine Kopie gelöscht wurde), verlassen lediglich den Papierkorb und bleiben in ihren Ordnern erhalten.

- **Löschen und tilgen** (Kontextmenü der Nachricht unter `Löschen`, `Bearbeiten → Löschen und tilgen …`, `Umschalt+Entf`, wie im GroupWise-Client) entfernt die ausgewählten Nachrichten nach der Rückfrage „Nachrichten, die gelöscht und getilgt wurden, lassen sich nicht wiederherstellen. Weiter?“ sofort aus allen Ordnern, ohne Umweg über den Papierkorb. Tilgen geht nur mit Verbindung zum Server.

## 4.4 Beschriftungen und Kategorien

GroupWise-Kategorien erscheinen in Evolution als **Beschriftungen**. Die vier vordefinierten Kategorien von GroupWise entsprechen Evolutions Standard-Beschriftungen:

| GroupWise | Evolution |
|---|---|
| Urgent (Dringend) | Wichtig |
| Personal (Persönlich) | Persönlich |
| Follow-up (Nachverfolgung) | Zu erledigen |
| Low priority (Niedrige Priorität) | Später |

- Ihre **eigenen Kategorien** werden beim Verbinden mit ihrer GroupWise-Farbe in Evolutions Beschriftungsliste aufgenommen (`Bearbeiten → Einstellungen → E-Mail-Einstellungen → Beschriftungen`). Kategorien, die in GroupWise ausgeblendet sind, bleiben draußen.

- Setzen oder entfernen Sie eine Beschriftung (Kontextmenü `Beschriftung`), wird die Kategorie in GroupWise gesetzt bzw. entfernt. Eine Beschriftung, die GroupWise noch nicht als Kategorie kennt – etwa „Arbeit“ –, wird dort als neue Kategorie angelegt.

- Im GroupWise-Client gesetzte Kategorien erscheinen beim nächsten Abgleich in Evolution.

### Folgenachricht und Jobliste

Was Evolution „Folgenachricht“ nennt, ist keine eigene Nachricht, sondern eine **Markierung zur Nachverfolgung** an einer vorhandenen Nachricht (englisch „Follow-Up“: nachfassen, sich noch darum kümmern), wahlweise mit Fälligkeitsdatum. Die Nachrichtenliste zeigt sie mit einer Fahne, erledigte mit einem Haken. Genau das ist in GroupWise die **Jobliste**, und Evolution gleicht beides in beide Richtungen ab:

- `Als Folgenachricht markieren …` setzt die Nachricht auf die Jobliste, mit dem dort gewählten Fälligkeitsdatum (`Fällig am`). Die Nachricht bleibt in ihrem Ordner; im GroupWise-Client erscheint sie zusätzlich in der Jobliste.

- `Als abgeschlossen markieren` hakt sie in der Jobliste als erledigt ab; wird der Haken im GroupWise-Client wieder entfernt, ist sie in Evolution wieder offen.

- `Markierung löschen` nimmt sie von der Jobliste; die Nachricht selbst bleibt erhalten.

- Umgekehrt zeigt Evolution Nachrichten, die im GroupWise-Client auf die Jobliste gesetzt wurden, als markiert, mit Fälligkeit und Erledigt-Zustand. Den Text der Markierung („Folgenachricht“, „Antworten“ …) kennt GroupWise nicht; er bleibt nur in Evolution.

Markierungen, die Sie schon vor Version 0.8.0 in Evolution gesetzt hatten, überträgt Evolution beim ersten Abgleich auf die Jobliste.

## 4.5 Junk-Mail

GroupWise sortiert unerwünschte Internet-Mail selbst: nach einer **Junk-Liste** (Mails kommen in den Ordner „Junkmail“), einer **Blockliste** (Mails werden gar nicht zugestellt) und einer **Vertrauensliste** (Mails sind nie Junk, sie hat Vorrang). Einträge sind E-Mail-Adressen oder Internet-Domains. Für interne Mail aus dem GroupWise-System gelten die Listen nicht.

- **Als unerwünscht markieren** (Kontextmenü `Als unerwünscht markieren` oder `Strg+J`): Die Nachricht wandert in den Ordner „Junkmail“, und ihr Absender kommt auf die Junk-Liste von GroupWise (und von der Vertrauensliste).

- **Als erwünscht markieren** (Kontextmenü `Als erwünscht markieren` oder `Umschalt+Strg+J`) im Ordner „Junkmail“: Die Nachricht kehrt in die Mailbox zurück, und ihr Absender kommt auf die Vertrauensliste (und von Junk- und Blockliste).

- Evolution zeigt keinen zusätzlichen, eigenen Junk-Ordner mehr; Nachrichten, die Evolutions eigene Junk-Prüfung erkennt, werden nur verschoben, die Listen bleiben unverändert.

Wie im GroupWise-Client können Sie auch gezielt eine Adresse oder eine ganze Domain einordnen: Das Kontextmenü einer Nachricht hat, direkt unter Evolutions eigenen Einträgen, das Untermenü `GroupWise-Junkmail` mit

- `Sender als verbürgt einstufen …` – auf die Vertrauensliste; die Nachricht kommt aus „Junkmail“ zurück in die Mailbox,

- `Sender als Junk einstufen …` – auf die Junk-Liste; die Nachricht kommt in den Ordner „Junkmail“,

- `Sender blockieren …` – auf die Blockliste; künftige Mail wird nicht mehr zugestellt, die Nachricht kommt in den Ordner „Junkmail“,

- `Junkmail-Einstellungen …` – öffnet die GroupWise-Einstellungen des Kontos auf der Registerkarte „Junkmail“.

![Das Untermenü GroupWise-Junkmail](Kontextmenue-Junkmail.png)

Ein Dialog fragt jeweils, ob nur die Adresse oder die ganze Domain (mit ihren Subdomains) eingetragen wird. In den Ordnern eines Proxy-Kontos (Abschnitt 4.8) wirkt das Untermenü auf die Listen des anderen Postfachs; dafür braucht es das Proxy-Recht „Einstellungen, Regeln und Ordner ändern“.

Darunter steht `Absender zum Adressbuch hinzufügen` (in Evolution sonst nur im Menü `Nachricht`): Ein Dialog lässt das Zieladressbuch wählen, über `Vollständig bearbeiten` ergänzen Sie weitere Angaben. Steht die Einstellung „Mail von Absendern, die in keinem persönlichen Adressbuch stehen, ist Junk“, gilt ein Absender in einem Ihrer persönlichen GroupWise-Adressbücher damit als erwünscht.

Die Einstellungen und Listen selbst bearbeiten Sie im Fenster **GroupWise-Einstellungen**, das Sie über das Kontextmenü des GroupWise-Kontos in der Ordnerliste öffnen (`GroupWise-Einstellungen …`). Auf der Registerkarte **Junkmail** können Sie

![GroupWise-Einstellungen, Registerkarte Junkmail](Einstellungen-Junkmail.png)

- Junk-Liste und Blockliste ein- oder ausschalten,

- Mails und Termine von Absendern, die in keinem persönlichen Adressbuch stehen, als Junk einstufen,

- Junk-Mail nach einer Anzahl Tage automatisch löschen,

- die drei Listen ansehen und Einträge hinzufügen oder entfernen,

- Einträge über das Kontextmenü einer Liste in eine der anderen verschieben (`Auf die Junk-Liste verschieben`, `Auf die Blockliste verschieben`, `Auf die Vertrauensliste verschieben`).

Mit `OK` werden die Änderungen an GroupWise übertragen und gelten dann für alle Programme, auch den GroupWise-Client. Den Ordner „Junkmail“ legt GroupWise an, sobald die Junk-Mail-Verwaltung eingeschaltet ist.

## 4.6 Suchergebnisordner

Suchergebnisordner von GroupWise (zum Beispiel „Alle Mails“) zeigt Evolution als Ordner an. Löschen und Verschieben wirken in dem Ordner, in dem die Nachricht wirklich liegt; in einen Suchergebnisordner selbst kann nichts verschoben werden. Diese Ordner werden höchstens alle 15 Minuten abgeglichen und nicht für den Offline-Betrieb kopiert.

> **Grenze:** Über SOAP liefert der POA nur einen Teil der Treffer eines Suchergebnisordners (im Test gut 4000 von über 60 000). Für vollständige Suchen verwenden Sie die Suche von Evolution oder Evolutions eigene Suchordner (`Bearbeiten → Suchordner`).

## 4.7 Offline arbeiten

Evolution arbeitet mit einem GroupWise-Konto auch ohne Verbindung zum Server weiter, etwa unterwegs ohne Netz oder ohne VPN. Was offline geht:

| Bereich | Ohne Verbindung |
|---|---|
| Mail lesen | Ordnerstruktur und Nachrichtenlisten bleiben sichtbar, ebenso bereits geöffnete Nachrichten. Andere meldet Evolution als offline nicht verfügbar. Mit der Kontooption „Ordnerinhalte für den Offline-Betrieb lokal kopieren“ oder der gleichnamigen Ordnereigenschaft lädt Evolution die Nachrichten vorab, dann ist alles lesbar. |
| Mail bearbeiten | Gelesen/ungelesen und Beschriftungen lassen sich ändern. |
| Mail senden | Evolution legt die Nachricht in den *Ausgang* („Nachricht wird im Nachrichtenausgang gespeichert“), mit allen GroupWise-Sendeoptionen. |
| Kalender, Aufgaben, Kontakte | Termine, Aufgaben und Kontakte lassen sich ansehen, anlegen und ändern; Evolution speichert sie zunächst lokal. |
| GroupWise-Einstellungen | Das Fenster meldet, dass der Server nicht erreichbar ist; die Einstellungen liegen auf dem Server. |

Sobald der Server wieder erreichbar ist, holt Evolution alles nach: Es sendet den Ausgang, überträgt Termine, Kontakte, Gelesen-Status und Beschriftungen und gleicht die Ordner ab. Ohne Verbindung versucht es nicht ständig neu, sondern wartet, bis das Netz sich ändert oder Sie neu verbinden.

Beim Start ohne Verbindung zeigt Evolution oben im Fenster „Verbindung zu »*Konto*« fehlgeschlagen“ mit dem Knopf `Erneut verbinden`. Das ist Evolutions übliche Meldung, bei Exchange-Konten genauso; sie ist kein Fehler. Mit dem Knopf versuchen Sie es erneut, mit **×** schließen Sie die Meldung. Mit `Datei → Offline arbeiten` schalten Sie Evolution bewusst offline, dann versucht es keine Verbindung.

### Für unterwegs vorbereiten

Wie „Hit the Road“ im GroupWise-Client holt `Datei → Für den Offline-Betrieb vorbereiten …` vor der Abfahrt alles, was ohne Server gebraucht wird. Der Eintrag steht auch im Kontextmenü des GroupWise-Kontos und seiner Ordner in der Ordnerliste. Ihn gibt es nur in der Ansicht *E-Mail*; in Kalender, Kontakten, Aufgaben und Notizen fehlt er auch im Menü `Datei`. Er erscheint, wenn ein Ordner des Kontos oder das Konto selbst ausgewählt ist, und bereitet dann auch Kalender und Adressbücher dieses Kontos vor. Bei Proxy-Konten fehlt er, sie werden nicht vorbereitet.

| Option | Wirkung |
|---|---|
| Die Nachrichten der letzten … Tage laden | Lädt alle Nachrichten dieses Zeitraums, die noch nicht im Zwischenspeicher sind (Vorgabe: 30 Tage), wahlweise aus allen Mail-Ordnern oder nur aus Mailbox und Aktenschrank mit seinen Unterordnern. Papierkorb, Junk-Mail und Suchergebnis-Ordner bleiben außen vor. |
| Kalender, Aufgaben- und Notizlisten abgleichen | Gleicht alle Kalender des Kontos mit dem Server ab, auch die gerade nicht geöffneten. Evolution hält sie ohnehin vollständig vor, nicht nur einen Zeitraum; per Proxy geöffnete Kalender anderer Benutzer bleiben außen vor. |
| Adressbücher abgleichen | Gleicht die eigenen und freigegebenen Adressbücher ab. Das GroupWise-Adressbuch des Systems nur auf Wunsch, weil es groß sein kann. |
| Künftig automatisch aktuell halten | Schaltet die Kontooption „Ordnerinhalte für den Offline-Betrieb lokal kopieren“ ein, begrenzt auf dieselbe Zahl an Tagen. Evolution lädt neue Nachrichten dann von selbst; ein erneutes Vorbereiten ist nicht nötig. Ist der Haken schon gesetzt und Sie nehmen ihn heraus, schaltet das die Kontooption wieder aus. |

![Für den Offline-Betrieb vorbereiten](Offline-vorbereiten.png)

Mit `Vorbereiten` läuft die Arbeit im Hintergrund; die Statuszeile zeigt den Fortschritt, mit dem Knopf daneben brechen Sie ab. Am Ende meldet ein Fenster, wie viele Nachrichten geladen wurden und welche Kalender und Adressbücher abgeglichen sind, und was gegebenenfalls nicht geklappt hat. Danach können Sie Evolution vom Netz nehmen.

## 4.8 Proxy-Zugriff auf andere Postfächer

Hat Ihnen ein anderer Benutzer im GroupWise-Client Proxy-Rechte auf sein Postfach gegeben, können Sie es in Evolution als **Proxy-Konto** neben Ihrem eigenen Konto öffnen. Der GroupWise-Client schaltet dafür das ganze Fenster auf das andere Postfach um; in Evolution stehen beide Postfächer gleichzeitig in der Ordnerliste. Name und Ordner eines Proxy-Kontos erscheinen in **grauer Schrift**. Zum Proxy-Konto gehören auch die Kalender (mit Unterkalendern), Aufgaben- und Notizlisten und die persönlichen Adressbücher des anderen Benutzers; sie stehen in den jeweiligen Ansichten unter der Überschrift des Proxy-Kontos.

So richten Sie ein Proxy-Konto ein:

1. Klicken Sie in der Ordnerliste mit der rechten Maustaste auf Ihr GroupWise-Konto und wählen Sie `GroupWise-Einstellungen …`.

2. Die Registerkarte **Proxy-Konten** listet alle Benutzer, die Ihnen Proxy-Rechte gegeben haben. Die Spalte „In Evolution“ zeigt, für wen es schon ein Konto gibt.

3. Wählen Sie den Benutzer aus und klicken Sie auf `Als Konto einrichten` (bzw. `Konto entfernen`). Mit `OK` legt Evolution das Konto an oder entfernt es.

![GroupWise-Einstellungen, Registerkarte Proxy-Konten](Einstellungen-Proxy-Konten.png)

Ein Proxy-Konto heißt „*Name* (Proxy)“ und ist ein eigenständiges Konto: Sie können es unter `Bearbeiten → Einstellungen → E-Mail-Konten` umbenennen, deaktivieren oder entfernen – mit seinen Kalendern und Adressbüchern –, ohne Ihr eigenes Konto zu berühren. Es meldet sich mit Ihrem eigenen Passwort als Proxy am anderen Postfach an; beim Einrichten legt Evolution Ihr Passwort dafür auch für das Proxy-Konto im Schlüsselbund ab. Ändern Sie Ihr GroupWise-Passwort, fragt Evolution beim Proxy-Konto einmal danach. Zum Konto gehört eine Absenderidentität mit Namen und Adresse des anderen Benutzers:

- **Lesen**: alle Ordner des anderen Postfachs, wie beim eigenen Konto.

- **Kalender**: Die Kalender, Aufgaben- und Notizlisten des Proxy-Kontos sind anfangs **nicht angekreuzt**, also nicht sichtbar; kreuzen Sie in der Kalenderliste an, was Sie sehen möchten – zum Beispiel die Ressource eines Besprechungsraums. Hat der andere Benutzer Ihnen das Schreibrecht für Termine (bzw. Aufgaben, Erinnerungsnotizen) gegeben, können Sie darin Einträge anlegen, ändern und löschen; sonst nur lesen. Erinnerungen für seine Termine erhalten Sie nicht.

- **Adressbücher**: seine persönlichen Adressbücher (lesen und schreiben), ohne Autovervollständigung beim Schreiben; das GroupWise-Adressbuch haben Sie ja schon im eigenen Konto.

- **Senden**: Wählen Sie beim Schreiben die Identität des Proxy-Kontos als Absender. Die Nachricht geht über die Proxy-Anmeldung im Namen des anderen Benutzers hinaus, wie im GroupWise-Client, und liegt danach in dessen Ausgangsnachrichten.

- **Rechte**: Es gelten die Rechte, die der andere Benutzer Ihnen gegeben hat. Ohne Schreibrecht für Mail ist das Konto schreibgeschützt (kein Verschieben, Löschen, Senden, Gelesen-Status). Ohne Leserecht für Mail verbindet es sich nicht und meldet das.

- **Einstellungen**: Mit dem Proxy-Recht „Einstellungen, Regeln und Ordner ändern“ bearbeiten Sie über das Kontextmenü des Proxy-Kontos (`GroupWise-Einstellungen …`) die Abwesenheit und die Junk-Mail-Einstellungen des anderen Postfachs, und das Untermenü `GroupWise-Junkmail` wirkt auf dessen Listen.

- Nimmt der andere Benutzer die Proxy-Rechte zurück, steht das Konto auf der Registerkarte mit dem Vermerk „Zugriff nicht mehr gewährt“; entfernen Sie es dort.

- Proxy-Konten aus älteren Versionen (0.3, 0.4) führt die Registerkarte mit dem Vermerk „Konto wird mit OK neu eingerichtet“; mit `OK` werden sie in der neuen Form angelegt.

### Aus einem anderen Postfach senden, ohne Proxy-Konto

Zum Senden brauchen Sie kein Proxy-Konto: Alle Benutzer und Ressourcen, die Ihnen Proxy-Rechte gegeben haben, stehen beim Schreiben einer Nachricht im Feld `Von` Ihres eigenen Kontos zur Auswahl, wie im GroupWise-Client. Wählen Sie dort den gewünschten Absender; die Nachricht geht dann über eine Proxy-Anmeldung aus dessen Postfach hinaus und liegt danach in dessen Ausgangsnachrichten. Voraussetzung ist das Proxy-Recht zum Schreiben von Mail, sonst meldet Evolution beim Senden, dass das Recht fehlt.

- Die Liste wird bei jeder Anmeldung des Kontos mit der Proxy-Liste von GroupWise abgeglichen: neue Einträge kommen hinzu, zurückgenommene verschwinden.

- Die Einträge stehen in den Kontoeinstellungen unter `Identität` bei den `Aliasen`. Aliase, die Sie dort selbst eingetragen haben, bleiben erhalten; einen von GroupWise stammenden Eintrag zu löschen, hilft nicht, er kommt bei der nächsten Anmeldung wieder.

- Die weiteren (sekundären) Internet-Adressen eines Postfachs, die der GroupWise-Client zusätzlich anbietet, stehen nicht zur Auswahl.

Brauchen Sie von einem anderen Benutzer nur den Kalender, genügt ein **Proxy-Kalender** unter Ihrem eigenen Konto, ohne Proxy-Konto (siehe [Abschnitt 5.1](#kal-proxy)). Für Benutzer, für die Sie ein Proxy-Konto eingerichtet haben, stehen die Kalender nur beim Proxy-Konto.

## 4.9 Ordner freigeben

Einen eigenen Ordner können Sie für andere GroupWise-Benutzer freigeben: Er erscheint dann auch in deren Ordnerliste, mit den Rechten, die Sie vergeben. Anders als beim Proxy-Zugriff (4.8), der das ganze Postfach öffnet, betrifft eine Freigabe nur diesen einen Ordner – auf Wunsch mit seinen Unterordnern.

Wie im GroupWise-Client ist die Freigabe ein Reiter (Registerkarte) der Ordnereigenschaften. Wählen Sie im Kontextmenü des Ordners `Freigabe …` (direkt über `Eigenschaften`; öffnet die Eigenschaften gleich mit diesem Reiter) oder `Eigenschaften` und dort den Reiter `Freigabe`. Den Reiter gibt es bei Ordnern, die Sie selbst angelegt haben, und bei Ordnern, die andere für Sie freigegeben haben; Systemordner wie die Mailbox haben ihn nicht. Er erscheint einen Augenblick nach dem Dialog, sobald der Server geantwortet hat.

- **Nicht freigegeben / Freigegeben für**: „Nicht freigegeben“ entzieht den Ordner allen Benutzern der Liste.

- **Name**: Tippen Sie einen Namen oder eine E-Mail-Adresse – Evolution schlägt Einträge aus dem GroupWise-Adressbuch des Systems vor – und setzen Sie den Benutzer mit `Benutzer hinzufügen` auf die Liste. Oder wählen Sie über den Knopf mit dem Adressbuch aus: Der Auswahldialog öffnet sich mit dem GroupWise-Adressbuch des Systems, denn nur dessen Benutzer können eine Freigabe erhalten; wen Sie dort auswählen, steht nach dem Schließen des Dialogs gleich in der Liste. Der Server prüft dabei, ob es den Benutzer im GroupWise-System gibt.

- **Freigabeliste**: Name, Status und Zugriff. Der Status zeigt, wie weit der Benutzer mit der Freigabe ist: *Neu* (noch nicht gesendet), *Ausstehend*, *Geöffnet* (die Benachrichtigung wurde gelesen), *Akzeptiert* oder *Gelöscht*. `Benutzer entfernen` entzieht dem markierten Benutzer den Ordner.

- **Weiterer Zugriff**: Lesen darf jeder Benutzer der Liste; `Hinzufügen`, `Bearbeiten` und `Löschen` vergeben Sie je Benutzer zusätzlich.

- **Alle Unterordner freigeben**: lässt sich nur zusammen mit neuen Benutzern setzen – der Server übernimmt die Angabe später nicht mehr.

![Ordnereigenschaften, Reiter Freigabe](Ordner-Freigabe.png)

Der Eigenschaftendialog von Evolution kennt nur `Schließen`, kein „Abbrechen“. Die Freigabe hat deshalb einen eigenen Knopf: `Freigabe übernehmen` sendet, was Sie eingestellt haben, an den Server; die Liste zeigt danach den neuen Stand. Sind neue Benutzer dabei, fragt Evolution vorher nach Betreff und Mitteilung der **Benachrichtigung über freigegebenen Ordner**, die diese Benutzer erhalten; `Abbrechen` dort sendet nichts. Schließen Sie die Eigenschaften mit Änderungen, die noch nicht übernommen sind, fragt Evolution, ob es sie `Übernehmen` oder `Verwerfen` soll.

**Proxy-Konten:** Auch die Ordner eines Proxy-Kontos (4.8) lassen sich so freigeben, soweit Ihre Proxy-Rechte in diesem Postfach reichen – wichtig etwa für Ressourcen, die nur über den Proxy-Zugriff verwaltet werden. Die Benachrichtigung kommt dann vom Postfach des Proxy-Kontos.

Der Empfänger nimmt die Freigabe an (siehe unten); entziehen Sie ihm den Ordner wieder, verschwindet er aus seiner Ordnerliste.

**Symbole in der Ordnerliste:** Der GroupWise-Client setzt ein kleines Benutzer-Symbol an den Ordner – grün links für Ordner, die Sie freigegeben haben, blau rechts für angenommene Freigaben anderer. Evolution verwendet stattdessen zwei eigene Ordnersymbole:

| Ordner | Symbol in Evolution |
|---|---|
| von Ihnen für andere freigegeben | Ordner mit dem Teilen-Zeichen (drei verbundene Punkte) auf der Vorderseite |
| von anderen für Sie freigegeben | Ordner mit einem Netzwerkanschluss darunter |

Das Symbol wechselt, sobald Sie eine Freigabe übernommen oder aufgehoben haben.

### Eigentum übertragen

Einen freigegebenen Mailordner können Sie ganz an einen Teilnehmer abgeben, zum Beispiel wenn die Zuständigkeit wechselt. Markieren Sie in der Freigabeliste einen Benutzer mit dem Status „Angenommen“ und klicken Sie auf `Eigentum übertragen …`. Der Dialog `Eigentum übertragen` fragt nach `Betreff` und `Mitteilung` der Aufforderung, die der Benutzer erhält; `Senden` schickt sie ab. In der Freigabeliste steht der Benutzer danach mit dem Status „Eigentum angeboten“.

- Der Ordner wechselt erst, wenn der Benutzer die Aufforderung annimmt. Er gehört dann mit seinem gesamten Inhalt zu dessen Postfach und **verschwindet aus Ihrem Postfach**. Anders als im GroupWise-Client können Sie dabei nicht Teilnehmer bleiben; der neue Eigentümer kann den Ordner aber wieder für Sie freigeben.

- Solange der Benutzer nicht angenommen hat, bleibt alles beim Alten.

- Offene Änderungen an der Freigabe müssen vorher mit `Freigabe übernehmen` gesendet sein.

- Für Kalender und Adressbücher gibt es die Übertragung nicht.

**Eigentum übernehmen:** Bietet Ihnen jemand das Eigentum an einem Ordner an, den er für Sie freigegeben hat, erhalten Sie in der Mailbox eine Benachrichtigung. Öffnen Sie sie wie eine Freigabe (siehe unten): Statt des Dialogs zum Annehmen fragt Evolution dann, ob Sie den Ordner übernehmen wollen; `Eigentum übernehmen` macht Sie zum Eigentümer. Der Ordner ist danach Ihr eigener und nicht mehr freigegeben.

### Eine Freigabe annehmen

Gibt ein anderer Benutzer einen Ordner für Sie frei, erhalten Sie in der Mailbox die Nachricht **Benachrichtigung über freigegebenen Ordner: …**. Ein Doppelklick auf die Nachricht öffnet – wie das Öffnen im GroupWise-Client – den Dialog **Freigegebenen Ordner installieren**; ebenso der Eintrag `Freigegebenen Ordner installieren …` im Menü `Nachricht` (er erscheint nur bei solchen Nachrichten). Den Text der Benachrichtigung lesen Sie in der Vorschau oder über `In neuem Fenster öffnen`. Der Dialog zeigt, wer welchen Ordner freigibt, die Mitteilung des Absenders und Ihre Zugriffsrechte, und fragt:

- **Name** – wie der Ordner bei Ihnen heißen soll; vorbelegt ist sein Name beim Eigentümer.

- **Beschreibung** – frei wählbar.

- **Position** – der Ordner, in dem der neue Ordner angelegt wird; vorgewählt ist der Aktenschrank. Der Baum beginnt wie im GroupWise-Client mit dem Basisordner des Postfachs: Markieren Sie ihn, um den Ordner neben dem Aktenschrank anzulegen. Die übrigen Systemordner dieser Ebene sind zur Orientierung grau mit aufgeführt; in sie lässt sich nichts einhängen. Die Reihenfolge innerhalb eines Ordners bestimmt Evolution selbst, „Nach oben/Nach unten“ wie im GroupWise-Client gibt es deshalb nicht.

![Freigegebenen Ordner installieren](Freigabe-installieren.png)

`Installieren` nimmt die Freigabe an: Der Ordner erscheint in der Ordnerliste, und die Benachrichtigung verschwindet aus der Mailbox. Ablehnen müssen Sie eine Freigabe nicht – wer sie nicht annimmt, lässt die Nachricht liegen oder löscht sie. Das geht auch in einem Proxy-Konto, etwa um für eine Ressource eine Freigabe anzunehmen.

Bei einem Ordner, den ein anderer Benutzer für Sie freigegeben hat, zeigt der Reiter den Eigentümer und Ihre Rechte; ändern lässt sich dort nichts.

**Ihre Rechte in einem solchen Ordner:** Lesen dürfen Sie immer. Ohne das Recht *Hinzufügen* lässt sich nichts in den Ordner verschieben oder kopieren, ohne das Recht *Löschen* lassen sich seine Nachrichten weder löschen noch in einen anderen Ordner verschieben (kopieren geht). Evolution sagt Ihnen dann, welches Recht fehlt; eine zum Löschen markierte Nachricht erscheint beim nächsten Abgleich wieder. Ändert der Eigentümer Ihre Rechte, gelten die neuen nach dem nächsten Einlesen der Ordnerliste.

Nachrichten in einem solchen Ordner lesen Sie wie alle anderen. GroupWise-interne Nachrichten gibt der Server dort allerdings nicht als Ganzes heraus; Evolution setzt sie aus Text, HTML-Fassung und Anhängen zusammen. In eine solche Nachricht eingebettete GroupWise-Nachrichten fehlen dabei.

> **Neu einlesen nach dem Freigeben:** Der Server führt einen freigegebenen Ordner unter einer anderen Kennung als einen nicht freigegebenen. Nach dem ersten Freigeben oder dem Aufheben der Freigabe liest Evolution die Nachrichtenliste dieses Ordners deshalb beim nächsten Start einmal neu ein.

# 5 Kalender

## 5.1 Die Kalender eines Kontos

In der Kalenderansicht stehen unter dem Namen des Kontos, in dieser Reihenfolge:

1. **Kalender** – der GroupWise-Hauptkalender. Er zeigt die Termine, die in keinem Unterkalender liegen.

2. **Ihre Unterkalender** (zum Beispiel „Privat“ oder „Schulungen“) – jeweils als eigener Kalender, in der Farbe, die er in GroupWise hat. Ein Termin aus „Privat“ steht in Evolution nur in „Privat“, auch wenn der GroupWise-Client ihn zusätzlich im Hauptkalender anzeigt.

3. **Proxy-Kalender** – die Kalender anderer Benutzer, die Ihnen Proxy-Rechte eingeräumt haben und die Sie im GroupWise-Client oder in Evolution (siehe unten) als Proxy-Kalender hinzugefügt haben. Ein Proxy-Kalender ist immer der gesamte Kalender des anderen Benutzers, mit den Terminen seiner Unterkalender. Evolution meldet sich dafür mit Ihrem Passwort als Proxy am anderen Postfach an. Den Besitzer erkennt es an seiner eindeutigen Kennung, auch wenn der Kalender oder der Benutzer umbenannt wurde. Eine Besprechung, an der Sie selbst ebenfalls teilnehmen, zeigt Evolution wie der GroupWise-Client nur einmal: in Ihrem eigenen Kalender bzw. Unterkalender und in dessen Farbe, nicht noch einmal im Proxy-Kalender. Fahren Sie mit der Maus über einen Termin eines Proxy-Kalenders, nennt die Kurzinfo den Eigentümer als „Organisator“. Im Termin-Editor erscheint dieser Eintrag nicht; der Termin bleibt ein normaler Termin.

4. **Freigegebene Kalender** – Kalender, die andere Benutzer für Sie freigegeben haben, mit dem Namen des Besitzers in Klammern.

![Die Kalender eines Kontos: Hauptkalender, Unterkalender, freigegebener Kalender](Kalenderliste.png)

In einem Proxy-Kalender können Sie so viel, wie der andere Benutzer Ihnen als Proxy für Termine erlaubt hat: mit dem Schreibrecht legen Sie dort Termine an, ändern und löschen sie, sonst ist der Kalender nur lesbar. In einem freigegebenen Kalender gilt, was der Eigentümer Ihnen erlaubt hat (siehe [5.8](#kal-freigabe)). Für beide gibt es keine Erinnerungen. Abonnierte Internet-Kalender, die GroupWise selbst abruft, werden nicht angezeigt – solche Kalender kann Evolution bei Bedarf direkt abonnieren.

Evolution gleicht die Kalender alle 15 Minuten mit dem Server ab, sodass Änderungen aus dem GroupWise-Client von selbst erscheinen. Schneller geht es mit der Kontooption „Den Server alle … Sekunden nach Änderungen fragen“ (Kapitel 3, Kontooptionen): Dann erscheinen sie innerhalb des dort eingestellten Abstands, mit der Sofort-Meldung des Servers nach wenigen Sekunden. Abgeglichen wird dabei nur der Kalender, in dem sich etwas geändert hat; alle Kalender des Postfachs nur dann, wenn der Server keinen nennt (bei Antworten auf Einladungen und erledigten Aufgaben). Das Intervall können Sie in den Eigenschaften eines Kalenders ändern.

### Einen Proxy-Kalender hinzufügen

Klicken Sie in der Kalenderliste mit der rechten Maustaste auf einen Kalender Ihres GroupWise-Kontos und wählen Sie `Proxy-Kalender hinzufügen …`. Der Dialog `Proxy-Kalender hinzufügen` bietet unter `Benutzer` alle Benutzer und Ressourcen an, die Ihnen Proxy-Rechte gegeben haben und deren Kalender noch nicht eingerichtet ist. Mit `Name` und `Farbe` legen Sie fest, wie der Kalender in der Liste erscheint; vorgeschlagen wird der Name des Benutzers mit dem Zusatz „(Proxy)“, zum Beispiel „Erika Muster (Proxy)“; `Hinzufügen` richtet ihn ein.

![Proxy-Kalender hinzufügen](Proxy-Kalender.png)

- Über das Kontextmenü des Proxy-Kalenders ändern Sie später den Namen (`Umbenennen …`) und die Farbe (`Eigenschaften`); `Kalender löschen` entfernt ihn nach einer Rückfrage wieder aus der Liste. Dabei wird nichts im Postfach des anderen Benutzers gelöscht.

- Ein in Evolution hinzugefügter Proxy-Kalender wird **nur in Evolution** gespeichert: GroupWise lässt das Anlegen seiner eigenen Proxy-Kalender von außen nicht zu. Im GroupWise-Client und auf anderen Rechnern erscheint er deshalb nicht. Umgekehrt zeigt Evolution die im GroupWise-Client hinzugefügten Proxy-Kalender von selbst an; diese lassen sich nur dort umbenennen und entfernen.

- So gibt es zwei Stufen des Proxy-Zugriffs: das **Proxy-Konto** für das ganze Postfach mit Mail, Kalendern und Einstellungen ([4.8](#mail-proxy)) und den **Proxy-Kalender** allein für die Termine.

## 5.2 Termine und Serien

- Termine mit Ort, Beschreibung, Status (belegt, vorläufig, frei, abwesend) und Erinnerung werden in beide Richtungen übertragen. Zeiten stehen in Ihrer Zeitzone.

- **Beginn und Ende im Termin-Editor**: Ändern Sie bei einem GroupWise-Termin den Beginn, wandert das Ende mit – der Termin behält seine Länge, wie im GroupWise-Client. Ändern Sie das Ende, bleibt der Beginn stehen. (Evolution selbst lässt das Ende stehen und ändert so die Länge.)

- Einen Termin zu bearbeiten ändert nichts daran, in welchem Kalender er liegt – gleich, welcher Kalender in der Liste links gerade ausgewählt ist. Verschoben wird er nur, wenn Sie im Editor das Feld **Kalender** ändern.

- **Ganztägige Termine** reichen wie in GroupWise über ganze Tage.

- **Erinnerungen**: GroupWise kennt eine Erinnerung je Termin, vor Beginn. Evolution zeigt sie für den Hauptkalender und Ihre Unterkalender an.

**Serien**: GroupWise legt jeden Termin einer Serie einzeln an; die Termine tragen aber die Wiederholungsregel und gehören erkennbar zusammen. Evolution zeigt eine solche Serie als **einen sich wiederholenden Termin** mit seiner Regel (im Termin-Editor unter `Wiederholung`). Ein Termin der Serie, der in GroupWise gelöscht wurde, erscheint als Ausnahme; einer, der verlegt oder einzeln geändert wurde, als abweichender Einzeltermin der Serie. Maßgeblich sind immer die Termine, die es in GroupWise wirklich gibt: Die Serie endet in Evolution mit ihrem letzten vorhandenen Termin. Evolution kennzeichnet die Termine einer Serie mit dem Wiederholungs-Symbol (zwei Pfeile) und abweichende Einzeltermine mit einer Stecknadel; haben Sie in GroupWise jeden Termin einer Serie einzeln benannt, tragen deshalb alle bis auf einen die Stecknadel. **Ändern und Löschen**: Evolution fragt bei einem Termin einer Serie wie der GroupWise-Client, was gemeint ist – **Nur diese Instanz**, **Diese und zukünftige Instanzen** oder **Alle Instanzen** (im GroupWise-Client: diese Nachricht, von dieser Nachricht an vorwärts, alle Nachrichten).

   - *Nur diese Instanz* ändert oder löscht den einen Termin in GroupWise; er wird zum abweichenden Einzeltermin bzw. zur Ausnahme der Serie.

   - *Alle Instanzen* ändert alle Termine der Serie, die ihr noch folgen; einzeln abgeänderte Termine behalten ihre Abweichung. Auch die Uhrzeit der ganzen Serie lässt sich so verschieben. `Löschen` mit „alle“ löscht die ganze Serie.

   - *Diese und zukünftige Instanzen* löschen beendet die Serie an dieser Stelle: Die früheren Termine – die ja stattgefunden haben – bleiben erhalten. Beim Ändern trennt Evolution die Serie: Die folgenden Termine werden gelöscht und als neue Serie angelegt.

- Beim Ändern stellt Evolution die Frage beim Speichern; zum Löschen stehen im Kontextmenü eines Serientermins `Diese Wiederholung löschen …`, `Dieses und alle zukünftigen Vorkommen löschen …` und `Alle Wiederholungen löschen …`. Die Warnung vor einer Überschneidung mit belegter Zeit ([5.7](#kal-reisezeit)) prüft bei einer Serie jeden ihrer nächsten Termine einzeln. Ändern Sie die Zeit eines Termins der Serie, kommt die Frage nach dem Umfang deshalb zuerst, und geprüft wird, was Sie gewählt haben: nur dieser Termin, er und die folgenden oder alle künftigen Termine der Serie. Jede Änderung wird Termin für Termin nach GroupWise geschrieben; bei langen Serien dauert das einen Moment. Solange zeigt Evolution das Fenster **Serie wird gespeichert**. **Nicht möglich** ist, einer Serie Termine hinzuzufügen oder ihre Regel auf andere Tage zu ändern (GroupWise legt die Termine einer Serie beim Anlegen an) – löschen Sie dann die nicht mehr gewünschten Termine und legen Sie eine neue Serie an; Evolution meldet das. Kopieren oder verschieben Sie eine Serie in einen anderen Kalender, wird sie dort als neue Serie angelegt. Alte Serien, die GroupWise ohne Regel führt (angelegt mit sehr alten Versionen), erscheinen weiterhin als einzelne Termine. Eine neue Serie (täglich, wöchentlich, monatlich, jährlich) legen Sie in Evolution wie gewohnt mit einer Wiederholung an; Ausnahmen, die Sie dabei auf der Seite `Wiederholung` eintragen (etwa das Wochenende einer täglichen Serie), werden übernommen – für diese Tage entsteht kein Termin.

- Ein neuer Termin in einem Unterkalender wird direkt in diesem Unterkalender angelegt, bei Serien jeder einzelne Termin.

- Ein Termin, den Sie in GroupWise angefangen und noch nicht gespeichert oder gesendet haben (er liegt dort in „In Arbeit“), erscheint nicht im Kalender.

## 5.3 Besprechungen und Einladungen

Besprechungen verschickt und beantwortet GroupWise selbst. Evolution sendet für diese Kalender keine eigenen Einladungs-E-Mails.

- **Delegieren**: Eine empfangene Besprechung geben Sie mit `Delegieren und löschen …` im Kontextmenü des Termins weiter (bei einer Serie nur den gewählten Termin), oder in der Mailbox mit `Delegieren und löschen …` ([4.1](#mail-ordner)). GroupWise lädt die Delegierten ein und benachrichtigt den Organisator; Evolution verschickt dafür keine eigene E-Mail. Wie im GroupWise-Client wird die Besprechung danach bei Ihnen gelöscht. Eigene persönliche Termine lassen sich nicht delegieren, auch im GroupWise-Client nicht.

- **Einladen**: Legen Sie einen Termin mit Teilnehmern an und senden Sie ihn. Die Teilnehmer erhalten eine GroupWise-Einladung; ihre Antworten erscheinen am Termin. Wie im GroupWise-Client stehen Sie selbst – genauer: der Inhaber des gewählten Kalenders – bei einer neuen Besprechung bereits als Teilnehmer in der Liste, mit dem Status „Angenommen“. Wählen Sie oben einen anderen GroupWise-Kalender, tauscht Evolution den Eintrag aus. Lassen Sie den Eintrag stehen: An Ihrer eigenen Kopie der Besprechung hängen Ihre Erinnerung, Ihre Kategorien und Ihre Reisezeit ([5.7](#kal-reisezeit)). Ohne ihn hat die Besprechung keine Reisezeit – und wie im GroupWise-Client erscheint sie dann auch nicht in Ihrem Kalender, sondern nur in den Ausgangsnachrichten. Eine Annahmeregel für eigene Termine (z. B. „eigenen Termin akzeptieren“) greift wie beim GroupWise-Client.

- **Ändern**: Eine geänderte Besprechung wird erneut an die Teilnehmer gesendet. Ihre persönlichen Angaben – Erinnerung und ein für sich selbst geänderter Betreff – betreffen nur Ihre eigene Kopie und lösen keinen neuen Versand aus.

- **Neu von überall**: `Neu → Besprechung` (ebenso Termin, Aufgabe, Notiz) legt den Eintrag in dem Kalender oder der Liste an, die in der Kalender-, Aufgaben- oder Notizansicht ausgewählt ist – auch wenn Sie gerade eine andere Ansicht (etwa die Nachrichten) vor sich haben und diese Auswahl nicht sehen. Wäre das dann das Postfach eines anderen Benutzers (ein Proxy-Konto, ein Proxy- oder freigegebener Kalender), nimmt Evolution mit GroupWise stattdessen den Kalender bzw. die Liste Ihres Hauptkontos: Organisator einer neuen Besprechung sind dann Sie und nicht zufällig der Benutzer, dessen Kalender zuletzt ausgewählt war. Im Editor können Sie Kalender und Organisator wie gewohnt ändern. Legen Sie den Eintrag in seiner eigenen Ansicht an (eine Besprechung in der Kalenderansicht), gilt wie bisher der dort ausgewählte Kalender – so setzen Sie eine Besprechung für einen anderen Benutzer an. Ist noch nie ein Kalender ausgewählt worden, verwendet Evolution seinen Standardkalender. Beim ersten Start mit einem GroupWise-Konto wird das der Kalender Ihres Hauptkontos (entsprechend die Aufgaben- und die Notizliste), solange noch „Auf diesem Rechner“ voreingestellt ist; einen anderen Standard legen Sie in den Eigenschaften eines Kalenders mit `Als Vorgabekalender markieren` fest.

- **Teilnehmer und Empfänger auswählen**: Beim Tippen eines Namens durchsucht Evolution die Adressbücher, die Sie unter `Bearbeiten → Einstellungen → Kontakte → Automatische Vervollständigung` angekreuzt haben. Dieselbe Auswahl gilt mit GroupWise auch im Dialog `Kontakte aus dem Adressbuch wählen`, den der Knopf `Teilnehmer …` einer Besprechung, zugewiesenen Aufgabe oder Notiz und die Knöpfe `An:`, `Kopie an:` und `Blindkopie an:` einer Nachricht öffnen: Im Feld `Adressbuch` steht beim Öffnen `Automatisch`, und Liste und Suche gehen über alle angekreuzten Adressbücher zugleich. Wählen Sie dort ein einzelnes Adressbuch, wenn Sie nur darin suchen möchten. (Das Feld für Blindkopien blenden Sie im Nachrichtenfenster mit `Ansicht → Blindkopie-Feld` ein.)

- **Löschen und Zurückziehen**: Löschen Sie eine Besprechung, die Sie selbst angesetzt haben, fragt Evolution wie der GroupWise-Client nach. Im Feld `Löschungsgrund` können Sie einen Kommentar zum Zurückziehen eingeben. `Löschen und benachrichtigen` zieht die Besprechung auch aus den Postfächern der Teilnehmer im GroupWise-System zurück; wer sie schon geöffnet oder angenommen hatte, erhält von GroupWise eine Mitteilung mit Ihrem Kommentar. `Nur für mich löschen` (bei anderen Konten heißt der Knopf „Ohne Benachrichtigung löschen“) entfernt sie nur aus Ihrem Kalender, wie „nur eigene Mailbox“ im GroupWise-Client: Sie nehmen nicht mehr teil, bei den Teilnehmern bleibt die Besprechung stehen. Sie liegt weiter im Ordner `Gesendete Objekte`; dort sehen Sie den Zustellstatus mit den Antworten und können sie später noch zurückziehen. Bei Besprechungen, die schon vorbei sind, bietet Evolution die Benachrichtigung nicht an.

- **Antworten**: Einladungen beantworten Sie in der Nachrichtenansicht (Annehmen, Vorläufig, Ablehnen), in der Nachrichtenliste über das Kontextmenü (`Akzeptieren`, `Vorläufig akzeptieren`, `Ablehnen`, siehe [4.1](#mail-ordner)) oder im Kalender über das Kontextmenü des Termins (`UAwg senden`). Die Antwort geht über GroupWise an den Organisator. Unbeantwortete Einladungen erscheinen im Kalender fett, vorläufig angenommene kursiv, abgelehnte durchgestrichen.

- **Teilnehmer in der Kurzinfo**: Fahren Sie mit der Maus über eine Besprechung, listet die Kurzinfo unter „Kommentare“ die Teilnehmer mit ihrer Antwort (angenommen, abgelehnt, vorläufig, noch keine Antwort). Bei mehr als acht Teilnehmern stehen dort nur die Benutzer, für die Sie als Proxy arbeiten; „… (+5)“ am Ende sagt, wie viele weitere Teilnehmer es gibt.

- **Ressourcen**: Räume und andere GroupWise-Ressourcen laden Sie wie Teilnehmer ein, auch über den Abschnitt „Ressourcen“ im Dialog hinter der Schaltfläche `Teilnehmer …`; GroupWise erhält sie wie vom GroupWise-Client als Teilnehmer (nicht als Blindkopie), mit ihrem Namen. Laden Sie eine Ressource vom Typ Ort ein (einen Raum) und hat die Besprechung noch keinen Ort, trägt Evolution wie der GroupWise-Client den Namen der Ressource als Ort ein – schon beim Schließen des Teilnehmer-Dialogs. Andere Ressourcen (z. B. ein Beamer) ändern den Ort nicht.

- **Frei/Belegt**: Die Verfügbarkeit interner Teilnehmer fragt Evolution bei GroupWise ab (Registerkarte „Planung“ im Termin-Editor).

- **Überschneidungen**: Speichern Sie einen neuen Termin oder einen mit geänderter Zeit, prüft Evolution wie der GroupWise-Client, ob er – samt seiner Vorbereitungs- und Reisezeit – belegte Zeit in Ihren Kalendern (Hauptkalender und Unterkalender) überschneidet, auch die Reisezeit anderer Termine. Dann fragt es mit einer Liste der betroffenen Termine nach; mit `Trotzdem speichern` speichern Sie, mit `Abbrechen` kehren Sie in den Editor zurück. Termine mit „Frei“, abgelehnte und ganztägige Termine zählen nicht.

![Rückfrage beim Löschen einer eigenen Besprechung](Besprechung-loeschen.png)

## 5.4 Termine zwischen Kalendern verschieben

Einen Termin verschieben Sie zwischen dem Hauptkalender und Ihren Unterkalendern auf zwei Wegen:

- im Kontextmenü des Termins mit `In Kalender verschieben …`, oder

- im Termin-Editor durch Auswahl eines anderen Kalenders oben und Speichern.

Der Termin bleibt dabei derselbe GroupWise-Termin; er wird auf dem Server verschoben, nicht neu angelegt. Eine Besprechung wird dabei weder zurückgezogen noch erneut versendet. Kopieren (`In Kalender kopieren …`) legt dagegen einen neuen, unabhängigen Termin an.

> **Hinweis:** Das Ziehen eines Termins auf einen Kalender in der Seitenleiste funktioniert in Evolution nicht zuverlässig – unabhängig von GroupWise, auch bei lokalen Kalendern. Verwenden Sie das Kontextmenü oder den Editor.

## 5.5 Kategorien

Die GroupWise-Kategorien eines Termins erscheinen in Evolution als Kategorien des Termins, mit den gleichen Namen wie die Beschriftungen bei E-Mail (die vordefinierten also als Wichtig, Persönlich, Zu erledigen, Später). Im Termin-Editor blenden Sie das Kategorienfeld mit `Ansicht → Kategorien` ein. Eine Kategorie, die GroupWise noch nicht kennt, wird dort angelegt. Bei Besprechungen gehören Kategorien zu Ihrer eigenen Kopie; sie lösen keinen neuen Versand aus.

Anders als im GroupWise-Client färben Kategorien Termine in Evolution nicht ein – die Farbe kommt immer vom Kalender.

## 5.6 Farbe und Eigenschaften

Über `Eigenschaften` im Kontextmenü eines Kalenders ändern Sie Farbe und Namen sowie das Abgleichintervall. Die Farbe aus GroupWise wird nur beim ersten Anlegen übernommen; Ihre Änderungen in Evolution bleiben erhalten. Die Reihenfolge der Kalender (Hauptkalender, Unterkalender, Proxy-Kalender, freigegebene Kalender) legt das Modul beim ersten Anlegen fest.

### Kalender anlegen, umbenennen und löschen

- **Anlegen**: `Datei → Neu → Kalender` oder `Neuer Kalender` im Kontextmenü der Kalenderliste. Wählen Sie im Dialog **Neuer Kalender** unter **Art** Ihr GroupWise-Konto, geben Sie Namen und Farbe an und bestätigen Sie: Der Kalender wird in GroupWise als persönlicher Kalender unter dem Hauptkalender angelegt, in dieser Farbe, und erscheint in der Kalenderliste.

- **Umbenennen**: `Umbenennen …` im Kontextmenü (der Name wird direkt in der Liste bearbeitet) oder das Feld **Name** in den `Eigenschaften` benennt den Kalender auch in GroupWise um. Den Menüeintrag bringt das GroupWise-Modul mit: Evolution selbst bietet das Umbenennen für Kalender eines Kontos nicht an. Bei einem Kalender, den ein anderer Benutzer für Sie freigegeben hat, ändert das nur Ihren Namen dafür; der Eigentümer in Klammern bleibt stehen.

- **Löschen**: `Kalender löschen` im Kontextmenü löscht den Kalender nach einer Rückfrage in GroupWise, **mit allen Terminen darin**. Ein für Sie freigegebener Kalender verschwindet dabei nur aus Ihrem Postfach; beim Eigentümer bleibt er bestehen.

Das gilt für Ihre eigenen Unterkalender und für Kalender, die andere für Sie freigegeben haben. Der Hauptkalender, die Aufgaben- und Notizliste sowie die im GroupWise-Client hinzugefügten Proxy-Kalender lassen sich weder umbenennen noch löschen (ein Name, den Sie dort vergeben, wird beim nächsten Abgleich zurückgesetzt); für in Evolution hinzugefügte Proxy-Kalender siehe [5.1](#kal-proxy); in Proxy-Konten legen Sie Kalender weiterhin im GroupWise-Client an. Weitere Aufgaben- oder Notizlisten kennt GroupWise nicht. Voraussetzung ist, dass das Konto verbunden ist.

## 5.7 Vorbereitungs- und Reisezeit

Wie im GroupWise-Client kann ein Termin eine Vorbereitungs- bzw. Reisezeit davor und danach haben. GroupWise belegt diese Zeiten mit eigenen Terminen „Before: *Betreff*“ und „After: *Betreff*“, und so zeigt sie auch Evolution – als belegte Zeit direkt vor und nach dem Termin.

**Festlegen:** Im Termin-Editor eines GroupWise-Kalenders gibt es die Registerkarte `Reisezeit` mit dem roten Auto – dem Symbol, mit dem der GroupWise-Client die Reisezeit aufruft. Dort geben Sie Stunden und Minuten ein, getrennt für `Vor dem Termin` und `Nach dem Termin`; die Minuten springen mit den Pfeilen in Schritten von 5. Ist `Reisezeiten vor/nach Termin sind gleich` angekreuzt, übernimmt die Zeit danach die Zeit davor. Beim Speichern legt GroupWise die Termine „Before:“ und „After:“ an oder passt sie an. Setzen Sie eine Zeit auf 0, verschwindet der zugehörige Termin wieder – wie im GroupWise-Client. Bei einer neuen Besprechung setzt Evolution die Reisezeit an Ihrer eigenen Kopie, sobald diese beim nächsten Abgleich – gleich nach dem Senden – vorliegt; die Termine „Before:“ und „After:“ erscheinen daher einen Moment später.

![Termin-Editor, Registerkarte Reisezeit](Reisezeit.png)

- Die Reisezeit gehört **nur Ihnen**: Laden Sie zu einer Besprechung ein, erhalten die Teilnehmer sie nicht. Umgekehrt können Sie auch bei einer erhaltenen Einladung Ihre eigene Reisezeit eintragen.

- Verschieben, ändern oder löschen Sie den **Termin selbst**, zieht GroupWise die Vorbereitungs- und Reisezeit mit: sie wandert mit, heißt wie der Termin und verschwindet mit ihm. Das gilt auch für `In Kalender verschieben …`; der bisherige Kalender gibt die Termine „Before:“ und „After:“ dabei gleich mit ab.

- Verschieben Sie einen der Termine „Before:“ oder „After:“, verschiebt Evolution stattdessen den ganzen Termin um dieselbe Zeit. Ziehen Sie ihn länger oder kürzer, wird das die neue Vorbereitungs- bzw. Reisezeit.

- Löschen lassen sich die Termine „Before:“ und „After:“ nicht einzeln – Evolution meldet das. Die Reisezeit entfernen Sie auf der Registerkarte `Reisezeit` des Termins selbst. Bei den Terminen „Before:“ und „After:“ gibt es diese Registerkarte nicht.

## 5.8 Kalender freigeben

Einen Unterkalender, den Sie selbst angelegt haben, können Sie wie einen Mailordner ([4.9](#mail-freigabe)) für andere GroupWise-Benutzer freigeben. Der Hauptkalender **Kalender** selbst lässt sich nicht freigeben – dafür gibt es den Proxy-Zugriff.

Wählen Sie im Kontextmenü des Kalenders `Freigabe …`. Es öffnet sich der Dialog **Freigabe von „…“** mit denselben Elementen wie der Reiter `Freigabe` eines Mailordners: **Nicht freigegeben / Freigegeben für**, das Namensfeld mit dem Adressbuch-Knopf, die Freigabeliste mit Status und Zugriff, die zusätzlichen Rechte **Hinzufügen**, **Bearbeiten** und **Löschen** sowie der Knopf `Freigabe übernehmen`. Neue Benutzer erhalten die **Benachrichtigung über freigegebenen Kalender**, deren Betreff und Mitteilung Sie vor dem Senden anpassen können. Der Eintrag erscheint bei eigenen Unterkalendern und bei Kalendern, die andere für Sie freigegeben haben (dort zeigt der Dialog nur den Eigentümer und Ihre Rechte), auch in Proxy-Konten.

### Eine Kalender-Freigabe annehmen

Die Nachricht **Benachrichtigung über freigegebenen Kalender: …** kommt in der Mailbox an. Ein Doppelklick darauf (oder `Nachricht → Freigegebenen Ordner installieren …`) öffnet den Dialog **Freigegebenen Kalender installieren** mit dem Absender, seiner Mitteilung, Ihren Rechten sowie Name und Beschreibung, unter denen der Kalender bei Ihnen erscheinen soll, und der **Farbe**, die er in Evolution und im GroupWise-Client bekommt (später in Evolution über die Eigenschaften des Kalenders änderbar). Eine Position gibt es hier nicht zu wählen: Der Kalender kommt zu Ihren anderen Kalendern. Nach `Installieren` erscheint er nach wenigen Sekunden in der Kalenderansicht, mit dem Namen des Eigentümers in Klammern.

### In einem freigegebenen Kalender arbeiten

| Recht | Was Sie damit können |
|---|---|
| Lesen (immer) | Die Termine sehen. |
| Hinzufügen | Neue Termine eintragen, auch durch Kopieren oder Verschieben aus einem anderen Kalender. |
| Bearbeiten | Vorhandene Termine ändern. |
| Löschen | Termine löschen. |

Fehlt ein Recht, lehnt Evolution die Änderung mit einer Meldung ab, die das fehlende Recht nennt. Haben Sie nur das Leserecht, ist der Kalender schreibgeschützt. Ändert der Eigentümer Ihre Rechte, gilt das in Evolution nach dem nächsten Verbinden des Kalenders (spätestens nach einem Neustart).

In einen freigegebenen Kalender gehören nur **Termine ohne Teilnehmer**; eine Besprechung legen Sie in Ihrem eigenen Kalender an. Kategorien, Erinnerungen sowie Vorbereitungs- und Reisezeit sind persönlich und werden für Termine fremder Kalender nicht gespeichert.

> **Freigabe oder Proxy?** Beides zeigt Ihnen Termine eines anderen Benutzers, aber auf verschiedene Weise. Eine **Freigabe** betrifft genau einen Unterkalender, den der Eigentümer dafür angelegt hat; Sie sehen nur, was in diesem Kalender liegt, und nehmen die Freigabe einmal an. Der **Proxy-Zugriff** öffnet das Postfach des anderen Benutzers mit den Rechten, die er Ihnen gegeben hat: Sie sehen dessen ganzen Kalender samt Besprechungen und Einladungen (private Einträge nur mit eigenem Recht) und können, als Proxy-Konto eingerichtet, in seinem Namen Termine anlegen und beantworten. Für einen gemeinsamen Team- oder Urlaubskalender ist die Freigabe das Richtige, für die Vertretung einer Person der Proxy-Zugriff.

# 6 Aufgaben und Notizen

Aufgaben und Notizen des GroupWise-Kalenders stehen in Evolution in der Aufgabenliste **Aufgaben** und der Notizliste **Notizen** des Kontos.

- **Aufgaben**: Betreff, Beschreibung, Fälligkeitsdatum, Priorität und Erledigt-Status werden in beide Richtungen übertragen. GroupWise kennt für Aufgaben nur Tage, keine Uhrzeiten, und keine Erinnerungen. In GroupWise heißen Aufgaben „Jobs“.

- **Überfällige Aufgaben**: GroupWise schiebt den Beginn einer überfälligen, noch offenen Aufgabe jeden Tag auf den aktuellen Tag weiter, damit sie im GroupWise-Client „heute“ erscheint; Evolution zeigt sie genauso. Bei einer erledigten Aufgabe zeigt Evolution als Beginn den Tag, an dem sie ursprünglich angelegt wurde – sonst läge ihr Beginn oft hinter der Fälligkeit.

- **Erledigte Aufgaben ausblenden**: Evolution zeigt erledigte Aufgaben durchgestrichen weiter an, auch sehr alte. Unter `Bearbeiten → Einstellungen → Kalender und Aufgaben → Anzeigen`, Abschnitt „Aufgabenliste“, blendet `Erledigte Aufgaben verbergen nach … Tagen` sie aus (zum Beispiel nach 0 Tagen: sofort). Sie bleiben in GroupWise erhalten und lassen sich dort wieder öffnen.

- **Notizen** (GroupWise-Erinnerungsnotizen) werden mit Datum und Text übertragen. Notizen in Unterkalendern erscheinen ebenfalls in der Notizliste des Kontos.

# 7 Adressbücher

In der Kontaktansicht stehen unter dem Namen des Kontos:

- **GroupWise-Adressbuch** – das Systemadressbuch Ihres GroupWise-Systems, nur lesbar.

- **Häufige Kontakte** und Ihre **persönlichen Adressbücher** – lesen und schreiben: Kontakte anlegen, ändern und löschen wird zu GroupWise übertragen.

- **Freigegebene Adressbücher** – Adressbücher, die andere Benutzer für Sie freigegeben haben, mit dem Namen des Eigentümers in Klammern; nur lesbar oder beschreibbar, je nach Freigabe.

Die Adressbücher werden lokal vorgehalten, damit die **Autovervollständigung** beim Schreiben schnell ist und offline funktioniert. Sie ist für die GroupWise-Adressbücher eingeschaltet; in den Eigenschaften eines Adressbuchs können Sie das ändern.

## Adressbücher anlegen, umbenennen und löschen

Wie bei den Kalendern ([5.6](#kal-anlegen)): `Datei → Neu → Adressbuch` oder `Neues Adressbuch` im Kontextmenü legt mit der **Art** Ihres GroupWise-Kontos ein persönliches Adressbuch in GroupWise an; `Umbenennen …` benennt es dort um, und `Adressbuch löschen` löscht es nach einer Rückfrage **mit allen Kontakten**. Ein Adressbuch, das ein anderer Benutzer für Sie freigegeben hat, können Sie ebenfalls umbenennen (nur für sich) und löschen (es verlässt dann nur Ihr Postfach). Das GroupWise-Adressbuch und „Häufige Kontakte“ lassen sich weder umbenennen noch löschen.

## Adressbücher freigeben

Ein persönliches Adressbuch geben Sie über `Freigabe …` in seinem Kontextmenü frei. Der Dialog **Freigabe von „…“** entspricht dem der Kalender ([5.8](#kal-freigabe)) und dem Reiter der Mailordner ([4.9](#mail-freigabe)), mit zwei Besonderheiten des Servers:

- Ein Adressbuch kennt nur **Lesen** oder **Lesen und Bearbeiten**; „Bearbeiten“ umfasst das Anlegen, Ändern und Löschen von Kontakten.

- Das Recht wird beim Hinzufügen eines Benutzers festgelegt und lässt sich danach **nicht mehr ändern**. Um es zu ändern, entfernen Sie den Benutzer, wählen `Freigabe übernehmen` und fügen ihn neu hinzu; er erhält dann eine neue Benachrichtigung und muss sie erneut annehmen.

Neue Benutzer erhalten die **Benachrichtigung über freigegebenes Adressbuch**. Entziehen Sie die Freigabe, verschwindet das Adressbuch beim Empfänger; der Server schickt ihm dabei die ursprüngliche Benachrichtigung noch einmal als gewöhnliche Nachricht (gleicher Betreff, Absender in der Form „benutzer.postamt.domäne“) – sie bietet nichts mehr an und kann gelöscht werden. Das GroupWise-Adressbuch und „Häufige Kontakte“ lassen sich nicht freigeben.

### Eine Adressbuch-Freigabe annehmen

Ein Doppelklick auf die Nachricht **Benachrichtigung über freigegebenes Adressbuch: …** in der Mailbox (oder `Nachricht → Freigegebenen Ordner installieren …`) öffnet den Dialog **Freigegebenes Adressbuch installieren** mit Absender, Mitteilung, Ihren Rechten sowie Name und Beschreibung. Vorbelegt ist der Name des Adressbuchs mit dem Eigentümer in Klammern. Nach `Installieren` erscheint das Adressbuch nach wenigen Sekunden in der Kontaktansicht. Ein nur zum Lesen freigegebenes Adressbuch ist in Evolution schreibgeschützt.

# 8 Grenzen und Hinweise

| Thema | Stand |
|---|---|
| Kalender anderer Benutzer | Proxy-Kalender unter dem eigenen Konto, die Kalender eines Proxy-Kontos und freigegebene Kalender sind nach den gewährten Rechten beschreibbar. In Evolution hinzugefügte Proxy-Kalender kennt nur Evolution. In einen freigegebenen Kalender gehören nur Termine ohne Teilnehmer. |
| Freigaben | Mailordner (4.9), Kalender (5.8) und Adressbücher (Kapitel 7) lassen sich freigeben und Freigaben anderer annehmen. Bei Adressbüchern kennt der Server nur Lesen oder Lesen und Bearbeiten, und das Recht eines Benutzers lässt sich nachträglich nicht ändern. Übertragen Sie das Eigentum eines Mailordners (4.9), bleiben Sie dabei anders als im GroupWise-Client nicht Teilnehmer. |
| Antworten mit anderem Absender | Antworten Sie mit einem Postfach, für das Sie Proxy sind, als Absender (4.8), verknüpft GroupWise die Antwort nicht mit dem Original (4.2). |
| Proxy-Konten | Neue Nachrichten werden bei jedem Abgleich über die ganze Ordnerliste ermittelt, da der POA in Proxy-Sitzungen keine Änderungsabfrage beantwortet. Mit der Kontooption „Den Server alle … Sekunden nach Änderungen fragen“ erscheinen sie trotzdem sofort. |
| Geklonte Rechner | Zwei Rechner mit derselben Maschinen-ID stören sich bei der Abfrage der Änderungen am selben Postfach gegenseitig (siehe Kontooptionen in Kapitel 3). |
| Signierte oder verschlüsselte Nachrichten | Im GroupWise-Client des Empfängers erscheint das Symbol für signiert bzw. verschlüsselt erst nach dem ersten Öffnen; PGP-verschlüsselte Nachrichten kann er nicht lesen (siehe 4.2). |
| Suchergebnisordner | zeigen über SOAP nur einen Teil der Treffer (siehe 4.6). |
| Serientermine | erscheinen als Serie mit ihrer Regel und lassen sich für einen, alle oder die folgenden Termine ändern und löschen (5.2). Termine hinzufügen und die Regel auf andere Tage ändern geht nicht. Sehr alte Serien ohne Regel erscheinen als einzelne Termine. |
| Abonnierte Internet-Kalender | werden ausgelassen. |
| Ziehen auf die Kalenderliste | in Evolution nicht zuverlässig; Kontextmenü oder Editor verwenden. |
| Wiederherstellen im Papierkorb | erst ab Evolution 3.56. |
| Flatpak | Evolution kann den Port für die Sofort-Meldungen nicht selbst öffnen; die Erweiterung passt nur zu der Evolution-Version, für die sie gebaut ist (siehe [Kapitel 2](#flatpak)). |

# 9 Fehlersuche

## Verbindung und Anmeldung

- **Zertifikatsfehler**: Bestätigen Sie die Rückfrage von Evolution mit `Dauerhaft akzeptieren` (Kapitel 3, „Zertifikat des POA“). Meldet Evolution die Verbindung trotzdem als unsicher, passt der Name im Zertifikat nicht zur Serveradresse des Kontos; das muss die GroupWise-Administration beheben. Nach dem Hinterlegen einer CA starten Sie Evolution und die Hintergrunddienste neu (`evolution --force-shutdown`).

- **Falsches Passwort**: Evolution fragt erneut. Ein im Schlüsselbund gespeichertes Passwort können Sie in den Kontoeinstellungen ändern.

- **Zweiter Faktor (AAF)**: Öffnet sich beim Anmelden ein Fenster mit der Anmeldeseite, bestätigen Sie den zweiten Faktor wie im Browser (siehe Kapitel 3, „Erweiterte Authentifizierung“). Eine kurze Verzögerung beim Öffnen von Kalender, Kontakten oder den GroupWise-Einstellungen ist normal – Evolution meldet sich dann im Hintergrund neu an. Kommt dabei eine Meldung, dass eine weitere Authentifizierung nötig ist, bestätigen Sie sie; das Fenster folgt gleich darauf.

- **Server auf einem anderen Post Office**: Der POA leitet die Anmeldung von selbst an den richtigen POA weiter.

## Diagnose-Ausgaben

Starten Sie Evolution aus einem Terminal mit Diagnose-Ausgaben, um genauer zu sehen, was passiert:

```
G_MESSAGES_DEBUG=evolution-groupwise evolution 2>&1 | tee /tmp/evolution.log
```

Die Kalender- und Adressbuchdienste laufen im Hintergrund; ihre Ausgaben stehen im Systemjournal:

```
systemctl --user set-environment G_MESSAGES_DEBUG=evolution-groupwise
evolution --force-shutdown
journalctl --user -f | grep evolution-calen
```

> **Datenschutz:** Die Diagnose-Ausgaben können Betreffzeilen, Adressen und Kennungen enthalten. Prüfen Sie sie, bevor Sie sie weitergeben.

## Werkzeug gw-cli

Das Kommandozeilenwerkzeug `gw-cli` (im Paket unter `/usr/lib64/evolution-groupwise/` bzw. `/usr/lib/…`) spricht direkt mit dem POA und hilft bei der Fehlersuche:

```
export GW_HOST=mail.firma.de GW_USER=benutzer     # Passwort wird abgefragt
gw-cli login          # Anmeldung und Benutzerdaten
gw-cli folders        # Ordnerliste, mit der Rolle der Kalender
gw-cli items ORDNER-ID 20
```

# 10 Vergleich mit dem GroupWise-Client

Diese Übersicht stellt die Funktionen des GroupWise-Clients für Windows denen von Evolution mit evolution-groupwise gegenüber. Sie folgt dem Aufbau des *GroupWise Client User Guide* (GroupWise 26, April 2026) und gibt den Stand von **Version 1.3.1** wieder; sie wird mit jeder Version fortgeschrieben.

## Vorhanden

| Bereich im GroupWise-Client | In Evolution |
|---|---|
| Ordnerliste und Systemordner; Ordner anlegen, umbenennen, verschieben, löschen | ja, in der Reihenfolge des Clients ([4.1](#mail-ordner)) |
| Mail lesen, schreiben, antworten, weiterleiten; Anlagen, Entwürfe | ja; die Empfänger erhalten eine echte GroupWise-Nachricht, Antworten sind mit dem Original verknüpft ([4.2](#mail-senden)) |
| Große Anlagen über Filr senden | ja, als Links im Text, einzelne Anlagen auch unabhängig von der Größe ([4.2](#mail-filr)); Dateien aus Filr anhängen oder Anlagen in Filr speichern fehlt; die Filr-Vorgaben der Client-Optionen gelten nicht. Dateien mit abgelaufenem Link löscht Evolution einmal am Tag |
| Telefonnachrichten senden und empfangen | ja ([4.2](#mail-telefon)) |
| S/MIME: signiert oder verschlüsselt senden und empfangen | ja, mit Evolutions eigenem S/MIME, dazu PGP ([4.2](#mail-krypto)) |
| Sendeoptionen für Mail | ja: Privat, Klassifizierung, Kategorien, „Antwort angefordert“, Verfallsdatum, verzögerte Zustellung, verborgener Betreff und Rückmeldung beim Löschen ([4.2](#mail-sendeoptionen)); Priorität und „Lesebestätigung anfordern“ (Rückmeldung beim Öffnen, [4.2](#mail-lesebestaetigung)) im Menü „Optionen“. Bei empfangenen Nachrichten stehen die Optionen über dem Text; einen verborgenen Betreff zeigt Evolution normal an. |
| Gesendete Objekte: Zustellstatus, Zurückziehen, Erneut senden | ja ([4.2](#mail-senden)) |
| Signaturen | ja, mit GroupWise abgeglichen; Platz in Antworten wie bei GroupWise nach einer Einstellung ([Kapitel 3](#gw-gewohnheiten)) |
| Kategorien; Folgenachricht und Jobliste | ja, als Beschriftungen bzw. Kategorien ([4.4](#mail-beschriftungen)) |
| Junk-Mail: Listen, Sperren, Vertrauen, Einstellungen | ja ([4.5](#mail-junk)) |
| Papierkorb: Wiederherstellen, Leeren; Löschen und tilgen | ja ([4.3](#mail-papierkorb)) |
| Suchergebnisordner | werden angezeigt, mit einem Teil der Treffer; angelegt werden sie im Client ([4.6](#mail-suche)) |
| Serientermine: als Serie anzeigen; diese Nachricht, alle Nachrichten, von dieser an vorwärts ändern und löschen | ja, für Serien mit Regel ([5.2](#kal-termine)); Evolution kennzeichnet Serientermine zusätzlich mit einem Symbol |
| Termine und Besprechungen: planen, annehmen, ablehnen, ändern, absagen; Internet-Einladungen | ja ([5.3](#kal-besprechungen)); annehmen und ablehnen auch direkt im Kontextmenü der Nachrichtenliste ([4.1](#mail-ordner)) |
| Belegt-Suche, Alarme, Zeitzonen, Ressourcen, Vorbereitungs- und Reisezeit | ja ([5.7](#kal-reisezeit)) |
| Persönliche Kalender (Unterkalender), Farben, Termine zwischen Kalendern verschieben | ja, auch anlegen, umbenennen und löschen ([5.1](#kal-liste), [5.6](#kal-anlegen)) |
| Aufgaben (auch zugewiesene) und Erinnerungsnotizen | ja ([Kapitel 6](#aufgaben)) |
| GroupWise-Adressbuch, Häufige Kontakte, persönliche Adressbücher; Namensergänzung und Adressauswahl | ja, auch anlegen, umbenennen und löschen ([Kapitel 7](#adressbuecher)) |
| Regeln einschließlich Abwesenheit; Regeln manuell ausführen | ja; besonders verschachtelte Regeln nur anzeigen ([Kapitel 3](#regeln)) |
| Mailbox-Größe überprüfen; Passwort ändern | ja, Registerkarte „Postfach und Passwort“ ([Kapitel 3](#postfach)); Löschen oder Archivieren nach Größe gibt es dort nicht |
| Anmeldung mit zweitem Faktor (Advanced Authentication, AAF) | ja; eine einzige Bestätigung gilt für das ganze Konto ([Kapitel 3](#aaf)) |
| Proxy: Rechte vergeben, als Proxy in einem anderen Postfach arbeiten | ja, als Proxy-Konten ([4.8](#mail-proxy)) |
| Freigegebene Ordner, Kalender und Adressbücher: freigeben und annehmen | ja ([4.9](#mail-freigabe), [5.8](#kal-freigabe), [Kapitel 7](#adr-freigabe)) |
| Caching-Modus | entspricht dem Offline-Betrieb von Evolution ([4.7](#mail-offline)) |
| Hit the Road: für unterwegs vorbereiten | Datei → Für den Offline-Betrieb vorbereiten ([4.7](#mail-offline)) |
| Notify: Benachrichtigung über neue Nachrichten | Evolution selbst; auf Wunsch meldet der Server Änderungen sofort (Kapitel 3, Kontooptionen) |
| Drucken, POP3- und IMAP-Konten, RSS, LDAP-Adressbuch, Internet-Kalender abonnieren | Funktionen von Evolution, unabhängig von GroupWise |
| Nachrichten als Datei sichern | Evolution: `Datei → Als Datei speichern …` (mbox-Format) oder die Nachricht in einen Dateiordner ziehen |

## Nicht oder nur eingeschränkt vorhanden

| Funktion des GroupWise-Clients | Stand |
|---|---|
| Benutzerdefinierte Serie nach einzelnen Daten („Datumsangaben“) | fehlt; Evolution legt Serien nach einer Regel an (täglich, wöchentlich, monatlich, jährlich), mit Ausnahmen. |
| Regel einer Serie ändern, Termine zu einer Serie hinzufügen | nicht möglich; die nicht mehr gewünschten Termine löschen und eine neue Serie anlegen ([5.2](#kal-termine)). |
| Einladungen delegieren, neue Zeit vorschlagen | Delegieren ja ([5.3](#kal-besprechungen)); eine neue Zeit vorschlagen fehlt. |
| Proxy-Kalender hinzufügen und beschreiben | ja ([5.1](#kal-proxy)), beschreibbar nach den gewährten Rechten. Ein in Evolution hinzugefügter Proxy-Kalender bleibt in Evolution und erscheint nicht im GroupWise-Client. |
| Archiv | Das GroupWise-Archiv hat ein eigenes, nicht offengelegtes Format und lässt sich nur mit dem GroupWise-Client lesen. |
| Besprechungen mit Teams, Zoom oder WebEx planen | fehlt. |
| Absender wählen („Von“): Postfächer, für die man Proxy ist (Benutzer und Ressourcen) | vorhanden: im Feld „Von“ des eigenen Kontos, siehe Abschnitt 4.8. |
| Alternative (sekundäre) Absenderadressen eines Postfachs | fehlt. |
| Nachrichten als privat markieren; Kategorien an Kontakten | fehlt. |
| Eigentum eines freigegebenen Ordners übertragen | ja, für Mailordner ([4.9](#mail-eigentum)); der bisherige Eigentümer bleibt dabei nicht Teilnehmer. |
| In einem freigegebenen Ordner ablegen (Posted Item) | fehlt. |
| Alarme und Benachrichtigungen eines anderen Benutzers erhalten | Das Recht lässt sich vergeben; Evolution nutzt es nicht. |
| Mehrbenutzer-Kalender | keine eigene Spaltenansicht; stattdessen lassen sich mehrere Kalender überlagert einblenden. |
| In GroupWise abonnierte Internet-Kalender | werden ausgelassen; Evolution kann solche Kalender selbst abonnieren. |
| Teilaufgaben in der Jobliste | fehlt. |

## Nicht vorgesehen

Funktionen, die eng an den Windows-Client gebunden oder selten in Gebrauch sind: Leitwegnachrichten, Abstimmungen, Erwähnungen, Schnellantwort, Haftnotizen, Serienbrief, Dokumentenverwaltung, die Startseite mit Panels, der Remote-Modus, Newsgroups, SMS, Messenger sowie Reparatur und Sicherung des Postfachs.
