# CORE//SYNTH

Eksperimentāls 16 balsu polifonisks sintezators. Idejas autors un veidotājs:
**EDGARS DZENIS**. Uzspied uz logo, lai atvērtu informācijas logu.

## Iespējas

- Septiņas funkcionālas sadaļas: OSC, MIX, FX, MATRIX, GLOBAL, PRESETS un RACK.
- Četri oscilatori ar līmeņa, stereo panorāmas un toņa regulēšanu. Analog
  režīmam ir sine, saw, square un triangle viļņformas; saw un square izmanto
  PolyBLEP, lai mazinātu aliasing.
- Divi secīgi filtri ar low-pass, band-pass, high-pass un bypass režīmiem.
- Amplitūdas ADSR, LFO, MIDI pitch wheel, transponēšana, pitch-bend diapazons
  un fiksēti modulācijas maršruti. Cutoff modulācija attiecas uz pirmo filtru.
- Iebūvēts soft-clip drive, stereo delay ar atgriezenisko saiti un JUCE
  reverb ar telpas, damping un wet līmeņa vadību.
- RACK sadaļā pēc iepriekšējiem FX ir astoņi secīgi efekta sloti. Pašlaik
  pieejami Saturator, Stereo delay, Gain utility (-60 līdz +24 dB),
  DC offset remover (1–30 Hz), Low Pass, High Pass, Band Pass, Notch,
  Parametric EQ un Graphic EQ,
  nevis 50 efekti. Filtru frekvence ir 20–20000 Hz un Q 0.1–10;
  frekvence DSP tiek ierobežota līdz 0.49 no paraugošanas frekvences.
  Parametric EQ ir trīs neatkarīgas peaking joslas ar frekvenci (20–20000 Hz),
  Q (0.1–10) un gain (−24 līdz +24 dB). Graphic EQ ir piecas fiksētas
  peaking joslas (100, 250, 500, 1000, 2000 Hz, Q 1.4) ar gain vadību
  (−24 līdz +24 dB). Katru vērtību var mainīt vai ievadīt tās laukā.
  Parametric EQ slotā izvēlies EDIT EQ: augšējā panelī vienlaikus redzamas
  visas trīs joslas. Ja šādu slotu ir vairāki, EDIT EQ pārslēdz rediģējamo
  slotu, nemainot tā vērtības vai apstrādes secību.
  Katram slotam ir
  ieslēgšana, mix un efekta parametri; ORDER nosaka secību, vienādus ORDER
  sakārto pēc slota numura; UP/DOWN pārkārto slotus. RACK ON, INPUT, OUTPUT un RACK MIX vada visu rindu.
  Atspējojot slotu vai visu rack, signāls pakāpeniski pāriet bypass režīmā;
  iepriekšējās delay astes turpina izdzist, bet jauns signāls delay nenonāk.
  Savukārt nulles wet atsevišķi delay padevi nepārtrauc. Pārslēgšanas un
  parametru pārejas tiek nogludinātas.
- 200 oriģināli rūpnīcas iestatījumi. Bibliotēkā var meklēt pēc nosaukuma un
  filtrēt pēc Analog, Digital, Hybrid saimes vai 20 žanriem: House, Deep House,
  Tech House, Progressive House, Melodic House, Electro House, Future House,
  Minimal Techno, Techno, Melodic Techno, Hard Techno, Trance, Progressive
  Trance, Psytrance, Dubstep, Drum & Bass, UK Garage, Breakbeat, Synthwave un
  Ambient EDM.
- Harmonic ir vienkāršs aditīvs oscilators; Texture A un B ir eksperimentālas
  viļņformas, nevis granular dzinēji. OSC 1–3 piedāvā wavetable, WAV sample
  un īstu granular sample režīmu. Granular poga pārslēdz sample atskaņošanu uz
  graudiem; izslēgtā stāvoklī esošā sample atskaņošana nemainās. WAV saknes
  nots ir MIDI 60 (C4); pieejama vienreizēja atskaņošana, cilpa un skenēšana.
- DAW projekta stāvokļa saglabāšana un atjaunošana.

Granular vadīklas: DUR ir jaunā grauda ilgums milisekundēs; RATE ir jaunu
graudu palaišanas biežums sekundē; START ir normalizēta avota sākuma pozīcija
jaunajiem graudiem; PITCH vada lasīšanas ātrumu kā pustonu nobīdi no MIDI nots
augstuma attiecībā pret WAV saknes noti C4. OSC 1–3 granular vadīklas ir
grupētas divās rindās; vērtības var vilkt vai ievadīt skaitliski.
Katra nots palaiž sākuma graudu,
un Hann logs nogludina grauda sākumu/beigas. Dzinējam ir fiksēts 32 graudu limits; ja tas sasniegts,
jaunu graudu palaišana tiek atmesta. DUR diapazons ir 2–500 ms, RATE 0–200 Hz.
Terminoloģijā START apzīmē grauda sākuma punktu, bet DUR — tā ilgumu; tas ir
terminoloģijas atskaites punkts, nevis cita dzinēja koda pārņemšana
([GrainBuf reference](https://github.com/supercollider/supercollider/blob/develop/HelpSource/Classes/GrainBuf.schelp)).
Granular dzinējs atbalsta 8–384 kHz izejas frekvenci; neatbalstīta frekvence
vai nesagatavots dzinējs granular skatā parāda kļūdu. Atlaižot noti, jauni
graudi netiek palaisti; jau iesāktie var pabeigt savu logu.

Dekodējot stereo WAV, tiek noteikts, vai abi kanāli ir bitu līmenī vienādi;
tad granular dzinējs interpolē vienu kanālu abiem. Atšķirīgam stereo materiālam
abi kanāli joprojām tiek apstrādāti atsevišķi.

Slodzes mērījums (Linux 6.12.115-adc.6, AMD EPYC 9V74, GCC 13.3, Release,
bez DAW): 16 balsis, 3 granular OSC katrai, stereo WAV ar vienādiem kanāliem,
500 ms graudi, 200 graudi/s, 48 kHz un 256 paraugu bloki. Pēc iesildīšanas
katrai OSC/balsij ir 32 graudu limits, un liekās palaišanas tiek atmestas.
Piecās pārmaiņus veiktās pāru sērijās vidējā bloka laika mediāna pirms
optimizācijas bija 6,517 ms un pēc tās 5,358 ms (aptuveni par 18% mazāk).
Pēc optimizācijas vidējie bloku laiki bija 5,222–9,726 ms, novērotie maksimumi
13,198–28,050 ms, pret 5,333 ms bloka budžetu. Slodzes svārstības ir būtiskas;
šis tests neraksturo atšķirīgu stereo kanālu paātrinājumu, un maksimums nav
garantēta augšējā robeža. Tas nav DAW tests vai reāllaika gatavības apliecinājums.
Mērījumu var atkārtot ar
`build/CORESynthTests_artefacts/Release/CORESynthTests --granular-benchmark`.

WAV faila limits ir 3 MiB katram oscilatoram; dati tiek iegulti projekta
stāvoklī. Trīs stāvokļa atjaunošanas buferiem katrai instancei iepriekš
piešķir kopā 48 MiB; operētājsistēmas faktiski izmantotā fiziskā atmiņa var
atšķirties. Buferi saglabājas līdz instances iznīcināšanai, lai atjaunošanas
laikā tie nebūtu jāpiešķir vai jāatbrīvo. WAV oriģināla papildu kopija pēc
dekodēšanas netiek turēta. Maksimālais atjaunojamā stāvokļa
izmērs ir 16 MiB; lielāks stāvoklis tiek noraidīts ar kļūdu. Parametri tiek
atjaunoti sinhroni; tāpat kā JUCE stāvokļa saglabāšana, šis izsaukums nav
reāllaika drošs. Sample dekodēšana notiek atsevišķā pavedienā.
Ja projekta stāvoklis ir nederīgs vai atjaunošanas rinda ir pilna, parādās
brīdinājums un tiek saglabāts iepriekšējais stāvoklis. Atjauno derīgu
projektu, lai ielādētu paredzētās skaņas.

RACK sākotnēji ir izslēgts un tukšs; vecie projekti un rūpnīcas preseti
neieslēdz to. Iepriekšējie FX un to automatizācija paliek atsevišķi.
Rack buferi tiek rezervēti sagatavošanas laikā (līdz 384 kHz); ja sagatavošana
neizdodas, rack tiek apiets un redzams kļūdas paziņojums; veiksmīga atkārtota
sagatavošana kļūdu notīra. Tipu automatizācijai ir fiksēts diapazons 0–127:
0 ir tukšs, 1 saturators, 2 delay, 3 gain, 4 DC remover, 5 low-pass,
6 high-pass, 7 band-pass, 8 notch, 9 parametric EQ un 10 graphic EQ;
pārējie pašlaik tiek apieti.
Filtru un EQ parametru automatizācija tiek nogludināta 20 ms laikā; tipa
maiņa pārslēdzas caur rack bypass. Ļoti strauja vai rezonējoša automatizācija
joprojām var radīt pārejas artefaktus. Filtriem un EQ vajadzīga 8–384 kHz
paraugošanas frekvence: zem 8 kHz, izvēloties filtru vai EQ, viss rack tiek apiets
un redzams kļūdas paziņojums; noņemot to, darbība atjaunojas.
DC filtrs, mainot cutoff, saglabā savu stāvokli; tipa maiņa un atkārtota
sagatavošana to notīra. Bypass laikā filtrs tiek darbināts ar nulles signālu.

Žanru atzīmes apraksta skaņu dizaina ievirzi, nevis ietver sekvenceru,
bungas vai sample bibliotēku. Skaņas ir veidotas no sintezatora parametriem,
nevis pārņemtas no komerciāliem presetiem. Šis joprojām ir prototips; jaunie
parametri saglabājas DAW projekta stāvoklī, bet to noklusējumi un DSP izmaiņas
var mainīt agrāku projektu skanējumu.

## Kompilēšana Linux vidē

Projektam vajadzīgs CMake, C++ kompilators un JUCE platformas atkarības.
CMake automātiski lejupielādē JUCE 8.0.8; esošu JUCE avota mapi var norādīt ar
`-DJUCE_SOURCE_DIR=/path/to/JUCE`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target CORESynth_VST3 CORESynth_Standalone
```

VST3 atrodas `build/CORESynth_artefacts/Release/VST3/CORE_SYNTH.vst3`.
Konfigurācija pēc kompilēšanas arī kopē spraudni uz `~/.vst3`, aizstājot
esošo CORE_SYNTH kopiju. Atsevišķā lietotne atrodas
`build/CORESynth_artefacts/Release/Standalone/CORE_SYNTH`.
AU jākompilē macOS vidē; šajā Linux vidē tas nav pārbaudīts.

## Windows VST3

Nepieciešams Visual Studio 2022 ar "Desktop development with C++", CMake un Git.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --target CORESynth_VST3 --parallel
```

Kopē visu `build/CORESynth_artefacts/Release/VST3/CORE_SYNTH.vst3` mapi uz
`C:\Program Files\Common Files\VST3\` un Bitwig Studio iestatījumos atjauno
VST3 spraudņu sarakstu. Izveido instrumentu celiņu, ielādē CORE_SYNTH un
nosūti tam MIDI notis. Spraudnis nav parakstīts, un Windows vai drošības
programmatūra var prasīt apstiprinājumu.

Lai palaistu skaņas dzinēja testus:

```sh
cmake -S . -B build -DCORE_SYNTH_BUILD_TESTS=ON
cmake --build build --target CORESynthTests
ctest --test-dir build --output-on-failure
```

Linux vidē saskarnes piesaistes un izvietojumu var pārbaudīt ar virtuālu
displeju:

```sh
xvfb-run -a ./build/CORESynthTests_artefacts/Release/CORESynthTests --gui
```

## Iedvesma

Saskarnes un skaņas dizaina virzienu iedvesmojuši mūsdienu instrumentu
krāsaini vadības bloki, modulācija un vairāku sintēzes veidu apvienošana:
[Arturia Pigments](https://www.arturia.com/products/software-instruments/pigments/overview)
un [Xfer Serum 2](https://xferrecords.com/products/serum-2).
