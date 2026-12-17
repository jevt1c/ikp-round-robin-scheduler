# Uputstvo za PerfView i WinDbg

Pre ovoga mora da radi sve iz „Uputstva za Visual Studio“, a stress test iz „Uputstva za stress test i UMDH“. Koristi se **Release** verzija, sa isključenim ispisom (`l`).

| Alat | Šta pokazuje | Šta dokazujemo |
|---|---|---|
| PerfView | gde niti troše vreme: i na procesoru (CPU), i dok čekaju (blokirane) | niti Scheduler-a uglavnom spavaju; Worker troši procesor na računanje |
| WinDbg | stanje „zamrznutog“ procesa: niti i njihovi stekovi, handle-ovi, brave, promenljive | kako izgleda svaka nit iznutra; nema dead-lock-a; Round Robin uživo |

---

## Deo 1 – PerfView

### 1.1 Preuzimanje (jednom)

PerfView je jedan `.exe` fajl, bez instalacije:
1. Otvori https://github.com/microsoft/perfview/releases i u poslednjem izdanju preuzmi **`PerfView.exe`**.
2. Stavi ga npr. u `C:\Tools\PerfView.exe`.
3. Pokreći ga uvek **kao administrator** (desni klik → Run as administrator). Snimanje radi preko ETW-a (Event Tracing for Windows), za šta trebaju administratorska prava.

### 1.2 Snimanje

1. Pokreni sistem iz `x64\Release`: `Scheduler.exe` i četiri `Worker.exe`, sa isključenim ispisom.
2. U PerfView-u: **Collect → Collect** (`Alt+C`).
3. U prozoru koji se otvori:
   - **Data File**: npr. `C:\perfview\test1.etl`;
   - štikliraj **Zip** i **Merge**;
   - klikni **Advanced Options** i štikliraj **Thread Time** (pored već uključenih CPU Samples). Ovo je bitno: bez toga se vidi samo vreme na procesoru, a ne i vreme čekanja.
4. Klikni **Start Collection**.
5. U PowerShell-u pokreni test 1:
   ```
   .\StressTest.exe 100 100 1000 100000
   ```
6. Kad StressTest završi, klikni **Stop Collection**. PerfView spaja i pakuje podatke (može da potraje minut).
7. Isto ponovi za test 2, u novi fajl (`C:\perfview\test2.etl`):
   ```
   .\StressTest.exe 20 10 100000000 1000000000
   ```

### 1.3 Simboli

Da bi PerfView prikazao imena naših funkcija, mora da zna gde su `.pdb` fajlovi:
- **File → Set Symbol Path** i dodaj na kraj, posle `;`, putanju do `x64\Release`, npr.:
  ```
  ...;C:\Users\<tvoje_ime>\Desktop\ikp projekat\x64\Release
  ```

Kada u nekom prikazu vidiš `scheduler!?` ili `worker!?`, simboli nisu učitani: označi taj red, desni klik → **Lookup Symbols** (`Alt+S`).

### 1.4 CPU Stacks – gde se troši procesor

1. Levo, u stablu ispod `test1.etl.zip`, dvoklik na **CPU Stacks**.
2. Izaberi proces **Scheduler** i klikni OK.
3. Polje **GroupPats** gore obriši (isprazni) i pritisni Enter. Inače PerfView spaja sve funkcije jednog modula u jedan red.
4. Kartica **By Name**: funkcije sortirane po vremenu. **Exc** je vreme u samoj funkciji (isto što i Self u VS Profiler-u), a **Inc** je vreme sa pozvanim funkcijama.
5. Kartica **CallTree**: stablo poziva, od niti nadole.

**Očekivano (Scheduler, test 1):** isto kao u VS Profiler-u. Najviše je sistemskih mrežnih funkcija (`ws2_32`, `mswsock`, `ntoskrnl`, `afd`), a naše funkcije imaju mali Exc.
**Očekivano (Worker, test 2):** skoro sve je u `worker!ExecuteTask` / `Sum`.

PerfView pored VS Profiler-a pokazuje i **kernel** (`ntoskrnl`, `afd.sys`, `tcpip.sys`), dakle koliko TCP košta u samom Windows-u.

### 1.5 Thread Time Stacks – kada niti čekaju

Ovo je ono što VS Profiler ne pokazuje.

1. Dvoklik na **Thread Time Stacks** (ili **Thread Time (with StartStop Activities) Stacks**), izaberi **Scheduler**.
2. Obriši **GroupPats**.
3. **CallTree**: za svaku nit vidi se ukupno vreme, podeljeno na:
   - **CPU_TIME**: nit je radila na procesoru;
   - **BLOCKED_TIME**: nit je spavala (čekala semafor, event, `select` ili `recv`).

**Očekivano za Scheduler:**

| Nit | Prepoznaješ je po funkciji | Najveći deo vremena |
|---|---|---|
| TK | `Scheduler::ClientThreadMain` / `RunClientThread` | BLOCKED u `select` |
| TD | `DispatchThreadMain` / `RunDispatchThread` | BLOCKED u `BlockingQueue::Pop` (semafor) |
| TW | `WorkerThreadMain` / `RunWorkerThread` | BLOCKED u `select` |
| TR | `ResultThreadMain` / `RunResultThread` | BLOCKED u `BlockingQueue::Pop` |
| main | `main` | BLOCKED u čitanju tastature (`fgets`) |

**Zaključak za dokumentaciju:** niti Scheduler-a skoro sve vreme spavaju i bude se samo kada stigne posao. Nema aktivnog čekanja (busy-wait), a CPU vreme je malo u odnosu na ukupno.

**Za Worker (test 2):** niti pool-a su skoro sve vreme u CPU_TIME (računaju), a TRecv je BLOCKED u `select`.

> U Release verziji kompajler ponekad ugradi (inline) `RunClientThread` u `ClientThreadMain`, pa se vidi samo jedno od ta dva imena. To je normalno.

### 1.6 Šta sačuvati

- `.etl.zip` fajlovi su veliki i **ne idu u arhivu**.
- Za dokumentaciju: snimak ekrana **By Name** za Scheduler i Worker, i **CallTree** iz Thread Time za Scheduler (raširene sve četiri niti, da se vidi BLOCKED_TIME).

---

## Deo 2 – WinDbg

### 2.1 Instalacija (jednom)

Dve mogućnosti, komande su iste:
- **Novi WinDbg** (preporuka): u PowerShell-u `winget install Microsoft.WinDbg`, ili iz Microsoft Store-a („WinDbg“).
- **Klasični** `windbg.exe`, koji je već instaliran uz UMDH: `C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\windbg.exe`.

### 2.2 Kačenje na Scheduler

1. Pokreni `Scheduler.exe` i dva `Worker.exe` iz `x64\Release`. **Ostavi ispis uključen**, da vidiš šta se dešava.
2. Pokreni WinDbg i izaberi **File → Attach to process** (u klasičnom: `F6`) → **Scheduler.exe**.
3. **Proces je sada zamrznut**: sve njegove niti stoje. Komande se kucaju u polje dole (prompt `0:005>` ili slično).
4. Podesi simbole:
   ```
   .sympath srv*C:\Symbols*https://msdl.microsoft.com/download/symbols;C:\Users\<tvoje_ime>\Desktop\ikp projekat\x64\Release
   .reload
   ```

> **Važno:** proces nastavlja sa `g` (go), a ponovo se zaustavlja sa **Break** (`Ctrl+Break`, ili dugme Break). Na kraju **ne kucaj `q`**, jer to ubija proces. Koristi **`qd`** (quit and detach): WinDbg se odvoji, a Scheduler nastavi da radi.

### 2.3 Niti i njihovi stekovi

```
~
```
Spisak niti. Scheduler ima main nit, četiri naše niti i nekoliko sistemskih (Windows ih pravi za sebe, npr. za Winsock).

```
~*k
```
Stek **svake** niti. Nađi naše po imenima funkcija:

| Nit | Vrh steka (najbliže vrhu, posle sistemskih funkcija) |
|---|---|
| main | `Scheduler!main` → `fgets` → `ReadFile`/`ReadConsole` |
| TK | `Scheduler!Scheduler::ClientThreadMain` → `select` |
| TD | `Scheduler!Scheduler::DispatchThreadMain` → `BlockingQueue::Pop` → `WaitForMultipleObjects` |
| TW | `Scheduler!Scheduler::WorkerThreadMain` → `select` |
| TR | `Scheduler!Scheduler::ResultThreadMain` → `BlockingQueue::Pop` → `WaitForMultipleObjects` |

Čita se **odozdo nagore**: dole je početak niti (`RtlUserThreadStart`), a gore je funkcija u kojoj nit trenutno stoji (`NtWaitForMultipleObjects`, `NtDeviceIoControlFile` za `select`…). Ovo je isti zaključak kao Thread Time u PerfView-u, ali za jedan trenutak: sve niti čekaju, nijedna ne vrti petlju.

```
!runaway
```
Koliko je procesorskog vremena potrošila svaka nit od početka. Kad nema posla, vrednosti se ne menjaju.

### 2.4 Handle-ovi

```
!handle 0 0
```
Zbirno: koliko handle-ova kog tipa proces ima (`Event`, `Semaphore`, `Thread`, `File` za sokete…). Zapiši vrednosti, pa `g`, pusti test 1, Break i ponovo `!handle 0 0`. Brojevi treba da budu isti kao pre testa, što je isti dokaz kao Handle Count u Performance Monitor-u.

### 2.5 Kritične sekcije – provera dead-lock-a

```
!locks
```
Prikazuje kritične sekcije koje su **trenutno zaključane** i koja nit ih drži. Kada je proces zaustavljen dok nema posla, spisak treba da bude prazan (`Scanned N critical sections`, bez zaključanih).

Kada program „zamrzne“ (sve niti stoje, a posao se ne pomera), `!locks` i `~*k` su prvi koraci: vidi se koja nit drži koju bravu i šta čeka. Ako nit A drži bravu 1 i čeka bravu 2, a nit B drži bravu 2 i čeka bravu 1, to je dead-lock. Naš kod to sprečava istim redosledom zaključavanja (Objašnjenje, 6.5).

### 2.6 Round Robin uživo (breakpoint)

1. Postavi tačku prekida na izbor Worker-a:
   ```
   bp Scheduler!WorkerList::Dispatch
   g
   ```
2. Iz `Client.exe` pošalji `SUM 1 1000`. Scheduler stane na početku `Dispatch`.
3. Pogledaj niz Worker-a:
   ```
   dx this->count_
   dx this->lastIndex_
   dx this->workers_[0]->activeTasks
   dx this->workers_[1]->activeTasks
   ```
   Iz `lastIndex_` i `activeTasks` sam zaključi koga će Dispatch izabrati, pa proveri:
   ```
   gu
   ```
   (`gu` = izvrši do kraja funkcije). Sada `dx this->lastIndex_` pokazuje izabranog.
4. Ukloni tačku prekida i pusti program:
   ```
   bc *
   g
   ```

> U Release verziji su neke lokalne promenljive „optimized away“, pa se ne vide. Zato su gore polja objekta (`this->…`), koja se uvek vide. Ako `this` nije dostupan, uradi ovaj deo u **Debug** verziji.

### 2.7 Dump fajl

Snimak celog stanja procesa u fajl, koji se kasnije otvara bez pokrenutog programa (tako se analiziraju padovi i zamrzavanja kod korisnika):
```
.dump /ma C:\umdh\scheduler.dmp
```
Kasnije: **File → Open dump file** i iste komande (`~*k`, `!locks`, `!handle`). Dump je velik i **ne ide u arhivu**.

### 2.8 Kraj

```
qd
```
WinDbg se odvoji, a Scheduler nastavi da radi. Proveri u prozoru Scheduler-a da i dalje prima komande (`s`).

---

## Šta mi poslati

- snimke ekrana iz PerfView-a: By Name za Scheduler i Worker, i Thread Time CallTree za Scheduler;
- izlaz komandi `~*k`, `!handle 0 0` (pre i posle testa) i `!locks` iz WinDbg-a (desni klik → Select All, Copy);
- ako bilo šta odstupa od očekivanog, tekst ili snimak tog dela.
