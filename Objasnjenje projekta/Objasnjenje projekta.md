# Objašnjenje projekta – Round Robin Task Scheduler (3b)

Ovaj fajl prati projekat modul po modul. Za svaki modul postoji objašnjenje, pitanja koja asistent može da postavi na odbrani i vežba koju radiš sam u kodu. Kako budemo pisali nove delove projekta, ovde se dodaju nova poglavlja.

**Sadržaj**
1. RingBuffer – proširivi kružni bafer
2. BlockingQueue – red za proizvođača i potrošača
3. HashMap
4. ThreadPool
5. Net i Protocol – mreža i aplikativni protokol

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

Svaki od njih dobiće svoje poglavlje u ovom fajlu.
