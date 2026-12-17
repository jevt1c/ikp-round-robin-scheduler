# Uputstvo za prvo pokretanje u Visual Studiju

Ovo uputstvo vodi kroz prvo prevođenje i pokretanje celog sistema na tvom računaru. Radi se jednom, oko 20–30 minuta. Na kraju je spisak šta treba da vidiš. Ako nešto izgleda drugačije, zapiši ili kopiraj tekst i pošalji mi ga.

---

## 1. Preuzimanje koda

Kod je na grani **`main-ihbl9c`**, a ne na `main`. Otvori PowerShell ili Command Prompt u folderu projekta (`Desktop\ikp projekat`) i otkucaj:

```
git fetch origin
git switch main-ihbl9c
```

Proveri da je sve stiglo:

```
git log --oneline -4
```

Prva linija treba da počinje sa `Client, atomicno citanje brojaca...`. U folderu sada postoje i `Scheduler`, `Worker` i `Client`.

> Ako `git switch` javi da imaš lokalne izmene, prvo mi javi koje su (`git status`), da ništa ne izgubiš.

---

## 2. Otvaranje solution-a

1. Dupli klik na **`RoundRobinScheduler.sln`**.
2. U Solution Explorer-u (desno) treba da vidiš **6 projekata**: `Common`, `CommonTests`, `Scheduler`, `Worker`, `Client`, `StressTest`.
3. **Ako se pojavi prozor „Retarget Projects“** (ili „Review Solution Actions“): projekti su podešeni na alat iz VS 2019 (`v142`). Ako ga tvoj VS nema, ponudiće noviji. Klikni **OK** i prihvati najnoviju verziju alata i Windows SDK-a. To ništa ne kvari.
4. Gore u traci izaberi **`Debug`** i **`x64`**.

---

## 3. Prevođenje (build)

**Build → Rebuild Solution** (ili `Ctrl+Alt+F7`).

Na dnu, u prozoru **Output**, poslednja linija treba da bude:

```
========== Rebuild All: 6 succeeded, 0 failed, 0 skipped ==========
```

Pogledaj i **Error List** (View → Error List). Grešaka ne sme biti. Upozorenja (warnings) mi pošalji ako ih ima, jer kod je pisan tako da ih nema.

**Česte greške:**

| Poruka | Uzrok i rešenje |
|---|---|
| `MSB8020: The build tools for v142 cannot be found` | desni klik na Solution → **Retarget solution** → OK |
| `Windows SDK version ... was not found` | isto: **Retarget solution** |
| `cannot open include file 'Protocol.h'` | projekat nije u istom folderu kao `Common`; proveri da je struktura foldera kao na GitHub-u |
| `LNK2019 unresolved external ... NetInit` | `Common` nije preveden ili nije referenciran; uradi **Rebuild Solution** (ne samo Build) |

Prevedeni programi su u folderu **`x64\Debug\`** pored `.sln` fajla: `Scheduler.exe`, `Worker.exe`, `Client.exe`, `CommonTests.exe`.

---

## 4. Testovi biblioteke

1. Desni klik na **CommonTests** → **Set as Startup Project**.
2. **Debug → Start Without Debugging** (`Ctrl+F5`).
3. Treba da vidiš 8 linija sa `OK` i na kraju `Svi testovi su prosli.`

---

## 5. Pokretanje celog sistema

Svaki program treba da bude u svom prozoru. Najlakše je iz terminala:

1. Otvori PowerShell u folderu `x64\Debug` (u File Explorer-u uđi u folder, pa u adresnu traku otkucaj `powershell` i Enter).
2. Pokreni, redom:

```
start .\Scheduler.exe
start .\Worker.exe
start .\Worker.exe
start .\Worker.exe
start .\Client.exe
start .\Client.exe
```

Otvoriće se 6 prozora.

> **Windows Firewall** će pri prvom pokretanju Scheduler-a možda pitati da li da dozvoli pristup mreži. Klikni **Allow** (Private network). Za rad na istom računaru (127.0.0.1) radi čak i ako klikneš Cancel.

**Prozor Scheduler-a** treba da pokaže:
```
Scheduler radi. Port za klijente: 5000, port za Worker-e: 5001.
...
Worker 1 prijavljen.
Worker 2 prijavljen.
Worker 3 prijavljen.
Client 1 povezan.
Client 2 povezan.
```

**Prozor Worker-a**: `Worker prijavljen na Scheduler 127.0.0.1:5001, niti u pool-u: 4.`
**Prozor Client-a**: `Povezan na Scheduler 127.0.0.1:5000.` i znak `>`.

---

## 6. Šta proveriti (redom)

Označi svaku stavku kad je vidiš.

**☐ A – jedan zadatak.** U prvom Client-u otkucaj `SUM 1 1000` i Enter. Očekivano:
```
Scheduler potvrdio prijem, id zadatka: 1. Ceka se rezultat...
Rezultat zadatka 1: 500500  (... ms)
```
U Scheduler-u: `Zadatak 1 od klijenta 1`, `Zadatak 1 -> Worker 1 (aktivnih: 1)`, `Worker 1 vratio rezultat...`, `Rezultat zadatka 1 = 500500 poslat klijentu 1`.

**☐ B – Round Robin.** Pošalji još nekoliko kratkih zadataka (`SUM 1..100`, `SUM 5 10`…) iz oba Client-a. U Scheduler-u zadaci idu redom: Worker 2, Worker 3, Worker 1, Worker 2…

**☐ C – drugi oblik unosa.** `sum -3..-1` treba da da `-6`, a `bla` treba da ispiše `Neispravan unos`.

**☐ D – Client čeka odgovor.** Pošalji dugačak zadatak: `SUM 1 3000000000` (u Debug-u traje desetak sekundi). Dok čeka, pokušaj da kucaš u tom Client-u: ništa se ne šalje dok ne stigne rezultat. Rezultat treba da bude `4500000001500000000`.

**☐ E – stanje.** Dok dugačak zadatak traje, otkucaj `s` i Enter u Scheduler-u. Vidiš za svakog Worker-a broj aktivnih i završenih zadataka. U Worker-u koji radi pritisni `s` (bez Enter-a): `Aktivnih: 1 (u radu: 1, u redu: 0)`.

**☐ F – zadatak pre Worker-a.** Zatvori sve prozore. Pokreni samo `Scheduler.exe` i `Client.exe`, i pošalji `SUM 1 1000`. Client dobije potvrdu prijema i čeka. Scheduler ispisuje `Nema slobodnog Worker-a, zadatak 1 ceka.` Sada pokreni `Worker.exe`: rezultat odmah stiže.

**☐ G – uredno gašenje.** U Scheduler-u otkucaj `q` i Enter. Scheduler ispiše `Scheduler ugasen.`. Worker-i ispišu `Scheduler je zatvorio vezu.` i `Worker ugasen.`, a Client, kad mu pošalješ sledeći zadatak, javi `Scheduler je prekinuo vezu.` (ili `Zadatak nije zavrsen.`, zavisno od toga da li je Windows već zatvorio vezu) i ugasi se.

**☐ H – gašenje Worker-a usred posla.** Pokreni sve ponovo, pošalji `SUM 1 3000000000` i odmah pritisni `q` u Worker-u koji ga je dobio. Worker se gasi za manje od sekunde. Scheduler ispisuje `Worker N uklonjen; imao je 1 nezavrsenih zadataka.` Taj Client ostaje da čeka: to je slučaj van specifikacije koji treba pitati asistenta (Objašnjenje, 6.9).

---

## 7. Provera curenja memorije (Debug)

Programi u Debug verziji na kraju sami prijave neoslobođenu memoriju, ali **samo kada su pokrenuti iz Visual Studija sa debugger-om**:

1. Desni klik na **Scheduler** → **Set as Startup Project**.
2. **Debug → Start Debugging** (`F5`).
3. Iz terminala (`x64\Debug`) pokreni jedan `Worker.exe` i jedan `Client.exe`, i pošalji par zadataka.
4. U prozoru Scheduler-a otkucaj `q` i Enter.
5. U Visual Studiju, u prozoru **Output** (izaberi „Show output from: Debug“), **ne sme** da piše `Detected memory leaks!`.

Isto možeš da uradiš i za Worker (Set as Startup Project → `F5` → `q`). Ovo je brza provera. Prava provera za ocenu je UMDH, za koji ćemo napraviti posebno uputstvo.

---

## 8. Release

Na kraju promeni gore `Debug` u **`Release`** i ponovi **Rebuild Solution**. Programi su u `x64\Release\`. Release se koristi za merenja i stress test, jer je Debug višestruko sporiji: `SUM 1 3000000000` u Release-u traje oko sekundu.

---

## Šta mi poslati

- da li je build prošao (i tekst grešaka ili upozorenja, ako ih ima);
- koje stavke od A do H su prošle, a za one koje nisu, tekst iz prozora (označi ga mišem i `Ctrl+C`; u starijoj konzoli: desni klik na naslov prozora → Edit → Select All, pa Enter).
