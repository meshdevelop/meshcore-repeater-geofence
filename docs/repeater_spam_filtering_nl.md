# Spamfilters op MeshCore-repeaters

*English version: [repeater_spam_filtering.md](repeater_spam_filtering.md)*

Een repeater stuurt elke flood die hij hoort door, dus één ontsporende node of spammer kan de zendtijd van een hele regio opvullen. Deze pagina legt uit wat een repeater daartegen kan doen, in twee delen:

1. **Het pakketfilter van Dutch-MeshCore (DMC).** Onderdeel van de repeaterfirmware van DMC, bovenop de MeshCore-firmware waarop die is gebaseerd.
2. **De toevoegingen in deze fork** (`meshdevelop/meshcore-repeater-geofence`): een geofence die spam herkent aan de plek waar die het mesh binnenkomt, en een controle op pakketten die een rondje hebben gelopen.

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
| Afzender- en tekstregels, `filter sender add …`, `filter text add …` | Blokkeren, afknijpen (één per N seconden) of doseren (een percentage) van groepsberichten op afzendernaam of tekstpatroon. Alleen op kanalen die de repeater kan lezen: Public plus de volglijst (`filter watch add`). Uitzonderingen met `filter allow add`. | Geen | `filter stats sender`, `filter stats text` |
| Misvormde berichten, `filter malformed on` | Houdt groepsberichten op Public tegen met een ongeldige tijd, structuur, lege tekst of ongeldige UTF-8. | Uit | `filter stats malformed` |
| Berichtleeftijd, `filter age <minuten>` | Houdt groepsberichten tegen met een tijdstempel te ver in het verleden of de toekomst (herhalingen). Vraagt om een goede klok op de repeater. | Uit | `filter stats age` |
| Minimale SNR, `filter snr <dB>` | Stuurt floods die zwakker dan die SNR binnenkwamen niet door. Voorzichtig aan de rand van het mesh. | Uit | `filter stats snr` |

`filter types` geeft de typenummers: `00` verzoek, `01` antwoord, `02` DM, `03` ontvangstbevestiging (ACK), `04` advert, `05` groepsbericht, `06` groepsdata, `07` anoniem verzoek, `08` pad, `09` trace, `10` multipart, `11` control.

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

Beide regels haken in op het filter van DMC: ze volgen `filter on/off` en `filter dryrun`, wat ze tegenhouden telt mee in de bespaarde zendtijd, en ze hebben hun eigen statistieken. Hun instellingen staan in eigen bestanden (`/geofence_prefs`, `/loop_prefs`), zodat ze een firmware-update in beide richtingen overleven, ook een uitstapje naar de firmware van DMC, en `filter reset` laat ze ongemoeid. Op DMC-firmware antwoorden de commando's met `Filter: command error`.

### Geofence: spam herkennen aan waar die het mesh binnenkomt

**Het probleem.** Een spammer kan elke afzendernaam en elke tekst kiezen, dus afzender- en tekstregels zijn makkelijk te omzeilen. Wat een spammer niet kan vervalsen, is het pad: elke repeater die een pakket doorstuurt, voegt zijn eigen ID toe, en de eerste hops liggen dicht bij de plek waar het pakket het mesh binnenkwam.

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

**Beschikbaarheid.** De volledige locatielijst heeft het geheugen van een ESP32 nodig en wordt alleen gedownload door observer-builds met wifi. Andere boards, zoals de SenseCAP Solar (nRF52), gebruiken in plaats daarvan een **prefixlijst**: de 3-byte-prefixen van de repeaters binnen de cirkel (maximaal 256), via de CLI ingevoerd. Paden worden op dezelfde manier beoordeeld; in een test was de prefixlijst iets milder dan de volledige lijst.

De CLI-regels voor de Amsterdamse cirkel (52.37 4.90, 15 km) worden dagelijks samen met de locatielijst gepubliceerd, op [de indexpagina](https://meshdevelop.github.io/meshcore-repeater-locations/):

1. **De eerste keer:** stuur de regels van [`geo/amsterdam-15/load.txt`](https://meshdevelop.github.io/meshcore-repeater-locations/geo/amsterdam-15/load.txt) als CLI-commando's, en daarna `filter geo on`.
2. **Controle:** de laatste regel, `filter geo prefix`, antwoordt met het aantal en de CRC; die horen overeen te komen met de indexpagina.
3. **Bijwerken:** de lijst werkt zichzelf niet bij. Geef af en toe `filter geo prefix` en stuur de regels van `geo/amsterdam-15/from-<crc>.txt` voor de CRC die je ziet: alleen de wijzigingen. Staat er voor die CRC geen bestand op de indexpagina, gebruik dan opnieuw `load.txt`. Klopt de CRC al, dan hoeft er niets te gebeuren.

Voor een andere cirkel maakt `scripts/geo_prefix_cmds.py` de regels uit de gepubliceerde `repeaters.csv`:

```
python3 scripts/geo_prefix_cmds.py repeaters.csv 52.37 4.90 15
```

Details in `docs/packet_filter_reference.md`, onder "The prefix list".

### Herhaalde hops: pakketten tegenhouden die een rondje hebben gelopen

Een repeater stuurt een flood maar één keer door, dus een pad waarin dezelfde repeater-ID twee keer voorkomt, betekent dat het pakket ergens in een lus is beland, of dat het pad is vervalst. Het nog eens doorsturen kost alleen maar zendtijd.

```
filter loop on                  # standaard uit
filter loop                     # status en aantal tegengehouden
filter stats loop               # tegengehouden, met de drie meest getroffen pakkettypes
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

Releases staan op de [releasepagina](https://github.com/meshdevelop/meshcore-repeater-geofence/releases), voor twee boards:

> **⚠️ Flash de SenseCAP Solar-build niet (14 dec 2026).** De eerste SenseCAP Solar die ermee geflasht werd (v1.19.0.5 of v1.19.0.6) leek daarna dood. De oorzaak wordt onderzocht en de SenseCAP-bestanden worden uit de releases gehaald. Heb je er al een gedownload, gebruik die dan niet. De Heltec V4-build heeft hier geen last van.

| Board | Bestanden | Toevoegingen van de fork | Installeren |
| --- | --- | --- | --- |
| Heltec V4 MQTT-observer | `heltec_v4_repeater_observer_mqtt-…` | Geofence en luscontrole | Vanaf de observer-firmware van DMC bijwerken via wifi met `start ota` en de gewone `.bin` uploaden (niet de `-merged.bin`, die is voor flashen via de kabel). |
| SenseCAP Solar-repeater (nRF52) | `SenseCap_Solar_repeater-…` | Geofence (prefixlijst) en luscontrole | **Teruggetrokken: niet flashen (zie de waarschuwing hierboven).** |

Terug naar de firmware van DMC gaat op dezelfde manier, en alle instellingen blijven bewaard.

Een voorstel om mee te beginnen, in proefdraaimodus tot de aantallen er goed uitzien:

```
filter on
filter dryrun on
filter hash 2
filter hops 2 16
filter hops 3 16
filter hops 8 16
filter geo <lat> <lon> <km>     # alleen de Heltec-build
filter loop on
```

Kijk daarna een paar uur naar `filter`, `filter stats geo`, `filter stats loop`, `filter stats hash` en `filter stats hops`, en zet het filter op scherp met `filter dryrun off`.
