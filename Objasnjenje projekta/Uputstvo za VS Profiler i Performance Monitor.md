# Uputstvo za VS Profiler i Performance Monitor

Pre ovoga mora da radi sve iz „Uputstva za Visual Studio“, a stress test iz „Uputstva za stress test i UMDH“.

Oba alata se koriste u **Release** verziji, sa isključenim ispisom (`l` u svakom prozoru), i **bez** `gflags +ust` (vidi UMDH uputstvo, 2.7).

| Alat | Šta pokazuje | Šta dokazujemo |
|---|---|---|
| VS Profiler (CPU Usage) | u kojim funkcijama program troši procesorsko vreme | gde je usko grlo; da naš kod nije problem |
| Performance Monitor | broj niti, handle-ova i memoriju procesa kroz vreme | da se niti, handle-ovi i memorija ne gomilaju |

---

## Deo 1 – VS Profiler

### 1.1 Profilisanje Scheduler-a (test 1)

1. U VS izaberi **Release** i **x64** i uradi **Rebuild Solution**.
2. Iz PowerShell-a u `x64\Release` pokreni `Scheduler.exe` i četiri `Worker.exe`, i u svima isključi ispis (`l`).
3. U VS: **Debug → Performance Profiler** (`Alt+F2`).
4. Gore levo, **Change Target → Running Process**, izaberi **Scheduler.exe** sa liste i potvrdi.
5. Štikliraj samo **CPU Usage** i klikni **Start**. VS sada snima.
6. U PowerShell-u pokreni test 1:
   ```
   .\StressTest.exe 100 100 1000 100000
   ```
7. Kad StressTest ispiše rezultat, u VS klikni **Stop Collection**. Posle nekoliko sekundi pojavi se izveštaj.

### 1.2 Čitanje izveštaja

- **Grafik CPU** na vrhu: koliko je procesor bio zauzet tokom testa.
- **Top Functions**: funkcije sortirane po vremenu. **Self** je vreme u samoj funkciji, a **Total** je vreme sa svim funkcijama koje je ona pozvala.
- **Hot Path**: najskuplja putanja poziva.
- Dvoklik na funkciju otvara **Call Tree** i izvorni kod sa vremenom po liniji.

**Šta očekujemo za Scheduler:** najviše vremena odlazi na sistemske mrežne funkcije: `send`, `recv` i `select` (moduli `ws2_32`, `mswsock`, `ntdll`, `KernelBase`). Naše funkcije (`ProtoReceive`, `NetSendAll`, `WorkerList::Dispatch`, `HashMap::Get/Put`) imaju mali **Self** procenat. Zaključak za dokumentaciju: usko grlo Scheduler-a je mreža (sistemski pozivi), a ne strukture podataka. Za to je zaslužna i HashMap: traženje je O(1), pa se ne vidi u profilu.

Ako vidiš nešto drugačije (npr. neka naša funkcija ima više od 10–20% **Self** vremena), pošalji mi snimak ekrana.

### 1.3 Profilisanje Worker-a (test 2)

Isto kao 1.1, ali:
- u koraku 4 izaberi **jedan** od `Worker.exe` procesa;
- u koraku 6 pokreni test 2:
  ```
  .\StressTest.exe 20 10 100000000 1000000000
  ```

**Šta očekujemo:** skoro sve vreme (90% i više) je u računanju, odnosno u `ExecuteTask` ili `Sum` u `TaskExecutor.cpp`. U Release verziji kompajler `Sum` često ugradi (inline) u `ExecuteTask`, pa se vidi samo jedna od njih. Mreža je zanemarljiva. Zaključak: Worker je ograničen procesorom, što je i cilj (zadatak je namerno petlja), a thread pool to vreme deli na više jezgara.

Na grafiku CPU, za Worker sa 4 niti, opterećenje treba da bude oko `4 / broj_jezgara` ukupnog procesora (npr. 50% na računaru sa 8 logičkih jezgara).

### 1.4 Šta sačuvati

- **File → Save As** sačuva snimak kao `.diagsession` fajl, koji može ponovo da se otvori u VS-u. Ovi fajlovi su veliki, pa **ne idu u arhivu**.
- Za dokumentaciju napravi **snimke ekrana**: grafik CPU i Top Functions, za Scheduler i za Worker (`Win+Shift+S`).

---

## Deo 2 – Performance Monitor

### 2.1 Pokretanje i dodavanje brojača

1. Pokreni sistem iz `x64\Release`: `Scheduler.exe` i dva `Worker.exe`, sa isključenim ispisom.
2. **Win+R → `perfmon` → Enter.**
3. Levo: **Monitoring Tools → Performance Monitor**.
4. Na grafiku je već brojač `% Processor Time` za ceo računar. Klikni ga dole na listi i obriši (`Delete`), da ne smeta.
5. Klikni zeleni **+** (Add Counters):
   1. u listi nađi i raširi objekat **Process**;
   2. označi ove brojače (drži `Ctrl`): **Thread Count**, **Handle Count**, **Private Bytes**, **% Processor Time**;
   3. dole, u **Instances of selected object**, označi **Scheduler**, **Worker** i **Worker#1** (dva Worker-a);
   4. klikni **Add >>**, pa **OK**.
6. Brojači imaju veoma različite vrednosti (niti oko 10, memorija oko milion bajtova). Zato: označi sve brojače na listi dole, desni klik → **Scale Selected Counters**. Tako svi staju na isti grafik.
7. Desni klik na grafik → **Properties → General**: **Sample every 1 second**, **Duration 600 seconds**. Tako grafik pokriva 10 minuta.

Da bi gledao jedan brojač sam: na listi dole skini kvačice sa ostalih. Za tačne brojeve izaberi prikaz **Report** (ikonica sa listom, ili `Ctrl+G` za promenu prikaza).

### 2.2 Postupak merenja

1. Sačekaj 15–20 sekundi da se vidi **početno stanje**.
2. Pokreni test 1 tri puta zaredom, sa pauzom od 15–20 sekundi između:
   ```
   .\StressTest.exe 100 100 1000 100000
   ```
3. Posle trećeg testa sačekaj još 20 sekundi.
4. Napravi snimak ekrana grafika, i za svaki brojač zapiši vrednost pre testa, tokom testa i posle testa (prikaz **Report**).

### 2.3 Šta očekujemo i šta to dokazuje

| Brojač | Scheduler | Worker | Šta dokazuje |
|---|---|---|---|
| **Thread Count** | ravna linija, oko 5 naših niti (main, TK, TD, TW, TR) + nekoliko sistemskih | ravna linija, oko 6 naših niti (main, TRecv, 4 iz pool-a) + nekoliko sistemskih | niti se prave jednom, na početku, a ne po zadatku ili klijentu (thread pool) |
| **Handle Count** | **raste za oko 100 tokom testa** (jedan soket po klijentu), pa se **vraća na početnu vrednost** | ravna linija | soketi se uredno zatvaraju kad Client ode; nema curenja handle-ova |
| **Private Bytes** | malo poraste tokom **prvog** testa (redovi i mape rastu), a posle 2. i 3. testa je ravna | ravna, ili mali rast samo prvi put | nema curenja memorije; isto kao UMDH, samo grafički |
| **% Processor Time** | skokovi samo tokom testova, inače 0 | isto | niti spavaju kad nema posla (nema aktivnog čekanja) |

**Najvažniji dokaz** su Handle Count i Private Bytes: posle 2. i 3. testa moraju da se vrate na istu vrednost kao posle 1. testa. Ako rastu sa svakim testom, nešto curi. Tada mi pošalji snimak.

**% Processor Time** može da bude i preko 100%. Za proces se računa po jezgru, pa 200% znači da su dva jezgra bila puna.

### 2.4 Uredno gašenje u Performance Monitor-u

Dok grafik radi, otkucaj `q` u Scheduler-u. Scheduler-ove linije prestaju, a i Worker-i se gase jer je Scheduler zatvorio vezu. Proveri u PowerShell-u:
```
tasklist /fi "imagename eq Scheduler.exe"
tasklist /fi "imagename eq Worker.exe"
```
Oba treba da kažu `INFO: No tasks are running which match the specified criteria.` Tako je dokazano da gašenje ne ostavlja proces koji visi.

### 2.5 Snimanje u fajl (za dokumentaciju)

Ako hoćeš merenja kao fajl, a ne samo kao snimak ekrana:

1. Levo: **Data Collector Sets → User Defined** → desni klik → **New → Data Collector Set**.
2. Ime: `IKP`, izaberi **Create manually (Advanced)** → Next.
3. Štikliraj **Performance counter** → Next.
4. **Add…** → isti brojači i instance kao u 2.1 → OK. **Sample interval: 1 second**. → Finish.
5. Desni klik na `IKP` → **Start**, pa uradi postupak iz 2.2, pa desni klik → **Stop**.
6. Rezultat je u **Reports → User Defined → IKP**. Dvoklik otvara grafik. Fajl `.blg` je u `C:\PerfLogs\Admin\IKP\`.

---

## Šta mi poslati

- snimke ekrana: Top Functions za Scheduler i za Worker;
- snimak grafika iz Performance Monitor-a i vrednosti iz 2.2 (pre, tokom i posle, za svaki brojač);
- da li `tasklist` posle gašenja ne nalazi nijedan proces.

> **Pitanje za tebe:** u materijalima sa vežbi postoji primer `TestCounters2`. Ako asistent pod „Performance Counters“ misli na **sopstvene** brojače koje program sam objavljuje (npr. „broj zadataka u redu“), a ne na ugrađene brojače procesa kao ovde, javi mi: to se dodaje u kod.
