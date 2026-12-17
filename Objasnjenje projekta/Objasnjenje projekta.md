# Objašnjenje projekta – Round Robin Task Scheduler (3b)

Ovaj fajl prati projekat modul po modul. Za svaki modul postoji objašnjenje, pitanja koja asistent može da postavi na odbrani i vežba koju radiš sam u kodu. Kako budemo pisali nove delove projekta, ovde se dodaju nova poglavlja.

**Sadržaj**
1. RingBuffer – proširivi kružni bafer
2. BlockingQueue – red za proizvođača i potrošača
3. HashMap
4. ThreadPool
5. Net i Protocol – mreža i aplikativni protokol
6. Scheduler
7. Worker
8. Client
9. Kako je sistem proveren
10. StressTest – alat za opterećenje
11. VS Profiler i Performance Monitor – šta merimo i zašto
12. PerfView i WinDbg – šta merimo i zašto

---

## 1. RingBuffer – proširivi kružni bafer

Fajlovi: `Common/RingBuffer.h`, `Common/RingBuffer.cpp`

### Ideja

Ovo je isti kružni bafer kao na vežbama 1: niz fiksne veličine u kome indeksi `head` i `tail` idu ukrug.

- `head_`: odakle se čita sledeći element
- `tail_`: gde ide sledeći upis
- `count_`: koliko elemenata ima u redu

Polje `count_` postoji zato što je `head == tail` i kada je bafer prazan i kada je pun. Brojač razlikuje ta dva slučaja.

### Zašto `void*` i `elemSize`

Isti bafer treba za zadatke (`Task`), za rezultate i za brojeve u testovima. Zato bafer ne zna tip elementa, već samo njegovu veličinu u bajtovima, i kopira ga sa `memcpy`. To je isti princip kao `malloc`, koji vraća `void*`.

Adresa i-tog elementa:

```cpp
data_ + tail_ * elemSize_
```

`data_` je `char*`, pa je jedan korak tačno jedan bajt. To je pravilo sa vežbi 1: tip pokazivača određuje koliki je korak.

### Push i Pop

```cpp
if (count_ == capacity_ && !Grow()) return false;   // pun → proširi
memcpy(data_ + tail_ * elemSize_, elem, elemSize_);
tail_ = (tail_ + 1) % capacity_;                     // ukrug
count_++;
```

`Pop` radi obrnuto: čita sa `head_`, pomera `head_` ukrug i smanjuje `count_`. Obe operacije su O(1).

### Grow – najvažniji deo za odbranu

Kada je bafer pun, pravi se dvostruko veći niz. Elementi se **ne smeju** samo prepisati redom iz memorije. Primer sa kapacitetom 4, posle nekoliko upisa i čitanja:

```
indeks:   0   1   2   3
         [c] [d] [a] [b]      head = 2, red je: a, b, c, d
```

Kada bi se niz kopirao kakav jeste (to bi uradio i `realloc`), dobio bi se `[c d a b _ _ _ _]` i redosled bi se pokvario. Zato `Grow` kopira u dva dela:

1. od `head` do kraja niza: `a b`
2. od početka niza do `tail`: `c d`

Novi niz je `[a b c d _ _ _ _]`, sa `head = 0` i `tail = 4`. To proverava test `TestRingBufferWrapAndGrow`.

Prosečna cena dodavanja je i dalje O(1) (amortizovano). Kapacitet se udvostručuje, pa se kopiranje dešava sve ređe: posle 4, 8, 16… elemenata.

### Zašto proširivi bafer

U Scheduler-u nit TK prima zadatke od klijenata. Ako je bafer fiksne veličine i napuni se, TK bi morao da čeka. Dok čeka, ne bi primao ni poruke drugih klijenata. Proširivi bafer to sprečava, isto kao u primeru dizajna sa časa.

**Mana:** memorija raste koliko god je potrebno i nikad se ne smanjuje. To je dobra tema za poglavlje „Potencijalna unapređenja“ u dokumentaciji.

### Sitnica: `= delete` za kopiranje

Da je kopija objekta dozvoljena, oba objekta bi imala isti `data_`. Kada svaki pozove `Destroy`, memorija bi se oslobodila dva puta (dupli `free`, vežbe 1). Zato je kopiranje zabranjeno, pa kompajler javi grešku ako neko pokuša.

---

## 2. BlockingQueue – red za proizvođača i potrošača

Fajlovi: `Common/BlockingQueue.h`, `Common/BlockingQueue.cpp`

### Problem

RingBuffer nije thread-safe. Ako dve niti istovremeno pozovu `Push`, obe pročitaju isti `tail_` i upišu na isto mesto, pa se jedan element izgubi. To je isto štetno preplitanje kao `counter++` sa vežbi 2.

### Rešenje: tri alata sa vežbi 2

| Alat | Uloga |
|---|---|
| `CRITICAL_SECTION cs_` | štiti `head`, `tail` i `count`: samo jedna nit radi sa baferom |
| semafor `semItems_` | broji koliko elemenata ima u redu; potrošač čeka na njemu bez aktivnog čekanja |
| event `stopEvent_` | za gašenje: budi sve niti koje čekaju |

Poređenje sa vežbama 2: tamo su postojala **dva** semafora, `semPodaci` i `semMesta`. Ovde je potreban samo jedan, jer se bafer proširuje i nikad nije „pun“. Proizvođač zato nikad ne čeka na slobodno mesto.

### Push

```cpp
EnterCriticalSection(&cs_);
bool ok = buffer_.Push(elem);
LeaveCriticalSection(&cs_);
if (ok) ReleaseSemaphore(semItems_, 1, NULL);   // "ima posla"
```

- Semafor se povećava **posle** upisa. Kada bi se povećao pre upisa, potrošač bi mogao da se probudi i nađe prazan red.
- `ReleaseSemaphore` je **van** kritične sekcije, jer se u njoj drži samo ono što mora. Pravilo sa vežbi 2: semafori broje, kritična sekcija štiti.

### Pop

```cpp
HANDLE handles[2] = { stopEvent_, semItems_ };
DWORD r = WaitForMultipleObjects(2, handles, FALSE, timeoutMs);
if (r != WAIT_OBJECT_0 + 1) return false;   // stop, timeout ili greška
```

- `FALSE` znači da se čeka **bilo koji** od dva objekta.
- Ako je stigao element, vraća se `WAIT_OBJECT_0 + 1`, a semafor je već smanjen za 1, odnosno nit je „uzela propusnicu“. Tek onda ulazi u kritičnu sekciju i skida element.
- Ako je postavljen stop, vraća se `WAIT_OBJECT_0` (indeks 0) i nit izlazi. Kada su oba signalizirana, Windows vraća najmanji indeks. Zato je stop na mestu 0: gašenje ima prednost.

### Stop

Event je napravljen kao **manual-reset**: kada se postavi, ostaje postavljen zauvek. Zato budi **sve** niti koje čekaju, kao i one koje će tek pozvati `Pop`.

Poređenje sa vežbama 2: tamo se gasilo zastavicom i sa `ReleaseSemaphore(sem, BROJ_NITI)`, pa je moralo da se zna koliko niti čeka. Sa eventom to nije potrebno.

### Pravilo protiv dead-lock-a

Nit u `Pop` **čeka semafor pre** ulaska u kritičnu sekciju, nikad dok je drži. Da je obrnuto, potrošač bi držao `cs_` i čekao element, a proizvođač ne bi mogao da uđe i doda ga. To je klasičan dead-lock sa vežbi 2.

### Destroy

Poziva se tek kada nijedna nit više ne koristi red. Zato se pri gašenju redosled uvek poštuje: `Stop`, pa sačekati niti, pa `Destroy`.

---

## Pitanja za odbranu (moduli 1 i 2)

1. Zašto postoji `count_` kada imamo `head` i `tail`?
2. Nacrtaj bafer kapaciteta 4 posle: push 1, 2, 3, pop, pop, push 4, 5, 6. Šta radi `Grow`?
3. Zašto `Grow` ne koristi `realloc`?
4. Zašto BlockingQueue ima samo jedan semafor, a primer sa vežbi dva?
5. Zašto se `ReleaseSemaphore` poziva posle upisa, a ne pre?
6. Šta bi se desilo kada bi nit čekala semafor dok drži kritičnu sekciju?
7. Kako se gasi nit koja je blokirana u `Pop`?

## Vežba (oko 10 minuta)

1. U `Common/BlockingQueue.cpp`, u funkciji `Push`, zakomentariši `EnterCriticalSection` i `LeaveCriticalSection`.
2. Pokreni `CommonTests` nekoliko puta (desni klik na `CommonTests` → **Set as Startup Project**, pa **Ctrl+F5**) i pogledaj test „2 proizvođača, 1 potrošač“. Zbir više neće biti 100.010.000, a program može i da padne, jer dve niti istovremeno proširuju bafer.
3. Vrati obe linije i proveri da testovi opet prolaze.

Tako ćeš na sopstvenom kodu videti zašto kritična sekcija postoji, što je najbolji odgovor na odbrani.

---

## 3. HashMap

Fajlovi: `Common/HashMap.h`, `Common/HashMap.cpp`

### Čemu služi

Scheduler stalno traži nešto po id-u:

- stigao je `RESULT` za zadatak 7 → treba naći zadatak 7 (koji klijent ga je poslao);
- treba poslati rezultat klijentu 3 → treba naći klijenta 3 (njegov soket).

U listi je to O(n), jer se prolazi od glave. HashMap to radi prosečno za **O(1)**. To je isti razlog kao u primeru dizajna sa časa („lista nije optimalna, jer imamo najviše pretrage po indeksu“).

Ključ je `uint32_t` (id), a vrednost je `void*`: pokazivač na strukturu koju čuva Scheduler (`TaskInfo`, `ClientInfo`). Mapa ne zna šta je u toj strukturi.

### Kako izgleda u memoriji

```
buckets_ (niz pokazivača na glave lista)
  [0] → NULL
  [1] → (17) → (25) → NULL      ← kolizija: dva ključa, isti indeks
  [2] → NULL
  [3] → (4)  → NULL
  ...
```

Svaki element niza (`bucket`) je glava jednostruke liste. Čvor liste je:

```cpp
struct Node { uint32_t key; void* value; Node* next; };
```

Kada dva ključa dobiju isti indeks (**kolizija**), oba se nađu u istoj listi. To je **ulančavanje**, isto kao na slajdu „Hash mapa“ sa vežbi 1.

### Hash funkcija – `IndexOf`

```cpp
uint32_t h = key * 2654435761u;   // Knuth: množenje meša bitove
h ^= h >> 16;                     // viši bitovi utiču i na niže
return h % bucketCount;           // indeks u tabeli
```

- Samo `key % bucketCount` radi dobro za uzastopne id-eve (1, 2, 3…), ali loše ako su ključevi „pravilni“. Na primer, svi deljivi sa 8 u tabeli od 16 mesta pali bi na samo 2 indeksa.
- Množenje velikim neparnim brojem meša bitove ključa. Niži bitovi proizvoda ipak zavise samo od nižih bitova ključa, pa ih `h ^= h >> 16` meša sa višim. Posle toga ostatak deljenja daje ravnomerno raspoređene indekse.

### Put – dodavanje

1. Izračuna se indeks i prođe kroz listu na tom indeksu. Ako ključ već postoji, samo se zameni vrednost.
2. Ako ključ ne postoji, proveri se popunjenost: kada bi posle dodavanja bilo više od 75% elemenata u odnosu na broj indeksa, prvo se radi **rehash**.
3. Novi čvor ide **na početak** liste (O(1), ne mora da se ide do kraja).

Uslov za 75% je napisan bez decimalnih brojeva:

```cpp
if ((count_ + 1) * 4 > bucketCount_ * 3)   // isto što i (count+1)/bucketCount > 0.75
```

### Get – traženje

Izračuna se indeks i prođe kroz (kratku) listu na tom indeksu. Ako ključ ne postoji, vraća se `NULL`. Zato vrednost `NULL` nije dozvoljena u `Put`: ne bi se razlikovalo „nema ključa“ od „vrednost je NULL“.

### Remove – brisanje

Isto kao brisanje iz liste na vežbama 1: pamti se prethodni čvor (`prev`), pa:

- ako je čvor glava liste: `buckets_[idx] = n->next`;
- inače: `prev->next = n->next`;
- zatim `free(n)`.

`Remove` vraća vrednost, da bi pozivalac oslobodio svoju strukturu. Mapa oslobađa samo svoje čvorove, a ne vrednosti, jer one pripadaju Scheduler-u.

### Rehash

Kada se tabela napuni preko 75%, liste postaju duge i traženje se usporava. Zato:

1. napravi se nova tabela, dvostruko veća (`calloc`, pa su sve liste prazne);
2. svaki postojeći čvor se **preveže** u novu tabelu, na novi indeks (`h % novaVeličina` je drugačiji nego ranije);
3. stara tabela se oslobodi.

Čvorovi se ne prave ponovo (nema `malloc` po čvoru), već se samo menjaju pokazivači `next`. To je isto što na slajdu sa vežbi piše: „pravi se veća i elementi se premeste“.

### ForEach – prolazak kroz sve elemente

```cpp
typedef void (*Visitor)(uint32_t key, void* value, void* context);
void ForEach(Visitor visitor, void* context) const;
```

Prima **pokazivač na funkciju** koja se poziva za svaki element, i `context`, pokazivač na bilo šta što toj funkciji treba (npr. brojač). Isti princip koristi `qsort` (funkcija za poređenje) i `CreateThread` (funkcija niti i jedan parametar).

Scheduler će ga koristiti kada se Worker isključi: prođe kroz sve zadatke i one koji su bili kod tog Worker-a vrati u red. I pri gašenju: prođe kroz sve i oslobodi strukture.

**Pravilo:** funkcija koju ForEach poziva ne sme da menja mapu. Kada bi obrisala trenutni čvor, ForEach bi zatim čitao `n->next` iz oslobođene memorije (use-after-free).

### Složenost

| Operacija | Prosečno | Najgore |
|---|---|---|
| Put, Get, Remove | O(1) | O(n), kada svi ključevi padnu na isti indeks |
| Rehash | O(n), ali retko (amortizovano O(1) po Put-u) | |

### Nije thread-safe

Mapa nema svoju bravu. Štiti je onaj ko je koristi. U Scheduler-u:

- mapu zadataka koriste sve četiri niti i svi i čitaju i menjaju, pa je štiti **kritična sekcija**;
- mapu klijenata menja samo TK (prijava, odjava), a TR samo čita, pa je štiti **SRW lock**: više čitalaca istovremeno, a pisac sam (vežbe 2, „Čitaoci i pisci“).

### Pitanja za odbranu

1. Šta je kolizija i kako je rešavamo?
2. Zašto je traženje prosečno O(1), a kada postaje O(n)?
3. Zašto se radi rehash i zašto baš na 75%?
4. Zašto se novi čvor dodaje na početak liste?
5. Zašto `NULL` nije dozvoljen kao vrednost?
6. Ko oslobađa vrednosti koje su u mapi?
7. Zašto Scheduler za klijente koristi SRW lock, a za zadatke kritičnu sekciju?
8. Zašto za Worker-e nije izabrana HashMap, već niz?

### Vežba (oko 15 minuta) – koliko vredi rehash

1. U `Common/HashMap.cpp`, u funkciji `Put`, zakomentariši ceo `if` blok sa `Rehash()`.
2. U `CommonTests/CommonTests.cpp`, u `TestHashMap`, izmeri vreme oko petlje sa `Put` i oko petlje sa `Get`:
   ```cpp
   ULONGLONG t0 = GetTickCount64();
   /* ... petlja ... */
   printf("    Put: %llu ms\n", GetTickCount64() - t0);
   ```
3. Pokreni testove. Tabela ostaje na 8 indeksa, pa je svaka lista dugačka oko 12.500 čvorova i 100.000 dodavanja traje sekundama (O(n) po operaciji). Test za `BucketCount` će javiti grešku, i to je u redu.
4. Vrati `Rehash` i uporedi vremena. Trebalo bi da budu nekoliko milisekundi.

To je isti eksperiment kao lista bez `tail` pokazivača na vežbama 1: jedna mala stvar promeni vreme sa sekundi na milisekunde.

---

## 4. ThreadPool

Fajlovi: `Common/ThreadPool.h`, `Common/ThreadPool.cpp`

### Zašto thread pool

Worker treba da radi **više zadataka istovremeno**. Specifikacija to navodi kao varijantu za dodatne poene: tada Scheduler broji **aktivne** zadatke po Worker-u.

Nit za svaki zadatak bila bi skupa: svaka nit je kernel objekat i dobija svoj stack od 1 MB, a 1000 zadataka značilo bi 1000 niti i stalno prebacivanje konteksta (context switch, vežbe 2). Zato se na početku napravi **N niti** (podrazumevano 4) koje stalno uzimaju poslove iz reda. Kada su sve zauzete, poslovi čekaju u redu.

### Delovi

```cpp
BlockingQueue  queue_;      // red poslova (modul 2)
HANDLE*        threads_;    // handle-ovi N niti
JobHandler     handler_;    // funkcija koja obrađuje jedan posao
void*          context_;    // šta handler-u treba (npr. soket Worker-a)
volatile LONG  busyThreads_;// koliko niti trenutno radi
```

`JobHandler` je pokazivač na funkciju, kao kod `ForEach` u HashMap-i:

```cpp
typedef void (*JobHandler)(void* job, void* context);
```

Pool ne zna šta je posao. U Worker-u će posao biti `Task`, a handler će računati `SUM` i slati `RESULT`.

### Init

1. Proveri argumente. Najviše je 64 niti, jer je to granica za `WaitForMultipleObjects` (`MAXIMUM_WAIT_OBJECTS`), koji se koristi pri gašenju.
2. Napravi red poslova.
3. Zauzme niz za handle-ove (`calloc`).
4. Napravi N niti sa `CreateThread(NULL, 0, ThreadMain, this, 0, NULL)`.

Nit dobija **jedan parametar**, `this`: pokazivač na sam pool. Preko njega nit vidi red, handler i context. To je pravilo sa vežbi 2: „jedan parametar, ali on može biti struktura“. Ovde je ta struktura ceo objekat.

Ako `CreateThread` ne uspe na pola puta, pool ugasi niti koje su već napravljene i oslobodi sve. Ništa ne ostaje da curi.

### ThreadMain – šta radi svaka nit

```cpp
void* job = malloc(pool->jobSize_);          // jednom po niti, ne po poslu
while (pool->queue_.Pop(job, INFINITE))      // čeka posao (ne troši procesor)
{
    InterlockedIncrement(&pool->busyThreads_);
    pool->handler_(job, pool->context_);     // obradi
    InterlockedDecrement(&pool->busyThreads_);
}
free(job);
return 0;                                    // nit izlazi sama
```

- `ThreadMain` je `static`. `CreateThread` traži običnu funkciju, a obična metoda klase ima skriveni parametar `this`. Zato se `this` prosleđuje ručno, kao parametar niti.
- Bafer za posao se zauzme **jednom po niti**, a ne za svaki posao. To je ideja buffer pool-a sa vežbi 1: manje `malloc`/`free`, nema fragmentacije.
- `busyThreads_` se menja sa `InterlockedIncrement/Decrement`, atomskim operacijama (vežbe 2), jer ga menja više niti istovremeno.

### Submit

Samo stavi kopiju posla u red (`queue_.Push`). Jedna od niti koje čekaju se budi i uzima ga.

### Shutdown – uredno gašenje

```cpp
queue_.Stop();                                              // 1. sve niti izlaze iz Pop
WaitForMultipleObjects(threadCount_, threads_, TRUE, INFINITE); // 2. sačekaj SVE (TRUE)
for (...) CloseHandle(threads_[i]);                         // 3. zatvori handle-ove
free(threads_);                                             // 4. oslobodi niz
queue_.Destroy();                                           // 5. tek sada uništi red
```

Ovo je tačno redosled sa slajda „Uredno gašenje“ sa vežbi 2: zastavica (ovde event), buđenje niti, čekanje, `CloseHandle`, oslobađanje. Nema `TerminateThread`, jer bi nit mogla biti prekinuta usred kritične sekcije ili usred slanja.

Poslovi koji su ostali u redu se **odbacuju**. Za Worker-a je to u redu: gasi se samo kada se gasi i Scheduler.

### Dva različita brojača – ne mešati

| Brojač | Gde | Šta meri |
|---|---|---|
| `busyThreads_` | u Worker-u (pool) | koliko niti trenutno računa |
| broj aktivnih zadataka | u Scheduler-u, za svakog Worker-a | koliko je zadataka poslato tom Worker-u, a rezultat još nije stigao (u radu + u redu kod Worker-a) |

Round Robin izbor koristi **drugi** brojač, onaj u Scheduler-u.

### Pitanja za odbranu

1. Zašto thread pool, a ne nova nit za svaki zadatak?
2. Šta se dešava kada su sve niti zauzete, a stigne novi posao?
3. Kako nit iz pool-a dobija pristup redu i handler-u, kada `CreateThread` prima samo jedan parametar?
4. Zašto je `ThreadMain` `static`?
5. Zašto se `busyThreads_` menja sa `Interlocked`, a ne sa `++`?
6. Kako se gase niti iz pool-a? Zašto ne `TerminateThread`?
7. Zašto je najviše 64 niti?
8. Koja je razlika između `busyThreads_` i broja aktivnih zadataka u Scheduler-u?

### Vežba (oko 15 minuta) – koliko vredi više niti

1. U `CommonTests/CommonTests.cpp`, u funkciji `AddJob`, dodaj na početak malo pravog računanja, da posao traje:
   ```cpp
   volatile long long s = 0;
   for (int k = 0; k < 1000000; k++) s += k;
   ```
2. U `TestThreadPool` izmeri vreme od prvog `Submit` do `Shutdown` sa `GetTickCount64()` i ispiši ga. Smanji broj poslova sa 10.000 na 1000 da test ne traje dugo: u petlji sa `Submit`, u uslovu `while (c.done < ...)`, a očekivani zbir promeni sa `50005000LL` na `500500LL`.
3. Pokreni sa `pool.Init(1, ...)`, pa sa `pool.Init(4, ...)`. Sa 4 niti vreme bi trebalo da bude oko 3–4 puta kraće (ako procesor ima bar 4 jezgra).
4. Vrati test u prvobitno stanje.

Ovo je ujedno ideja jednog od stress testova koje ćemo raditi na kraju: Worker sa 1 nit naspram Worker-a sa 4 niti.

---

## 5. Net i Protocol – mreža i aplikativni protokol

Fajlovi: `Common/Net.h`, `Common/Net.cpp`, `Common/Protocol.h`, `Common/Protocol.cpp`

Dva modula, dva nivoa:

- **Net**: rad sa soketima (WinSock2), bez znanja o tome šta se šalje.
- **Protocol**: naš aplikativni protokol, odnosno koje poruke postoje i kako izgledaju u bajtovima. Koristi Net.

### 5.1 Net

| Funkcija | Šta radi | Sa vežbi 3 |
|---|---|---|
| `NetInit` / `NetCleanup` | `WSAStartup(2.2)` na početku programa, `WSACleanup` na kraju | slajd „Soketi“ |
| `NetCreateListenSocket(port)` | `socket` → `bind` na `INADDR_ANY:port` → `listen(SOMAXCONN)` | „TCP u kodu“, „bind“ |
| `NetGetLocalPort` | koji port je soket dobio (`getsockname`) | |
| `NetConnect(ip, port)` | `socket` → `connect` | „TCP u kodu“ |
| `NetSendAll` | šalje tačno `len` bajtova | |
| `NetRecvAll` | prima tačno `len` bajtova | „TCP je tok bajtova“ |
| `NetClose` | `shutdown(SD_SEND)`, pa `closesocket` | „Zatvaranje veze“ |

**Server mora `bind`, klijent ne.** Scheduler sluša na poznatim portovima (5000 za klijente, 5001 za Worker-e), pa radi `bind`. Client i Worker samo pozovu `connect`, a operativni sistem im sam dodeli slobodan port (implicitni bind).

**`htons(port)`**: port na mreži ide u Big Endian redosledu (vežbe 1, „Redosled bajtova“).

**`INADDR_ANY`**: Scheduler prima veze na svim mrežnim karticama računara.

**`inet_pton`** pretvara tekst `"127.0.0.1"` u 4 bajta adrese. To je novija i bezbednija zamena za `inet_addr`.

**Port 0** u `NetCreateListenSocket` znači „neka sistem izabere slobodan port“. Koristi se samo u testu, da se ne bi sudario sa nekim programom koji već drži port.

**Ako nešto ne uspe na pola puta** (npr. `bind` jer je port zauzet), soket se zatvori pre povratka. Ništa ne curi.

#### Zašto `NetSendAll` i `NetRecvAll` imaju petlju

TCP je **tok bajtova**, a ne niz poruka (vežbe 3):

- `send` može da pošalje **manje** nego što je traženo. Vraća koliko je poslao, pa se ostatak šalje u sledećem krugu.
- `recv` vraća onoliko koliko je trenutno stiglo. Poruka od 26 bajtova može stići kao 10 + 16 bajtova, a dve poruke mogu stići u jednom `recv`.

Zato obe funkcije ponavljaju poziv dok ne prenesu tačno onoliko bajtova koliko je traženo. `NetRecvAll` je ista funkcija kao `recvAll` sa slajda.

Šta vraća `recv`:

- `> 0`: broj primljenih bajtova
- `0`: druga strana je zatvorila vezu (uredno)
- `SOCKET_ERROR`: greška (npr. veza je prekinuta)

`send` ne čeka da podaci stignu do druge strane. On ih samo kopira u bafer operativnog sistema i blokira samo kada je taj bafer pun.

#### NetClose

`shutdown(s, SD_SEND)` javlja drugoj strani „više ne šaljem“, pa njen `recv` vrati 0. Tek zatim `closesocket` oslobađa soket. `shutdown` sam ne oslobađa soket, pa bez `closesocket` handle curi.

### 5.2 Protocol – naš aplikativni protokol

Protokol ima tri dela (vežbe 3, slajd „Protokol“):

| Deo | Kod nas |
|---|---|
| **Sintaksa**: format poruke | `[tip 1 B][dužina 4 B][sadržaj]`, strukture `Wire...` |
| **Semantika**: šta znači | `MSG_TASK` je zadatak, `MSG_ACK` je potvrda prijema, `OP_SUM` je sabiranje… |
| **Vremenske kontrole**: redosled | posle svake poruke `TASK` i `RESULT` dolazi `ACK`; Client ne šalje novi zadatak pre `RESULT` |

#### Tipovi poruka

| Tip | Vrednost | Smer | Sadržaj |
|---|---|---|---|
| `MSG_REGISTER` | 1 | Worker → Scheduler | nema |
| `MSG_TASK` | 2 | Client → Scheduler, Scheduler → Worker | `taskId`, `operation`, `start`, `end` (21 B) |
| `MSG_RESULT` | 3 | Worker → Scheduler, Scheduler → Client | `taskId`, `value` (12 B) |
| `MSG_ACK` | 4 | svi smerovi | `ackedType`, `taskId` (5 B) |
| `MSG_SHUTDOWN` | 5 | Scheduler → Worker, Client | nema |

#### Zašto zaglavlje sa dužinom

Pošto je TCP tok bajtova, primalac mora nekako da zna gde se poruka završava. Rešenje sa vežbi 3 je „prvo dužina“. Kod nas zaglavlje ima i tip, pa primalac:

1. pročita tačno 5 bajtova zaglavlja;
2. iz zaglavlja zna tip i koliko bajtova sadržaja sledi;
3. pročita tačno toliko.

`ProtoReceive` uz to proverava da je tip poznat i da je dužina tačno ona koju taj tip mora da ima (`ExpectedLength`). Ako nije, vraća -1 i veza se smatra neispravnom.

**Ovo nije „provera ispravnosti poruke“ iz teme 3a.** Tamo se misli na algoritam nad sadržajem (kontrolna suma, CRC…), a to 3b ne traži. Naša provera samo štiti da se ne pročita pogrešan broj bajtova iz toka. Bez nje bi jedna loša poruka pokvarila čitanje svih sledećih. Ako asistent pita, ovo je odgovor.

#### Dve vrste struktura

**Strukture za program** (`Task`, `Result`, `Ack`) su obične C++ strukture. Kompajler im dodaje dopunu radi poravnanja (vežbe 1, „Poravnanje“):

```
Task:  taskId 4 B | operation 1 B | dopuna 3 B | start 8 B | end 8 B   = 24 B
```

**Strukture za mrežu** (`WireTask`, `WireResult`, `WireAck`, `WireHeader`) su napisane unutar `#pragma pack(push, 1)`: nema dopune i bajtovi idu tačno jedan za drugim:

```
WireTask: taskId 4 B | operation 1 B | start 8 B | end 8 B             = 21 B
```

Zašto ne slati `Task` direktno:

1. **Dopuna**: dopuna zavisi od kompajlera i platforme (x86 ili x64), pa bi druga strana mogla očekivati drugačiji raspored.
2. **Redosled bajtova**: Intel procesor čuva brojeve u Little Endian redosledu, a mrežni redosled je Big Endian. Zato se svaki broj pre slanja okrene (`htonl`, `HostToNet64`), a posle prijema vrati (`ntohl`, `NetToHost64`).

Ovo je „Za slanje preko mreže: pack(1) ili serijalizacija“ sa slajda „Poravnanje“ (vežbe 1). Mi radimo oboje.

Veličine su proverene već pri kompajliranju, u testu:

```cpp
static_assert(sizeof(WireTask) == 21, "WireTask mora imati 21 B");
```

Ako neko slučajno izbriše `#pragma pack`, projekat se neće ni kompajlirati.

#### 64-bitni brojevi – `HostToNet64`

Za 16 i 32 bita postoje `htons` i `htonl`. Za 64 bita napravili smo svoju funkciju: broj se podeli na dve 32-bitne polovine, svaka se okrene sa `htonl`, a polovine zamene mesta:

```
0x0102030405060708  →  0x0807060504030201
```

Negativni brojevi (`int64_t`) se pre okretanja pretvore u `uint64_t`. Bitovi ostaju isti (dvojični komplement), pa se posle prijema vrate u isti negativan broj. Test to proverava sa `start = -5` i `value = -1234567890123`.

#### Union u `Message`

```cpp
struct Message {
    uint8_t type;
    union { Task task; Result result; Ack ack; };
};
```

Primljena poruka je jedan od tri tipa, nikad dva odjednom. Unija (vežbe 1, „Izvedeni tipovi“) stavlja sva tri člana na istu adresu, pa `Message` zauzima koliko i najveći član (`Task`), a ne zbir sva tri. Polje `type` govori koji član važi.

#### Slanje: jedna poruka = jedan kontinualan bafer

```cpp
#pragma pack(push, 1)
struct { WireHeader h; WireTask t; } msg;   // 5 + 21 = 26 B, jedno do drugog
#pragma pack(pop)
/* popuni polja, okreni brojeve */
NetSendAll(s, (const char*)&msg, sizeof(msg));
```

Zaglavlje i sadržaj su u jednoj strukturi, pa idu jednim `NetSendAll`. To znači manje poziva i, najčešće, jedan TCP paket.

**Važno za sinhronizaciju:** iako je to jedan poziv, `NetSendAll` u petlji može da pozove `send` više puta. Kada bi dve niti istovremeno slale na isti soket, bajtovi njihovih poruka mogli bi se izmešati u toku. Zato svaki soket na koji šalje više niti ima **svoju kritičnu sekciju**, i nit je drži tokom celog `ProtoSend...` poziva. To je ono iz primera dizajna: „paziti na sinhronizaciju pristupa socketima“.

#### Primer: tačni bajtovi jedne poruke

Client šalje `TASK(SUM, 1, 1000)`:

```
02                         tip = MSG_TASK
00 00 00 15                dužina = 21
00 00 00 00                taskId = 0 (dodeliće ga Scheduler)
01                         operation = OP_SUM
00 00 00 00 00 00 00 01    start = 1
00 00 00 00 00 00 03 E8    end = 1000
```

Ukupno 26 bajtova. Brojevi se čitaju „normalno“, sleva nadesno, jer su u Big Endian redosledu.

#### ProtoReceive – vraća 1, 0 ili -1

| Vraća | Značenje | Šta pozivalac radi |
|---|---|---|
| `1` | primljena je cela poruka, `out` je popunjen | obradi poruku po `out->type` |
| `0` | druga strana je zatvorila vezu | zatvori soket, ukloni klijenta ili Worker-a |
| `-1` | greška ili neispravno zaglavlje | isto kao 0 |

### Pitanja za odbranu

1. Zašto Scheduler mora da pozove `bind`, a Client i Worker ne?
2. Šta znači kada `recv` vrati 0?
3. Zašto `NetSendAll` i `NetRecvAll` imaju petlju? Client dva puta pošalje po 10 bajtova; koliko puta će `recv` na serveru vratiti podatke?
4. Zašto svaka poruka ima zaglavlje sa dužinom?
5. Da li je provera dužine u `ProtoReceive` isto što i provera ispravnosti poruke iz 3a?
6. Zašto postoje dve vrste struktura (`Task` i `WireTask`)? Kolika je svaka i zašto?
7. Šta radi `#pragma pack(1)`?
8. Zašto se koristi `htonl` kada su i Client i Scheduler na Intel procesoru?
9. Kako se šalje 64-bitni broj? Šta se dešava sa negativnim brojem?
10. Zašto je u `Message` unija, a ne struktura? Kolika je `sizeof(Message)`? *(Odgovor: 32 B: 1 B tip, 7 B dopuna da bi unija počela na adresi deljivoj sa 8, i 24 B najveći član `Task`.)*
11. Zašto svaki soket na koji šalje više niti ima svoju kritičnu sekciju?
12. Razlika između `shutdown` i `closesocket`?

### Vežba (oko 15 minuta)

**A – pack(1):**
1. U `Common/Protocol.h` zakomentariši liniju `#pragma pack(push, 1)` (i odgovarajući `#pragma pack(pop)`).
2. Pokreni build. Projekat `CommonTests` neće proći kompajliranje: `static_assert` javlja da `WireTask` više nema 21 bajt. Pomeri miša na `sizeof(WireTask)` u Visual Studiju i vidi koliko sada ima.
3. Vrati linije.

**B – redosled bajtova:**
1. U `Common/Protocol.cpp`, u `ProtoSendTask`, promeni `msg.t.end = HostToNet64((uint64_t)task.end);` u `msg.t.end = (uint64_t)task.end;`.
2. Pokreni testove. Test protokola pada, jer prijemna strana okreće bajtove koje pošiljalac nije okrenuo, pa umesto `10000000000` dobija potpuno drugi broj.
3. Vrati liniju.

Obe greške su tipične za mrežno programiranje, i obe ovde hvata test, a ne odbrana.

---

## Kraj biblioteke Common

Sada imaš sve gradivne blokove. Sledeći delovi projekta su programi koji ih koriste:

- **Scheduler**: niti TK, TD, TW, TR, mape klijenata i zadataka, niz Worker-a, Round Robin izbor;
- **Worker**: nit za prijem i thread pool;
- **Client**: jednonitni, blokirajući.

Svaki od njih dobiće svoje poglavlje u ovom fajlu. Scheduler je opisan odmah ispod.

---

## 6. Scheduler

Fajlovi: `Scheduler/` (`main.cpp`, `Scheduler.h/.cpp`, `SchedulerClients.cpp`, `SchedulerWorkers.cpp`, `WorkerList.h/.cpp`, `SchedulerTypes.h`).
Uz Scheduler su u `Common` dodata dva mala dela: `Log` (ispis sa vremenom, koji može da se isključi) i `NetSetNoDelay`.

Scheduler je srce projekta: tu su sve četiri niti iz dizajna (verzija 2), oba proširiva reda, obe HashMap-e i niz Worker-a. Ako na odbrani razumeš ovo poglavlje, razumeš 80% projekta.

### 6.1 Ko šta radi – podsetnik

```
Client ──TASK──► [TK] ──► red zadataka ──► [TD] ──TASK──► Worker
Client ◄──ACK─── [TK]                       │ Round Robin
                                            ▼
Client ◄─RESULT─ [TR] ◄── red rezultata ◄── [TW] ◄─RESULT─ Worker
                                             [TW] ──ACK───► Worker
```

| Nit | Funkcija | Fajl |
|---|---|---|
| TK | `RunClientThread` | `SchedulerClients.cpp` |
| TR | `RunResultThread` | `SchedulerClients.cpp` |
| TD | `RunDispatchThread` | `SchedulerWorkers.cpp` |
| TW | `RunWorkerThread` | `SchedulerWorkers.cpp` |
| main | `main` → `Start`, čeka komandu, `Stop` | `main.cpp`, `Scheduler.cpp` |

Fajlovi su podeljeni po tome **s kim nit razgovara**: sve što priča sa klijentima je u `SchedulerClients.cpp`, a sve što priča sa Worker-ima je u `SchedulerWorkers.cpp`.

### 6.2 Strukture (`SchedulerTypes.h`, `WorkerList.h`)

- **`ClientEntry`**: id, soket i `sendLock`. Čuva se u HashMap-i `clients_` (ključ je id klijenta).
- **`TaskEntry`**: kopija zadatka (sa id-em koji je dodelio Scheduler), id klijenta i id Worker-a. Čuva se u HashMap-i `tasks_` (ključ je id zadatka). Zapis živi od prijema `TASK` do prijema `RESULT`.
- **`ResultItem`**: id klijenta i rezultat. Ide kroz red rezultata od TW do TR.
- **`WorkerEntry`**: id, soket, `sendLock`, `activeTasks`, `completedTasks` i `usable`. Čuva se u nizu unutar `WorkerList`.

Zašto red zadataka čuva `Task` (kopiju), a ne pokazivač na `TaskEntry`? Zato što TD tada ne mora da dira mapu da bi poslao zadatak. Kopija ima 24 B i ne košta ništa, a ne može da „nestane“ ispod niti.

### 6.3 Tok jednog zadatka kroz kod

1. **TK** (`HandleClientMessage`, `MSG_TASK`): dodeli id (`nextTaskId_++`), napravi `TaskEntry`, **prvo pošalje `ACK`** klijentu, zatim upiše zapis u `tasks_` i stavi kopiju u `taskQueue_`.
2. **TD** (`RunDispatchThread`): `taskQueue_.Pop` ga budi, pa poziva `workers_.Dispatch`, koja bira Worker-a, povećava mu `activeTasks` i šalje `TASK`. Posle toga TD upiše `workerId` u zapis zadatka.
3. **TW** (`HandleWorkerMessage`): prima `ACK` od Worker-a (samo ispis), a kasnije `RESULT`. Za `RESULT` vraća `ACK`, smanjuje `activeTasks`, **uklanja** zapis iz `tasks_`, pravi `ResultItem` (treba mu samo `clientId` iz zapisa) i stavlja ga u `resultQueue_`.
4. **TR** (`RunResultThread`): `Pop` ga budi, pa nađe klijenta u `clients_` i pošalje mu `RESULT`.
5. **TK**: prima `ACK(RESULT)` od klijenta (samo ispis).

**Zašto se `ACK` šalje pre nego što zadatak uđe u red?** `ACK` šalje TK, a `RESULT` šalje TR. Da je zadatak prvo ušao u red, teoretski bi mogao da bude izračunat i da TR pošalje `RESULT` pre nego što TK stigne da pošalje `ACK`. Client bi tada dobio poruke obrnutim redom. Ovako je redosled zagarantovan.

Isti razlog važi i za `REGISTER` kod Worker-a: TW prvo pošalje `ACK`, pa tek onda `MarkRegistered` uključi Worker-a u izbor. Do tada TD ne može da mu pošalje `TASK`.

### 6.4 Round Robin – `WorkerList::Dispatch`

```cpp
for (int k = 0; k < count_; k++)
{
    int i = (lastIndex_ + 1 + k) % count_;     // od sledećeg posle poslednjeg, ukrug
    WorkerEntry* w = workers_[i];
    if (w->usable == 0) continue;               // neprijavljen ili mu slanje nije uspelo
    if (best < 0 || w->activeTasks < workers_[best]->activeTasks)
        best = i;                               // strogo manje: kod jednakih pobeđuje prvi
}
```

Ovo je tačno algoritam iz dizajna (poglavlje 2): prolaz kreće od Worker-a posle poslednjeg izabranog, pa kada su svi jednako zauzeti, zadaci idu W1, W2, W3, W1… Znak `<` (a ne `<=`) je bitan. Sa `<=` bi kod jednakih pobeđivao **poslednji** u prolazu, i Round Robin bi se pokvario.

Posle izbora: `lastIndex_ = best`, `InterlockedIncrement(&w->activeTasks)`, pa slanje `TASK`-a pod `w->sendLock`.

**Uklanjanje Worker-a (`Remove`)** pomera ostale ulevo, da bi redosled ostao isti. Ako je uklonjen neko ko je bio pre poslednjeg izabranog (ili baš on), `lastIndex_` se smanji za 1. Inače bi Round Robin preskočio jednog Worker-a.

### 6.5 Sinhronizacija – ko drži šta

| Resurs | Ko | Zaštita | Gde u kodu |
|---|---|---|---|
| `taskQueue_` | TK piše, TD čita | unutar `BlockingQueue` | `Push` / `Pop` |
| `resultQueue_` | TW piše, TR čita | unutar `BlockingQueue` | `Push` / `Pop` |
| `tasks_` | TK `Put`, TD `Get`, TW `Remove` | `tasksLock_` (kritična sekcija) | |
| `clients_` | TK menja, TR čita | `clientsLock_` (SRW) | TK exclusive, TR shared |
| niz Worker-a | TW menja, TD čita | `WorkerList::lock_` (SRW) | TW exclusive, TD shared |
| `activeTasks` | TD +1, TW −1 | `InterlockedIncrement/Decrement` | |
| soket klijenta | TK (`ACK`), TR (`RESULT`) | `ClientEntry::sendLock` | |
| soket Worker-a | TD (`TASK`), TW (`ACK`) | `WorkerEntry::sendLock` | |

**Zašto SRW lock za klijente i Worker-e?** Čitanja ima mnogo više nego izmena (TR čita za svaki rezultat, a TK menja samo kad se neko poveže ili ode). SRW dozvoljava da više niti čita istovremeno, a pisac dobija pristup sam. Za `tasks_` sve tri niti i menjaju mapu, pa je obična kritična sekcija dovoljna.

**Zašto je bezbedno osloboditi klijenta?** TR koristi pokazivač na `ClientEntry` *samo dok drži deljeni lock*. TK uklanja klijenta pod *isključivim* lock-om, a `AcquireSRWLockExclusive` čeka da svi čitaoci izađu. Kada TK posle toga pozove `free(c)`, TR sigurno više ne drži taj pokazivač. Isto važi za Worker-e (TD je čitalac, TW pisac).

**Atomično čitanje brojača.** `activeTasks` se menja sa `InterlockedIncrement/Decrement`, ali ga TD i čita dok ga TW menja. Zato se i čita atomično, preko pomoćne funkcije `AtomicRead`:

```cpp
static LONG AtomicRead(volatile LONG* p)
{
    return InterlockedCompareExchange(p, 0, 0);
}
```

`InterlockedCompareExchange(p, 0, 0)` znači „ako je vrednost 0, upiši 0“, pa nikad ništa ne menja, a uvek vrati trenutnu vrednost. Na Windows x64 bi i obično čitanje poravnatog 32-bitnog broja u praksi radilo. Po standardu C++ je to ipak trka podataka (data race), i alat ThreadSanitizer ju je prijavio. Ovako je čisto.

**Redosled zaključavanja** je svuda isti: prvo lock mape ili niza, pa `sendLock` soketa. Nijedna nit ne drži `tasksLock_` dok čeka neki drugi lock. Zato nema dead-lock-a.

### 6.6 `select` u TK i TW

Obe niti rade isto:
1. `FD_ZERO`, pa `FD_SET` za soket za osluškivanje i za sve sokete (klijenata, odnosno Worker-a).
2. `select` sa timeout-om od 100 ms. Timeout postoji da bi nit bar 10 puta u sekundi proverila `stopEvent_`, i tako primetila gašenje.
3. Ako je soket za osluškivanje spreman, `accept`.
4. Skupe se spremni soketi, **pa se tek onda obrađuju**. Razlog: obrada može da ukloni klijenta iz mape, a `HashMap::ForEach` ne sme da menja mapu dok prolazi kroz nju.

`FD_SETSIZE` je na Windows-u podrazumevano 64, što bi značilo najviše 63 klijenta. Za stress test je to malo, pa je u projektu Scheduler-a (Preprocessor Definitions) postavljeno `FD_SETSIZE=256`. To mora da se definiše pre `#include <winsock2.h>`, i zato ide u podešavanja projekta, a ne u kod.

### 6.7 TD kada nema Worker-a

Kada `Dispatch` vrati `DISPATCH_NO_WORKER`, TD čeka na dva handle-a odjednom: `stopEvent_` (gašenje) i `AvailableEvent()` (manual-reset event koji je postavljen dok postoji bar jedan prijavljen Worker). Nema aktivnog čekanja: nit spava dok se Worker ne prijavi. Zadatak za to vreme nije izgubljen, jer je TD drži u lokalnoj promenljivoj.

Ako slanje Worker-u ne uspe (`DISPATCH_SEND_FAILED`), Worker se označi sa `usable = 0`, pa ga `Dispatch` više ne bira, a TD odmah proba sledećeg. Pravo uklanjanje radi TW, kada `recv` na tom soketu vrati 0 ili grešku.

### 6.8 Uredno gašenje – `Scheduler::Stop`

1. `SetEvent(stopEvent_)`: TK i TW to vide posle najviše 100 ms (timeout `select`-a), a TD, ako čeka Worker-a, odmah.
2. `taskQueue_.Stop()` i `resultQueue_.Stop()`: TD i TR izlaze iz `Pop`.
3. `WaitForMultipleObjects` čeka sve četiri niti, pa `CloseHandle` za svaku.
4. `Cleanup`: tek sada, kada nijedna nit ne radi, zatvaraju se svi soketi i oslobađa sve. HashMap ne oslobađa vrednosti, pa se prvo kroz `ForEach` oslobode `ClientEntry` i `TaskEntry`, a tek onda sama mapa.

Isti `Cleanup` koristi i `Start` kada nešto ne uspe na pola puta. Zato svaki deo `Cleanup`-a mora da radi i ako taj resurs nije ni napravljen (`NetClose(INVALID_SOCKET)` ne radi ništa, `Destroy` prazne mape ne radi ništa, `tasksLockInit_` pamti da li je kritična sekcija napravljena).

U Debug verziji `main` uključuje `_CRTDBG_LEAK_CHECK_DF`: ako ostane neoslobođena memorija, Visual Studio je ispiše u Output prozoru na kraju programa. To je brza provera pre UMDH-a.

### 6.9 Šta Scheduler za sada namerno ne radi

Dizajn (poglavlja 7 i 8) predviđa još dve stvari, koje su **van teksta specifikacije** i čekaju potvrdu asistenta:

1. **Worker prekine vezu dok ima zadatke.** Sada se Worker samo ukloni i ispiše se koliko je zadataka imao. Ti zadaci ostaju u `tasks_` (oslobađaju se pri gašenju), a njihovi klijenti ne dobijaju rezultat. Ako asistent potvrdi, dodaje se vraćanje tih zadataka u red. Sve potrebno već postoji: `TaskEntry::workerId` pamti kome je zadatak dat.
2. **Poruka `SHUTDOWN`.** Sada Scheduler pri gašenju samo zatvori sokete. Worker i Client to vide kao `recv` = 0 i mogu sami da se ugase. Poruka `SHUTDOWN` postoji u protokolu, ali se ne šalje.

Ponašanje kada **Client** ode pre rezultata je urađeno: TR ne nađe klijenta i rezultat odbaci.

### 6.10 Komande

`Scheduler.exe [port_za_klijente] [port_za_workere]` (podrazumevano 5000 i 5001). Dok radi, prima tri komande:
- `s`: stanje (koliko je klijenata, zadataka u toku i u redovima, i za svakog Worker-a broj aktivnih i završenih zadataka). Ovim se na odbrani **pokazuje Round Robin**: aktivni zadaci su ravnomerno raspoređeni;
- `l`: uključuje ili isključuje ispis poruka. Za stress test i merenja se isključuje, jer `printf` iz četiri niti ozbiljno usporava program;
- `q`: uredno gašenje.

### Pitanja za odbranu

1. Nabroj niti Scheduler-a i za svaku reci šta čeka (na čemu je blokirana kada nema posla).
2. Zašto TK šalje `ACK` pre nego što stavi zadatak u red?
3. Zašto u `Dispatch` stoji `<`, a ne `<=`? Šta bi se desilo sa tri jednako zauzeta Worker-a?
4. Zašto se `activeTasks` menja sa `Interlocked`, a ne pod lock-om?
5. TK uklanja klijenta, a TR baš tada šalje rezultat tom klijentu. Zašto nema pada programa?
6. Zašto je za klijente SRW lock, a za zadatke kritična sekcija?
7. Zašto `select` ima timeout? Šta bi bilo da je `NULL` (beskonačno)?
8. Zašto TK prvo skupi spremne klijente, pa ih tek onda obrađuje?
9. Šta se dešava sa zadatkom koji stigne kada nijedan Worker nije prijavljen?
10. Kojim redom se gasi Scheduler i zašto se memorija oslobađa tek posle `WaitForMultipleObjects`?
11. Zašto je `FD_SETSIZE` definisan u podešavanjima projekta?

### Vežba (oko 20 minuta)

Ove vežbe se rade kada budu gotovi Worker i Client.

**A – Round Robin uživo:** pokreni Scheduler, tri Worker-a i dva-tri Client-a koji šalju velike opsege (npr. `SUM 1..2000000000`). Dok rade, kucaj `s` u Scheduler-u. Broj aktivnih zadataka treba da se razlikuje najviše za 1 između Worker-a.

**B – pokvari Round Robin:** u `WorkerList::Dispatch` promeni `<` u `<=` i ponovi A sa kratkim zadacima. U ispisu `Zadatak N -> Worker M` vidi se da redosled više nije W1, W2, W3. Vrati `<`.

**C – nema Worker-a:** pokreni samo Scheduler i Client, pa pošalji zadatak. Client dobija `ACK`, a Scheduler ispisuje `Nema slobodnog Worker-a, zadatak 1 ceka`. Sada pokreni Worker: zadatak odmah odlazi i Client dobija rezultat.

---

## 7. Worker

Fajlovi: `Worker/` (`main.cpp`, `Worker.h/.cpp`, `TaskExecutor.h/.cpp`).

Worker je mnogo jednostavniji od Scheduler-a. Ima jednu vezu (ka Scheduler-u), jednu nit za prijem i thread pool. Skoro sve teško je već urađeno u `ThreadPool`-u iz poglavlja 4.

### 7.1 Niti

| Nit | Funkcija | Šta čeka kada nema posla |
|---|---|---|
| main | `main` → `Start`, `Run`, `Stop` | `stopEvent_` (100 ms), pa proveri taster |
| TRecv | `RunReceiveThread` | `select` na soketu (100 ms) |
| T1…Tn | `ThreadPool::ThreadMain` → `ExecuteJob` | semafor reda u pool-u |

### 7.2 Prijava – `Worker::Start`

1. Napravi `stopEvent_` i `sendLock_`.
2. **Napravi thread pool pre prijave.** Čim Scheduler potvrdi `REGISTER`, TD može da pošalje `TASK`, pa pool mora već da postoji.
3. `NetConnect`, pa `NetSetNoDelay`.
4. Pošalje `REGISTER` i **sinhrono** sačeka `ACK(REGISTER)` (u istoj, main niti). TRecv još ne postoji, pa nema trke oko soketa i ne treba `sendLock_`.
5. Tek tada pokrene TRecv.

Ako bilo šta ne uspe, `Start` pozove `Stop` ili `Cleanup` i sve oslobodi. Isti princip kao kod Scheduler-a.

### 7.3 TRecv – `RunReceiveThread`

Za svaku poruku:
- **`TASK`**: pošalje `ACK(TASK, id)`, pa `pool_.Submit(&m.task)`. Red pool-a čuva **kopiju** zadatka, pa `m` posle toga sme da se pregazi sledećom porukom.
- **`ACK`** (potvrda za `RESULT`): samo ispis.
- **`SHUTDOWN`**: gasi se. Scheduler je za sada ne šalje (vidi 6.9), ali Worker zna da je obradi.
- `recv` = 0 ili greška: Scheduler je otišao, pa TRecv postavi `stopEvent_`, a to probudi main nit.

TRecv koristi `select` sa timeout-om od 100 ms umesto da odmah zove blokirajući `recv`. Razlog je gašenje: blokirajući `recv` bi čekao zauvek, i `Stop` ne bi mogao da sačeka nit.

### 7.4 Niti pool-a – `ExecuteJob` i `TaskExecutor`

`ExecuteJob` je `JobHandler` iz poglavlja 4: pool ga poziva sa kopijom zadatka i sa `context`-om, a context je pokazivač na `Worker`. Funkcija:
1. pozove `ExecuteTask` (računanje);
2. pošalje `RESULT` pod `sendLock_`;
3. poveća `tasksCompleted_`.

Računanje je izdvojeno u `TaskExecutor`, koji ne zna ni za mrežu ni za niti. Zato može zasebno da se testira i lako se dodaje nova operacija (novi `case` u `ExecuteTask`).

Tri detalja u `Sum`-u koja vredi znati:
- **Petlja, a ne formula** `n(n+1)/2`: zadatak treba da troši procesor, da bi Round Robin imao šta da raspoređuje.
- **Sabiranje u `uint64_t`**: prekoračenje neoznačenog broja je definisano (računa se po modulu 2⁶⁴), dok je kod označenog *nedefinisano ponašanje*. Za opsege iz zadataka do prekoračenja ionako ne dolazi.
- **Uslov `if (i == end) break;`** umesto `i <= end` u zaglavlju petlje: za `end = INT64_MAX` uslov `i <= end` je uvek tačan, i petlja nikad ne bi stala.

Na svakih 2²⁰ (oko milion) sabiranja proverava se `cancel_`. Bez toga bi gašenje usred zadatka `SUM 1..10000000000` čekalo desetine sekundi, jer `pool_.Shutdown()` čeka da niti završe.

### 7.5 Brojanje aktivnih zadataka

Scheduler broji aktivne zadatke Worker-a sam (`activeTasks`: +1 kad pošalje `TASK`, −1 kad stigne `RESULT`) i samo na osnovu toga bira Worker-a. Worker ne šalje svoje brojeve Scheduler-u, jer protokol to ne predviđa.

Worker za sebe broji isto, samo radi ispisa (`s`):
- **aktivnih** = primljeno − završeno;
- od toga **u radu** = `pool_.BusyThreads()` (niti koje upravo računaju);
- i **u redu** = `pool_.PendingJobs()` (čekaju slobodnu nit).

Sa 4 niti i 6 zadataka: aktivnih 6, u radu 4, u redu 2. Scheduler za tog Worker-a takođe prikazuje 6. To je ono što specifikacija za dodatne poene traži: broj **aktivnih** zadataka, a ne broj niti.

### 7.6 Uredno gašenje – `Worker::Stop`

Redosled je bitan:
1. `RequestStop`: postavi `cancel_ = 1` (računanje staje) i `stopEvent_` (TRecv izlazi posle najviše 100 ms).
2. **Prvo se čeka TRecv**, pa tek onda gasi pool. Obrnuto bi bilo opasno: TRecv bi mogao da pozove `pool_.Submit` na redu koji je `Shutdown` već uništio (`Destroy`).
3. `pool_.Shutdown()`: zaustavlja red i čeka niti.
4. `Cleanup`: tek sada zatvara soket, jer ga do ovog trenutka koriste niti pool-a.

Scheduler vidi zatvoren soket kao `recv` = 0 i uklanja Worker-a.

### 7.7 Komande

`Worker.exe [ip] [port] [broj_niti]` (podrazumevano `127.0.0.1 5001 4`). Komanda je jedan taster, bez Enter-a (`_kbhit` / `_getch` iz `conio.h`):
- `s`: stanje;
- `l`: uključuje ili isključuje ispis;
- `q`: kraj.

Zašto ovde nije `fgets` kao kod Scheduler-a? Worker mora da se ugasi i sam kada Scheduler ode. Main nit zato ne sme da bude blokirana čitanjem tastature, već čeka `stopEvent_` i između toga proverava taster.

### Pitanja za odbranu

1. Koje niti ima Worker i na čemu svaka čeka kada nema posla?
2. Zašto se thread pool pravi pre slanja `REGISTER`?
3. Zašto `Start` čeka `ACK(REGISTER)` bez `sendLock_`, a TRecv šalje `ACK` sa njim?
4. Šta je „red zadataka u Worker-u“ iz dizajna i gde je u kodu? *(Odgovor: red unutar `ThreadPool`-a, `BlockingQueue` sa `RingBuffer`-om.)*
5. Worker ima 4 niti i dobio je 7 zadataka. Koliko ih je aktivno, koliko u radu, a koliko u redu? Šta za njega prikazuje Scheduler?
6. Zašto se `Sum` sabira u `uint64_t`? Zašto petlja nema uslov `i <= end`?
7. Zašto se pri gašenju prvo čeka TRecv, pa tek onda gasi pool?
8. Šta bi se desilo pri gašenju da `Sum` ne proverava `cancel_`?
9. Kako Worker sazna da je Scheduler ugašen?

### Vežba (oko 15 minuta)

Radi se kada bude gotov Client.

**A – više niti:** pokreni Scheduler, jedan Worker sa `1` niti i tri Client-a sa zadatkom `SUM 1..3000000000`. Izmeri koliko traje dok sva tri Client-a ne dobiju rezultat. Ponovi sa Worker-om sa `4` niti. Na procesoru sa 4 ili više jezgara drugi put treba da bude oko 3 puta brže.

**B – gašenje usred posla:** pošalji dugačak zadatak i odmah pritisni `q` u Worker-u. Worker treba da se ugasi za manje od sekunde. Zatim u `TaskExecutor.cpp` privremeno obriši proveru `cancel` i ponovi: Worker sada čeka da zadatak završi. Vrati proveru.

---

## 8. Client

Fajlovi: `Client/` (`main.cpp`, `Client.h/.cpp`, `TaskInput.h/.cpp`).

### 8.1 Kako je ispunjen zahtev „klijent ne šalje novi zahtev pre odgovora“

Client ima **samo jednu nit**, a `Client::SendTask` se ne vraća dok ne stigne `RESULT`:

```
SendTask:
  1. ProtoSendTask(TASK, id = 0)
  2. Expect(ACK)     ← blokiran u recv
  3. Expect(RESULT)  ← blokiran u recv, dok Worker računa
  4. ProtoSendAck(RESULT)
```

Dok je main nit blokirana u koraku 2 ili 3, `fgets` se ne poziva, pa korisnik ne može da unese ništa. Ono što otkuca čeka u baferu konzole i pročita se tek kad stigne rezultat. Nema zastavica, brava ni dodatnih niti: blokirajući poziv **jeste** zabrana.

### 8.2 `Expect` – provera redosleda poruka

`Expect(tip, &m)` primi sledeću poruku i proveri da li je onog tipa koji se očekuje. Pored toga, `SendTask` proverava:
- da je `ACK` baš za `TASK` (`ackedType == MSG_TASK`);
- da `RESULT` nosi isti id koji je stigao u `ACK`-u.

Ovo nije provera ispravnosti poruke iz 3a (nema kontrolne sume), već samo provera da protokol teče redom. Ako nešto ne valja, Client to ispiše i završi rad.

Ako stigne `SHUTDOWN` ili `recv` vrati 0, rezultat je `REQUEST_DISCONNECTED`: Scheduler je otišao.

### 8.3 `TaskInput` – unos

`ParseTaskLine` prihvata `SUM 1 1000` i `SUM 1..1000`, velikim ili malim slovima, i negativne brojeve. Odbija sve ostalo: drugu operaciju, slova umesto brojeva, višak teksta i broj veći od `int64`. Izdvojen je u svoj modul iz istog razloga kao `TaskExecutor`: nema mreže, pa se lako testira.

`strtoll` čita broj i kroz `end` javlja gde je stao. Ako je `end == p`, broja nije ni bilo. Ako je `errno == ERANGE`, broj je prevelik.

### 8.4 Merenje vremena

Oko `SendTask` su `QueryPerformanceCounter` i `QueryPerformanceFrequency`, pa Client ispiše koliko je trajalo od slanja do rezultata (npr. `Rezultat zadatka 7: 500500 (0.4 ms)`). To će trebati u poglavlju „Rezultati testiranja“ dokumentacije.

### 8.5 Pokretanje

`Client.exe [ip] [port]` (podrazumevano `127.0.0.1 5000`). Komanda `q` je kraj.

### Pitanja za odbranu

1. Kako Client sprečava slanje drugog zahteva pre odgovora? Zašto tu ne treba ni mutex ni zastavica?
2. Šta Client šalje kao id zadatka i odakle saznaje pravi id?
3. Šta se dešava ako korisnik kuca dok Client čeka rezultat?
4. Zašto Client proverava da `RESULT` ima isti id kao `ACK`?
5. Da li je ta provera „provera ispravnosti poruke“ iz 3a?
6. Šta se dešava ako se Scheduler ugasi dok Client čeka rezultat?

---

## 9. Kako je sistem proveren

Pošto se razvoj delom radio na Linux mašini bez Visual Studija, ceo kod je proveren na dva načina:

1. **Prevođenje za Windows** (MinGW, `-Wall -Wextra -Wshadow`): sva četiri programa se prevode bez ijednog upozorenja.
2. **Pokretanje**: napravljen je privremeni sloj koji WinAPI pozive (kritične sekcije, SRW, event-e, semafore, niti, WinSock) prevodi na Linux. Taj sloj **nije deo projekta**. Kroz njega su pokrenuti pravi Scheduler, Worker i Client, uz alate AddressSanitizer (greške sa memorijom i curenje) i ThreadSanitizer (trke između niti).

| Provera | Rezultat |
|---|---|
| 8 testova iz `CommonTests` | prolaze |
| 3 Worker-a, 4 Client-a, ukupno 19 zadataka | svi rezultati tačni; redosled dodele W1, W2, W3, W1…; kad je W3 bio zauzet, zadatak je dobio W1 (najmanje aktivnih) |
| zadatak poslat pre nego što se ijedan Worker prijavio | čeka u redu, pa ga dobije prvi Worker koji se prijavi |
| 50 Client-a × 20 zadataka, 4 Worker-a po 4 niti | 1000/1000 tačnih; podela 227 / 263 / 264 / 246 |
| Client prekine vezu pre rezultata | Scheduler odbaci rezultat, bez greške |
| Worker ugašen (`q`) usred dugog zadatka | ugašen za 0,14 s |
| Worker „ubijen“ usred zadatka | Scheduler ga ukloni i ispiše da je imao 1 nezavršen zadatak |
| uredno gašenje svih procesa | nijedan proces ne ostaje; AddressSanitizer: nema curenja memorije |
| ThreadSanitizer, 20 Client-a + komande `s` i `l` tokom rada | posle ispravke (atomično čitanje brojača, 6.5) nijedna trka |

Ovo **nije zamena** za proveru na Windows-u: build u Visual Studiju, ručno pokretanje, stress test, VS Profiler, UMDH i Performance Monitor rade se na tvom računaru. Ali znači da su logika, protokol i sinhronizacija već provereni.

---

## 10. StressTest – alat za opterećenje

Fajlovi: `StressTest/` (`main.cpp`, `StressRunner.h/.cpp`). Uputstvo za korišćenje je u fajlu „Uputstvo za stress test i UMDH“.

StressTest **nije deo sistema** iz specifikacije, već alat kojim se sistem testira. Pokreće N niti, i svaka glumi jednog Client-a.

### 10.1 Kako radi

- **Svaka nit ima svoju TCP vezu** i poštuje isti protokol kao pravi Client: šalje sledeći zadatak tek kad dobije rezultat prethodnog. Zato je N niti isto što i N pravih klijenata.
- **Provera tačnosti:** Worker računa petljom, a StressTest proverava formulom `n(n+1)/2`. Dva nezavisna načina računanja, pa se greška u bilo kom delu sistema (pogrešan redosled bajtova, rezultat poslat pogrešnom klijentu, izgubljena poruka) vidi kao netačan ili neuspeo zadatak.
- **Nasumični zadaci:** svaka nit ima svoj generator (`xorshift64`), sa semenom koje zavisi od rednog broja niti. Nema deljenog stanja između niti, a test je ponovljiv: isti parametri daju iste zadatke.
- **Bez sinhronizacije tokom rada:** svaka nit piše samo u svoju `ClientJob` strukturu i u svoj deo niza latencija. Jedino zajedničko je brojač napretka, koji se menja sa `InterlockedIncrement`. Rezultati se sabiraju tek kad sve niti završe.
- **Čekanje niti jedne po jedne:** `WaitForMultipleObjects` prima najviše 64 handle-a (`MAXIMUM_WAIT_OBJECTS`), a klijenata može biti 250. Main nit zato čeka niti redom, sa timeout-om od sekunde, i između toga ispisuje napredak.
- **Percentili:** sva kašnjenja se skupe u jedan niz i sortiraju sa `qsort` (C funkcija, nije STL). p95 je element na 95% dužine sortiranog niza.

### 10.2 Dva testa i šta svaki opterećuje

| Test | Parametri | Opterećuje |
|---|---|---|
| 1 – mnogo kratkih zadataka | `100 100 1000 100000` | Scheduler: niti, redove, mape, mrežu |
| 2 – dugi zadaci | `20 10 100000000 1000000000` | Worker-e i Round Robin raspodelu |

Rezultat provere na Linux-u (preko privremenog sloja iz poglavlja 9): test 1, 10.000 od 10.000 tačnih, raspodela 2526 / 2525 / 2524 / 2525.

### 10.3 Zašto UMDH snimak posle „zagrevanja“

`RingBuffer` i `HashMap` rastu kad se napune i posle se ne smanjuju. Ako bi se prvi snimak napravio pre bilo kakvog posla, UMDH bi taj rast prikazao kao „povećanje“, iako nije curenje. Zato se prvo pusti jedan test, pa tek onda snimak 1, isti test još jednom i snimak 2.

### Pitanja za odbranu

1. Kako StressTest proverava da je rezultat tačan? Zašto ne računa petljom kao Worker?
2. Zašto svaka nit ima svoj generator slučajnih brojeva?
3. Zašto main nit ne koristi jedan `WaitForMultipleObjects` za sve niti?
4. Šta je p95 i zašto je korisniji od proseka?
5. Šta opterećuje test 1, a šta test 2?
6. Zašto je ispis (`l`) isključen tokom merenja?
7. Šta je UMDH, šta radi `gflags +ust` i zašto se prvi snimak pravi posle zagrevanja?

---

## 11. VS Profiler i Performance Monitor – šta merimo i zašto

Postupak je u fajlu „Uputstvo za VS Profiler i Performance Monitor“. Ovde je ono što treba da znaš da objasniš.

### 11.1 VS Profiler (CPU Usage)

Profiler nekoliko hiljada puta u sekundi zabeleži koja funkcija se trenutno izvršava (*sampling*). Funkcija u kojoj je zabeleženo najviše uzoraka troši najviše vremena.

- **Self**: vreme u samoj funkciji. **Total**: vreme sa svim funkcijama koje ona poziva. `main` ima Total skoro 100%, a Self skoro 0, jer samo poziva druge.
- Profiliše se **Release**: Debug ima isključene optimizacije i dodatne provere, pa pokazuje pogrešna uska grla.

**Očekivani zaključci:**
- **Scheduler** najviše vremena provodi u sistemskim mrežnim pozivima (`send`, `recv`, `select`). Strukture (HashMap O(1), RingBuffer O(1)) se jedva vide. Usko grlo je mreža.
- **Worker** skoro sve vreme provodi u `Sum` (petlja). To je namerno: zadatak je CPU posao, a thread pool ga deli na jezgra.

### 11.2 Performance Monitor

Performance Monitor (`perfmon`) jednom u sekundi očita brojače koje Windows vodi za svaki proces:

| Brojač | Značenje |
|---|---|
| Thread Count | broj niti procesa |
| Handle Count | broj otvorenih handle-ova (soketi, event-i, semafori, niti…) |
| Private Bytes | memorija koju je proces zauzeo samo za sebe (heap i ostalo) |
| % Processor Time | koliko procesora troši proces (100% = jedno jezgro) |

**Šta dokazujemo:**
- **Thread Count je ravan:** niti se prave jednom (četiri niti Scheduler-a, thread pool Worker-a), a ne po zadatku.
- **Handle Count raste i vraća se:** svaki povezan klijent je jedan soket, odnosno handle. Kad klijenti odu, `RemoveClient` zatvori sokete i broj se vrati. Da se ne vraća, to bi bilo curenje handle-ova (zaboravljen `closesocket` ili `CloseHandle`).
- **Private Bytes posle prvog testa je ravan:** isti zaključak kao UMDH. Prvi test podigne kapacitet redova i mapa, a posle toga memorija ne raste.
- **% Processor Time je 0 bez posla:** sve niti čekaju na semaforu, event-u ili `select`-u, a ne vrte petlju (nema aktivnog čekanja).

**UMDH ili Performance Monitor?** Performance Monitor pokazuje *da li* nešto raste (memorija, handle-ovi) kroz vreme. UMDH pokazuje *šta* tačno je zauzeto i iz koje funkcije. Zato se koriste zajedno: prvi otkrije problem, drugi pokaže gde je.

### Pitanja za odbranu

1. Šta je razlika između Self i Total vremena u profileru?
2. Zašto se profiliše Release, a ne Debug?
3. Gde Scheduler troši najviše vremena i zašto se HashMap skoro ne vidi u profilu?
4. Zašto je Worker „CPU bound“, a Scheduler nije?
5. Zašto Handle Count Scheduler-a raste tokom testa? Šta bi značilo da se ne vrati?
6. Zašto Private Bytes poraste posle prvog testa, a posle drugog ne?
7. Šta dokazuje to što je % Processor Time 0 kada nema zadataka?
8. Koja je razlika između onoga što pokazuje UMDH i onoga što pokazuje Performance Monitor?

---

## 12. PerfView i WinDbg – šta merimo i zašto

Postupak je u fajlu „Uputstvo za PerfView i WinDbg“.

### 12.1 PerfView

PerfView čita **ETW** (Event Tracing for Windows): događaje koje beleži sam Windows, uključujući i kernel. Zato vidi više od VS Profiler-a:

- **CPU Stacks**: gde se troši procesor, kao VS Profiler, ali i unutar kernela (`ntoskrnl`, `afd.sys` za sokete, `tcpip.sys`).
- **Thread Time Stacks**: za svaku nit i vreme dok **ne radi**. Uz pomoć događaja „nit je zaspala“ i „nit je probuđena“ vreme se deli na CPU_TIME i BLOCKED_TIME.

**Šta dokazujemo:** niti Scheduler-a su skoro sve vreme u BLOCKED_TIME (`select`, semafor u `Pop`) i bude se samo kada stigne posao. To je posledica dizajna: TK i TW čekaju na `select`, a TD i TR na semaforu reda. Da je bilo aktivnog čekanja (npr. `while (red prazan) {}`), te niti bi bile u CPU_TIME i trošile bi jezgro i kad nema posla.

### 12.2 WinDbg

WinDbg se zakači na proces i zaustavi ga, pa se vidi njegovo stanje u tom trenutku.

| Komanda | Šta radi |
|---|---|
| `~` | spisak niti |
| `~*k` | stek svake niti: gde je nit stala i kako je tu stigla |
| `!runaway` | procesorsko vreme po niti |
| `!handle 0 0` | broj handle-ova po tipu |
| `!locks` | koje kritične sekcije su zaključane i ko ih drži |
| `bp`, `g`, `gu`, `bc *` | tačka prekida, nastavi, do kraja funkcije, obriši tačke prekida |
| `dx izraz` | vrednost promenljive ili polja (npr. `this->lastIndex_`) |
| `.dump /ma fajl` | snimak celog procesa u fajl |
| `qd` | odvoji se, a proces nastavi (`q` bi ga ubio) |

**Kako se WinDbg-om traži dead-lock:** `~*k` pokaže da više niti stoji u `EnterCriticalSection` (`RtlEnterCriticalSection`), a `!locks` pokaže koja nit drži koju sekciju. Ako se vidi krug (A drži 1 i čeka 2, B drži 2 i čeka 1), to je dead-lock. Rešenje je isti redosled zaključavanja u svim nitima, i tako je rađeno u ovom projektu.

**Dump fajl** je isto stanje sačuvano na disk. Ako program padne ili se zaglavi kod korisnika, korisnik pošalje dump, a programer ga otvori u WinDbg-u i vidi isto što bi video da je bio zakačen.

### Pitanja za odbranu

1. Šta je ETW i zašto PerfView vidi i kernel?
2. Šta je razlika između CPU Stacks i Thread Time Stacks?
3. Šta znači BLOCKED_TIME i šta dokazuje to što niti Scheduler-a uglavnom imaju BLOCKED_TIME?
4. Kako bi aktivno čekanje izgledalo u PerfView-u?
5. Kako se u WinDbg-u vidi na čemu čeka svaka nit? Kako se čita stek?
6. Kako bi pomoću WinDbg-a našao dead-lock?
7. Zašto se WinDbg napušta sa `qd`, a ne sa `q`?
8. Šta je dump fajl i čemu služi?
