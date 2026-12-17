# Uputstvo za stress test i UMDH

Pre ovoga mora da radi sve iz „Uputstva za Visual Studio“ (build i provere A–H).

Sva merenja se rade u **Release** verziji: Debug je višestruko sporiji i ima dodatnu proveru memorije, koja kvari i brzinu i UMDH izveštaj.

---

## Deo 1 – Stress test

### 1.1 Alat

U solution-u postoji projekat **StressTest**. To nije deo sistema, već alat za testiranje: pokrene N niti, svaka glumi jednog Client-a (sopstvena TCP veza, isti protokol `TASK → ACK → RESULT → ACK`) i pošalje M zadataka `SUM 1..n`, gde je `n` nasumičan broj iz zadatog opsega. Svaki rezultat se proverava formulom `n(n+1)/2`, nezavisno od Worker-a, koji računa petljom.

```
StressTest.exe <klijenata> <zadataka_po_klijentu> <min_n> <max_n> [ip] [port]
```

Na kraju ispiše:
- koliko je zadataka tačno, netačno ili neuspelo;
- ukupno vreme i propusnost (zadataka u sekundi);
- kašnjenje od slanja do rezultata: prosek, minimum, medijanu, p95, p99 i maksimum;
- jednu `CSV;...` liniju, koju lepiš u tabelu za dokumentaciju;
- `TEST PROSAO` ili `TEST NIJE PROSAO`.

**p95** znači: 95% zadataka je završeno brže od ove vrednosti. To je bolja mera od proseka, jer pokazuje i „loše“ slučajeve.

### 1.2 Priprema

1. Gore u VS izaberi **Release** i **x64**, pa **Build → Rebuild Solution** (treba `6 succeeded`).
2. Otvori PowerShell u folderu **`x64\Release`**.
3. Pokreni sistem:
   ```
   start .\Scheduler.exe
   start .\Worker.exe
   start .\Worker.exe
   start .\Worker.exe
   start .\Worker.exe
   ```
4. **Isključi ispis** u svakom prozoru: u Scheduler-u otkucaj `l` i Enter, a u svakom Worker-u pritisni `l`. Ispis hiljada linija bi merio brzinu konzole, a ne naš program.

### 1.3 Test 1 – mnogo kratkih zadataka (opterećenje Scheduler-a)

Zadaci su kratki, pa se meri koliko brzo **Scheduler** prima, raspoređuje i vraća zadatke: niti TK, TD, TW i TR, redovi, mape i mreža.

```
.\StressTest.exe 100 100 1000 100000
```

100 istovremenih klijenata × 100 zadataka = **10.000 zadataka**.

Posle testa, u Scheduler-u otkucaj `s`. Treba da vidiš:
- `Klijenata: 0` (svi su se uredno odjavili);
- `Primljeno zadataka` jednako `poslato rezultata`;
- `Zadataka u toku: 0`;
- da su četiri Worker-a dobila skoro isti broj zadataka (razlika od nekoliko).

### 1.4 Test 2 – dugi zadaci (opterećenje Worker-a i Round Robin)

Zadaci su dugi, pa se proverava da li **Round Robin** ravnomerno deli posao po broju aktivnih zadataka i da li thread pool koristi sva jezgra.

```
.\StressTest.exe 20 10 100000000 1000000000
```

20 klijenata × 10 dugih zadataka = 200 zadataka. Traje nekoliko desetina sekundi.

**Dok test traje:**
- otkucaj `s` u Scheduler-u nekoliko puta: broj **aktivnih** zadataka po Worker-u treba da bude skoro isti (npr. 5, 5, 5, 5 ili 6, 5, 5, 4);
- otvori **Task Manager → Performance → CPU**: opterećenje treba da bude blizu 100%.

### 1.5 Šta zapisati za dokumentaciju

Za svaki test zapiši (ili kopiraj):
- `CSV;...` liniju i blok „Rezultat“;
- ispis `s` iz Scheduler-a posle testa;
- podatke o računaru: procesor, broj jezgara, RAM (Task Manager → Performance).

Svaki test pokreni **3 puta** i u dokumentaciju upiši prosek. Pojedinačna merenja na Windows-u variraju.

> **Napomena:** pravila traže da se **dva stress testa za napredni deo dogovore sa asistentima**. Ova dva testa su predlog koji im možeš pokazati. Ako traže drugačije, alat se samo pokrene sa drugim parametrima, a za nešto sasvim drugo (npr. Worker-i koji se gase tokom testa) dopisaćemo ga.

---

## Deo 2 – UMDH

### 2.1 Šta je UMDH i šta dokazujemo

**UMDH** (User-Mode Dump Heap) snimi sva zauzeća memorije na heap-u jednog procesa, zajedno sa stekom poziva koji je napravio svako zauzeće. Dva snimka se zatim uporede, i UMDH prikaže šta je zauzeto između njih, a nije oslobođeno, i iz koje funkcije.

Dokazujemo: **posle stress testa u Scheduler-u (i Worker-u) ne ostaje memorija** koju je zauzeo test (zadaci, klijenti, rezultati).

**Zašto test „za zagrevanje“?** Neke strukture namerno rastu i ne smanjuju se: `RingBuffer` se udvostruči kad se napuni (`Grow`), a `HashMap` udvostruči tabelu (`Rehash`). To nije curenje, nego ispravno ponašanje. Zato:
1. prvo jedan test „za zagrevanje“, posle kog su strukture već narasle do najveće potrebne veličine;
2. **snimak 1**;
3. isti test još jednom;
4. **snimak 2**.

Između snimaka 1 i 2 strukture nemaju razloga da rastu, pa svaki rast znači curenje.

### 2.2 Instalacija (jednom)

UMDH i GFlags su deo paketa **Debugging Tools for Windows**:

1. Proveri da li već postoje: `C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\umdh.exe`.
2. Ako ne postoje: **Settings → Apps → Installed apps → Windows Software Development Kit → Modify → Change**, štikliraj **Debugging Tools for Windows** i završi instalaciju.
   (Ako SDK nije na listi, preuzmi „Windows SDK“ sa Microsoft-ovog sajta i u instalaciji izaberi samo **Debugging Tools for Windows**.)

U istom folderu su i `gflags.exe` i `windbg.exe`, koji trebaju kasnije.

### 2.3 Priprema (jednom po programu)

Otvori **Command Prompt kao administrator** (Start → `cmd` → desni klik → Run as administrator) i otkucaj:

```
cd "C:\Program Files (x86)\Windows Kits\10\Debuggers\x64"
gflags /i Scheduler.exe +ust
gflags /i Worker.exe +ust
```

Odgovor treba da sadrži: `ust - Create user mode stack trace database`. Ovim Windows-u kažeš da za ta dva programa pamti stek poziva za svako zauzeće memorije. Podešavanje važi po imenu programa, dok ga ne isključiš (2.6).

Zatim, u **istom** prozoru, podesi gde UMDH traži simbole (imena funkcija). Putanju do `x64\Release` zameni svojom:

```
set _NT_SYMBOL_PATH=srv*C:\Symbols*https://msdl.microsoft.com/download/symbols;C:\Users\<tvoje_ime>\Desktop\ikp projekat\x64\Release
```

Prvi deo služi za Windows funkcije (skida ih sa interneta u `C:\Symbols`), a drugi za naše funkcije (`.pdb` fajlovi su pored `.exe` fajlova).

Napravi i folder za izveštaje:
```
mkdir C:\umdh
```

### 2.4 Snimanje – Scheduler

1. Pokreni sistem iz `x64\Release` kao u 1.2 (Scheduler i 4 Worker-a) i isključi ispis (`l`).
2. U admin prozoru nađi PID Scheduler-a:
   ```
   tasklist /fi "imagename eq Scheduler.exe"
   ```
   PID je broj u drugoj koloni, npr. `12345`.
3. **Zagrevanje** (u PowerShell-u u `x64\Release`):
   ```
   .\StressTest.exe 100 100 1000 100000
   ```
4. **Snimak 1** (u admin prozoru, umesto 12345 stavi svoj PID):
   ```
   umdh -p:12345 -f:C:\umdh\scheduler_1.txt
   ```
5. **Isti test još jednom:**
   ```
   .\StressTest.exe 100 100 1000 100000
   ```
6. **Snimak 2:**
   ```
   umdh -p:12345 -f:C:\umdh\scheduler_2.txt
   ```
7. **Poređenje:**
   ```
   umdh C:\umdh\scheduler_1.txt C:\umdh\scheduler_2.txt -f:C:\umdh\UMDH_Scheduler.txt
   ```

Prvi snimak može da traje minut-dva dok se skidaju simboli. Posle toga ide brzo.

### 2.5 Snimanje – Worker

Isto, samo za jedan od Worker-a:
```
tasklist /fi "imagename eq Worker.exe"
```
Uzmi bilo koji PID, pa ponovi korake 3–7 iz 2.4 sa `worker_1.txt`, `worker_2.txt` i `UMDH_Worker.txt`.

### 2.6 Čitanje izveštaja

Otvori `UMDH_Scheduler.txt` u Notepad-u. Bitna je **poslednja linija**:

```
Total increase ==      0 requested +      0 overhead =      0
```

- **0** (ili negativan broj, tj. smanjenje): nema curenja. Ovo je cilj.
- **Pozitivan broj**: iznad su blokovi oblika
  ```
  +   480 (   480 -     0)      5 allocs	BackTrace...
  +     5 (     5 -     0)	BackTrace...	allocations
  	ntdll!RtlpAllocateHeapInternal+...
  	Scheduler!Scheduler::HandleClientMessage+...
  ```
  Gledaj stek: ako u njemu postoji funkcija iz **našeg** koda (`Scheduler!...`, `Worker!...`), to je pravo curenje i pošalji mi taj blok. Ako su u steku samo Windows biblioteke (`ws2_32!`, `mswsock!`, `ucrtbase!`) i iznos je mali (stotine bajtova), to su interni keševi sistema, a ne naš kod.

Ovaj izveštaj (oba fajla, `UMDH_Scheduler.txt` i `UMDH_Worker.txt`) ide u arhivu za predaju.

### 2.7 Isključivanje (posle merenja)

U admin prozoru:
```
gflags /i Scheduler.exe -ust
gflags /i Worker.exe -ust
```

Dok je `+ust` uključen, programi su malo sporiji. Zato se stress test za dokumentaciju meri **bez** njega.

---

## Šta mi poslati

- blok „Rezultat“ i `CSV` liniju za oba testa (bar po jedno pokretanje);
- ispis `s` iz Scheduler-a posle testa 1 i tokom testa 2;
- poslednju liniju oba UMDH izveštaja, a ako nije 0, i blokove iznad nje.
