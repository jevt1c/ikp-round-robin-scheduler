# Rezultati testiranja

Projekat: Round Robin Task Scheduler (3b). Merenja su urađena 20.12.2026, a VS Profiler, PerfView i poslednja Debug provera 22.12.2026.

## 1. Pregled

| Provera | Šta pokazuje | Rezultat |
|---|---|---|
| Unit testovi (`CommonTests`) | strukture podataka rade ispravno | svi prolaze, Debug i Release |
| Stress test 1 | brzina Scheduler-a sa mnogo kratkih zadataka | 30.000/30.000 tačnih, oko 40.100 zadataka/s |
| Stress test 2 | raspodela dugih zadataka i iskorišćenost procesora | 600/600 tačnih, CPU 98–100% |
| Ubijanje Worker-a tokom rada | nijedan zadatak se ne gubi | 7.200/7.200 tačnih uz 166 ubijenih Worker-a |
| UMDH | curenje memorije | nema curenja; rast od 2.016 bajtova objašnjen u 5.1 |
| Performance Monitor | niti, handle-ovi i memorija tokom rada | handle-ovi se posle svakog testa vraćaju na 73 |
| WinDbg | stanje niti i brava | sve niti čekaju, nijedna brava nije zaključana |
| VS Profiler, PerfView | gde se troši vreme | Scheduler: najviše na mrežu; Worker: 99,8% na računanje |

## 2. Okruženje

| | |
|---|---|
| Procesor | Intel Core i7-1065G7, 4 jezgra / 8 niti |
| Memorija | 16 GB |
| Sistem | Windows 10 Home, build 19045 |
| Prevodilac | Visual Studio 2026 (toolset v145), x64 |
| Verzija programa | Release, osim gde piše drugačije |

Svi procesi rade na istom računaru i komuniciraju preko `127.0.0.1`. Svaki Worker ima 4 niti u thread pool-u. Ispis poruka je isključen (komanda `l`), da se ne bi merila brzina konzole.

## 3. Stress testovi

Alat `StressTest` pokrene više klijenata odjednom. Svaki šalje zadatke `SUM 1..n` i proverava rezultat formulom `n(n+1)/2`, nezavisno od Worker-a. Oba testa su rađena sa **4 Worker-a**, po **3 puta**.

### 3.1 Test 1 – mnogo kratkih zadataka

100 klijenata × 100 zadataka, `n` od 1.000 do 100.000. Računanje je zanemarljivo, pa se meri koliko brzo Scheduler prima, raspoređuje i vraća zadatke.

| Pokretanje | Tačnih | Vreme (s) | Zadataka/s | Prosek (ms) | Medijana (ms) | p95 (ms) | Maksimum (ms) |
|---|---|---|---|---|---|---|---|
| 1 | 10.000/10.000 | 0,26 | 38.188,1 | 2,39 | 2,42 | 3,57 | 9,52 |
| 2 | 10.000/10.000 | 0,24 | 41.571,0 | 2,09 | 2,09 | 3,35 | 5,88 |
| 3 | 10.000/10.000 | 0,25 | 40.544,6 | 2,21 | 2,18 | 3,31 | 4,67 |
| **Prosek** | | **0,25** | **40.101,2** | **2,23** | **2,23** | **3,41** | **6,69** |

Kolone od „Prosek“ do „Maksimum“ su kašnjenje: vreme od slanja zadatka do prijema rezultata. p95 znači da je 95% zadataka završeno brže od te vrednosti.

Posle svakog pokretanja Scheduler je prikazao jednak broj primljenih zadataka i poslatih rezultata, i `Zadataka u toku: 0`.

**Raspodela po Worker-ima** posle prvog pokretanja: 2.054 / 3.783 / 2.092 / 2.071. Nije ravnomerna, i to je očekivano. Scheduler bira Worker-a sa **najmanje aktivnih** zadataka, a Round Robin odlučuje samo kada ih više ima jednako. Kratki zadaci se završe za delić milisekunde, pa Worker koji brže vraća rezultate češće ima najmanje aktivnih i dobija više posla.

### 3.2 Test 2 – dugi zadaci

20 klijenata × 10 zadataka, `n` od 100 miliona do milijardu. Računanje traje dugo, pa se vidi raspodela po broju aktivnih zadataka i rad thread pool-a.

| Pokretanje | Tačnih | Vreme (s) | Zadataka/s | Prosek (ms) | Medijana (ms) | p95 (ms) | Maksimum (ms) |
|---|---|---|---|---|---|---|---|
| 1 | 200/200 | 10,40 | 19,2 | 958,23 | 885,19 | 1.748,15 | 2.133,07 |
| 2 | 200/200 | 11,41 | 17,5 | 1.032,23 | 985,21 | 1.982,90 | 2.312,03 |
| 3 | 200/200 | 11,75 | 17,0 | 1.054,66 | 1.022,40 | 1.929,14 | 2.238,84 |
| **Prosek** | | **11,19** | **17,9** | **1.015,04** | **964,27** | **1.886,73** | **2.227,98** |

**Raspodela:** tokom testa je 20 zadataka u toku, a Scheduler je u većini ispisa pokazao po **5 aktivnih na svakom Worker-u**. Kada neki zadatak upravo završi, razlika je najviše 1. Veće razlike se vide samo na samom kraju testa, kada više nema novih zadataka za dodelu.

**Procesor:** opterećenje je 98–100% tokom celog testa, pa je ograničenje brzina procesora, a ne Scheduler.

### 3.3 Poređenje broja Worker-a i niti

Istih 80 dugih zadataka (20 klijenata × 4, `n` od 100 miliona do milijardu), po 3 puta:

| Raspored | Ukupno niti | Tri merenja (s) | Prosek (s) | Ubrzanje |
|---|---|---|---|---|
| 1 Worker × 1 nit | 1 | 16,83 / 19,70 / 19,55 | 18,69 | 1,00× |
| 1 Worker × 4 niti | 4 | 6,63 / 6,98 / 6,41 | 6,67 | 2,80× |
| 4 Worker-a × 1 nit | 4 | 5,55 / 6,92 / 6,86 | 6,44 | 2,90× |
| 2 Worker-a × 4 niti | 8 | 4,18 / 4,81 / 4,41 | 4,47 | 4,19× |
| 4 Worker-a × 4 niti | 16 | 4,76 / 4,77 / 4,61 | 4,71 | 3,97× |

Najbolje je 8 niti, koliko procesor ima logičkih jezgara. Preko toga nema ubrzanja.
## 4. Otpornost na pad Worker-a

60 klijenata × 60 zadataka sa 3 Worker-a. Dok test traje, jedan Worker se nasilno ugasi otprilike svakih 120 ms i umesto njega se pokrene novi.

| | Debug | Release |
|---|---|---|
| Tačnih rezultata | 3.600/3.600 | 3.600/3.600 |
| Ubijenih Worker-a | 74 | 92 |
| Nezavršenih zadataka kod ubijenih Worker-a | 2.594 | 3.296 |
| Od toga vraćeno u red | 2.594 | 3.296 |
| Zadataka u toku na kraju | 0 | 0 |

Svaki nezavršen zadatak je vraćen u red i dodeljen drugom Worker-u. Nijedan klijent nije ostao bez rezultata. Isti zadatak može da se vrati više puta, ako padne i sledeći Worker koji ga je dobio.

Greška pri samom slanju zadatka Worker-u nije se desila nijednom, pa taj deo koda ovim testom **nije pokriven**.

## 5. Memorija

### 5.1 UMDH

Postupak, sa 4 Worker-a: test 1 za zagrevanje, snimak 1, isti test, snimak 2, isti test, snimak 3.

| Poređenje | Scheduler | Worker |
|---|---|---|
| snimak 1 → 2 | **+2.016 bajtova** (10 zauzeća više) | 0 |
| snimak 2 → 3 | 0 | 0 |

Rast od 2.016 bajtova u Scheduler-u sastoji se od dva dela:

| Šta | Bajtova | Objašnjenje |
|---|---|---|
| Jedan blok 1.536 → 3.072 | +1.536 | veličina odgovara proširenju kružnog bafera, koji se udvostruči kada se napuni i ne smanjuje se |
| 10 blokova od 48 bajtova | +480 | strukture koje Windows pravi za kritične sekcije |

**Odakle blokovi od 48 bajtova?** Kada se dve niti prvi put sudare na istoj kritičnoj sekciji, Windows za nju napravi strukturu `RTL_CRITICAL_SECTION_DEBUG` (48 bajtova). Svaki klijent u Scheduler-u ima svoju kritičnu sekciju (`sendLock`). Kada se odjavi, Scheduler je obriše, ali Windows tu strukturu ne oslobodi, već je ostavi u zalihi za sledeću kritičnu sekciju.

Ovo je provereno WinDbg-om, u posebnim pokretanjima istog programa: deo tih blokova pripada kritičnim sekcijama koje još postoje, a ostali su prazni i povezani u listu. U pokretanju u kom je tražen početak te liste, nađen je u `ntdll!RtlCriticalSectionDebugSList`. Nijedna struktura koju Scheduler sam zauzima nema 48 bajtova (`ClientEntry` 56, `TaskEntry` 32, `WorkerEntry` 72, čvor HashMap-e 24).

Da je ovo curenje, broj blokova bi rastao sa svakim testom. Zato je isti program proveren i na **30 testova zaredom** (600.000 zadataka, 3.000 klijenata):

| Posle testa | 1 | 2 | 5 | 10 | 20 | 30 |
|---|---|---|---|---|---|---|
| Blokova od 48 bajtova | 6 | 12 | 14 | 14 | 14 | 14 |
| Ukupno zauzeća | 219 | 225 | 227 | 227 | 227 | 230 |
| Ukupno bajtova | 103.137 | 103.425 | 103.521 | 105.057 | 105.057 | 108.057 |

Posle 600.000 zadataka Scheduler drži samo oko 5 KB više nego posle prvih 20.000. Da se po zadatku gubi i najmanji zapis (`TaskEntry`, 32 bajta), bilo bi to preko 18 MB.

**Zaključak:** ni Scheduler ni Worker nemaju curenje memorije.

**Ograničenje:** na ovom računaru UMDH nije zabeležio stekove poziva (javlja `Stack Trace Database is full`), pa izveštaj pokazuje koliko je zauzeto, ali ne i iz koje funkcije. Zato je poreklo blokova provereno WinDbg-om.

### 5.2 Debug provera

U Debug verziji program na kraju ispisuje memoriju koja nije oslobođena (`_CRTDBG_LEAK_CHECK_DF`). Ni Scheduler, ni Worker, ni Client nisu prijavili ništa. Probni program koji namerno ne oslobodi memoriju bio je prijavljen, dakle provera radi. Provera je ponovljena 22.12.2026. na konačnoj verziji koda, sa istim rezultatom.

## 6. Performance Monitor

Scheduler i 2 Worker-a: 10 s mirovanja, pa tri puta test 1 sa po 10 s pauze.

| Scheduler | Pre testa | Tokom testa (najviše) | Posle 1. testa | Posle 2. testa | Posle 3. testa |
|---|---|---|---|---|---|
| Niti | 8 | 8 | 8 | 5 | 5 |
| Handle-ovi | 69 | 173 | 73 | 73 | 73 |
| Private Bytes (KB) | 804 | 912 | 904 | 828 | 876 |

| Worker (prvi) | Pre testa | Posle 1. testa | Posle 2. testa | Posle 3. testa |
|---|---|---|---|---|
| Niti | 9 | 9 | 6 | 6 |
| Handle-ovi | 63 | 71 | 71 | 71 |
| Private Bytes (KB) | 812 | 820 | 736 | 736 |

- **Niti:** Scheduler ima 5 svojih niti (main, TK, TD, TW i TR), a Worker 6 (main, TRecv i 4 u thread pool-u). Još po 3 niti na početku napravi Windows, i one se same ugase posle nekog vremena. Broj niti se ne povećava sa brojem klijenata.
- **Handle-ovi:** 100 klijenata znači 100 soketa, pa broj tokom testa poraste za oko 100. Posle svakog testa se vrati na 73, dakle svi soketi se zatvaraju.
- **Private Bytes:** u dužoj proveri od 40 testova (400.000 zadataka) porasle su sa 912 KB (posle 1. testa) na 1.032 KB (posle 10.), a od 11. do 40. su se kretale između 988 i 1.108 KB. Rast se usporava, a broj handle-ova je sve vreme bio isti.
- **Gašenje:** posle komande `q` ugasili su se i Scheduler i oba Worker-a.

## 7. WinDbg

Debugger je priključen na Scheduler dok radi, pre i posle stress testa.

**Niti (`~*k`).** Kada nema posla, sve niti čekaju:

| Nit | Gde čeka |
|---|---|
| main | `fgets` – komanda sa tastature |
| TK | `select` – poruke klijenata |
| TD | `BlockingQueue::Pop` – red zadataka |
| TW | `select` – poruke Worker-a |
| TR | `BlockingQueue::Pop` – red rezultata |

**Brave (`!locks`).** Nijedna kritična sekcija nije bila zaključana, ni pre ni posle testa, dakle nema znakova dead-lock-a.

**Round Robin.** Program je zaustavljen u `WorkerList::Dispatch`, sa dva slobodna Worker-a:

| | `lastIndex_` | aktivnih kod Worker-a [0] | aktivnih kod Worker-a [1] |
|---|---|---|---|
| Pre dodele | 1 | 0 | 0 |
| Posle dodele | 0 | 1 | 0 |

Oba imaju jednako zadataka, pa je izabran sledeći posle poslednjeg, ukrug: posle [1] dolazi [0]. Kada je debugger otkačen, Client je dobio rezultat i Scheduler je normalno nastavio rad.

## 8. VS Profiler i PerfView

Snimljeno sa 4 Worker-a po 4 niti, u Release verziji. Slike su u projektnoj dokumentaciji, odeljak 4.10.

### 8.1 VS Profiler

| Proces | Test | Tačnih | Najskuplje funkcije (Self CPU) |
|---|---|---|---|
| Scheduler | 100 klijenata × 1.500 kratkih zadataka | 150.000/150.000 | `send` 36,11%, `select` 25,45%, `recv` 14,74%, `WaitForMultipleObjects` 3,87%, `ReleaseSemaphore` 3,76% |
| Worker | 20 klijenata × 6 dugih zadataka | 120/120 | `Worker::ExecuteJob` 99,77% |

VS je za sistemske funkcije prikazao samo adrese, pa su imena određena WinDbg-om (komanda `ln`).

### 8.2 PerfView

| Proces | Test | Tačnih | Najskuplje funkcije |
|---|---|---|---|
| Scheduler | 100 klijenata × 400 kratkih zadataka | 40.000/40.000 | `send` 53,3%, `select` 25,6%, `recv` 4,9%; sav kod Scheduler-a zajedno 4,2% |
| Worker | 20 klijenata × 6 dugih zadataka | 120/120 | `Worker::ExecuteJob` 99,1%; četiri niti pool-a dele posao 23,0–27,2% |

Thread Time za Scheduler, tokom 5,32 s koliko je test trajao:

| Nit | Radi | Čeka |
|---|---|---|
| TK | 66,0% | 34,0% |
| TW | 45,8% | 54,2% |
| TD | 30,9% | 69,1% |
| TR | 29,9% | 70,1% |

**Zaključak:** Scheduler najviše vremena troši na mrežu, a ne na strukture podataka. Worker skoro sve vreme računa.

**Ograničenje:** PerfView usporava sistem, jer beleži svako buđenje niti (7.514 zadataka/s umesto oko 40.100). Zato se iz njega čita odnos među nitima i funkcijama, a ne brzina.

## 9. Zaključak

- Svi rezultati u svim testovima su tačni, i kada se Worker-i gase usred posla.
- Scheduler obradi oko 40.100 kratkih zadataka u sekundi, uz prosečno kašnjenje od 2,2 ms.
- Kod dugih zadataka posao je ravnomerno podeljen, a procesor potpuno iskorišćen.
- Kod kratkih zadataka najviše koštaju `send`, `select` i `recv`, a mape i redovi skoro ništa.
- Memorija, niti i handle-ovi ne rastu sa brojem obrađenih zadataka.

## 10. Izvorni podaci

Fajlovi su u folderu `merenja`:

| Fajl | Sadržaj |
|---|---|
| `stress_testovi.txt` | ispis oba stress testa i stanje Scheduler-a |
| `UMDH_Scheduler.txt`, `UMDH_Worker.txt` | poređenje snimaka 1 i 2 |
| `UMDH_Scheduler_2_3.txt`, `UMDH_Worker_2_3.txt` | poređenje snimaka 2 i 3 |
| `skaliranje.csv` | poređenje broja Worker-a i niti |
| `zauzeca_30_testova.csv`, `memorija_40_testova.csv` | memorija kroz niz uzastopnih testova |
| `perfmon_brzo.csv` | niti, handle-ovi i Private Bytes, uzorak na oko 50 ms |
| `windbg_1_pre.txt`, `windbg_2_posle.txt`, `windbg_3_dispatch.txt` | ispis debugger-a |
