# Spamfilters op MeshCore-repeaters

*English version: [repeater_spam_filtering.md](repeater_spam_filtering.md)*

Een repeater stuurt elke flood die hij hoort door, dus één ontsporende node of spammer kan de zendtijd van een hele regio opvullen. Deze pagina legt uit wat een repeater daartegen kan doen, in twee delen:

1. **Het pakketfilter van Dutch-MeshCore (DMC).** Onderdeel van de repeaterfirmware van DMC, bovenop de MeshCore-firmware waarop die is gebaseerd.
2. **De toevoegingen in deze fork** (`meshdevelop/meshcore-repeater-geofence`): een geofence die spam herkent aan de plek waar die het mesh binnenkomt.

**Waarom deze fork bestaat.** Om aan de spam uit de omgeving van Amsterdam te ontkomen, stoppen sommige repeaterbeheerders met het doorsturen van floods voor de hele regio `nl` en houden ze alleen hun eigen regionale scopes over. Dat houdt de spam tegen, maar ook elke landelijke flood uit de rest van het land, hoe ver van Amsterdam die ook is verstuurd: groepsberichten, maar ook DM's, hun ontvangstbevestigingen en padberichten. De geofence in deze fork is bedoeld als vriendelijker alternatief: hij houdt alleen tegen wat het mesh binnenkomt in de buurt van de bron van de spam, en stuurt al het andere gewoon door, `nl` inbegrepen.

Alles hier gaat alleen over wat **deze** repeater doorstuurt. Het verandert niets aan wat andere repeaters doen, en pakketten die hier worden tegengehouden kunnen mensen via andere routes nog steeds bereiken.

De volledige commandoreferentie staat in [packet_filter_reference.md](packet_filter_reference.md) (Engels); de afspraken over commando's en antwoorden in [cli_commands.md](cli_commands.md).

---

## Deel 1: het pakketfilter van DMC

### De basis

- **Standaard uit.** `filter on` zet het aan, `filter off` uit.
- **Alleen doorgestuurde floods.** Direct gerouteerde pakketten gaan altijd door, en pakketten van of naar contacten op de beheerderslijst van de repeater ook.
- **Proefdraaien (dry run).** `filter dryrun on` telt elk pakket dat zou worden tegengehouden precies zoals het zou gebeuren, maar stuurt alles toch door. Zo stel je een instelling af voordat je hem echt laat werken; `filter dryrun off` zet hem op scherp. Zolang het aan staat, eindigt de statusregel op `(dry-run)`.
- **Instellingen en statistieken zijn gescheiden.** `filter <instelling>` toont of wijzigt een instelling; `filter stats <onderwerp>` toont wat die instelling sinds de laatste herstart of `clear stats` heeft tegengehouden. `filter` alleen toont aan/uit en de totalen.
- **Bespaarde zendtijd.** Elk tegengehouden pakket telt de geschatte zendtijd op bij een teller: `filter stats air`.
- Instellingen staan in `/filter_prefs` en blijven bewaard bij herstarten en firmware-updates.

### De regels

| Regel | Wat hij doet | Standaard | Statistieken |
| --- | --- | --- | --- |
| Hoplimiet, `filter hops <type> <max>` | Stuurt een flood die al `max` hops heeft niet meer door. Per pakkettype. | Groepsberichten 32, alle andere types 8 | `filter stats hops` |
| Snelheidslimiet, `filter rate <type> <limiet> <sec> [soft]` | Hoogstens `limiet` pakketten van een type per `sec` seconden. Met `soft` begint het tegenhouden geleidelijk in plaats van ineens. | Groepsberichten 20/min, DM's 20/min, adverts 10/min, overige 5/min | `filter stats rate` |
| Minimale padhashgrootte, `filter hash <1-3>` | Houdt floods tegen waarvan het pad minder bytes per hop gebruikt. `filter hash 2` houdt elk pakket met een 1-byte pad tegen. | 1 (uit) | `filter stats hash` |
| Advertvenster, `filter advert <uren>` | Stuurt de flood-advert van elke node hoogstens één keer per venster door, zodat één node die om de paar minuten adverteert het advertbudget niet kan opmaken. | Uit | `filter stats advert` |
| Geblokkeerde kanalen, `filter channel add <#naam>` | Houdt groepsberichten op dat kanaal tegen. | Geen | `filter stats channel` |
| Geblokkeerde padprefixen, `filter path add <hex>` | Houdt alles tegen wat via een repeater kwam waarvan de ID met die prefix begint: voor één repeater stroomopwaarts die steeds rommel inbrengt. | Geen | `filter stats path` |
| Verzonnen hops, `filter forged add <hash,…>` | Houdt kanaalberichten tegen waarvan de eerste 3 hops allemaal op een lijst staan die jij invoert. Zie [hieronder](#verzonnen-hops-het-filter-voor-één-spamgenerator). | Lege lijst (uit) | `filter stats forged` |
| Afzender- en tekstregels, `filter sender add …`, `filter text add …` | Blokkeren, afknijpen (één per N seconden) of doseren (een percentage) van groepsberichten op afzendernaam of tekstpatroon. Alleen op kanalen die de repeater kan lezen: Public plus de volglijst (`filter watch add`). Uitzonderingen met `filter allow add`. Vanaf v1.19.0.13 maximaal 64 van elk, daarvoor 8; `filter rules` toont hoeveel er in gebruik zijn. | Geen | `filter stats sender`, `filter stats text` |
| Misvormde berichten, `filter malformed on` | Houdt groepsberichten op Public tegen met een ongeldige tijd, structuur, lege tekst of ongeldige UTF-8. | Uit | `filter stats malformed` |
| Berichtleeftijd, `filter age <minuten>` | Houdt groepsberichten tegen met een tijdstempel te ver in het verleden of de toekomst (herhalingen). Vraagt om een goede klok op de repeater. | Uit | `filter stats age` |
| Minimale SNR, `filter snr <dB>` | Stuurt floods die zwakker dan die SNR binnenkwamen niet door. Voorzichtig aan de rand van het mesh. | Uit | `filter stats snr` |

`filter types` geeft de typenummers: `00` verzoek, `01` antwoord, `02` DM, `03` ontvangstbevestiging (ACK), `04` advert, `05` groepsbericht, `06` groepsdata, `07` anoniem verzoek, `08` pad, `09` trace, `10` multipart, `11` control.

### Verzonnen hops: het filter voor één spamgenerator

*Sinds 25 december 2026 in de ontwikkelfirmware van DMC; in deze fork vanaf v1.19.0.9.*

Een afzender schrijft het begin van het pad zelf, dus spam kan beginnen met hops waar het bericht nooit langs is gekomen. Volgens DMC zet één generator, die achter de meeste spam op de Nederlandse kanalen zit, 3 tot 6 verzonnen hops vooraan, gekozen uit een vaste lijst met ID's van echte repeaters. `filter forged` houdt een kanaalbericht tegen als de eerste 3 hops **allemaal** op jouw lijst staan.

```
filter dryrun on                # eerst proefdraaien; geldt voor het hele filter
filter forged add 011e,01c8,…   # de drie regels met alle 52 hashes: zie de link hieronder
filter forged list              # wat er op de lijst staat
filter stats forged             # wat het heeft tegengehouden
filter dryrun off               # op scherp zetten
```

- De lijst is leeg totdat je hem vult. De drie regels om te kopiëren staan in [packet_filter_reference.md](packet_filter_reference.md#list-for-the-dutch-spam-generator) (Engels).
- DMC heeft de lijst vergeleken met 30 dagen aan kanaalberichten: hij vangt 89% van de spam van deze generator, en 1 echt bericht.
- Het zijn ID's van **echte repeaters**. Haal de ID's weg waar echte routes bij jou in de buurt mee beginnen: `filter forged remove <hash>`.
- De spammer kan op elk moment andere hops kiezen. Dan werkt de lijst niet meer en is er een nieuwe nodig.
- Vanaf v1.19.0.13 houdt `filter forged dm on` ook privéberichten tegen die met 3 hops van de lijst beginnen. Dat staat standaard uit: een privébericht is versleuteld, dus de repeater kan niet zien of het spam is.

Hoe dit zich verhoudt tot de geofence van deze fork: [zie deel 2](#geofence-of-verzonnen-hops).

### Goed om te weten

- **Afzendernamen zijn gewoon tekst in het bericht.** Een afzenderregel kijkt naar de naam die iemand heeft ingetypt, niet naar een gecontroleerde identiteit; wie zijn naam wijzigt, komt erlangs.
- **`filter hash 2` sluit nodes met oude instellingen af.** Nodes die nog met 1-byte padhashes flooden, komen niet meer via deze repeater door. In Nederland gebruikt het grootste deel van het mesh 2-byte hashes (`set path.hash.mode 1`), dus het gaat meestal om weinig pakketten; kijk eerst in proefdraaimodus naar `filter stats hash`.
- **Hoplimieten gelden ook voor DM's.** Een eerste DM van ver weg gaat als flood de lucht in. Met de standaard van DMC (8 hops) worden DM's, hun ontvangstbevestigingen en padberichten van verder weg tegengehouden, en vindt het gesprek nooit een directe route. Overweeg `filter hops 2 16`, `filter hops 3 16` en `filter hops 8 16`.
- De aanbevolen instellingen van DMC zelf (een gewone openbare repeater, een drukke of misbruikte) staan in [packet_filter_reference.md](packet_filter_reference.md#recommended-configuration).

---

## Deel 2: toevoegingen in deze fork

### Een alternatief voor het blokkeren van de regio `nl`

De regio `nl` niet meer doorsturen is een grof middel. De regiocontrole kijkt niet naar kanalen of soorten berichten: een repeater die alleen zijn eigen regionale scopes doorstuurt (bijvoorbeeld `nl-gr` of `nl-noord`), houdt **elke** flood met de scope `nl` tegen, wat het ook is en van wie het ook komt. In de praktijk betekent dat:

- **Groepsberichten** uit het hele land: een bericht uit Zwolle of Maastricht wordt precies zo behandeld als de spam uit Amsterdam.
- **Directe berichten (DM's).** Een DM gaat als flood de lucht in zodra de afzender nog geen route heeft: de eerste DM aan iemand, of nadat een route is weggevallen. Een DM met de scope `nl` komt dus ook niet via deze repeater door.
- **Alles wat DM's laat werken.** Ontvangstbevestigingen, padberichten en verzoeken aan repeaters (inloggen, status) zijn ook floods als er geen route bekend is. Worden die tegengehouden, dan lijkt een DM die wel aankwam voor de afzender verloren, vindt het gesprek nooit een directe route, en blijft de app opnieuw als flood versturen: meer zendtijd in plaats van minder.
- **Je eigen antwoorden** aan mensen elders in het land, met de scope `nl`, op dezelfde manier in de andere richting.

Bovendien helpt het alleen zolang de spammer de scope `nl` gebruikt.

De geofence draait dat om. Hij kijkt waar elk bericht het mesh binnenkwam en houdt alleen **groepsberichten** tegen waarvan het pad begint in een kleine cirkel rond de bron van de spam. DM's, ontvangstbevestigingen, padberichten, adverts en verzoeken blijven altijd ongemoeid, en al het `nl`-verkeer uit de rest van het land blijft stromen. De schade blijft beperkt tot groepsberichten uit het gebied binnen de cirkel, en hoe groot dat is, bepaal je zelf.

Heb je de regio `nl` uitgezet vanwege de spam, dan is dit de voorgestelde route: zet `nl` terug (`region put nl`, `region save`), zet de geofence in proefdraaimodus aan, voeg de kanalen toe waar de spam ook op verschijnt (`filter geo channel add #nl`, of `*` voor elk kanaal), en controleer met `filter stats geo` dat hij de spam vangt voordat je hem op scherp zet.

De geofence haakt in op het filter van DMC: hij volgt `filter on/off` en `filter dryrun`, wat hij tegenhoudt telt mee in de bespaarde zendtijd, en hij heeft zijn eigen statistieken. De instellingen staan in een eigen bestand (`/geofence_prefs`), zodat ze een firmware-update in beide richtingen overleven, ook een uitstapje naar de firmware van DMC, en `filter reset` laat ze ongemoeid. Op DMC-firmware antwoorden de commando's met `Filter: command error`.

### Geofence: spam herkennen aan waar die het mesh binnenkomt

**Het probleem.** Een spammer kan elke afzendernaam en elke tekst kiezen, dus afzender- en tekstregels zijn makkelijk te omzeilen. Het pad zegt meer: elke repeater die een pakket doorstuurt, voegt zijn eigen ID toe, dus de eerste hops laten normaal zien waar het pakket het mesh binnenkwam. Een afzender kan er wel verzonnen hops voor zetten. Tot 29 december 2026 gebruikte de spam daarvoor vooral ID's van repeaters rond Amsterdam, dus de geofence herkende die toch. Sindsdien begint het pad met repeaters van elders; [`filter geo jump`](#verzonnen-hops-van-elders-de-onmogelijke-sprong) vindt het echte begin.

**Wat hij doet.** De geofence zoekt de eerste hops van het pad van een groepsbericht op in een lijst met repeaterlocaties, en houdt het bericht tegen als het binnen een cirkel begon die jij instelt.

```
filter geo 52.37 4.90 15        # 15 km rond Amsterdam; zet de geofence aan
filter geo                      # status: cirkel, lijst, tegengehouden, kanalen
filter geo channel add #nl      # naast Public nog meer kanalen bekijken (tot 4)
filter geo channel add *        # of: elk groepsbericht, op welk kanaal ook
filter geo off                  # uitzetten; de cirkel blijft bewaard
```

**Hoe een pad wordt beoordeeld.**

- De ID van elke hop wordt in de lijst opgezocht. Een hop waarvan alle mogelijke treffers binnen de cirkel liggen, stemt "binnen", allemaal buiten stemt "buiten". Een dubbelzinnige hop wordt zo mogelijk beslist met een nabije hop met één treffer; lukt dat niet, dan telt de eerste hop als "binnen" en stemmen latere hops niet mee.
- De eerste drie hops die kunnen stemmen, beslissen bij meerderheid. Bij gelijke stand of helemaal geen stem gaat het bericht door: bij twijfel wordt het doorgestuurd.
- Uitzondering: een route die binnen begint en daarna hop voor hop steeds verder van het middelpunt af gaat, wordt tegengehouden, ook als de meeste van die hops al buiten liggen. Anders zouden onbekende eerste hops spam uit een kleine cirkel laten ontsnappen. Hiervoor zijn coördinaten nodig, dus het geldt niet met de prefixlijst.
- 1-byte paden worden nooit beoordeeld: één byte past op repeaters door het hele land.
- Een hash die twee keer in hetzelfde pad voorkomt, telt één keer, en alleen richting "binnen": een typisch teken van een vervalst pad.

**Waar hij naar kijkt.** Alleen flood-groepsberichten op een kanaal uit de lijst (standaard Public) met een pad van 2 of 3 bytes. Met `*` beoordeelt hij groepsberichten op elk kanaal, ook privékanalen; er is geen kanaalsleutel nodig, want het pad is niet versleuteld. DM's, adverts en alle andere types blijven altijd ongemoeid.

**De locatielijst.** Die wordt dagelijks gebouwd door een GitHub Action in [meshdevelop/meshcore-repeater-locations](https://github.com/meshdevelop/meshcore-repeater-locations), uit de repeaters op de MeshCore-kaart in en rond Nederland, en gepubliceerd op [meshdevelop.github.io/meshcore-repeater-locations](https://meshdevelop.github.io/meshcore-repeater-locations/). Observer-builds (met wifi) halen hem 90 seconden na het opstarten op en daarna eens per dag zolang de geofence aan staat, en alleen als hij is veranderd. Zonder lijst wordt niets tegengehouden. `filter geo list` toont de grootte, de bouwtijd en de laatste download. Een repeater komt pas in de lijst als hij op de kaart staat, dus stel op je eigen repeater `set lat` en `set lon` in.

**De afweging.** Alles wat binnen de cirkel begint, wordt tegengehouden, ook echte berichten van mensen in dat gebied. Houd de cirkel klein en rond de bron van de spam.

**Statistieken.** `filter stats geo`, bijvoorbeeld `Geo stats: active, checked 78, judged 78, would drop 59, list 6071, …`: bekeken groepsberichten, die waarvan het pad kon worden geplaatst, en die die binnen de cirkel begonnen.

**Beschikbaarheid.** De volledige locatielijst heeft het geheugen van een ESP32 nodig en wordt alleen gedownload door observer-builds met wifi. De gewone Heltec V4-repeater en boards zoals de SenseCAP Solar (nRF52) gebruiken in plaats daarvan een **prefixlijst**: de 3-byte-prefixen van de repeaters binnen de cirkel (maximaal 256), via de CLI ingevoerd. Paden worden op dezelfde manier beoordeeld; in een test was de prefixlijst iets milder dan de volledige lijst.

De CLI-regels voor de Amsterdamse cirkel (52.37 4.90, 15 km) worden dagelijks samen met de locatielijst gepubliceerd, op [de indexpagina](https://meshdevelop.github.io/meshcore-repeater-locations/):

1. **De eerste keer:** stuur de regels van [`geo/amsterdam-15/load.txt`](https://meshdevelop.github.io/meshcore-repeater-locations/geo/amsterdam-15/load.txt) als CLI-commando's, en daarna `filter geo on`.
2. **Controle:** de laatste regel, `filter geo prefix`, antwoordt met het aantal en de CRC; die horen overeen te komen met de indexpagina.
3. **Bijwerken:** de lijst werkt zichzelf niet bij. Geef af en toe `filter geo prefix` en stuur de regels van `geo/amsterdam-15/from-<crc>.txt` voor de CRC die je ziet: alleen de wijzigingen. Staat er voor die CRC geen bestand op de indexpagina, gebruik dan opnieuw `load.txt`. Klopt de CRC al, dan hoeft er niets te gebeuren.

**Op de gewone Heltec V4-repeater** kun je geen cirkel instellen met `filter geo <lat> <lon> <km>`, en ook `filter geo jump` niet gebruiken: voor allebei is de volledige lijst nodig. Let op met v1.19.0.13: die accepteert beide commando's wel, maar ze doen niets. Latere versies weigeren ze.

Voor een andere cirkel maakt `scripts/geo_prefix_cmds.py` de regels uit de gepubliceerde `repeaters.csv`:

```
python3 scripts/geo_prefix_cmds.py repeaters.csv 52.37 4.90 15
```

Details in `docs/packet_filter_reference.md`, onder "The prefix list".

### Verzonnen hops van elders: de onmogelijke sprong

*In deze fork vanaf v1.19.0.11, alleen op de Heltec V4-observer: de volledige locatielijst is ervoor nodig. Staat standaard uit.*

Sinds 29 december 2026 zet de spammer 3 tot 5 repeaters uit een willekeurig gebied vooraan in het pad, bij bijna elk bericht een ander gebied. Daarna volgt het echte pad, en dat begint nog steeds in Amsterdam. Een bericht lijkt dan in één hop van Limburg naar Amsterdam te gaan, en dat kan geen enkele radioverbinding.

```
filter geo jump on              # sprongen van meer dan 25 km per hop
filter geo jump                 # de afstand, en hoeveel er is tegengehouden
filter geo jump 40              # een andere afstand (10-300 km)
filter geo jump off
```

Na zo'n sprong beoordeelt de geofence het pad opnieuw, vanaf de hop erachter. Alleen berichten die dan binnen jouw cirkel beginnen, worden tegengehouden; een echt bericht met ergens anders een vreemde sprong gaat gewoon door. Bij twijfel, bijvoorbeeld als meerdere repeaters dezelfde ID delen, telt de kortst mogelijke afstand.

- **Getest** op 583 kanaalberichten van 28 en 29 december: alle 12 spamberichten tegengehouden, plus 18 berichten van anderen die de spammer opnieuw had verstuurd, met een verzonnen pad en extra spaties aan het eind. Van de andere 553 werd er geen enkel tegengehouden.
- **Wat het mist:** verzonnen hops dicht bij de cirkel, of repeaters die niet op de kaart staan.
- `filter forged` helpt hier niet tegen: de hops zijn steeds anders.

### Tijdens een spamgolf: het gebied tijdelijk blokkeren

*In deze fork vanaf v1.19.0.12. Staat standaard uit. De geofence moet aan staan; het werkt ook met de prefixlijst.*

Sommige spam lijkt bijna echt: het verzonnen begin ligt dan toevallig dicht bij de cirkel, zodat de geofence en de sprongregel het bericht doorlaten. Maar zulke berichten komen meestal tussen veel spam door die *wel* wordt herkend. Daar maakt `filter geo run` gebruik van. Er is een spamgolf zolang een van deze twee klopt:

- **Snel:** een spamregel hield in de afgelopen 10 minuten 10 of meer kanaalberichten tegen.
- **Langzaam:** in de afgelopen 30 minuten kwamen 20 of meer kanaalberichten door jouw cirkel, tegengehouden of niet.

Zolang dat duurt, wordt op de kanalen die je kiest elk bericht tegengehouden dat door de cirkel kwam, waar het ook begon. Het stopt vanzelf.

```
filter geo run on
filter geo run                          # is er een spamgolf, en hoeveel is er tegengehouden
filter geo run channel add #nl          # Public staat al op de lijst
filter geo run fast 10 10               # aantal en minuten
filter geo run slow 20 30
filter geo run off
```

- **Getest** op 2.430 kanaalberichten van 28 tot en met 30 december, waarvan 1.063 spam: met de geofence, de sprongregel en de luscontrole kwamen er 26 spamberichten door, met deze regel erbij nog 11.
- **De prijs:** tijdens een spamgolf raak je ook echte berichten door dat gebied kwijt, tot maximaal 30 minuten nadat hij voorbij is. In dezelfde test waren dat er 8 extra.
- **Wat het mist:** de eerste berichten van een golf, en spam die langzaam binnendruppelt.

### Blokkeer de repeater waar de spam binnenkomt

Een spammer kan het begin van het pad verzinnen, maar niet welke repeater zijn signaal echt opvangt. In december 2026 kwam bijna al deze spam binnen via `C337` of `8BF0`, allebei in Amsterdam:

```
filter path add c337
filter path add 8bf0
filter path first                       # hier moet staan: any hop
```

In dezelfde test bleef er zo 1 van de 1.063 spamberichten over, ten koste van 4 extra echte berichten. **Let op de prijs:** dit blokkeert *alles* wat via die twee repeaters wordt doorgestuurd, dus ook privéberichten en adverts. Het werkt niet meer als de spammer verhuist, dus kijk af en toe of je het nog nodig hebt (`filter stats path`). Met `filter path remove` maak je het ongedaan.

### Geofence of verzonnen hops?

Beide kijken naar de eerste hops van een kanaalbericht, maar ze stellen een andere vraag. De geofence vraagt: *lijkt dit bericht in dit gebied te beginnen?* `filter forged` vraagt: *lijkt dit bericht op die ene spammer?*

| | Geofence, `filter geo` | Verzonnen hops, `filter forged` |
| --- | --- | --- |
| Van | Deze fork | DMC, zit ook in deze fork |
| Vangt | Elk groepsbericht dat binnen de cirkel begint | Alleen spam die begint met hops van de lijst |
| Echte berichten uit dat gebied | Worden ook tegengehouden | Gaan bijna allemaal door |
| Spammer kiest andere hops binnen de cirkel | Blijft werken | Werkt niet meer tot de lijst is vervangen |
| Spammer kiest hops buiten de cirkel | Mist de spam, tenzij [`filter geo jump`](#verzonnen-hops-van-elders-de-onmogelijke-sprong) aan staat | Werkt als die hops op de lijst staan |
| Paden | 2 en 3 bytes | 2 bytes met de lijst van DMC; 3 bytes alleen als je zelf 3-byte hashes toevoegt |
| Geldt voor | Groepsberichten | Groepsberichten en groepsdata |

Hoeveel ze overlappen, hangt af van het board, omdat de geofence daar anders werkt:

| | Volledige lijst: Heltec V4-observer (wifi) | Prefixlijst: gewone Heltec V4-repeater, en nRF52 zoals de SenseCAP Solar ([build voorlopig teruggetrokken](#de-firmware)) |
| --- | --- | --- |
| Lijst van de geofence | Alle bekende repeaters met hun locatie | Alleen de prefixen van repeaters binnen de cirkel |
| Die lijst bijwerken | Gaat vanzelf, dagelijks | Met de hand, met CLI-commando's |
| Een hop die niet op de lijst staat | Wordt overgeslagen; de volgende hop mag stemmen | Telt als "buiten" |
| Wat `filter forged` toevoegt | Weinig: de geofence vangt de meeste van deze spam al | Meer: sommige hops van DMC's lijst staan niet op de prefixlijst. Zitten er daar twee van bij de eerste drie, dan laat de geofence het bericht door |
| De lijst van `filter forged` laden | 3 commando's | 3 commando's, tegen ongeveer 11 voor de prefixlijst |

**Welke kies je?**

- **Volledige lijst:** gebruik ze allebei. Het kost de repeater bijna niets.
- **Prefixlijst:** gebruik ze ook allebei. Wil je er maar één, begin dan met `filter forged`: dat is sneller ingesteld en laat gewone berichten uit het gebied door.
- **Is de geofence nog nodig?** `filter forged` komt eerst aan de beurt, dus als ze allebei aan staan, telt `filter stats geo` alleen wat `filter forged` heeft gemist. Blijft dat een paar dagen laag, of blijken het vooral gewone berichten te zijn, overweeg dan `filter geo off`. De cirkel blijft bewaard, dus met `filter geo on` staat hij weer aan als de spammer zijn hops verandert.

### Luscontrole: pakketten tegenhouden die in een lus zijn beland

*Eerst een toevoeging van deze fork; sinds 18 december 2026 onderdeel van het filter van DMC zelf.*

Een repeater stuurt een flood maar één keer door, dus een pad waarin dezelfde repeater-ID twee keer voorkomt, betekent dat het pakket ergens in een lus is beland, of dat het pad is vervalst. Het nog eens doorsturen kost alleen maar zendtijd.

```
filter loop on                  # standaard uit
filter loop                     # aan of uit
filter stats loop               # tegengehouden, per pakkettype
```

- Elk flood-type wordt beoordeeld, met een pad van 2 of 3 bytes. 1-byte paden en direct gerouteerde pakketten blijven altijd ongemoeid.
- Anders dan `set loop.detect`, dat alleen de eigen ID van deze repeater in het pad telt, vangt dit een lus tussen willekeurige repeaters onderweg.
- Het draait direct na `filter hash`, vóór de snelheidslimieten, zodat een pakket dat in een lus zat nooit een snelheidsbudget opmaakt.
- Geen lijst nodig: het werkt op elk board.

### Resultaten van één repeater

Een Heltec V4-observer bij Groningen, eerst een nacht op een bureau en daarna in een schuur, alles in proefdraaimodus:

- In die nacht kwamen 78 groepsberichten op Public met een pad van 2 of 3 bytes langs. De geofence (15 km rond Amsterdam) kon elk pad plaatsen en zou er 59 hebben tegengehouden. De 19 die hij zou hebben doorgelaten, kwamen op één na overeen met de berichten die een aparte geofence-filter in de client liet zien.
- De luscontrole zou die nacht 9 groepsberichten hebben tegengehouden, en geen andere types.
- `filter hash 2` zou 66 pakketten met een 1-byte pad hebben tegengehouden, ongeveer 5% van de unieke floods.

### De firmware

Releases staan op de [releasepagina](https://github.com/meshdevelop/meshcore-repeater-geofence/releases), voor de Heltec V4 in twee versies:

- **Observer:** voor een plek met wifi. Houdt zijn repeaterlijst zelf bij en kan via internet worden bijgewerkt.
- **Gewone repeater** (vanaf v1.19.0.13): voor een plek zonder wifi. De prefixlijst vul je zelf en houd je zelf bij.

> **⚠️ Flash de SenseCAP Solar-build niet (14 dec 2026).** De eerste SenseCAP Solar die ermee geflasht werd (v1.19.0.5 of v1.19.0.6) leek daarna dood. De oorzaak wordt onderzocht en de SenseCAP-bestanden worden uit de releases gehaald. Heb je er al een gedownload, gebruik die dan niet. De Heltec V4-builds hebben hier geen last van.

| Board | Bestanden | Toevoegingen van de fork | Installeren |
| --- | --- | --- | --- |
| Heltec V4 MQTT-observer | `heltec_v4_repeater_observer_mqtt-…` | Geofence (volledige lijst), onmogelijke sprong, blokkade bij een spamgolf | Vanaf de observer-firmware van DMC bijwerken via wifi met `start ota` en de gewone `.bin` uploaden (niet de `-merged.bin`, die is voor flashen via de kabel). |
| Heltec V4-repeater, zonder MQTT | `heltec_v4_repeater-…` | Geofence (prefixlijst), blokkade bij een spamgolf | De eerste keer: flash de `-merged.bin` via de kabel op `0x0`. Bijwerken: met `start ota` en de gewone `.bin`, of via de kabel. |
| SenseCAP Solar-repeater (nRF52) | `SenseCap_Solar_repeater-…` | Geofence (prefixlijst), blokkade bij een spamgolf | **Teruggetrokken: niet flashen (zie de waarschuwing hierboven).** |

**Later bijwerken.** Vanaf v1.19.0.10 kan de Heltec V4-observer nieuwe releases van deze fork zelf ophalen:

1. `ota check` laat zien of er een nieuwere release is. Het kan ongeveer 10 minuten duren voordat een nieuwe zichtbaar is.
2. `ota update` downloadt en installeert die, en herstart daarna de repeater. Je instellingen blijven bewaard.
3. `ver` toont de nieuwe versie.

De repeater heeft hiervoor een internetverbinding nodig, maar je kunt de commando's ook via LoRa geven. Bijwerken gebeurt nooit vanzelf. Heb je een oudere versie of werkt `ota update` niet, gebruik dan `start ota` zoals in de tabel. De gewone repeater kent `ota check` en `ota update` niet: gebruik daar altijd `start ota` of de kabel. Voor `start ota` moet je in de buurt van de repeater zijn: zonder wifi opent hij een eigen netwerk, waar je verbinding mee maakt.

Terug naar de firmware van DMC gaat met `start ota` en de `.bin` van DMC zelf, en alle instellingen blijven bewaard.

Een voorstel om mee te beginnen, in proefdraaimodus tot de aantallen er goed uitzien:

```
filter on
filter dryrun on
filter hash 2
filter hops 2 16
filter hops 3 16
filter hops 8 16
filter geo <lat> <lon> <km>     # alleen de observer; laad anders de prefixlijst, en dan: filter geo on
filter geo jump on              # alleen de observer
filter loop on
```

Kijk daarna een paar uur naar `filter`, `filter stats geo`, `filter stats loop`, `filter stats hash` en `filter stats hops`, en zet het filter op scherp met `filter dryrun off`.
